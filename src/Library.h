#pragma once
#include "Session.h"
#include <set>

/** What is in the import folder and everything below it. */
struct FolderContents
{
    struct Found { juce::File file; juce::int64 size = 0, modified = 0; std::optional<Song> song; };
    bool exists = false;
    std::vector<juce::File> folders;
    std::vector<Found> files;

    /** Safe on any thread. Files in the skip list aren't looked up among the songs imported before. */
    static FolderContents read (const juce::File& root, const std::set<juce::String>& skipLookup, const std::atomic<bool>& stop);
};

/** The song list: the import folder as a tree, then the songs that came from somewhere else. */
class LibraryView : public juce::Component
{
public:
    struct Row { juce::String id, name, info; juce::File folder; }; // no folder: it came from somewhere else
    struct Contents { juce::File root; bool rootFound = false; std::vector<juce::File> folders; std::vector<Row> songs; };

    explicit LibraryView (juce::PropertiesFile&);
    ~LibraryView() override;

    void show (const Contents&);
    /** False while the mouse is holding something in the list, when its rows must stay put. */
    bool canShow() const;

    juce::StringArray getSelectedSongs() const;
    juce::Array<juce::File> getSelectedFolders() const;
    /** The one folder the selection points at: a chosen folder, the one a chosen song is in, or the import folder. */
    juce::File getCurrentFolder() const;
    /** Takes song ids and folder paths, and opens the folders they are in. Anything not listed yet is selected once it is. */
    void select (const juce::StringArray&);
    /** Keeps what was open and selected after a folder or song changes its path. */
    void pathChanged (const juce::File& from, const juce::File& to);
    /** Where a song or folder is on the screen, or nothing when a closed folder hides it. */
    std::optional<juce::Point<int>> findRow (const juce::String& idOrPath) const;
    void setFolderOpen (const juce::File&, bool);

    std::function<void()> onSelectionChange, onDoubleClick, onMenu;
    /** The selected songs and folders were dropped on a folder. */
    std::function<void (const juce::File&)> onDropInFolder;
    /** They are being held over a folder. The picture that follows the mouse hides its name. */
    std::function<void (const juce::File&)> onHoverFolder;

    static constexpr const char* dragName = "library";

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    struct Item;
    struct Tree;
    static Item* find (juce::TreeViewItem*, const juce::String& key);
    bool isOpen (const juce::String& key, bool openAtFirst) const   { return (toggled.count (key) > 0) != openAtFirst; }
    void saveOpenness();
    Item* dropTarget() const;

    juce::PropertiesFile& settings;
    std::unique_ptr<Tree> tree;
    juce::StringArray selection;
    std::set<juce::String> toggled; // folders that aren't open or closed the way they start out
    Contents contents;
    bool building = false;
    JUCE_DECLARE_WEAK_REFERENCEABLE (LibraryView)
};
