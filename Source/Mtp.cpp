#include "Mtp.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <shellapi.h>
 #include <shlobj.h>
 #include <shobjidl.h>
#endif

namespace kp
{
#ifdef _WIN32
namespace
{
    // PKEY_Size a PKEY_DateModified (aby netreba propsys.lib)
    const PROPERTYKEY kSize     = { { 0xB725F130, 0x47EF, 0x101A, { 0xA5, 0xF1, 0x02, 0x60, 0x8C, 0x9E, 0xEB, 0xAC } }, 12 };
    const PROPERTYKEY kModified = { { 0xB725F130, 0x47EF, 0x101A, { 0xA5, 0xF1, 0x02, 0x60, 0x8C, 0x9E, 0xEB, 0xAC } }, 14 };

    // IFileOperation potrebuje vlakno so STA; kazde vlakno sa pripravi raz
    void comInit() { static thread_local bool done = false; if (! done) { CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED); done = true; } }

    template <typename T> struct Com
    {
        T* p = nullptr;
        ~Com() { if (p) p->Release(); }
        T** operator&() { return &p; }
        T* operator->() const { return p; }
        explicit operator bool() const { return p != nullptr; }
    };

    String fromCo (LPWSTR s) { String r; if (s) { r = String (s); CoTaskMemFree (s); } return r; }

    String nameOf (IShellItem* it) { LPWSTR s = nullptr; it->GetDisplayName (SIGDN_NORMALDISPLAY, &s); return fromCo (s); }
    String parsingOf (IShellItem* it) { LPWSTR s = nullptr; it->GetDisplayName (SIGDN_DESKTOPABSOLUTEPARSING, &s); return fromCo (s); }

    bool itemFrom (const String& parsing, IShellItem** out)
    {
        return SUCCEEDED (SHCreateItemFromParsingName (parsing.toWideCharPointer(), nullptr, IID_PPV_ARGS (out)));
    }

    // PIDL polozky ako MemoryBlock (pre mobil spolahlivejsie ako nazov cesty)
    MemoryBlock pidlOf (IShellItem* it)
    {
        MemoryBlock mb;
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED (SHGetIDListFromObject (it, &pidl)) && pidl != nullptr)
        {
            mb.append (pidl, ILGetSize (pidl));
            CoTaskMemFree (pidl);
        }
        return mb;
    }

    bool itemFrom (const MemoryBlock& pidl, IShellItem** out)
    {
        return pidl.getSize() > 0 && SUCCEEDED (SHCreateItemFromIDList ((PCIDLIST_ABSOLUTE) pidl.getData(), IID_PPV_ARGS (out)));
    }

    // deti polozky (priecinka)
    template <typename Fn> void forChildren (IShellItem* parent, Fn&& fn)
    {
        Com<IEnumShellItems> en;
        if (FAILED (parent->BindToHandler (nullptr, BHID_EnumItems, IID_PPV_ARGS (&en))) || ! en) return;
        IShellItem* c = nullptr;
        while (en->Next (1, &c, nullptr) == S_OK && c != nullptr)
        {
            const bool stop = ! fn (c);
            c->Release(); c = nullptr;
            if (stop) break;
        }
    }

    bool runOp (const std::function<HRESULT (IFileOperation*)>& add)
    {
        comInit();
        Com<IFileOperation> op;
        if (FAILED (CoCreateInstance (CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS (&op)))) return false;
        op->SetOperationFlags (FOF_NO_UI | FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR | FOF_NOERRORUI | FOF_SILENT);
        if (FAILED (add (op.p))) return false;
        if (FAILED (op->PerformOperations())) return false;
        BOOL aborted = FALSE;
        op->GetAnyOperationsAborted (&aborted);
        return ! aborted;
    }

    std::vector<mtp::Device>& devList() { static std::vector<mtp::Device> v; return v; }
    CriticalSection devLock;
}

namespace mtp
{
    void scan();
    std::vector<Device> devices() { const ScopedLock sl (devLock); return devList(); }

    // zisti zariadenia na pozadi – hlavne vlakno nikdy necaka na mobil (zamknuty / zaseknuty ovladac)
    bool refresh()
    {
        static std::atomic<bool> busy { false };
        if (busy.exchange (true)) return false;
        std::thread ([]
        {
            scan();
            busy = false;
        }).detach();
        return false;
    }

