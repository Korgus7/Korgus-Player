#pragma once
#include "Common.h"

// Fotky HEIC / HEIF (iPhone) vlastným dekodérom libheif + libde265 (LGPL, ako samostatné DLL).
// DLL sú zabalené v programe a pri prvom použití sa rozbalia do %LOCALAPPDATA%\Korgus Player\heif.
// Funguje bez rozšírení HEIF/HEVC z Microsoft Store. Mimo Windows alebo bez DLL vracia prázdny obrázok.
namespace kp::heif
{
    bool isHeif (const File& f);   // .heic / .heif
    // Obrázok zmenšený na maxSide (0 = plné rozlíšenie), už otočený podľa záznamu v súbore.
    // Pre malé náhľady použije vložený náhľad zo súboru, ak je dosť veľký.
    Image load (const File& f, int maxSide, int& origW, int& origH);
    bool available();               // dekodér sa podarilo načítať
}
