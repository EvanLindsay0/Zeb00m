#include "Library.h"
#include "Look.h"

using namespace juce;

namespace
{
    /** The folders the app keeps decoded songs in. They are named after the song's contents, such as
        5a040b3bb2b6aef7f1550b0178f9da14, or a shorter code in version 0.1. */
    bool isAppData (const File& folder)
    {
        const auto name = folder.getFileName();
        return name.containsOnly ("0123456789abcdef")
            && (name.length() == 32 || (name.length() >= 12 && folder.getChildFile ("song.wav").existsAsFile()));
    }
}

FolderContents FolderContents::read (const File& root, const std::set<String>& skipLookup, const std::atomic<bool>& stop)
{
    FolderContents c;
    c.exists = root.isDirectory();
    const auto types = Session::getImportWildcard().removeCharacters ("*");
    const auto decoded = Session::getLibraryFolder().getChildFile ("Audio"); // the app's own copies, not songs to list

    std::vector<std::pair<File, int>> waiting { { root, 0 } };
    while (c.exists && ! waiting.empty() && ! stop)
    {
        auto [folder, depth] = waiting.back();
        waiting.pop_back();
        for (auto& entry : RangedDirectoryIterator (folder, false, "*", File::findFilesAndDirectories | File::ignoreHiddenFiles))
        {
            if (stop)
                break;
            auto f = entry.getFile();
            if (entry.isDirectory())
            {
                const bool loops = f.isSymbolicLink() && (f.isAChildOf (f.getLinkedTarget()) || depth > 20);
                if (f == decoded || loops || isAppData (f))
                    continue;
                c.folders.push_back (f);
                waiting.push_back ({ f, depth + 1 });
            }
            else if (f.hasFileExtension (types))
                c.files.push_back ({ f, entry.getFileSize(), entry.getModificationTime().toMilliseconds(),
                                     skipLookup.count (f.getFullPathName()) > 0 ? std::nullopt : Session::findImported (f) });
        }
    }
    auto byPath = [] (const File& a, const File& b) { return a.getFullPathName().compareNatural (b.getFullPathName()) < 0; };
    std::sort (c.folders.begin(), c.folders.end(), byPath);
    std::sort (c.files.begin(), c.files.end(), [&] (auto& a, auto& b) { return byPath (a.file, b.file); });
    return c;
}

//==============================================================================
struct LibraryView::Item : TreeViewItem
{
    enum class Type { top, folder, elsewhere, song };

    Item (LibraryView& v, Type t, const String& k, const String& n, const String& i, const File& f)
        : view (v), type (t), key (k), name (n), info (i), folder (f)    { setDrawsInLeftMargin (true); }

    bool isSong() const                     { return type == Type::song; }
    bool mightContainSubItems() override    { return ! isSong(); }
    String getUniqueName() const override   { return key; }
    int getItemHeight() const override      { return isSong() ? 24 + 18 * jmax (1, getNameLines().size()) : 30; }
    String getTooltip() override            { return type == Type::elsewhere ? String ("Songs you imported from other places, or split earlier") : isSong() ? name : key; }
    String getAccessibilityName() override  { return name + (isSong() ? ", " + info : type == Type::elsewhere ? String() : String (", folder")); }
    var getDragSourceDescription() override { return isSong() || type == Type::folder ? var (dragName) : var(); }

    /** Long names take up to three lines. Leaves room for the scroll bar whether or not it is there. */
    StringArray getNameLines() const
    {
        const auto width = view.getWidth() - view.getLookAndFeel().getDefaultScrollbarWidth() - getItemPosition (false).getX() - 20;
        return look::wrap (name, look::font (14.0f), jmax (60, width), 3);
    }

