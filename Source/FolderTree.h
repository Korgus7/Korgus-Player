#pragma once
#include "Common.h"

namespace kp
{
class FolderItem;

// Strom priečinkov vľavo: obľúbené priečinky a disky. Podpriečinky sa načítajú až pri otvorení.
class FolderTree : public Component, private KeyListener
{
public:
    FolderTree();
    ~FolderTree() override;

    // Otvorí strom až k priečinku a označí ho (bez spätného volania onFolderSelected)
    void reveal (const File& folder);

    // Znova načíta podpriečinky daného priečinka (ak je v strome načítaný)
    void refreshFolder (const File& folder);
    File folderAt (Point<int> pInTree) const;   // priečinok pod bodom (pri ťahaní súborov)

    std::function<void (const File&)> onFolderSelected;
    std::function<void (const File&)> onOpenInCommander;

    // obľúbené priečinky (hore v strome)
    void setFavorites (const Array<File>& favs);
    const Array<File>& getFavorites() const { return favorites; }
    std::function<void (const Array<File>&)> onFavoritesChanged;
    void showItemMenu (const File& f);

    void resized() override;
    void paint (Graphics& g) override;

    // veľkosť písma (Ctrl + koliesko, Ctrl +/−, Ctrl 0)
    float getFontSize() const { return fontSize; }
    void setFontSize (float f);
    void zoom (int dir);
    std::function<void (float)> onFontSizeChanged;
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override;

private:
    friend class FolderItem;
    void itemSelected (const File& f);
    FolderItem* findLoaded (const File& folder);

    TreeView tree;
    std::unique_ptr<TreeViewItem> root;
    bool suppress = false;
    float fontSize = 13.5f;
    bool keyPressed (const KeyPress& key, Component*) override;
    Array<File> favorites;
    void rebuildRoot();
};
}
