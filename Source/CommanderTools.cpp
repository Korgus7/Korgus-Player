// Korgus Commander – doplnky: rýchly náhľad, obľúbené, hromadné premenovanie, hľadanie,
// porovnanie podľa obsahu, synchronizácia priečinkov
#include "Commander.h"
#include <regex>
#include <set>
#include <unordered_map>

namespace kp
{
namespace
{
    String items (int n)
    {
        return String (n) + (n == 1 ? tr (" položka") : (n >= 2 && n <= 4 ? tr (" položky") : tr (" položiek")));
    }

    // okno so zoznamom (výsledky hľadania, porovnanie, synchronizácia)
    class ListWindow : public Component, private ListBoxModel
    {
    public:
        ListWindow (const String& t, const StringArray& l, const String& action, bool mono) : title (t), lines (l), monospace (mono)
        {
            setWantsKeyboardFocus (true);
            list.setModel (this);
            list.setRowHeight (20);
            list.setColour (ListBox::backgroundColourId, col::docBg);
            list.setColour (ListBox::outlineColourId, col::line);
            list.setOutlineThickness (1);
            addAndMakeVisible (list);
            setOpaque (false);
            closeB.onClick = [this] { if (onClose) onClose(); };
            addAndMakeVisible (closeB);
            if (action.isNotEmpty())
            {
                actionB.setButtonText (action);
                actionB.onClick = [this] { if (onAction) onAction(); };
                addAndMakeVisible (actionB);
            }
        }
        std::function<void()> onAction, onClose;
        std::function<void (int)> onPick;
        ListBox list;

        juce::Rectangle<int> card() const { return getLocalBounds().reduced (kcPopupM); }
        void paint (Graphics& g) override
        {
            kcPaintPopup (g, card());
            g.setColour (col::text);
            g.setFont (FontOptions (14.0f));
            g.drawText (title, card().removeFromTop (kcHeadH).reduced (40, 0), Justification::centred, true);
        }
        void resized() override
        {
            closeB.setBounds (card().getRight() - 32, card().getY() + 4, 28, 28);
            auto r = card().reduced (12).withTrimmedTop (24);
            if (actionB.isVisible())
            {
                auto b = r.removeFromBottom (31).withTrimmedTop (6);
                actionB.setBounds (b.withSizeKeepingCentre (jmax (110, GlyphArrangement::getStringWidthInt (FontOptions (12.5f), actionB.getButtonText()) + 28), b.getHeight()));
            }
            list.setBounds (r);
        }
        bool keyPressed (const KeyPress& k) override
        {
            if (k.isKeyCode (KeyPress::escapeKey)) { if (onClose) onClose(); return true; }
            return false;
        }

    private:
        String title;
        StringArray lines;
        bool monospace;
        TcButton actionB { true };
        CloseX closeB;
        int getNumRows() override { return lines.size(); }
        void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
        {
            if (selected) { g.setColour (col::accent); g.fillRect (0, 0, w, h); }
            const String& s = lines[row];
            Colour c = col::text;
            if (s.startsWithChar ('+')) c = Colour (0xff7fbf7a);
            else if (s.startsWithChar ('-')) c = Colour (0xffe5605a);
            g.setColour (selected ? col::selText : c);
            g.setFont (monospace ? FontOptions (Font::getDefaultMonospacedFontName(), 12.5f, Font::plain) : FontOptions (12.5f));
            g.drawText (s, 8, 0, w - 12, h, Justification::centredLeft, true);
        }
        void listBoxItemDoubleClicked (int row, const MouseEvent&) override { if (onPick) onPick (row); }
        void returnKeyPressed (int row) override { if (onPick) onPick (row); }
    };

    struct Info { bool dir = false; int64 size = 0; Time mod; };
    using Tree = std::map<String, Info>;

    void walkLocal (const File& dir, Tree& t, TaskJob& j)
    {
        for (const auto& e : RangedDirectoryIterator (dir, true, "*", File::findFilesAndDirectories | File::ignoreHiddenFiles))
        {
            if (j.cancelled) return;
            t[e.getFile().getRelativePathFrom (dir).replaceCharacter ('\\', '/')] = { e.isDirectory(), e.isDirectory() ? 0 : e.getFileSize(), e.getModificationTime() };
        }
    }

    // prehľad diskov: jeden riadok na disk – ikona, názov, čiara obsadenia (% v nej), veľkosť; okno s tieňom
    class DriveWindow : public Component
    {
    public:
        static constexpr int M = 16;          // okraj na tieň
        static constexpr int rowH = 34, headH = 50;
        explicit DriveWindow (std::function<bool (const File&)> usb) : isUsb (std::move (usb))
        {
            setOpaque (false);
            setWantsKeyboardFocus (true);
            Array<File> roots;
            File::findFileSystemRoots (roots);
            for (auto& r : roots)
                if (r.isDirectory()) drives.push_back ({ r, r.getVolumeLabel(), r.getBytesFreeOnVolume(), r.getVolumeTotalSize() });
        }
        std::function<void()> onClose;
        std::function<void (const File&)> onPick;
        void paint (Graphics& g) override
        {
            kcPaintPopup (g, cardRect());
            g.setColour (col::text);
            g.setFont (FontOptions (14.0f));
            g.drawText (tr ("Prehľad diskov"), cardRect().removeFromTop (kcHeadH).reduced (40, 0), Justification::centred, true);
            // krížik
            {
                auto x = closeRect().toFloat();
                if (closeHover) { g.setColour (col::panelHi); g.fillRoundedRectangle (x, 3.0f); }
                g.setColour (col::text.withAlpha (0.8f));
                auto c = x.withSizeKeepingCentre (10.0f, 10.0f);
                g.drawLine ({ c.getTopLeft(), c.getBottomRight() }, 1.3f);
                g.drawLine ({ c.getBottomLeft(), c.getTopRight() }, 1.3f);
            }
            const auto iconCol = col::light ? Colour (0xff4f5a68) : Colour (0xffc3cad4);
            for (size_t i = 0; i < drives.size(); ++i)
            {
                const auto& d = drives[i];
                auto r = rowRect ((int) i);
                if ((int) i == hover) { g.setColour (col::panelHi.withAlpha (0.7f)); g.fillRoundedRectangle (r.toFloat().expanded (4.0f, 0.0f), 3.0f); }
                else if (i > 0) { g.setColour (col::line.withAlpha (0.45f)); g.fillRect ((float) r.getX(), (float) r.getY(), (float) r.getWidth(), 1.0f); }
                auto ic = r.toFloat().withWidth (24.0f);
                if (isUsb != nullptr && isUsb (d.root)) kcDrawUsbIcon (g, ic.withSizeKeepingCentre (21.0f, 14.0f), iconCol);
                else kcDrawDriveIcon (g, ic, iconCol);
                g.setColour (col::text);
                g.setFont (FontOptions (13.5f));
                const auto name = d.root.getFullPathName().trimCharactersAtEnd ("\\/") + (d.label.isNotEmpty() ? "  " + d.label : String());
                g.drawText (name, r.withTrimmedLeft (32).withWidth (130), Justification::centredLeft, true);

                const double used = d.total > 0 ? jlimit (0.0, 1.0, 1.0 - (double) d.free / (double) d.total) : 0.0;
                auto bar = Rectangle<float> ((float) r.getX() + 164.0f, (float) r.getCentreY() - 7.0f, (float) r.getWidth() - 164.0f - 236.0f, 14.0f);
                g.setColour (col::light ? Colour (0xffe4e9f0) : col::docBg);
                g.fillRoundedRectangle (bar, 1.0f);
                auto fillR = bar.withWidth ((float) (bar.getWidth() * used));
                if (fillR.getWidth() >= 2.0f)
                {
                    const bool full = used > 0.9;
                    g.setColour (full ? Colour (0xffc2655e) : Colour (0xff7096c9));   // ploché, bez tieňovania
                    g.fillRoundedRectangle (fillR, 1.0f);
                }
                const String pct = String (roundToInt (used * 100)) + " %";
                g.setFont (FontOptions (11.5f));
                if (fillR.getWidth() >= 44.0f) { g.setColour (Colours::white); g.drawText (pct, bar.withTrimmedLeft (6.0f), Justification::centredLeft, false); }
                else { g.setColour (col::text); g.drawText (pct, bar.withTrimmedLeft (fillR.getWidth() + 6.0f), Justification::centredLeft, false); }

                g.setColour (col::text.withAlpha (0.85f));
                g.setFont (FontOptions (12.5f));
                g.drawText (sizeText (d.free) + tr (" voľných z ") + sizeText (d.total), r.withTrimmedLeft (r.getWidth() - 220), Justification::centredRight, true);
            }
        }
        void mouseMove (const MouseEvent& e) override
        {
            const int h = rowAt (e.getPosition());
            const bool ch = closeRect().contains (e.getPosition());
            if (h != hover || ch != closeHover) { hover = h; closeHover = ch; repaint(); }
        }
        void mouseExit (const MouseEvent&) override { hover = -1; closeHover = false; repaint(); }
        void mouseUp (const MouseEvent& e) override
        {
            if (closeRect().contains (e.getPosition())) { if (onClose) onClose(); return; }
            const int r = rowAt (e.getPosition());
            if (r >= 0 && onPick) onPick (drives[(size_t) r].root);
            else if (! cardRect().contains (e.getPosition()) && onClose) onClose();
        }
        bool keyPressed (const KeyPress& k) override { if (k.isKeyCode (KeyPress::escapeKey)) { if (onClose) onClose(); return true; } return false; }
        int preferredWidth() const  { return 700 + 2 * M; }
        int preferredHeight() const { return headH + (int) drives.size() * rowH + 14 + 2 * M; }

    private:
        struct D { File root; String label; int64 free, total; };
        std::vector<D> drives;
        std::function<bool (const File&)> isUsb;
        int hover = -1;
        bool closeHover = false;
        Rectangle<int> cardRect() const  { return getLocalBounds().reduced (M); }
        Rectangle<int> closeRect() const { auto c = cardRect(); return { c.getRight() - 32, c.getY() + 3, 28, 28 }; }
        Rectangle<int> rowRect (int i) const { auto c = cardRect(); return { c.getX() + 18, c.getY() + headH + i * rowH, c.getWidth() - 36, rowH }; }
        int rowAt (Point<int> p) const { for (int i = 0; i < (int) drives.size(); ++i) if (rowRect (i).contains (p)) return i; return -1; }
    };

    // čo zaberá miesto: mapa priečinka (obdĺžniky podľa veľkosti)
    class SpaceWindow : public Component
    {
    public:
        explicit SpaceWindow (const File& start)
        {
            setWantsKeyboardFocus (true);
            setOpaque (false);
            for (Component* b : { (Component*) &upB, (Component*) &openB, (Component*) &closeB }) addAndMakeVisible (b);
            upB.setButtonText (tr ("O úroveň vyššie"));
            openB.setButtonText (tr ("Otvoriť v paneli"));
            upB.onClick = [this] { if (dir.getParentDirectory() != dir) load (dir.getParentDirectory()); };
            openB.onClick = [this] { if (onOpen) onOpen (dir); };
            closeB.onClick = [this] { if (onClose) onClose(); };
            load (start);
        }
        ~SpaceWindow() override { *alive = false; }
        std::function<void()> onClose;
        std::function<void (const File&)> onOpen;

        void load (const File& d)
        {
            dir = d;
            items.clear();
            rects.clear();
            loading = true;
            repaint();
            const int gen = ++generation;
            auto life = alive;
            Component::SafePointer<SpaceWindow> sp (this);
            Thread::launch ([d, gen, sp, life]
            {
                std::vector<Item> v;
                for (const auto& e : RangedDirectoryIterator (d, false, "*", File::findFilesAndDirectories))
                {
                    if (! *life) return;
                    Item it { e.getFile(), e.isDirectory(), 0 };
                    if (it.dir)
                        for (const auto& x : RangedDirectoryIterator (it.file, true, "*", File::findFiles))
                        {
                            if (! *life) return;
                            it.size += x.getFileSize();
                        }
                    else it.size = e.getFileSize();
                    v.push_back (it);
                }
                std::sort (v.begin(), v.end(), [] (const Item& a, const Item& b) { return a.size > b.size; });
                MessageManager::callAsync ([sp, v, gen]
                {
                    if (sp == nullptr || sp->generation != gen) return;
                    sp->items = v;
                    sp->loading = false;
                    sp->layout();
                    sp->repaint();
                });
            });
        }

        void paint (Graphics& g) override
        {
            kcPaintPopup (g, card());
            int64 total = 0;
            for (auto& i : items) total += i.size;
            g.setColour (col::text);
            g.setFont (FontOptions (14.0f));
            g.drawText (tr ("Čo zaberá miesto: ") + dir.getFullPathName() + (loading ? String() : "  (" + sizeText (total) + ")"),
                        card().removeFromTop (kcHeadH).reduced (40, 0), Justification::centred, true);
            auto area = mapArea();
            if (loading)
            {
                g.setFont (FontOptions (12.5f));
                g.drawText (tr ("Počítam veľkosti priečinkov…"), area, Justification::centred, true);
                return;
            }
            const Colour tones[] = { Colour (0xff2d4362), Colour (0xff3b5a7a), Colour (0xff4a6a5a), Colour (0xff5a4f6e), Colour (0xff6a5a3e), Colour (0xff3e6266) };
            for (size_t i = 0; i < rects.size(); ++i)
            {
                const auto& it = items[i];
                auto r = rects[i].reduced (1.0f);
                g.setColour ((int) i == hover ? tones[i % 6].brighter (0.35f) : (it.dir ? tones[i % 6] : col::panelHi));
                g.fillRoundedRectangle (r, 3.0f);
                if (r.getWidth() > 50 && r.getHeight() > 26)
                {
                    g.setColour (col::selText);
                    g.setFont (FontOptions (12.5f));
                    auto t = r.reduced (5.0f, 3.0f);
                    g.drawText (it.file.getFileName(), t.removeFromTop (16.0f).toNearestInt(), Justification::topLeft, true);
                    g.setFont (FontOptions (12.0f));
                    g.drawText (sizeText (it.size), t.removeFromTop (15.0f).toNearestInt(), Justification::topLeft, true);
                }
            }
        }
        void resized() override
        {
            closeB.setBounds (card().getRight() - 32, card().getY() + 4, 28, 28);
            auto b = card().reduced (12).removeFromBottom (25).withSizeKeepingCentre (2 * 130 + 8, 25);   // tlačidlá v strede
            upB.setBounds (b.removeFromLeft (130));
            b.removeFromLeft (8);
            openB.setBounds (b.removeFromLeft (130));
            layout();
        }
        void mouseMove (const MouseEvent& e) override { const int h = at (e.position); if (h != hover) { hover = h; repaint(); } }
        void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
        void mouseUp (const MouseEvent& e) override
        {
            const int i = at (e.position);
            if (i < 0) return;
            if (e.mods.isPopupMenu() || ! items[(size_t) i].dir) { if (onOpen) onOpen (items[(size_t) i].dir ? items[(size_t) i].file : dir); return; }
            load (items[(size_t) i].file);
        }
        bool keyPressed (const KeyPress& k) override
        {
            if (k.isKeyCode (KeyPress::escapeKey)) { if (onClose) onClose(); return true; }
            if (k.isKeyCode (KeyPress::backspaceKey)) { upB.triggerClick(); return true; }
            return false;
        }

    private:
        struct Item { File file; bool dir; int64 size; };
        File dir;
        std::vector<Item> items;
        std::vector<Rectangle<float>> rects;
        bool loading = false;
        int hover = -1, generation = 0;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);
        TcButton upB, openB { true };
        CloseX closeB;
        juce::Rectangle<int> card() const { return getLocalBounds().reduced (kcPopupM); }
        juce::Rectangle<int> mapArea() const { return card().reduced (12).withTrimmedTop (24).withTrimmedBottom (35); }
        int at (Point<float> p) const { for (size_t i = 0; i < rects.size(); ++i) if (rects[i].contains (p)) return (int) i; return -1; }

        // squarified treemap
        void layout()
        {
            rects.assign (items.size(), {});
            int64 total = 0;
            size_t n = 0;
            for (auto& i : items) { if (i.size <= 0) break; total += i.size; ++n; }
            if (n == 0 || total <= 0) return;
            auto area = mapArea().toFloat();
            const double scale = (double) area.getWidth() * area.getHeight() / (double) total;
            size_t i = 0;
            while (i < n && area.getWidth() > 1 && area.getHeight() > 1)
            {
                const bool horiz = area.getWidth() >= area.getHeight();
                const double side = horiz ? area.getHeight() : area.getWidth();
                size_t j = i;
                double sum = 0, best = 1e30;
                while (j < n)
                {
                    const double s2 = sum + items[j].size * scale;
                    const double len = s2 / side;
                    double worst = 0;
                    for (size_t k = i; k <= j; ++k)
                    {
                        const double other = items[k].size * scale / len;
                        worst = jmax (worst, jmax (len / other, other / len));
                    }
                    if (worst > best) break;
                    best = worst;
                    sum = s2;
                    ++j;
                }
                const float len = (float) (sum / side);
                float pos = horiz ? area.getY() : area.getX();
                for (size_t k = i; k < j; ++k)
                {
                    const float other = (float) (items[k].size * scale / len);
                    rects[k] = horiz ? Rectangle<float> (area.getX(), pos, len, other) : Rectangle<float> (pos, area.getY(), other, len);
                    pos += other;
                }
                if (horiz) area.removeFromLeft (len); else area.removeFromTop (len);
                i = j;
            }
        }
    };

    void walkRemote (FtpSession& s, const String& root, const String& rel, Tree& t, TaskJob& j)
    {
        std::vector<FtpEntry> v;
        String err;
        if (! s.list (rel.isEmpty() ? root : FtpSession::join (root, rel), v, err)) { if (j.error.isEmpty()) j.error = err; return; }
        for (auto& e : v)
        {
            if (j.cancelled) return;
            const String r = rel.isEmpty() ? e.name : rel + "/" + e.name;
            t[r] = { e.dir, e.size, e.mod };
            if (e.dir) walkRemote (s, root, r, t, j);
        }
    }
}

// ---------------------------------------------------------------- spoločné okná

void Commander::dialogMulti (const String& title, const String& text, const StringArray& labels, const StringArray& values,
                             const StringArray& buttons, std::function<void (int, StringArray)> done)
{
    if (dialogWin != nullptr) return;
    dialogWin = std::make_unique<AlertWindow> (title, text, MessageBoxIconType::NoIcon, this);
    for (int i = 0; i < labels.size(); ++i) dialogWin->addTextEditor ("e" + String (i), values[i], labels[i]);
    for (int i = 0; i < buttons.size(); ++i)
    {
        const bool last = i == buttons.size() - 1;
        dialogWin->addButton (buttons[i], last ? 0 : i + 1,
                              i == 0 ? KeyPress (KeyPress::returnKey) : (last ? KeyPress (KeyPress::escapeKey) : KeyPress()));
        if (auto* b = dialogWin->getButton (i)) { b->setWantsKeyboardFocus (true); b->addKeyListener (&dialogKeys); }
    }
    addAndMakeVisible (*dialogWin);
    kcLayoutAlert (*dialogWin, 400);
    shadowDialog();
    const int n = labels.size();
    Component::SafePointer<Commander> sp (this);
    dialogWin->enterModalState (true, ModalCallbackFunction::create ([sp, done, n] (int result)
    {
        if (sp == nullptr || sp->dialogWin == nullptr) return;
        StringArray v;
        for (int i = 0; i < n; ++i) v.add (sp->dialogWin->getTextEditorContents ("e" + String (i)));
        sp->closeDialogWin();
        sp->act->grabKeyboardFocus();
        if (done) done (result, v);
    }));
    highlightButton (0, false);
    if (auto* ed = dialogWin->getTextEditor ("e0")) { ed->grabKeyboardFocus(); ed->selectAll(); }
}

