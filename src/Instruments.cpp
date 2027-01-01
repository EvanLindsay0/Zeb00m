#include "Instruments.h"

using namespace juce;

//==============================================================================
namespace
{
    constexpr double drumRate = 44100.0;

    /** Small building blocks for the drum sounds, which are generated rather than recorded. */
    struct Noise
    {
        explicit Noise (int seed) : random (seed) {}
        float operator()()  { return random.nextFloat() * 2.0f - 1.0f; }
        Random random;
    };

    struct Filter
    {
        static Filter lowPass (double hz, double q = 0.707)     { return Filter (IIRCoefficients::makeLowPass (drumRate, hz, q)); }
        static Filter highPass (double hz, double q = 0.707)    { return Filter (IIRCoefficients::makeHighPass (drumRate, hz, q)); }
        static Filter bandPass (double hz, double q)            { return Filter (IIRCoefficients::makeBandPass (drumRate, hz, q)); }
        float operator() (float x)                              { return f.processSingleSampleRaw (x); }
        IIRFilter f;
    private:
        explicit Filter (const IIRCoefficients& c)              { f.setCoefficients (c); }
    };

    float decay (double t, double seconds)      { return (float) std::exp (-t * 6.9 / seconds); } // down 60 dB after this long
    float attack (double t, double seconds)     { return (float) jmin (1.0, t / seconds); }

    std::unique_ptr<Sample> make (int pitch, double seconds, float peak, double width, std::function<float (double t)> tone)
    {
        auto s = std::make_unique<Sample>();
        s->rootPitch = pitch;
        s->rate = drumRate;
        s->gain = 0.7f; // leaves room for the song underneath
        s->length = (int) (seconds * drumRate);
        std::vector<float> mono ((size_t) s->length);
        float top = 1e-6f;
        for (int i = 0; i < s->length; ++i)
        {
            auto left = s->length - i;
            mono[(size_t) i] = tone (i / drumRate) * (float) jmin (1.0, left / (drumRate * 0.01));
            top = jmax (top, std::abs (mono[(size_t) i]));
        }
        // Panned a little, so the kit isn't one point in the middle.
        const auto l = (float) jmin (1.0, 1.0 - width), r = (float) jmin (1.0, 1.0 + width);
        s->data.malloc (s->length * 2);
        for (int i = 0; i < s->length; ++i)
        {
            auto v = mono[(size_t) i] / top * peak * 32767.0f;
            s->data[i * 2] = (int16) roundToInt (v * l);
            s->data[i * 2 + 1] = (int16) roundToInt (v * r);
        }
        return s;
    }

    /** Detuned square waves, the classic way to fake metal. */
    struct Metal
    {
        float operator()()
        {
            static constexpr double hz[] { 263.0, 400.0, 421.0, 474.0, 587.0, 845.0 };
            float v = 0;
            for (size_t i = 0; i < std::size (hz); ++i)
            {
                phase[i] = std::fmod (phase[i] + hz[i] * 1.52 / drumRate, 1.0);
                v += phase[i] < 0.5 ? 1.0f : -1.0f;
            }
            return v / 6.0f;
        }
        double phase[6] {};
    };

