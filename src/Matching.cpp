#include "Matching.h"
#include <juce_dsp/juce_dsp.h>

#if JUCE_MSVC
 #pragma warning (push, 0)
#else
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wall"
 #pragma GCC diagnostic ignored "-Wextra"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wshadow"
#endif
#include <tracktion_engine/3rd_party/signalsmith-stretch/signalsmith-stretch.h>
#if JUCE_MSVC
 #pragma warning (pop)
#else
 #pragma GCC diagnostic pop
#endif

using namespace juce;

namespace
{
    constexpr double pi2 = MathConstants<double>::twoPi;
    using Curve = std::vector<float>;
    using Phasor = std::complex<double>;

    std::unique_ptr<AudioFormatReader> openWav (const File& f)
    {
        WavAudioFormat wav;
        auto in = f.createInputStream();
        return std::unique_ptr<AudioFormatReader> (in != nullptr ? wav.createReaderFor (in.release(), true) : nullptr);
    }

    /** Mono, at about 22 kHz, which is plenty to hear beats and notes. */
    Curve readMono (const File& f, double& rate)
    {
        auto reader = openWav (f);
        if (reader == nullptr || reader->sampleRate <= 0)
            return {};
        const int thin = jmax (1, roundToInt (reader->sampleRate / 22050.0));
        rate = reader->sampleRate / thin;
        const auto total = jmin (reader->lengthInSamples, (int64) (reader->sampleRate * 60 * 20));
        Curve out;
        out.reserve ((size_t) (total / thin));
        AudioBuffer<float> block (2, 65536 / thin * thin);
        for (int64 pos = 0; pos + block.getNumSamples() <= total || pos < total; pos += block.getNumSamples())
        {
            block.clear();
            reader->read (&block, 0, (int) jmin ((int64) block.getNumSamples(), total - pos), pos, true, true);
            auto *l = block.getReadPointer (0), *r = block.getReadPointer (1);
            for (int i = 0; i + thin <= block.getNumSamples() && pos + i < total; i += thin)
            {
                float sum = 0;
                for (int j = 0; j < thin; ++j)
                    sum += l[i + j] + r[i + j];
                out.push_back (sum / (2.0f * (float) thin));
            }
        }
        return out;
    }

    template <typename Use>
    void eachSpectrum (const Curve& x, int order, int hop, Use&& use)
    {
        const int n = 1 << order;
        dsp::FFT fft (order);
        dsp::WindowingFunction<float> window ((size_t) n, dsp::WindowingFunction<float>::hann, false);
        std::vector<float> buffer ((size_t) n * 2);
        for (size_t start = 0, frame = 0; start + (size_t) n <= x.size(); start += (size_t) hop, ++frame)
        {
            std::fill (buffer.begin(), buffer.end(), 0.0f);
            std::copy_n (x.begin() + (std::ptrdiff_t) start, n, buffer.begin());
            window.multiplyWithWindowingTable (buffer.data(), (size_t) n);
            fft.performFrequencyOnlyForwardTransform (buffer.data(), true);
            use (frame, buffer.data());
        }
    }

    void removeAverage (Curve& c, int width)
    {
        Curve out (c.size());
        double sum = 0;
        const int n = (int) c.size(), half = width / 2;
        for (int i = 0; i < jmin (half, n); ++i)
            sum += c[(size_t) i];
        for (int i = 0; i < n; ++i)
        {
            if (i + half < n)       sum += c[(size_t) (i + half)];
            if (i - half - 1 >= 0)  sum -= c[(size_t) (i - half - 1)];
            out[(size_t) i] = jmax (0.0f, c[(size_t) i] - (float) (sum / (2 * half + 1)));
        }
        c = std::move (out);
    }

    /** How suddenly the sound changes at each moment, over all pitches and for the bass alone. */
    struct Onsets
    {
        static constexpr int order = 10, hop = 256;
        Curve all, low;
        double perSecond = 1, delay = 0;

