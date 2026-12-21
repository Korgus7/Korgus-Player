#include "FileGrid.h"
#include <map>
#include "PhotoInfo.h"
#include "ShellIcons.h"

namespace kp
{
static String timeText (double s)
{
    if (s < 10.0) return String (s, 2) + " s";
    const int t = (int) s;
    return String (t / 60) + ":" + String (t % 60).paddedLeft ('0', 2);
}

FileGrid::FileGrid (ThumbCache& c, AudioInfoCache& a) : thumbs (c), audio (a)
{
    setWantsKeyboardFocus (true);
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (10);
    viewport.setWantsKeyboardFocus (false);
    addAndMakeVisible (viewport);
    addChildComponent (header);
}

void FileGrid::paint (Graphics& g) { g.fillAll (col::bg); }

void FileGrid::resized()
{
    auto r = getLocalBounds();
    header.setVisible (mode == Mode::List);
    if (mode == Mode::List) header.setBounds (r.removeFromTop (headerH));
    viewport.setBounds (r);
    updateSize();
}

void FileGrid::setMode (Mode m)
{
    if (m == mode) return;
    mode = m;
    resized();
    ensureVisible (selected);
    content.repaint();
    header.repaint();
    if (onModeChanged) onModeChanged();
}

void FileGrid::setThumbWidth (int px)
{
    const int w = jlimit (minThumbW, maxThumbW, px);
    if (w == cellW && cellH == cellW + nameHeight() - 10) return;
    cellW = w;
    cellH = cellW + nameHeight() - 10;
    updateSize();
    ensureVisible (selected);
    content.repaint();
}

void FileGrid::setRowHeight (int px)
{
    const int h = jlimit (minRowH, maxRowH, px);
    if (h == rowH) return;
    rowH = h;
    updateSize();
    ensureVisible (selected);
    content.repaint();
}

void FileGrid::setColumns (int mask)
{
    colsShown = mask & (ColWave | ColLength | ColFormat | ColSize | ColDate);
    content.repaint();
    header.repaint();
}

void FileGrid::Content::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    // Ctrl + koliesko = väčšie / menšie náhľady (v zozname riadky)
    if (! e.mods.isCtrlDown()) { Component::mouseWheelMove (e, w); return; }
    const float d = w.deltaY != 0.0f ? w.deltaY : w.deltaX;
    if (d == 0.0f) return;
    const int dir = d > 0 ? 1 : -1;
    if (owner.mode == Mode::Grid) owner.setThumbWidth (owner.cellW + dir * 8);
    else owner.setRowHeight (owner.rowH + dir * 2);
    if (owner.onSizeChanged) owner.onSizeChanged();
}

// ---------------------------------------------------------------- rozloženie

int FileGrid::columns() const
{
    if (mode == Mode::List) return 1;
    const int w = viewport.getMaximumVisibleWidth() - gap;
    return jmax (1, w / (cellW + gap));
}

void FileGrid::updateSize()
{
    const int cols = columns();
    const int rows = ((int) entries.size() + cols - 1) / cols;
    const int h = mode == Mode::Grid ? rows * (cellH + gap) + gap : rows * rowH;
    content.setSize (viewport.getMaximumVisibleWidth(), jmax (viewport.getMaximumVisibleHeight(), h));
}

Rectangle<int> FileGrid::cellBounds (int index) const
{
    if (mode == Mode::List)
        return { 0, index * rowH, content.getWidth(), rowH };
    const int cols = columns();
    const int used = cols * (cellW + gap) - gap;
    const int x0 = jmax (gap, (content.getWidth() - used) / 2);
    return { x0 + (index % cols) * (cellW + gap), gap + (index / cols) * (cellH + gap), cellW, cellH };
}

File FileGrid::fileAt (Point<int> pInGrid) const
{
    const int i = indexAt (content.getLocalPoint (this, pInGrid));
    return isPositiveAndBelow (i, (int) entries.size()) ? entries[(size_t) i].file : File();
}

int FileGrid::indexAt (Point<int> p) const
{
    if (entries.empty()) return -1;
    if (mode == Mode::List)
    {
        const int i = p.y / rowH;
        return isPositiveAndBelow (i, (int) entries.size()) ? i : -1;
    }
    const int cols = columns();
    const int row = (p.y - gap) / (cellH + gap);
    const int used = cols * (cellW + gap) - gap;
    const int x0 = jmax (gap, (content.getWidth() - used) / 2);
    const int c = (p.x - x0) / (cellW + gap);
    if (p.x < x0 || c >= cols || row < 0) return -1;
    const int i = row * cols + c;
    return isPositiveAndBelow (i, (int) entries.size()) && cellBounds (i).contains (p) ? i : -1;
}

FileGrid::Columns FileGrid::listColumns (Rectangle<int> row) const
{
    Columns c;
    auto r = row.reduced (8, 0);
    const bool roomy = r.getWidth() > 760, medium = r.getWidth() > 560;
    auto w = [this] (int i, int def) { return colW[i] > 0 ? colW[i] : def; };
    if (roomy && (colsShown & ColDate)) c.date = r.removeFromRight (w (4, 124));
    if (colsShown & ColSize) c.size = r.removeFromRight (w (3, 74));
    if (medium && (colsShown & ColFormat)) c.format = r.removeFromRight (w (2, roomy ? 230 : 170));
    if (colsShown & ColLength) c.length = r.removeFromRight (w (1, 62));
    if (colsShown & ColWave) c.wave = r.removeFromRight (jmin (jmax (0, r.getWidth() - 80), w (0, jlimit (60, 160, r.getWidth() / 3))));
    r.removeFromRight (8);
    c.name = r;
    return c;
}

String FileGrid::getColumnWidths() const
{
    StringArray a;
    for (int v : colW) a.add (String (v));
    return a.joinIntoString (",");
}

void FileGrid::setColumnWidths (const String& str)
{
    const auto a = StringArray::fromTokens (str, ",", "");
    for (int i = 0; i < 5; ++i) colW[i] = i < a.size() ? jlimit (-1, 600, a[i].getIntValue()) : -1;
    for (auto& v : colW) if (v == 0) v = -1;
    content.repaint();
    header.repaint();
}

