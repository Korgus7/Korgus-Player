#include "Common.h"
#include "Popup.h"
#include "HeifImage.h"
#include "NetWin.h"
#include "MainComponent.h"
#include "VideoStrip.h"
#include "StartLog.h"
#include "ImageLoader.h"
#include "Archive.h"
#include "ExtraFormats.h"

namespace kp
{
class KorgusLook : public LookAndFeel_V4
{
public:
    KorgusLook()
    {
        setColourScheme ({ col::bg, col::panel, col::panel, col::line, col::text,
                           col::accent, col::selText, col::accentHi, col::text });
        setColour (TextButton::buttonColourId, col::panelHi);
        setColour (TextButton::textColourOffId, col::text);
        setColour (ScrollBar::thumbColourId, col::line.brighter (0.2f));
        setColour (TooltipWindow::backgroundColourId, col::panelHi);
        setColour (TooltipWindow::textColourId, col::text);
        setColour (TooltipWindow::outlineColourId, col::line);
        setColour (AlertWindow::backgroundColourId, kcPopupBg());
        setColour (AlertWindow::textColourId, col::text);
        setColour (AlertWindow::outlineColourId, col::line);
        setColour (TextEditor::backgroundColourId, col::light ? Colours::white : col::docBg);
        setColour (TextEditor::focusedOutlineColourId, kcFieldFocus());
        setColour (CaretComponent::caretColourId, col::text);   // blikajúci kurzor musí byť vidieť (predtým bledomodrý)
    }

    // ---- vyskakovacie okná (AlertWindow) jednotne ako FTP panel: bledé pozadie, bežné písmo, biele tlačidlá s rámikom
    static bool inAlert (const Component& c) { return dynamic_cast<const AlertWindow*> (c.getParentComponent()) != nullptr; }
    static bool isDefaultButton (const Button& b)
    {
        if (b.getProperties().contains ("kcSel")) return (bool) b.getProperties()["kcSel"];   // Commander: zvýraznené šípkami
        return b.isRegisteredForShortcut (KeyPress (KeyPress::returnKey));
    }
    Font getAlertWindowTitleFont() override   { return FontOptions (14.0f); }
    Font getAlertWindowMessageFont() override { return FontOptions (13.0f); }
    Font getAlertWindowFont() override        { return FontOptions (12.5f); }
    int getAlertWindowButtonHeight() override { return 27; }
    Font getTextButtonFont (TextButton& b, int h) override
    {
        if (inAlert (b)) return FontOptions (12.5f);
        return LookAndFeel_V4::getTextButtonFont (b, h);
    }
    Array<int> getWidthsForTextButtons (AlertWindow&, const Array<TextButton*>& buttons) override
    {
        Array<int> w;
        for (auto* b : buttons) w.add (jmax (90, GlyphArrangement::getStringWidthInt (FontOptions (12.5f), b->getButtonText()) + 28));
        return w;
    }
    AlertWindow* createAlertWindow (const String& title, const String& message, const String& b1, const String& b2, const String& b3,
                                    MessageBoxIconType icon, int numButtons, Component* associated) override
    {
        auto* w = LookAndFeel_V2::createAlertWindow (title, message, b1, b2, b3, icon, numButtons, associated);
        kcLayoutAlert (*w);
        return w;
    }
    void drawAlertBox (Graphics& g, AlertWindow& alert, const Rectangle<int>&, TextLayout&) override
    {
        kcPaintCard (g, alert.getLocalBounds());
        g.setColour (col::text);
        g.setFont (FontOptions (14.0f));
        g.drawText (alert.getName(), alert.getLocalBounds().removeFromTop (kcHeadH).reduced (12, 0), Justification::centred, true);
        const int w = alert.getWidth() - 2 * kcAlertPad;
        kcAlertTextLayout (alert, w).draw (g, Rectangle<float> ((float) kcAlertPad, (float) kcAlertTop, (float) w, (float) alert.getHeight()));
    }
    // políčka: biele s jasným rámikom, aktívne modré – hneď vidieť, kde sa píše
    void fillTextEditorBackground (Graphics& g, int w, int h, TextEditor& ed) override
    {
        if (! inAlert (ed)) { LookAndFeel_V4::fillTextEditorBackground (g, w, h, ed); return; }
        g.setColour (ed.findColour (TextEditor::backgroundColourId));
        g.fillRoundedRectangle (0.0f, 0.0f, (float) w, (float) h, 3.0f);
    }
    void drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& ed) override
    {
        if (! inAlert (ed)) { LookAndFeel_V4::drawTextEditorOutline (g, w, h, ed); return; }
        const bool on = ed.hasKeyboardFocus (true) && ! ed.isReadOnly();
        g.setColour (on ? kcFieldFocus() : kcFieldLine());
        g.drawRoundedRectangle (Rectangle<float> ((float) w, (float) h).reduced (on ? 1.0f : 0.5f), 3.0f, on ? 2.0f : 1.0f);
    }
    void drawButtonText (Graphics& g, TextButton& b, bool over, bool down) override
    {
        if (! inAlert (b)) { LookAndFeel_V4::drawButtonText (g, b, over, down); return; }
        g.setColour (b.isEnabled() ? col::text : col::textDim);
        g.setFont (FontOptions (12.5f));
        g.drawText (b.getButtonText(), b.getLocalBounds(), Justification::centred, true);
    }