    std::unique_ptr<Sample> makeDrum (int pitch)
    {
        switch (pitch)
        {
            case 36: // kick: a sine that falls quickly from a click to a deep thump
            {
                auto phase = std::make_shared<double> (0.0);
                auto noise = std::make_shared<Noise> (1);
                auto click = std::make_shared<Filter> (Filter::lowPass (4500));
                return make (pitch, 0.55, 0.9f, 0.0, [=] (double t)
                {
                    *phase += (50.0 + 115.0 * std::exp (-t * 38.0) + 190.0 * std::exp (-t * 230.0)) / drumRate;
                    auto body = (float) std::sin (MathConstants<double>::twoPi * *phase) * decay (t, 0.52);
                    return std::tanh (1.7f * body) + 0.35f * (*click) ((*noise)()) * decay (t, 0.018);
                });
            }
            case 38: // snare: two drum tones under a burst of bright noise
            {
                auto noise = std::make_shared<Noise> (2);
                auto hp = std::make_shared<Filter> (Filter::highPass (1400));
                auto lp = std::make_shared<Filter> (Filter::lowPass (9500));
                return make (pitch, 0.35, 0.75f, 0.0, [=] (double t)
                {
                    auto bend = 1.0 + 0.4 * std::exp (-t * 90.0);
                    auto tone = std::sin (MathConstants<double>::twoPi * 186.0 * bend * t) * 0.75 + std::sin (MathConstants<double>::twoPi * 331.0 * bend * t) * 0.4;
                    auto rattle = (*lp) ((*hp) ((*noise)()));
                    return (float) tone * decay (t, 0.16) + rattle * (0.75f * decay (t, 0.27) + 0.5f * decay (t, 0.05));
                });
            }
            case 39: // clap: a few bursts very close together, then a short room
            {
                auto noise = std::make_shared<Noise> (3);
                auto bp = std::make_shared<Filter> (Filter::bandPass (1250, 1.1));
                auto hp = std::make_shared<Filter> (Filter::highPass (600));
                return make (pitch, 0.35, 0.7f, -0.12, [=] (double t)
                {
                    float e = 0.32f * decay (jmax (0.0, t - 0.03), 0.28) * (t > 0.03 ? 1.0f : 0.0f);
                    for (auto at : { 0.0, 0.0105, 0.0205, 0.0305 })
                        if (t >= at)
                            e = jmax (e, decay (t - at, at > 0.03 ? 0.07 : 0.035));
                    return (*hp) ((*bp) ((*noise)())) * e;
                });
            }
            case 42: // closed hat
            case 46: // open hat
            {
                const bool open = pitch == 46;
                auto metal = std::make_shared<Metal>();
                auto noise = std::make_shared<Noise> (4);
                auto hp = std::make_shared<Filter> (Filter::highPass (5400, 0.9));
                auto hp2 = std::make_shared<Filter> (Filter::highPass (4800));
                return make (pitch, open ? 0.6 : 0.12, open ? 0.42f : 0.4f, 0.22, [=] (double t)
                {
                    return (*hp2) ((*hp) ((*metal)() + 0.45f * (*noise)())) * decay (t, open ? 0.55 : 0.085) * attack (t, 0.0005);
                });
            }
            case 45: // low tom
            case 50: // high tom
            {
                const double hz = pitch == 45 ? 98.0 : 165.0;
                auto phase = std::make_shared<double> (0.0);
                auto noise = std::make_shared<Noise> (5);
                auto lp = std::make_shared<Filter> (Filter::lowPass (2500));
                return make (pitch, 0.6, 0.75f, pitch == 45 ? 0.25 : -0.25, [=] (double t)
                {
                    *phase += hz * (1.0 + 0.55 * std::exp (-t * 26.0)) / drumRate;
                    return (float) (std::sin (MathConstants<double>::twoPi * *phase) + 0.18 * std::sin (MathConstants<double>::twoPi * *phase * 1.59)) * decay (t, 0.5)
                             + 0.4f * (*lp) ((*noise)()) * decay (t, 0.04);
                });
            }
            default: // crash
            {
                auto metal = std::make_shared<Metal>();
                auto noise = std::make_shared<Noise> (6);
                auto hp = std::make_shared<Filter> (Filter::highPass (3200));
                auto top = std::make_shared<Filter> (Filter::lowPass (14000));
                return make (pitch, 2.2, 0.5f, -0.2, [=] (double t)
                {
                    auto hiss = (*noise)();
                    return (*top) ((*hp) (0.35f * (*metal)() + hiss)) * (0.6f * decay (t, 2.1) + 0.4f * decay (t, 0.35)) * attack (t, 0.001);
                });
            }
        }
    }