// ---------------------------------------------------------------- obsah priečinka

void FileGrid::setFolder (const File& f, const File& toSelect)
{
    if (f != folder)
    {
        thumbs.cancelPending();
        audio.cancelPending();
    }
    const bool sameFolder = f == folder;
    folder = f;
    entries.clear();

    for (const auto& de : RangedDirectoryIterator (folder, false, "*", File::findFilesAndDirectories | File::ignoreHiddenFiles))
    {
        const auto& file = de.getFile();
        Entry e;
        e.file = file;
        e.kind = de.isDirectory() ? Kind::Folder : kindOf (file);
        e.name = file.getFileName();
        e.size = de.isDirectory() ? 0 : de.getFileSize();
        e.modified = de.getModificationTime();
        entries.push_back (std::move (e));
    }
    pairLivePhotos();
    if (! sameFolder) filterText = {};
    listMode = false;
    finishEntries (sameFolder, toSelect);
}

void FileGrid::showList (const File& base, const Array<File>& files, const String& title, bool keepOrder)
{
    thumbs.cancelPending();
    audio.cancelPending();
    folder = base;
    listMode = true;
    listKeepOrder = keepOrder;
    fixedList = files;
    listTitle = title;
    entries.clear();
    for (auto& file : files)
    {
        if (! file.exists()) continue;
        Entry e;
        e.file = file;
        e.kind = file.isDirectory() ? Kind::Folder : kindOf (file);
        e.name = file.isAChildOf (base) ? file.getRelativePathFrom (base) : file.getFileName();
        e.size = file.isDirectory() ? 0 : file.getSize();
        e.modified = file.getLastModificationTime();
        entries.push_back (std::move (e));
    }
    filterText = {};
    finishEntries (false, {});
}

void FileGrid::finishEntries (bool sameFolder, const File& toSelect)
{
    allEntries = entries;
    entries.clear();
    for (auto& e : allEntries) if (passes (e)) entries.push_back (e);
    if (! (listMode && listKeepOrder)) sortEntries();
    if (sortBy == SortBy::Taken) loadTakenDates();
    marked.assign (entries.size(), 0);
    anchor = -1;

    // režim: ručne zvolený pre tento priečinok, inak podľa obsahu (zvuky = zoznam, obrázky a videá = mriežka)
    if (const auto um = userModes.find (folder.getFullPathName().toLowerCase()); ! sameFolder && um != userModes.end())
        setMode (um->second == 1 ? Mode::List : Mode::Grid);
    else if (! sameFolder)
    {
        int files = 0, sounds = 0, visuals = 0;
        for (auto& e : entries)
        {
            if (e.kind == Kind::Folder) continue;
            ++files;
            if (e.kind == Kind::Audio || e.kind == Kind::Midi) ++sounds;
            if (e.kind == Kind::Image || e.kind == Kind::Svg || e.kind == Kind::Video) ++visuals;
        }
        if (files > 0)
        {
            if (sounds * 2 > files) setMode (Mode::List);
            else if (visuals * 2 > files) setMode (Mode::Grid);
        }
    }

    selected = -1;
    updateSize();
    viewport.setViewPosition (0, 0);

    int idx = 0;
    if (toSelect != File())
        for (int i = 0; i < (int) entries.size(); ++i)
            if (entries[(size_t) i].file == toSelect) { idx = i; break; }

    if (! entries.empty()) selectIndex (idx);
    else if (onSelectionChanged) onSelectionChanged ({});
    content.repaint();
}

String FileGrid::fold (const String& s)
{
    // bez diakritiky a veľkosti písmen
    static const char* from = "áäčďéěíĺľňóôöŕřšťúůüýžÁÄČĎÉĚÍĹĽŇÓÔÖŔŘŠŤÚŮÜÝŽ";
    static const char* to   = "aacdeeillnooorrstuuuyzaacdeeillnooorrstuuuyz";
    const auto src = tr (from);
    String out;
    for (auto c : s.toLowerCase())
    {
        const int i = src.indexOfChar (c);
        out << (i >= 0 ? String::charToString ((juce_wchar) to[i]) : String::charToString (c));
    }
    return out;
}

bool FileGrid::passes (const Entry& e) const
{
    if (filterType != 0)
    {
        const auto k = e.kind;
        bool ok = false;
        switch (filterType)
        {
            case 1: ok = k == Kind::Image || k == Kind::Svg; break;
            case 2: ok = k == Kind::Audio || k == Kind::Midi; break;
            case 3: ok = k == Kind::Video; break;
            case 4: ok = k == Kind::Text || k == Kind::Table || k == Kind::Slides || k == Kind::Pdf; break;
            case 5: ok = k == Kind::Model || k == Kind::Cad; break;
            case 6: ok = k == Kind::Folder; break;
            case 7: ok = meta != nullptr && meta->get (e.file).rating > 0; break;
            case 8: ok = meta != nullptr && meta->get (e.file).label > 0; break;
            default: ok = true;
        }
        if (! ok) return false;
    }
    if (filterText.isEmpty()) return true;
    const auto name = fold (e.name);
    for (auto& word : StringArray::fromTokens (fold (filterText), " ", ""))
        if (word.isNotEmpty() && ! name.contains (word)) return false;
    return true;
}

void FileGrid::applyFilter()
{
    const auto keep = getSelectedFile();
    entries.clear();
    for (auto& e : allEntries) if (passes (e)) entries.push_back (e);
    sortEntries();
    marked.assign (entries.size(), 0);
    anchor = -1;
    selected = -1;
    updateSize();
    viewport.setViewPosition (0, 0);
    int idx = 0;
    for (int i = 0; i < (int) entries.size(); ++i)
        if (entries[(size_t) i].file == keep) { idx = i; break; }
    if (! entries.empty()) selectIndex (idx);
    else if (onSelectionChanged) onSelectionChanged ({});
    content.repaint();
    marksChanged();
}

