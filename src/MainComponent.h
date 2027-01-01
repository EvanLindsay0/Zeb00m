#pragma once
#include "Library.h"
#include "NoteEditor.h"
#include "StemSplitter.h"
#include "Timeline.h"
#include "YouTube.h"

class MainComponent : public juce::Component, public juce::DragAndDropContainer, private juce::Timer
{
public:
    explicit MainComponent (juce::PropertiesFile&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    void importFiles (const juce::StringArray&, double startSeconds, bool addToTimeline);
    void openProject (const juce::File&);
    /** Offers to save first when there are unsaved changes, then carries on unless cancelled. */
    void saveIfNeededThen (std::function<void()>);
    juce::String getTitle() const;
    std::function<void()> onTitleChange;

    Session session;
    Timeline timeline { session };
    StemSplitter splitter;
    YouTubePanel youtubePanel;
    void showYouTube (bool);
    NoteEditor notes { session };
    void addInstrument (Instrument);

    // The library. These change the real folders on disk. Each returns what went wrong, or nothing.
    LibraryView library;
    juce::String createFolder (const juce::File& parent, const juce::String& name);
    juce::String renameFolder (const juce::File&, const juce::String& name);
    juce::String deleteEmptyFolder (const juce::File&);
    juce::String moveToFolder (const juce::StringArray& songs, const juce::Array<juce::File>& folders, const juce::File& target);
    void addFromLibrary (const juce::StringArray& songs, double startSeconds);

private:
    /** A song in the list: a file in the import folder, or one from somewhere else that has been decoded. */
    struct Entry
    {
        juce::File source;
        std::optional<Song> song;
        juce::String name;
        juce::int64 size = -1, modified = -1;
        bool settled = true, inFolder = false;
        juce::String id() const     { return inFolder ? source.getFullPathName() : song ? song->wav.getFullPathName() : juce::String(); }
    };

    juce::PropertiesFile& settings;
    std::vector<Entry> entries;
    juce::ThreadPool decoder { 1 };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String status;
    double progress = -1;
    bool working = false;
    int tick = 0;

    look::TransportButton rewind { look::TransportButton::Shape::toStart }, play { look::TransportButton::Shape::play };
    juce::TextButton undo { "Undo" }, redo { "Redo" }, newButton { "New" }, open { "Open" },
                     save { "Save" }, exportButton { "Export" }, audio { "Audio" }, zoomIn { "+" }, zoomOut { "-" }, zoomFit { "Fit" };
    juce::Label position, tempoLabel { {}, "Tempo" };
    juce::TextEditor tempo;
    juce::Label keyLabel { {}, "Key" };
    juce::ComboBox key;
    juce::ToggleButton matchNew { "Match new songs" };

    juce::TextButton addButton { "Add" }, splitButton { "Split into parts" };
    juce::TextButton importButton { "Import a song" }, folderButton { "Choose import folder" }, newFolderButton { "New folder" }, youtubeButton { "Search YouTube" },
                     drumsButton { "Drum pattern" }, pianoButton { "Piano part" };

    juce::TextButton cut { "Cut at playhead" }, repeat { "Repeat" }, remove { "Delete" };
    juce::Slider gain, fadeIn, fadeOut, pitch;
    juce::ToggleButton followTempo { "Follow project tempo" }, followKey { "Follow project key" };
    juce::Label matchInfo;
    juce::TextButton correct { "Correct..." };
    juce::Label gainLabel { {}, "Clip volume" }, fadeInLabel { {}, "Fade in" }, fadeOutLabel { {}, "Fade out" }, pitchLabel { {}, "Pitch" };
    juce::ProgressBar bar { progress };
    juce::TextButton cancel { "Cancel" };
    juce::TooltipWindow tooltips { this, 500 };

    void timerCallback() override;
    void say (const juce::String&);
    void togglePlay();
    void refreshSelection();
    bool isEditingNotes() const;
    int panelHeight() const;
    void refreshSongs();
    void rebuildLibrary();
    void refreshLibraryButtons();
    void scanImportFolder();
    void showFolder (const juce::File& root, FolderContents);
    void folderChanged (const juce::File& from, const juce::File& to);
    const Entry* findEntry (const juce::String& id) const;
    static bool isSplit (const Song&);
    void showLibraryMenu();
    void askForName (const juce::String& title, const juce::String& name, const juce::String& button, std::function<void (const juce::String&)>);
    void askForNewFolder (const juce::File& parent, std::function<void (const juce::File&)> then = {});
    void moveSelection (const juce::File& target);
    void split (const Song&, StemSplitter::Kind);
    void showSplitMenu (const Entry&, juce::Component& button);
    void showPartsMenu (const Song&, juce::Component& button);
    void withSong (const Entry&, std::function<void (const Song&)>);
    /** Runs the action once the song's tempo and key are known. */
    void withInfo (const Song&, std::function<void()>);
    void add (const Song&, const juce::Array<juce::File>& parts, double startSeconds);
    void listenTo (std::vector<Song>);
    void showCorrections();
    juce::String describeMatch (te::Clip&) const;
    te::WaveAudioClip* selectedAudio() const;
    void listSong (const juce::File& source, const Song&);
    juce::File libraryRoot;
    std::vector<juce::File> folders;    // everything below the import folder
    bool rootFound = false, scanning = false, libraryStale = false;
    int folderVersion = 0;              // goes up when the app itself changes a folder, so an older scan is ignored
    juce::uint32 nextScan = 0;
    std::atomic<bool> closing { false };
    juce::ThreadPool scanner { 1 };
    void loadSplitSongs();
    void nudge (double beats);
    void saveProject (std::function<void()> then = {});
    void chooseFile (const juce::String& title, const juce::File& start, const juce::String& pattern, int flags, std::function<void (const juce::File&)>);
    void showAudioSettings();
    void exportMix (const juce::String& extension);
    void applyTempo();
    juce::File startFolder() const;
    juce::Rectangle<int> sidebarArea, panelArea, statusArea, headerArea, addTitleArea;
    JUCE_DECLARE_WEAK_REFERENCEABLE (MainComponent)
};
