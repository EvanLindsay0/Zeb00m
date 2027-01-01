#pragma once
#include <JuceHeader.h>

namespace te = tracktion;

enum class Instrument { none, drums, piano };

struct DrumSound { const char* name; int pitch; };

/** The kit, in the order the grid shows it. Pitches follow the General MIDI drum map. */
inline constexpr DrumSound drumKit[] { { "Crash", 49 }, { "High tom", 50 }, { "Low tom", 45 }, { "Open hat", 46 },
                                       { "Closed hat", 42 }, { "Clap", 39 }, { "Snare", 38 }, { "Kick", 36 } };
inline constexpr int numDrums = (int) std::size (drumKit), lowestPianoPitch = 21, highestPianoPitch = 108;

/** One recorded or generated sound, held in memory. */
struct Sample
{
    juce::HeapBlock<juce::int16> data; // interleaved stereo
    int length = 0, rootPitch = 60;
    double rate = 44100.0;
    float gain = 1.0f;
};

/** Every built-in sound. Loaded once and shared by all tracks. */
struct SoundBank
{
    SoundBank();
    const Sample* find (Instrument, int pitch) const;
    juce::OwnedArray<Sample> drums, piano; // drums in drumKit order, piano from low to high
};

/** Plays the built-in drums or piano on a track. Anything else on the track passes through. */
class InstrumentPlugin : public te::Plugin
{
public:
    explicit InstrumentPlugin (te::PluginCreationInfo);
    ~InstrumentPlugin() override;

    static const char* xmlTypeName;
    static juce::ValueTree createState (Instrument);
    static Instrument on (const te::Track&);
    int getNumPlaying();
    Instrument getInstrument() const    { return instrument; }

    juce::String getName() const override                           { return instrument == Instrument::drums ? "Drums" : "Piano"; }
    juce::String getPluginType() override                           { return xmlTypeName; }
    juce::String getSelectableDescription() override                { return getName(); }
    bool isSynth() override                                         { return true; }
    bool takesMidiInput() override                                  { return true; }
    bool takesAudioInput() override                                 { return true; }
    bool producesAudioWhenNoAudioInput() override                   { return true; }
    int getNumOutputChannelsGivenInputs (int) override              { return 2; }
    BusLayout getBusses() const override                            { return BusLayout::singleStereoInOut(); }
    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override                                    {}
    void reset() override;
    void applyToBuffer (const te::PluginRenderContext&) override;

private:
    struct Voice
    {
        const Sample* sample = nullptr;
        int pitch = 0;
        juce::uint32 age = 0;
        double position = 0, step = 1;
        float gain = 0, envelope = 1, fade = 1, smoothing = 1, lastL = 0, lastR = 0;
    };

    juce::SharedResourcePointer<SoundBank> bank;
    const Instrument instrument;
    std::array<Voice, 48> voices;
    juce::CriticalSection lock;
    juce::uint32 counter = 0;

    void handle (const juce::MidiMessage&);
    void start (int pitch, float velocity);
    void release (int pitch, double seconds);
    void stopAll();
    void render (juce::AudioBuffer<float>&, int start, int count);
};
