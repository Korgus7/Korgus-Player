#include "PreviewPane.h"
#include "MidiRender.h"
#include "ExtraFormats.h"
#include "FormatInfo.h"
#include "WinImaging.h"
#include "ImageEdit.h"
#include "AudioTags.h"

namespace kp
{
static String timeText (double s)
{
    const int t = (int) s;
    return String (t / 60) + ":" + String (t % 60).paddedLeft ('0', 2);
}

PreviewPane::PreviewPane (ThumbCache& t, ImageCache& ic, AudioPlayer& p) : thumbs (t), images (ic), player (p)
{
    registerAllFormats (formats);
    wave.addChangeListener (this);

    openWithButton.setButtonText (tr ("Otvoriť v…"));
    openWithButton.setTooltip (tr ("Otvoriť súbor v inom programe"));
    openWithButton.onClick = [this] { showOpenWithMenu(); };
    addChildComponent (openWithButton);

    for (auto* b : { &rotL, &rotR, &resizeB, &editB })
    {
        b->background = true;
        b->setWantsKeyboardFocus (false);
        addChildComponent (*b);
    }
    rotL.onClick = [this] { if (onRotate) onRotate (false); };
    rotR.onClick = [this] { if (onRotate) onRotate (true); };
    resizeB.onClick = [this] { if (onResize) onResize(); };
    editB.onClick = [this] { if (onEdit) onEdit(); };

    loopB.setButtonText (String::fromUTF8 ("⟳ ") + tr ("Dokola"));
    loopB.setTooltip (tr ("Prehrávať vybraný úsek dokola"));
    loopB.setClickingTogglesState (true);
    loopB.setColour (TextButton::buttonOnColourId, col::accent);
    loopB.onClick = [this]
    {
        if (loopB.getToggleState() && selA >= 0) player.setLoopRange (selA, selB);
        else player.clearLoop();
    };
    saveSelB.setButtonText (tr ("Uložiť výrez"));
    saveSelB.setTooltip (tr ("Uložiť vybraný úsek ako nový WAV vedľa pôvodného súboru"));
    saveSelB.onClick = [this] { saveSelection(); };
    clearSelB.setButtonText (String::fromUTF8 ("×"));
    clearSelB.setTooltip (tr ("Zrušiť výber"));
    clearSelB.onClick = [this] { clearSelection(); };
    for (auto* b : { &loopB, &saveSelB, &clearSelB }) { b->setWantsKeyboardFocus (false); addChildComponent (*b); }

    if (VideoView::isAvailable())
    {
        video = std::make_unique<VideoView>();
        video->onFocusBack = [this] { if (onFocusBack) onFocusBack(); };
        video->onFullscreen = [this] { if (onVideoFullscreen) onVideoFullscreen(); };
        video->onVideoClick = [this] { if (onVideoFullscreen) onVideoFullscreen(); };
        video->onSnapshot = [this] (const File& out) { if (onSnapshot) onSnapshot (out); };
        video->onFileCreated = [this] (const File& out, const String& msg) { if (onFileCreated) onFileCreated (out, msg); };
        addChildComponent (*video);
    }
}

void PreviewPane::resized()
{
    openWithButton.setBounds (infoArea().removeFromTop (24).removeFromRight (96));
    auto tools = getLocalBounds().withTrimmedBottom (infoH).reduced (10).removeFromTop (30);
    editB.setBounds (tools.removeFromRight (96));
    tools.removeFromRight (4);
    resizeB.setBounds (tools.removeFromRight (96));
    tools.removeFromRight (4);
    rotR.setBounds (tools.removeFromRight (32));
    tools.removeFromRight (4);
    rotL.setBounds (tools.removeFromRight (32));
    if (video) video->setBounds (getLocalBounds().withTrimmedBottom (infoH));
    if (doc) doc->setBounds (getLocalBounds().withTrimmedBottom (infoH));
    auto row = waveArea().translated (0, waveArea().getHeight() + 4).withHeight (24);
    clearSelB.setBounds (row.removeFromRight (28));
    row.removeFromRight (4);
    saveSelB.setBounds (row.removeFromRight (110));
    row.removeFromRight (4);
    loopB.setBounds (row.removeFromRight (90));
}

int PreviewPane::edgeAt (Point<int> p) const
{
    if (mode != Mode::Audio || selA < 0 || selB <= selA || ! waveArea().contains (p)) return -1;
    if (zoomed() && overviewArea().contains (p)) return -1;
    const int x0 = fracToX (selA), x1 = fracToX (selB);
    if (std::abs (p.x - x0) <= 8) return 0;
    if (std::abs (p.x - x1) <= 8) return 1;
    return -1;
}

// ---------------------------------------------------------------- priblizenie vlny

double PreviewPane::xToFrac (int x) const
{
    const auto wa = waveArea();
    return viewA + jlimit (0.0, 1.0, (x - wa.getX()) / (double) jmax (1, wa.getWidth())) * (viewB - viewA);
}

int PreviewPane::fracToX (double f) const
{
    const auto wa = waveArea();
    return wa.getX() + roundToInt ((f - viewA) / jmax (1e-12, viewB - viewA) * wa.getWidth());
}

Rectangle<int> PreviewPane::overviewArea() const
{
    return waveArea().removeFromBottom (14).reduced (4, 2);
}

void PreviewPane::setView (double a, double b)
{
    double span = jlimit (0.0, 1.0, b - a);
    // najviac 64 vzoriek na celu sirku
    if (wave.getTotalLength() > 0)
        if (auto* r = getDetailReader(); r != nullptr && r->lengthInSamples > 0)
            span = jmax (span, jmin (1.0, 64.0 / (double) r->lengthInSamples));
    a = jlimit (0.0, 1.0 - span, a);
    viewA = a; viewB = a + span;
    if (viewB > 0.99999 && viewA < 0.00001) { viewA = 0; viewB = 1; }
    repaint (waveArea().expanded (0, 40));
}

void PreviewPane::zoomAround (double frac, double factor)
{
    const double span = (viewB - viewA) * factor;
    const double t = (frac - viewA) / jmax (1e-12, viewB - viewA);
    setView (frac - t * span, frac - t * span + span);
}

AudioFormatReader* PreviewPane::getDetailReader()
{
    if (detailReader == nullptr && current.existsAsFile())
        detailReader.reset (formats.createReaderFor (current));
    return detailReader.get();
}

// najblizsi prechod nulou (do 3 ms), aby strih necvakal
double PreviewPane::snapToZero (double frac)
{
    auto* r = getDetailReader();
    if (r == nullptr || r->lengthInSamples <= 0) return frac;
    const int64 len = r->lengthInSamples;
    const int64 c = jlimit<int64> (0, len - 1, (int64) std::llround (frac * (double) len));
    const int win = jmax (8, (int) (r->sampleRate * 0.003));
    const int64 a = jmax<int64> (0, c - win), b = jmin<int64> (len, c + win);
    const int n = (int) (b - a);
    if (n < 4) return frac;
    const int ch = (int) jmin (2u, r->numChannels);
    AudioBuffer<float> buf (ch, n);
    r->read (&buf, 0, n, a, true, ch > 1);
    auto v = [&] (int i) { float x = 0; for (int k = 0; k < ch; ++k) x += buf.getSample (k, i); return x; };
    int best = -1; int64 bestD = std::numeric_limits<int64>::max();
    for (int i = 1; i < n; ++i)
    {
        const float p = v (i - 1), q = v (i);
        if ((p <= 0 && q > 0) || (p >= 0 && q < 0) || q == 0)
        {
            const int idx = std::abs (p) < std::abs (q) ? i - 1 : i;
            const int64 d = std::abs ((a + idx) - c);
            if (d < bestD) { bestD = d; best = idx; }
        }
    }
    if (best < 0) return frac;
    return (double) (a + best) / (double) len;
}

void PreviewPane::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (mode != Mode::Audio || wave.getTotalLength() <= 0 || ! waveArea().contains (e.getPosition()))
    {
        Component::mouseWheelMove (e, w);
        return;
    }
    const double span = viewB - viewA;
    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const double d = (std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : -w.deltaY) * span * 0.5;
        setView (viewA + d, viewB + d);
        return;
    }
    zoomAround (xToFrac (e.x), std::exp (-w.deltaY * 1.2));
}

