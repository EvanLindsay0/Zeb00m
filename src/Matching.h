#pragma once
#include <JuceHeader.h>
#include <optional>

/** What the app worked out about a song by listening to it. Saved next to the decoded song,
    so each song is only analysed once and corrections stick. */
struct SongInfo
{
    double bpm = 0;             // 0 when no beat was found
    double firstBar = 0;        // where a bar starts, in seconds, somewhere in the first bar's worth of the song
    bool steady = false;        // false when the tempo drifts, so one number can't describe it
    int key = -1;               // 0 to 11 for C to B major, 12 to 23 for C to B minor, 24 to 35 for C to B when
                                // it could be either, -1 when unknown
    bool keyIsClear = false;

    double barLength() const            { return bpm > 0 ? 240.0 / bpm : 0; }
    juce::String describe() const;      // "87.5 BPM, E major"

    static juce::String keyName (int key);
    static juce::String bpmText (double bpm);
    /** Semitones, -5 to 6, that bring one key in line with another. A minor key and its relative major count as the same.
        When either could be major or minor, their home notes are lined up instead. */
    static int semitonesBetween (int fromKey, int toKey);

    static SongInfo analyse (const juce::File& wav);
    static std::optional<SongInfo> load (const juce::File& songWav);
    void save (const juce::File& songWav) const;
    /** From the saved file if there is one. Takes a few seconds otherwise. Safe on any thread. */
    static SongInfo get (const juce::File& songWav);
};

/** Speeds sound up or down without changing its pitch, or the other way round. */
namespace stretching
{
    struct Recipe
    {
        juce::File original;
        double speed = 1.0;     // 2 is twice as fast
        int semitones = 0;

        bool changesNothing() const     { return std::abs (speed - 1.0) < 1e-6 && semitones == 0; }
        /** The result, kept in the song's folder so the same change is never worked out twice. */
        juce::File result() const;
        bool isReady() const            { return result().existsAsFile(); }
        bool operator== (const Recipe& o) const { return result() == o.result(); }
    };

    /** Writes the result. The music stays exactly in time however long it is. Safe on any thread. */
    bool make (const Recipe&, const std::atomic<bool>& stop);
}