    void scan()
    {
        comInit();
        std::vector<Device> now;
        Com<IShellItem> pc;
        if (SUCCEEDED (SHGetKnownFolderItem (FOLDERID_ComputerFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS (&pc))) && pc)
            forChildren (pc.p, [&] (IShellItem* c)
            {
                SFGAOF a = 0;
                c->GetAttributes (SFGAO_FILESYSTEM | SFGAO_FOLDER, &a);
                const auto parsing = parsingOf (c);
                // prenosne zariadenia (WPD): nie su suborovy system a ich cesta obsahuje \\?\usb#…
                if ((a & SFGAO_FOLDER) != 0 && (a & SFGAO_FILESYSTEM) == 0 && parsing.containsIgnoreCase ("\\\\?\\"))
                    now.push_back ({ nameOf (c), parsing, pidlOf (c) });
                return true;
            });
        const ScopedLock sl (devLock);
        auto& v = devList();
        bool changed = now.size() != v.size();
        for (size_t i = 0; ! changed && i < now.size(); ++i) changed = now[i].parsing != v[i].parsing;
        if (changed) v = now;
    }
}

MemoryBlock MtpSession::resolve (const String& path)
{
    comInit();
    String p = path.isEmpty() ? String ("/") : path;
    if (p.length() > 1 && p.endsWithChar ('/')) p = p.dropLastCharacters (1);
    {
        const ScopedLock sl (lock);
        if (p == "/") return dev.pidl;
        if (auto it = paths.find (p); it != paths.end()) return it->second;
    }
    const String par = FtpSession::parent (p);
    const auto parentPidl = resolve (par);
    if (parentPidl.isEmpty()) return {};
    const String want = p.fromLastOccurrenceOf ("/", false, false);
    Com<IShellItem> pi;
    if (! itemFrom (parentPidl, &pi)) return {};
    MemoryBlock found;
    forChildren (pi.p, [&] (IShellItem* c)
    {
        const auto n = nameOf (c);
        const auto pd = pidlOf (c);
        const ScopedLock sl (lock);
        paths[FtpSession::join (par, n)] = pd;
        if (n == want) found = pd;
        return true;
    });
    return found;
}

void MtpSession::forget (const String& dir)
{
    const ScopedLock sl (lock);
    const String pre = dir.endsWithChar ('/') ? dir : dir + "/";
    for (auto it = paths.begin(); it != paths.end();)
        if (it->first.startsWith (pre)) it = paths.erase (it); else ++it;
}

bool MtpSession::list (const String& dir, std::vector<FtpEntry>& out, String& error)
{
    comInit();
    out.clear();
    const auto ps = resolve (dir);
    Com<IShellItem> it;
    if (ps.isEmpty() || ! itemFrom (ps, &it)) { error = tr ("Mobil nie je dostupný – je odomknutý a v režime Prenos súborov?"); return false; }
    forget (dir);
    const String d = dir.isEmpty() ? String ("/") : dir;
    forChildren (it.p, [&] (IShellItem* c)
    {
        FtpEntry e;
        e.name = nameOf (c);
        SFGAOF a = 0;
        c->GetAttributes (SFGAO_FOLDER | SFGAO_STREAM, &a);
        e.dir = (a & SFGAO_FOLDER) != 0 && (a & SFGAO_STREAM) == 0;
        Com<IShellItem2> i2;
        if (SUCCEEDED (c->QueryInterface (IID_PPV_ARGS (&i2))) && i2)
        {
            ULONGLONG sz = 0;
            if (! e.dir && SUCCEEDED (i2->GetUInt64 (kSize, &sz))) e.size = (int64) sz;
            FILETIME ft {};
            if (SUCCEEDED (i2->GetFileTime (kModified, &ft)))
            {
                ULARGE_INTEGER u; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
                e.mod = Time ((int64) ((u.QuadPart - 116444736000000000ULL) / 10000ULL));
            }
        }
        const ScopedLock sl (lock);
        paths[FtpSession::join (d, e.name)] = pidlOf (c);
        out.push_back (e);
        return true;
    });
    return true;
}