    void paintItem (Graphics& g, int w, int h) override
    {
        if (isSelected() || view.dropTarget() == this)
        {
            g.setColour (isSelected() ? look::line : look::raised);
            g.fillRoundedRectangle (Rectangle<int> (-getItemPosition (false).getX(), 1, w + getItemPosition (false).getX(), h - 2).toFloat(), 5.0f);
        }
        if (view.dropTarget() == this)
        {
            g.setColour (look::text);
            g.drawRoundedRectangle (Rectangle<int> (0, 1, w, h - 2).toFloat().reduced (1.0f), 5.0f, 1.5f);
        }
        if (isSong())
        {
            // Separated parts are saved as "Song name - Vocals".
            g.setColour (look::forPart (name.fromLastOccurrenceOf (" - ", false, false)));
            g.fillRoundedRectangle (4.0f, 6.0f, 4.0f, (float) h - 12.0f, 2.0f);
            g.setColour (look::text);
            g.setFont (look::font (14.0f));
            int y = 3;
            for (auto& line : getNameLines())
            {
                g.drawText (line, 14, y, w - 18, 18, Justification::centredLeft, true);
                y += 18;
            }
            g.setColour (look::quiet);
            g.setFont (look::font (12.0f));
            g.drawText (info, 14, y, w - 18, 16, Justification::centredLeft, true);
            return;
        }
        int x = 4;
        if (type != Type::elsewhere)
        {
            Path p;
            p.addRoundedRectangle (4.0f, 8.0f, 7.0f, 5.0f, 1.5f);
            p.addRoundedRectangle (4.0f, 10.0f, 16.0f, 11.0f, 1.5f);
            g.setColour (look::quiet);
            g.fillPath (p);
            x = 26;
        }
        g.setColour (look::quiet);
        g.setFont (look::font (12.0f));
        g.drawText (info, w - 78, 0, 70, h, Justification::centredRight);
        g.setColour (look::text);
        g.setFont (look::font (14.0f, true));
        g.drawText (name, x, 0, w - x - 14 - GlyphArrangement::getStringWidthInt (look::font (12.0f), info), h, Justification::centredLeft, true);
    }

    void paintOpenCloseButton (Graphics& g, const Rectangle<float>& area, Colour, bool) override
    {
        if (getNumSubItems() == 0)
            return;
        auto r = area.withSizeKeepingCentre (8.0f, 8.0f);
        Path p;
        if (isOpen()) p.addTriangle (r.getX(), r.getY() + 1.5f, r.getRight(), r.getY() + 1.5f, r.getCentreX(), r.getBottom() - 0.5f);
        else          p.addTriangle (r.getX() + 1.5f, r.getY(), r.getX() + 1.5f, r.getBottom(), r.getRight() - 0.5f, r.getCentreY());
        g.setColour (look::quiet);
        g.fillPath (p);
    }

    void itemOpennessChanged (bool open) override
    {
        if (view.building || key.isEmpty())
            return;
        const bool atFirst = type != Type::folder;
        if (open == atFirst) view.toggled.erase (key);
        else                 view.toggled.insert (key);
        view.saveOpenness();
    }

    void itemSelectionChanged (bool on) override
    {
        if (view.building)
            return;
        if (on) view.selection.addIfNotAlreadyThere (key);
        else    view.selection.removeString (key);
        if (view.onSelectionChange) view.onSelectionChange();
    }

    void itemClicked (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && view.onMenu) view.onMenu();
    }

    void itemDoubleClicked (const MouseEvent& e) override
    {
        if (! isSong())
            return TreeViewItem::itemDoubleClicked (e);
        // Later, because adding a song can rebuild the list and with it this row.
        MessageManager::callAsync ([weak = WeakReference<LibraryView> (&view)] { if (weak != nullptr && weak->onDoubleClick) weak->onDoubleClick(); });
    }

    LibraryView& view;
    Type type;
    String key, name, info;
    File folder; // for a folder, itself. For a song, the one it is in
};

/** Drops land on the folder under the mouse, or on the folder of the song under it. */
struct LibraryView::Tree : TreeView
{
    explicit Tree (LibraryView& v) : view (v) {}

    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description == var (dragName); }
    void itemDragEnter (const SourceDetails& d) override            { itemDragMove (d); }
    void itemDragExit (const SourceDetails&) override               { aim (nullptr); }
    void itemDragMove (const SourceDetails& d) override
    {
        getViewport()->autoScroll (d.localPosition.x, d.localPosition.y, 20, 10);
        aim (folderAt (d.localPosition.y));
    }
    void itemDropped (const SourceDetails& d) override
    {
        auto* item = folderAt (d.localPosition.y);
        aim (nullptr);
        if (item != nullptr)
            MessageManager::callAsync ([weak = WeakReference<LibraryView> (&view), f = item->folder] { if (weak != nullptr && weak->onDropInFolder) weak->onDropInFolder (f); });
    }

    Item* folderAt (int y) const
    {
        for (auto* i = getItemAt (y); i != nullptr; i = i->getParentItem())
            if (auto* item = static_cast<Item*> (i); item->type == Item::Type::folder || item->type == Item::Type::top)
                return item;
        return nullptr;
    }

    void aim (Item* item)
    {
        if (std::exchange (target, item) == item)
            return;
        repaint();
        if (item != nullptr && view.onHoverFolder) view.onHoverFolder (item->folder);
    }

    LibraryView& view;
    Item* target = nullptr;
};