        Onsets (const Curve& x, double rate)
        {
            constexpr int bands = 40, lowBands = 10, half = 1 << (order - 1);
            perSecond = rate / hop;
            // A hit shows up as soon as it enters the far end of the window.
            delay = ((1 << order) * 0.75 + hop * 0.5) / rate;
            std::array<int, bands + 1> edge {};
            for (int b = 0; b <= bands; ++b)
                edge[(size_t) b] = jlimit (1, half, roundToInt (40.0 * std::pow (250.0, b / (double) bands) / rate * (half * 2)));

            std::vector<std::array<float, bands>> levels;
            float peak = 1e-9f;
            eachSpectrum (x, order, hop, [&] (size_t, const float* s)
            {
                std::array<float, bands> l {};
                for (int b = 0; b < bands; ++b)
                {
                    for (int i = edge[(size_t) b]; i < jmax (edge[(size_t) b] + 1, edge[(size_t) b + 1]); ++i)
                        l[(size_t) b] += s[i];
                    peak = jmax (peak, l[(size_t) b]);
                }
                levels.push_back (l);
            });
            for (auto& l : levels)
                for (auto& v : l)
                    v = std::log1p (100.0f * v / peak);
            for (size_t i = 1; i < levels.size(); ++i)
            {
                float sum = 0, bass = 0;
                for (int b = 0; b < bands; ++b)
                {
                    auto d = jmax (0.0f, levels[i][(size_t) b] - levels[i - 1][(size_t) b]);
                    sum += d;
                    if (b < lowBands) bass += d;
                }
                all.push_back (sum / bands);
                low.push_back (bass / lowBands);
            }
            removeAverage (all, (int) (perSecond / 2));
            removeAverage (low, (int) (perSecond / 2));
        }
    };

    /** How well a curve repeats at a rate, and where in the cycle it peaks. */
    Phasor cycle (const Curve& c, double perSecond, double hz, size_t from = 0, size_t to = ~(size_t) 0)
    {
        to = jmin (to, c.size());
        Phasor sum, turn = std::polar (1.0, -pi2 * hz / perSecond), p = std::polar (1.0, -pi2 * hz / perSecond * (double) from);
        for (auto i = from; i < to; ++i, p *= turn)
            sum += (double) c[i] * p;
        return sum;
    }

    double findTempo (const Curve& c, double perSecond, double& clarity)
    {
        const double total = std::accumulate (c.begin(), c.end(), 0.0);
        clarity = 0;
        if (c.size() < (size_t) (perSecond * 6) || total <= 0)
            return 0;

        // A rough tempo from how alike the song is to itself a beat, two beats and a bar later.
        const auto mean = (float) (total / (double) c.size());
        const auto longest = jmin (c.size() - 1, (size_t) (perSecond * 8.2));
        Curve alike (longest + 1);
        for (size_t lag = 0; lag <= longest; ++lag)
        {
            double sum = 0;
            for (size_t i = 0; i + lag < c.size(); ++i)
                sum += (c[i] - mean) * (c[i + lag] - mean);
            alike[lag] = (float) (sum / (double) (c.size() - lag));
        }
        auto likeness = [&] (double lag)
        {
            auto i = (size_t) lag;
            return i + 1 > longest ? 0.0 : (alike[i] + (alike[i + 1] - alike[i]) * (lag - (double) i)) / jmax (1e-9f, alike[0]);
        };
        double best = -1e9, rough = 0;
        for (double bpm = 60; bpm < 200; bpm += 0.25)
        {
            auto lag = 60.0 * perSecond / bpm;
            auto usual = std::log2 (bpm / 120.0) / 0.9;
            auto score = (likeness (lag) + 0.8 * likeness (lag * 2) + 0.8 * likeness (lag * 4) + 0.5 * likeness (lag * 8)) * std::exp (-0.5 * usual * usual);
            if (score > best)
            {
                best = score;
                rough = bpm;
            }
        }

        // Then the exact tempo: over a whole song even a tiny error makes the beats stop lining up.
        auto lineUp = [&] (double bpm)
        {
            double sum = 0;
            for (int k : { 1, 2, 4 })
                sum += std::abs (cycle (c, perSecond, bpm / 60.0 * k));
            return sum / total;
        };
        const double coarse = jlimit (0.005, 0.1, 6.0 / ((double) c.size() / perSecond));
        double exact = rough;
        for (auto [width, step] : { std::pair<double, double> { 2.0, coarse }, { coarse * 1.5, coarse / 10 }, { coarse / 8, coarse / 100 } })
        {
            const auto centre = exact;
            best = -1;
            for (double b = centre - width; b <= centre + width; b += step)
                if (auto s = lineUp (b); s > best)
                {
                    best = s;
                    exact = b;
                }
        }
        clarity = best;
        return exact;
    }