void Commander::showList (const String& title, const StringArray& lines, const String& action,
                          std::function<void()> onAction, std::function<void (int)> onPick)
{
    if (listWin != nullptr) return;
    const bool mono = title.startsWith (tr ("Porovnanie"));
    auto w = std::make_unique<ListWindow> (title, lines, action, mono);
    Component::SafePointer<Commander> sp (this);
    auto close = [sp]
    {
        if (sp == nullptr || sp->listWin == nullptr) return;
        sp->listWin->exitModalState (0);
        auto* c = sp->listWin.release();
        c->setVisible (false);
        MessageManager::callAsync ([c] { delete c; });
        sp->focusActive();
    };
    w->onClose = close;
    if (onAction) w->onAction = [close, onAction] { close(); onAction(); };
    if (onPick) w->onPick = [close, onPick] (int i) { close(); onPick (i); };
    listWin = std::move (w);
    addAndMakeVisible (*listWin);
    resized();
    listWin->enterModalState (true);
    static_cast<ListWindow*> (listWin.get())->list.selectRow (0);
    static_cast<ListWindow*> (listWin.get())->list.grabKeyboardFocus();
}

// ---------------------------------------------------------------- rýchly náhľad (Ctrl+Q)

void Commander::toggleQuick()
{
    if (quickComp != nullptr)
    {
        auto* c = quickComp;
        quickComp = nullptr;
        removeChildComponent (c);
        otherPanel().setVisible (true);
        if (quickDone) quickDone (c);
        focusActive();
        return;
    }
    if (! quickPreview) return;
    quickComp = quickPreview();
    if (quickComp == nullptr) return;
    addAndMakeVisible (quickComp);
    otherPanel().setVisible (false);
    resized();
    cursorMoved (*act);
    focusActive();
}

void Commander::cursorMoved (CmdPanel& p)
{
    if (&p == act && p.isNet() && netDetail != nullptr && netDetail->isVisible()) netDetail->setHost (p.netHostIndex());
    if (&p == act && getWidth() > 0)
    {
        const int want = jmin ((getWidth() - 4) / 2, GlyphArrangement::getStringWidthInt (FontOptions (13.0f), act->displayPathRaw() + ">") + 14) + 2;
        if (cmdLine.getX() != want) resized();
        repaint (0, getHeight() - fbarH - msgH - cmdH(), getWidth(), cmdH());
    }
    if (quickComp != nullptr && &p == act && quickShow) quickShow (p.currentFile());
}

// ---------------------------------------------------------------- obľúbené (Ctrl+D)

void Commander::favMenu()
{
    StringArray fav = StringArray::fromLines (settings.getValue ("kcFav"));
    fav.removeEmptyStrings();
    PopupMenu m, rem;
    for (int i = 0; i < fav.size(); ++i) { m.addItem (i + 1, fav[i]); rem.addItem (2000 + i, fav[i]); }
    if (! fav.isEmpty()) m.addSeparator();
    m.addItem (1000, tr ("Pridať aktuálny priečinok"), ! act->isVirtual() && ! fav.contains (act->getFolder().getFullPathName()));
    m.addSubMenu (tr ("Odstrániť"), rem, ! fav.isEmpty());
    Component::SafePointer<Commander> sp (this);
    CmdPanel* p = act;
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (p), [sp, fav, p] (int r) mutable
    {
        if (sp == nullptr || r == 0) return;
        if (r == 1000) fav.add (p->getFolder().getFullPathName());
        else if (r >= 2000) fav.remove (r - 2000);
        else { const File f (fav[r - 1]); if (f.isDirectory()) p->setFolder (f); else sp->message (tr ("Priečinok neexistuje: ") + fav[r - 1], true); }
        sp->settings.setValue ("kcFav", fav.joinIntoString ("\n"));
        sp->focusActive();
    });
}

// ---------------------------------------------------------------- hromadné premenovanie (Ctrl+M) – okno ako v TC

namespace
{
    // časť textu podľa „3“, „2-5“, „2-“ (od 1); prázdne = celé
    String subRange (const String& s, const String& spec)
    {
        if (spec.isEmpty()) return s;
        const int len = s.length();
        if (! spec.containsChar ('-'))
        {
            const int i = spec.getIntValue();
            return i >= 1 && i <= len ? s.substring (i - 1, i) : String();
        }
        const String a = spec.upToFirstOccurrenceOf ("-", false, false), b = spec.fromFirstOccurrenceOf ("-", false, false);
        const int from = a.isEmpty() ? 1 : a.getIntValue();
        const int to = b.isEmpty() ? len : jmin (len, b.getIntValue());
        if (from < 1 || from > len || to < from) return {};
        return s.substring (from - 1, to);
    }

    String expandMask (const String& mask, const String& base, const String& ext, const String& counter, const Time& t, const String& parent)
    {
        String out;
        int i = 0;
        while (i < mask.length())
        {
            if (mask[i] == '[')
            {
                const int e = mask.indexOfChar (i, ']');
                if (e > i)
                {
                    const String tok = mask.substring (i + 1, e);
                    const String rest = tok.substring (1);
                    String rep;
                    bool ok = true;
                    if (tok.startsWithChar ('N') && rest.containsOnly ("0123456789-")) rep = subRange (base, rest);
                    else if (tok.startsWithChar ('E') && rest.containsOnly ("0123456789-")) rep = subRange (ext, rest);
                    else if (tok == "C") rep = counter;
                    else if (tok == "P") rep = parent;
                    else if (tok == "YMD") rep = t.formatted ("%Y%m%d");
                    else if (tok == "hms") rep = t.formatted ("%H%M%S");
                    else if (tok == "Y") rep = t.formatted ("%Y");
                    else if (tok == "M") rep = t.formatted ("%m");
                    else if (tok == "D") rep = t.formatted ("%d");
                    else if (tok == "h") rep = t.formatted ("%H");
                    else if (tok == "m") rep = t.formatted ("%M");
                    else if (tok == "s") rep = t.formatted ("%S");
                    else ok = false;
                    if (ok) { out << rep; i = e + 1; continue; }
                }
            }
            out << String::charToString (mask[i]);
            ++i;
        }
        return out;
    }

    // 0 nezmenené, 1 VEĽKÉ, 2 malé, 3 Prvé písmeno veľké, 4 Každé Slovo Veľké
    String applyCase (const String& s, int mode)
    {
        switch (mode)
        {
            case 1: return s.toUpperCase();
            case 2: return s.toLowerCase();
            case 3: return s.substring (0, 1).toUpperCase() + s.substring (1).toLowerCase();
            case 4:
            {
                String o;
                bool up = true;
                for (int i = 0; i < s.length(); ++i)
                {
                    const juce_wchar c = s[i];
                    o << String::charToString (up ? CharacterFunctions::toUpperCase (c) : CharacterFunctions::toLowerCase (c));
                    up = ! CharacterFunctions::isLetterOrDigit (c);
                }
                return o;
            }
            default: return s;
        }
    }

    String doReplace (const String& s, const String& find, const String& with, bool once, bool regex, bool& bad)
    {
        if (find.isEmpty()) return s;
        if (! regex)
        {
            if (! once) return s.replace (find, with, true);
            const int i = s.indexOfIgnoreCase (find);
            return i < 0 ? s : s.substring (0, i) + with + s.substring (i + find.length());
        }
        try
        {
            const std::wregex re (find.toWideCharPointer(), std::regex::ECMAScript | std::regex::icase);
            const std::wstring in (s.toWideCharPointer()), w (with.toWideCharPointer());
            return String (std::regex_replace (in, re, w, once ? std::regex_constants::format_first_only : std::regex_constants::format_default).c_str());
        }
        catch (...) { bad = true; return s; }
    }

    struct RenItem { String name; bool dir = false; int64 size = 0; Time mod; String newName; int state = 0; };   // state: 0 bez zmeny, 1 zmena, 2 chyba

    class RenameWindow : public Component, private ListBoxModel
    {
    public:
        RenameWindow (std::vector<RenItem> v, StringArray others, String parentName, bool caseSens)
            : items (std::move (v)), existing (std::move (others)), parent (std::move (parentName)), caseSensitive (caseSens)
        {
            setOpaque (false);
            setWantsKeyboardFocus (true);
            for (auto* e : { &nameMask, &extMask, &findEd, &replEd, &startEd, &stepEd, &digitsEd })
            {
                e->setFont (FontOptions (13.0f));
                e->onTextChange = [this] { update(); };
                e->onReturnKey = [this] { doRename(); };
                e->onEscapeKey = [this] { if (onClose) onClose(); };
                addAndMakeVisible (e);
            }
            nameMask.setText ("[N]", false);
            extMask.setText ("[E]", false);
            startEd.setText ("1", false);
            stepEd.setText ("1", false);
            digitsEd.setText ("1", false);
            startEd.setInputRestrictions (9, "0123456789");
            stepEd.setInputRestrictions (6, "0123456789-");
            digitsEd.setInputRestrictions (1, "123456789");
            struct Ins { TcButton* b; const char* text; const char* tok; TextEditor* ed; };
            const Ins ins[] = { { &bN, "[N] Názov", "[N]", &nameMask }, { &bNr, "[N#-#] Rozsah", "[N1-3]", &nameMask },
                                { &bC, "[C] Počítadlo", "[C]", &nameMask }, { &bYMD, "[YMD] Dátum", "[YMD]", &nameMask },
                                { &bHms, "[hms] Čas", "[hms]", &nameMask }, { &bP, "[P] Priečinok", "[P]", &nameMask },
                                { &bE, "[E] Prípona", "[E]", &extMask }, { &bEr, "[E#-#] Rozsah", "[E1-3]", &extMask },
                                { &bC2, "[C] Počítadlo", "[C]", &extMask } };
            for (auto& x : ins)
            {
                x.b->setButtonText (tr (x.text));
                x.b->setWantsKeyboardFocus (false);
                const String tok (x.tok);
                TextEditor* ed = x.ed;
                x.b->onClick = [ed, tok] { ed->insertTextAtCaret (tok); ed->grabKeyboardFocus(); };
                addAndMakeVisible (x.b);
            }
            for (auto* t : { &onceT, &regexT, &extT })
            {
                t->onClick = [this] { update(); };
                t->setWantsKeyboardFocus (false);
                addAndMakeVisible (t);
            }
            onceT.setButtonText (tr ("Len 1×"));
            regexT.setButtonText (tr ("Reg. výraz"));
            extT.setButtonText (tr ("Aj v prípone"));
            caseBox.addItemList ({ tr ("Nezmenené"), tr ("VEĽKÉ PÍSMENÁ"), tr ("malé písmená"), tr ("Prvé písmeno veľké"), tr ("Každé Slovo Veľké") }, 1);
            caseBox.setSelectedId (1, dontSendNotification);
            caseBox.onChange = [this] { update(); };
            addAndMakeVisible (caseBox);

            list.setModel (this);
            list.setRowHeight (21);
            list.setColour (ListBox::backgroundColourId, col::docBg);
            list.setColour (ListBox::outlineColourId, col::line);
            list.setOutlineThickness (1);
            addAndMakeVisible (list);

            renameB.setButtonText (tr ("Premenovať"));
            renameB.onClick = [this] { doRename(); };
            undoB.setButtonText (tr ("Späť"));
            undoB.setEnabled (false);
            undoB.onClick = [this] { if (onUndo && ! lastBatch.empty()) onUndo (lastBatch); };
            closeB.setButtonText (tr ("Zavrieť"));
            closeB.onClick = [this] { if (onClose) onClose(); };
            helpB.setButtonText ("?");
            helpB.onClick = [this] { showHelp(); };
            closeX.onClick = [this] { if (onClose) onClose(); };
            for (auto* b : { (Component*) &renameB, (Component*) &undoB, (Component*) &closeB, (Component*) &helpB, (Component*) &closeX })
            {
                b->setWantsKeyboardFocus (false);
                addAndMakeVisible (b);
            }
            update();
        }

        std::function<void()> onClose;
        std::function<void (const std::vector<std::pair<String, String>>&)> onRename, onUndo;   // staré → nové meno
        bool working = false;

        // po premenovaní (aj čiastočnom) – zoznam ukáže nové mená
        void renamed (const std::vector<std::pair<String, String>>& done, bool isUndo)
        {
            working = false;
            for (auto& d : done)
                for (auto& it : items)
                    if (it.name == d.first) { it.name = d.second; break; }
            if (isUndo) lastBatch.clear();
            else if (! done.empty()) lastBatch = done;
            undoB.setEnabled (! lastBatch.empty());
            update();
            nameMask.grabKeyboardFocus();
        }

        juce::Rectangle<int> card() const { return getLocalBounds().reduced (kcPopupM); }

        void paint (Graphics& g) override
        {
            kcPaintPopup (g, card());
            g.setColour (col::text);
            g.setFont (FontOptions (14.0f));
            g.drawText (tr ("Hromadné premenovanie"), card().removeFromTop (kcHeadH).reduced (40, 0), Justification::centred, true);
            g.setFont (FontOptions (12.5f));
            for (auto& h : heads) g.drawText (h.second, h.first, Justification::bottomLeft, true);
            // hlavička zoznamu
            auto hr = list.getBounds().withHeight (0).translated (0, -22).withHeight (22);
            g.setColour (col::panelHi);
            g.fillRect (hr);
            g.setColour (col::text);
            const auto c = columns (hr.getWidth());
            const char* names[] = { "Starý názov", "Nový názov", "Veľkosť", "Dátum" };
            int x = hr.getX();
            for (int i = 0; i < 4; ++i)
            {
                g.drawText (tr (names[i]), x + 8, hr.getY(), c[i] - 12, hr.getHeight(), i == 2 ? Justification::centredRight : Justification::centredLeft, true);
                x += c[i];
            }
        }

        void resized() override
        {
            heads.clear();
            closeX.setBounds (card().getRight() - 32, card().getY() + 4, 28, 28);
            auto r = card().reduced (12).withTrimmedTop (28);
            auto top = r.removeFromTop (146);
            const int gap = 12;
            const int w = top.getWidth() - 4 * gap;
            auto g1 = top.removeFromLeft (w * 30 / 100); top.removeFromLeft (gap);
            auto g2 = top.removeFromLeft (w * 15 / 100); top.removeFromLeft (gap);
            auto g3 = top.removeFromLeft (w * 25 / 100); top.removeFromLeft (gap);
            auto g4 = top.removeFromLeft (w * 15 / 100); top.removeFromLeft (gap);
            auto g5 = top;
            auto head = [this] (juce::Rectangle<int>& g, const char* t) { heads.push_back ({ g.removeFromTop (20), tr (t) }); g.removeFromTop (3); };
            auto row = [] (juce::Rectangle<int>& g) { auto x = g.removeFromTop (26); g.removeFromTop (4); return x; };

            head (g1, "Maska názvu");
            nameMask.setBounds (row (g1));
            {
                auto a = row (g1), b = row (g1), c = row (g1);
                const int hw = (a.getWidth() - 6) / 2;
                bN.setBounds (a.removeFromLeft (hw)); a.removeFromLeft (6); bNr.setBounds (a);
                bC.setBounds (b.removeFromLeft (hw)); b.removeFromLeft (6); bYMD.setBounds (b);
                bHms.setBounds (c.removeFromLeft (hw)); c.removeFromLeft (6); bP.setBounds (c);
            }
            head (g2, "Prípona");
            extMask.setBounds (row (g2));
            bE.setBounds (row (g2));
            bEr.setBounds (row (g2));
            bC2.setBounds (row (g2));

            head (g3, "Hľadať a nahradiť");
            {
                auto a = row (g3); findEd.setBounds (a);
                auto b = row (g3); replEd.setBounds (b);
                auto c = row (g3);
                const int tw = c.getWidth() / 3;
                onceT.setBounds (c.removeFromLeft (tw)); regexT.setBounds (c.removeFromLeft (tw)); extT.setBounds (c);
            }

            head (g4, "Veľké / malé");
            caseBox.setBounds (row (g4));

            head (g5, "Počítadlo [C]");
            {
                auto lab = [this] (juce::Rectangle<int> rr, const char* t, TextEditor& e)
                {
                    heads.push_back ({ rr.removeFromLeft (rr.getWidth() / 2).withTrimmedBottom (5), tr (t) });
                    e.setBounds (rr);
                };
                lab (row (g5), "Začiatok", startEd);
                lab (row (g5), "Krok", stepEd);
                lab (row (g5), "Číslice", digitsEd);
            }

            auto bottom = r.removeFromBottom (34).withTrimmedTop (6);
            helpB.setBounds (bottom.removeFromLeft (28));
            closeB.setBounds (bottom.removeFromRight (100));
            bottom.removeFromRight (8);
            undoB.setBounds (bottom.removeFromRight (100));
            bottom.removeFromRight (8);
            renameB.setBounds (bottom.removeFromRight (120));
            r.removeFromTop (6 + 22);   // hlavička zoznamu
            list.setBounds (r);
        }

        bool keyPressed (const KeyPress& k) override
        {
            if (k.isKeyCode (KeyPress::escapeKey)) { if (onClose) onClose(); return true; }
            return false;
        }
        void visibilityChanged() override { if (isShowing()) { nameMask.grabKeyboardFocus(); nameMask.selectAll(); } }

    private:
        std::vector<RenItem> items;
        StringArray existing;   // ostatné mená v priečinku
        String parent;
        bool caseSensitive;
        std::vector<std::pair<String, String>> lastBatch;
        std::vector<std::pair<juce::Rectangle<int>, String>> heads;
        TextEditor nameMask, extMask, findEd, replEd, startEd, stepEd, digitsEd;
        TcButton bN, bNr, bC, bYMD, bHms, bP, bE, bEr, bC2;
        ToggleButton onceT, regexT, extT;
        ComboBox caseBox;
        ListBox list;
        TcButton renameB { true }, undoB, closeB, helpB;
        CloseX closeX;
        String status;

        std::array<int, 4> columns (int w) const
        {
            std::array<int, 4> c { w * 34 / 100, w * 34 / 100, w * 12 / 100, 0 };
            c[3] = w - c[0] - c[1] - c[2];
            return c;
        }

        bool same (const String& a, const String& b) const { return caseSensitive ? a == b : a.equalsIgnoreCase (b); }

        void update()
        {
            const int start = startEd.getText().getIntValue();
            const int step = stepEd.getText().isEmpty() ? 1 : stepEd.getText().getIntValue();
            const int digits = jlimit (1, 9, digitsEd.getText().getIntValue());
            const int caseMode = caseBox.getSelectedId() - 1;
            bool bad = false;
            for (size_t i = 0; i < items.size(); ++i)
            {
                auto& it = items[i];
                const bool hasExt = ! it.dir && it.name.containsChar ('.') && it.name.lastIndexOfChar ('.') > 0;
                const String base = hasExt ? it.name.upToLastOccurrenceOf (".", false, false) : it.name;
                const String ext = hasExt ? it.name.fromLastOccurrenceOf (".", false, false) : String();
                const int cv = start + (int) i * step;
                const String c = (cv < 0 ? "-" : "") + String (std::abs (cv)).paddedLeft ('0', digits);
                String n = expandMask (nameMask.getText(), base, ext, c, it.mod, parent);
                String e = expandMask (extMask.getText(), base, ext, c, it.mod, parent);
                if (extT.getToggleState())
                {
                    String whole = e.isNotEmpty() ? n + "." + e : n;
                    whole = doReplace (whole, findEd.getText(), replEd.getText(), onceT.getToggleState(), regexT.getToggleState(), bad);
                    it.newName = whole;
                }
                else
                {
                    n = doReplace (n, findEd.getText(), replEd.getText(), onceT.getToggleState(), regexT.getToggleState(), bad);
                    it.newName = e.isNotEmpty() ? n + "." + e : n;
                }
                it.newName = applyCase (it.newName, caseMode).trim();
                it.state = it.newName == it.name ? 0 : 1;
                if (it.newName.isEmpty() || it.newName.containsAnyOf ("\\/:*?\"<>|") || it.newName.endsWithChar ('.')) it.state = 2;
            }
            // kolízie: dva nové rovnaké mená, alebo meno iného súboru v priečinku
            for (size_t i = 0; i < items.size(); ++i)
            {
                auto& it = items[i];
                if (it.state != 1) continue;
                for (size_t k = 0; k < items.size() && it.state == 1; ++k)
                    if (k != i && same (items[k].newName, it.newName)) it.state = 2;
                if (it.state == 1 && existing.contains (it.newName, ! caseSensitive)) it.state = 2;
            }
            int changes = 0, errors = 0;
            for (auto& it : items) { if (it.state == 1) ++changes; if (it.state == 2) ++errors; }
            renameB.setEnabled (changes > 0 && ! working);
            status = bad ? tr ("Chybný regulárny výraz") : String();
            list.updateContent();
            list.repaint();
        }