void PreviewPane::mouseDoubleClick (const MouseEvent& e)
{
    if (mode != Mode::Audio || ! waveArea().contains (e.getPosition())) return;
    if (zoomed() && overviewArea().contains (e.getPosition())) { setView (0, 1); return; }
    // dvojklik na uchyt = priblizit okolo neho (1 s)
    if (const int ed = edgeAt (e.getPosition()); ed >= 0 && wave.getTotalLength() > 0)
    {
        const double f = ed == 0 ? selA : selB, half = 0.5 / wave.getTotalLength();
        setView (f - half, f + half);
    }
}

void PreviewPane::updateSelectionButtons()
{
    const bool on = (mode == Mode::Audio || mode == Mode::Midi) && selA >= 0 && selB > selA;
    for (auto* b : { &loopB, &saveSelB, &clearSelB }) b->setVisible (on);
    if (mode == Mode::Midi) loopB.setVisible (false);   // MIDI: len uložiť do WAV
    saveSelB.setButtonText (mode == Mode::Midi ? tr ("Uložiť výrez do WAV") : tr ("Uložiť výrez"));
}

void PreviewPane::clearSelection()
{
    selA = selB = -1;
    loopB.setToggleState (false, dontSendNotification);
    if (playingThis()) player.clearLoop();
    updateSelectionButtons();
    repaint (waveArea().expanded (0, 40));
}

void PreviewPane::saveMidiSelection()
{
    if (selA < 0 || selB <= selA || current == File() || midiRendering) return;
    const double len = midi.getLength();
    const double a = selA * len, b = selB * len;
    const auto seq = std::make_shared<MidiMessageSequence> (midi.getSequence());
    const File src = current;
    Component::SafePointer<PreviewPane> sp (this);
    auto go = [sp, seq, a, b, src]
    {
        if (sp == nullptr) return;
        sp->midiRendering = true;
        if (sp->onFileCreated) sp->onFileCreated ({}, tr ("Ukladám výrez MIDI do WAV…"));
        Thread::launch ([sp, seq, a, b, src]
        {
            const auto out = src.getParentDirectory().getNonexistentChildFile (src.getFileNameWithoutExtension() + "_vyrez", ".wav", false);
            String err;
            const bool ok = midirender::render (*seq, a, b, out, err);
            MessageManager::callAsync ([sp, ok, out, err, a, b]
            {
                if (sp == nullptr) return;
                sp->midiRendering = false;
                if (sp->onFileCreated)
                    sp->onFileCreated (ok ? out : File(), ok ? tr ("Výrez MIDI uložený: ") + out.getFileName() + " (" + String (b - a, 1) + " s)"
                                                         : tr ("Výrez MIDI sa nepodarilo uložiť: ") + err);
            });
        });
    };
    if (midirender::hasBank()) { go(); return; }
    // prvé použitie: zvuková banka (GeneralUser GS, 32 MB)
    AlertWindow::showAsync (MessageBoxOptions().withTitle (tr ("Zvuková banka"))
                                .withMessage (tr ("Na uloženie MIDI do WAV treba zvukovú banku nástrojov (GeneralUser GS, 32 MB). Stiahne sa len raz. Stiahnuť teraz?"))
                                .withButton (tr ("Stiahnuť")).withButton (tr ("Zrušiť")).withAssociatedComponent (this),
                            [sp, go] (int r)
    {
        if (sp == nullptr || r != 1) return;
        if (sp->onFileCreated) sp->onFileCreated ({}, tr ("Sťahujem zvukovú banku (32 MB)…"));
        midirender::downloadBank ([sp, go] (String err)
        {
            if (sp == nullptr) return;
            if (err.isNotEmpty()) { if (sp->onFileCreated) sp->onFileCreated ({}, err); return; }
            go();
        });
    });
}

void PreviewPane::saveSelection()
{
    if (mode == Mode::Midi) { saveMidiSelection(); return; }
    if (selA < 0 || selB <= selA || current == File()) return;
    AudioFormatManager fm;
    registerAllFormats (fm);
    std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (current));
    if (r == nullptr) return;
    const int64 s0 = (int64) (selA * (double) r->lengthInSamples), s1 = (int64) (selB * (double) r->lengthInSamples);
    const int n = (int) jmin<int64> (s1 - s0, (int64) 1 << 30);
    if (n < 64) return;
    const int ch = (int) jmin (2u, r->numChannels);
    AudioBuffer<float> buf (ch, n);
    r->read (&buf, 0, n, s0, true, ch > 1);
    // krátke prelínanie na okrajoch (3 ms), aby výrez necvakal
    const int fade = jmin (n / 4, (int) (r->sampleRate * 0.0015));   // okraje su uz na prechode nulou, staci kratke prelinanie
    for (int c = 0; c < ch; ++c) { buf.applyGainRamp (c, 0, fade, 0.0f, 1.0f); buf.applyGainRamp (c, n - fade, fade, 1.0f, 0.0f); }
    auto out = current.getParentDirectory().getNonexistentChildFile (current.getFileNameWithoutExtension() + "_vyrez", ".wav", false);
    std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (out);
    WavAudioFormat wav;
    auto w = wav.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (r->sampleRate).withNumChannels (ch)
                                         .withBitsPerSample (r->bitsPerSample >= 24 ? 24 : 16));
    bool ok = w != nullptr && w->writeFromAudioSampleBuffer (buf, 0, n);
    w.reset();
    if (! ok) { out.deleteFile(); if (onFileCreated) onFileCreated ({}, tr ("Výrez sa nepodarilo uložiť.")); return; }
    if (onFileCreated) onFileCreated (out, tr ("Výrez uložený: ") + out.getFileName() + " (" + String ((double) n / r->sampleRate, 2) + " s)");
}

