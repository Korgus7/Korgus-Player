#include "ShellIcons.h"

#ifdef _WIN32
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shellapi.h>
#endif

namespace kp
{
namespace shellicons
{
#ifdef _WIN32
namespace
{
    Image fromHICON (HICON h)
    {
        ICONINFO ii {};
        if (! GetIconInfo (h, &ii)) return {};
        Image out;
        BITMAP bm {};
        HBITMAP src = ii.hbmColor != nullptr ? ii.hbmColor : ii.hbmMask;
        if (GetObject (src, sizeof (bm), &bm) && bm.bmWidth > 0)
        {
            const int w = bm.bmWidth, hgt = ii.hbmColor != nullptr ? bm.bmHeight : bm.bmHeight / 2;
            BITMAPINFO bi {};
            bi.bmiHeader.biSize = sizeof (BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = w;
            bi.bmiHeader.biHeight = -hgt;   // zhora nadol
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            std::vector<uint32_t> px ((size_t) (w * hgt)), mask ((size_t) (w * hgt));
            HDC dc = GetDC (nullptr);
            const bool okC = ii.hbmColor != nullptr && GetDIBits (dc, ii.hbmColor, 0, (UINT) hgt, px.data(), &bi, DIB_RGB_COLORS) != 0;
            const bool okM = ii.hbmMask != nullptr && GetDIBits (dc, ii.hbmMask, 0, (UINT) hgt, mask.data(), &bi, DIB_RGB_COLORS) != 0;
            ReleaseDC (nullptr, dc);
            if (okC)
            {
                bool hasAlpha = false;
                for (auto p : px) if ((p >> 24) != 0) { hasAlpha = true; break; }
                out = Image (Image::ARGB, w, hgt, true);
                for (int y = 0; y < hgt; ++y)
                    for (int x = 0; x < w; ++x)
                    {
                        const uint32_t p = px[(size_t) (y * w + x)];
                        uint8 a = (uint8) (p >> 24);
                        if (! hasAlpha) a = okM && (mask[(size_t) (y * w + x)] & 0xffffff) != 0 ? 0 : 255;
                        out.setPixelAt (x, y, Colour ((uint8) (p >> 16), (uint8) (p >> 8), (uint8) p, a));
                    }
            }
        }
        if (ii.hbmColor) DeleteObject (ii.hbmColor);
        if (ii.hbmMask) DeleteObject (ii.hbmMask);
        return out;
    }

    std::map<String, Image>& cache() { static std::map<String, Image> c; return c; }
}

Image get (const File& f, const String& name, bool dir)
{
    const String ext = dir ? String() : name.fromLastOccurrenceOf (".", false, false).toLowerCase();
    // programy, odkazy a ikony maju kazdy vlastnu ikonu – podla celej cesty
    const bool drive = dir && f != File() && f.getParentDirectory() == f;   // disk C:\ ma vlastnu ikonu
    const bool own = (drive || (! dir && (ext == "exe" || ext == "lnk" || ext == "ico" || ext == "url" || ext == "cur" || ext == "msc")
                     && f.existsAsFile()));
    const String key = own ? f.getFullPathName().toLowerCase() : dir ? String ("<dir>") : "." + ext;
    auto& c = cache();
    if (auto it = c.find (key); it != c.end()) return it->second;
    if (c.size() > 3000) c.clear();

    SHFILEINFOW sfi {};
    UINT flags = SHGFI_ICON | SHGFI_LARGEICON;
    String path;
    DWORD attr = FILE_ATTRIBUTE_NORMAL;
    if (own) path = f.getFullPathName();
    else
    {
        flags |= SHGFI_USEFILEATTRIBUTES;
        if (dir) { path = "folder"; attr = FILE_ATTRIBUTE_DIRECTORY; }
        else path = "subor." + ext;
    }
    Image img;
    if (SHGetFileInfoW (path.toWideCharPointer(), attr, &sfi, sizeof (sfi), flags) != 0 && sfi.hIcon != nullptr)
    {
        img = fromHICON (sfi.hIcon);
        DestroyIcon (sfi.hIcon);
    }
    c[key] = img;
    return img;
}
#else
Image get (const File&, const String&, bool) { return {}; }
#endif
}
}
