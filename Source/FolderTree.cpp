#include "FolderTree.h"
#include "Popup.h"
#include "ShellIcons.h"

namespace kp
{
static bool isWithin (const File& parent, const File& f)
{
    return f == parent || f.isAChildOf (parent);
}

class FolderItem : public TreeViewItem
{
public:
    FolderItem (FolderTree& o, const File& f, const String& label = {}, bool special = false, bool favourite = false)
        : owner (o), file (f), name (label.isNotEmpty() ? label : f.getFileName()), isSpecial (special), isFavourite (favourite)
    {
        if (name.isEmpty()) name = f.getFullPathName(); // disk, napr. "C:\"
    }

    const File& getFile() const { return file; }

    bool mightContainSubItems() override { return ! loaded || getNumSubItems() > 0; }
    String getUniqueName() const override { return (isSpecial ? "*" : "") + file.getFullPathName(); }
    int getItemHeight() const override { return roundToInt (owner.fontSize + 8.5f); }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (isNowOpen) load();
    }

    void load (bool force = false)
    {
        if (loaded && ! force) return;
        loaded = true;
        clearSubItems();
        auto dirs = file.findChildFiles (File::findDirectories | File::ignoreHiddenFiles, false);
        std::sort (dirs.begin(), dirs.end(), [] (const File& a, const File& b)
                   { return a.getFileName().compareNatural (b.getFileName()) < 0; });
        for (auto& d : dirs)
            addSubItem (new FolderItem (owner, d));
        treeHasChanged();
    }

    bool isLoaded() const { return loaded; }

    void itemClicked (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) owner.showItemMenu (file);
    }

    void itemSelectionChanged (bool isNowSelected) override
    {
        if (isNowSelected) owner.itemSelected (file);
    }

    void paintItem (Graphics& g, int w, int h) override
    {
        if (isSelected())
        {
            g.setColour (col::accent);
            g.fillRoundedRectangle (Rectangle<float> (0, 1, (float) w, (float) h - 2), radius);
        }
        // malý symbol priečinka / disku (rastie s písmom)
        const float k = owner.fontSize / 13.5f;
        const int tx = roundToInt (25.0f * k);
        auto icon = Rectangle<float> (4, (float) h * 0.5f - 6.0f * k, 15.0f * k, 12.0f * k);
        if (isFavourite)
        {
            g.setColour (col::gold);
            g.setFont (FontOptions (owner.fontSize + 0.5f));
            g.drawText (tr ("★"), icon.toNearestInt().expanded (2), Justification::centred, false);
            g.setColour (isSelected() ? col::selText : col::text);
            g.setFont (FontOptions (owner.fontSize));
            g.drawText (name, tx, 0, w - tx - 2, h, Justification::centredLeft, true);
            return;
        }
        const bool isDrive = getParentItem() != nullptr && getParentItem()->getParentItem() == nullptr && ! isSpecial;
        if (const auto si = shellicons::enabled ? shellicons::get (isDrive ? file : File(), name, true) : Image(); si.isValid())
        {
            // ikony z Windows ako v zozname: zlte priecinky, disky so svojou ikonou
            const float s = 16.0f * k;
            g.drawImage (si, Rectangle<float> (3.0f, (float) h * 0.5f - s * 0.5f, s, s), RectanglePlacement::centred);
            g.setColour (isSelected() ? col::selText : col::text);
            g.setFont (FontOptions (owner.fontSize));
            g.drawText (name, tx, 0, w - tx - 2, h, Justification::centredLeft, true);
            return;
        }
        g.setColour (isDrive ? (col::light ? Colour (0xff8a939f) : Colour (0xffa9b2be))   // disk bledosivy
                             : kindColour (Kind::Folder));                                    // vsetky priecinky jednou farbou
        if (getParentItem() != nullptr && getParentItem()->getParentItem() == nullptr && ! isSpecial)
            g.fillRoundedRectangle (icon.reduced (0, 2), 2.0f);     // disk
        else
        {
            g.fillRoundedRectangle (icon.withTrimmedTop (2), 2.0f);
            g.fillRoundedRectangle (icon.withWidth (7.0f * k).withHeight (4.0f * k), 1.5f);
        }
        g.setColour (isSelected() ? col::selText : col::text);
        g.setFont (FontOptions (owner.fontSize));
        g.drawText (name, tx, 0, w - tx - 2, h, Justification::centredLeft, true);
    }

private:
    FolderTree& owner;
    File file;
    String name;
    bool isSpecial = false, isFavourite = false;
    bool loaded = false;
};

namespace
{
    class RootItem : public TreeViewItem
    {
    public:
        bool mightContainSubItems() override { return true; }
        String getUniqueName() const override { return "root"; }
    };
}

FolderTree::FolderTree()
{
    root = std::make_unique<RootItem>();
    tree.setRootItem (root.get());
    tree.setRootItemVisible (false);
    tree.setDefaultOpenness (false);
    tree.setIndentSize (14);
    tree.setColour (TreeView::backgroundColourId, col::panel);
    tree.setColour (TreeView::linesColourId, col::line);
    addAndMakeVisible (tree);
    tree.addMouseListener (this, true);   // Ctrl + koliesko nad stromom = veľkosť písma
    tree.addKeyListener (this);

    rebuildRoot();
}

