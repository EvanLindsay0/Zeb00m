#pragma once
#include <JuceHeader.h>

namespace te = tracktion;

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
    static juce::String getImportWildcard();
    std::vector<Song> getSongsInProject() const;

    // Arranging
    te::AudioTrack* addSong (const Song&, double startSeconds);
    /** Puts the parts on their own tracks, in place of every clip that used the song. */
    void replaceWithParts (const Song&, const juce::Array<juce::File>& parts);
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

    te::WaveAudioClip* getClip (te::EditItemID) const;
    juce::Array<te::AudioTrack*> getTracks() const;

    double getBpm() const;
    void setBpm (double);
    double getBeatLength() const    { return 60.0 / getBpm(); }

    /** Writes the whole mix to a WAV file. The callback gets an empty string on success, and how many
        dB the mix had to be turned down to avoid distortion. */
    void exportWav (const juce::File&, std::function<void (juce::String error, float turnedDownDb)> finished);
    bool isExporting() const        { return exportHandle != nullptr; }

    static juce::String partName (const juce::File& part);

private:
    std::shared_ptr<te::EditRenderer::Handle> exportHandle;
    void startStep();
    void changed();
    void adopt (std::unique_ptr<te::Edit>, const juce::File&);
    te::WaveAudioClip* insertClip (te::AudioTrack&, const juce::String& name, const juce::File&, te::ClipPosition);
    JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
};