void FileGrid::setFilter (const String& text, int type)
{
    if (text == filterText && type == filterType) return;
    filterText = text;
    filterType = type;
    applyFilter();
}

void FileGrid::sortEntries()
{
    const auto by = sortBy;
    const bool asc = ascending;
    auto& au = audio;
    std::stable_sort (entries.begin(), entries.end(), [by, asc, &au] (const Entry& a, const Entry& b)
    {
        const bool da = a.kind == Kind::Folder, db = b.kind == Kind::Folder;
        if (da != db) return da;  // priečinky vždy hore
        int c = 0;
        if (by == SortBy::Size) c = a.size < b.size ? -1 : (a.size > b.size ? 1 : 0);
        else if (by == SortBy::Date) c = a.modified < b.modified ? -1 : (a.modified > b.modified ? 1 : 0);
        else if (by == SortBy::Taken)
        {
            const auto ta = a.takenKnown ? a.taken : a.modified, tb = b.takenKnown ? b.taken : b.modified;
            c = ta < tb ? -1 : (ta > tb ? 1 : 0);
        }
        else if (by == SortBy::Type)
        {
            c = a.file.getFileExtension().compareIgnoreCase (b.file.getFileExtension());
        }
        else if (by == SortBy::Length)
        {
            auto* ia = au.get (a.file);
            auto* ib = au.get (b.file);
            const double la = ia != nullptr ? ia->length : 1e12, lb = ib != nullptr ? ib->length : 1e12;
            c = la < lb ? -1 : (la > lb ? 1 : 0);
        }
        if (c == 0) c = a.name.compareNatural (b.name);
        return asc ? c < 0 : c > 0;
    });
}

void FileGrid::setSortExplicit (SortBy s, bool asc)
{
    sortBy = s;
    ascending = asc;
    const auto keep = getSelectedFile();
    sortEntries();
    marked.assign (entries.size(), 0);
    selected = -1;
    for (int i = 0; i < (int) entries.size(); ++i)
        if (entries[(size_t) i].file == keep) { selected = i; break; }
    ensureVisible (selected);
    content.repaint();
    header.repaint();
    if (s == SortBy::Taken) loadTakenDates();
}

void FileGrid::loadTakenDates()
{
    // dátumy fotenia z EXIF na pozadí, potom znova zoradiť
    std::vector<File> files;
    for (auto& e : allEntries) if (e.kind == Kind::Image && ! e.takenKnown) files.push_back (e.file);
    if (files.empty()) return;
    const int gen = ++takenGeneration;
    auto aliveFlag = alive;
    takenPool.removeAllJobs (false, 0);
    takenPool.addJob ([this, aliveFlag, gen, files]
    {
        auto results = std::make_shared<std::vector<std::pair<File, Time>>>();
        for (auto& f : files)
        {
            if (gen != takenGeneration) return;
            auto pi = readPhotoInfo (f);
            if (pi.hasTaken) results->push_back ({ f, pi.taken });
        }
        MessageManager::callAsync ([this, aliveFlag, gen, results]
        {
            if (! *aliveFlag || gen != takenGeneration) return;
            for (auto& [f, t] : *results)
            {
                for (auto& e : allEntries) if (e.file == f) { e.taken = t; e.takenKnown = true; }
                for (auto& e : entries) if (e.file == f) { e.taken = t; e.takenKnown = true; }
            }
            if (sortBy == SortBy::Taken) setSortExplicit (sortBy, ascending);
        });
    });
}

void FileGrid::setSort (SortBy s)
{
    if (sortBy == s) ascending = ! ascending;
    else { sortBy = s; ascending = s == SortBy::Name; }
    const auto keep = getSelectedFile();
    sortEntries();
    marked.assign (entries.size(), 0);
    marksChanged();
    selected = -1;
    for (int i = 0; i < (int) entries.size(); ++i)
        if (entries[(size_t) i].file == keep) { selected = i; break; }
    ensureVisible (selected);
    content.repaint();
    header.repaint();
    if (onSortChanged) onSortChanged();
}

void FileGrid::reload()
{
    const auto keep = getSelectedFile();
    const auto pos = viewport.getViewPosition();
    const int oldIndex = selected;
    if (listMode)
    {
        showList (folder, fixedList, listTitle, listKeepOrder);
        for (int i = 0; i < (int) entries.size(); ++i)
            if (entries[(size_t) i].file == keep) { selectIndex (i); break; }
    }
    else setFolder (folder, keep);
    if (getSelectedFile() != keep && oldIndex >= 0 && ! entries.empty())
        selectIndex (jmin (oldIndex, (int) entries.size() - 1));
    viewport.setViewPosition (pos);
    ensureVisible (selected);
}

File FileGrid::getSelectedFile() const { return getFileAt (selected); }

File FileGrid::getFileAt (int index) const
{
    return isPositiveAndBelow (index, (int) entries.size()) ? entries[(size_t) index].file : File();
}

Kind FileGrid::getKindAt (int index) const
{
    return isPositiveAndBelow (index, (int) entries.size()) ? entries[(size_t) index].kind : Kind::Other;
}

void FileGrid::selectIndex (int index)
{
    if (entries.empty()) return;
    index = jlimit (0, (int) entries.size() - 1, index);
    if (index == selected) return;
    selected = index;
    ensureVisible (index);
    content.repaint();
    if (onSelectionChanged) onSelectionChanged (entries[(size_t) index].file);
}

void FileGrid::selectFile (const File& f)
{
    for (int i = 0; i < (int) entries.size(); ++i)
        if (entries[(size_t) i].file == f) { selectIndex (i); return; }
}