bool MtpSession::download (const String& remote, const File& local, std::atomic<bool>& cancel, std::atomic<int64>& done, String& error)
{
    if (cancel) return false;
    const auto ps = resolve (remote);
    Com<IShellItem> src, dst;
    local.getParentDirectory().createDirectory();
    if (ps.isEmpty() || ! itemFrom (ps, &src)) { error = tr ("Súbor v mobile sa nenašiel"); return false; }
    if (! itemFrom (local.getParentDirectory().getFullPathName(), &dst)) { error = tr ("Cieľový priečinok sa nedá otvoriť"); return false; }
    local.deleteFile();
    const bool ok = runOp ([&] (IFileOperation* op) { return op->CopyItem (src.p, dst.p, local.getFileName().toWideCharPointer(), nullptr); });
    if (ok) done += local.getSize(); else error = tr ("Kopírovanie z mobilu zlyhalo");
    return ok;
}

bool MtpSession::upload (const File& local, const String& remote, std::atomic<bool>& cancel, std::atomic<int64>& done, String& error)
{
    if (cancel) return false;
    const String dir = FtpSession::parent (remote);
    const auto ps = resolve (dir);
    Com<IShellItem> src, dst;
    if (! itemFrom (local.getFullPathName(), &src)) { error = tr ("Súbor sa nedá otvoriť"); return false; }
    if (ps.isEmpty() || ! itemFrom (ps, &dst)) { error = tr ("Priečinok v mobile sa nenašiel"); return false; }
    const bool ok = runOp ([&] (IFileOperation* op) { return op->CopyItem (src.p, dst.p, remote.fromLastOccurrenceOf ("/", false, false).toWideCharPointer(), nullptr); });
    forget (dir);
    if (ok) done += local.getSize(); else error = tr ("Kopírovanie do mobilu zlyhalo");
    return ok;
}

bool MtpSession::removeFile (const String& remote)
{
    const auto ps = resolve (remote);
    Com<IShellItem> it;
    if (ps.isEmpty() || ! itemFrom (ps, &it)) return false;
    const bool ok = runOp ([&] (IFileOperation* op) { return op->DeleteItem (it.p, nullptr); });
    forget (FtpSession::parent (remote));
    return ok;
}

bool MtpSession::removeDir (const String& remote) { return removeFile (remote); }

bool MtpSession::makeDir (const String& remote)
{
    const String dir = FtpSession::parent (remote);
    const auto ps = resolve (dir);
    Com<IShellItem> dst;
    if (ps.isEmpty() || ! itemFrom (ps, &dst)) return false;
    const bool ok = runOp ([&] (IFileOperation* op)
    {
        return op->NewItem (dst.p, FILE_ATTRIBUTE_DIRECTORY, remote.fromLastOccurrenceOf ("/", false, false).toWideCharPointer(), nullptr, nullptr);
    });
    forget (dir);
    return ok;
}

bool MtpSession::rename (const String& from, const String& to)
{
    const auto ps = resolve (from);
    Com<IShellItem> it;
    if (ps.isEmpty() || ! itemFrom (ps, &it)) return false;
    const bool ok = runOp ([&] (IFileOperation* op) { return op->RenameItem (it.p, to.fromLastOccurrenceOf ("/", false, false).toWideCharPointer(), nullptr); });
    forget (FtpSession::parent (from));
    return ok;
}

#else
namespace mtp
{
    std::vector<Device> devices() { return {}; }
    bool refresh() { return false; }
}
bool MtpSession::list (const String&, std::vector<FtpEntry>&, String& e) { e = "MTP"; return false; }
bool MtpSession::download (const String&, const File&, std::atomic<bool>&, std::atomic<int64>&, String&) { return false; }
bool MtpSession::upload (const File&, const String&, std::atomic<bool>&, std::atomic<int64>&, String&) { return false; }
bool MtpSession::removeFile (const String&) { return false; }
bool MtpSession::removeDir (const String&) { return false; }
bool MtpSession::makeDir (const String&) { return false; }
bool MtpSession::rename (const String&, const String&) { return false; }
#endif
}