        void doRename()
        {
            if (working || ! renameB.isEnabled() || ! onRename) return;
            std::vector<std::pair<String, String>> plan;
            for (auto& it : items) if (it.state == 1) plan.push_back ({ it.name, it.newName });
            if (plan.empty()) return;
            working = true;
            renameB.setEnabled (false);
            onRename (plan);
        }

        void showHelp()
        {
            struct Help : public Component
            {
                Help() { setSize (430, 330); }
                void paint (Graphics& g) override
                {
                    g.fillAll (col::panel);
                    g.setColour (col::text);
                    g.setFont (FontOptions (13.0f));
                    g.drawMultiLineText (tr ("[N] celý názov bez prípony\n[N3] 3. znak názvu\n[N2-5] znaky 2 až 5, [N3-] od 3. znaku do konca\n"
                                             "[E] prípona, [E1-2] jej časť\n[C] počítadlo (začiatok, krok a počet číslic vpravo)\n"
                                             "[P] názov priečinka\n[YMD] dátum súboru (20261206), [hms] čas (153000)\n[Y] rok, [M] mesiac, [D] deň, [h] [m] [s]\n\n"
                                             "Hľadať a nahradiť: veľkosť písmen sa pri hľadaní nerozlišuje.\nLen 1× nahradí len prvý výskyt.\n"
                                             "Reg. výraz: napr. hľadať \\d+ a nahradiť $0.\nAj v prípone: hľadá v celom názve aj s príponou.\n\n"
                                             "Červený riadok sa nepremenuje (zlý znak alebo rovnaký názov ako iný súbor)."),
                                         12, 22, getWidth() - 24);
                }
            };
            CallOutBox::launchAsynchronously (std::make_unique<Help>(), helpB.getScreenBounds(), nullptr);
        }

        int getNumRows() override { return (int) items.size() + (status.isNotEmpty() ? 1 : 0); }
        void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
        {
            if (status.isNotEmpty())
            {
                if (row == 0) { g.setColour (Colour (0xffe5605a)); g.setFont (FontOptions (12.5f)); g.drawText (status, 8, 0, w - 12, h, Justification::centredLeft); return; }
                --row;
            }
            if (row < 0 || row >= (int) items.size()) return;
            const auto& it = items[(size_t) row];
            if (selected) { g.setColour (col::accent); g.fillRect (0, 0, w, h); }
            else if (row % 2 == 1) { g.setColour (col::docAlt); g.fillRect (0, 0, w, h); }
            const auto c = columns (w);
            g.setFont (FontOptions (12.5f));
            int x = 0;
            g.setColour (selected ? col::selText : col::text);
            g.drawText (it.name, x + 8, 0, c[0] - 12, h, Justification::centredLeft, true); x += c[0];
            g.setColour (it.state == 2 ? Colour (0xffe5605a) : (selected ? col::selText : (it.state == 1 ? col::text : col::textDim)));
            g.drawText (it.newName, x + 8, 0, c[1] - 12, h, Justification::centredLeft, true); x += c[1];
            g.setColour (selected ? col::selText : col::text);
            g.drawText (it.dir ? String ("<DIR>") : String (it.size), x + 8, 0, c[2] - 12, h, Justification::centredRight, true); x += c[2];
            g.drawText (it.mod.formatted ("%d.%m.%Y %H:%M:%S"), x + 8, 0, c[3] - 12, h, Justification::centredLeft, true);
        }
    };
}

void Commander::multiRename()
{
    if (busy()) return;
    if (act->isArchive() || act->isNet()) { message (tr ("Hromadne premenovať sa dajú súbory na disku alebo na FTP."), true); return; }
    CmdPanel* p = act;
    const bool remote = p->isRemote();
    auto sel = p->selectedEntries();
    std::vector<RenItem> v;
    std::set<String> names;
    for (auto& e : sel)
        if (! e.up && e.name.isNotEmpty())
        {
            RenItem it;
            it.name = e.name; it.dir = e.dir; it.size = e.size; it.mod = e.mod;
            v.push_back (it);
            names.insert (e.name);
        }
    if (v.empty()) return;
    StringArray others;
    for (auto& n : p->entryNames()) if (names.count (n) == 0) others.add (n);
    const String parentName = remote ? p->remoteDir().trimCharactersAtEnd ("/").fromLastOccurrenceOf ("/", false, false)
                                     : p->getFolder().getFileName();
    auto w = std::make_unique<RenameWindow> (std::move (v), others, parentName, remote);
    auto* win = w.get();
    Component::SafePointer<Commander> sp (this);
    Component::SafePointer<CmdPanel> pp (p);
    Component::SafePointer<Component> wp (win);
    const File dir = p->getFolder();
    auto session = p->session();
    const String rdir = p->remoteDir();

    // premenovanie: najprv dočasné názvy (aby sa dali aj vymeniť), potom konečné
    auto run = [sp, pp, wp, dir, session, rdir, remote] (std::vector<std::pair<String, String>> plan, bool isUndo)
    {
        if (! remote)
        {
            std::vector<std::pair<String, String>> done;
            std::vector<std::pair<File, File>> undoFiles;
            std::vector<std::pair<size_t, File>> tmp;
            for (size_t i = 0; i < plan.size(); ++i)
            {
                const File f = dir.getChildFile (plan[i].first);
                const File t = dir.getChildFile (plan[i].first + ".kc-tmp" + String ((int) i));
                if (f.exists() && f.moveFileTo (t)) tmp.push_back ({ i, t });
            }
            int skipped = (int) (plan.size() - tmp.size());
            for (auto& t : tmp)
            {
                const File target = dir.getChildFile (plan[t.first].second);
                if (! target.exists() && t.second.moveFileTo (target))
                {
                    done.push_back (plan[t.first]);
                    undoFiles.push_back ({ dir.getChildFile (plan[t.first].first), target });
                }
                else { ++skipped; t.second.moveFileTo (dir.getChildFile (plan[t.first].first)); }
            }
            if (sp == nullptr) return;
            if (isUndo)
            {
                // ak je tento krok navrchu Ctrl+Z, vyhodiť ho (už je vrátený)
                std::vector<std::pair<File, File>> fwd;
                for (auto& u : undoFiles) fwd.push_back ({ u.second, u.first });
                if (! sp->undoStack.empty() && sp->undoStack.back().size() == fwd.size())
                {
                    std::set<String> a, b;
                    for (auto& x : sp->undoStack.back()) a.insert (x.second.getFullPathName());
                    for (auto& x : fwd) b.insert (x.second.getFullPathName());
                    if (a == b) sp->undoStack.pop_back();
                }
            }
            else sp->pushUndo (undoFiles);
            if (pp != nullptr) { pp->clearMarks(); pp->reload(); }
            sp->message ((isUndo ? tr ("Vrátené: ") : tr ("Premenované: ")) + String ((int) done.size())
                         + (skipped > 0 ? tr (" · nepodarilo sa: ") + String (skipped) : String()), skipped > 0);
            if (auto* rw = dynamic_cast<RenameWindow*> (wp.getComponent())) rw->renamed (done, isUndo);
            return;
        }
        if (session == nullptr) return;
        sp->message (tr ("Premenúvam na serveri") + String::fromUTF8 ("\xe2\x80\xa6"));
        Thread::launch ([sp, pp, wp, session, rdir, plan, isUndo]
        {
            std::vector<std::pair<String, String>> done;
            std::vector<size_t> tmp;
            for (size_t i = 0; i < plan.size(); ++i)
                if (session->rename (FtpSession::join (rdir, plan[i].first), FtpSession::join (rdir, plan[i].first + ".kc-tmp" + String ((int) i))))
                    tmp.push_back (i);
            int skipped = (int) (plan.size() - tmp.size());
            for (auto i : tmp)
            {
                const String t = FtpSession::join (rdir, plan[i].first + ".kc-tmp" + String ((int) i));
                if (session->rename (t, FtpSession::join (rdir, plan[i].second))) done.push_back (plan[i]);
                else { ++skipped; session->rename (t, FtpSession::join (rdir, plan[i].first)); }
            }
            MessageManager::callAsync ([sp, pp, wp, done, skipped, isUndo]
            {
                if (sp == nullptr) return;
                if (pp != nullptr) { pp->clearMarks(); pp->reload(); }
                sp->message ((isUndo ? tr ("Vrátené: ") : tr ("Premenované: ")) + String ((int) done.size())
                             + (skipped > 0 ? tr (" · nepodarilo sa: ") + String (skipped) : String()), skipped > 0);
                if (auto* rw = dynamic_cast<RenameWindow*> (wp.getComponent())) rw->renamed (done, isUndo);
            });
        });
    };
    win->onClose = [sp] { if (sp != nullptr) sp->closeToolWindow(); };
    win->onRename = [run] (const std::vector<std::pair<String, String>>& plan) { run (plan, false); };
    win->onUndo = [run] (const std::vector<std::pair<String, String>>& last)
    {
        std::vector<std::pair<String, String>> back;
        for (auto& x : last) back.push_back ({ x.second, x.first });
        run (back, true);
    };
    showToolWindow (std::move (w), 1040, 640);
}

// ---------------------------------------------------------------- porovnanie podľa obsahu – okno ako v TC

namespace
{
    struct DiffRow { int a = -1, b = -1; int kind = 0; };   // kind: 0 rovnaké, 1 zmenené, 2 len vľavo, 3 len vpravo

    // Myers O((N+M)·D): páry zhodných riadkov; false = príliš veľa rozdielov
    bool myersMatch (const int* a, int n, const int* b, int m, std::vector<std::pair<int, int>>& match, int maxD, const std::atomic<bool>& stop)
    {
        const int mx = n + m;
        if (mx == 0) return true;
        const int off = mx + 1;
        std::vector<int> v ((size_t) (2 * mx + 3), 0);
        std::vector<std::vector<int>> trace;
        int fd = -1;
        for (int d = 0; d <= mx && fd < 0; ++d)
        {
            if (d > maxD || stop) return false;
            std::vector<int> snap ((size_t) (2 * d + 1));
            for (int k = -d; k <= d; ++k) snap[(size_t) (k + d)] = v[(size_t) (k + off)];
            trace.push_back (std::move (snap));
            for (int k = -d; k <= d; k += 2)
            {
                int x = (k == -d || (k != d && v[(size_t) (k - 1 + off)] < v[(size_t) (k + 1 + off)])) ? v[(size_t) (k + 1 + off)] : v[(size_t) (k - 1 + off)] + 1;
                int y = x - k;
                while (x < n && y < m && a[x] == b[y]) { ++x; ++y; }
                v[(size_t) (k + off)] = x;
                if (x >= n && y >= m) { fd = d; break; }
            }
        }
        int x = n, y = m;
        for (int d = fd; d >= 0; --d)
        {
            const auto& t = trace[(size_t) d];
            auto V = [&t, d] (int k) { return t[(size_t) (k + d)]; };
            const int k = x - y;
            int pk = 0, px = 0;
            if (d > 0)
            {
                pk = (k == -d || (k != d && V (k - 1) < V (k + 1))) ? k + 1 : k - 1;
                px = V (pk);
            }
            const int py = px - pk;
            while (x > px && y > py) { match.push_back ({ x - 1, y - 1 }); --x; --y; }
            x = px; y = py;
        }
        std::reverse (match.begin(), match.end());
        return true;
    }

    std::vector<DiffRow> diffLines (const StringArray& A, const StringArray& B, bool caseSens, bool ignSpaces, const std::atomic<bool>& stop)
    {
        std::unordered_map<std::string, int> ids;
        auto key = [&] (const String& s0)
        {
            String s = s0;
            if (ignSpaces)
            {
                String o;
                bool sp = false;
                for (auto p = s.getCharPointer(); ! p.isEmpty(); ++p)
                {
                    const juce_wchar c = *p;
                    if (c == ' ' || c == '\t') { sp = true; continue; }
                    if (sp && o.isNotEmpty()) o << " ";
                    sp = false;
                    o << String::charToString (c);
                }
                s = o;
            }
            if (! caseSens) s = s.toLowerCase();
            auto it = ids.emplace (s.toStdString(), (int) ids.size());
            return it.first->second;
        };
        std::vector<int> a, b;
        a.reserve ((size_t) A.size()); b.reserve ((size_t) B.size());
        for (auto& s : A) a.push_back (key (s));
        for (auto& s : B) b.push_back (key (s));
        const int n = (int) a.size(), m = (int) b.size();
        int pre = 0;
        while (pre < n && pre < m && a[(size_t) pre] == b[(size_t) pre]) ++pre;
        int suf = 0;
        while (suf < n - pre && suf < m - pre && a[(size_t) (n - 1 - suf)] == b[(size_t) (m - 1 - suf)]) ++suf;
        std::vector<std::pair<int, int>> match;
        for (int i = 0; i < pre; ++i) match.push_back ({ i, i });
        std::vector<std::pair<int, int>> mid;
        if (myersMatch (a.data() + pre, n - pre - suf, b.data() + pre, m - pre - suf, mid, 2500, stop))
            for (auto& x : mid) match.push_back ({ x.first + pre, x.second + pre });
        for (int i = 0; i < suf; ++i) match.push_back ({ n - suf + i, m - suf + i });

        std::vector<DiffRow> rows;
        int i = 0, j = 0;
        auto gap = [&rows] (int i0, int i1, int j0, int j1)
        {
            const int na = i1 - i0, nb = j1 - j0, both = jmin (na, nb);
            for (int q = 0; q < both; ++q) rows.push_back ({ i0 + q, j0 + q, 1 });
            for (int q = both; q < na; ++q) rows.push_back ({ i0 + q, -1, 2 });
            for (int q = both; q < nb; ++q) rows.push_back ({ -1, j0 + q, 3 });
        };
        for (auto& mt : match)
        {
            gap (i, mt.first, j, mt.second);
            rows.push_back ({ mt.first, mt.second, 0 });
            i = mt.first + 1; j = mt.second + 1;
        }
        gap (i, n, j, m);
        return rows;
    }

    // súbor → riadky; binárny ako hex výpis (16 bajtov na riadok)
    StringArray loadLines (const File& f, bool hex, bool& isBinary, String& error)
    {
        MemoryBlock mb;
        if (! f.loadFileAsData (mb)) { error = tr ("Súbor sa nedá otvoriť: ") + f.getFullPathName(); return {}; }
        const auto* d = static_cast<const uint8*> (mb.getData());
        const size_t n = mb.getSize();
        isBinary = false;
        for (size_t i = 0; i < jmin (n, (size_t) 8192); ++i) if (d[i] == 0) { isBinary = true; break; }
        // UTF-16 s BOM nie je binárny
        if (n >= 2 && ((d[0] == 0xff && d[1] == 0xfe) || (d[0] == 0xfe && d[1] == 0xff))) isBinary = false;
        StringArray out;
        if (hex || isBinary)
        {
            const size_t lim = jmin (n, (size_t) 8 * 1024 * 1024);
            for (size_t p = 0; p < lim; p += 16)
            {
                String l = String::toHexString ((int) p).paddedLeft ('0', 8) + "  ";
                String asc;
                for (size_t q = 0; q < 16; ++q)
                {
                    if (p + q < lim) { l << String::toHexString ((int) d[p + q]).paddedLeft ('0', 2) << " "; asc << ((d[p + q] >= 32 && d[p + q] < 127) ? (char) d[p + q] : '.'); }
                    else l << "   ";
                    if (q == 7) l << " ";
                }
                out.add (l + " " + asc);
            }
            return out;
        }
        String text;
        if (n >= 2 && d[0] == 0xff && d[1] == 0xfe) text = String (CharPointer_UTF16 ((const CharPointer_UTF16::CharType*) (d + 2)), (size_t) (n - 2) / 2);
        else if (n >= 2 && d[0] == 0xfe && d[1] == 0xff)   // UTF-16 BE
        {
            std::vector<CharPointer_UTF16::CharType> w;
            for (size_t i = 2; i + 1 < n; i += 2) w.push_back ((CharPointer_UTF16::CharType) ((d[i] << 8) | d[i + 1]));
            w.push_back (0);
            text = String (CharPointer_UTF16 (w.data()));
        }
        else if (n >= 3 && d[0] == 0xef && d[1] == 0xbb && d[2] == 0xbf) text = String::fromUTF8 ((const char*) d + 3, (int) n - 3);
        else if (CharPointer_UTF8::isValidString ((const char*) d, (int) n)) text = String::fromUTF8 ((const char*) d, (int) n);
        else
        {
            // ANSI (Windows-1250, stredná Európa)
            static const uint16 cp1250[128] = { 0x20ac, 0x0081, 0x201a, 0x0083, 0x201e, 0x2026, 0x2020, 0x2021, 0x0088, 0x2030, 0x0160, 0x2039, 0x015a, 0x0164, 0x017d, 0x0179, 0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x0098, 0x2122, 0x0161, 0x203a, 0x015b, 0x0165, 0x017e, 0x017a, 0x00a0, 0x02c7, 0x02d8, 0x0141, 0x00a4, 0x0104, 0x00a6, 0x00a7, 0x00a8, 0x00a9, 0x015e, 0x00ab, 0x00ac, 0x00ad, 0x00ae, 0x017b, 0x00b0, 0x00b1, 0x02db, 0x0142, 0x00b4, 0x00b5, 0x00b6, 0x00b7, 0x00b8, 0x0105, 0x015f, 0x00bb, 0x013d, 0x02dd, 0x013e, 0x017c, 0x0154, 0x00c1, 0x00c2, 0x0102, 0x00c4, 0x0139, 0x0106, 0x00c7, 0x010c, 0x00c9, 0x0118, 0x00cb, 0x011a, 0x00cd, 0x00ce, 0x010e, 0x0110, 0x0143, 0x0147, 0x00d3, 0x00d4, 0x0150, 0x00d6, 0x00d7, 0x0158, 0x016e, 0x00da, 0x0170, 0x00dc, 0x00dd, 0x0162, 0x00df, 0x0155, 0x00e1, 0x00e2, 0x0103, 0x00e4, 0x013a, 0x0107, 0x00e7, 0x010d, 0x00e9, 0x0119, 0x00eb, 0x011b, 0x00ed, 0x00ee, 0x010f, 0x0111, 0x0144, 0x0148, 0x00f3, 0x00f4, 0x0151, 0x00f6, 0x00f7, 0x0159, 0x016f, 0x00fa, 0x0171, 0x00fc, 0x00fd, 0x0163, 0x02d9 };
            std::u32string w;
            w.reserve (n);
            for (size_t i = 0; i < n; ++i) w.push_back (d[i] < 128 ? (char32_t) d[i] : (char32_t) cp1250[d[i] - 128]);
            text = String (CharPointer_UTF32 (reinterpret_cast<const CharPointer_UTF32::CharType*> (w.c_str())));
        }
        out = StringArray::fromLines (text);
        if (out.size() > 0 && out[out.size() - 1].isEmpty() && (text.endsWithChar ('\n'))) out.remove (out.size() - 1);
        for (auto& l : out) l = l.replace ("\t", "    ");
        return out;
    }

    class CompareWindow;

    // jedna strana porovnania (vľavo / vpravo)
    class DiffPane : public Component
    {
    public:
        DiffPane (CompareWindow& o, int s) : owner (o), side (s) { setOpaque (true); }
        void paint (Graphics& g) override;
        void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override;
    private:
        CompareWindow& owner;
        int side;
    };