PreviewPane::~PreviewPane()
{
    stopTimer();
}

// ---------------------------------------------------------------- výber súboru

void PreviewPane::show (const File& f)
{
    if (f == current && f != File()) return;
    const bool quiet = f != File() && std::exchange (quietNext, false);
    if (mode == Mode::Midi) midi.unload();
    if (mode == Mode::Video && video) { video->stop(); video->setVisible (false); }
    if (mode == Mode::Doc && doc && (f == File() || kindOf (f) != docKind)) { doc.reset(); docKind = Kind::Other; }
    current = f;
    shown.reset();
    infoLine = {};
    selA = selB = -1;
    selecting = false;
    viewA = 0; viewB = 1; draggingView = false;
    detailReader.reset(); detail = {};
    loopB.setToggleState (false, dontSendNotification);
    updateSelectionButtons();
    openWithButton.setVisible (f != File() && ! f.isDirectory());
    updateEditButtons();

    if (f == File())
    {
        mode = Mode::None;
        repaint();
        return;
    }

    const auto k = kindOf (f);
    const auto size = f.isDirectory() ? String() : sizeText (f.getSize());
    if (k == Kind::Image || k == Kind::Svg)
    {
        mode = Mode::Image;
        photo = readPhotoInfo (f);
        images.setPinned (f);
        shown = images.get (f);
        updateImageInfo();
    }
    else if (k == Kind::Audio)
    {
        mode = Mode::Audio;
        startAudio (f);
        if (autoPlay && ! quiet && ! playingThis()) { player.play (f); startTimerHz (30); }
    }
    else if (k == Kind::Midi)
    {
        mode = Mode::Midi;
        if (! midi.load (f))
            infoLine = tr ("MIDI súbor sa nedá načítať · ") + size;
        else
        {
            const auto& sm = midi.getSummary();
            const auto dot = tr (" · ");
            infoLine = timeText (sm.length) + dot + String (sm.tracks) + tr (" stôp") + dot
                     + String (sm.notes) + tr (" nôt") + dot + size + dot + tr ("ťahaním vyber úsek a ulož ho do WAV");
            if (quiet || ! autoPlay) {}
            else if (player.stop(), midi.play (0.0)) startTimerHz (30);   // hudba (WAV) sa zastavi, aby nehrali obe
            else infoLine << dot << tr ("MIDI výstup sa nedá otvoriť");
        }
    }
    else if (isDocKind (k))
    {
        mode = Mode::Doc;
        if (doc == nullptr || docKind != k)
        {
            doc = createViewer (k);
            docKind = k;
            doc->onInfoChanged = [this] { if (doc) { infoLine = doc->infoText(); repaint (infoArea()); } };
            addAndMakeVisible (*doc);
            resized();
        }
        doc->load (f);
    }
    else if (k == Kind::Video && video != nullptr)
    {
        mode = Mode::Video;
        video->setVisible (true);
        resized();
        infoLine = tr ("Video · ") + size + tr (" · Medzerník = pauza · Enter = celá obrazovka · fotoaparát = uložiť snímku");
        if (! video->open (f, quiet))
        {
            video->setVisible (false);
            mode = Mode::Other;
            infoLine = tr ("Video sa nedá prehrať · ") + size + tr (" · Enter prehrá v predvolenom programe");
        }
    }
    else
    {
        mode = Mode::Other;
        if (k == Kind::Folder) infoLine = tr ("Priečinok · Enter otvorí");
        else if (k == Kind::Video) infoLine = tr ("Video · ") + size + tr (" · na prehrávanie tu: ☰ → Stiahnuť prehrávač videa");
        else infoLine = size + tr (" · Enter otvorí v predvolenom programe");
    }
    repaint();
}

void PreviewPane::release (const File& f)
{
    if (f == current) { detailReader.reset(); detail = {}; }
    player.releaseIfCurrent (f);
    if (f == current)
    {
        midi.stop();
        if (video) video->stop();
        wave.clear();
    }
}

// ---------------------------------------------------------------- obrázky

void PreviewPane::imageLoaded (const String& path)
{
    if (mode == Mode::Image && current.getFullPathName() == path)
    {
        shown = images.get (current);
        updateImageInfo();
        repaint();
    }
}

void PreviewPane::updateImageInfo()
{
    if (shown == nullptr) { infoLine = sizeText (current.getSize()); return; }
    const auto& l = shown->loaded;
    if (! l.image.isValid())
    {
        infoLine = tr ("Obrázok sa nedá načítať · ") + sizeText (current.getSize());
        return;
    }
    String s;
    if (l.origW > 0) s << l.origW << tr (" × ") << l.origH << tr (" · ");
    s << sizeText (current.getSize());
    infoLine = s;
}

// ---------------------------------------------------------------- zvuk

void PreviewPane::startAudio (const File& f)
{
    // čítačka podľa prípony – pri čítaní z prúdu by MP3 dekodér mylne „prijal“ REX/W64 a vlna by bola zlá
    wave.setReader (formats.createReaderFor (f), f.hashCode64());
    previewTags = readAudioTags (f);
    playerChanged();
}

void PreviewPane::playerChanged()
{
    if (mode != Mode::Audio) return;
    const auto& tg = previewTags;
    String tagLine;
    if (! tg.empty())
    {
        tagLine = tg.displayName (current);
        if (tg.album.isNotEmpty()) tagLine << tr (" · ") << tg.album;
        if (tg.year.isNotEmpty()) tagLine << " (" << tg.year << ")";
        tagLine << tr (" · ");
    }
    if (playingThis())
    {
        infoLine = tagLine + player.getFormatText() + tr (" · ") + sizeText (current.getSize());
        if (player.getDeviceError().isNotEmpty()) infoLine << tr (" · ") << player.getDeviceError();
    }
    else if (wave.getTotalLength() <= 0.0 && player.getCurrent() == current)
        infoLine = tagLine + tr ("Tento zvukový formát sa nedá prehrať · ") + sizeText (current.getSize());
    else
        infoLine = tagLine + sizeText (current.getSize()) + tr (" · Medzerník / klik do vlny = prehrať · ťahaním vyber úsek");
    if (player.isPlaying() && playingThis()) startTimerHz (30);
    repaint();
}