    void drawButtonBackground (Graphics& g, Button& b, const Colour& bg, bool over, bool down) override
    {
        if (inAlert (b))
        {
            auto r = b.getLocalBounds().toFloat().reduced (0.5f);
            const bool def = isDefaultButton (b);
            g.setColour (down ? col::accent : (over ? col::accent.withAlpha (0.45f) : (col::light ? Colours::white : col::docBg)));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (def ? (col::light ? Colour (0xff2f5384) : Colour (0xff6d93c9)) : col::line);
            g.drawRoundedRectangle (r, 3.0f, def ? 1.4f : 1.0f);
            return;
        }
        auto c = bg;
        if (down) c = col::accent;
        else if (over) c = col::accentHi;
        g.setColour (c);
        g.fillRoundedRectangle (b.getLocalBounds().toFloat(), radius);
    }

    // bublina ako vo Windows: svetlý podklad s rámikom, okraj okolo textu, tieň dá systém
    static TextLayout tipLayout (const String& text, Colour c)
    {
        AttributedString a;
        a.setJustification (Justification::centredLeft);
        a.append (text, FontOptions (13.0f), c);
        TextLayout tl;
        tl.createLayoutWithBalancedLineLengths (a, 360.0f);
        return tl;
    }
    // bez zátvoriek na konci („Dva panely (F9)“ → „Dva panely“)
    static String tidyTip (const String& t)
    {
        auto s = t.trim();
        if (s.endsWithChar (')'))
            if (const int i = s.lastIndexOf (" ("); i > 0) s = s.substring (0, i).trimEnd();
        return s;
    }
    static Colour tipBg()     { return col::light ? Colour (0xfff9f9f9) : Colour (0xff2b2b2b); }
    static Colour tipText()   { return col::light ? Colour (0xff1a1a1a) : Colour (0xfff0f0f0); }
    static Colour tipBorder() { return col::light ? Colour (0xffc8c8c8) : Colour (0xff555555); }

    Rectangle<int> getTooltipBounds (const String& tip, Point<int> pos, Rectangle<int> area) override
    {
        const auto tl = tipLayout (tidyTip (tip), tipText());
        const int w = (int) std::ceil (tl.getWidth()) + 18, h = (int) std::ceil (tl.getHeight()) + 10;
        return Rectangle<int> (pos.x > area.getCentreX() ? pos.x - (w + 4) : pos.x + 4,
                               pos.y > area.getCentreY() ? pos.y - (h + 8) : pos.y + 22, w, h).constrainedWithin (area);
    }

    void drawTooltip (Graphics& g, const String& text, int w, int h) override
    {
        g.fillAll (tipBg());
        g.setColour (tipBorder());
        g.drawRect (0, 0, w, h, 1);
        tipLayout (tidyTip (text), tipText()).draw (g, Rectangle<float> (9.0f, 5.0f, (float) w - 18.0f, (float) h - 10.0f));
    }