    class CompareWindow : public Component, private ScrollBar::Listener
    {
    public:
        CompareWindow()
        {
            setOpaque (false);
            setWantsKeyboardFocus (true);
            for (auto* e : { &pathA, &pathB })
            {
                e->setFont (FontOptions (13.0f));
                e->onReturnKey = [this] { compare(); };
                e->onEscapeKey = [this] { if (onClose) onClose(); };
                addAndMakeVisible (e);
            }
            browseA.setButtonText (">>");
            browseB.setButtonText (">>");
            browseA.onClick = [this] { browse (pathA); };
            browseB.onClick = [this] { browse (pathB); };
            compareB.setButtonText (tr ("Porovnať"));
            compareB.onClick = [this] { compare(); };
            nextB.setButtonText (tr ("Ďalší rozdiel"));
            nextB.onClick = [this] { jump (1); };
            prevB.setButtonText (tr ("Predošlý rozdiel"));
            prevB.onClick = [this] { jump (-1); };
            for (auto* b : { &browseA, &browseB, &compareB, &nextB, &prevB }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
            onlyDiffT.setButtonText (tr ("Len rozdiely"));
            caseT.setButtonText (tr ("Rozlišovať malé/veľké"));
            spacesT.setButtonText (tr ("Ignorovať viac medzier"));
            binT.setButtonText (tr ("Binárne (hex)"));
            caseT.setToggleState (true, dontSendNotification);
            spacesT.setToggleState (true, dontSendNotification);
            onlyDiffT.onClick = [this] { buildVisible(); };
            for (auto* t : { &caseT, &spacesT, &binT }) t->onClick = [this] { if (hasResult) compare(); };
            for (auto* t : { &onlyDiffT, &caseT, &spacesT, &binT }) { t->setWantsKeyboardFocus (false); addAndMakeVisible (t); }
            closeX.onClick = [this] { if (onClose) onClose(); };
            addAndMakeVisible (closeX);
            addAndMakeVisible (paneA);
            addAndMakeVisible (paneB);
            vbar.addListener (this);
            hbar.addListener (this);
            vbar.setAutoHide (false);
            hbar.setAutoHide (false);
            addAndMakeVisible (vbar);
            addAndMakeVisible (hbar);
            nextB.setEnabled (false);
            prevB.setEnabled (false);
        }
        ~CompareWindow() override { *stop = true; }

        std::function<void()> onClose;

        void setFiles (const File& a, const File& b, const String& nameA = {}, const String& nameB = {})
        {
            pathA.setText (a.getFullPathName(), false);
            pathB.setText (b.getFullPathName(), false);
            titleA = nameA; titleB = nameB;
            if (a.existsAsFile() && b.existsAsFile()) compare();
        }

        // údaje pre DiffPane
        StringArray lines[2];
        std::vector<DiffRow> rows;
        std::vector<int> visible;          // indexy do rows (pri „Len rozdiely“ s okolím), -1 = „…“
        int curBlock = -1;
        std::vector<int> blocks;           // začiatky blokov rozdielov (indexy do visible)
        std::vector<int> blockOf;          // pre každý riadok v visible: číslo bloku rozdielu, inak -1
        double top = 0;                    // prvý zobrazený riadok
        int hoff = 0;                      // vodorovný posun v pixeloch
        static constexpr int rowH = 18;
        Font mono() const { return Font (FontOptions (Font::getDefaultMonospacedFontName(), 13.0f, Font::plain)); }
        void scrollBy (double d) { setTop (top + d); }

        juce::Rectangle<int> card() const { return getLocalBounds().reduced (kcPopupM); }
        void paint (Graphics& g) override
        {
            kcPaintPopup (g, card());
            g.setColour (col::text);
            g.setFont (FontOptions (14.0f));
            g.drawText (tr ("Porovnanie obsahu"), card().removeFromTop (kcHeadH).reduced (40, 0), Justification::centred, true);
            g.setFont (FontOptions (12.5f));
            g.drawText (status, statusR, Justification::centredLeft, true);
        }
        void resized() override
        {
            closeX.setBounds (card().getRight() - 32, card().getY() + 4, 28, 28);
            auto r = card().reduced (12).withTrimmedTop (28);
            auto row1 = r.removeFromTop (26);
            const int half = (row1.getWidth() - 12) / 2;
            auto ra = row1.removeFromLeft (half), rb = row1.withTrimmedLeft (12);
            browseA.setBounds (ra.removeFromRight (34)); ra.removeFromRight (4); pathA.setBounds (ra);
            browseB.setBounds (rb.removeFromRight (34)); rb.removeFromRight (4); pathB.setBounds (rb);
            r.removeFromTop (6);
            auto row2 = r.removeFromTop (26);
            compareB.setBounds (row2.removeFromLeft (110)); row2.removeFromLeft (6);
            nextB.setBounds (row2.removeFromLeft (120)); row2.removeFromLeft (6);
            prevB.setBounds (row2.removeFromLeft (130)); row2.removeFromLeft (14);
            for (auto* t : { &onlyDiffT, &caseT, &spacesT, &binT })
                t->setBounds (row2.removeFromLeft (GlyphArrangement::getStringWidthInt (FontOptions (13.0f), t->getButtonText()) + 34));
            r.removeFromTop (6);
            statusR = r.removeFromBottom (24).withTrimmedTop (4);
            hbar.setBounds (r.removeFromBottom (12));
            vbar.setBounds (r.removeFromRight (12));
            const int pw = (r.getWidth() - 4) / 2;
            paneA.setBounds (r.removeFromLeft (pw));
            paneB.setBounds (r.withTrimmedLeft (4));
            updateBars();
        }
        bool keyPressed (const KeyPress& k) override
        {
            const int page = jmax (1, paneA.getHeight() / rowH - 1);
            if (k.isKeyCode (KeyPress::escapeKey)) { if (onClose) onClose(); return true; }
            if (k.isKeyCode (KeyPress::downKey)) { scrollBy (1); return true; }
            if (k.isKeyCode (KeyPress::upKey)) { scrollBy (-1); return true; }
            if (k.isKeyCode (KeyPress::pageDownKey)) { scrollBy (page); return true; }
            if (k.isKeyCode (KeyPress::pageUpKey)) { scrollBy (-page); return true; }
            if (k.isKeyCode (KeyPress::homeKey)) { setTop (0); return true; }
            if (k.isKeyCode (KeyPress::endKey)) { setTop (1e9); return true; }
            if (k.isKeyCode (KeyPress::F8Key) || k == KeyPress ('n')) { jump (k.getModifiers().isShiftDown() ? -1 : 1); return true; }
            return false;
        }

    private:
        TextEditor pathA, pathB;
        TcButton browseA, browseB, compareB { true }, nextB, prevB;
        ToggleButton onlyDiffT, caseT, spacesT, binT;
        CloseX closeX;
        DiffPane paneA { *this, 0 }, paneB { *this, 1 };
        ScrollBar vbar { true }, hbar { false };
        juce::Rectangle<int> statusR;
        String status, titleA, titleB;
        bool hasResult = false;
        std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>> (false);
        std::shared_ptr<std::atomic<int>> generation = std::make_shared<std::atomic<int>> (0);
        std::unique_ptr<FileChooser> chooser;

        void browse (TextEditor& ed)
        {
            chooser = std::make_unique<FileChooser> (tr ("Vyber súbor"), File (ed.getText()).existsAsFile() ? File (ed.getText()) : File());
            Component::SafePointer<CompareWindow> sp (this);
            TextEditor* e = &ed;
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [sp, e] (const FileChooser& fc)
            {
                if (sp == nullptr || fc.getResult() == File()) return;
                e->setText (fc.getResult().getFullPathName(), false);
                if (e == &sp->pathA) sp->titleA = {}; else sp->titleB = {};
                if (File (sp->pathA.getText()).existsAsFile() && File (sp->pathB.getText()).existsAsFile()) sp->compare();
            });
        }

        void compare()
        {
            const File a (pathA.getText().trim().unquoted()), b (pathB.getText().trim().unquoted());
            if (! a.existsAsFile() || ! b.existsAsFile()) { status = tr ("Zadaj dva existujúce súbory."); repaint(); return; }
            status = tr ("Porovnávam") + String::fromUTF8 ("\xe2\x80\xa6");
            repaint();
            const bool hex = binT.getToggleState(), cs = caseT.getToggleState(), ign = spacesT.getToggleState();
            const int gen = ++(*generation);
            auto genPtr = generation;
            Component::SafePointer<CompareWindow> sp (this);
            auto stopPtr = stop;
            Thread::launch ([sp, a, b, hex, cs, ign, gen, genPtr, stopPtr]
            {
                bool binA = false, binB = false;
                String err;
                auto la = loadLines (a, hex, binA, err);
                auto lb = err.isEmpty() ? loadLines (b, hex || binA, binB, err) : StringArray();
                if (err.isEmpty() && binB && ! binA && ! hex) la = loadLines (a, true, binA, err);   // jeden binárny → oba hex
                std::vector<DiffRow> rows;
                if (err.isEmpty() && (int) *genPtr == gen) rows = diffLines (la, lb, cs || hex, ign && ! (hex || binA || binB), *stopPtr);
                const bool asHex = hex || binA || binB;
                MessageManager::callAsync ([sp, la, lb, rows, err, gen, genPtr, asHex]
                {
                    if (sp == nullptr || (int) *genPtr != gen) return;
                    sp->showResult (la, lb, rows, err, asHex);
                });
            });
        }

        void showResult (const StringArray& la, const StringArray& lb, const std::vector<DiffRow>& r, const String& err, bool asHex)
        {
            if (err.isNotEmpty()) { status = err; hasResult = false; repaint(); return; }
            lines[0] = la; lines[1] = lb; rows = r;
            hasResult = true;
            if (asHex && ! binT.getToggleState()) binT.setToggleState (true, dontSendNotification);
            buildVisible();
            int nBlocks = (int) blocks.size();
            int changed = 0;
            for (auto& x : rows) if (x.kind != 0) ++changed;
            const String na = titleA.isNotEmpty() ? titleA : File (pathA.getText()).getFileName();
            const String nb = titleB.isNotEmpty() ? titleB : File (pathB.getText()).getFileName();
            status = nBlocks == 0 ? tr ("Súbory sú rovnaké: ") + na + " = " + nb
                                  : tr ("Rozdielov: ") + String (nBlocks) + tr ("  ·  zmenených riadkov: ") + String (changed);
            if (nBlocks > 0) { curBlock = -1; jump (1); }
            repaint();
        }

        void buildVisible()
        {
            visible.clear();
            blocks.clear();
            const bool only = onlyDiffT.getToggleState();
            const int ctx = 2;
            std::vector<char> keep (rows.size(), only ? 0 : 1);
            if (only)
                for (size_t i = 0; i < rows.size(); ++i)
                    if (rows[i].kind != 0)
                        for (int q = -ctx; q <= ctx; ++q)
                        {
                            const long k = (long) i + q;
                            if (k >= 0 && k < (long) rows.size()) keep[(size_t) k] = 1;
                        }
            blockOf.clear();
            bool skipped = false;
            for (size_t i = 0; i < rows.size(); ++i)
            {
                if (! keep[i]) { skipped = true; continue; }
                if (skipped && ! visible.empty()) { visible.push_back (-1); blockOf.push_back (-1); }
                skipped = false;
                const bool startBlock = rows[i].kind != 0 && (i == 0 || rows[i - 1].kind == 0);
                if (startBlock) blocks.push_back ((int) visible.size());
                visible.push_back ((int) i);
                blockOf.push_back (rows[i].kind != 0 ? (int) blocks.size() - 1 : -1);
            }
            curBlock = jmin (curBlock, (int) blocks.size() - 1);
            nextB.setEnabled (! blocks.empty());
            prevB.setEnabled (! blocks.empty());
            setTop (curBlock >= 0 ? blocks[(size_t) curBlock] - 3 : 0);
            updateBars();
            repaint();
        }

        void jump (int dir)
        {
            if (blocks.empty()) return;
            curBlock = curBlock < 0 ? (dir > 0 ? 0 : (int) blocks.size() - 1) : jlimit (0, (int) blocks.size() - 1, curBlock + dir);
            setTop (blocks[(size_t) curBlock] - 3);
            paneA.repaint(); paneB.repaint();
        }

        void setTop (double t)
        {
            const int page = jmax (1, paneA.getHeight() / rowH);
            top = jlimit (0.0, (double) jmax (0, (int) visible.size() - page + 1), std::floor (t));
            vbar.setCurrentRangeStart (top, dontSendNotification);
            paneA.repaint(); paneB.repaint();
        }

        void updateBars()
        {
            const int page = jmax (1, paneA.getHeight() / rowH);
            vbar.setRangeLimits (0, jmax (1, (int) visible.size() + 1), dontSendNotification);
            vbar.setCurrentRange (top, page, dontSendNotification);
            int longest = 0;
            for (int s = 0; s < 2; ++s) for (auto& l : lines[s]) longest = jmax (longest, l.length());
            const float cw = GlyphArrangement::getStringWidth (mono(), "0");
            const int contentW = (int) (longest * cw) + 80;
            hbar.setRangeLimits (0, jmax (1, contentW), dontSendNotification);
            hbar.setCurrentRange (hoff, jmax (1, paneA.getWidth()), dontSendNotification);
        }

        void scrollBarMoved (ScrollBar* b, double start) override
        {
            if (b == &vbar) { top = std::floor (start); paneA.repaint(); paneB.repaint(); }
            else { hoff = (int) start; paneA.repaint(); paneB.repaint(); }
        }
    };

    void DiffPane::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
    {
        if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY)) return;
        owner.scrollBy (-w.deltaY * 8.0);
    }

    void DiffPane::paint (Graphics& g)
    {
        g.fillAll (col::docBg);
        const auto f = owner.mono();
        const float cw = GlyphArrangement::getStringWidth (f, "0");
        const int rh = CompareWindow::rowH;
        const int gutter = 52;
        const auto& L = owner.lines[side];
        const auto& O = owner.lines[1 - side];
        const int first = (int) owner.top;
        const int curStart = owner.curBlock >= 0 ? owner.blocks[(size_t) owner.curBlock] : -1;
        g.setFont (f);
        for (int r = 0; r * rh < getHeight(); ++r)
        {
            const int vi = first + r;
            if (vi >= (int) owner.visible.size()) break;
            const int y = r * rh;
            const int ri = owner.visible[(size_t) vi];
            if (ri < 0)
            {
                g.setColour (col::textDim);
                g.drawText (String::fromUTF8 ("\xe2\x80\xa6"), gutter + 6, y, 40, rh, Justification::centredLeft);
                continue;
            }
            const auto& d = owner.rows[(size_t) ri];
            const int idx = side == 0 ? d.a : d.b;
            const int oidx = side == 0 ? d.b : d.a;
            Colour bg = Colours::transparentBlack;
            if (d.kind == 1) bg = col::accent.withAlpha (0.55f);
            else if (idx >= 0 && d.kind != 0) bg = side == 0 ? Colour (0xffe5605a).withAlpha (0.22f) : Colour (0xff7fbf7a).withAlpha (0.22f);
            else if (idx < 0) bg = col::panel;
            if (! bg.isTransparent()) { g.setColour (bg); g.fillRect (gutter, y, getWidth() - gutter, rh); }
            // aktuálny rozdiel – značka v okraji
            if (curStart >= 0 && d.kind != 0 && vi < (int) owner.blockOf.size() && owner.blockOf[(size_t) vi] == owner.curBlock)
            {
                g.setColour (col::accentHi);
                g.fillRect (0, y, 4, rh);
            }
            if (idx < 0) continue;
            g.setColour (col::textDim);
            g.drawText (String (idx + 1), 4, y, gutter - 10, rh, Justification::centredRight);
            const String& s = L[idx];
            g.saveState();
            g.reduceClipRegion (gutter + 2, y, getWidth() - gutter - 2, rh);
            const float x0 = (float) (gutter + 6 - owner.hoff);
            // pri zmenenom riadku zvýrazniť rozdielny úsek
            if (d.kind == 1 && oidx >= 0)
            {
                const String& o = O[oidx];
                int p = 0;
                const int ls = s.length(), lo = o.length();
                while (p < ls && p < lo && s[p] == o[p]) ++p;
                int q = 0;
                while (q < ls - p && q < lo - p && s[ls - 1 - q] == o[lo - 1 - q]) ++q;
                if (ls - q > p)
                {
                    g.setColour (col::accentHi);
                    g.fillRect (x0 + p * cw, (float) y + 1, (ls - q - p) * cw, (float) rh - 2);
                }
            }
            g.setColour (col::text);
            g.drawSingleLineText (s, (int) x0, y + rh - 5);
            g.restoreState();
        }
        g.setColour (col::line);
        g.drawRect (getLocalBounds());
        g.drawVerticalLine (gutter, 0.0f, (float) getHeight());
    }
}

void Commander::showToolWindow (std::unique_ptr<Component> w, int width, int height)
{
    if (listWin != nullptr) return;
    w->getProperties().set ("kcW", width);
    w->getProperties().set ("kcH", height);
    listWin = std::move (w);
    addAndMakeVisible (*listWin);
    resized();
    listWin->enterModalState (true);
    listWin->grabKeyboardFocus();
    listWin->visibilityChanged();   // okná s políčkom si tu vezmú kurzor (pri pridaní ešte neboli na obrazovke)
}

void Commander::closeToolWindow()
{
    if (listWin == nullptr) return;
    listWin->exitModalState (0);
    auto* c = listWin.release();
    c->setVisible (false);
    MessageManager::callAsync ([c] { delete c; });
    focusActive();
}

void Commander::compareFiles()
{
    if (busy()) return;
    struct Src { CmdPanel* p; CmdPanel::Entry e; };
    std::vector<Src> src;
    auto usable = [] (const CmdPanel::Entry& e) { return ! e.up && ! e.dir && e.name.isNotEmpty(); };
    {
        std::vector<CmdPanel::Entry> sel;
        if (! act->isArchive() && ! act->isNet())
            for (auto& e : act->selectedEntries()) if (usable (e)) sel.push_back (e);
        if (sel.size() >= 2) { src.push_back ({ act, sel[0] }); src.push_back ({ act, sel[1] }); }
        else
            for (auto* p : { &left, &right })
            {
                if (p->isArchive() || p->isNet()) continue;
                if (const auto* e = p->currentEntry(); e != nullptr && usable (*e)) src.push_back ({ p, *e });
            }
    }
    Component::SafePointer<Commander> sp (this);
    auto open = [sp] (File a, File b, String na, String nb)
    {
        if (sp == nullptr || sp->busy()) return;
        auto w = std::make_unique<CompareWindow>();
        auto* win = w.get();
        win->onClose = [sp] { if (sp != nullptr) sp->closeToolWindow(); };
        sp->showToolWindow (std::move (w), 4000, 4000);
        win->setFiles (a, b, na, nb);
    };
    if (src.size() < 2) { open ({}, {}, {}, {}); return; }

    // súbory zo servera najprv stiahnuť do dočasného priečinka
    const auto tmp = File::getSpecialLocation (File::tempDirectory).getChildFile ("Korgus FTP").getChildFile ("porovnanie");
    tmp.deleteRecursively();
    File local[2];
    String names[2];
    std::vector<std::pair<std::shared_ptr<FtpSession>, FtpJob::Item>> downloads;
    for (int i = 0; i < 2; ++i)
    {
        auto& s = src[(size_t) i];
        names[i] = s.e.name;
        if (s.p->isRemote())
        {
            local[i] = tmp.getChildFile (i == 0 ? "a" : "b").getChildFile (s.e.name);
            local[i].getParentDirectory().createDirectory();
            downloads.push_back ({ s.p->session(), { local[i], s.e.rpath, false, s.e.size } });
            names[i] = s.p->session()->displayPrefix() + s.e.rpath;
        }
        else local[i] = s.e.file;
    }
    if (downloads.empty()) { open (local[0], local[1], {}, {}); return; }
    auto next = std::make_shared<std::function<void (size_t)>>();
    const File la = local[0], lb = local[1];
    const String na = names[0], nb = names[1];
    std::weak_ptr<std::function<void (size_t)>> weakNext = next;
    *next = [sp, downloads, weakNext, open, la, lb, na, nb] (size_t i)
    {
        if (sp == nullptr) return;
        if (i >= downloads.size()) { open (la, lb, na, nb); return; }
        auto self = weakNext.lock();
        sp->startFtpJob (downloads[i].first, FtpJob::Kind::Download, { downloads[i].second }, false, [sp, self, i] (FtpJob& j)
        {
            if (sp == nullptr || self == nullptr) return;
            if (j.error.isNotEmpty()) { sp->message (j.error, true); return; }
            (*self) (i + 1);
        });
    };
    (*next) (0);
}