    /** The spread, in beats, of where the beat falls in different stretches of the song. */
    double wander (const Curve& c, double perSecond, double bpm)
    {
        int strongest = 1;
        double most = 0;
        for (int k : { 1, 2, 4 })
            if (auto s = std::abs (cycle (c, perSecond, bpm / 60.0 * k)); s > most)
            {
                most = s;
                strongest = k;
            }
        const auto piece = (size_t) (perSecond * 10);
        Phasor together;
        double apart = 0;
        for (size_t from = 0; from + piece / 2 < c.size(); from += piece)
        {
            auto p = cycle (c, perSecond, bpm / 60.0 * strongest, from, from + piece);
            together += p;
            apart += std::abs (p);
        }
        auto agreement = jlimit (1e-6, 1.0, std::abs (together) / jmax (1e-9, apart));
        return std::sqrt (-2.0 * std::log (agreement)) / pi2 / strongest;
    }

    /** Folds the curve onto one cycle and returns the time within it where it is strongest. */
    double strongestPoint (const std::function<double (size_t)>& c, size_t count, double perSecond, double length)
    {
        constexpr int steps = 96;
        std::array<double, steps> fold {};
        for (size_t i = 0; i < count; ++i)
        {
            auto p = std::fmod ((double) i / perSecond, length) / length * steps;
            auto a = (int) p;
            fold[(size_t) (a % steps)] += c (i) * (1.0 - (p - a));
            fold[(size_t) ((a + 1) % steps)] += c (i) * (p - a);
        }
        auto smooth = [&] (int i)
        {
            double s = 0;
            for (int j = -3; j <= 3; ++j)
                s += fold[(size_t) ((i + j + steps) % steps)] * (4 - std::abs (j));
            return s;
        };
        int best = 0;
        for (int i = 1; i < steps; ++i)
            if (smooth (i) > smooth (best))
                best = i;
        auto l = smooth ((best + steps - 1) % steps), m = smooth (best), r = smooth ((best + 1) % steps);
        auto between = l + r < 2 * m ? 0.5 * (l - r) / (l - 2 * m + r) : 0.0;
        return std::fmod ((best + between + steps) / steps * length, length);
    }

    using Chroma = std::array<double, 12>;

    /** How much of each of the twelve notes sounds, for each moment. */
    std::vector<Chroma> findNotes (const Curve& x, double rate, double& perSecond)
    {
        constexpr int order = 13, hop = 2048, n = 1 << order;
        perSecond = rate / hop;
        struct Peak { size_t frame; double pitch, weight; };
        std::vector<Peak> peaks;
        size_t frames = 0;
        const int lowest = jmax (2, (int) (60.0 / rate * n)), highest = jmin (n / 2 - 2, (int) (2000.0 / rate * n));
        Phasor tuning;
        eachSpectrum (x, order, hop, [&] (size_t frame, const float* s)
        {
            frames = frame + 1;
            for (int i = lowest; i < highest; ++i)
                if (s[i] > s[i - 1] && s[i] >= s[i + 1] && s[i] > 1e-4f)
                {
                    auto bend = (double) (s[i - 1] - 2 * s[i] + s[i + 1]);
                    auto hz = (i + (bend < 0 ? jlimit (-0.5, 0.5, 0.5 * (s[i - 1] - s[i + 1]) / bend) : 0.0)) * rate / n;
                    auto pitch = 69.0 + 12.0 * std::log2 (hz / 440.0);
                    auto weight = std::sqrt ((double) s[i]);
                    peaks.push_back ({ frame, pitch, weight });
                    tuning += weight * std::polar (1.0, pi2 * pitch);
                }
        });
        // Not every recording is tuned to the same A.
        const auto off = std::arg (tuning) / pi2;
        std::vector<Chroma> notes (frames);
        for (auto& p : peaks)
            notes[p.frame][(size_t) ((((int) std::lround (p.pitch - off)) % 12 + 12) % 12)] += p.weight;
        for (auto& c : notes)
            if (auto sum = std::accumulate (c.begin(), c.end(), 0.0); sum > 0)
                for (auto& v : c)
                    v /= sum;
        return notes;
    }

