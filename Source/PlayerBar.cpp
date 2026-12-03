#include "PlayerBar.h"

namespace kp
{
static String tt (double s)
{
    const int t = (int) s;
    if (t >= 3600) return String (t / 3600) + ":" + String ((t / 60) % 60).paddedLeft ('0', 2) + ":" + String (t % 60).paddedLeft ('0', 2);
    return String (t / 60) + ":" + String (t % 60).paddedLeft ('0', 2);
}

PlayerBar::PlayerBar (AudioPlayer& p) : player (p)
{
    for (auto* b : { &prevB, &playB, &stopB, &nextB, &repeatB, &shuffleB, &autoB })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
    autoB.setText ("Auto");
    autoB.onClick = [this]
    {
        const bool on = ! autoB.isActive();
        autoB.setActive (on);
        if (onAutoPlay) onAutoPlay (on);
        if (onInfo) onInfo (on ? tr ("Autoplay zapnutý – skladba alebo MIDI začne hrať hneď po kliknutí")
                               : tr ("Autoplay vypnutý – prehráš medzerníkom alebo klikom do vlny"));
    };
    prevB.onClick = [this] { player.previous(); };
    playB.onClick = [this] { if (onTogglePlay && onTogglePlay()) return; player.togglePause(); };
    stopB.onClick = [this] { player.stop(); if (onStop) onStop(); };
    nextB.onClick = [this] { player.next(); };
    repeatB.onClick = [this]
    {
        player.repeat = player.repeat == AudioPlayer::Repeat::Off ? AudioPlayer::Repeat::All
                      : player.repeat == AudioPlayer::Repeat::All ? AudioPlayer::Repeat::One : AudioPlayer::Repeat::Off;
        update();
        if (onInfo) onInfo (player.repeat == AudioPlayer::Repeat::Off ? tr ("Opakovanie: vypnuté (na konci zoznamu sa zastaví)")
                          : player.repeat == AudioPlayer::Repeat::All ? tr ("Opakovanie: celý zoznam")
                                                                      : tr ("Opakovanie: jedna skladba stále dokola"));
        if (onSettingsChanged) onSettingsChanged();
    };
    shuffleB.onClick = [this]
    {
        player.shuffle = ! player.shuffle;
        update();
        if (onInfo) onInfo (player.shuffle ? tr ("Náhodné poradie: zapnuté (⏭ pustí náhodnú skladbu)")
                                           : tr ("Náhodné poradie: vypnuté (⏭ pustí ďalšiu v poradí)"));
        if (onSettingsChanged) onSettingsChanged();
    };

    volume.setSliderStyle (Slider::LinearHorizontal);
    volume.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    volume.setRange (0.0, 1.0, 0.01);
    volume.setValue (player.getVolume(), dontSendNotification);
    volume.setWantsKeyboardFocus (false);
    volume.setTooltip (tr ("Hlasitosť"));
    volume.setColour (Slider::trackColourId, col::wave.withAlpha (0.8f));
    volume.setColour (Slider::backgroundColourId, col::line);
    volume.setColour (Slider::thumbColourId, col::text);
    volume.onValueChange = [this] { player.setVolume ((float) volume.getValue()); if (onSettingsChanged) onSettingsChanged(); };
    addAndMakeVisible (volume);
    tempoB.setTooltip (tr ("Prehrávať krátke loopy v zvolenom tempe"));
    tempoB.setWantsKeyboardFocus (false);
    tempoB.setColour (TextButton::buttonOnColourId, col::accent);
    tempoB.onClick = [this] { showTempoMenu(); };
    addAndMakeVisible (tempoB);
    updateTempoButton();
    update();
}

void PlayerBar::update()
{
    updateTempoButton();
    playB.setIcon (player.isPlaying() ? Icon::Pause : Icon::Play);
    repeatB.setIcon (player.repeat == AudioPlayer::Repeat::One ? Icon::RepeatOne : Icon::Repeat);
    repeatB.setActive (player.repeat != AudioPlayer::Repeat::Off);
    shuffleB.setActive (player.shuffle);
    volume.setValue (player.getVolume(), dontSendNotification);
    const bool has = player.getCount() > 0;
    for (auto* b : { &prevB, &nextB }) b->setEnabled (has);
    if (player.isPlaying()) startTimerHz (10); else stopTimer();
    repaint();
}

void PlayerBar::updateTempoButton()
{
    const auto t = player.getSyncTempo();
    tempoB.setButtonText (t > 0 ? String::fromUTF8 ("♩ ") + String (roundToInt (t)) : tr ("♩ Tempo"));
    tempoB.setToggleState (t > 0, dontSendNotification);
}

void PlayerBar::showTempoMenu()
{
    PopupMenu m;
    m.addSectionHeader (tr ("Loopy hrať v tempe (mení aj výšku, ako re-pitch v DAW)"));
    m.addItem (1, tr ("Vypnuté – pôvodné tempo"), true, player.getSyncTempo() <= 0);
    for (int bpm : { 70, 80, 85, 90, 95, 100, 105, 110, 115, 120, 122, 124, 125, 126, 128, 130, 135, 140, 150, 160, 170, 174 })
        m.addItem (bpm, String (bpm) + " BPM", true, roundToInt (player.getSyncTempo()) == bpm);
    Component::SafePointer<PlayerBar> sp (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&tempoB), [sp] (int r)
    {
        if (sp == nullptr || r == 0) return;
        sp->player.setSyncTempo (r == 1 ? 0.0 : (double) r);
        sp->updateTempoButton();
        if (sp->onSettingsChanged) sp->onSettingsChanged();
        if (sp->onInfo) sp->onInfo (r == 1 ? tr ("Tempo: pôvodné") : tr ("Tempo: krátke loopy so známym BPM hrajú v ") + String (r) + " BPM");
    });
}