// ---------------------------------------------------------------- hľadanie (Alt+F7) – okno ako v TC

namespace
{
    // čo hľadať (kópia ide do vlákna)
    struct FindSpec
    {
        StringArray roots;
        StringArray masks, excludes, excludeDirs;      // zástupné znaky; vylúčené za „|“, priečinky končia „\“
        bool nameRegex = false;
        String nameRx;
        int depth = -1;                                 // -1 všade, 0 len tento priečinok, n úrovní
        bool textOn = false, whole = false, caseSens = false, textRegex = false, notContaining = false;
        bool ansi = true, utf8 = true, utf16 = false;
        String text;
        bool dateOn = false; Time from, to;             // vrátane celého dňa „do“
        bool ageOn = false; int64 ageMs = 0;
        bool sizeOn = false; int sizeOp = 0; double sizeVal = 0; int64 sizeUnit = 1;   // 0 =, 1 <, 2 >
        int kind = 0;                                   // 0 súbory aj priečinky, 1 len súbory, 2 len priečinky
        int attr[4] = { 0, 0, 0, 0 };                   // r h s a: 0 nezáleží, 1 áno, 2 nie
    };

    // Windows-1250 (ANSI pre slovenčinu), znaky 0x80–0xFF
    const juce_wchar cp1250[128] = {
        0x20ac, 0xfffd, 0x201a, 0xfffd, 0x201e, 0x2026, 0x2020, 0x2021, 0xfffd, 0x2030, 0x0160, 0x2039, 0x015a, 0x0164, 0x017d, 0x0179,
        0xfffd, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0xfffd, 0x2122, 0x0161, 0x203a, 0x015b, 0x0165, 0x017e, 0x017a,
        0x00a0, 0x02c7, 0x02d8, 0x0141, 0x00a4, 0x0104, 0x00a6, 0x00a7, 0x00a8, 0x00a9, 0x015e, 0x00ab, 0x00ac, 0x00ad, 0x00ae, 0x017b,
        0x00b0, 0x00b1, 0x02db, 0x0142, 0x00b4, 0x00b5, 0x00b6, 0x00b7, 0x00b8, 0x0105, 0x015f, 0x00bb, 0x013d, 0x02dd, 0x013e, 0x017c,
        0x0154, 0x00c1, 0x00c2, 0x0102, 0x00c4, 0x0139, 0x0106, 0x00c7, 0x010c, 0x00c9, 0x0118, 0x00cb, 0x011a, 0x00cd, 0x00ce, 0x010e,
        0x0110, 0x0143, 0x0147, 0x00d3, 0x00d4, 0x0150, 0x00d6, 0x00d7, 0x0158, 0x016e, 0x00da, 0x0170, 0x00dc, 0x00dd, 0x0162, 0x00df,
        0x0155, 0x00e1, 0x00e2, 0x0103, 0x00e4, 0x013a, 0x0107, 0x00e7, 0x010d, 0x00e9, 0x0119, 0x00eb, 0x011b, 0x00ed, 0x00ee, 0x010f,
        0x0111, 0x0144, 0x0148, 0x00f3, 0x00f4, 0x0151, 0x00f6, 0x00f7, 0x0159, 0x016f, 0x00fa, 0x0171, 0x00fc, 0x00fd, 0x0163, 0x02d9 };

    using U32 = std::vector<juce_wchar>;

    void decodeAnsi (const uint8* p, size_t n, U32& out)
    {
        out.resize (n);
        for (size_t i = 0; i < n; ++i) out[i] = p[i] < 0x80 ? (juce_wchar) p[i] : cp1250[p[i] - 0x80];
    }

    void decodeUtf8 (const uint8* p, size_t n, U32& out)   // chybné bajty → U+FFFD (binárne súbory)
    {
        out.clear();
        out.reserve (n);
        for (size_t i = 0; i < n;)
        {
            const uint8 c = p[i];
            int len = c < 0x80 ? 1 : ((c >> 5) == 6 ? 2 : ((c >> 4) == 14 ? 3 : ((c >> 3) == 30 ? 4 : 0)));
            juce_wchar v = len == 1 ? c : (len == 2 ? (c & 0x1f) : (len == 3 ? (c & 0x0f) : (c & 0x07)));
            bool ok = len > 0 && i + (size_t) len <= n;
            for (int k = 1; ok && k < len; ++k)
            {
                if ((p[i + (size_t) k] & 0xc0) != 0x80) ok = false;
                else v = (v << 6) | (p[i + (size_t) k] & 0x3f);
            }
            if (! ok) { out.push_back (0xfffd); ++i; continue; }
            out.push_back (v);
            i += (size_t) len;
        }
    }

    void decodeUtf16 (const uint8* p, size_t n, U32& out)
    {
        out.resize (n / 2);
        for (size_t i = 0; i + 1 < n; i += 2) out[i / 2] = (juce_wchar) (p[i] | (p[i + 1] << 8));
    }