    int findKey (const std::vector<Chroma>& notes, bool& clear)
    {
        // How much each step of the scale is used in typical music (Temperley's figures).
        constexpr Chroma major { 5, 2, 3.5, 2, 4.5, 4, 2, 4.5, 2, 3.5, 1.5, 4 }, minor { 5, 2, 3.5, 4.5, 2, 4, 2, 4.5, 3.5, 2, 1.5, 4 };
        clear = false;
        Chroma sum {};
        for (auto& c : notes)
            for (size_t i = 0; i < 12; ++i)
                sum[i] += c[i];
        if (std::accumulate (sum.begin(), sum.end(), 0.0) <= 0)
            return -1;

        std::array<double, 24> fit {};
        for (int k = 0; k < 24; ++k)
        {
            auto& typical = k < 12 ? major : minor;
            auto meanA = std::accumulate (sum.begin(), sum.end(), 0.0) / 12, meanB = std::accumulate (typical.begin(), typical.end(), 0.0) / 12;
            double ab = 0, aa = 0, bb = 0;
            for (int i = 0; i < 12; ++i)
            {
                auto a = sum[(size_t) ((i + k) % 12)] - meanA, b = typical[(size_t) i] - meanB;
                ab += a * b; aa += a * a; bb += b * b;
            }
            fit[(size_t) k] = ab / std::sqrt (jmax (1e-12, aa * bb));
        }
        const auto best = (int) (std::max_element (fit.begin(), fit.end()) - fit.begin());
        double rival = -1, otherHome = -1;
        for (int k = 0; k < 24; ++k)
        {
            if (SongInfo::semitonesBetween (k, best) != 0)  rival = jmax (rival, fit[(size_t) k]);
            if (k % 12 != best % 12)                        otherHome = jmax (otherHome, fit[(size_t) k]);
        }
        clear = fit[(size_t) best] > 0.45 && fit[(size_t) best] - rival > 0.06;

        // Plenty of pop and rap slides between major and minor while never leaving its home note.
        const auto twin = fit[(size_t) ((best + 12) % 24)];
        if (fit[(size_t) best] > 0.4 && fit[(size_t) best] - twin < 0.12 && fit[(size_t) best] - otherHome > 0.1)
        {
            clear = true;
            return 24 + best % 12;
        }
        return best;
    }

    double wrap (double v, double length)   { v = std::fmod (v, length); return v < 0 ? v + length : v; }
}

