#pragma once
#include "Session.h"

/** Runs Demucs as a separate program to split a song into parts.
    The first use installs Demucs into the app's own folder. */
class StemSplitter : private juce::Thread
{
public:
    enum class Kind { best, withPianoAndGuitar };

    StemSplitter() : juce::Thread ("Separation") {}
    ~StemSplitter() override    { cancel(); }

    /** Callbacks arrive on the message thread. Progress is 0 to 1, or -1 when it isn't known. */
    std::function<void (juce::String, double)> onProgress;
    std::function<void (Song, juce::Array<juce::File>, juce::String error)> onFinished;

    bool isBusy() const         { return busy; }
    bool start (const Song&, Kind);
    void cancel();

    static juce::Array<juce::File> findParts (const Song&, Kind);
    static bool isInstalled();

    /** Every song in the library that has been split, newest first. */
    static std::vector<Song> findSplitSongs();
    /** Puts the parts in Documents\Zeb00m\Separated songs, under readable names, and returns their folder.
        Does nothing if they are already there. Safe on any thread. */
    static juce::File saveReadableCopies (const Song&, Kind, juce::String& error);
    /** The folder from saveReadableCopies, if it still exists. */
    static juce::File getSavedFolder (const Song&, Kind);
    /** True even if the person has deleted the folder since, so it isn't brought back unasked. */
    static bool wasSaved (const Song&, Kind);

private:
    void run() override;
    bool install (juce::String& error);
    bool runProgram (const juce::StringArray&, const std::function<void (const juce::String&)>& onLine, juce::String& error);
    void report (const juce::String&, double);

    Song song;
    Kind kind = Kind::best;
    std::atomic<bool> busy { false };
    JUCE_DECLARE_WEAK_REFERENCEABLE (StemSplitter)
};
