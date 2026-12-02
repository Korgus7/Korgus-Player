#pragma once
#include "Common.h"

namespace kp
{
// Ikony suborov a priecinkov z Windows (ako v Prieskumniku a TC), ulozene podla pripony.
// Na Linuxe vracia prazdny obrazok (pouziju sa jednoduche ikony).
namespace shellicons
{
    inline bool enabled = true;                       // nastavenie "winIcons"
    Image get (const File& f, const String& name, bool dir);   // f moze byt aj neexistujuci (FTP) – vtedy podla mena
}
}
