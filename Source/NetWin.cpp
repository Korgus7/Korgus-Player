#include "NetWin.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <winsock2.h>
 #include <ws2tcpip.h>
 #include <windows.h>
 #include <iphlpapi.h>
 #include <icmpapi.h>
 #include <lm.h>
 #include <shellapi.h>
 #include <winioctl.h>
 #include <setupapi.h>
 #include <cfgmgr32.h>
 #include <vector>
 #include <mutex>
#else
 #include <arpa/inet.h>
 #include <netdb.h>
 #include <ifaddrs.h>
 #include <netinet/in.h>
 #include <sys/socket.h>
#endif
#include <cstdio>
#include <cstring>

namespace kp::netwin
{
#ifdef _WIN32
namespace
{
    std::string toUtf8 (const wchar_t* w)
    {
        if (w == nullptr || *w == 0) return {};
        const int n = WideCharToMultiByte (CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
        std::string s ((size_t) (n > 0 ? n - 1 : 0), '\0');
        if (n > 1) WideCharToMultiByte (CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
        return s;
    }
    IPAddr toNet (uint32_t ip) { return htonl (ip); }
}

void init()
{
    static std::once_flag once;
    std::call_once (once, [] { WSADATA d; WSAStartup (MAKEWORD (2, 2), &d); });
}

bool ping (uint32_t ip, int timeoutMs)
{
    HANDLE h = IcmpCreateFile();
    if (h == INVALID_HANDLE_VALUE) return false;
    char data[8] = "korgus";
    char reply[sizeof (ICMP_ECHO_REPLY) + 64] = {};
    const DWORD n = IcmpSendEcho (h, toNet (ip), data, (WORD) sizeof (data), nullptr, reply, sizeof (reply), (DWORD) timeoutMs);
    IcmpCloseHandle (h);
    return n > 0 && ((PICMP_ECHO_REPLY) reply)->Status == IP_SUCCESS;
}

bool mac (uint32_t ip, std::string& out)
{
    ULONG m[2] = {};
    ULONG len = 6;
    if (SendARP (toNet (ip), 0, m, &len) != NO_ERROR || len < 6) return false;
    const auto* b = (const unsigned char*) m;
    char buf[32];
    std::snprintf (buf, sizeof (buf), "%02X:%02X:%02X:%02X:%02X:%02X", b[0], b[1], b[2], b[3], b[4], b[5]);
    out = buf;
    return true;
}

std::string hostName (uint32_t ip)
{
    init();
    sockaddr_in sa {};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = toNet (ip);
    wchar_t host[NI_MAXHOST] = {};
    if (GetNameInfoW ((const sockaddr*) &sa, sizeof (sa), host, NI_MAXHOST, nullptr, 0, NI_NAMEREQD) == 0)
        return toUtf8 (host);
    return {};
}

std::vector<std::string> shares (uint32_t ip)
{
    std::vector<std::string> v;
    char a[32];
    std::snprintf (a, sizeof (a), "\\\\%u.%u.%u.%u", (ip >> 24) & 255, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
    wchar_t server[32] = {};
    MultiByteToWideChar (CP_ACP, 0, a, -1, server, 32);
    LPBYTE buf = nullptr;
    DWORD read = 0, total = 0, resume = 0;
    if (NetShareEnum (server, 1, &buf, MAX_PREFERRED_LENGTH, &read, &total, &resume) == NERR_Success && buf != nullptr)
    {
        auto* s = (SHARE_INFO_1*) buf;
        for (DWORD i = 0; i < read; ++i)
            if ((s[i].shi1_type & 0xff) == STYPE_DISKTREE || (s[i].shi1_type & 0xff) == STYPE_PRINTQ)
            {
                std::string n = toUtf8 (s[i].shi1_netname);
                if (! n.empty() && n.back() != '$') v.push_back (((s[i].shi1_type & 0xff) == STYPE_PRINTQ ? "*" : "") + n);
            }
        NetApiBufferFree (buf);
    }
    return v;
}

std::vector<std::string> localIPv4()
{
    std::vector<std::string> v;
    ULONG len = 15000;
    std::vector<unsigned char> buf (len);
    if (GetAdaptersAddresses (AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                              (PIP_ADAPTER_ADDRESSES) buf.data(), &len) == ERROR_BUFFER_OVERFLOW)
    {
        buf.resize (len);
        if (GetAdaptersAddresses (AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                  (PIP_ADAPTER_ADDRESSES) buf.data(), &len) != NO_ERROR) return v;
    }
    for (auto* a = (PIP_ADAPTER_ADDRESSES) buf.data(); a != nullptr; a = a->Next)
    {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (auto* u = a->FirstUnicastAddress; u != nullptr; u = u->Next)
        {
            const auto* sa = (const sockaddr_in*) u->Address.lpSockaddr;
            const uint32_t ip = ntohl (sa->sin_addr.s_addr);
            char b[32];
            std::snprintf (b, sizeof (b), "%u.%u.%u.%u", (ip >> 24) & 255, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
            v.push_back (b);
        }
    }
    return v;
}
#else
// mimo Windows (len na skúšanie): bez pingu a MAC
void init() {}
bool ping (uint32_t, int) { return false; }
bool mac (uint32_t, std::string&) { return false; }
std::string hostName (uint32_t ip)
{
    sockaddr_in sa {};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl (ip);
    char host[NI_MAXHOST] = {};
    if (getnameinfo ((const sockaddr*) &sa, sizeof (sa), host, NI_MAXHOST, nullptr, 0, NI_NAMEREQD) == 0) return host;
    return {};
}
std::vector<std::string> shares (uint32_t) { return {}; }
std::vector<std::string> localIPv4()
{
    std::vector<std::string> v;
    ifaddrs* ifa = nullptr;
    if (getifaddrs (&ifa) != 0) return v;
    for (auto* i = ifa; i != nullptr; i = i->ifa_next)
        if (i->ifa_addr != nullptr && i->ifa_addr->sa_family == AF_INET)
        {
            char b[INET_ADDRSTRLEN];
            inet_ntop (AF_INET, &((sockaddr_in*) i->ifa_addr)->sin_addr, b, sizeof (b));
            if (std::strcmp (b, "127.0.0.1") != 0) v.push_back (b);
        }
    freeifaddrs (ifa);
    return v;
}
#endif

#ifdef _WIN32
static std::wstring wide (const std::string& u)
{
    if (u.empty()) return {};
    const int n = MultiByteToWideChar (CP_UTF8, 0, u.c_str(), (int) u.size(), nullptr, 0);
    std::wstring w ((size_t) n, L'\0');
    MultiByteToWideChar (CP_UTF8, 0, u.c_str(), (int) u.size(), w.data(), n);
    return w;
}
bool runElevated (const std::string& exe, const std::string& args, int waitMs)
{
    const auto e = wide (exe), a = wide (args);
    SHELLEXECUTEINFOW sei {};
    sei.cbSize = sizeof (sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = e.c_str();
    sei.lpParameters = a.c_str();
    sei.nShow = SW_HIDE;
    if (! ShellExecuteExW (&sei) || sei.hProcess == nullptr) return false;   // zamietnute v UAC
    WaitForSingleObject (sei.hProcess, (DWORD) waitMs);
    DWORD code = 1;
    GetExitCodeProcess (sei.hProcess, &code);
    CloseHandle (sei.hProcess);
    return code == 0;
}
double processAgeMs()
{
    FILETIME c, e, k, u, now;
    if (! GetProcessTimes (GetCurrentProcess(), &c, &e, &k, &u)) return 0;
    GetSystemTimeAsFileTime (&now);
    const auto t = [] (const FILETIME& f) { return ((unsigned long long) f.dwHighDateTime << 32) | f.dwLowDateTime; };
    return (double) (t (now) - t (c)) / 10000.0;
}
int driveKind (char letter)
{
    const wchar_t root[] = { (wchar_t) letter, L':', L'\\', 0 };
    const UINT t = GetDriveTypeW (root);
    if (t == DRIVE_REMOVABLE) return 1;
    if (t == DRIVE_CDROM) return 2;
    if (t == DRIVE_REMOTE) return 3;
    if (t != DRIVE_FIXED) return 0;
    // externý USB disk sa hlási ako pevný – rozhoduje zbernica
    const wchar_t vol[] = { L'\\', L'\\', L'.', L'\\', (wchar_t) letter, L':', 0 };
    HANDLE h = CreateFileW (vol, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 0;
    STORAGE_PROPERTY_QUERY q {};
    q.PropertyId = StorageDeviceProperty;
    q.QueryType = PropertyStandardQuery;
    BYTE buf[1024] {};
    DWORD got = 0;
    int kind = 0;
    if (DeviceIoControl (h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof (q), buf, sizeof (buf), &got, nullptr)
        && got >= sizeof (STORAGE_DEVICE_DESCRIPTOR) && ((STORAGE_DEVICE_DESCRIPTOR*) buf)->BusType == BusTypeUsb)
        kind = 1;
    CloseHandle (h);
    return kind;
}

int ejectDrive (char letter)
{
    static const GUID diskGuid = { 0x53f56307, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };   // GUID_DEVINTERFACE_DISK
    const wchar_t vol[] = { L'\\', L'\\', L'.', L'\\', (wchar_t) letter, L':', 0 };
    HANDLE h = CreateFileW (vol, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 1;
    STORAGE_DEVICE_NUMBER sdn {};
    DWORD got = 0;
    const BOOL ok = DeviceIoControl (h, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &sdn, sizeof (sdn), &got, nullptr);
    CloseHandle (h);
    if (! ok) return 1;
    // disk s tým istým číslom → jeho rodič (USB zariadenie) sa odpojí
    HDEVINFO di = SetupDiGetClassDevsW (&diskGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (di == INVALID_HANDLE_VALUE) return 1;
    DEVINST inst = 0;
    for (DWORD i = 0; inst == 0; ++i)
    {
        SP_DEVICE_INTERFACE_DATA ifd {};
        ifd.cbSize = sizeof (ifd);
        if (! SetupDiEnumDeviceInterfaces (di, nullptr, &diskGuid, i, &ifd)) break;
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW (di, &ifd, nullptr, 0, &need, nullptr);
        if (need == 0) continue;
        std::vector<BYTE> b (need);
        auto* det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W*) b.data();
        det->cbSize = sizeof (SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA dd {};
        dd.cbSize = sizeof (dd);
        if (! SetupDiGetDeviceInterfaceDetailW (di, &ifd, det, need, nullptr, &dd)) continue;
        HANDLE hd = CreateFileW (det->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (hd == INVALID_HANDLE_VALUE) continue;
        STORAGE_DEVICE_NUMBER n2 {};
        if (DeviceIoControl (hd, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &n2, sizeof (n2), &got, nullptr)
            && n2.DeviceNumber == sdn.DeviceNumber && n2.DeviceType == sdn.DeviceType)
            inst = dd.DevInst;
        CloseHandle (hd);
    }
    SetupDiDestroyDeviceInfoList (di);
    if (inst == 0) return 1;
    DEVINST parent = 0;
    if (CM_Get_Parent (&parent, inst, 0) != CR_SUCCESS) parent = inst;
    for (int t = 0; t < 3; ++t)
    {
        PNP_VETO_TYPE veto = PNP_VetoTypeUnknown;
        wchar_t name[MAX_PATH] {};
        if (CM_Request_Device_EjectW (parent, &veto, name, MAX_PATH, 0) == CR_SUCCESS && veto == PNP_VetoTypeUnknown) return 0;
        Sleep (400);
    }
    return 2;
}
#else
bool runElevated (const std::string&, const std::string&, int) { return false; }
double processAgeMs() { return 0; }
int driveKind (char) { return 0; }
int ejectDrive (char) { return 1; }
#endif

#ifdef _WIN32
namespace
{
    struct KpDropFiles { DWORD pFiles; POINT pt; BOOL fNC; BOOL fWide; };   // = DROPFILES
    UINT dropEffectFormat() { return RegisterClipboardFormatW (L"Preferred DropEffect"); }

    bool openClip (HWND h)
    {
        for (int i = 0; i < 10; ++i)   // schránku môže mať chvíľu otvorenú iný program
        {
            if (OpenClipboard (h)) return true;
            Sleep (20);
        }
        return false;
    }
}

bool setClipboardFiles (void* hwnd, const std::vector<std::string>& paths, bool cut)
{
    if (paths.empty() || ! openClip ((HWND) hwnd)) return false;
    EmptyClipboard();
    std::wstring all;
    for (auto& p : paths) { all += wide (p); all.push_back (L'\0'); }
    all.push_back (L'\0');
    bool ok = false;
    if (HGLOBAL h = GlobalAlloc (GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof (KpDropFiles) + all.size() * sizeof (wchar_t)))
    {
        auto* df = (KpDropFiles*) GlobalLock (h);
        df->pFiles = sizeof (KpDropFiles);
        df->fWide = TRUE;
        std::memcpy ((char*) df + sizeof (KpDropFiles), all.data(), all.size() * sizeof (wchar_t));
        GlobalUnlock (h);
        ok = SetClipboardData (CF_HDROP, h) != nullptr;
        if (! ok) GlobalFree (h);
    }
    if (HGLOBAL he = GlobalAlloc (GMEM_MOVEABLE, sizeof (DWORD)))
    {
        *(DWORD*) GlobalLock (he) = cut ? 2u : 5u;   // DROPEFFECT_MOVE : COPY | LINK
        GlobalUnlock (he);
        if (SetClipboardData (dropEffectFormat(), he) == nullptr) GlobalFree (he);
    }
    CloseClipboard();
    return ok;
}

bool getClipboardFiles (std::vector<std::string>& out, bool& cut)
{
    out.clear();
    cut = false;
    if (! IsClipboardFormatAvailable (CF_HDROP) || ! openClip (nullptr)) return false;
    if (HANDLE h = GetClipboardData (CF_HDROP))
    {
        const auto hd = (HDROP) h;
        const UINT n = DragQueryFileW (hd, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < n; ++i)
        {
            const UINT len = DragQueryFileW (hd, i, nullptr, 0);
            std::vector<wchar_t> w ((size_t) len + 1, L'\0');
            DragQueryFileW (hd, i, w.data(), len + 1);
            out.push_back (toUtf8 (w.data()));
        }
    }
    if (HANDLE he = GetClipboardData (dropEffectFormat()))
        if (auto* p = (DWORD*) GlobalLock (he)) { cut = (*p & 2u) != 0; GlobalUnlock (he); }
    CloseClipboard();
    return ! out.empty();
}

void clearClipboard (void* hwnd)
{
    if (openClip ((HWND) hwnd)) { EmptyClipboard(); CloseClipboard(); }
}
void allowForegroundForAny() { AllowSetForegroundWindow (ASFW_ANY); }

void forceForeground (void* hwnd)
{
    const auto w = (HWND) hwnd;
    if (w == nullptr) return;
    if (IsIconic (w)) ShowWindow (w, SW_RESTORE);
    // Windows bráni oknu na pozadí prísť dopredu – na chvíľu sa pripojiť k vláknu okna, ktoré je vpredu
    const DWORD fg = GetWindowThreadProcessId (GetForegroundWindow(), nullptr);
    const DWORD me = GetCurrentThreadId();
    const bool attach = fg != 0 && fg != me && AttachThreadInput (fg, me, TRUE);
    BringWindowToTop (w);
    SetForegroundWindow (w);
    SetActiveWindow (w);
    if (attach) AttachThreadInput (fg, me, FALSE);
}
#else
void allowForegroundForAny() {}
void forceForeground (void*) {}
bool setClipboardFiles (void*, const std::vector<std::string>&, bool) { return false; }
bool getClipboardFiles (std::vector<std::string>& p, bool& c) { p.clear(); c = false; return false; }
void clearClipboard (void*) {}
#endif
}
