#include "HeifImage.h"

#if JUCE_WINDOWS && KP_HAS_HEIF
 #include "HeifData.h"
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace kp::heif
{
bool isHeif (const File& f)
{
    const auto e = f.getFileExtension().toLowerCase();
    return e == ".heic" || e == ".heif" || e == ".hif";
}

#if JUCE_WINDOWS && KP_HAS_HEIF
namespace
{
    // Minimálne rozhranie libheif (heif.h) – DLL sa načíta až za behu, preto bez hlavičky a bez linkovania.
    struct heif_context; struct heif_image_handle; struct heif_image;
    struct heif_error { int code; int subcode; const char* message; };
    using heif_item_id = uint32_t;
    constexpr int colorspaceRGB = 1, chromaRGBA = 11, channelInterleaved = 10;

    struct Api
    {
        HMODULE dll = nullptr;
        heif_error (*init) (void*) = nullptr;
        heif_context* (*contextAlloc)() = nullptr;
        void (*contextFree) (heif_context*) = nullptr;
        heif_error (*readFromMemory) (heif_context*, const void*, size_t, const void*) = nullptr;
        heif_error (*primaryHandle) (heif_context*, heif_image_handle**) = nullptr;
        int (*handleWidth) (const heif_image_handle*) = nullptr;
        int (*handleHeight) (const heif_image_handle*) = nullptr;
        int (*numThumbs) (const heif_image_handle*) = nullptr;
        int (*thumbIds) (const heif_image_handle*, heif_item_id*, int) = nullptr;
        heif_error (*thumb) (const heif_image_handle*, heif_item_id, heif_image_handle**) = nullptr;
        heif_error (*decode) (const heif_image_handle*, heif_image**, int, int, const void*) = nullptr;
        const uint8_t* (*plane) (const heif_image*, int, int*) = nullptr;
        int (*imageWidth) (const heif_image*, int) = nullptr;
        int (*imageHeight) (const heif_image*, int) = nullptr;
        void (*imageRelease) (const heif_image*) = nullptr;
        void (*handleRelease) (const heif_image_handle*) = nullptr;
        bool ok = false;

        template <typename F> bool get (F& fn, const char* name)
        {
            fn = reinterpret_cast<F> (reinterpret_cast<void*> (GetProcAddress (dll, name)));
            return fn != nullptr;
        }

        Api()
        {
            // DLL z programu rozbaliť do %LOCALAPPDATA%\Korgus Player\heif\<veľkosť> (nová verzia = nový priečinok)
            const auto dir = File::getSpecialLocation (File::windowsLocalAppData).getChildFile ("Korgus Player")
                                 .getChildFile ("heif").getChildFile (String ((int) HeifData::heif_dllSize) + "_" + String ((int) HeifData::libde265_dllSize));
            auto put = [&dir] (const char* name, const char* data, int size)
            {
                auto f = dir.getChildFile (name);
                if (f.getSize() != (int64) size)
                {
                    dir.createDirectory();
                    auto tmp = f.getSiblingFile (String (name) + ".tmp" + String (Random::getSystemRandom().nextInt (100000)));
                    if (! tmp.replaceWithData (data, (size_t) size) || ! tmp.moveFileTo (f)) tmp.deleteFile();
                }
                return f.getSize() == (int64) size;
            };
            if (! put ("libde265.dll", HeifData::libde265_dll, HeifData::libde265_dllSize)
                || ! put ("heif.dll", HeifData::heif_dll, HeifData::heif_dllSize))
                return;
            // libde265.dll najprv, aby ju heif.dll našla; LOAD_WITH_ALTERED_SEARCH_PATH hľadá závislosti v tom istom priečinku
            LoadLibraryExW (dir.getChildFile ("libde265.dll").getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
            dll = LoadLibraryExW (dir.getChildFile ("heif.dll").getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
            if (dll == nullptr) return;
            get (init, "heif_init");   // od libheif 1.13, nepovinné
            ok = get (contextAlloc, "heif_context_alloc") && get (contextFree, "heif_context_free")
              && get (readFromMemory, "heif_context_read_from_memory_without_copy")
              && get (primaryHandle, "heif_context_get_primary_image_handle")
              && get (handleWidth, "heif_image_handle_get_width") && get (handleHeight, "heif_image_handle_get_height")
              && get (numThumbs, "heif_image_handle_get_number_of_thumbnails")
              && get (thumbIds, "heif_image_handle_get_list_of_thumbnail_IDs")
              && get (thumb, "heif_image_handle_get_thumbnail")
              && get (decode, "heif_decode_image") && get (plane, "heif_image_get_plane_readonly")
              && get (imageWidth, "heif_image_get_width") && get (imageHeight, "heif_image_get_height")
              && get (imageRelease, "heif_image_release") && get (handleRelease, "heif_image_handle_release");
            if (ok && init != nullptr) init (nullptr);
        }
    };

    Api& api()
    {
        static Api a;   // C++11: vlákna-bezpečná inicializácia
        return a;
    }

    Image decodeHandle (Api& a, const heif_image_handle* h)
    {
        heif_image* img = nullptr;
        if (a.decode (h, &img, colorspaceRGB, chromaRGBA, nullptr).code != 0 || img == nullptr) return {};
        int stride = 0;
        const uint8_t* p = a.plane (img, channelInterleaved, &stride);
        const int w = a.imageWidth (img, channelInterleaved), hh = a.imageHeight (img, channelInterleaved);
        Image out;
        if (p != nullptr && w > 0 && hh > 0)
        {
            out = Image (Image::ARGB, w, hh, false, SoftwareImageType());
            Image::BitmapData bd (out, Image::BitmapData::writeOnly);
            for (int y = 0; y < hh; ++y)
            {
                const uint8_t* s = p + (size_t) y * (size_t) stride;
                for (int x = 0; x < w; ++x, s += 4)
                {
                    auto* px = reinterpret_cast<PixelARGB*> (bd.getPixelPointer (x, y));
                    px->setARGB (s[3], s[0], s[1], s[2]);
                    if (s[3] != 255) px->premultiply();
                }
            }
        }
        a.imageRelease (img);
        return out;
    }
}

bool available() { return api().ok; }

Image load (const File& f, int maxSide, int& origW, int& origH)
{
    auto& a = api();
    if (! a.ok || ! isHeif (f)) return {};
    MemoryBlock data;
    if (! f.loadFileAsData (data) || data.getSize() < 16) return {};

    Image result;
    auto* ctx = a.contextAlloc();
    if (ctx == nullptr) return {};
    heif_image_handle* h = nullptr;
    if (a.readFromMemory (ctx, data.getData(), data.getSize(), nullptr).code == 0
        && a.primaryHandle (ctx, &h).code == 0 && h != nullptr)
    {
        origW = a.handleWidth (h);
        origH = a.handleHeight (h);
        // malý náhľad: vložený náhľad zo súboru (iPhone ~ 320 px), ak stačí – oveľa rýchlejšie
        if (maxSide > 0 && a.numThumbs (h) > 0)
        {
            heif_item_id id = 0;
            heif_image_handle* th = nullptr;
            if (a.thumbIds (h, &id, 1) == 1 && a.thumb (h, id, &th).code == 0 && th != nullptr)
            {
                if (jmax (a.handleWidth (th), a.handleHeight (th)) >= maxSide * 3 / 4) result = decodeHandle (a, th);
                a.handleRelease (th);
            }
        }
        if (! result.isValid()) result = decodeHandle (a, h);
        a.handleRelease (h);
    }
    a.contextFree (ctx);

    if (result.isValid() && maxSide > 0 && jmax (result.getWidth(), result.getHeight()) > maxSide)
    {
        const double s = (double) maxSide / jmax (result.getWidth(), result.getHeight());
        result = result.rescaled (jmax (1, roundToInt (result.getWidth() * s)), jmax (1, roundToInt (result.getHeight() * s)),
                                  Graphics::highResamplingQuality);
    }
    return result;
}
#else
bool available() { return false; }
Image load (const File&, int, int&, int&) { return {}; }
#endif
}
