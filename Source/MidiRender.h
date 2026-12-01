#pragma once
#include "Common.h"

namespace kp::midirender
{
    // Zvuková banka General MIDI (GeneralUser GS, voľná licencia) – stiahne sa pri prvom ukladaní MIDI do WAV
    File soundBank();
    bool hasBank();
    void downloadBank (std::function<void (String error)> done);   // na pozadí, done na hlavnom vlákne
    // Vyrenderuje úsek MIDI (časy v sekundách) do WAV 44,1 kHz stereo; synchronne
    bool render (const MidiMessageSequence& seq, double from, double to, const File& outWav, String& error);
}