    std::unique_ptr<Sample> loadPianoNote (const String& resource, int pitch)
    {
        int size = 0;
        auto* bytes = BinaryData::getNamedResource (resource.toRawUTF8(), size);
        OggVorbisAudioFormat format;
        std::unique_ptr<AudioFormatReader> reader (format.createReaderFor (new MemoryInputStream (bytes, (size_t) size, false), true));
        if (reader == nullptr)
            return {};

        AudioBuffer<float> audio (2, (int) reader->lengthInSamples);
        reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);

        // The recordings start with up to 20 ms of near silence, which would make every note late.
        const auto quiet = audio.getMagnitude (0, audio.getNumSamples()) * 0.015f;
        int first = 0;
        while (first < audio.getNumSamples() && std::abs (audio.getSample (0, first)) < quiet && std::abs (audio.getSample (1, first)) < quiet)
            ++first;
        first = jmax (0, first - (int) (reader->sampleRate * 0.001));

        auto s = std::make_unique<Sample>();
        s->rootPitch = pitch;
        s->rate = reader->sampleRate;
        s->length = audio.getNumSamples() - first;
        s->gain = 0.9f;
        const auto fadeOut = (int) s->rate;
        const auto fadeIn = (int) (s->rate * 0.001);
        s->data.malloc (s->length * 2);
        for (int i = 0; i < s->length; ++i)
        {
            auto g = jmin (1.0f, (float) (s->length - i) / (float) fadeOut, (float) i / (float) fadeIn) * 32767.0f;
            for (int ch = 0; ch < 2; ++ch)
                s->data[i * 2 + ch] = (int16) jlimit (-32767, 32767, roundToInt (audio.getSample (ch, first + i) * g));
        }
        return s;
    }
}

SoundBank::SoundBank()
{
    for (auto& d : drumKit)
        drums.add (makeDrum (d.pitch).release());

    for (int pitch = lowestPianoPitch; pitch <= highestPianoPitch; pitch += 3)
        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
            if (String (BinaryData::originalFilenames[i]) == String (pitch).paddedLeft ('0', 3) + ".ogg")
                if (auto s = loadPianoNote (BinaryData::namedResourceList[i], pitch))
                    piano.add (s.release());
    jassert (piano.size() == 30);
}

const Sample* SoundBank::find (Instrument instrument, int pitch) const
{
    auto& from = instrument == Instrument::drums ? drums : piano;
    const Sample* best = nullptr;
    for (auto* s : from)
        if (best == nullptr || std::abs (s->rootPitch - pitch) < std::abs (best->rootPitch - pitch))
            best = s;
    return instrument == Instrument::drums && best != nullptr && best->rootPitch != pitch ? nullptr : best;
}

//==============================================================================
const char* InstrumentPlugin::xmlTypeName = "zeb00mInstrument";

InstrumentPlugin::InstrumentPlugin (te::PluginCreationInfo info)
    : Plugin (info), instrument (state["sound"].toString() == "drums" ? Instrument::drums : Instrument::piano)
{
}

InstrumentPlugin::~InstrumentPlugin()   { notifyListenersOfDeletion(); }

ValueTree InstrumentPlugin::createState (Instrument i)
{
    return te::createValueTree (te::IDs::PLUGIN, te::IDs::type, xmlTypeName, "sound", i == Instrument::drums ? "drums" : "piano");
}

Instrument InstrumentPlugin::on (const te::Track& t)
{
    for (auto p : t.pluginList)
        if (auto i = dynamic_cast<InstrumentPlugin*> (p))
            return i->instrument;
    return Instrument::none;
}

int InstrumentPlugin::getNumPlaying()
{
    const ScopedLock sl (lock);
    return (int) std::count_if (voices.begin(), voices.end(), [] (auto& v) { return v.sample != nullptr; });
}

void InstrumentPlugin::initialise (const te::PluginInitialisationInfo&)
{
    const ScopedLock sl (lock);
    stopAll();
}

void InstrumentPlugin::reset()
{
    const ScopedLock sl (lock);
    stopAll();
}

void InstrumentPlugin::stopAll()
{
    for (auto& v : voices)
        v.sample = nullptr;
}