void FileGrid::removeFile (const File& f)
{
    fixedList.removeFirstMatchingValue (f);
    for (int i = 0; i < (int) entries.size(); ++i)
        if (entries[(size_t) i].file == f)
        {
            entries.erase (entries.begin() + i);
            for (size_t k = 0; k < allEntries.size(); ++k)
                if (allEntries[k].file == f) { allEntries.erase (allEntries.begin() + (long) k); break; }
            if (i < (int) marked.size()) marked.erase (marked.begin() + i);
            if (anchor >= i) anchor = jmax (-1, anchor - 1);
            updateSize();
            const int old = selected;
            selected = -1;
            if (entries.empty())
            {
                content.repaint();
                if (onSelectionChanged) onSelectionChanged ({});
            }
            else
                selectIndex (jmin (old > i ? old - 1 : old, (int) entries.size() - 1));
            content.repaint();
            return;
        }
}

void FileGrid::pairLivePhotos()
{
    // iPhone Live Photo: IMG_1234.HEIC (alebo .JPG) + IMG_1234.MOV v tom istom priečinku → jedna položka
    std::map<String, size_t> movs;
    for (size_t i = 0; i < entries.size(); ++i)
        if (entries[i].kind == Kind::Video && entries[i].file.hasFileExtension ("mov"))
            movs[entries[i].file.getFileNameWithoutExtension().toLowerCase()] = i;
    if (movs.empty()) return;
    std::vector<bool> drop (entries.size(), false);
    for (auto& e : entries)
        if (e.kind == Kind::Image && e.file.hasFileExtension ("heic;heif;jpg;jpeg"))
            if (auto it = movs.find (e.file.getFileNameWithoutExtension().toLowerCase()); it != movs.end() && ! drop[it->second])
            {
                e.live = entries[it->second].file;
                drop[it->second] = true;
            }
    std::vector<Entry> kept;
    for (size_t i = 0; i < entries.size(); ++i) if (! drop[i]) kept.push_back (std::move (entries[i]));
    entries = std::move (kept);
}

File FileGrid::liveOf (const File& photo) const
{
    for (auto& e : allEntries) if (e.file == photo) return e.live;
    return {};
}

Array<File> FileGrid::withLive (const Array<File>& files) const
{
    Array<File> r (files);
    for (auto& f : files)
        if (auto v = liveOf (f); v != File() && v.exists()) r.addIfNotAlreadyThere (v);
    return r;
}

Array<File> FileGrid::getMarkedFiles() const
{
    Array<File> r;
    for (size_t i = 0; i < marked.size() && i < entries.size(); ++i)
        if (marked[i]) r.add (entries[i].file);
    if (r.isEmpty() && getSelectedFile() != File()) r.add (getSelectedFile());
    return r;
}

int FileGrid::getNumMarked() const
{
    int n = 0;
    for (auto m : marked) n += m ? 1 : 0;
    return n;
}

void FileGrid::marksChanged()
{
    content.repaint();
    if (onMarksChanged) onMarksChanged();
}

void FileGrid::clearMarks()
{
    if (getNumMarked() == 0) return;
    std::fill (marked.begin(), marked.end(), 0);
    marksChanged();
}

void FileGrid::markAll()
{
    std::fill (marked.begin(), marked.end(), 1);
    marksChanged();
}

void FileGrid::markFiles (const Array<File>& files)
{
    std::fill (marked.begin(), marked.end(), 0);
    for (size_t i = 0; i < entries.size(); ++i)
        if (files.contains (entries[i].file)) marked[i] = 1;
    marksChanged();
}

void FileGrid::markRange (int a, int b)
{
    std::fill (marked.begin(), marked.end(), 0);
    if (a < 0) a = b;
    for (int i = jmin (a, b); i <= jmax (a, b); ++i)
        if (isPositiveAndBelow (i, (int) marked.size())) marked[(size_t) i] = 1;
    marksChanged();
}

void FileGrid::ensureVisible (int index)
{
    if (index < 0) return;
    const auto r = mode == Mode::Grid ? cellBounds (index).expanded (0, gap) : cellBounds (index);
    const auto view = viewport.getViewArea();
    if (r.getY() < view.getY()) viewport.setViewPosition (0, jmax (0, r.getY()));
    else if (r.getBottom() > view.getBottom()) viewport.setViewPosition (0, r.getBottom() - view.getHeight());
}

void FileGrid::activate (int index)
{
    const auto f = getFileAt (index);
    if (f == File()) return;
    if (f.isDirectory()) { if (onOpenFolder) onOpenFolder (f); }
    else if (onActivateFile) onActivateFile (f);
}

bool FileGrid::keyPressed (const KeyPress& key)
{
    content.slowRename.stopTimer();
    if (entries.empty())
    {
        if (key == KeyPress::backspaceKey && onGoUp) { onGoUp(); return true; }
        return false;
    }

    const int cols = columns();
    const int perPage = jmax (1, viewport.getViewHeight() / itemHeight()) * cols;
    const int k = key.getKeyCode();
    const auto mods = key.getModifiers();
    if (mods.isCtrlDown() && (k == 'a' || k == 'A')) { markAll(); return true; }
    if (k == KeyPress::escapeKey && getNumMarked() > 0) { clearMarks(); return true; }
    if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown()) return false;
    const bool extend = mods.isShiftDown();

    int target = selected;
    if      (k == KeyPress::leftKey)     target = mode == Mode::Grid ? selected - 1 : selected;
    else if (k == KeyPress::rightKey)    target = mode == Mode::Grid ? selected + 1 : selected;
    else if (k == KeyPress::upKey)       target = selected - cols;
    else if (k == KeyPress::downKey)     target = selected + cols;
    else if (k == KeyPress::pageUpKey)   target = selected - perPage;
    else if (k == KeyPress::pageDownKey) target = selected + perPage;
    else if (k == KeyPress::homeKey)     target = 0;
    else if (k == KeyPress::endKey)      target = (int) entries.size() - 1;
    else if (k == KeyPress::returnKey)   { activate (selected); return true; }
    else if (k == KeyPress::backspaceKey){ if (onGoUp) onGoUp(); return true; }
    else return false;

    if (k == KeyPress::upKey && selected - cols < 0) target = selected;      // hore na prvom riadku ostaň
    if (k == KeyPress::downKey && target >= (int) entries.size())
        target = (selected / cols + 1) * cols < (int) entries.size() ? (int) entries.size() - 1 : selected;
    target = jlimit (0, (int) entries.size() - 1, target);
    if (extend)
    {
        if (anchor < 0) anchor = selected;
        markRange (anchor, target);
    }
    else
    {
        anchor = target;
        clearMarks();
    }
    selectIndex (target);
    return true;
}

