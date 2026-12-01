#include "MidiRender.h"
#define TSF_IMPLEMENTATION
#include "tsf.h"

namespace kp::midirender
{
static const char* bankUrl = "https://raw.githubusercontent.com/Korgus7/Korgus-Download/main/player/GeneralUser-GS.sf2";

File soundBank()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Korgus Player").getChildFile ("GeneralUser-GS.sf2");
}

bool hasBank() { return soundBank().getSize() > 1000000; }

void downloadBank (std::function<void (String)> done)
{
    Thread::launch ([done]
    {
        String err;
        const auto dst = soundBank();
        dst.getParentDirectory().createDirectory();
        const auto tmp = dst.getSiblingFile ("GeneralUser-GS.sf2.part");
        tmp.deleteFile();
        int status = 0;
        if (auto in = URL (bankUrl).createInputStream (URL::InputStreamOptions (URL::ParameterHandling::inAddress)
                                                           .withConnectionTimeoutMs (15000).withStatusCode (&status)))
        {
            {
                FileOutputStream os (tmp);
                if (! os.openedOk()) err = tr ("Zvukovú banku sa nedá uložiť.");
                else os.writeFromInputStream (*in, -1);
            }
            if (err.isEmpty() && (tmp.getSize() < 1000000 || ! tmp.moveFileTo (dst))) err = tr ("Zvukovú banku sa nepodarilo stiahnuť.");
        }
        else err = tr ("Zvukovú banku sa nepodarilo stiahnuť (skontroluj internet).");
        tmp.deleteFile();
        MessageManager::callAsync ([done, err] { done (err); });
    });
}

bool render (const MidiMessageSequence& seq, double from, double to, const File& outWav, String& error)
{
    MemoryBlock bank;
    if (! soundBank().loadFileAsData (bank) || bank.getSize() < 1000000) { error = tr ("Chýba zvuková banka."); return false; }
    tsf* t = tsf_load_memory (bank.getData(), (int) bank.getSize());
    if (t == nullptr) { error = tr ("Zvukovú banku sa nedá načítať."); return false; }

    constexpr int sr = 44100;
    tsf_set_output (t, TSF_STEREO_INTERLEAVED, sr, -3.0f);
    for (int ch = 0; ch < 16; ++ch) tsf_channel_set_presetnumber (t, ch, 0, ch == 9);   // kanál 10 = bicie
    tsf_set_max_voices (t, 256);

    std::vector<float> out;   // prekladané L R
    const double tail = 1.5;  // doznievanie po konci výrezu
    out.reserve ((size_t) ((to - from + tail) * sr * 2) + 1024);
    double cur = from;
    auto renderUntil = [&] (double time)
    {
        int frames = (int) ((time - cur) * sr);
        if (frames <= 0) return;
        cur += (double) frames / sr;
        while (frames > 0)
        {
            const int n = jmin (frames, 4096);
            const size_t at = out.size();
            out.resize (at + (size_t) n * 2);
            tsf_render_float (t, out.data() + at, n, 0);
            frames -= n;
        }
    };
    auto apply = [&] (const MidiMessage& m, bool notes)
    {
        const int ch = m.getChannel() - 1;
        if (ch < 0 || ch > 15) return;
        if (m.isProgramChange()) tsf_channel_set_presetnumber (t, ch, m.getProgramChangeNumber(), ch == 9);
        else if (m.isController()) tsf_channel_midi_control (t, ch, m.getControllerNumber(), m.getControllerValue());
        else if (m.isPitchWheel()) tsf_channel_set_pitchwheel (t, ch, m.getPitchWheelValue());
        else if (notes && m.isNoteOn()) tsf_channel_note_on (t, ch, m.getNoteNumber(), m.getFloatVelocity());
        else if (notes && m.isNoteOff()) tsf_channel_note_off (t, ch, m.getNoteNumber());
    };
    for (int i = 0; i < seq.getNumEvents(); ++i)
    {
        const auto& m = seq.getEventPointer (i)->message;
        const double ts = m.getTimeStamp();
        if (ts < from) { apply (m, false); continue; }   // nástroje a ovládače pred výrezom, bez nôt
        if (ts >= to) break;
        renderUntil (ts);
        apply (m, true);
    }
    renderUntil (to);
    tsf_note_off_all (t);
    renderUntil (to + tail);
    tsf_close (t);

    const int frames = (int) (out.size() / 2);
    if (frames < 64) { error = tr ("Výrez je prázdny."); return false; }
    AudioBuffer<float> buf (2, frames);
    for (int i = 0; i < frames; ++i) { buf.setSample (0, i, out[(size_t) i * 2]); buf.setSample (1, i, out[(size_t) i * 2 + 1]); }
    const float peak = buf.getMagnitude (0, frames);
    if (peak > 0.98f) buf.applyGain (0.98f / peak);   // bez skreslenia
    const int fade = jmin (frames / 4, (int) (sr * 0.003));
    for (int c = 0; c < 2; ++c) buf.applyGainRamp (c, 0, fade, 0.0f, 1.0f);
    outWav.deleteFile();
    std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (outWav);
    WavAudioFormat wav;
    auto w = wav.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (16));
    const bool ok = w != nullptr && w->writeFromAudioSampleBuffer (buf, 0, frames);
    w.reset();
    if (! ok) { outWav.deleteFile(); error = tr ("WAV sa nedá uložiť."); return false; }
    return true;
}
}