//==============================================================================
SongInfo SongInfo::analyse (const File& wav)
{
    SongInfo info;
    double rate = 0;
    auto sound = readMono (wav, rate);
    if (sound.size() < (size_t) 16384)
        return info;

    double notesPerSecond = 1;
    auto notes = findNotes (sound, rate, notesPerSecond);
    info.key = findKey (notes, info.keyIsClear);

    Onsets onsets (sound, rate);
    double clarity = 0;
    info.bpm = findTempo (onsets.all, onsets.perSecond, clarity);
    if (info.bpm <= 0 || clarity < 0.12)
    {
        info.bpm = 0;
        return info;
    }
    info.steady = wander (onsets.all, onsets.perSecond, info.bpm) < 0.06;

    // Most music is made at a round tempo. Use it when the whole song stays within 15 ms of it.
    const auto seconds = (double) sound.size() / rate;
    for (double round : { std::round (info.bpm), std::round (info.bpm * 2) / 2, std::round (info.bpm * 10) / 10 })
        if (std::abs (round - info.bpm) / info.bpm * seconds < 0.015)
        {
            info.bpm = round;
            break;
        }

    // The beat is where hits pile up, with bass counting extra. The bar starts on the beat with the
    // most bass hits and the biggest changes of harmony.
    const auto beat = 60.0 / info.bpm;
    auto hits = [&] (size_t i) { return (double) onsets.all[i] + 2.0 * onsets.low[i]; };
    const auto phase = strongestPoint (hits, onsets.all.size(), onsets.perSecond, beat);
    std::array<double, 4> bass {}, harmony {};
    const auto reach = (int) std::ceil (0.05 * onsets.perSecond);
    int count = 0;
    for (double t = phase; t < seconds - beat; t += beat, ++count)
    {
        const auto at = (int) std::lround (t * onsets.perSecond);
        float most = 0;
        for (int i = jmax (0, at - reach); i <= at + reach && i < (int) onsets.low.size(); ++i)
            most = jmax (most, onsets.low[(size_t) i]);
        bass[(size_t) (count % 4)] += most;

        Chroma before {}, after {};
        const auto now = (t + onsets.delay) * notesPerSecond, window = beat * notesPerSecond;
        auto add = [&] (Chroma& c, double from, double to)
        {
            for (int i = jmax (0, (int) std::lround (from)); i < jmin ((int) notes.size(), jmax ((int) std::lround (from) + 1, (int) std::lround (to))); ++i)
                for (size_t k = 0; k < 12; ++k)
                    c[k] += notes[(size_t) i][k];
        };
        const auto half = 8192.0 / rate / 2 * notesPerSecond; // each moment is the middle of a long window
        add (before, now - window - half, now - half);
        add (after, now - half, now + window - half);
        double ab = 0, aa = 1e-9, bb = 1e-9;
        for (size_t k = 0; k < 12; ++k)
        {
            ab += before[k] * after[k]; aa += before[k] * before[k]; bb += after[k] * after[k];
        }
        harmony[(size_t) (count % 4)] += 1.0 - ab / std::sqrt (aa * bb);
    }
    const auto sumBass = jmax (1e-9, std::accumulate (bass.begin(), bass.end(), 0.0)), sumHarmony = jmax (1e-9, std::accumulate (harmony.begin(), harmony.end(), 0.0));
    int first = 0;
    for (int i = 1; i < 4; ++i)
        if (bass[(size_t) i] / sumBass + harmony[(size_t) i] / sumHarmony > bass[(size_t) first] / sumBass + harmony[(size_t) first] / sumHarmony)
            first = i;
    info.firstBar = wrap (phase + first * beat + onsets.delay, info.barLength());
    return info;
}

std::optional<SongInfo> SongInfo::load (const File& songWav)
{
    auto v = JSON::parse (songWav.getSiblingFile ("song-info.json"));
    if (! v.isObject() || (int) v["version"] != 1)
        return {};
    SongInfo i;
    i.bpm = v["bpm"];
    i.firstBar = v["firstBar"];
    i.steady = v["steady"];
    i.key = jlimit (-1, 35, (int) v["key"]);
    i.keyIsClear = v["keyIsClear"];
    if (! (i.bpm >= 0 && i.bpm < 1000))
        return {};
    return i;
}

void SongInfo::save (const File& songWav) const
{
    DynamicObject::Ptr o = new DynamicObject();
    o->setProperty ("version", 1);
    o->setProperty ("bpm", bpm);
    o->setProperty ("firstBar", firstBar);
    o->setProperty ("steady", steady);
    o->setProperty ("key", key);
    o->setProperty ("keyIsClear", keyIsClear);
    songWav.getSiblingFile ("song-info.json").replaceWithText (JSON::toString (var (o.get())));
}

SongInfo SongInfo::get (const File& songWav)
{
    if (auto known = load (songWav))
        return *known;
    auto info = analyse (songWav);
    info.save (songWav);
    return info;
}