void FolderTree::setFontSize (float f)
{
    fontSize = jlimit (10.0f, 30.0f, f);
    tree.setIndentSize (roundToInt (14.0f * fontSize / 13.5f));
    if (root != nullptr) root->treeHasChanged();
    tree.repaint();
}

void FolderTree::zoom (int dir)
{
    setFontSize (dir == 0 ? 13.5f : fontSize + (float) dir);
    if (onFontSizeChanged) onFontSizeChanged (fontSize);
    Component::SafePointer<FolderTree> sp (this);
    MessageManager::callAsync ([sp]
    {
        if (sp == nullptr) return;
        if (auto* it = sp->tree.getSelectedItem (0)) sp->tree.scrollToKeepItemVisible (it);   // vybraný priečinok ostane na očiach
    });
}

void FolderTree::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (e.mods.isCtrlDown() && w.deltaY != 0) zoom (w.deltaY > 0 ? 1 : -1);
}

bool FolderTree::keyPressed (const KeyPress& key, Component*)
{
    if (! key.getModifiers().isCtrlDown() || key.getModifiers().isAltDown()) return false;
    const int k = key.getKeyCode();
    if (k == '+' || k == '=' || k == KeyPress::numberPadAdd) { zoom (1); return true; }
    if (k == '-' || k == '_' || k == KeyPress::numberPadSubtract) { zoom (-1); return true; }
    if (k == '0' || k == KeyPress::numberPad0) { zoom (0); return true; }
    return false;
}

void FolderTree::rebuildRoot()
{
    root->clearSubItems();
    for (auto& f : favorites)
        if (f.isDirectory())
            root->addSubItem (new FolderItem (*this, f, f.getFileName().isNotEmpty() ? f.getFileName() : f.getFullPathName(), true, true));

    struct Fav { File::SpecialLocationType t; const char* label; };
    const Fav favs[] = {
        { File::userDesktopDirectory,   "Plocha" },
        { File::userDocumentsDirectory, "Dokumenty" },
        { File::userPicturesDirectory,  "Obrázky" },
        { File::userMusicDirectory,     "Hudba" },
        { File::userMoviesDirectory,    "Videá" },
    };
    for (auto& f : favs)
    {
        auto dir = File::getSpecialLocation (f.t);
        if (dir.isDirectory())
            root->addSubItem (new FolderItem (*this, dir, tr (f.label), true));
    }
    auto dl = File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads");
    if (dl.isDirectory())
        root->addSubItem (new FolderItem (*this, dl, tr ("Stiahnuté"), true));

    Array<File> roots;
    File::findFileSystemRoots (roots);
    for (auto& r : roots)
        root->addSubItem (new FolderItem (*this, r));

    root->setOpen (true);
}

void FolderTree::setFavorites (const Array<File>& favs)
{
    favorites = favs;
    rebuildRoot();
}

// meno noveho / premenovaneho priecinka
static void askName (const String& title, const String& initial, std::function<void (const String&)> done)
{
    auto* w = new AlertWindow (title, String(), MessageBoxIconType::NoIcon);
    w->addTextEditor ("n", initial);
    w->addButton (tr ("OK"), 1, KeyPress (KeyPress::returnKey));
    w->addButton (tr ("Zrušiť"), 0, KeyPress (KeyPress::escapeKey));
    kcLayoutAlert (*w, 340, false);
    w->enterModalState (true, ModalCallbackFunction::create ([w, done] (int r)
    {
        const auto n = File::createLegalFileName (w->getTextEditorContents ("n").trim());
        if (r == 1 && n.isNotEmpty()) done (n);
    }), true);
    kcFocusAlert (*w);
}