void PreviewPane::togglePlay()
{
    if (mode == Mode::Video && video) { video->togglePause(); return; }
    if (mode == Mode::Midi)
    {
        if (midi.isPlaying()) midi.stop();
        else
        {
            const double p = midi.getPosition();
            player.stop();
            if (midi.play (p >= midi.getLength() - 0.01 ? 0.0 : p)) startTimerHz (30);
        }
        repaint();
        return;
    }
    if (mode == Mode::Audio && ! playingThis()) { player.play (current); return; }
    player.togglePause();
    startTimerHz (30);
    repaint();
}

void PreviewPane::timerCallback()
{
    repaint (waveArea().expanded (0, 30));
    // pri priblizeni sa zobrazeny usek posuva za prehravanim
    if (mode == Mode::Audio && zoomed() && dragEdge < 0 && ! selecting && ! draggingView && playingThis() && player.getLength() > 0)
    {
        const double f = player.getPosition() / player.getLength(), span = viewB - viewA;
        if (f > viewB || f < viewA - span * 0.02) setView (f - span * 0.05, f + span * 0.95);
    }
    const bool playing = mode == Mode::Midi ? midi.isPlaying() : (player.isPlaying() && playingThis());
    if (! playing) { stopTimer(); repaint(); }
}

void PreviewPane::changeListenerCallback (ChangeBroadcaster*) { repaint (waveArea()); }

void PreviewPane::seekFromMouse (int x)
{
    auto wa = waveArea();
    if (mode == Mode::Midi)
    {
        if (midi.getLength() <= 0 || wa.getWidth() <= 0) return;
        const double pos = jlimit (0.0, 1.0, (x - wa.getX()) / (double) wa.getWidth()) * midi.getLength();
        if (midi.play (pos)) startTimerHz (30);
        repaint();
        return;
    }
    if (wa.getWidth() <= 0) return;
    if (! playingThis()) player.play (current);
    const double pos = xToFrac (x) * player.getLength();
    player.seek (pos);
    startTimerHz (30);
    repaint (wa);
}

int PreviewPane::chipAt (Point<int> p) const
{
    for (size_t i = 0; i < chips.size(); ++i)
        if (chips[i].r.contains (p)) return (int) i;
    return -1;
}

bool PreviewPane::overLargeImage (Point<int> p) const
{
    if (current == File() || current.isDirectory()) return false;
    if (mode != Mode::Image && ! (mode == Mode::Other && thumbs.get (current).isValid())) return false;
    return getLocalBounds().withTrimmedBottom (infoH).reduced (8).contains (p);
}