// ---------------------------------------------------------------- kreslenie

void FileGrid::Content::paint (Graphics& g)
{
    g.fillAll (col::bg);
    auto& o = owner;
    if (o.entries.empty())
    {
        g.setColour (col::textDim);
        g.setFont (FontOptions (15.0f));
        g.drawText (tr (o.folder == File() ? "Vyber priečinok vľavo" : (o.isFiltered() ? "Nič nevyhovuje hľadaniu" : "Priečinok je prázdny")),
                    getLocalBounds(), Justification::centred);
        return;
    }
    const auto clip = g.getClipBounds();
    if (o.mode == Mode::List)
    {
        const int first = jmax (0, clip.getY() / o.rowH);
        const int last = jmin ((int) o.entries.size() - 1, clip.getBottom() / o.rowH);
        for (int i = first; i <= last; ++i)
            o.paintRow (g, i, o.cellBounds (i));
        return;
    }
    const int cols = o.columns();
    const int firstRow = jmax (0, (clip.getY() - gap) / (o.cellH + gap));
    const int lastRow = (clip.getBottom() - gap) / (o.cellH + gap);
    for (int row = firstRow; row <= lastRow; ++row)
        for (int c = 0; c < cols; ++c)
        {
            const int i = row * cols + c;
            if (i >= (int) o.entries.size()) return;
            o.paintCell (g, i, o.cellBounds (i));
        }
}

void FileGrid::paintIcon (Graphics& g, const Entry& e, Rectangle<float> area, bool small)
{
    const auto c = kindColour (e.kind);
    if (e.kind == Kind::Folder)
    {
        const float k = small ? jlimit (0.8f, 1.4f, area.getWidth() / 20.0f) : 1.0f;
        auto f = small ? area.withSizeKeepingCentre (15 * k, 12 * k) : area.withSizeKeepingCentre (84, 62);
        const float tab = small ? 3.0f : 8.0f;
        g.setColour (c);
        g.fillRoundedRectangle (f.withTrimmedTop (tab), small ? 2.0f : radius);
        g.fillRoundedRectangle (f.withWidth (f.getWidth() * 0.42f).withHeight (tab + (small ? 2.0f : 6.0f)), small ? 1.5f : radius);
        return;
    }
    if (small)
    {
        g.setColour (c);
        const float k = jlimit (0.8f, 1.4f, area.getWidth() / 20.0f);
        if (e.kind == Kind::Audio || e.kind == Kind::Midi)
        {
            // zvuk = hudobná nota (dve spojené osminové)
            const auto b = area.withSizeKeepingCentre (14 * k, 14 * k);
            const float bx = b.getX(), by = b.getY(), bw = b.getWidth(), bh = b.getHeight();
            Path n;
            n.addEllipse (bx + bw * 0.02f, by + bh * 0.66f, bw * 0.34f, bh * 0.28f);
            n.addEllipse (bx + bw * 0.60f, by + bh * 0.56f, bw * 0.34f, bh * 0.28f);
            n.addRectangle (bx + bw * 0.27f, by + bh * 0.16f, bw * 0.09f, bh * 0.66f);
            n.addRectangle (bx + bw * 0.85f, by + bh * 0.06f, bw * 0.09f, bh * 0.66f);
            Path beam;
            beam.startNewSubPath (bx + bw * 0.27f, by + bh * 0.16f);
            beam.lineTo (bx + bw * 0.94f, by + bh * 0.06f);
            beam.lineTo (bx + bw * 0.94f, by + bh * 0.24f);
            beam.lineTo (bx + bw * 0.27f, by + bh * 0.34f);
            beam.closeSubPath();
            n.addPath (beam);
            g.fillPath (n);
            return;
        }
        // ostatné súbory = list papiera s ohnutým rohom (priečinok je iný tvar)
        const auto b = area.withSizeKeepingCentre (11 * k, 14 * k);
        const float fold = 4.0f * k;
        Path pg;
        pg.startNewSubPath (b.getX(), b.getY() + 1.5f);
        pg.quadraticTo (b.getX(), b.getY(), b.getX() + 1.5f, b.getY());
        pg.lineTo (b.getRight() - fold, b.getY());
        pg.lineTo (b.getRight(), b.getY() + fold);
        pg.lineTo (b.getRight(), b.getBottom() - 1.5f);
        pg.quadraticTo (b.getRight(), b.getBottom(), b.getRight() - 1.5f, b.getBottom());
        pg.lineTo (b.getX() + 1.5f, b.getBottom());
        pg.quadraticTo (b.getX(), b.getBottom(), b.getX(), b.getBottom() - 1.5f);
        pg.closeSubPath();
        g.fillPath (pg);
        g.setColour (Colours::black.withAlpha (0.28f));   // ohnutý roh
        Path fl;
        fl.addTriangle (b.getRight() - fold, b.getY(), b.getRight(), b.getY() + fold, b.getRight() - fold, b.getY() + fold);
        g.fillPath (fl);
        return;
    }

    auto box = area.withSizeKeepingCentre (70, 86);
    g.setColour (col::panelHi);
    g.fillRoundedRectangle (box, radius);
    auto label = box.removeFromBottom (26);
    g.setColour (c);
    g.fillRoundedRectangle (label, radius);
    const auto ext = e.file.getFileExtension().substring (1).toUpperCase();
    g.setColour (Colours::white);
    g.setFont (FontOptions (12.5f));
    g.drawText (ext.isEmpty() ? String ("?") : ext.substring (0, 5), label, Justification::centred);

    if (e.kind == Kind::Audio || e.kind == Kind::Midi || e.kind == Kind::Video)
    {
        auto top = box.reduced (16, 14);
        g.setColour (c.withAlpha (0.9f));
        if (e.kind != Kind::Video)
        {
            const float bars[] = { 0.35f, 0.7f, 1.0f, 0.55f, 0.8f, 0.4f };
            const float bw = top.getWidth() / 11.0f;
            for (int i = 0; i < 6; ++i)
            {
                const float bh = top.getHeight() * bars[i];
                g.fillRoundedRectangle (top.getX() + (float) i * 2 * bw, top.getCentreY() - bh / 2, bw, bh, 1.0f);
            }
        }
        else
        {
            Path p;
            auto t = top.withSizeKeepingCentre (22, 24);
            p.addTriangle (t.getX(), t.getY(), t.getX(), t.getBottom(), t.getRight(), t.getCentreY());
            g.fillPath (p);
        }
    }
}