String SongInfo::keyName (int key)
{
    if (key < 0 || key > 35)
        return {};
    static const char* const majors[] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    static const char* const minors[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B" };
    if (key >= 24)
        return majors[key - 24];
    return key < 12 ? String (majors[key]) + " major" : String (minors[key - 12]) + " minor";
}

String SongInfo::bpmText (double bpm)
{
    auto s = String (bpm, 2);
    return s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
}

String SongInfo::describe() const
{
    StringArray s;
    if (bpm > 0)   s.add ((steady ? "" : "about ") + (steady ? bpmText (bpm) : String (roundToInt (bpm))) + " BPM");
    if (key >= 0)  s.add (key < 24 ? keyName (key) + (keyIsClear ? "" : "?") : "key of " + keyName (key));
    return s.joinIntoString (", ");
}

int SongInfo::semitonesBetween (int from, int to)
{
    if (from < 0 || to < 0)
        return 0;
    auto asMajor = [] (int k) { return k < 12 ? k : (k - 12 + 3) % 12; };
    auto d = from >= 24 || to >= 24 ? (to % 12 - from % 12 + 12) % 12 : ((asMajor (to) - asMajor (from)) % 12 + 12) % 12;
    return d > 6 ? d - 12 : d;
}

//==============================================================================
File stretching::Recipe::result() const
{
    if (changesNothing())
        return original;
    auto name = original.getFileNameWithoutExtension(), folder = String();
    auto home = original.getParentDirectory();
    if (name != "song")
    {
        folder = home.getFileName() + "-"; // a part, one folder further down than its song
        home = home.getParentDirectory();
    }
    return home.getChildFile ("matched").getChildFile (folder + name + " x" + String (speed, 6) + (semitones >= 0 ? " +" : " ") + String (semitones) + ".wav");
}

namespace
{
    /** Presents part of a block of audio the way the stretcher reads and writes it. */
    struct Channels
    {
        AudioBuffer<float>& buffer;
        float* operator[] (int c) const     { return buffer.getWritePointer (c); }
    };
}

bool stretching::make (const Recipe& r, const std::atomic<bool>& stop)
{
    if (r.isReady())
        return true;
    auto reader = openWav (r.original);
    if (reader == nullptr || reader->lengthInSamples <= 0 || r.speed <= 0)
        return false;
    const auto target = r.result();
    if (target.getParentDirectory().createDirectory().failed())
        return false;

    const int channels = jlimit (1, 2, (int) reader->numChannels);
    signalsmith::stretch::SignalsmithStretch<float> stretch (1);
    stretch.presetDefault (channels, (float) reader->sampleRate);
    stretch.setTransposeSemitones ((float) r.semitones, (float) (8000.0 / reader->sampleRate));

    TemporaryFile temp (target);
    {
        std::unique_ptr<OutputStream> out = temp.getFile().createOutputStream();
        std::unique_ptr<AudioFormatWriter> writer;
        if (out != nullptr)
            writer = WavAudioFormat().createWriterFor (out, AudioFormatWriterOptions().withSampleRate (reader->sampleRate)
                                                                .withNumChannels (channels).withBitsPerSample (24));
        if (writer == nullptr)
            return false;

        auto fetch = [&] (AudioBuffer<float>& b, int64 from, int count)
        {
            b.setSize (2, jmax (1, count), false, false, true);
            b.clear();
            reader->read (&b, 0, count, from, true, true); // silence past the end
        };

        AudioBuffer<float> in, done;
        const int lead = stretch.outputSeekLength ((float) r.speed);
        fetch (in, 0, lead);
        stretch.outputSeek (Channels { in }, lead);

        // Where to read is worked out from the start each time, so rounding never adds up to a drift.
        const auto length = (int64) std::llround ((double) reader->lengthInSamples / r.speed);
        int64 read = 0;
        for (int64 made = 0; made < length;)
        {
            if (stop)
                return false;
            const auto now = (int) jmin ((int64) 4096, length - made);
            const auto upTo = (int64) std::llround ((double) (made + now) * r.speed);
            const auto count = (int) (upTo - read);
            fetch (in, lead + read, count);
            done.setSize (2, now, false, false, true);
            stretch.process (Channels { in }, count, Channels { done }, now);
            // Stretching can push peaks slightly over full scale.
            for (int c = 0; c < channels; ++c)
                FloatVectorOperations::clip (done.getWritePointer (c), done.getReadPointer (c), -1.0f, 1.0f, now);
            if (! writer->writeFromAudioSampleBuffer (done, 0, now))
                return false;
            made += now;
            read = upTo;
        }
    }
    return temp.overwriteTargetFileWithTemporary();
}