void PreviewPane::mouseMove (const MouseEvent& e)
{
    const bool hand = chipAt (e.getPosition()) >= 0 || overLargeImage (e.getPosition());
    const bool ov = mode == Mode::Audio && zoomed() && overviewArea().contains (e.getPosition());
    setMouseCursor (edgeAt (e.getPosition()) >= 0 ? MouseCursor::LeftRightResizeCursor : ov ? MouseCursor::DraggingHandCursor
                    : hand ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
}

void PreviewPane::mouseDown (const MouseEvent& e)
{
    if (const int ci = chipAt (e.getPosition()); ci >= 0)
    {
        const auto name = chips[(size_t) ci].name;
        if (name == "__map__") { URL (photo.mapUrl()).launchInDefaultBrowser(); return; }
        if (name.startsWith ("__star")) { if (onRating) onRating (name.substring (6).getIntValue()); return; }
        if (name.startsWith ("__label")) { if (onLabel) onLabel (name.substring (7).getIntValue()); return; }
        auto copy = [this, name]
        {
            SystemClipboard::copyTextToClipboard (name);
            copiedName = name;
            repaint (infoArea());
            Component::SafePointer<PreviewPane> sp (this);
            Timer::callAfterDelay (2500, [sp, name] { if (sp != nullptr && sp->copiedName == name) { sp->copiedName = {}; sp->repaint (sp->infoArea()); } });
        };
        if (! e.mods.isPopupMenu()) { copy(); return; }
        PopupMenu m;
        m.addItem (1, tr ("Kopírovať „") + name + tr ("“"));
        m.addItem (2, tr ("Vyhľadať na webe"));
        m.showMenuAsync (PopupMenu::Options(), [copy, name] (int r)
        {
            if (r == 1) copy();
            if (r == 2) URL ("https://www.google.com/search?q=" + URL::addEscapeChars (name + " download", true)).launchInDefaultBrowser();
        });
        return;
    }
    if (! e.mods.isPopupMenu() && overLargeImage (e.getPosition()))
    {
        pendingLarge = true;      // otvorí sa pri pustení; ťahanie = súbor von z okna
        return;
    }
    draggingView = mode == Mode::Audio && zoomed() && overviewArea().contains (e.getPosition());
    if (draggingView)
    {
        const auto ov = overviewArea();
        const double c = jlimit (0.0, 1.0, (e.x - ov.getX()) / (double) jmax (1, ov.getWidth())), span = viewB - viewA;
        setView (c - span / 2, c + span / 2);
        return;
    }
    dragEdge = edgeAt (e.getPosition());   // chytena ciara vyrezu: posuva sa len jej okraj
    if (dragEdge >= 0) { dragFrac0 = dragEdge == 0 ? selA : selB; return; }
    if ((mode == Mode::Audio || mode == Mode::Midi) && waveArea().contains (e.getPosition()))
    {
        selecting = false;
        if ((mode == Mode::Audio || mode == Mode::Midi) && selA >= 0 && ! e.mods.isShiftDown()) clearSelection();
        seekFromMouse (e.x);
    }
}

void PreviewPane::mouseDrag (const MouseEvent& e)
{
    if (pendingLarge)
    {
        if (e.getDistanceFromDragStart() < 8) return;
        pendingLarge = false;
        if (current.existsAsFile())
            DragAndDropContainer::performExternalDragDropOfFiles ({ current.getFullPathName() }, false, this);
        return;
    }
    if (! ((mode == Mode::Audio || mode == Mode::Midi) && waveArea().contains (e.getMouseDownPosition()))) return;
    if (mode == Mode::Midi)
    {
        // ťahanie = výber úseku (uloží sa do WAV), kliknutie = presun prehrávania
        if (! selecting && std::abs (e.getDistanceFromDragStartX()) < 4) return;
        selecting = true;
        const auto wa = waveArea();
        auto frac = [&wa] (int x) { return jlimit (0.0, 1.0, (x - wa.getX()) / (double) jmax (1, wa.getWidth())); };
        selA = jmin (frac (e.getMouseDownX()), frac (e.x));
        selB = jmax (frac (e.getMouseDownX()), frac (e.x));
        updateSelectionButtons();
        repaint();
        return;
    }
    if (draggingView)
    {
        const auto ov = overviewArea();
        const double c = jlimit (0.0, 1.0, (e.x - ov.getX()) / (double) jmax (1, ov.getWidth())), span = viewB - viewA;
        setView (c - span / 2, c + span / 2);
        return;
    }
    if (dragEdge >= 0)
    {
        const auto wa = waveArea();
        const double perPx = (viewB - viewA) / (double) jmax (1, wa.getWidth());
        // Shift = jemne (10x pomalsie)
        const double f = jlimit (0.0, 1.0, e.mods.isShiftDown() ? dragFrac0 + e.getDistanceFromDragStartX() * perPx / 10.0 : xToFrac (e.x));
        const double minGap = jmax (1e-7, perPx);
        if (dragEdge == 0) selA = jmin (f, selB - minGap); else selB = jmax (f, selA + minGap);
        if (loopB.getToggleState()) player.setLoopRange (selA, selB);
        repaint (wa.expanded (0, 40));
        return;
    }
    // ťahanie = výber úseku (ako v DAW)
    if (! selecting && std::abs (e.getDistanceFromDragStartX()) < 4) return;
    selecting = true;
    const auto wa = waveArea();
    selA = jmin (xToFrac (e.getMouseDownX()), xToFrac (e.x));
    selB = jmax (xToFrac (e.getMouseDownX()), xToFrac (e.x));
    updateSelectionButtons();
    repaint (wa.expanded (0, 40));
}

void PreviewPane::mouseUp (const MouseEvent&)
{
    if (pendingLarge) { pendingLarge = false; if (onOpenLarge) onOpenLarge(); return; }
    if (draggingView) { draggingView = false; return; }
    if (dragEdge >= 0)
    {
        // okraj sa prichyti na prechod nulou
        if (dragEdge == 0) selA = jmin (snapToZero (selA), selB); else selB = jmax (snapToZero (selB), selA);
        dragEdge = -1;
        if (loopB.getToggleState()) player.setLoopRange (selA, selB);
        repaint (waveArea().expanded (0, 40));
        return;
    }
    if (! selecting) return;
    selecting = false;
    if (mode == Mode::Midi)
    {
        if ((selB - selA) * waveArea().getWidth() < 3) clearSelection();
        return;
    }
    if ((fracToX (selB) - fracToX (selA)) < 3) { clearSelection(); return; }
    selA = snapToZero (selA); selB = jmax (selA, snapToZero (selB));
    // po výbere hneď hrať úsek dokola
    if (! playingThis()) player.play (current);
    loopB.setToggleState (true, dontSendNotification);
    player.setLoopRange (selA, selB);
    startTimerHz (30);
}

// ---------------------------------------------------------------- kreslenie

// podrobna vlna zo vzoriek (pri velkom priblizeni); vysledok sa drzi, kym sa usek nezmeni
void PreviewPane::paintDetail (Graphics& g, Rectangle<int> inner, int split)
{
    auto* r = getDetailReader();
    if (r == nullptr || r->lengthInSamples <= 0 || inner.getWidth() <= 0) return;
    const int w = inner.getWidth();
    const int ch = (int) jmin (2u, r->numChannels);
    if (detail.a != viewA || detail.b != viewB || detail.w != w || detail.ch != ch)
    {
        detail = {};
        detail.a = viewA; detail.b = viewB; detail.w = w; detail.ch = ch;
        const double len = (double) r->lengthInSamples;
        const int64 s0 = jmax<int64> (0, (int64) std::floor (viewA * len)), s1 = jmin<int64> (r->lengthInSamples, (int64) std::ceil (viewB * len) + 1);
        const int n = (int) jmax<int64> (0, s1 - s0);
        if (n > 0)
        {
            AudioBuffer<float> buf (ch, n);
            r->read (&buf, 0, n, s0, true, ch > 1);
            const double spp = (double) n / w;
            if (spp < 2.0)
            {
                detail.raw = true;
                detail.samples.resize ((size_t) (n * ch));
                for (int c = 0; c < ch; ++c)
                    for (int i = 0; i < n; ++i) detail.samples[(size_t) (c * n + i)] = buf.getSample (c, i);
            }
            else
            {
                detail.mn.assign ((size_t) (w * ch), 0.0f);
                detail.mx.assign ((size_t) (w * ch), 0.0f);
                for (int c = 0; c < ch; ++c)
                    for (int x = 0; x < w; ++x)
                    {
                        const int i0 = (int) (x * spp), i1 = jmin (n, jmax (i0 + 1, (int) ((x + 1) * spp)));
                        float lo = 1e9f, hi = -1e9f;
                        for (int i = i0; i < i1; ++i) { const float v = buf.getSample (c, i); lo = jmin (lo, v); hi = jmax (hi, v); }
                        detail.mn[(size_t) (c * w + x)] = lo; detail.mx[(size_t) (c * w + x)] = hi;
                    }
            }
        }
    }
    const float bandH = inner.getHeight() / (float) jmax (1, ch);
    for (int c = 0; c < ch; ++c)
    {
        const float mid = inner.getY() + bandH * (c + 0.5f), amp = bandH * 0.5f;
        if (detail.raw)
        {
            const int n = (int) detail.samples.size() / jmax (1, ch);
            if (n <= 0) continue;
            const double len = (double) r->lengthInSamples, s0 = std::floor (viewA * len);
            Path p;
            for (int i = 0; i < n; ++i)
            {
                const float x = (float) fracToX ((s0 + i) / len), y = mid - detail.samples[(size_t) (c * n + i)] * amp;
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (col::wave);
            g.strokePath (p, PathStrokeType (1.5f));
            g.setColour (col::textDim.withAlpha (0.4f));
            g.fillRect ((float) inner.getX(), mid, (float) inner.getWidth(), 1.0f);
            // pri velmi velkom priblizeni aj body vzoriek
            if ((float) inner.getWidth() / (float) n > 6.0f)
                for (int i = 0; i < n; ++i)
                {
                    g.setColour (col::wave);
                    g.fillEllipse (Rectangle<float> (4, 4).withCentre ({ (float) fracToX ((s0 + i) / len), mid - detail.samples[(size_t) (c * n + i)] * amp }));
                }
        }
        else
        {
            for (int x = 0; x < detail.w; ++x)
            {
                const float lo = detail.mn[(size_t) (c * detail.w + x)], hi = detail.mx[(size_t) (c * detail.w + x)];
                g.setColour (inner.getX() + x < split ? col::wave : col::textDim);
                g.fillRect ((float) (inner.getX() + x), mid - hi * amp, 1.0f, jmax (1.0f, (hi - lo) * amp));
            }
        }
    }
}

void PreviewPane::paintMidi (Graphics& g)
{
    auto wa = waveArea();
    g.setColour (col::panel);
    g.fillRoundedRectangle (wa.toFloat(), radius);
    const double len = midi.getLength();
    if (len <= 0) return;

    const auto inner = wa.reduced (2, 8).toFloat();
    const int lo = midi.getLowest() - 1, hi = midi.getHighest() + 1;
    const float noteH = jmax (1.0f, inner.getHeight() / (float) (hi - lo + 1));
    const double pos = midi.getPosition();
    for (auto& n : midi.getNotes())
    {
        const float x1 = inner.getX() + (float) (n.start / len) * inner.getWidth();
        const float x2 = inner.getX() + (float) (n.end / len) * inner.getWidth();
        const float y = inner.getBottom() - (float) (n.pitch - lo + 1) * noteH;
        const auto c = Colour::fromHSV ((float) ((n.channel - 1) % 16) / 16.0f, 0.45f, 0.9f, 1.0f);
        g.setColour (n.start <= pos ? c : c.withAlpha (0.45f));
        g.fillRect (x1, y, jmax (1.5f, x2 - x1), jmax (1.0f, noteH - 0.5f));
    }
    if (selA >= 0 && selB > selA)
    {
        // vybraný úsek (uloží sa do WAV)
        const int x0 = wa.getX() + (int) (wa.getWidth() * selA), x1 = wa.getX() + (int) (wa.getWidth() * selB);
        g.setColour (col::wave.withAlpha (0.16f));
        g.fillRect (x0, wa.getY(), jmax (1, x1 - x0), wa.getHeight());
        g.setColour (col::wave);
        g.fillRect (x0, wa.getY(), 2, wa.getHeight());
        g.fillRect (x1 - 2, wa.getY(), 2, wa.getHeight());
    }
    const int split = wa.getX() + (int) (wa.getWidth() * pos / len);
    g.setColour (col::text.withAlpha (0.85f));
    g.fillRect (split, wa.getY(), 1, wa.getHeight());

    g.setColour (col::text);
    g.setFont (FontOptions (13.0f));
    const String state = midi.isPlaying() ? tr ("▶ ") : tr ("❚❚ ");
    g.drawText (state + timeText (pos) + " / " + timeText (len)
                    + (midi.getDeviceName().isNotEmpty() ? tr ("   ·   ") + midi.getDeviceName() : String()),
                wa.translated (0, wa.getHeight() + 4).withHeight (20), Justification::centredLeft, true);
}

Rectangle<int> PreviewPane::infoArea() const { return getLocalBounds().removeFromBottom (infoH).reduced (12, 6); }

void PreviewPane::updateEditButtons()
{
    const bool img = current != File() && kindOf (current) == Kind::Image;
    rotL.setVisible (img && edit::canRotate (current));
    rotR.setVisible (img && edit::canRotate (current));
    resizeB.setVisible (img && edit::canResize (current));
    editB.setVisible (img && edit::canResize (current));
}

void PreviewPane::showOpenWithMenu()
{
    const auto f = current;
    if (f == File()) return;
    PopupMenu m;
    const auto apps = win::openWithApps (f);
    for (int i = 0; i < apps.size(); ++i) m.addItem (100 + i, apps[i]);
    if (! apps.isEmpty()) m.addSeparator();
    m.addItem (1, tr ("Predvolený program"));
    m.addItem (2, tr ("Ukázať v priečinku"));
    if (apps.isEmpty())
        if (auto* fi = formatInfo (f); fi != nullptr && fi->freeApps.isNotEmpty())
        {
            m.addSeparator();
            m.addSectionHeader (tr ("Odporúčané zadarmo: ") + fi->freeApps);
        }
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&openWithButton), [f] (int r)
    {
        if (r >= 100) win::openWithApp (f, r - 100);
        else if (r == 1) f.startAsProcess();
        else if (r == 2) f.revealToUser();
    });
}