    // malé písmená aj bez nastaveného jazyka (towlower v „C“ zmení len A–Z): latinka s diakritikou, grécka, azbuka
    juce_wchar lower (juce_wchar c)
    {
        if (c < 0x80) return (c >= 'A' && c <= 'Z') ? c + 32 : c;
        if ((c >= 0xc0 && c <= 0xde && c != 0xd7) || (c >= 0x391 && c <= 0x3ab) || (c >= 0x410 && c <= 0x42f)) return c + 32;
        if (c >= 0x400 && c <= 0x40f) return c + 80;
        if (c >= 0x100 && c <= 0x17f)
        {
            if (c == 0x130 || c == 0x131 || c == 0x138 || c == 0x149 || c == 0x17f) return c;
            const bool oddUpper = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17e);
            return ((c & 1) == (oddUpper ? 1u : 0u)) ? c + 1 : c;
        }
        return CharacterFunctions::toLowerCase (c);
    }

    bool isWordChar (juce_wchar c) { return CharacterFunctions::isLetterOrDigit (c) || c == '_'; }

    struct TextMatcher
    {
        U32 pat;                     // pri nerozlišovaní veľkosti malými písmenami
        bool whole = false, caseSens = false, regex = false;
        std::unique_ptr<std::wregex> rx;

        bool init (const FindSpec& s, String& err)
        {
            whole = s.whole; caseSens = s.caseSens; regex = s.textRegex;
            if (regex)
            {
                try
                {
                    std::wstring p (s.text.toWideCharPointer());
                    if (whole) p = L"\\b(?:" + p + L")\\b";
                    rx = std::make_unique<std::wregex> (p, caseSens ? std::regex::ECMAScript : (std::regex::ECMAScript | std::regex::icase));
                }
                catch (...) { err = tr ("Chybný regulárny výraz"); return false; }
                return true;
            }
            for (auto t = s.text.getCharPointer(); ! t.isEmpty(); ++t)
                pat.push_back (caseSens ? *t : lower (*t));
            return ! pat.empty();
        }

        bool find (U32& txt) const
        {
            if (regex)
            {
                std::wstring w;
                w.reserve (txt.size());
                for (auto c : txt) w.push_back (c > 0xffff && sizeof (wchar_t) == 2 ? (wchar_t) 0xfffd : (wchar_t) c);
                return std::regex_search (w, *rx);
            }
            if (! caseSens) for (auto& c : txt) c = lower (c);
            auto it = txt.begin();
            for (;;)
            {
                it = std::search (it, txt.end(), pat.begin(), pat.end());
                if (it == txt.end()) return false;
                if (! whole) return true;
                const bool l = it == txt.begin() || ! isWordChar (*(it - 1));
                const auto e = it + (std::ptrdiff_t) pat.size();
                const bool r = e == txt.end() || ! isWordChar (*e);
                if (l && r) return true;
                ++it;
            }
        }
    };

    // obsahuje súbor text? (po kúskoch, s presahom, v zapnutých kódovaniach)
    bool fileHasText (const File& f, const FindSpec& s, const TextMatcher& m, TaskJob& j)
    {
        FileInputStream in (f);
        if (! in.openedOk()) return false;
        constexpr size_t chunk = 4 * 1024 * 1024, overlap = 64 * 1024;
        HeapBlock<uint8> buf (chunk + overlap);
        size_t keep = 0;
        U32 txt;
        while (! j.cancelled)
        {
            const int got = in.read (buf.get() + keep, (int) chunk);
            if (got <= 0) break;
            const size_t n = keep + (size_t) got;
            const bool last = in.isExhausted();
            if (s.ansi) { decodeAnsi (buf.get(), n, txt); if (m.find (txt)) return true; }
            if (s.utf8) { decodeUtf8 (buf.get(), n, txt); if (m.find (txt)) return true; }
            if (s.utf16)
            {
                decodeUtf16 (buf.get(), n, txt); if (m.find (txt)) return true;
                if (n > 1) { decodeUtf16 (buf.get() + 1, n - 1, txt); if (m.find (txt)) return true; }   // nepárny začiatok
            }
            if (last) break;
            keep = jmin (overlap, n);
            std::memmove (buf.get(), buf.get() + (n - keep), keep);
        }
        return false;
    }

    bool parseDate (const String& t, bool endOfDay, Time& out)
    {
        auto p = StringArray::fromTokens (t.trim(), ".-/ ", {});
        p.removeEmptyStrings();
        if (p.size() != 3) return false;
        int d = p[0].getIntValue(), mo = p[1].getIntValue(), y = p[2].getIntValue();
        if (p[0].length() == 4) std::swap (d, y);   // 2026-12-08
        if (y < 100) y += 2000;
        if (d < 1 || d > 31 || mo < 1 || mo > 12 || y < 1970) return false;
        out = endOfDay ? Time (y, mo - 1, d, 23, 59, 59, 999) : Time (y, mo - 1, d, 0, 0);
        return true;
    }

    // záložka (Všeobecné / Rozšírené)
    class TabBtn : public Button
    {
    public:
        TabBtn() : Button ({}) { setWantsKeyboardFocus (false); }
        bool on = false;
        void paintButton (Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat();
            if (on || over) { g.setColour (on ? col::panelHi : col::panelHi.withAlpha (0.5f)); g.fillRoundedRectangle (r, 3.0f); }
            if (on) { g.setColour (col::accent); g.fillRect (r.removeFromBottom (2.0f)); }
            g.setColour (col::text);
            g.setFont (FontOptions (13.0f));
            g.drawText (getButtonText(), getLocalBounds(), Justification::centred, true);
        }
    };

    // priebeh hľadania pre okno (vlákno zapisuje, okno číta)
    struct FindLive
    {
        CriticalSection lock;
        String dir;
        StringArray found;
    };

    class FindWindow : public Component, private Timer
    {
    public:
        FindWindow (PropertiesFile& s, const String& startDir, Array<File> drv) : settings (s), drives (std::move (drv))
        {
            setOpaque (false);
            setWantsKeyboardFocus (true);
            tabGen.setButtonText (tr ("Všeobecné"));
            tabAdv.setButtonText (tr ("Rozšírené"));
            tabGen.onClick = [this] { setTab (0); };
            tabAdv.onClick = [this] { setTab (1); };
            addAndMakeVisible (tabGen);
            addAndMakeVisible (tabAdv);

            for (auto* c : { &exprBox, &textBox })
            {
                c->setEditableText (true);
                general.add (c);
            }
            exprBox.addItemList (StringArray::fromLines (settings.getValue ("kcFindHist")), 1);
            textBox.addItemList (StringArray::fromLines (settings.getValue ("kcFindTextHist")), 1);
            exprBox.setText (exprBox.getNumItems() > 0 ? exprBox.getItemText (0) : String ("*"), dontSendNotification);
            textBox.setText (textBox.getNumItems() > 0 ? textBox.getItemText (0) : String(), dontSendNotification);
            dirEd.setText (startDir, false);
            general.add (&dirEd);
            browseB.setButtonText (">>");
            browseB.setTooltip (tr ("Vybrať priečinok"));
            browseB.onClick = [this] { browse(); };
            drivesB.setButtonText (tr ("Disky"));
            drivesB.onClick = [this] { drivesMenu(); };
            general.add (&browseB); general.add (&drivesB);
            depthBox.addItem (tr ("Všade, neobmedzená hĺbka"), 1);
            depthBox.addItem (tr ("Len tento priečinok"), 2);
            for (int i = 1; i <= 9; ++i) depthBox.addItem (String (i) + (i == 1 ? tr (" úroveň") : (i <= 4 ? tr (" úrovne") : tr (" úrovní"))), i + 2);
            depthBox.setSelectedId (jlimit (1, 11, settings.getIntValue ("kcFindDepth", 1)), dontSendNotification);
            general.add (&depthBox);
            struct T { ToggleButton* t; const char* text; const char* key; bool def; };
            const T toggles[] = { { &regexT, "RegEx", "kcFindRx", false }, { &textT, "Hľadať text:", "kcFindTextOn", false },
                                  { &wholeT, "Len celé slová", "kcFindWhole", false }, { &caseT, "Rozlišovať malé/veľké", "kcFindCase", false },
                                  { &txtRxT, "RegEx (text)", "kcFindTextRx", false }, { &ansiT, "ANSI (Windows)", "kcFindAnsi", true },
                                  { &utf8T, "UTF-8", "kcFindUtf8", true }, { &utf16T, "UTF-16", "kcFindUtf16", false },
                                  { &notT, "Hľadať súbory, ktoré text neobsahujú", "kcFindNot", false } };
            for (auto& x : toggles)
            {
                x.t->setButtonText (tr (x.text));
                x.t->setToggleState (settings.getBoolValue (x.key, x.def), dontSendNotification);
                x.t->setWantsKeyboardFocus (false);
                x.t->onClick = [this] { updateEnabled(); };
                general.add (x.t);
            }

            // Rozšírené
            dateT.setButtonText (tr ("Dátum od:"));
            ageT.setButtonText (tr ("Nie starší ako:"));
            sizeT.setButtonText (tr ("Veľkosť:"));
            for (auto* t : { &dateT, &ageT, &sizeT }) { t->setWantsKeyboardFocus (false); t->onClick = [this] { updateEnabled(); }; advanced.add (t); }
            fromEd.setText (Time::getCurrentTime().formatted ("%d.%m.%Y"), false);
            toEd.setText (Time::getCurrentTime().formatted ("%d.%m.%Y"), false);
            ageEd.setText ("1", false);
            ageEd.setInputRestrictions (6, "0123456789");
            sizeEd.setText ("1", false);
            sizeEd.setInputRestrictions (12, "0123456789.,");
            for (auto* e : { &fromEd, &toEd, &ageEd, &sizeEd }) advanced.add (e);
            ageUnit.addItemList ({ tr ("minút"), tr ("hodín"), tr ("dní"), tr ("týždňov"), tr ("mesiacov"), tr ("rokov") }, 1);
            ageUnit.setSelectedId (3, dontSendNotification);
            sizeOp.addItemList ({ "=", "<", ">" }, 1);
            sizeOp.setSelectedId (3, dontSendNotification);
            sizeUnit.addItemList ({ "B", "kB", "MB", "GB" }, 1);
            sizeUnit.setSelectedId (3, dontSendNotification);
            kindBox.addItemList ({ tr ("Súbory aj priečinky"), tr ("Len súbory"), tr ("Len priečinky") }, 1);
            kindBox.setSelectedId (1, dontSendNotification);
            for (auto* c : { &ageUnit, &sizeOp, &sizeUnit, &kindBox }) advanced.add (c);
            for (auto* c : attrBox)
            {
                c->addItemList ({ tr ("nezáleží"), tr ("áno"), tr ("nie") }, 1);
                c->setSelectedId (1, dontSendNotification);
                advanced.add (c);
            }

            for (auto* c : general) addAndMakeVisible (c);
            for (auto* c : advanced) addChildComponent (c);
            for (auto* e : { &dirEd, &fromEd, &toEd, &ageEd, &sizeEd })
            {
                e->setFont (FontOptions (13.0f));
                e->onReturnKey = [this] { start(); };
                e->onEscapeKey = [this] { if (onClose) onClose(); };
            }

            startB.setButtonText (tr ("Štart"));
            startB.onClick = [this] { start(); };
            cancelB.setButtonText (tr ("Zrušiť"));
            cancelB.onClick = [this] { if (onClose) onClose(); };
            helpB.setButtonText ("?");
            helpB.onClick = [this] { showHelp(); };
            closeX.onClick = [this] { if (onClose) onClose(); };
            for (auto* b : { (Component*) &startB, (Component*) &cancelB, (Component*) &helpB, (Component*) &closeX })
            {
                b->setWantsKeyboardFocus (false);
                addAndMakeVisible (b);
            }
            updateEnabled();
        }

        std::function<void()> onClose;
        std::function<void (const FindSpec&)> onStart;
        std::function<void()> onStop;

        // prepne okno na priebeh hľadania
        void showRunning (std::shared_ptr<FindLive> l)
        {
            live = std::move (l);
            running = true;
            for (auto* c : general) c->setVisible (false);
            for (auto* c : advanced) c->setVisible (false);
            for (auto* c : { (Component*) &tabGen, (Component*) &tabAdv, (Component*) &startB, (Component*) &helpB }) c->setVisible (false);
            cancelB.setButtonText (tr ("Zastaviť"));
            cancelB.onClick = [this] { if (onStop) onStop(); };
            closeX.onClick = [this] { if (onStop) onStop(); };
            startTimer (150);
            grabKeyboardFocus();
            repaint();
        }

        juce::Rectangle<int> card() const { return getLocalBounds().reduced (kcPopupM); }

        void paint (Graphics& g) override
        {
            kcPaintPopup (g, card());
            g.setColour (col::text);
            g.setFont (FontOptions (14.0f));
            g.drawText (tr ("Hľadanie súborov"), card().removeFromTop (kcHeadH).reduced (40, 0), Justification::centred, true);
            if (running) { paintRunning (g); return; }
            g.setColour (col::line);
            g.drawHorizontalLine (tabGen.getBottom(), (float) card().getX() + 12, (float) startB.getX() - 12);
            g.setFont (FontOptions (13.0f));
            for (auto& h : labels)
                if (h.tab == tab)
                {
                    g.setColour (h.enabler == nullptr || h.enabler->getToggleState() ? col::text : col::textDim);
                    g.drawText (h.text, h.r, Justification::centredLeft, true);
                }
        }

        void resized() override
        {
            labels.clear();
            closeX.setBounds (card().getRight() - 32, card().getY() + 4, 28, 28);
            auto r = card().reduced (14).withTrimmedTop (26);
            auto side = r.removeFromRight (110);
            r.removeFromRight (14);
            side.removeFromTop (30);
            startB.setBounds (side.removeFromTop (28)); side.removeFromTop (8);
            cancelB.setBounds (side.removeFromTop (28)); side.removeFromTop (8);
            helpB.setBounds (side.removeFromTop (28).removeFromLeft (28));

            auto tabs = r.removeFromTop (28);
            tabGen.setBounds (tabs.removeFromLeft (110));
            tabs.removeFromLeft (4);
            tabAdv.setBounds (tabs.removeFromLeft (110));
            r.removeFromTop (12);
            runArea = r.withTop (tabs.getY());
            const int lw = 120, rh = 26, gap = 8;
            auto row = [&] (juce::Rectangle<int>& a) { auto x = a.removeFromTop (rh); a.removeFromTop (gap); return x; };
            auto lab = [this] (juce::Rectangle<int>& x, int w, const char* t, int tb, ToggleButton* en = nullptr)
            {
                labels.push_back ({ x.removeFromLeft (w), tr (t), tb, en });
            };

            {   // Všeobecné
                auto a = r;
                auto x = row (a); lab (x, lw, "Hľadať výraz:", 0); exprBox.setBounds (x);
                x = row (a); lab (x, lw, "Hľadať tu:", 0);
                drivesB.setBounds (x.removeFromRight (70)); x.removeFromRight (4);
                browseB.setBounds (x.removeFromRight (34)); x.removeFromRight (4);
                dirEd.setBounds (x);
                x = row (a);
                regexT.setBounds (x.removeFromLeft (lw));
                depthBox.setBounds (x.removeFromRight (230)); x.removeFromRight (6);
                lab (x, x.getWidth(), "Hľadať v podpriečinkoch:", 0);
                labels.back().r = labels.back().r.withTrimmedLeft (jmax (0, labels.back().r.getWidth() - 170));
                a.removeFromTop (6);
                x = row (a); textT.setBounds (x.removeFromLeft (lw)); textBox.setBounds (x);
                auto opts = row (a).withTrimmedLeft (lw);
                const int cw = opts.getWidth() / 3;
                wholeT.setBounds (opts.removeFromLeft (cw)); caseT.setBounds (opts.removeFromLeft (cw)); txtRxT.setBounds (opts);
                opts = row (a).withTrimmedLeft (lw);
                ansiT.setBounds (opts.removeFromLeft (cw)); utf8T.setBounds (opts.removeFromLeft (cw)); utf16T.setBounds (opts);
                notT.setBounds (row (a).withTrimmedLeft (lw));
            }
            {   // Rozšírené
                auto a = r;
                auto x = row (a);
                dateT.setBounds (x.removeFromLeft (lw + 20));
                fromEd.setBounds (x.removeFromLeft (110)); x.removeFromLeft (8);
                lab (x, 28, "do:", 1, &dateT);
                toEd.setBounds (x.removeFromLeft (110));
                x = row (a);
                ageT.setBounds (x.removeFromLeft (lw + 20));
                ageEd.setBounds (x.removeFromLeft (70)); x.removeFromLeft (8);
                ageUnit.setBounds (x.removeFromLeft (150));
                x = row (a);
                sizeT.setBounds (x.removeFromLeft (lw + 20));
                sizeOp.setBounds (x.removeFromLeft (56)); x.removeFromLeft (8);
                sizeEd.setBounds (x.removeFromLeft (100)); x.removeFromLeft (8);
                sizeUnit.setBounds (x.removeFromLeft (80));
                a.removeFromTop (6);
                x = row (a);
                lab (x, lw + 20, "Hľadať:", 1);
                kindBox.setBounds (x.removeFromLeft (220));
                a.removeFromTop (6);
                const char* an[] = { "Len na čítanie:", "Skrytý:", "Systémový:", "Archív:" };
                for (int i = 0; i < 4; i += 2)
                {
                    x = row (a);
                    auto l = x.removeFromLeft (x.getWidth() / 2);
                    lab (l, lw + 20, an[i], 1); attrBox[i]->setBounds (l.removeFromLeft (130));
                    lab (x, 100, an[i + 1], 1); attrBox[i + 1]->setBounds (x.removeFromLeft (130));
                }
            }
        }

        bool keyPressed (const KeyPress& k) override
        {
            if (running) { if (k.isKeyCode (KeyPress::escapeKey) && onStop) onStop(); return true; }
            if (k.isKeyCode (KeyPress::escapeKey)) { if (onClose) onClose(); return true; }
            if (k.isKeyCode (KeyPress::returnKey)) { start(); return true; }
            if (k.isKeyCode (KeyPress::tabKey) && k.getModifiers().isCtrlDown()) { setTab (1 - tab); return true; }
            return false;
        }
        void visibilityChanged() override
        {
            if (! isShowing() || running) return;
            Component::SafePointer<FindWindow> sp (this);
            MessageManager::callAsync ([sp]
            {
                if (sp == nullptr) return;
                sp->exprBox.showEditor();
                if (auto* ed = sp->exprEditor()) ed->addKeyListener (&sp->exprKeys);
            });
        }

    private:
        PropertiesFile& settings;
        Array<File> drives;
        int tab = 0;
        TabBtn tabGen, tabAdv;
        // v políčku s výrazom: Enter hneď hľadá, Esc hneď zavrie (nie až na druhýkrát)
        struct ExprKeys : KeyListener
        {
            explicit ExprKeys (FindWindow& w) : owner (w) {}
            bool keyPressed (const KeyPress& k, Component*) override
            {
                const bool enter = k.isKeyCode (KeyPress::returnKey), esc = k.isKeyCode (KeyPress::escapeKey);
                if (! enter && ! esc) return false;
                Component::SafePointer<FindWindow> sp (&owner);
                MessageManager::callAsync ([sp, enter]
                {
                    if (sp == nullptr || sp->running) return;
                    if (auto* l = sp->exprLabel()) l->hideEditor (false);   // prevezme napísaný text
                    if (enter) sp->start(); else if (sp->onClose) sp->onClose();
                });
                return true;
            }
            FindWindow& owner;
        } exprKeys { *this };
        Label* exprLabel() { for (auto* c : exprBox.getChildren()) if (auto* l = dynamic_cast<Label*> (c)) return l; return nullptr; }
        TextEditor* exprEditor() { auto* l = exprLabel(); return l != nullptr ? l->getCurrentTextEditor() : nullptr; }
        ComboBox exprBox, textBox, depthBox;
        TextEditor dirEd;
        TcButton browseB, drivesB;
        ToggleButton regexT, textT, wholeT, caseT, txtRxT, ansiT, utf8T, utf16T, notT;
        ToggleButton dateT, ageT, sizeT;
        TextEditor fromEd, toEd, ageEd, sizeEd;
        ComboBox ageUnit, sizeOp, sizeUnit, kindBox, attrR, attrH, attrS, attrA;
        ComboBox* attrBox[4] = { &attrR, &attrH, &attrS, &attrA };
        Array<Component*> general, advanced;
        TcButton startB { true }, cancelB, helpB;
        CloseX closeX;
        struct Lab { juce::Rectangle<int> r; String text; int tab; ToggleButton* enabler; };
        std::vector<Lab> labels;
        std::unique_ptr<FileChooser> chooser;
        bool running = false;
        std::shared_ptr<FindLive> live;
        juce::Rectangle<int> runArea;
        String shownDir;
        StringArray shownFound;
        int shownCount = 0;

        void timerCallback() override
        {
            if (live == nullptr) return;
            const ScopedLock sl (live->lock);
            shownDir = live->dir;
            shownCount = live->found.size();
            shownFound.clearQuick();
            for (int i = jmax (0, shownCount - 200); i < shownCount; ++i) shownFound.add (live->found[i]);
            repaint();
        }

        void paintRunning (Graphics& g)
        {
            auto r = runArea;
            g.setFont (FontOptions (15.0f, Font::bold));
            g.setColour (col::text);
            const int dots = (int) ((Time::getMillisecondCounter() / 400) % 4);
            g.drawText (tr ("Hľadám") + String ("...").substring (0, dots), r.removeFromTop (26), Justification::centredLeft, true);
            g.setFont (FontOptions (13.0f));
            g.drawText (tr ("Nájdené: ") + String (shownCount), r.removeFromTop (22), Justification::centredLeft, true);
            g.setColour (col::textDim);
            g.drawText (shownDir, r.removeFromTop (22), Justification::centredLeft, true);
            r.removeFromTop (8);
            g.setColour (col::bg);
            g.fillRoundedRectangle (r.toFloat(), 3.0f);
            g.setColour (col::line);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 3.0f, 1.0f);
            auto lr = r.reduced (8, 6);
            const int lh = 19, fit = jmax (1, lr.getHeight() / lh);
            g.setColour (col::text);
            for (int i = jmax (0, shownFound.size() - fit); i < shownFound.size(); ++i)
                g.drawText (shownFound[i], lr.removeFromTop (lh), Justification::centredLeft, true);
        }

        void setTab (int t)
        {
            tab = t;
            tabGen.on = t == 0; tabAdv.on = t == 1;
            for (auto* c : general) c->setVisible (t == 0);
            for (auto* c : advanced) c->setVisible (t == 1);
            tabGen.repaint(); tabAdv.repaint();
            repaint();
        }

        void updateEnabled()
        {
            const bool tOn = textT.getToggleState();
            textBox.setEnabled (tOn);
            for (auto* t : { &wholeT, &caseT, &txtRxT, &ansiT, &utf8T, &utf16T, &notT }) t->setEnabled (tOn);
            fromEd.setEnabled (dateT.getToggleState()); toEd.setEnabled (dateT.getToggleState());
            ageEd.setEnabled (ageT.getToggleState()); ageUnit.setEnabled (ageT.getToggleState());
            for (auto* c : { (Component*) &sizeOp, (Component*) &sizeEd, (Component*) &sizeUnit }) c->setEnabled (sizeT.getToggleState());
            tabGen.on = tab == 0; tabAdv.on = tab == 1;
            repaint();
        }

        void browse()
        {
            const File cur (dirEd.getText().upToFirstOccurrenceOf (";", false, false).trim());
            chooser = std::make_unique<FileChooser> (tr ("Vybrať priečinok"), cur.isDirectory() ? cur : File());
            Component::SafePointer<FindWindow> sp (this);
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [sp] (const FileChooser& fc)
            {
                if (sp != nullptr && fc.getResult() != File()) sp->dirEd.setText (fc.getResult().getFullPathName(), false);
            });
        }

        void drivesMenu()
        {
            PopupMenu m;
            m.addItem (1, tr ("Všetky disky"));
            m.addSeparator();
            for (int i = 0; i < drives.size(); ++i) m.addItem (10 + i, drives[i].getFullPathName());
            Component::SafePointer<FindWindow> sp (this);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (&drivesB), [sp] (int r)
            {
                if (sp == nullptr || r <= 0) return;
                if (r == 1)
                {
                    StringArray a;
                    for (auto& d : sp->drives) a.add (d.getFullPathName());
                    sp->dirEd.setText (a.joinIntoString (";"), false);
                }
                else if (r - 10 < sp->drives.size()) sp->dirEd.setText (sp->drives[r - 10].getFullPathName(), false);
            });
        }

        static void remember (PropertiesFile& s, const char* key, const String& v)
        {
            if (v.isEmpty()) return;
            auto h = StringArray::fromLines (s.getValue (key));
            h.removeString (v);
            h.insert (0, v);
            h.removeEmptyStrings();
            while (h.size() > 20) h.remove (h.size() - 1);
            s.setValue (key, h.joinIntoString ("\n"));
        }

        void start()
        {
            if (! onStart) return;
            FindSpec s;
            auto fail = [this] (const String& m, Component* c)
            {
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, tr ("Hľadanie súborov"), m);
                if (c != nullptr) c->grabKeyboardFocus();
            };
            // kde
            for (auto& d : StringArray::fromTokens (dirEd.getText(), ";", "\""))
            {
                const String t = d.trim().unquoted();
                if (t.isEmpty()) continue;
                if (! File::isAbsolutePath (t) || ! File (t).isDirectory()) { fail (tr ("Priečinok neexistuje: ") + t, &dirEd); return; }
                s.roots.add (File (t).getFullPathName());
            }
            if (s.roots.isEmpty()) { fail (tr ("Zadaj, kde hľadať."), &dirEd); return; }
            // výraz: masky oddelené „;“, za „|“ vylúčené (priečinok končí „\“)
            const String expr = exprBox.getText().trim();
            s.nameRegex = regexT.getToggleState();
            if (s.nameRegex)
            {
                s.nameRx = expr;
                try { std::wregex test (std::wstring (expr.toWideCharPointer()), std::regex::ECMAScript | std::regex::icase); }
                catch (...) { fail (tr ("Chybný regulárny výraz"), &exprBox); return; }
            }
            else
            {
                const String inc = expr.upToFirstOccurrenceOf ("|", false, false), exc = expr.fromFirstOccurrenceOf ("|", false, false);
                for (auto& t : StringArray::fromTokens (inc, ";", "\""))
                {
                    String m = t.trim().unquoted();
                    if (m.isEmpty()) continue;
                    if (! m.containsAnyOf ("*?")) m = "*" + m + "*";
                    s.masks.add (m);
                }
                for (auto& t : StringArray::fromTokens (exc, ";", "\""))
                {
                    String m = t.trim().unquoted();
                    if (m.isEmpty()) continue;
                    if (m.endsWithChar ('\\')) s.excludeDirs.add (m.dropLastCharacters (1));
                    else s.excludes.add (m);
                }
                if (s.masks.isEmpty()) s.masks.add ("*");
            }
            s.depth = depthBox.getSelectedId() <= 1 ? -1 : depthBox.getSelectedId() - 2;
            // text
            s.textOn = textT.getToggleState() && textBox.getText().isNotEmpty();
            s.text = textBox.getText();
            s.whole = wholeT.getToggleState(); s.caseSens = caseT.getToggleState(); s.textRegex = txtRxT.getToggleState();
            s.notContaining = notT.getToggleState();
            s.ansi = ansiT.getToggleState(); s.utf8 = utf8T.getToggleState(); s.utf16 = utf16T.getToggleState();
            if (s.textOn)
            {
                if (! s.ansi && ! s.utf8 && ! s.utf16) { fail (tr ("Zapni aspoň jedno kódovanie (ANSI, UTF-8 alebo UTF-16)."), nullptr); return; }
                TextMatcher m;
                String err;
                if (! m.init (s, err)) { fail (err.isNotEmpty() ? err : tr ("Zadaj text."), &textBox); return; }
            }
            // rozšírené
            s.dateOn = dateT.getToggleState();
            if (s.dateOn && (! parseDate (fromEd.getText(), false, s.from) || ! parseDate (toEd.getText(), true, s.to)))
            {
                setTab (1);
                fail (tr ("Dátum zadaj ako deň.mesiac.rok, napr. 8.12.2026"), &fromEd);
                return;
            }
            s.ageOn = ageT.getToggleState();
            {
                const int64 units[] = { 60000LL, 3600000LL, 86400000LL, 7 * 86400000LL, 30 * 86400000LL, 365 * 86400000LL };
                s.ageMs = (int64) ageEd.getText().getLargeIntValue() * units[jlimit (0, 5, ageUnit.getSelectedId() - 1)];
            }
            s.sizeOn = sizeT.getToggleState();
            s.sizeOp = sizeOp.getSelectedId() - 1;
            s.sizeVal = sizeEd.getText().replaceCharacter (',', '.').getDoubleValue();
            {
                const int64 units[] = { 1LL, 1024LL, 1024LL * 1024, 1024LL * 1024 * 1024 };
                s.sizeUnit = units[jlimit (0, 3, sizeUnit.getSelectedId() - 1)];
            }
            s.kind = kindBox.getSelectedId() - 1;
            for (int i = 0; i < 4; ++i) s.attr[i] = attrBox[i]->getSelectedId() - 1;

            // zapamätať
            remember (settings, "kcFindHist", expr);
            remember (settings, "kcFindTextHist", textBox.getText());
            settings.setValue ("kcFindDepth", depthBox.getSelectedId());
            settings.setValue ("kcFindRx", regexT.getToggleState());
            settings.setValue ("kcFindTextOn", textT.getToggleState());
            settings.setValue ("kcFindWhole", s.whole);
            settings.setValue ("kcFindCase", s.caseSens);
            settings.setValue ("kcFindTextRx", s.textRegex);
            settings.setValue ("kcFindAnsi", s.ansi);
            settings.setValue ("kcFindUtf8", s.utf8);
            settings.setValue ("kcFindUtf16", s.utf16);
            settings.setValue ("kcFindNot", s.notContaining);
            settings.saveIfNeeded();
            onStart (s);
        }

        void showHelp()
        {
            struct Help : public Component
            {
                Help() { setSize (470, 360); }
                void paint (Graphics& g) override
                {
                    g.fillAll (col::panel);
                    g.setColour (col::text);
                    g.setFont (FontOptions (13.0f));
                    g.drawMultiLineText (tr ("Hľadať výraz: masky oddelené bodkočiarkou, napr. *.mp3;*.wav\n"
                                             "Bez * a ? sa hľadá časť názvu (faktura = *faktura*).\n"
                                             "Za | sú vylúčené: *.txt | temp* ; priečinok končí \\, napr. | node_modules\\\n"
                                             "RegEx: výraz je regulárny výraz pre názov.\n\n"
                                             "Hľadať tu: viac priečinkov oddeľ bodkočiarkou. >> vyberie priečinok, Disky ponúkne disky.\n\n"
                                             "Hľadať text: hľadá v obsahu súborov v zapnutých kódovaniach. ANSI je slovenské Windows (1250).\n"
                                             "Hľadať súbory, ktoré text neobsahujú: opačný výsledok.\n\n"
                                             "Rozšírené: dátum zmeny, vek, veľkosť, atribúty.\n\n"
                                             "Výsledky sa ukážu v aktívnom paneli. Dajú sa kopírovať, presúvať aj mazať.\n"
                                             ".. alebo Backspace vráti bežný zoznam. Ctrl+Tab prepína záložky."),
                                         12, 22, getWidth() - 24);
                }
            };
            CallOutBox::launchAsynchronously (std::make_unique<Help>(), helpB.getScreenBounds(), nullptr);
        }
    };

    bool matchesName (const File& f, bool isDir, const FindSpec& s, const std::wregex* rx)
    {
        const String n = f.getFileName();
        if (s.nameRegex) return rx == nullptr || std::regex_search (std::wstring (n.toWideCharPointer()), *rx);
        bool ok = false;
        for (auto& m : s.masks) if (n.matchesWildcard (m, true)) { ok = true; break; }
        if (! ok) return false;
        for (auto& m : s.excludes) if (n.matchesWildcard (m, true)) return false;
        if (isDir) for (auto& m : s.excludeDirs) if (n.matchesWildcard (m, true)) return false;
        return true;
    }

    bool matchesRest (const File& f, bool isDir, int64 size, Time mod, const FindSpec& s)
    {
        if (s.kind == 1 && isDir) return false;
        if (s.kind == 2 && ! isDir) return false;
        if (s.dateOn && (mod < s.from || mod > s.to)) return false;
        if (s.ageOn && (Time::getCurrentTime() - mod).inMilliseconds() > s.ageMs) return false;
        if (s.sizeOn)
        {
            if (isDir) return false;
            const double v = (double) size / (double) s.sizeUnit;
            if (s.sizeOp == 0 && std::llround (v) != std::llround (s.sizeVal)) return false;
            if (s.sizeOp == 1 && ! (v < s.sizeVal)) return false;
            if (s.sizeOp == 2 && ! (v > s.sizeVal)) return false;
        }
        if (s.attr[0] || s.attr[1] || s.attr[2] || s.attr[3])
        {
            const int a = winshell::getAttributes (f);
            if (a < 0) return false;
            const int bits[] = { 1, 2, 4, 32 };
            for (int i = 0; i < 4; ++i)
                if (s.attr[i] != 0 && ((a & bits[i]) != 0) != (s.attr[i] == 1)) return false;
        }
        return true;
    }
}