void FileGrid::paintMeta (Graphics& g, const File& f, Rectangle<int> r, bool compact)
{
    if (meta == nullptr) return;
    const auto m = meta->get (f);
    if (m.label > 0)
    {
        g.setColour (MetaStore::labelColour (m.label));
        g.fillEllipse (Rectangle<float> (10, 10).withCentre (r.removeFromRight (16).getCentre().toFloat()));
    }
    if (m.rating > 0)
    {
        g.setColour (col::gold);
        g.setFont (FontOptions (compact ? 11.0f : 12.0f));
        g.drawText (String::repeatedString (tr ("★"), m.rating), r, Justification::centredRight, false);
    }
}

void FileGrid::paintCell (Graphics& g, int index, Rectangle<int> r)
{
    const auto& e = entries[(size_t) index];
    const bool sel = index == selected;
    auto rf = r.toFloat();

    const bool mk = isPositiveAndBelow (index, (int) marked.size()) && marked[(size_t) index];
    g.setColour (sel ? (hasKeyboardFocus (true) ? col::accent : col::accent.withAlpha (0.55f))
                     : (mk ? col::accent.withAlpha (0.6f) : col::panel));
    g.fillRoundedRectangle (rf, radius);
    if (mk)
    {
        g.setColour (col::gold);
        g.drawRoundedRectangle (rf.reduced (1.0f), radius, 1.5f);
    }

    const int nameH = nameHeight();
    auto area = rf.reduced (6).withTrimmedBottom ((float) nameH - 4.0f);
    auto thumb = thumbs.get (e.file);
    if (thumb.isValid())
    {
        g.setImageResamplingQuality (Graphics::mediumResamplingQuality);
        if (thumb.hasAlphaChannel())
            drawChecker (g, RectanglePlacement (RectanglePlacement::centred | RectanglePlacement::onlyReduceInSize)
                                .appliedTo (thumb.getBounds().toFloat(), area), 6.0f);
        g.drawImageWithin (thumb, (int) area.getX(), (int) area.getY(), (int) area.getWidth(), (int) area.getHeight(),
                           RectanglePlacement::centred | RectanglePlacement::onlyReduceInSize);
    }
    else
        paintIcon (g, e, area, false);

    if (sel)
    {
        // vybratý súbor: zreteľný svetlý rám (náhľad inak prekryje skoro celú farbu dlaždice)
        const bool focus = hasKeyboardFocus (true);
        g.setColour (col::selText.withAlpha (focus ? 0.9f : 0.5f));
        g.drawRoundedRectangle (rf.reduced (1.0f), radius, focus ? 2.5f : 1.5f);
    }
    if (e.live != File())
    {
        // Live Photo: odznak LIVE ▶ – klik prehrá krátke video
        auto b = liveBadge (r).toFloat();
        g.setColour (Colours::black.withAlpha (0.55f));
        g.fillRoundedRectangle (b, 3.0f);
        g.setColour (Colours::white);
        g.setFont (FontOptions (11.5f));
        g.drawText (String ("LIVE ") + String::fromUTF8 ("\xe2\x96\xb6"), b, Justification::centred, false);
    }
    g.setColour (sel ? col::selText : col::text);
    g.setFont (FontOptions (nameFontSize()));
    g.drawFittedText (e.name, r.reduced (6, 0).removeFromBottom (nameH).withTrimmedBottom (4), Justification::centred, 2, 1.0f);
    {
        auto top = r.reduced (6).removeFromTop (16);
        if (false)   // hodnotenie a štítky sa už nezobrazujú
        {
            g.setColour (Colours::black.withAlpha (0.45f));
            g.fillRoundedRectangle (top.toFloat(), radius);
            paintMeta (g, e.file, top.reduced (3, 0), true);
        }
    }
}