void PlayerBar::resized()
{
    auto r = getLocalBounds().reduced (6, 5);
    // vlavo: prehravac, za nim opakovanie a nahodne poradie
    for (auto* b : { &prevB, &playB, &stopB, &nextB, &repeatB, &shuffleB }) b->setBounds (r.removeFromLeft (r.getHeight() + 4).withTrimmedRight (4));
    autoB.setBounds (r.removeFromLeft (autoB.idealWidth (r.getHeight()) + 4).withTrimmedRight (4));
    r.removeFromLeft (6);
    volume.setBounds (r.removeFromRight (100).reduced (0, 4));
    r.removeFromRight (6);
    tempoB.setBounds (r.removeFromRight (78).reduced (0, 2));
    r.removeFromRight (8);
    timeArea = r.removeFromRight (96);
    titleArea = r.removeFromLeft (jmin (320, r.getWidth() / 2));
    r.removeFromLeft (10);
    progressArea = r.withSizeKeepingCentre (r.getWidth(), 6);
}

void PlayerBar::paint (Graphics& g)
{
    g.fillAll (col::panel);
    g.setColour (col::line);
    g.fillRect (0, 0, getWidth(), 1);

    const auto f = player.getCurrent();
    g.setFont (FontOptions (13.0f));
    if (f == File())
    {
        g.setColour (col::textDim);
        g.drawText (tr ("Vyber zvukový súbor – hudba hrá ďalej, aj keď prezeráš iné súbory"), titleArea.withRight (progressArea.getRight()),
                    Justification::centredLeft, true);
        return;
    }
    auto ta = titleArea;
    const auto& tg = player.getTags();
    if (tg.cover.isValid())
    {
        auto c = ta.removeFromLeft (ta.getHeight()).toFloat();
        g.drawImage (tg.cover, c, RectanglePlacement::centred);
        ta.removeFromLeft (8);
    }
    g.setColour (col::text);
    String title = tg.displayName (f);
    if (player.getCount() > 1 && player.getIndex() >= 0) title = String (player.getIndex() + 1) + "/" + String (player.getCount()) + "  " + title;
    g.drawText (title, ta, Justification::centredLeft, true);
    if (player.getQueueSize() > 0)
    {
        g.setColour (col::wave);
        g.setFont (FontOptions (11.5f));
        g.drawText (tr ("+") + String (player.getQueueSize()) + tr (" vo fronte"),
                    timeArea.translated (-timeArea.getWidth() - 4, 0), Justification::centredRight, false);
    }

    const double len = player.getLength();
    const float frac = len > 0 ? (float) jlimit (0.0, 1.0, player.getPosition() / len) : 0.0f;
    auto pr = progressArea.toFloat();
    g.setColour (col::line);
    g.fillRoundedRectangle (pr, 3.0f);
    g.setColour (col::wave);
    g.fillRoundedRectangle (pr.withWidth (pr.getWidth() * frac), 3.0f);
    g.setColour (col::text);
    g.fillEllipse (Rectangle<float> (10, 10).withCentre ({ pr.getX() + pr.getWidth() * frac, pr.getCentreY() }));

    g.setColour (col::textDim);
    g.setFont (FontOptions (12.5f));
    g.drawText (tt (player.getPosition()) + " / " + tt (len), timeArea, Justification::centredRight, false);
}

void PlayerBar::seekFrom (int x)
{
    if (player.getLength() <= 0) return;
    player.seek (jlimit (0.0, 1.0, (double) (x - progressArea.getX()) / jmax (1, progressArea.getWidth())) * player.getLength());
    repaint();
}

void PlayerBar::mouseDown (const MouseEvent& e)
{
    if (progressArea.expanded (0, 8).contains (e.getPosition())) seekFrom (e.x);
    else if (titleArea.contains (e.getPosition()) && onShowTrack && player.getCurrent() != File()) onShowTrack (player.getCurrent());
}

void PlayerBar::mouseDrag (const MouseEvent& e)
{
    if (progressArea.expanded (0, 8).contains (e.getMouseDownPosition())) seekFrom (e.x);
}
}