void Commander::searchFiles()
{
    if (busy()) return;
    const String startDir = act->isVirtual() ? settings.getValue ("kcFindDir", File::getSpecialLocation (File::userHomeDirectory).getFullPathName())
                                             : act->getFolder().getFullPathName();
    auto w = std::make_unique<FindWindow> (settings, startDir, act->driveList());
    auto* win = w.get();
    Component::SafePointer<Commander> sp (this);
    win->onClose = [sp] { if (sp != nullptr) sp->closeToolWindow(); };
    win->onStart = [sp] (const FindSpec& spec)
    {
        if (sp == nullptr) return;
        sp->settings.setValue ("kcFindDir", spec.roots[0]);
        CmdPanel* p = sp->act;
        Component::SafePointer<CmdPanel> pp (p);
        auto live = std::make_shared<FindLive>();
        sp->startTask (tr ("Hľadám"), [spec, live] (TaskJob& j)
        {
            constexpr size_t maxFound = 50000;
            std::unique_ptr<std::wregex> rx;
            if (spec.nameRegex && spec.nameRx.isNotEmpty())
            {
                try { rx = std::make_unique<std::wregex> (std::wstring (spec.nameRx.toWideCharPointer()), std::regex::ECMAScript | std::regex::icase); }
                catch (...) {}
            }
            TextMatcher tm;
            String err;
            if (spec.textOn) tm.init (spec, err);
            auto check = [&] (const File& f, bool isDir, int64 size, Time mod)
            {
                if (! matchesName (f, isDir, spec, rx.get())) return;
                if (! matchesRest (f, isDir, size, mod, spec)) return;
                if (spec.textOn)
                {
                    if (isDir) return;
                    if (fileHasText (f, spec, tm, j) == spec.notContaining) return;
                }
                j.lines.push_back (f.getFullPathName());
                const ScopedLock sl (live->lock);
                live->found.add (f.getFullPathName());
            };
            std::function<void (const File&, int)> walk = [&] (const File& dir, int level)
            {
                { const ScopedLock sl (live->lock); live->dir = dir.getFullPathName(); }
                Array<File> subs;
                for (const auto& e : RangedDirectoryIterator (dir, false, "*", File::findFilesAndDirectories))
                {
                    if (j.cancelled || j.lines.size() >= maxFound) return;
                    const File f = e.getFile();
                    const bool isDir = e.isDirectory();
                    check (f, isDir, isDir ? 0 : e.getFileSize(), e.getModificationTime());
                    if (isDir && ! f.isSymbolicLink())
                    {
                        bool skip = false;
                        for (auto& m : spec.excludeDirs) if (f.getFileName().matchesWildcard (m, true)) { skip = true; break; }
                        if (! skip) subs.add (f);
                    }
                }
                if (spec.depth >= 0 && level >= spec.depth) return;
                for (auto& d : subs)
                {
                    if (j.cancelled || j.lines.size() >= maxFound) return;
                    walk (d, level + 1);
                }
            };
            for (int r = 0; r < spec.roots.size() && ! j.cancelled; ++r)
            {
                const File root (spec.roots[r]);
                { const ScopedLock sl (live->lock); live->dir = root.getFullPathName(); }
                // priebeh podľa priečinkov prvej úrovne
                Array<File> tops;
                for (const auto& e : RangedDirectoryIterator (root, false, "*", File::findFilesAndDirectories))
                {
                    const File f = e.getFile();
                    const bool isDir = e.isDirectory();
                    check (f, isDir, isDir ? 0 : e.getFileSize(), e.getModificationTime());
                    if (isDir && ! f.isSymbolicLink())
                    {
                        bool skip = false;
                        for (auto& m : spec.excludeDirs) if (f.getFileName().matchesWildcard (m, true)) { skip = true; break; }
                        if (! skip) tops.add (f);
                    }
                    if (j.cancelled || j.lines.size() >= maxFound) break;
                }
                if (spec.depth == 0) { j.progress = (double) (r + 1) / spec.roots.size(); continue; }
                for (int i = 0; i < tops.size() && ! j.cancelled && j.lines.size() < maxFound; ++i)
                {
                    walk (tops[i], 1);
                    j.progress = ((double) r + (double) (i + 1) / (double) jmax (1, tops.size())) / (double) spec.roots.size();
                }
            }
        }, [sp, pp, spec] (TaskJob& j)
        {
            if (sp == nullptr) return;
            sp->closeToolWindow();
            if (j.lines.empty()) { sp->message (j.cancelled ? tr ("Zrušené") : tr ("Nič sa nenašlo.")); return; }
            Array<File> files;
            for (auto& l : j.lines) files.add (File (l));
            CmdPanel* target = pp != nullptr ? pp.getComponent() : &sp->activePanel();
            sp->setActive (*target);
            target->setResults (File (spec.roots[0]), files);
            sp->message (tr ("Nájdené: ") + String (files.size()) + (files.size() >= 50000 ? tr (" (prvých 50000)") : String())
                         + (j.cancelled ? tr (" · zrušené") : String()));
        });
        if (sp->task == nullptr) { sp->closeToolWindow(); return; }   // iná úloha ešte beží
        if (auto* fw = dynamic_cast<FindWindow*> (sp->listWin.get()))
        {
            fw->onStop = [sp] { if (sp != nullptr && sp->task != nullptr) sp->task->cancel(); };
            fw->showRunning (live);
        }
    };
    showToolWindow (std::move (w), 820, 470);
}

// ---------------------------------------------------------------- porovnanie podľa obsahu

// ---------------------------------------------------------------- synchronizácia priečinkov

void Commander::syncDirs()
{
    if (busy()) return;
    if (left.isArchive() || right.isArchive()) { message (tr ("Archív sa synchronizovať nedá."), true); return; }
    if (left.isRemote() && right.isRemote()) { message (tr ("Synchronizovať sa dá disk s diskom alebo disk so serverom."), true); return; }
    const File ld = left.getFolder(), rd = right.getFolder();
    auto ls = left.session(), rs = right.session();
    const String lrd = left.remoteDir(), rrd = right.remoteDir();
    if (ls == nullptr && rs == nullptr && ld == rd) { message (tr ("Oba panely ukazujú ten istý priečinok."), true); return; }
    Component::SafePointer<Commander> sp (this);
    dialog (tr ("Synchronizovať priečinky"),
            tr ("Ľavý: ") + left.displayPathRaw() + "\n" + tr ("Pravý: ") + right.displayPathRaw() + "\n\n"
            + tr ("Porovná aj podpriečinky podľa veľkosti a dátumu. Nič sa nemaže."), nullptr,
            { String::fromUTF8 ("\xe2\x86\x92 ") + tr ("Doprava"), String::fromUTF8 ("\xe2\x86\x90 ") + tr ("Doľava"),
              tr ("Oba smery"), tr ("Zrušiť") },
            [sp, ld, rd, ls, rs, lrd, rrd] (int dirn, String)
    {
        if (sp == nullptr || dirn < 1 || dirn > 3) return;
        sp->startTask (tr ("Porovnávam"), [ld, rd, ls, rs, lrd, rrd, dirn] (TaskJob& j)
        {
            Tree L, R;
            if (ls != nullptr) walkRemote (*ls, lrd, {}, L, j); else walkLocal (ld, L, j);
            j.progress = 0.5;
            if (rs != nullptr) walkRemote (*rs, rrd, {}, R, j); else walkLocal (rd, R, j);
            if (j.cancelled) return;
            // 1 = zľava doprava, 2 = sprava doľava; chýbajúci priečinok sa kopíruje celý
            std::vector<std::pair<String, int>> plan;
            StringArray skipUnder;
            auto skipped = [&] (const String& rel) { for (auto& s : skipUnder) if (rel.startsWith (s + "/")) return true; return false; };
            auto consider = [&] (const Tree& A, const Tree& B, int code)
            {
                for (auto& [rel, a] : A)
                {
                    if (skipped (rel)) continue;
                    auto it = B.find (rel);
                    if (it == B.end()) { plan.push_back ({ rel, code }); if (a.dir) skipUnder.add (rel); continue; }
                    const auto& b = it->second;
                    if (a.dir || b.dir) continue;
                    const bool newer = a.mod.toMilliseconds() > b.mod.toMilliseconds() + 120000;
                    const bool older = b.mod.toMilliseconds() > a.mod.toMilliseconds() + 120000;
                    if (newer || (a.size != b.size && ! older)) plan.push_back ({ rel, code });
                }
            };
            if (dirn == 1 || dirn == 3) consider (L, R, 1);
            if (dirn == 2 || dirn == 3) consider (R, L, 2);
            for (auto& [rel, code] : plan) j.lines.push_back (String (code) + "|" + rel);
            j.progress = 1.0;
        }, [sp, ld, rd, ls, rs, lrd, rrd, dirn] (TaskJob& j)
        {
            if (sp == nullptr) return;
            if (j.error.isNotEmpty()) sp->message (j.error, true);
            if (j.lines.empty()) { if (j.error.isEmpty()) sp->message (tr ("Priečinky sú rovnaké.")); return; }
            std::vector<std::pair<String, int>> plan;
            StringArray lines;
            for (auto& l : j.lines)
            {
                const int code = l.upToFirstOccurrenceOf ("|", false, false).getIntValue();
                const String rel = l.fromFirstOccurrenceOf ("|", false, false);
                plan.push_back ({ rel, code });
                lines.add (String::fromUTF8 (code == 1 ? "\xe2\x86\x92  " : "\xe2\x86\x90  ") + rel);
            }
            sp->message ({});
            sp->showList (tr ("Synchronizácia – ") + items ((int) plan.size()), lines, tr ("Synchronizovať"),
                          [sp, dirn, plan, ld, rd, ls, lrd, rs, rrd] { if (sp != nullptr) sp->runSync (dirn, plan, ld, rd, ls, lrd, rs, rrd); }, nullptr);
        });
    });
}

void Commander::runSync (int, const std::vector<std::pair<String, int>>& plan, const File& ld, const File& rd,
                         std::shared_ptr<FtpSession> ls, String lrd, std::shared_ptr<FtpSession> rs, String rrd)
{
    Component::SafePointer<Commander> sp (this);
    auto finish = [sp] (const String& m, bool err)
    {
        if (sp == nullptr) return;
        sp->left.reload();
        sp->right.reload();
        sp->message (m, err);
    };
    if (ls == nullptr && rs == nullptr)
    {
        std::vector<Transfer::Item> its;
        for (auto& [rel, code] : plan)
        {
            const File from = (code == 1 ? ld : rd).getChildFile (rel), to = (code == 1 ? rd : ld).getChildFile (rel);
            to.getParentDirectory().createDirectory();
            if (from.exists()) its.push_back ({ from, to });
        }
        startTransfer (std::move (its), false, [finish] (Transfer& t)
        {
            finish (tr ("Synchronizované: ") + String ((int) t.completed.size()) + (t.error.isNotEmpty() ? " · " + t.error : String()), t.error.isNotEmpty());
        });
        return;
    }
    // disk ↔ server: nahrať aj stiahnuť (dve úlohy za sebou)
    const bool leftRemote = ls != nullptr;
    auto s = leftRemote ? ls : rs;
    const File local = leftRemote ? rd : ld;
    const String remote = leftRemote ? lrd : rrd;
    std::vector<FtpJob::Item> up, down;
    for (auto& [rel, code] : plan)
    {
        const bool toRemote = (code == 1) != leftRemote;   // smer k serveru
        const File lf = local.getChildFile (rel);
        const String rf = FtpSession::join (remote, rel);
        if (toRemote) { if (lf.exists()) up.push_back ({ lf, rf, lf.isDirectory(), lf.getSize() }); }
        else down.push_back ({ lf, rf, false, 0 });
    }
    auto runDown = [sp, s, down, finish] (String upMsg)
    {
        if (sp == nullptr) return;
        if (down.empty()) { finish (upMsg, false); return; }
        // pri sťahovaní treba vedieť, čo je priečinok – zistí sa zo zoznamu nadradeného priečinka
        std::vector<FtpJob::Item> its = down;
        for (auto& it : its)
        {
            std::vector<FtpEntry> v;
            String err;
            if (s->list (FtpSession::parent (it.remote), v, err))
                for (auto& e : v)
                    if (e.name == it.remote.fromLastOccurrenceOf ("/", false, false)) { it.dir = e.dir; it.size = e.size; }
            it.local.getParentDirectory().createDirectory();
        }
        sp->startFtpJob (s, FtpJob::Kind::Download, std::move (its), false, [finish, upMsg] (FtpJob& j)
        {
            finish (upMsg + tr ("Stiahnuté: ") + String (j.completedCount()) + (j.error.isNotEmpty() ? " · " + j.error : String()), j.error.isNotEmpty());
        });
    };
    if (up.empty()) { runDown ({}); return; }
    startFtpJob (s, FtpJob::Kind::Upload, std::move (up), false, [sp, runDown] (FtpJob& j)
    {
        const String m = tr ("Nahrané: ") + String (j.completedCount()) + (j.error.isNotEmpty() ? " · " + j.error : String()) + " · ";
        MessageManager::callAsync ([sp, runDown, m] { if (sp != nullptr) runDown (m); });
    });
}
}

namespace kp
{
// ---------------------------------------------------------------- Ctrl+Z

void Commander::pushUndo (std::vector<std::pair<File, File>> batch)
{
    if (batch.empty()) return;
    undoStack.push_back (std::move (batch));
    if (undoStack.size() > 30) undoStack.erase (undoStack.begin());
}

void Commander::undo()
{
    if (busy()) return;
    if (undoStack.empty()) { message (tr ("Nie je čo vrátiť.")); return; }
    auto batch = std::move (undoStack.back());
    undoStack.pop_back();
    int ok = 0;
    for (auto it = batch.rbegin(); it != batch.rend(); ++it)
        if (it->second.exists() && ! it->first.exists() && it->second.moveFileTo (it->first)) ++ok;
    left.reload();
    right.reload();
    message (tr ("Vrátené: ") + items (ok) + (ok < (int) batch.size() ? tr (" (niektoré sa nedali vrátiť)") : String()), ok < (int) batch.size());
}

// ---------------------------------------------------------------- dvojice priečinkov

void Commander::savePair()
{
    auto side = [] (CmdPanel& p, XmlElement& e, const String& pre)
    {
        if (p.isRemote() && p.session() != nullptr)
        {
            e.setAttribute (pre + "ftp", p.session()->info().name);
            e.setAttribute (pre + "dir", p.remoteDir());
        }
        else e.setAttribute (pre + "path", p.getFolder().getFullPathName());
    };
    if (left.isArchive() || right.isArchive()) { message (tr ("Archív sa do dvojice uložiť nedá."), true); return; }
    const String def = left.getFolder().getFileName() + String::fromUTF8 (" \xe2\x86\x94 ")
                     + (right.isRemote() && right.session() != nullptr ? right.session()->info().name : right.getFolder().getFileName());
    Component::SafePointer<Commander> sp (this);
    dialog (tr ("Uložiť dvojicu"), tr ("Názov dvojice:"), &def, { tr ("Uložiť"), tr ("Zrušiť") }, [sp, side] (int r, String name)
    {
        if (sp == nullptr || r != 1 || name.trim().isEmpty()) return;
        auto x = sp->settings.getXmlValue ("kcPairs");
        if (x == nullptr) x = std::make_unique<XmlElement> ("pairs");
        auto* e = x->createNewChildElement ("pair");
        e->setAttribute ("name", name.trim());
        side (sp->left, *e, "l");
        side (sp->right, *e, "r");
        sp->settings.setValue ("kcPairs", x.get());
        sp->message (tr ("Dvojica uložená: ") + name.trim());
    });
}

void Commander::openPair (int index)
{
    auto x = settings.getXmlValue ("kcPairs");
    if (x == nullptr) return;
    auto* e = x->getChildElement (index);
    if (e == nullptr) return;
    const auto conns = ftpstore::load (settings);
    bool waitFtp = false;
    for (auto [p, pre] : { std::pair<CmdPanel*, String> { &left, "l" }, std::pair<CmdPanel*, String> { &right, "r" } })
    {
        const String ftpName = e->getStringAttribute (pre + "ftp");
        if (ftpName.isNotEmpty())
        {
            auto it = std::find_if (conns.begin(), conns.end(), [&] (const FtpConn& c) { return c.name == ftpName; });
            if (it == conns.end()) { message (tr ("FTP pripojenie neexistuje: ") + ftpName, true); return; }
            connectFtpTo (*it, p, e->getStringAttribute (pre + "dir"));
            waitFtp = true;
        }
        else
        {
            const File f (e->getStringAttribute (pre + "path"));
            if (! f.isDirectory()) { message (tr ("Priečinok neexistuje: ") + f.getFullPathName(), true); return; }
            p->setFolder (f);
        }
    }
    if (waitFtp) pendingSync = true;   // porovnanie sa spustí po pripojení
    else syncDirs();
}

// ---------------------------------------------------------------- automatické nahrávanie

void Commander::toggleAutoUpload()
{
    if (autoUp != nullptr)
    {
        autoUp.reset();
        message (tr ("Automatické nahrávanie je vypnuté."));
        repaint();
        return;
    }
    CmdPanel* r = left.isRemote() ? &left : (right.isRemote() ? &right : nullptr);
    CmdPanel* l = r == &left ? &right : &left;
    if (r == nullptr || l->isVirtual()) { message (tr ("V jednom paneli otvor priečinok na disku a v druhom server."), true); return; }
    auto a = std::make_unique<AutoUp>();
    a->local = l->getFolder();
    a->remote = r->remoteDir();
    a->s = r->session();
    for (const auto& en : RangedDirectoryIterator (a->local, true, "*", File::findFilesAndDirectories | File::ignoreHiddenFiles))
    {
        const String rel = en.getFile().getRelativePathFrom (a->local).replaceCharacter ('\\', '/');
        if (en.isDirectory()) a->dirs.insert (rel); else a->known[rel] = en.getModificationTime();
    }
    autoUp = std::move (a);
    message (tr ("Automatické nahrávanie: každý uložený súbor z ") + autoUp->local.getFullPathName() + tr (" sa nahrá na server."));
    repaint();
}

void Commander::autoUploadScan()
{
    auto s = autoUp->s.lock();
    if (s == nullptr || ! autoUp->local.isDirectory()) { autoUp.reset(); message (tr ("Automatické nahrávanie skončilo (spojenie je zatvorené).")); repaint(); return; }
    std::vector<FtpJob::Item> its;
    std::vector<String> changed;
    StringArray newDirs;
    for (const auto& en : RangedDirectoryIterator (autoUp->local, true, "*", File::findFilesAndDirectories | File::ignoreHiddenFiles))
    {
        const String rel = en.getFile().getRelativePathFrom (autoUp->local).replaceCharacter ('\\', '/');
        bool underNew = false;
        for (auto& d : newDirs) if (rel.startsWith (d + "/")) { underNew = true; break; }
        if (en.isDirectory())
        {
            if (autoUp->dirs.count (rel) || underNew) { if (underNew) autoUp->dirs.insert (rel); continue; }
            autoUp->dirs.insert (rel);
            newDirs.add (rel);
            its.push_back ({ en.getFile(), FtpSession::join (autoUp->remote, rel), true, 0 });   // nový priečinok celý
            continue;
        }
        const auto t = en.getModificationTime();
        auto it = autoUp->known.find (rel);
        if (it != autoUp->known.end() && it->second == t) continue;
        autoUp->known[rel] = t;
        if (underNew) continue;
        // súbor sa ešte zapisuje? (zmena pred menej ako sekundou) – nahrá sa pri ďalšom kole
        if (Time::getCurrentTime() - t < RelativeTime::seconds (1.0)) { autoUp->known.erase (rel); continue; }
        its.push_back ({ en.getFile(), FtpSession::join (autoUp->remote, rel), false, en.getFileSize() });
        changed.push_back (rel);
    }
    if (its.empty()) return;
    const int n = (int) its.size();
    Component::SafePointer<Commander> sp (this);
    autoJob = true;   // automatické nahrávanie – bez okna priebehu uprostred
    startFtpJob (s, FtpJob::Kind::Upload, std::move (its), false, [sp, n, changed] (FtpJob& j)
    {
        if (sp == nullptr) return;
        if (j.error.isNotEmpty() && sp->autoUp != nullptr)
            for (auto& c : changed) sp->autoUp->known.erase (c);   // skúsi sa znova
        sp->left.reload();
        sp->right.reload();
        sp->message (j.error.isNotEmpty() ? tr ("Automatické nahrávanie: ") + j.error
                                          : tr ("Automaticky nahrané: ") + items (n) + " (" + Time::getCurrentTime().toString (false, true, false, true) + ")",
                     j.error.isNotEmpty());
    });
}
}