void InstrumentPlugin::release (int pitch, double seconds)
{
    for (auto& v : voices)
        if (v.sample != nullptr && v.pitch == pitch)
            v.fade = jmin (v.fade, (float) std::exp (-6.9 / (seconds * sampleRate)));
}

void InstrumentPlugin::start (int pitch, float velocity)
{
    auto* s = bank->find (instrument, pitch);
    if (s == nullptr)
        return;

    if (instrument == Instrument::piano)    release (pitch, 0.15);
    else if (pitch == 42)                   release (46, 0.03); // closing the hat stops the open one

    auto* v = &voices[0];
    for (auto& other : voices)
    {
        if (other.sample == nullptr) { v = &other; break; }
        if (other.age < v->age)      v = &other;
    }

    *v = {};
    v->sample = s;
    v->pitch = pitch;
    v->age = ++counter;
    v->step = s->rate / sampleRate * (instrument == Instrument::piano ? std::pow (2.0, (pitch - s->rootPitch) / 12.0) : 1.0);
    v->gain = s->gain * std::pow (velocity / 0.8f, 1.6f) / 32768.0f;
    if (instrument == Instrument::piano && velocity < 0.8f) // softly played strings are duller, not just quieter
        v->smoothing = (float) (1.0 - std::exp (-MathConstants<double>::twoPi * (900.0 + 14000.0 * velocity * velocity) / sampleRate));
}

void InstrumentPlugin::handle (const MidiMessage& m)
{
    if (m.isNoteOn())
        start (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff() && instrument == Instrument::piano && m.getNoteNumber() < 90) // the top strings have no dampers
        release (m.getNoteNumber(), 0.45);
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        for (auto& v : voices)
            release (v.pitch, 0.05);
}

void InstrumentPlugin::render (AudioBuffer<float>& out, int from, int count)
{
    if (count <= 0)
        return;
    auto* left = out.getWritePointer (0, from);
    auto* right = out.getNumChannels() > 1 ? out.getWritePointer (1, from) : nullptr;

    for (auto& v : voices)
    {
        if (v.sample == nullptr)
            continue;
        const auto* d = v.sample->data.get();
        const int last = v.sample->length - 3;
        for (int i = 0; i < count; ++i)
        {
            const int n = (int) v.position;
            if (n >= last || v.envelope < 0.0005f)
            {
                v.sample = nullptr;
                break;
            }
            const auto f = (float) (v.position - n);
            auto read = [&] (int ch)
            {
                const float a = d[jmax (0, n - 1) * 2 + ch], b = d[n * 2 + ch], c = d[(n + 1) * 2 + ch], e = d[(n + 2) * 2 + ch];
                return b + 0.5f * f * (c - a + f * (2.0f * a - 5.0f * b + 4.0f * c - e + f * (3.0f * (b - c) + e - a)));
            };
            v.lastL += v.smoothing * (read (0) - v.lastL);
            v.lastR += v.smoothing * (read (1) - v.lastR);
            const auto g = v.gain * v.envelope;
            if (right != nullptr)
            {
                left[i] += v.lastL * g;
                right[i] += v.lastR * g;
            }
            else
                left[i] += 0.5f * (v.lastL + v.lastR) * g;
            v.envelope *= v.fade;
            v.position += v.step;
        }
    }
}

void InstrumentPlugin::applyToBuffer (const te::PluginRenderContext& c)
{
    if (c.destBuffer == nullptr)
        return;

    const ScopedLock sl (lock);
    int done = 0;
    if (c.bufferForMidiMessages != nullptr)
    {
        if (c.bufferForMidiMessages->isAllNotesOff)
            for (auto& v : voices)
                release (v.pitch, 0.05);

        for (auto& m : *c.bufferForMidiMessages)
        {
            auto at = jlimit (done, c.bufferNumSamples, roundToInt (m.getTimeStamp() * sampleRate));
            render (*c.destBuffer, c.bufferStartSample + done, at - done);
            done = at;
            handle (m);
        }
    }
    render (*c.destBuffer, c.bufferStartSample + done, c.bufferNumSamples - done);
}