void FileGrid::paintRow (Graphics& g, int index, Rectangle<int> r)
{
    const auto& e = entries[(size_t) index];
    const bool sel = index == selected;

    const bool mk = isPositiveAndBelow (index, (int) marked.size()) && marked[(size_t) index];
    if (sel)
    {
        g.setColour (hasKeyboardFocus (true) ? col::accent : col::accent.withAlpha (0.55f));
        g.fillRoundedRectangle (r.toFloat().reduced (3, 1), radius);
    }
    else if (mk)
    {
        g.setColour (col::accent.withAlpha (0.6f));
        g.fillRoundedRectangle (r.toFloat().reduced (3, 1), radius);
    }
    if (mk)
    {
        g.setColour (col::gold);
        g.fillRect (r.getX() + 3, r.getY() + 3, 3, r.getHeight() - 6);
    }
    if (! sel && ! mk && index % 2 == 1)
    {
        g.setColour (col::panel.withAlpha (0.55f));
        g.fillRect (r);
    }

    const auto c = listColumns (r);
    const auto textCol = sel ? col::selText : col::text;
    const auto dimCol = sel ? col::selText.withAlpha (0.8f) : col::textDim;

    auto nameArea = c.name;
    const float rs = (float) rowH / 26.0f;   // mierka podľa veľkosti riadka
    {
        const auto ia = nameArea.removeFromLeft (roundToInt (20 * rs)).toFloat();
        const auto si = shellicons::enabled ? shellicons::get (e.file, e.name, e.kind == Kind::Folder) : Image();
        if (si.isValid()) g.drawImage (si, ia.withSizeKeepingCentre (16 * rs, 16 * rs), RectanglePlacement::centred);   // ikona z Windows
        else paintIcon (g, e, ia, true);
    }
    nameArea.removeFromLeft (6);
    // (hodnotenie a štítky sa už nezobrazujú)
    if (e.live != File())
    {
        g.setColour (dimCol);
        g.setFont (FontOptions (11.0f * jmin (rs, 1.15f)));
        g.drawText ("LIVE", nameArea.removeFromRight (40), Justification::centredRight, false);
    }
    g.setColour (textCol);
    g.setFont (FontOptions (13.0f * jmin (rs, 1.18f)));
    g.drawText (e.name, nameArea, Justification::centredLeft, true);

    g.setFont (FontOptions (12.0f * jmin (rs, 1.15f)));
    g.setColour (dimCol);
    if (e.kind != Kind::Folder && ! c.size.isEmpty())
        g.drawText (sizeText (e.size), c.size.withTrimmedRight (10), Justification::centredRight, false);
    if (! c.date.isEmpty())
        g.drawText (e.modified.formatted ("%d.%m.%Y %H:%M"), c.date.withTrimmedLeft (10), Justification::centredLeft, false);

    if (e.kind == Kind::Audio || e.kind == Kind::Midi)
    {
        if (auto* info = audio.get (e.file))
        {
            if (info->ok)
            {
                if (! c.length.isEmpty())
                    g.drawText (timeText (info->length), c.length, Justification::centredRight, false);
                if (! c.format.isEmpty())
                    g.drawText (info->format, c.format.withTrimmedLeft (10), Justification::centredLeft, true);
                // malá vlna (pri MIDI hustota nôt)
                auto w = c.wave.reduced (0, 4).toFloat();
                const auto& pk = info->peaks;
                if (! pk.empty() && ! w.isEmpty())
                {
                    const auto base = e.kind == Kind::Midi ? kindColour (Kind::Midi) : col::wave;
                    g.setColour (sel ? col::selText.withAlpha (0.85f) : base.withAlpha (0.8f));
                    const float bw = w.getWidth() / (float) pk.size();
                    for (size_t i = 0; i < pk.size(); ++i)
                    {
                        const float h = jmax (1.0f, pk[i] * w.getHeight());
                        g.fillRect (w.getX() + (float) i * bw, w.getCentreY() - h / 2, jmax (1.0f, bw - 0.4f), h);
                    }
                }
            }
            else if (! c.length.isEmpty())
                g.drawText (tr ("—"), c.length, Justification::centredRight, false);
        }
    }
    else if (e.kind != Kind::Folder && ! c.format.isEmpty())
    {
        g.drawText (e.file.getFileExtension().substring (1).toUpperCase(), c.format.withTrimmedLeft (10), Justification::centredLeft, true);
    }
}

void FileGrid::Header::paint (Graphics& g)
{
    // hlavicka svetla s vyraznejsou ciarou dole, aby nesplyvala s oznacenym riadkom
    g.fillAll (col::bg);
    g.setColour (col::text.withAlpha (0.22f));
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
    const auto c = owner.listColumns (getLocalBounds().withWidth (owner.viewport.getMaximumVisibleWidth()));

    // nadpisy vsetky zarovnane vlavo za deliacou ciarkou (ako v Commanderi a TC), sipka triedenia za textom
    auto title = [&] (Rectangle<int> r, const char* text, SortBy s)
    {
        if (r.isEmpty()) return;
        String t = tr (text);
        if (owner.sortBy == s) t << (owner.ascending ? String::fromUTF8 (" \xe2\x96\xb2") : String::fromUTF8 (" \xe2\x96\xbc"));
        g.setColour (owner.sortBy == s ? col::text : col::textDim);
        g.drawText (t, r.withTrimmedLeft (8), Justification::centredLeft, true);
    };
    g.setFont (FontOptions (12.5f));
    title (c.name.withTrimmedLeft (18), "Názov", SortBy::Name);
    g.setColour (col::textDim);
    if (! c.wave.isEmpty()) g.drawText (tr ("Vlna"), c.wave.withTrimmedLeft (8), Justification::centredLeft, true);
    title (c.length, "Dĺžka", SortBy::Length);
    title (c.format, "Formát", SortBy::Type);
    title (c.size, "Veľkosť", SortBy::Size);
    title (c.date, "Zmenené", SortBy::Date);
    // deliace čiarky medzi stĺpcami – jemné, ale viditeľné; za ne sa dá chytiť a meniť šírku
    const Rectangle<int> cols[] = { c.wave, c.length, c.format, c.size, c.date };
    for (int i = 0; i < 5; ++i)
    {
        if (cols[i].isEmpty()) continue;
        const bool hot = i == hoverEdge || i == dragCol;
        g.setColour (hot ? col::gold : col::text.withAlpha (0.28f));
        g.fillRect (cols[i].getX() - (hot ? 1 : 0), 5, hot ? 2 : 1, getHeight() - 10);
    }
}

int FileGrid::Header::edgeAt (Point<int> p) const
{
    const auto c = owner.listColumns (getLocalBounds().withWidth (owner.viewport.getMaximumVisibleWidth()));
    const Rectangle<int> cols[] = { c.wave, c.length, c.format, c.size, c.date };
    for (int i = 0; i < 5; ++i)
        if (! cols[i].isEmpty() && std::abs (p.x - cols[i].getX()) <= 4) return i;
    return -1;
}

