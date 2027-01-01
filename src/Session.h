#pragma once
#include "Instruments.h"
#include "Matching.h"
#include <deque>
#include <juce_cryptography/juce_cryptography.h>

/** A song that has been decoded into the app's audio library. */
struct Song
{
    juce::String name;
    juce::File wav;
    double length = 0;
};

/** The open project: everything the interface does to tracks and clips goes through here. */
class Session
{
public:
    Session();
    ~Session();

    te::Engine engine;
    std::unique_ptr<te::Edit> edit;
    juce::File projectFile;
    std::function<void()> onChange;      // tracks or clips changed
    std::function<void()> onEditSwapped; // a different project is now open

    // Projects
    void newProject();
    bool openProject (const juce::File&, juce::String& error);
    bool saveProject (const juce::File&);
    bool hasUnsavedChanges() const;

    // Audio library
    static juce::File getLibraryFolder();
    /** Decodes any supported file to one WAV. Playback and separation both read that WAV,
        because different MP3 decoders start the same file at different points. Safe on any thread. */
    static std::optional<Song> importAudio (const juce::File&, juce::String& error);
    /** The song, if this file was imported before. Quick: it doesn't read the audio. */
    static std::optional<Song> findImported (const juce::File&);
    /** Makes findImported recognise a file that was moved or renamed. */
    static void rememberPlace (const juce::File& source, const Song&);
    /** A song that is already in the library, from its decoded WAV. */
    static std::optional<Song> loadSong (const juce::File& wav);
    static juce::String getImportWildcard();
    std::vector<Song> getSongsInProject() const;

    // Arranging
    /** Puts the song on a track of its own, exactly as it was recorded. */
    te::AudioTrack* addSong (const Song&, double startSeconds);
    /** Puts the parts on their own tracks, in place of every clip that used the song. */
    void replaceWithParts (const Song&, const juce::Array<juce::File>& parts, double startIfUnused = 0);
    void addParts (const Song&, const juce::Array<juce::File>& parts, double startSeconds);

    // Tempo and key matching
    /** How an audio clip relates to the project. */
    struct Match
    {
        bool followsTempo = false, followsKey = false;
        int extraSemitones = 0;         // what the person asked for on top of the key
        double speed = 1.0;             // what the clip plays at now
        int semitones = 0;
    };
    Match getMatch (te::Clip&) const;
    /** The recording a clip was made from, whatever speed it plays at now. */
    static juce::File getOriginal (te::Clip&);
    /** The decoded song that a recording belongs to: itself, or the song it is a part of. */
    static juce::File songOf (const juce::File& original);

    /** Adds a song (no parts given) or its parts in the project's tempo and key, with its first bar on the beat
        nearest the start. An empty project takes on the song's tempo and key instead. */
    void addMatched (const Song&, const juce::Array<juce::File>& parts, double startSeconds, std::function<void (te::EditItemID firstClip)> done = {});
    void setMatch (const std::vector<te::EditItemID>&, std::function<void (Match&)> edit);
    /** Saves a correction, and moves and stretches the song's clips to suit. */
    void correct (const juce::File& songWav, const SongInfo&);
    int getKey() const;                 // as in SongInfo, -1 when none is chosen
    void setKey (int);
    /** The speed that brings a song to the project's tempo. Half and double time count as matching. */
    double speedFor (const SongInfo&, double projectBpm) const;
    /** Deletes stretched audio that no project has used for a month. Opening a project makes what it needs again. */
    static void tidyLibrary();
    bool isMatching() const             { return ! waiting.empty(); }
    std::function<void (bool busy, juce::String error)> onMatching;
    void moveClips (const std::vector<te::EditItemID>&, double deltaSeconds, int trackDelta);
    void trimClip (te::EditItemID, bool leftEdge, double newTime);
    void cutClips (const std::vector<te::EditItemID>&, double timeSeconds);
    std::vector<te::EditItemID> repeatClips (const std::vector<te::EditItemID>&);
    void deleteClips (const std::vector<te::EditItemID>&);
    void setClipGain (const std::vector<te::EditItemID>&, float db);
    void setClipFade (const std::vector<te::EditItemID>&, bool fadeIn, double seconds);
    void deleteTrack (te::AudioTrack&);
    void undo();
    void redo();

    // New parts
    /** Adds a track that plays the instrument, with an empty pattern on it. */
    te::EditItemID addInstrument (Instrument, double startSeconds);
    te::EditItemID addPattern (te::AudioTrack&, double startSeconds);
    /** The stretch of beats that repeats for as long as the clip lasts. */
    void setPatternLength (te::EditItemID, double beats);
    /** Everything after this can be undone in one go. */
    void startStep();
    /** Plays one note straight away, until stopPreview. */
    void preview (te::EditItemID clip, int pitch, int velocity);
    void stopPreview (te::EditItemID clip);

    te::Clip* getClip (te::EditItemID) const;
    te::WaveAudioClip* getAudioClip (te::EditItemID) const;
    te::MidiClip* getPattern (te::EditItemID) const;
    juce::Array<te::AudioTrack*> getTracks() const;

    double getBpm() const;
    void setBpm (double);
    double getBeatLength() const    { return 60.0 / getBpm(); }

    /** Writes the whole mix to a file: an MP3 when its name ends in .mp3, and a WAV otherwise. The callback gets an empty string on success, and how many
        dB the mix had to be turned down to avoid distortion. */
    void exportMix (const juce::File&, std::function<void (juce::String error, float turnedDownDb)> finished);
    bool isExporting() const        { return exportHandle != nullptr; }

    static juce::String partName (const juce::File& part);

private:
    std::shared_ptr<te::EditRenderer::Handle> exportHandle;
    void changed();
    void adopt (std::unique_ptr<te::Edit>, const juce::File&);
    te::MidiClip* insertPattern (te::AudioTrack&, Instrument, double startSeconds);
    void insertParts (const Song&, const juce::Array<juce::File>& parts, double startSeconds);

    /** A change that needs some audio stretched first. Everything it changes becomes one undo step, made once the audio
        is ready. It is worked out afresh at that point, because the project may have been edited in the meantime. */
    struct Change
    {
        std::function<std::vector<stretching::Recipe>()> needs;
        std::function<void()> apply;
        int attempts = 0;
    };
    void make (Change);
    void runNextChange();
    void render (std::vector<stretching::Recipe>, std::function<void (bool ok)> done);
    std::vector<te::WaveAudioClip*> getAudioClips() const;
    struct Target { te::WaveAudioClip* clip; Match match; stretching::Recipe recipe; };
    std::vector<Target> targetsFor (double bpm, int key, const std::function<void (te::WaveAudioClip&, Match&)>& edit = {}) const;
    static stretching::Recipe recipeFor (const juce::File& original, const Match&);
    void retune (const Target&);
    void putOnBeat (te::WaveAudioClip&, const SongInfo&, double grid);
    void setMatchOf (te::WaveAudioClip&, const juce::File& original, const Match&);
    void restoreMissing();
    std::deque<Change> waiting;
    bool rendering = false;
    std::atomic<bool> stopRendering { false };
    juce::ThreadPool renderers { juce::jlimit (1, 4, juce::SystemStats::getNumCpus() - 1) };
    te::WaveAudioClip* insertClip (te::AudioTrack&, const juce::String& name, const juce::File&, te::ClipPosition);
    JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
};
