#pragma once
#include "NoteEditor.h"
#include "StemSplitter.h"
#include "Timeline.h"
#include "YouTube.h"

class MainComponent : public juce::Component, private juce::Timer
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

private:
    struct SongRow;
    struct Entry { juce::File source; std::optional<Song> song; juce::String name; juce::int64 size = -1; bool settled = true; };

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

    juce::Viewport songView;
    juce::Component songList;
    juce::OwnedArray<SongRow> rows;
    juce::TextButton importButton { "Import a song" }, folderButton { "Choose import folder" }, youtubeButton { "Search YouTube" },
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
    void rebuildSongRows();
    void scanImportFolder();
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