Rectangle<int> PreviewPane::waveArea() const
{
    auto r = getLocalBounds().withTrimmedBottom (infoH).reduced (16);
    return r.withSizeKeepingCentre (r.getWidth(), jmin (220, r.getHeight()));
}

void PreviewPane::paint (Graphics& g)
{
    g.fillAll (col::bg);

    if (mode == Mode::Image)
    {
        auto area = getLocalBounds().withTrimmedBottom (infoH).reduced (8);
        Image im = shown != nullptr ? shown->display : thumbs.get (current); // kým sa načíta, ukáž náhľad
        if (im.isValid())
        {
            if (im.hasAlphaChannel())
                drawChecker (g, RectanglePlacement (RectanglePlacement::centred | RectanglePlacement::onlyReduceInSize)
                                    .appliedTo (im.getBounds().toFloat(), area.toFloat()));
            g.setImageResamplingQuality (Graphics::highResamplingQuality);
            g.drawImageWithin (im, area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                               RectanglePlacement::centred | RectanglePlacement::onlyReduceInSize);
        }
    }
    else if (mode == Mode::Audio)
    {
        auto wa = waveArea();
        if (previewTags.cover.isValid())
        {
            const int top = 12, avail = wa.getY() - top - 10;
            if (avail > 60)
            {
                auto c = Rectangle<int> (0, top, getWidth(), avail).withSizeKeepingCentre (jmin (avail, getWidth() - 40), avail).toFloat();
                g.drawImage (previewTags.cover, RectanglePlacement (RectanglePlacement::centred).appliedTo (previewTags.cover.getBounds().toFloat(), c));
            }
        }
        g.setColour (col::panel);
        g.fillRoundedRectangle (wa.toFloat(), radius);
        if (wave.getTotalLength() > 0.0)
        {
            const double len = wave.getTotalLength();
            const bool pt = playingThis() && len > 0;
            const int split = pt ? jlimit (wa.getX(), wa.getRight(), fracToX (player.getPosition() / len)) : wa.getX();
            const auto inner = zoomed() ? wa.reduced (0, 10).withTrimmedBottom (8) : wa.reduced (0, 10);
            {
                Graphics::ScopedSaveState s (g);
                g.reduceClipRegion (wa);
                const double spp = getDetailReader() != nullptr && wa.getWidth() > 0
                                     ? (viewB - viewA) * (double) detailReader->lengthInSamples / wa.getWidth() : 1e9;
                if (spp < 256) paintDetail (g, inner, split);
                else
                {
                    {
                        Graphics::ScopedSaveState s2 (g);
                        g.reduceClipRegion (inner.withRight (split));
                        g.setColour (col::wave);
                        wave.drawChannels (g, inner, viewA * len, viewB * len, 1.0f);
                    }
                    {
                        Graphics::ScopedSaveState s2 (g);
                        g.reduceClipRegion (inner.withLeft (split));
                        g.setColour (col::textDim);
                        wave.drawChannels (g, inner, viewA * len, viewB * len, 1.0f);
                    }
                }
            }
            if (pt && fracToX (player.getPosition() / len) >= wa.getX() && fracToX (player.getPosition() / len) <= wa.getRight())
            {
                g.setColour (col::text.withAlpha (0.85f));
                g.fillRect (split, wa.getY(), 1, wa.getHeight());
            }
            if (zoomed())
            {
                // prehlad celej vlny: obdlznik = zobrazeny usek (tahanim posun, dvojklik = cela vlna)
                const auto ov = overviewArea();
                g.setColour (col::bg.withAlpha (0.85f));
                g.fillRoundedRectangle (ov.toFloat(), 2.0f);
                g.setColour (col::textDim.withAlpha (0.7f));
                wave.drawChannel (g, ov.reduced (0, 1), 0.0, len, 0, 1.0f);
                const auto vr = Rectangle<int> (ov.getX() + (int) (ov.getWidth() * viewA), ov.getY(),
                                                jmax (3, (int) (ov.getWidth() * (viewB - viewA))), ov.getHeight());
                g.setColour (col::accentHi.withAlpha (0.35f));
                g.fillRect (vr);
                g.setColour (col::accentHi);
                g.drawRect (vr, 1);
            }
            if (selA >= 0 && selB > selA)
            {
                Graphics::ScopedSaveState s (g);
                g.reduceClipRegion (wa.expanded (8, 0));
                const int x0 = fracToX (selA), x1 = fracToX (selB);
                g.setColour (col::accentHi.withAlpha (0.28f));
                g.fillRect (x0, wa.getY(), jmax (1, x1 - x0), wa.getHeight());
                g.setColour (col::accentHi);
                g.fillRect (x0, wa.getY(), 2, wa.getHeight());
                g.fillRect (x1 - 2, wa.getY(), 2, wa.getHeight());
                // uchyty so sipkami na ciarach: tahanim sa presne posunie zaciatok / koniec
                for (int x : { x0 + 1, x1 - 1 })
                {
                    const auto t = Rectangle<float> (16.0f, 18.0f).withCentre ({ (float) x, (float) wa.getCentreY() });
                    g.setColour (col::accentHi); g.fillRoundedRectangle (t, 3.0f);
                    Path p;
                    p.addTriangle (t.getCentreX() - 6.0f, t.getCentreY(), t.getCentreX() - 2.0f, t.getCentreY() - 4.0f, t.getCentreX() - 2.0f, t.getCentreY() + 4.0f);
                    p.addTriangle (t.getCentreX() + 6.0f, t.getCentreY(), t.getCentreX() + 2.0f, t.getCentreY() - 4.0f, t.getCentreX() + 2.0f, t.getCentreY() + 4.0f);
                    g.setColour (col::bg); g.fillPath (p);
                }
            }
        }
        // čas
        g.setColour (col::text);
        g.setFont (FontOptions (13.0f));
        const String state = player.isPlaying() ? tr ("▶ ") : tr ("❚❚ ");
        if (playingThis())
            g.drawText (state + timeText (player.getPosition()) + " / " + timeText (player.getLength()),
                        wa.translated (0, wa.getHeight() + 4).withHeight (20), Justification::centredLeft);
        if (wave.getTotalLength() > 0 && ! (selA >= 0 && selB > selA))
        {
            g.setColour (col::textDim);
            g.setFont (FontOptions (12.0f));
            g.drawText (zoomed() ? String (roundToInt (1.0 / jmax (1e-9, viewB - viewA))) + tr ("× · Shift+koliesko posun · dvojklik dole = celá vlna")
                                 : tr ("Ťahaním vyznač výrez · koliesko = priblížiť"),
                        wa.translated (0, wa.getHeight() + 4).withHeight (20), Justification::centredRight);
        }
    }
    else if (mode == Mode::Midi)
        paintMidi (g);
    else if (mode == Mode::Other && thumbs.get (current).isValid())
    {
        // náhľad z Windows (video, PDF…)
        auto area = getLocalBounds().withTrimmedBottom (infoH).reduced (8);
        auto im = thumbs.get (current);
        auto fit = RectanglePlacement (RectanglePlacement::centred).appliedTo (im.getBounds().toFloat(), area.toFloat().withSizeKeepingCentre (jmin ((float) area.getWidth(), (float) im.getWidth() * 2.0f), jmin ((float) area.getHeight(), (float) im.getHeight() * 2.0f)));
        g.setImageResamplingQuality (Graphics::highResamplingQuality);
        g.drawImage (im, fit);
        if (kindOf (current) == Kind::Video)
        {
            auto c = fit.getCentre();
            g.setColour (Colours::black.withAlpha (0.5f));
            g.fillEllipse (Rectangle<float> (64, 64).withCentre (c));
            Path p;
            p.addTriangle (c.x - 10, c.y - 16, c.x - 10, c.y + 16, c.x + 18, c.y);
            g.setColour (Colours::white);
            g.fillPath (p);
        }
    }
    else if (mode == Mode::Other)
    {
        auto box = getLocalBounds().withTrimmedBottom (infoH).withSizeKeepingCentre (120, 140).toFloat();
        const auto k = kindOf (current);
        g.setColour (col::panelHi);
        g.fillRoundedRectangle (box, radius);
        g.setColour (kindColour (k));
        g.fillRoundedRectangle (box.removeFromBottom (40), radius);
        g.setColour (Colours::white);
        g.setFont (FontOptions (16.0f));
        const auto ext = k == Kind::Folder ? tr ("PRIEČINOK") : current.getFileExtension().substring (1).toUpperCase();
        g.drawText (ext, getLocalBounds().withTrimmedBottom (infoH).withSizeKeepingCentre (120, 140).removeFromBottom (40),
                    Justification::centred);
    }

    if (current != File())
    {
        auto ia = infoArea();
        auto top = ia.removeFromTop (22);
        top.removeFromRight (104);
        g.setColour (col::text);
        g.setFont (FontOptions (14.0f));
        g.drawText (current.getFileName(), top, Justification::centredLeft, true);
        g.setColour (col::textDim);
        g.setFont (FontOptions (12.5f));
        auto infoRow = ia.removeFromTop (18);
        chips.clear();
        std::vector<Chip> metaChips;
        if (false)   // hodnotenie a farebné štítky sa už nezobrazujú
        {
            // hviezdičky a farebné štítky (klik nastaví)
            const auto m = meta->get (current);
            auto right = infoRow.removeFromRight (5 * 16 + 8 + MetaStore::numLabels * 14);
            for (int i = 1; i <= 5; ++i)
            {
                auto r = right.removeFromLeft (16);
                g.setColour (i <= m.rating ? col::gold : col::textDim.withAlpha (0.5f));
                g.setFont (FontOptions (15.0f));
                g.drawText (tr ("★"), r, Justification::centred, false);
                metaChips.push_back ({ r, {}, "__star" + String (i == m.rating ? 0 : i) });
            }
            right.removeFromLeft (8);
            for (int i = 1; i <= MetaStore::numLabels; ++i)
            {
                auto r = right.removeFromLeft (14);
                auto dot = Rectangle<float> (10, 10).withCentre (r.getCentre().toFloat());
                g.setColour (MetaStore::labelColour (i).withAlpha (i == m.label ? 1.0f : 0.35f));
                g.fillEllipse (dot);
                if (i == m.label) { g.setColour (Colours::white); g.drawEllipse (dot.expanded (1.5f), 1.2f); }
                metaChips.push_back ({ r, {}, "__label" + String (i == m.label ? 0 : i) });
            }
            g.setColour (col::textDim);
            g.setFont (FontOptions (12.5f));
        }
        g.drawText (infoLine, infoRow, Justification::centredLeft, true);

        if (mode == Mode::Image && ! photo.empty())
        {
            ia.removeFromTop (4);
            g.setColour (col::line);
            g.fillRect (ia.removeFromTop (1));
            ia.removeFromTop (4);
            chips.clear();
            g.setColour (col::wave);
            g.setFont (FontOptions (12.5f));
            g.drawText (photo.camera.isNotEmpty() ? photo.camera : tr ("Fotografia"), ia.removeFromTop (17), Justification::centredLeft, true);
            g.setColour (col::text.withAlpha (0.85f));
            g.setFont (FontOptions (12.0f));
            String line = photo.settings;
            if (photo.lens.isNotEmpty()) line << (line.isEmpty() ? String() : tr (" · ")) << photo.lens;
            if (line.isNotEmpty()) g.drawText (line, ia.removeFromTop (17), Justification::centredLeft, true);
            auto last = ia.removeFromTop (22);
            if (photo.hasTaken)
            {
                g.setColour (col::textDim);
                const auto t = tr ("Odfotené ") + photo.taken.formatted ("%d.%m.%Y %H:%M");
                const int w = (int) GlyphArrangement::getStringWidth (Font (FontOptions (12.0f)), t) + 12;
                g.drawText (t, last.removeFromLeft (w), Justification::centredLeft, false);
            }
            if (photo.hasGps)
            {
                Rectangle<int> r (last.getX(), last.getY() + 1, 120, 19);
                chips.push_back ({ r, tr ("Mapa (GPS)"), "__map__" });
                g.setColour (col::accent);
                g.fillRoundedRectangle (r.toFloat(), radius);
                g.setColour (col::text);
                g.drawText (tr ("Ukázať na mape"), r, Justification::centred, true);
            }
        }
        else if (auto* fi = formatInfo (current))
        {
            ia.removeFromTop (4);
            g.setColour (col::line);
            g.fillRect (ia.removeFromTop (1));
            ia.removeFromTop (4);
            g.setColour (col::wave);
            g.setFont (FontOptions (12.5f));
            auto titleRow = ia.removeFromTop (17);
            g.drawText (fi->name, titleRow, Justification::centredLeft, true);
            if (copiedName.isNotEmpty())
            {
                g.setColour (col::text);
                g.setFont (FontOptions (12.0f));
                g.drawText (tr ("Skopírované: ") + copiedName, titleRow, Justification::centredRight, true);
            }
            const int noteH = fi->note.isNotEmpty() ? 15 : 0;

            // čipy s názvami programov (zalamujú sa do riadkov)
            chips.clear();
            auto area = ia.withTrimmedBottom (noteH).withTrimmedTop (3);
            const Font chipFont (FontOptions (12.0f));
            const Font labelFont (FontOptions (12.0f));
            int x = area.getX(), y = area.getY();
            const int chipH = 19, gapX = 5, gapY = 4;
            auto addGroup = [&] (const String& label, const String& list)
            {
                if (list.isEmpty()) return;
                const int lw = (int) GlyphArrangement::getStringWidth (labelFont, label) + 6;
                if (x + lw > area.getRight() && x > area.getX()) { x = area.getX(); y += chipH + gapY; }
                g.setFont (labelFont);
                g.setColour (col::textDim);
                g.drawText (label, x, y, lw, chipH, Justification::centredLeft, false);
                x += lw;
                for (auto part : StringArray::fromTokens (list, ",;", ""))
                {
                    part = part.trim();
                    if (part.isEmpty()) continue;
                    // „úprava: Audacity“ → Audacity; „Word na webe (zadarmo…)“ → bez zátvorky
                    String name = part.fromFirstOccurrenceOf (":", false, false).trim();
                    if (! part.containsChar (':')) name = part;
                    name = name.upToFirstOccurrenceOf (" (", false, false).trim();
                    const int w = jmin (area.getWidth(), (int) std::ceil (GlyphArrangement::getStringWidth (chipFont, name)) + 20);
                    if (x + w > area.getRight() && x > area.getX()) { x = area.getX(); y += chipH + gapY; }
                    if (y + chipH > area.getBottom() + 1) return;
                    Rectangle<int> r (x, y, w, chipH);
                    chips.push_back ({ r, name, name });
                    x += w + gapX;
                }
                x += 6;
            };
            addGroup (tr ("Zadarmo:"), fi->freeApps);
            addGroup (tr ("Pôvodný:"), fi->paidApps);
            g.setFont (chipFont);
            for (auto& c : chips)
            {
                g.setColour (col::panelHi);
                g.fillRoundedRectangle (c.r.toFloat(), radius);
                g.setColour (col::text);
                g.drawText (c.label, c.r.reduced (6, 0), Justification::centred, true);
            }
            if (noteH > 0)
            {
                g.setColour (col::textDim);
                g.drawText (fi->note, ia.removeFromBottom (noteH), Justification::centredLeft, true);
            }
        }
        for (auto& c : metaChips) chips.push_back (c);
    }
}
}

namespace kp
{
double PreviewPane::getVideoPosition() const { return (mode == Mode::Video && video) ? video->getPosition() : 0.0; }
}