void FileGrid::Header::mouseMove (const MouseEvent& e)
{
    const int h = edgeAt (e.getPosition());
    setMouseCursor (h >= 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
    if (h != hoverEdge) { hoverEdge = h; repaint(); }
}

void FileGrid::Header::mouseExit (const MouseEvent&)
{
    if (hoverEdge >= 0) { hoverEdge = -1; repaint(); }
}

void FileGrid::Header::mouseDown (const MouseEvent& e)
{
    const auto c = owner.listColumns (getLocalBounds().withWidth (owner.viewport.getMaximumVisibleWidth()));
    const auto p = e.getPosition();
    // okraj stĺpca = zmena šírky ťahaním
    dragCol = edgeAt (p);
    if (dragCol >= 0)
    {
        const Rectangle<int> cols[] = { c.wave, c.length, c.format, c.size, c.date };
        dragStartW = cols[dragCol].getWidth();
        return;
    }
    if (c.name.contains (p)) owner.setSort (SortBy::Name);
    else if (c.length.contains (p)) owner.setSort (SortBy::Length);
    else if (c.format.contains (p)) owner.setSort (SortBy::Type);
    else if (c.size.contains (p)) owner.setSort (SortBy::Size);
    else if (c.date.contains (p)) owner.setSort (SortBy::Date);
    owner.grabKeyboardFocus();
}

void FileGrid::Header::mouseDrag (const MouseEvent& e)
{
    if (dragCol < 0) return;
    // stĺpce sú ukotvené vpravo: ťah doľava = širší
    owner.colW[dragCol] = jlimit (36, 600, dragStartW - e.getDistanceFromDragStartX());
    repaint();
    owner.content.repaint();
}

void FileGrid::Header::mouseUp (const MouseEvent&)
{
    if (dragCol < 0) return;
    dragCol = -1;
    repaint();
    if (owner.onSizeChanged) owner.onSizeChanged();
    owner.grabKeyboardFocus();
}

void FileGrid::Content::mouseDown (const MouseEvent& e)
{
    slowRename.stopTimer();
    const bool hadFocus = owner.hasKeyboardFocus (true);
    owner.grabKeyboardFocus();
    dragging = false;
    clearOnUp = false;
    const int i = owner.indexAt (e.getPosition());
    if (i < 0) { owner.clearMarks(); return; }

    if (! e.mods.isAnyModifierKeyDown() && ! e.mods.isPopupMenu() && owner.mode == Mode::Grid)
    {
        const auto& en = owner.entries[(size_t) i];
        if (en.live != File() && owner.liveBadge (owner.cellBounds (i)).contains (e.getPosition()))
        {
            owner.selectIndex (i);
            if (owner.onPlayLive) owner.onPlayLive (en.live);
            return;
        }
    }

    if (e.mods.isPopupMenu())
    {
        // pravé tlačidlo: na označenom ostane označenie, inak vybrať tento súbor
        if (! owner.marked[(size_t) i]) { owner.clearMarks(); owner.anchor = i; }
        owner.selectIndex (i);
        if (owner.onContextMenu) owner.onContextMenu (e.getScreenPosition());
        return;
    }

    if (e.mods.isCtrlDown())
    {
        // Ctrl+klik: pridať / odobrať (prvé Ctrl+klik pridá aj doterajší súbor)
        if (owner.getNumMarked() == 0 && isPositiveAndBelow (owner.selected, (int) owner.marked.size()))
            owner.marked[(size_t) owner.selected] = 1;
        owner.marked[(size_t) i] = owner.marked[(size_t) i] ? 0 : 1;
        owner.anchor = i;
        owner.marksChanged();
        owner.selectIndex (i);
        return;
    }
    if (e.mods.isShiftDown())
    {
        if (owner.anchor < 0) owner.anchor = owner.selected;
        owner.markRange (owner.anchor, i);
        owner.selectIndex (i);
        return;
    }
    // obyčajný klik na označený súbor: označenie ostane kvôli ťahaniu, zruší sa až pri pustení
    if (owner.marked[(size_t) i] && owner.getNumMarked() > 1) clearOnUp = true;
    else owner.clearMarks();
    // klik na názov už vybraného súboru a chvíľu nič → premenovať (dvojklik to zruší)
    if (i == owner.selected && hadFocus && e.getNumberOfClicks() == 1 && owner.onRenameRequest != nullptr && ! clearOnUp)
    {
        const auto cell = owner.cellBounds (i);
        const bool onName = owner.mode == Mode::List ? owner.listColumns (cell).name.contains (e.getPosition())
                                                     : cell.withTop (cell.getBottom() - owner.nameHeight()).contains (e.getPosition());
        if (onName)
        {
            slowRename.fn = [this, i] { if (! dragging && owner.selected == i && owner.onRenameRequest) owner.onRenameRequest(); };
            slowRename.startTimer (MouseEvent::getDoubleClickTimeout() + 150);
        }
    }
    owner.anchor = i;
    owner.selectIndex (i);
}

void FileGrid::Content::mouseDrag (const MouseEvent& e)
{
    if (e.getDistanceFromDragStart() > 4) slowRename.stopTimer();
    if (dragging || e.getDistanceFromDragStart() < 8 || e.mods.isPopupMenu()) return;
    if (owner.indexAt (e.getMouseDownPosition()) < 0) return;
    dragging = true;
    clearOnUp = false;

    // ťahanie súborov do iných programov a do Prieskumníka – ako vo Windows
    // (ten istý disk = presun, iný disk = kópia, Ctrl / Shift to zmení); potom obnoviť zoznam
    StringArray paths;
    for (auto& f : owner.withLive (owner.getMarkedFiles())) paths.add (f.getFullPathName());
    Component::SafePointer<FileGrid> gp (&owner);
    if (! paths.isEmpty())
        DragAndDropContainer::performExternalDragDropOfFiles (paths, true, this, [gp, paths]
        {
            if (gp == nullptr) return;
            for (auto& p : paths) if (! File (p).exists()) { gp->reload(); break; }
        });
}

void FileGrid::Content::mouseUp (const MouseEvent&)
{
    if (clearOnUp && ! dragging) owner.clearMarks();
    clearOnUp = false;
    dragging = false;
}

void FileGrid::Content::mouseDoubleClick (const MouseEvent& e)
{
    slowRename.stopTimer();
    const int i = owner.indexAt (e.getPosition());
    if (i >= 0) owner.activate (i);
}
}