    // ---- menu: jemne, ale citatelne – rovnake v Playeri aj v Commanderi
    Font getPopupMenuFont() override { return FontOptions (13.5f); }

    void drawPopupMenuBackground (Graphics& g, int w, int h) override
    {
        g.fillAll (col::panel);
        g.setColour (col::text.withAlpha (0.18f));
        g.drawRect (0, 0, w, h, 1);
    }

    void getIdealPopupMenuItemSize (const String& text, bool isSeparator, int, int& w, int& h) override
    {
        if (isSeparator) { w = 50; h = 11; return; }
        const auto f = getPopupMenuFont();
        const auto name = text.upToFirstOccurrenceOf ("\t", false, false), key = text.fromFirstOccurrenceOf ("\t", false, false);
        w = GlyphArrangement::getStringWidthInt (f, name) + 30 + 30 + (key.isNotEmpty() ? GlyphArrangement::getStringWidthInt (f, key) + 28 : 0);
        h = 28;
    }

    void drawPopupMenuItem (Graphics& g, const Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                            bool hasSubMenu, const String& text, const String& shortcutKeyText, const Drawable* icon, const Colour* textColour) override
    {
        if (isSeparator)
        {
            g.setColour (col::text.withAlpha (0.15f));
            g.fillRect (area.getX() + 12, area.getCentreY(), area.getWidth() - 24, 1);
            return;
        }
        auto r = area.reduced (4, 1);
        if (isHighlighted && isActive)
        {
            g.setColour (col::accentHi.withAlpha (col::light ? 0.22f : 0.38f));
            g.fillRoundedRectangle (r.toFloat(), 3.0f);
        }
        auto c = textColour != nullptr ? *textColour : col::text;
        if (! isActive) c = col::textDim.withAlpha (0.55f);
        g.setColour (c);
        auto tick = r.removeFromLeft (28).toFloat();
        if (icon != nullptr) icon->drawWithin (g, tick.reduced (7.0f), RectanglePlacement::centred, 1.0f);
        else if (isTicked)
        {
            // tenka fajka
            Path p;
            const auto t = tick.withSizeKeepingCentre (11.0f, 9.0f);
            p.startNewSubPath (t.getX(), t.getCentreY());
            p.lineTo (t.getX() + t.getWidth() * 0.38f, t.getBottom());
            p.lineTo (t.getRight(), t.getY());
            g.strokePath (p, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        if (hasSubMenu)
        {
            const auto a = r.removeFromRight (20).toFloat().withSizeKeepingCentre (5.0f, 9.0f);
            Path p;
            p.startNewSubPath (a.getX(), a.getY());
            p.lineTo (a.getRight(), a.getCentreY());
            p.lineTo (a.getX(), a.getBottom());
            g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setFont (getPopupMenuFont());
        auto name = text, key = shortcutKeyText;
        if (name.containsChar ('\t')) { key = name.fromFirstOccurrenceOf ("\t", false, false); name = name.upToFirstOccurrenceOf ("\t", false, false); }
        if (key.isNotEmpty())
        {
            g.setColour (c.withMultipliedAlpha (0.6f));
            g.drawText (key, r.withTrimmedRight (10), Justification::centredRight, true);
            g.setColour (c);
        }
        g.drawFittedText (name, r.withTrimmedRight (10), Justification::centredLeft, 1);
    }

    // sipky v strome priecinkov: tenke ako vo Windows 11 (› zatvorene, ⌄ otvorene)
    void drawTreeviewPlusMinusBox (Graphics& g, const Rectangle<float>& area, Colour, bool isOpen, bool isMouseOver) override
    {
        const auto c = area.getCentre();
        const float s = jmin (area.getWidth(), area.getHeight()) * 0.22f + 1.5f;
        Path p;
        if (isOpen) { p.startNewSubPath (c.x - s, c.y - s * 0.5f); p.lineTo (c.x, c.y + s * 0.5f); p.lineTo (c.x + s, c.y - s * 0.5f); }
        else        { p.startNewSubPath (c.x - s * 0.5f, c.y - s); p.lineTo (c.x + s * 0.5f, c.y); p.lineTo (c.x - s * 0.5f, c.y + s); }
        g.setColour (isMouseOver ? col::text : col::textDim);
        g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    // nadpisy v menu (Vzhľad, Jazyk, Zvuk…) obyčajným písmom, nie tučným
    void drawPopupMenuSectionHeader (Graphics& g, const Rectangle<int>& area, const String& name) override
    {
        g.setFont (FontOptions (12.0f));
        g.setColour (col::textDim);
        g.drawFittedText (name, area.getX() + 14, area.getY() + 2, area.getWidth() - 18, area.getHeight() - 4, Justification::bottomLeft, 1);
    }

    void drawStretchableLayoutResizerBar (Graphics& g, int w, int h, bool, bool isMouseOver, bool isMouseDragging) override
    {
        g.fillAll (col::bg);
        g.setColour (isMouseOver || isMouseDragging ? col::accentHi : col::line);
        g.fillRect (w / 2, 0, 1, h);
    }
};

class App : public JUCEApplication
{
    std::unique_ptr<VideoStrip> stripTest;
    std::unique_ptr<TimedCallback> stripTimer;
    int stripTicks = 0;
public:
    const String getApplicationName() override { return "Korgus Player"; }
    const String getApplicationVersion() override { return KP_VERSION; }
    // jeden Player: dalsi otvoreny subor (dvojklik v Prieskumnikovi) sa ukaze v uz spustenom okne
    bool moreThanOneInstanceAllowed() override
    {
        const auto c = getCommandLineParameters();
        const bool many = c.contains ("--selftest") || c.startsWith ("--decode") || c.contains ("--updated") || c.contains ("--restart") || c.startsWith ("--strip") || c.startsWith ("--cut") || c.startsWith ("--vconv") || c.startsWith ("--test");
        if (! many) netwin::allowForegroundForAny();   // toto spustenie (z Prieskumníka) smie pustiť bežiaci Player dopredu
        return many;
    }
    void anotherInstanceStarted (const String& cmd) override
    {
        if (window == nullptr) return;
        const auto arg = cmd.unquoted().trim();
        if (window->isMinimised()) window->setMinimised (false);
        window->toFront (true);
        if (auto* peer = window->getPeer()) netwin::forceForeground (peer->getNativeHandle());   // Windows inak okno len rozbliká na lište
        if (arg.isNotEmpty() && File::isAbsolutePath (arg))
            if (auto* mc = dynamic_cast<MainComponent*> (window->getContentComponent()))
                mc->openFromExplorer (File (arg));
    }

    void initialise (const String& commandLine) override
    {
        // kontrola, či Windows program pustí (rovnako ako v Sequenceri)
        if (commandLine.contains ("--selftest")) { quit(); return; }
        if (commandLine.contains ("--updated") || commandLine.contains ("--restart")) Thread::sleep (1500);   // po aktualizacii / zmene vzhladu pockat, kym sa stary Player zavrie

        // test filmového pásu: --strip <video> <výstup.png> [od] [do]
        if (commandLine.startsWith ("--strip"))
        {
            auto args = StringArray::fromTokens (commandLine, true);
            const File in (args[1].unquoted()), out (args[2].unquoted());
            const double d = probeVideoDuration (in);
            std::cout << "dlzka: " << d << " s" << std::endl;
            stripTest = std::make_unique<VideoStrip>();
            stripTest->setSize (900, VideoStrip::stripH);
            stripTest->setFile (in);
            stripTest->setDuration (d);
            if (args.size() > 4) stripTest->setViewForTest (args[3].getDoubleValue(), args[4].getDoubleValue());
            stripTimer = std::make_unique<TimedCallback> ([this, out]
            {
                if (stripTest->readyThumbs() < 8 && ++stripTicks < 100) return;
                std::cout << "nahlady: " << stripTest->readyThumbs() << std::endl;
                auto img = stripTest->createComponentSnapshot (stripTest->getLocalBounds());
                FileOutputStream os (out); os.setPosition (0); os.truncate();
                PNGImageFormat().writeImageToStream (img, os);
                stripTimer->stopTimer();
                quit();
            });
            stripTimer->startTimer (200);
            return;
        }
        // test ulozenia vyrezu videa: --cut <video> <od> <do>
        if (commandLine.startsWith ("--cut"))
        {
            auto args = StringArray::fromTokens (commandLine, true);
            String msg;
            const auto out = videocut::run (File (args[1].unquoted()), args[2].getDoubleValue(), args[3].getDoubleValue(),
                                            [] (float p) { std::cout << roundToInt (p * 100) << "% " << std::flush; }, msg);
            std::cout << std::endl << msg << " -> " << out.getFullPathName() << std::endl;
            quit();
            return;
        }

        // testy pri zostavení (CI): --test → náhľady, ZIP, premenovanie s diakritikou
        if (commandLine.startsWith ("--test"))
        {
            int fails = 0;
            auto check = [&fails] (const String& name, bool ok, const String& info = {})
            {
                std::cout << (ok ? "OK    " : "CHYBA ") << name.toRawUTF8() << (info.isNotEmpty() ? "  (" + info + ")" : String()).toRawUTF8() << std::endl;
                if (! ok) ++fails;
            };
            const auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("korgus-test");
           #if KP_HAS_HEIF
            check ("HEIC dekoder (libheif)", kp::heif::available());
           #endif
            dir.deleteRecursively();
            dir.createDirectory();
            // obrázky s diakritikou v názve
            Image im (Image::RGB, 640, 480, true);
            { Graphics g (im); g.fillAll (Colours::darkslategrey); g.setColour (Colours::orange); g.fillEllipse (100, 80, 300, 300); }
            const auto png = dir.getChildFile (String::fromUTF8 ("Žltý kôň.png")), jpg = dir.getChildFile (String::fromUTF8 ("fotka čľšť.jpg"));
            { FileOutputStream o (png); PNGImageFormat().writeImageToStream (im, o); }
            { FileOutputStream o (jpg); JPEGImageFormat().writeImageToStream (im, o); }
            for (auto& f : { png, jpg })
            {
                const auto t = img::loadThumb (f, 160);
                check ("náhľad " + f.getFileName(), t.isValid() && jmax (t.getWidth(), t.getHeight()) <= 160 && t.getWidth() > 0, String (t.getWidth()) + "x" + String (t.getHeight()));
                const auto full = img::loadFull (f, 4000);
                check ("načítanie " + f.getFileName(), full.image.isValid() && full.origW == 640 && full.origH == 480, String (full.origW) + "x" + String (full.origH));
            }
            // ZIP: zbaliť, prečítať zoznam, rozbaliť a porovnať
            dir.getChildFile (String::fromUTF8 ("podpriečinok")).createDirectory();
            dir.getChildFile (String::fromUTF8 ("podpriečinok/text ä.txt")).replaceWithText (String::fromUTF8 ("Dobrý deň"));
            const auto zip = dir.getSiblingFile ("korgus-test.zip");
            zip.deleteFile();
            String err;
            Array<File> items { png, jpg, dir.getChildFile (String::fromUTF8 ("podpriečinok")) };
            check ("ZIP zbaliť", archive::createZip (items, dir, zip, nullptr, err) && zip.getSize() > 0, err);
            std::vector<ArcItem> list;
            check ("ZIP zoznam", archive::list (zip, list, err) && list.size() >= 3, String ((int) list.size()) + " položiek " + err);
            const auto out = dir.getSiblingFile ("korgus-test-out");
            out.deleteRecursively();
            check ("ZIP rozbaliť", archive::extractAll (zip, out, nullptr, err), err);
            check ("ZIP obsah", out.getChildFile (String::fromUTF8 ("podpriečinok/text ä.txt")).loadFileAsString() == String::fromUTF8 ("Dobrý deň")
                                && out.getChildFile (png.getFileName()).getSize() == png.getSize());
            // premenovanie s diakritikou a späť
            const auto renamed = dir.getChildFile (String::fromUTF8 ("Ďaľší názov – ťažký.png"));
            check ("premenovať", png.moveFileTo (renamed) && renamed.existsAsFile() && ! png.exists());
            check ("premenovať späť", renamed.moveFileTo (png) && png.existsAsFile());
            dir.deleteRecursively(); out.deleteRecursively(); zip.deleteFile();
            std::cout << (fails == 0 ? "VSETKO OK" : "CHYBY: " + String (fails)) << std::endl;
            setApplicationReturnValue (fails == 0 ? 0 : 1);
            quit();
            return;
        }

        // test prevodu videa: --vconv <vstup> <výstup> <formát> <výška> <kvalita>
        if (commandLine.startsWith ("--vconv"))
        {
            auto args = StringArray::fromTokens (commandLine, true);
            videoconv::Options o;
            o.format = args[3].getIntValue(); o.height = args[4].getIntValue(); o.quality = args[5].getIntValue();
            String msg;
            const File out (args[2].unquoted());
            const bool ok = videoconv::run (args[1].unquoted(), out, o, [] (float p) { std::cout << roundToInt (p * 100) << "% " << std::flush; }, nullptr, msg);
            std::cout << std::endl << (ok ? "OK " : "CHYBA ") << msg << " -> " << out.getFullPathName() << " " << out.getSize() << std::endl;
            quit();
            return;
        }

        // test dekódovania: --decode <súbor> <výstup.f32>  (float32 prekladané kanály)
        if (commandLine.startsWith ("--decode"))
        {
            auto args = StringArray::fromTokens (commandLine, true);
            AudioFormatManager fm;
            registerAllFormats (fm);
            const File in (args[1].unquoted()), out (args[2].unquoted());
            std::unique_ptr<AudioFormatReader> byExt (fm.createReaderFor (in));
            std::unique_ptr<AudioFormatReader> byStream (fm.createReaderFor (in.createInputStream()));
            std::cout << "podla pripony: " << (byExt ? byExt->getFormatName() : String ("-"))
                      << " | podla obsahu: " << (byStream ? byStream->getFormatName() : String ("-")) << std::endl;
            if (byExt)
            {
                std::cout << byExt->sampleRate << " Hz, " << byExt->numChannels << " k, " << byExt->bitsPerSample
                          << " bit, " << byExt->lengthInSamples << " vzoriek" << std::endl;
                AudioBuffer<float> b ((int) byExt->numChannels, (int) byExt->lengthInSamples);
                byExt->read (&b, 0, b.getNumSamples(), 0, true, true);
                FileOutputStream os (out);
                os.setPosition (0); os.truncate();
                for (int i = 0; i < b.getNumSamples(); ++i)
                    for (int c = 0; c < b.getNumChannels(); ++c) os.writeFloat (b.getSample (c, i));
            }
            quit();
            return;
        }

        startlog::mark (commandLine.contains ("--updated") ? "start programu (po aktualizácii, s čakaním 1,5 s)" : "start programu");
        {
            PropertiesFile::Options o;
            o.applicationName = "Korgus Player";
            o.filenameSuffix = ".settings";
            o.folderName = "Korgus Player";
            o.osxLibrarySubFolder = "Application Support";
            PropertiesFile pf (o);
            col::applyTheme (pf.getBoolValue ("lightTheme", false));
            // doterajší používatelia ostanú v slovenčine, noví podľa jazyka Windows
            const auto sys = SystemStats::getUserLanguage();
            const bool skDefault = pf.containsKey ("lastFolder") || sys.startsWithIgnoreCase ("sk") || sys.startsWithIgnoreCase ("cs");
            english = pf.getValue ("lang", skDefault ? "sk" : "en") == "en";
        }
        look = std::make_unique<KorgusLook>();
        LookAndFeel::setDefaultLookAndFeel (look.get());
        startlog::mark ("nastavenia a vzhľad");
        window = std::make_unique<Window> (commandLine);
        startlog::mark ("okno hotové");
        restartUI = [this]
        {
            // zmena farby / jazyka: Player sa uloží, zavrie a spustí znova ako nový proces
            // (obnova okna v tom istom procese na niektorých PC skončila zavretím bez znovuotvorenia)
            MessageManager::callAsync ([this]
            {
                if (window != nullptr)
                    if (auto* mc = dynamic_cast<MainComponent*> (window->getContentComponent()))
                        mc->prepareToQuit();   // zvuk a video stíšiť skôr, než sa okno zruší
                window = nullptr;   // uloží nastavenia
                const auto exe = File::getSpecialLocation (File::currentExecutableFile);
                if (! exe.startAsProcess ("--restart"))
                {
                    // náhradne: obnoviť okno v tomto procese
                    PropertiesFile::Options o;
                    o.applicationName = "Korgus Player";
                    o.filenameSuffix = ".settings";
                    o.folderName = "Korgus Player";
                    o.osxLibrarySubFolder = "Application Support";
                    PropertiesFile pf (o);
                    col::applyTheme (pf.getBoolValue ("lightTheme", false));
                    english = pf.getValue ("lang", english ? "en" : "sk") == "en";
                    auto newLook = std::make_unique<KorgusLook>();
                    LookAndFeel::setDefaultLookAndFeel (newLook.get());
                    look = std::move (newLook);
                    window = std::make_unique<Window> (String());
                    return;
                }
                quit();
            });
        };
    }

    // poistka: ak by sa program pri zatvarani zasekol (ovladac, mobil, zvukova karta…), po 5 s sa ukonci natvrdo,
    // aby neostal bezat skryty a nedrzal subor (aktualizacia, instalator)
    static void exitWatchdog()
    {
        static std::atomic<bool> started { false };
        if (started.exchange (true)) return;
        std::thread ([] { std::this_thread::sleep_for (std::chrono::seconds (5)); std::_Exit (0); }).detach();
    }

    void shutdown() override
    {
        exitWatchdog();
        restartUI = nullptr;
        window = nullptr;
        LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override { exitWatchdog(); quit(); }

private:
    class Window : public DocumentWindow
    {
    public:
        explicit Window (const String& cmd)
            : DocumentWindow ("Korgus Player " + String (KP_VERSION), col::bg, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            auto* mc = new MainComponent (cmd);
            startlog::mark ("hlavná časť vytvorená");
            setContentOwned (mc, true);
            setResizable (true, false);
            setResizeLimits (800, 500, 10000, 10000);

            const auto state = mc->settings().getValue ("window");
            if (state.isEmpty() || ! restoreWindowStateFromString (state))
                centreWithSize (1400, 860);
            setVisible (true);
            startlog::mark ("okno zobrazené");
            mc->focusGrid();
        }

        ~Window() override { saveState(); }

        void saveState()
        {
            if (stateSaved) return;
            stateSaved = true;
            if (auto* mc = dynamic_cast<MainComponent*> (getContentComponent()))
                mc->settings().setValue ("window", getWindowStateAsString());
        }

        // po aktivácii okna musí mať klávesnicu mriežka, aby šípky fungovali hneď
        void activeWindowStatusChanged() override
        {
            DocumentWindow::activeWindowStatusChanged();
            if (isActiveWindow())
                if (auto* mc = dynamic_cast<MainComponent*> (getContentComponent()))
                    if (! mc->hasKeyboardFocus (true))
                        mc->focusGrid();
        }

        // po zavretí dialógu alebo návrate z iného programu môže klávesnica ostať na samotnom okne –
        // šípky, Esc aj F-klávesy by potom nerobili nič, preto ju hneď posunúť ďalej
        void focusGained (FocusChangeType) override
        {
            Component::SafePointer<Window> sp (this);
            MessageManager::callAsync ([sp]
            {
                if (sp == nullptr || ! sp->hasKeyboardFocus (false)) return;
                if (auto* m = Component::getCurrentlyModalComponent())
                {
                    if (! sp->isParentOf (m)) return;
                    if (auto* w = dynamic_cast<AlertWindow*> (m)) kcFocusAlert (*w); else m->grabKeyboardFocus();
                    return;
                }
                if (auto* mc = dynamic_cast<MainComponent*> (sp->getContentComponent())) mc->focusGrid();
            });
        }

        // okno zmizne hneď; upratovanie (vlákna náhľadov, zvuk, video) prebehne už bez neho
        void closeButtonPressed() override
        {
            saveState();
            if (auto* mc = dynamic_cast<MainComponent*> (getContentComponent()))
                mc->prepareToQuit();
            setVisible (false);
            JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        bool stateSaved = false;
    };

    std::unique_ptr<KorgusLook> look;
    std::unique_ptr<Window> window;
};
}

START_JUCE_APPLICATION (kp::App)