//==============================================================================
LibraryView::LibraryView (PropertiesFile& p) : settings (p), tree (std::make_unique<Tree> (*this))
{
    for (auto& s : StringArray::fromLines (settings.getValue ("libraryFolders")))
        if (s.isNotEmpty())
            toggled.insert (s);
    addAndMakeVisible (*tree);
    tree->setRootItemVisible (false);
    tree->setMultiSelectEnabled (true);
    tree->setIndentSize (16);
    tree->setColour (TreeView::backgroundColourId, Colours::transparentBlack);
    tree->setColour (TreeView::selectedItemBackgroundColourId, Colours::transparentBlack);
    tree->getViewport()->setScrollBarsShown (true, false);
    tree->setTitle ("Songs");
    // The space bar and arrow keys belong to the player and the clips.
    tree->setWantsKeyboardFocus (false);
    tree->getViewport()->setWantsKeyboardFocus (false);
}

LibraryView::~LibraryView()
{
    building = true;
    tree->deleteRootItem();
}

LibraryView::Item* LibraryView::dropTarget() const  { return tree->target; }

void LibraryView::saveOpenness()
{
    StringArray s;
    for (auto& t : toggled) s.add (t);
    settings.setValue ("libraryFolders", s.joinIntoString ("\n"));
}

bool LibraryView::canShow() const
{
    auto* drags = DragAndDropContainer::findParentDragContainerFor (tree.get());
    return ! tree->isMouseButtonDown (true) && (drags == nullptr || ! drags->isDragAndDropActive());
}

void LibraryView::show (const Contents& c)
{
    const ScopedValueSetter<bool> quiet (building, true);
    const auto scroll = tree->getViewport()->getViewPosition();
    const auto before = selection;
    contents = c;
    tree->target = nullptr;
    tree->deleteRootItem();

    auto root = std::make_unique<Item> (*this, Item::Type::elsewhere, String(), String(), String(), File());
    std::map<String, Item*> folders; // by path
    std::map<Item*, int> counts;
    auto addFolder = [&] (TreeViewItem& parent, Item::Type type, const File& f, const String& info)
    {
        auto* item = new Item (*this, type, f.getFullPathName(), f.getFileName().isEmpty() ? f.getFullPathName() : f.getFileName(), info, f);
        parent.addSubItem (item);
        folders[f.getFullPathName()] = item;
    };
    if (c.root != File())
        addFolder (*root, Item::Type::top, c.root, c.rootFound ? "" : "not found");
    for (auto& f : c.folders) // parents come before what is in them
        if (auto p = folders.find (f.getParentDirectory().getFullPathName()); p != folders.end())
            addFolder (*p->second, Item::Type::folder, f, {});

    Item* elsewhere = nullptr;
    for (auto& s : c.songs)
    {
        Item* parent = nullptr;
        if (auto p = folders.find (s.folder.getFullPathName()); s.folder != File() && p != folders.end())
            parent = p->second;
        else if (s.folder != File())
            continue; // its folder has only just gone
        else if (elsewhere == nullptr)
            root->addSubItem (parent = elsewhere = new Item (*this, Item::Type::elsewhere, "*", "Other songs", {}, {}));
        else
            parent = elsewhere;
        parent->addSubItem (new Item (*this, Item::Type::song, s.id, s.name, s.info, s.folder));
        for (TreeViewItem* p = parent; p != nullptr && p != root.get(); p = p->getParentItem())
            ++counts[static_cast<Item*> (p)];
    }
    for (auto [item, count] : counts)
        item->info = String (count);

    std::function<void (Item&)> restore = [&] (Item& i)
    {
        if (! i.isSong() && ! i.key.isEmpty())
            i.setOpenness (isOpen (i.key, i.type != Item::Type::folder) ? TreeViewItem::Openness::opennessOpen : TreeViewItem::Openness::opennessClosed);
        for (int n = 0; n < i.getNumSubItems(); ++n)
            restore (*static_cast<Item*> (i.getSubItem (n)));
    };
    restore (*root);
    auto* r = root.release();
    tree->setRootItem (r);

    StringArray still;
    for (auto& key : selection)
        if (auto* item = find (r, key))
        {
            item->setSelected (true, false, dontSendNotification);
            still.add (key);
        }
    selection = still;
    tree->getViewport()->setViewPosition (scroll);
    repaint();
    if (onSelectionChange) onSelectionChange(); // what is selected may have changed too, such as having been split
}

