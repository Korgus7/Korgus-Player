# Korgus Player

**Fast media browser for Windows – images, audio, video and file sorting in one app. Free.**

Folder tree, thumbnail grid, image preview (JPG, PNG, GIF, SVG, HEIC, RAW…), video playback (libmpv), audio (WAV, FLAC, MP3, OGG, REX…) and MIDI, and sorting files into folders with keys 1–9.

[Download for Windows](https://github.com/Korgus7/Korgus-Download/raw/main/player/KorgusPlayer-Setup.exe)

![Korgus Player](https://raw.githubusercontent.com/Korgus7/Korgus-Download/main/player/img/grid_en.jpg)

Rýchly multimediálny prehliadač pre Windows (JUCE 8, C++): strom priečinkov, mriežka náhľadov,
ukážka obrázkov (JPG, PNG, GIF, SVG a cez Windows BMP, TIFF, WebP, ICO, HEIC, RAW…), prehrávanie videí (libmpv-2.dll vedľa programu), zvuku (WAV, W64, AIFF/AIFC, FLAC, OGG, MP3, WMA, REX: .rx2/.rex/.rcy)
a MIDI (cez syntetizátor Windows) a triedenie súborov klávesmi.

## Ovládanie
| Kláves | Akcia |
|---|---|
| Šípky, PageUp/PageDown, Home/End | listovanie |
| Enter, dvojklik | otvorí priečinok, obrázok na celú obrazovku, iný súbor v predvolenom programe |
| V | mriežka / zoznam |
| F11 | obrázok na celú obrazovku (Esc späť) |
| Backspace, Alt+↑ | o priečinok vyššie |
| 1–9 | presun označeného súboru do cieľového priečinka |
| Ctrl+1–9 | aktuálny priečinok nastaví ako cieľ |
| Ctrl+Z | vráti posledný presun |
| Medzerník | prehrať / zastaviť zvuk |
| Ctrl+klik, Shift+klik, Shift+šípky, Ctrl+A | označenie viacerých súborov (Esc zruší) |
| Ťahanie myšou | skopíruje súbory do iného programu (DAW, Prieskumník) |
| Del | presun do koša |
| F2 | premenovanie |
| Na celej obrazovke: koliesko, +/−, 0, dvojklik, ťahanie | priblíženie, celý obrázok, 100 %, posun |
| F5 | obnoviť |

Ciele 1–9 sa dajú nastaviť aj klikom na spodnej lište (pravý klik = zrušiť).

## Zostavenie
Push do `main` spustí `build-windows.yml`. Hotový `Korgus Player.exe` a `version.txt` sú vo vetve `build`.
Lokálne: `cmake -B build -DJUCE_DIR=<cesta k JUCE>` a `cmake --build build --config Release`.

## Knižnice tretích strán
- [VelociLoops](https://github.com/kunitoki/VelociLoops) – čítanie REX2/REX/RCY (public domain), v `ThirdParty/VelociLoops`.

## Licencia / License

Zadarmo na používanie. Program aj kód smieš upravovať a šíriť, ale len zadarmo, bez reklám,
s uvedením autora (cami.sk) a pod rovnakou licenciou. Predaj je zakázaný – podrobnosti v [LICENSE](LICENSE).

Free to use. You may modify and share the program and its code, but only free of charge, without ads,
crediting the author (cami.sk) and under the same licence. Selling is not allowed – see [LICENSE](LICENSE).

Stiahnutie / Download: https://cami.sk/korgusplayer