void FolderTree::showItemMenu (const File& f)
{
    PopupMenu m;
    const bool fav = favorites.contains (f);
    m.addItem (1, fav ? tr ("Odobrať z obľúbených") : tr ("Pridať do obľúbených ★"));
    if (fav && favorites.indexOf (f) > 0) m.addItem (2, tr ("Posunúť vyššie"));
    m.addItem (3, tr ("Ukázať v Prieskumníkovi"));
    m.addItem (4, tr ("Kopírovať cestu"));
    if (onOpenInCommander) m.addItem (8, tr ("Otvoriť v Commanderi") + "\tF3");
    m.addSeparator();
    m.addItem (5, tr ("Nový priečinok…"));
    const bool root = f.getParentDirectory() == f;
    m.addItem (6, tr ("Premenovať…"), ! root);
    m.addItem (7, tr ("Do koša"), ! root);
    Component::SafePointer<FolderTree> sp (this);
    m.showMenuAsync (PopupMenu::Options(), [sp, f, fav] (int r)
    {
        if (sp == nullptr) return;
        if (r == 1)
        {
            if (fav) sp->favorites.removeFirstMatchingValue (f);
            else sp->favorites.add (f);
        }
        else if (r == 2)
        {
            const int i = sp->favorites.indexOf (f);
            if (i > 0) sp->favorites.swap (i, i - 1);
        }
        else if (r == 3) { f.revealToUser(); return; }
        else if (r == 8) { if (sp->onOpenInCommander) sp->onOpenInCommander (f); return; }
        else if (r == 4) { SystemClipboard::copyTextToClipboard (f.getFullPathName()); return; }
        else if (r == 5)
        {
            askName (tr ("Nový priečinok"), tr ("Nový priečinok"), [sp, f] (const String& n)
            {
                auto d = f.getChildFile (n);
                for (int i = 2; d.exists(); ++i) d = f.getChildFile (n + " " + String (i));
                if (d.createDirectory() && sp != nullptr) { sp->refreshFolder (f); if (sp->onFolderSelected) sp->onFolderSelected (d); sp->reveal (d); }
            });
            return;
        }
        else if (r == 6)
        {
            askName (tr ("Premenovať priečinok"), f.getFileName(), [sp, f] (const String& n)
            {
                const auto d = f.getSiblingFile (n);
                if (d != f && ! d.exists() && f.moveFileTo (d) && sp != nullptr)
                {
                    if (sp->favorites.contains (f)) { sp->favorites.set (sp->favorites.indexOf (f), d); if (sp->onFavoritesChanged) sp->onFavoritesChanged (sp->favorites); }
                    sp->refreshFolder (f.getParentDirectory()); if (sp->onFolderSelected) sp->onFolderSelected (d); sp->reveal (d);
                }
            });
            return;
        }
        else if (r == 7)
        {
            const auto parent = f.getParentDirectory();
            if (f.moveToTrash() && sp != nullptr) { sp->favorites.removeFirstMatchingValue (f); sp->refreshFolder (parent); if (sp->onFolderSelected) sp->onFolderSelected (parent); sp->reveal (parent); }
            return;
        }
        else return;
        // prestavať až po zavretí ponuky (položka stromu sa maže)
        MessageManager::callAsync ([sp]
        {
            if (sp == nullptr) return;
            sp->rebuildRoot();
            if (sp->onFavoritesChanged) sp->onFavoritesChanged (sp->favorites);
        });
    });
}

FolderTree::~FolderTree()
{
    tree.removeMouseListener (this);
    tree.removeKeyListener (this);
    tree.setRootItem (nullptr);
}

void FolderTree::resized() { tree.setBounds (getLocalBounds().withTrimmedLeft (10).withTrimmedTop (6)); }
void FolderTree::paint (Graphics& g) { g.fillAll (col::panel); }

void FolderTree::itemSelected (const File& f)
{
    if (! suppress && onFolderSelected) onFolderSelected (f);
}

void FolderTree::reveal (const File& folder)
{
    // najdlhšia zhoda medzi koreňovými položkami (napr. Obrázky pred C:\)
    FolderItem* best = nullptr;
    for (int i = 0; i < root->getNumSubItems(); ++i)
        if (auto* it = dynamic_cast<FolderItem*> (root->getSubItem (i)))
            if (isWithin (it->getFile(), folder))
                if (best == nullptr || it->getFile().getFullPathName().length() > best->getFile().getFullPathName().length())
                    best = it;
    if (best == nullptr) return;

    FolderItem* cur = best;
    while (cur->getFile() != folder)
    {
        cur->setOpen (true);
        cur->load();
        FolderItem* next = nullptr;
        for (int i = 0; i < cur->getNumSubItems(); ++i)
            if (auto* it = dynamic_cast<FolderItem*> (cur->getSubItem (i)))
                if (isWithin (it->getFile(), folder)) { next = it; break; }
        if (next == nullptr) break;
        cur = next;
    }

    const ScopedValueSetter<bool> svs (suppress, true);
    cur->setSelected (true, true);
    tree.scrollToKeepItemVisible (cur);
}

FolderItem* FolderTree::findLoaded (const File& folder)
{
    std::function<FolderItem* (TreeViewItem*)> walk = [&] (TreeViewItem* parent) -> FolderItem*
    {
        for (int i = 0; i < parent->getNumSubItems(); ++i)
            if (auto* it = dynamic_cast<FolderItem*> (parent->getSubItem (i)))
            {
                if (it->getFile() == folder) return it;
                if (it->isLoaded() && isWithin (it->getFile(), folder))
                    if (auto* r = walk (it)) return r;
            }
        return nullptr;
    };
    return walk (root.get());
}

File FolderTree::folderAt (Point<int> p) const
{
    const auto tp = tree.getLocalPoint (this, p);
    if (auto* it = dynamic_cast<FolderItem*> (tree.getItemAt (tp.y)))
        return it->getFile();
    return {};
}

void FolderTree::refreshFolder (const File& folder)
{
    if (auto* it = findLoaded (folder))
        if (it->isLoaded())
        {
            const ScopedValueSetter<bool> svs (suppress, true);
            it->load (true);
        }
}
}