namespace kp
{
// ---------------------------------------------------------------- spoločné prekrytia

void Commander::closeOverlay()
{
    if (listWin == nullptr) return;
    listWin->exitModalState (0);
    auto* c = listWin.release();
    c->setVisible (false);
    MessageManager::callAsync ([c] { delete c; });
    focusActive();
}

void Commander::driveOverview()
{
    if (listWin != nullptr) return;
    Component::SafePointer<Commander> sp (this);
    auto w = std::make_unique<DriveWindow> ([sp] (const File& d) { return sp != nullptr && sp->left.isUsb (d); });
    w->onClose = [sp] { if (sp != nullptr) sp->closeOverlay(); };
    w->onPick = [sp] (const File& d) { if (sp == nullptr) return; sp->closeOverlay(); sp->act->setFolder (d); };
    w->getProperties().set ("kcW", w->preferredWidth());
    w->getProperties().set ("kcH", w->preferredHeight());
    listWin = std::move (w);
    addAndMakeVisible (*listWin);
    resized();
    listWin->enterModalState (true);
    listWin->grabKeyboardFocus();
}

void Commander::spaceMap()
{
    if (listWin != nullptr || act->isVirtual()) return;
    auto w = std::make_unique<SpaceWindow> (act->getFolder());
    Component::SafePointer<Commander> sp (this);
    w->onClose = [sp] { if (sp != nullptr) sp->closeOverlay(); };
    w->onOpen = [sp] (const File& d) { if (sp == nullptr) return; sp->closeOverlay(); sp->act->setFolder (d); };
    listWin = std::move (w);
    addAndMakeVisible (*listWin);
    resized();
    listWin->enterModalState (true);
    listWin->grabKeyboardFocus();
}

// ---------------------------------------------------------------- sieť

NetEngine& Commander::netEngine()
{
    if (netEng == nullptr)
    {
        netEng = std::make_unique<NetEngine> (settings);
        Component::SafePointer<Commander> sp (this);
        netEng->onChange = [sp]
        {
            if (sp == nullptr) return;
            for (auto* p : { &sp->left, &sp->right })
                if (p->isNet()) { p->fillNet(); p->repaint(); }
            if (sp->netDetail != nullptr) { sp->netDetail->setHost (sp->act->netHostIndex()); sp->netDetail->repaint(); }
            sp->repaint (0, sp->getHeight() - fbarH - msgH - sp->cmdH(), sp->getWidth(), sp->cmdH());
        };
    }
    return *netEng;
}

void Commander::openNet()
{
    act->setNet();
    act->grabKeyboardFocus();
}

bool Commander::shouldDropFilesWhenDraggedExternally (const DragAndDropTarget::SourceDetails& d, StringArray& files, bool& canMoveFiles)
{
    auto* p = dynamic_cast<CmdPanel*> (d.sourceComponent.get());
    if (p == nullptr || p->isVirtual()) return false;   // z FTP a archívu sa von ťahať nedá
    for (auto& e : p->selectedEntries())
        if (! e.up) files.add (e.file.getFullPathName());
    canMoveFiles = false;
    return ! files.isEmpty();
}

void Commander::showFile (const File& f)
{
    const auto dir = f.getParentDirectory();
    CmdPanel* p = act;
    for (auto* q : { &left, &right })
        if (! q->isVirtual() && q->getFolder() == dir) { p = q; break; }
    p->setFolder (dir, f);
    if (p != act) setActive (*p);
}

void Commander::showFolder (const File& dir, const File& select)
{
    if (! dir.isDirectory()) return;
    CmdPanel* p = act;
    for (auto* q : { &left, &right })
        if (! q->isVirtual() && q->getFolder() == dir) { p = q; break; }
    p->setFolder (dir, select);
    if (p != act) setActive (*p);
    p->grabKeyboardFocus();
}

void Commander::swapPanels()
{
    if (busy()) return;
    // stav panelu: disk, FTP, archív alebo sieť – vymení sa celý (aj s kartami a kurzorom)
    struct St
    {
        File folder, sel, arcFile;
        std::shared_ptr<FtpSession> s;
        String rdir, adir, netIp, selName;
        bool net = false;
        StringArray tabs;
        int cur = 0;
    };
    auto grab = [] (CmdPanel& p)
    {
        St st;
        st.folder = p.getFolder();
        st.tabs = p.getTabs(); st.cur = p.getCurTab();
        if (p.isRemote()) { st.s = p.session(); st.rdir = p.remoteDir(); }
        else if (p.isArchive()) { st.arcFile = p.archiveFile(); st.adir = p.archiveDir(); }
        else if (p.isNet()) { st.net = true; st.netIp = p.netHost(); }
        if (const auto* e = p.currentEntry(); e != nullptr && ! e->up) { st.sel = e->file; st.selName = e->name; }
        return st;
    };
    auto apply = [] (CmdPanel& p, const St& st)
    {
        p.setTabs (st.tabs, st.cur);
        if (st.s != nullptr) { p.setFolder (st.folder); p.setRemote (st.s, st.rdir, st.selName); }
        else if (st.arcFile != File()) { p.setFolder (st.folder); p.setArchive (st.arcFile, st.adir, st.selName); }
        else if (st.net) { p.setFolder (st.folder); p.setNet (st.netIp); }
        else p.setFolder (st.folder, st.sel);
    };
    const St a = grab (left), b = grab (right);
    apply (left, b);
    apply (right, a);
    // panel, z ktorého spojenie odišlo, si ho nemá pamätať (inak by v lište diskov ostalo FTP)
    if (a.s != nullptr && ! left.isRemote()) left.forgetSession (a.s);
    if (b.s != nullptr && ! right.isRemote()) right.forgetSession (b.s);
    setActive (act == &left ? right : left);   // kurzor ostane na tom istom obsahu
    updateNetDetail();
    saveState();
}

void Commander::toggleNet()
{
    if (act->isNet()) act->setFolder (act->getFolder());   // späť do priečinka, kde si bol
    else act->setNet();
    updateNetDetail();
    act->grabKeyboardFocus();
}

void Commander::updateNetDetail()
{
    if (onNetState) onNetState();
    const bool show = act->isNet() && ! isQuick();
    if (show && netDetail == nullptr)
    {
        netDetail = std::make_unique<NetDetail> (netEngine());
        netDetail->makeVideo = makeVideo;
        netDetail->playUrl = playUrl;
        netDetail->stopVideo = stopVideo;
        netDetail->videoAvailable = videoAvailable;
        Component::SafePointer<Commander> sp (this);
        netDetail->openFolder = [sp] (const File& f) { if (sp != nullptr) sp->act->setFolder (f); };
        netDetail->openFtp = [sp] (const String& ip)
        {
            if (sp == nullptr) return;
            FtpConn c;
            c.name = c.host = ip;
            c.user = "anonymous";
            sp->connectFtpTo (c, &sp->otherPanel(), {});
        };
        addChildComponent (*netDetail);
    }
    if (netDetail == nullptr) return;
    if (show)
    {
        otherPanel().setVisible (false);
        netDetail->setVisible (true);
        netDetail->setBounds (otherPanel().getBounds());
        netDetail->setHost (act->netHostIndex());
    }
    else if (netDetail->isVisible())
    {
        netDetail->stopCamera();
        netDetail->setVisible (false);
        if (! isQuick()) { left.setVisible (true); right.setVisible (true); }
    }
}

void Commander::renameNetHost()
{
    updateNetDetail();
    if (netDetail != nullptr && netDetail->getHost() >= 0) netDetail->renameHost();
}

void Commander::netRangeDialog()
{
    const String def = netEngine().range();
    Component::SafePointer<Commander> sp (this);
    dialog (tr ("Rozsah adries"), tr ("Napríklad 192.168.0.1-254 alebo viac rozsahov oddelených čiarkou"), &def,
            { tr ("Prehľadať"), tr ("Zrušiť") }, [sp] (int r, String t)
    {
        if (sp == nullptr || r != 1 || t.trim().isEmpty()) return;
        auto& e = sp->netEngine();
        e.stop();
        e.setRange (t);
        MessageManager::callAsync ([sp, t] { if (sp != nullptr) sp->netEngine().start (t); });
    });
}

void Commander::netMenu()
{
    updateNetDetail();
    const int hi = act->netHostIndex();
    auto& e = netEngine();
    PopupMenu m;
    if (hi >= 0 && hi < (int) e.hosts.size())
    {
        const auto& h = e.hosts[(size_t) hi];
        m.addSectionHeader (e.displayName (h).isNotEmpty() ? e.displayName (h) + "  (" + h.ipText + ")" : h.ipText);
        if (h.ports.contains (80)) m.addItem (1, tr ("Otvoriť web"));
        if (h.ports.contains (443)) m.addItem (2, tr ("Otvoriť web (HTTPS)"));
        if (h.ports.contains (8080)) m.addItem (3, tr ("Otvoriť web na porte 8080"));
        if (h.ports.contains (3389)) m.addItem (4, tr ("Vzdialená plocha"));
        if (h.ports.contains (21)) m.addItem (5, tr ("FTP v druhom paneli"));
        if (h.ports.contains (554)) m.addItem (6, tr ("Kopírovať adresu kamery (rtsp://…)"));
        if (h.ports.contains (445)) m.addItem (7, tr ("Otvoriť v Prieskumníkovi"));
        m.addItem (8, tr ("Kopírovať IP"));
        m.addItem (9, tr ("Kopírovať MAC"), h.mac.isNotEmpty());
        m.addItem (10, tr ("Pomenovať…") + "\tShift+F6");
        m.addSeparator();
    }
    m.addItem (20, tr ("Prehľadať znova") + "\tCtrl+R", ! e.isScanning());
    m.addItem (21, tr ("Zastaviť prehľadávanie"), e.isScanning());
    m.addItem (22, tr ("Zmeniť rozsah adries…"));
    Component::SafePointer<Commander> sp (this);
    m.showMenuAsync (PopupMenu::Options().withMousePosition(), [sp] (int r)
    {
        if (sp == nullptr || r == 0) return;
        if (r == 10) { sp->renameNetHost(); return; }
        if (r == 20) { sp->netEngine().start (sp->netEngine().range()); return; }
        if (r == 21) { sp->netEngine().stop(); return; }
        if (r == 22) { sp->netRangeDialog(); return; }
        if (sp->netDetail != nullptr) sp->netDetail->runAction (r);
    });
}
}

// ---------------------------------------------------------------- filter, kontrolné súčty, atribúty, terminál
namespace kp
{
void Commander::filterDialog()
{
    if (uiBusy() || act->isNet()) return;
    Component::SafePointer<CmdPanel> p (act);
    const String def = act->getFilter().isNotEmpty() ? act->getFilter() : String ("*.jpg;*.png");
    Component::SafePointer<Commander> sp (this);
    dialog (tr ("Filter v paneli"), tr ("Zobraziť len súbory podľa masky alebo textu, napríklad *.jpg;*.png alebo faktúra. Priečinky ostanú."),
            &def, { tr ("Použiť"), tr ("Zrušiť filter"), tr ("Zavrieť") }, [sp, p] (int r, String t)
    {
        if (sp == nullptr || p == nullptr) return;
        if (r == 1) { p->setFilter (t); sp->message (t.trim().isEmpty() ? tr ("Filter zrušený.") : tr ("Filter: ") + t.trim() + tr ("  (Ctrl+F10 ho zruší)")); }
        if (r == 2) { p->setFilter ({}); sp->message (tr ("Filter zrušený – zobrazené sú všetky súbory.")); }
    });
}

void Commander::checksums (bool sha)
{
    if (uiBusy() || act->isVirtual()) return;
    Array<File> files;
    for (auto& f : act->selection()) if (f.existsAsFile()) files.add (f);
    if (files.isEmpty()) { message (tr ("Označ súbory (priečinky sa nepočítajú)."), true); return; }
    const File dir = act->getFolder();
    Component::SafePointer<Commander> sp (this);
    startTask (sha ? tr ("Počítam SHA256") : tr ("Počítam MD5"), [files, sha] (TaskJob& j)
    {
        for (int i = 0; i < files.size() && ! j.isCancelled(); ++i)
        {
            const auto& f = files.getReference (i);
            const String h = sha ? SHA256 (f).toHexString() : MD5 (f).toHexString();
            j.lines.push_back (h + "  " + f.getFileName());
            j.progress = (double) (i + 1) / files.size();
        }
    }, [sp, files, sha, dir] (TaskJob& j)
    {
        if (sp == nullptr || j.isCancelled()) return;
        StringArray lines;
        for (auto& l : j.lines) lines.add (l);
        const String ext = sha ? ".sha256" : ".md5";
        const File out = files.size() == 1 ? dir.getChildFile (files[0].getFileName() + ext)
                                           : dir.getChildFile ((dir.getFileName().isNotEmpty() ? dir.getFileName() : String ("subory")) + ext);
        sp->showList ((sha ? String ("SHA256") : String ("MD5")) + " – " + String (files.size()) + tr (" súborov"), lines,
                      tr ("Uložiť do ") + out.getFileName(), [sp, lines, out]
        {
            if (sp == nullptr) return;
            if (out.replaceWithText (lines.joinIntoString ("\n") + "\n", false, false, "\n"))
            {
                sp->left.reload(); sp->right.reload();
                sp->act->selectFile (out);
                sp->message (tr ("Uložené: ") + out.getFileName() + tr ("  (overíš ho v ponuke na pravé tlačidlo)"));
            }
            else sp->message (tr ("Súbor sa nedá uložiť: ") + out.getFullPathName(), true);
        }, nullptr);
    });
}

void Commander::verifyChecksums()
{
    if (uiBusy() || act->isVirtual()) return;
    const File list = act->currentFile();
    const auto ext = list.getFileExtension().toLowerCase();
    if (ext != ".sha256" && ext != ".md5" && ext != ".sha256sum" && ext != ".md5sum") { message (tr ("Daj kurzor na súbor .sha256 alebo .md5."), true); return; }
    StringArray rows;
    rows.addLines (list.loadFileAsString());
    const File dir = list.getParentDirectory();
    Component::SafePointer<Commander> sp (this);
    startTask (tr ("Overujem kontrolné súčty"), [rows, dir] (TaskJob& j)
    {
        int ok = 0, bad = 0, missing = 0;
        for (int i = 0; i < rows.size() && ! j.isCancelled(); ++i)
        {
            const auto row = rows[i].trim();
            if (row.isEmpty() || row.startsWithChar ('#')) continue;
            const String hash = row.upToFirstOccurrenceOf (" ", false, false).trim().toLowerCase();
            const String name = row.fromFirstOccurrenceOf (" ", false, false).trim().trimCharactersAtStart ("*").trim();
            if ((hash.length() != 32 && hash.length() != 64) || name.isEmpty()) continue;
            const File f = dir.getChildFile (name);
            if (! f.existsAsFile()) { j.lines.push_back (tr ("CHÝBA   ") + name); ++missing; continue; }
            const String h = hash.length() == 64 ? SHA256 (f).toHexString() : MD5 (f).toHexString();
            if (h.equalsIgnoreCase (hash)) { j.lines.push_back (tr ("OK      ") + name); ++ok; }
            else { j.lines.push_back (tr ("CHYBA   ") + name); ++bad; }
            j.progress = (double) (i + 1) / rows.size();
        }
        j.result = String (ok) + "|" + String (bad) + "|" + String (missing);
    }, [sp, list] (TaskJob& j)
    {
        if (sp == nullptr || j.isCancelled()) return;
        const auto n = StringArray::fromTokens (j.result.toString(), "|", "");
        StringArray lines;
        for (auto& l : j.lines) lines.add (l);
        const String title = tr ("Overenie ") + list.getFileName() + ": " + n[0] + tr (" v poriadku")
                           + (n[1].getIntValue() > 0 ? ", " + n[1] + tr (" poškodených") : String())
                           + (n[2].getIntValue() > 0 ? ", " + n[2] + tr (" chýba") : String());
        sp->showList (title, lines, {}, nullptr, nullptr);
    });
}

void Commander::attributesDialog()
{
    if (uiBusy() || act->isVirtual()) return;
    Array<File> files;
    for (auto& f : act->selection()) if (f.exists()) files.add (f);
    if (files.isEmpty()) return;
    // spoločný stav: 0 nie, 1 áno, 2 rôzne
    const int bits[] = { 1, 2, 4, 32 };
    int state[4];
    for (int b = 0; b < 4; ++b)
    {
        int on = 0;
        for (auto& f : files) if ((winshell::getAttributes (f) & bits[b]) != 0) ++on;
        state[b] = on == 0 ? 0 : (on == files.size() ? 1 : 2);
    }
    const String dateText = files.size() == 1 ? files[0].getLastModificationTime().formatted ("%d.%m.%Y %H:%M") : String();
    const String what = files.size() == 1 ? files[0].getFileName().quoted() : items (files.size());
    std::array<int, 4> st { state[0], state[1], state[2], state[3] };
    Component::SafePointer<Commander> sp (this);
    Component::SafePointer<CmdPanel> p (act);
    dialog (tr ("Atribúty a dátum"), what, nullptr, { tr ("Použiť"), tr ("Zrušiť") }, nullptr,
            [st, dateText] (AlertWindow& w)
    {
        const char* names[] = { "Len na čítanie", "Skrytý", "Systémový", "Archív" };
        for (int b = 0; b < 4; ++b)
        {
            w.addComboBox ("a" + String (b), { tr ("nemeniť"), tr ("áno"), tr ("nie") }, tr (names[b]));
            if (auto* c = w.getComboBoxComponent ("a" + String (b))) c->setSelectedItemIndex (st[(size_t) b] == 2 ? 0 : (st[(size_t) b] == 1 ? 1 : 2));
        }
        w.addTextEditor ("date", dateText, tr ("Dátum zmeny (dd.mm.rrrr hh:mm, prázdne = nemeniť, „teraz“)"));
    },
            [sp, p, files] (int r, AlertWindow& w)
    {
        if (sp == nullptr || r != 1) return;
        int set[4];
        for (int b = 0; b < 4; ++b) { auto* c = w.getComboBoxComponent ("a" + String (b)); set[b] = c != nullptr ? c->getSelectedItemIndex() : 0; }
        const String dt = w.getTextEditor ("date") != nullptr ? w.getTextEditor ("date")->getText().trim() : String();
        Time when;
        bool setDate = false;
        if (dt.equalsIgnoreCase (tr ("teraz")) || dt.equalsIgnoreCase ("teraz") || dt.equalsIgnoreCase ("now")) { when = Time::getCurrentTime(); setDate = true; }
        else if (dt.isNotEmpty())
        {
            const auto parts = StringArray::fromTokens (dt, ". :", "");
            if (parts.size() >= 3)
            {
                const int d = parts[0].getIntValue(), mo = parts[1].getIntValue(), y = parts[2].getIntValue();
                const int h = parts.size() > 3 ? parts[3].getIntValue() : 12, mi = parts.size() > 4 ? parts[4].getIntValue() : 0;
                if (d >= 1 && d <= 31 && mo >= 1 && mo <= 12 && y > 1970) { when = Time (y, mo - 1, d, h, mi, 0, 0, true); setDate = true; }
            }
            if (! setDate) { sp->message (tr ("Dátum nerozumiem – napíš ho ako 24.12.2025 18:30."), true); return; }
        }
        const int bits[] = { 1, 2, 4, 32 };
        int changed = 0, failed = 0;
        for (auto& f : files)
        {
            int a = winshell::getAttributes (f);
            if (a < 0) { ++failed; continue; }
            const int before = a;
            for (int b = 0; b < 4; ++b)
            {
                if (set[b] == 1) a |= bits[b];
                if (set[b] == 2) a &= ~bits[b];
            }
            bool ok = true;
            const bool ro = (before & 1) != 0;
            if (setDate)
            {
                if (ro) winshell::setAttributes (f, before & ~1);   // len na čítanie by zmenu dátumu zablokoval
                ok = f.setLastModificationTime (when);
                if (ro) winshell::setAttributes (f, before);
            }
            if (a != before) ok = winshell::setAttributes (f, a) && ok;
            if (ok) ++changed; else ++failed;
        }
        if (p != nullptr) p->reload();
        sp->message (failed > 0 ? tr ("Zmenené: ") + String (changed) + tr (", nepodarilo sa: ") + String (failed) : tr ("Zmenené: ") + String (changed), failed > 0);
    });
}

void Commander::openTerminal (bool powershell, bool admin)
{
    const File dir = act->isVirtual() || ! act->getFolder().isDirectory() ? File::getSpecialLocation (File::userHomeDirectory) : act->getFolder();
    winshell::terminal (dir, powershell, admin);
}
}