LibraryView::Item* LibraryView::find (TreeViewItem* from, const String& key)
{
    if (from == nullptr)
        return nullptr;
    if (auto* item = static_cast<Item*> (from); item->key == key && key.isNotEmpty())
        return item;
    for (int i = 0; i < from->getNumSubItems(); ++i)
        if (auto* found = find (from->getSubItem (i), key))
            return found;
    return nullptr;
}

StringArray LibraryView::getSelectedSongs() const
{
    StringArray s;
    for (auto& key : selection)
        if (auto* i = find (tree->getRootItem(), key); i != nullptr && i->isSong())
            s.add (key);
    return s;
}

Array<File> LibraryView::getSelectedFolders() const
{
    Array<File> f;
    for (auto& key : selection)
        if (auto* i = find (tree->getRootItem(), key); i != nullptr && i->type == Item::Type::folder)
            f.add (i->folder);
    return f;
}

File LibraryView::getCurrentFolder() const
{
    if (! selection.isEmpty())
        if (auto* i = find (tree->getRootItem(), selection[0]); i != nullptr && i->folder != File())
            return i->folder;
    return contents.root;
}

void LibraryView::select (const StringArray& keys)
{
    selection = keys;
    for (auto& key : keys)
    {
        // A path's own folders are known even before it is listed.
        if (contents.root != File() && File::isAbsolutePath (key) && File (key).isAChildOf (contents.root))
            for (auto f = File (key).getParentDirectory(); f != contents.root; f = f.getParentDirectory())
                toggled.insert (f.getFullPathName());
    }
    saveOpenness();
    if (canShow())
        show (Contents (contents));
    selection = keys;
    if (auto at = keys.isEmpty() ? std::nullopt : findRow (keys[0]); at && ! tree->getBounds().reduced (0, 20).contains (*at))
        tree->getViewport()->setViewPosition (0, jmax (0, tree->getViewport()->getViewPositionY() + at->y - tree->getHeight() / 2));
}

void LibraryView::setFolderOpen (const File& f, bool open)
{
    if (auto* i = find (tree->getRootItem(), f.getFullPathName()))
        i->setOpen (open);
}

void LibraryView::pathChanged (const File& from, const File& to)
{
    const auto was = from.getFullPathName();
    auto moved = [&] (const String& s)
    {
        return s == was || s.startsWith (was + File::getSeparatorString()) ? to.getFullPathName() + s.substring (was.length()) : s;
    };
    for (auto& s : selection)
        s = moved (s);
    std::set<String> t;
    for (auto& s : toggled)
        t.insert (moved (s));
    toggled = t;
    saveOpenness();
}

std::optional<Point<int>> LibraryView::findRow (const String& key) const
{
    auto* i = find (tree->getRootItem(), key);
    if (i == nullptr || ! i->areAllParentsOpen())
        return {};
    return tree->getPosition() + i->getItemPosition (true).getTopLeft() + Point<int> (20, i->getItemHeight() / 2);
}

void LibraryView::resized()
{
    tree->setBounds (getLocalBounds());
    if (auto* r = tree->getRootItem())
        r->treeHasChanged(); // names may need more or fewer lines
}

void LibraryView::paint (Graphics& g)
{
    if (contents.root != File() || ! contents.songs.empty())
        return;
    g.setColour (look::quiet);
    g.setFont (look::font (13.5f));
    g.drawFittedText ("Choose your import folder to see every song in it, with its subfolders.", getLocalBounds().reduced (8).removeFromTop (60), Justification::topLeft, 3);
}
