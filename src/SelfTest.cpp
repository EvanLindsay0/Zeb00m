#include "SelfTest.h"
#include "MainComponent.h"
#include <iostream>

using namespace juce;

namespace
{
    int failures = 0;

    double getOriginalSpeed (Session& s, int track)     { return s.getMatch (*s.getTracks()[track]->getClips()[0]).speed; }

    void check (bool ok, const String& what)
    {
        std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
        if (! ok) ++failures;
    }

    bool waitFor (const std::function<bool()>& done, double seconds)
    {
        auto end = Time::getMillisecondCounterHiRes() + seconds * 1000.0;
        while (! done())
        {
            if (Time::getMillisecondCounterHiRes() > end)
                return false;
            MessageManager::getInstance()->runDispatchLoopUntil (20);
        }
        return true;
    }

    AudioBuffer<float> read (const File& f, double& rate)
    {
        AudioFormatManager m;
        m.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (m.createReaderFor (f));
        AudioBuffer<float> b;
        if (r != nullptr)
        {
            rate = r->sampleRate;
            b.setSize (2, (int) r->lengthInSamples);
            r->read (&b, 0, b.getNumSamples(), 0, true, true);
        }
        return b;
    }

    /** How much of a is left after taking b away, in dB. Very negative means they match. */
    double difference (const AudioBuffer<float>& a, const AudioBuffer<float>& b, int from, int count, int shift = 0)
    {
        double d = 0, e = 1e-12;
        count = jmin (count, a.getNumSamples() - from, b.getNumSamples() - from - shift);
        for (int i = from; i < from + count; ++i)
        {
            auto x = (double) a.getSample (0, i), y = (double) b.getSample (0, i + shift);
            d += (x - y) * (x - y);
            e += x * x;
        }
        return 10.0 * std::log10 (jmax (1e-12, d) / e);
    }

    bool exportTo (Session& s, const File& f)
    {
        bool done = false;
        String error;
        s.exportMix (f, [&] (String e, float) { done = true; error = e; });
        if (! waitFor ([&] { return done; }, 240) || error.isNotEmpty())
            std::cout << "  export: " << (error.isEmpty() ? String ("timed out") : error) << std::endl;
        return done && error.isEmpty() && f.existsAsFile();
    }

    void click (Component& c, Point<int> from, Point<int> to, int modifiers = ModifierKeys::leftButtonModifier)
    {
        auto event = [&] (Point<int> at)
        {
            return MouseEvent (Desktop::getInstance().getMainMouseSource(), at.toFloat(), ModifierKeys (modifiers), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                               &c, &c, Time(), from.toFloat(), Time(), 1, at != from);
        };
        c.mouseDown (event (from));
        if (to != from)
            c.mouseDrag (event (to));
        c.mouseUp (event (to));
    }

    /** The loudest level in a stretch of audio. */
    float loudest (const AudioBuffer<float>& b, double rate, double from, double to)
    {
        auto a = jlimit (0, b.getNumSamples(), (int) (from * rate)), z = jlimit (a, b.getNumSamples(), (int) (to * rate));
        return b.getMagnitude (a, z - a);
    }

    /** How strongly one frequency is present. */
    double strength (const AudioBuffer<float>& b, double rate, double from, double hz)
    {
        double re = 0, im = 0;
        const int n = (int) (rate * 0.4), start = (int) (from * rate);
        for (int i = 0; i < n && start + i < b.getNumSamples(); ++i)
        {
            auto w = 0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / n);
            auto p = MathConstants<double>::twoPi * hz * i / rate;
            re += w * b.getSample (0, start + i) * std::cos (p);
            im += w * b.getSample (0, start + i) * std::sin (p);
        }
        return std::sqrt (re * re + im * im);
    }

    void screenshot (Component&, const File&);

    /** A made-up song with a known tempo, first bar and key: a low knock on each beat, loudest on the first of the
        bar, under chords that change every bar. */
    void writeSong (const File& f, double bpm, double firstBar, int root, bool minor, double seconds)
    {
        const double rate = 44100.0, beat = 60.0 / bpm;
        AudioBuffer<float> b (2, (int) (seconds * rate));
        b.clear();
        auto add = [&] (double at, double length, double hz, double level, double fall)
        {
            const int start = (int) std::lround (at * rate);
            for (int i = 0; i < (int) (length * rate) && start + i < b.getNumSamples(); ++i)
                b.addSample (0, start + i, (float) (level * std::sin (MathConstants<double>::twoPi * hz * i / rate) * std::exp (-i / rate * fall)
                                                          * jmin (1.0, i / 40.0) * jmin (1.0, (length * rate - i) / 400.0)));
        };
        const int steps[2][4] = { { 0, 7, 9, 5 }, { 0, 8, 3, 10 } };
        for (int n = 0; firstBar + n * beat < seconds; ++n)
        {
            add (firstBar + n * beat, 0.12, 70.0, n % 4 == 0 ? 0.6 : 0.35, 30.0);
            if (n % 4 == 0)
                for (int note : { 0, minor ? ((n / 4) % 4 == 0 ? 3 : 4) : ((n / 4) % 4 == 2 ? 3 : 4), 7 })
                    add (firstBar + n * beat, beat * 4, 440.0 * std::pow (2.0, (60 + root + steps[minor][(n / 4) % 4] + note - 69) / 12.0), 0.06, 0.5);
        }
        b.copyFrom (1, 0, b, 0, 0, b.getNumSamples());
        f.deleteFile();
        std::unique_ptr<OutputStream> out = f.createOutputStream();
        WavAudioFormat().createWriterFor (out, AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24))
            ->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    /** How far the knocks are from a steady beat, in ms: the average, and the worst change along the way. */
    std::pair<double, double> knocksOffBeat (const AudioBuffer<float>& b, double rate, double first, double beat, double until)
    {
        // Keep the low knock, drop the chords, and find the middle of each burst.
        std::vector<double> off;
        for (double t = first; t < until; t += beat)
        {
            double sum = 0, moment = 0;
            for (int i = (int) ((t - 0.08) * rate); i < (int) ((t + 0.16) * rate); i += 20)
            {
                double re = 0, im = 0;
                for (int j = -660; j < 660; j += 4)
                    if (i + j >= 0 && i + j < b.getNumSamples())
                    {
                        auto w = 0.5 + 0.5 * std::cos (MathConstants<double>::pi * j / 660.0), x = (double) b.getSample (0, i + j);
                        re += w * x * std::cos (MathConstants<double>::twoPi * 70.0 * j / rate);
                        im += w * x * std::sin (MathConstants<double>::twoPi * 70.0 * j / rate);
                    }
                auto e = re * re + im * im;
                sum += e;
                moment += e * (i / rate - t);
            }
            if (sum > 0) off.push_back (moment / sum * 1000.0);
        }
        if (off.size() < 16)
            return { 1e9, 1e9 };
        auto average = [&] (size_t from, size_t to) { return std::accumulate (off.begin() + (long) from, off.begin() + (long) to, 0.0) / (double) (to - from); };
        auto lowest = 1e9, highest = -1e9;
        for (size_t i = 0; i + 8 <= off.size(); i += 8)
        {
            lowest = jmin (lowest, average (i, i + 8));
            highest = jmax (highest, average (i, i + 8));
        }
        return { average (0, off.size()), highest - lowest };
    }

    void testMatching (MainComponent& app, const File& out)
    {
        std::cout << "Tempo and key matching" << std::endl;
        auto& s = app.session;
        String error;
        double rate = 0;
        auto folder = out.getChildFile ("matching");
        folder.createDirectory();
        struct Known { const char* name; double bpm, firstBar; int root; bool minor; double seconds; };
        const Known a { "Song in C at 100.wav", 100, 0.5, 0, false, 40 }, b { "Song in E minor at 92.wav", 92, 1.25, 4, true, 150 };
        std::vector<Song> songs;
        for (auto& k : { a, b })
        {
            writeSong (folder.getChildFile (k.name), k.bpm, k.firstBar, k.root, k.minor, k.seconds);
            auto song = Session::importAudio (folder.getChildFile (k.name), error);
            check (song.has_value(), "import " + String (k.name));
            if (! song)
                return;
            auto info = SongInfo::get (song->wav);
            check (std::abs (info.bpm - k.bpm) < 0.01 && info.steady, "tempo heard: " + SongInfo::bpmText (info.bpm));
            check (std::abs (info.firstBar - k.firstBar) < 0.015, "first bar heard at " + String (info.firstBar, 3) + " s");
            check (SongInfo::semitonesBetween (info.key, k.minor ? 12 + k.root : k.root) == 0 && info.keyIsClear, "key heard: " + SongInfo::keyName (info.key));
            songs.push_back (*song);
        }
        auto clip = [&] (int track) { return s.getAudioClip (s.getTracks()[track]->getClips()[0]->itemID); };
        auto start = [&] (int track) { return clip (track)->getPosition().getStart().inSeconds(); };
        auto settle = [&] { return waitFor ([&] { return ! s.isMatching(); }, 120); };
        auto barAt = [&] (int track, const Known& k) { return start (track) - clip (track)->getPosition().getOffset().inSeconds() + k.firstBar / s.getMatch (*clip (track)).speed; };
        auto onGrid = [&] (double t, double grid) { return std::abs (t / grid - std::round (t / grid)) * grid < 0.02; };

        s.newProject();
        s.addMatched (songs[0], {}, 0.0);
        check (s.getTracks().size() == 1 && std::abs (s.getBpm() - 100) < 0.01 && SongInfo::semitonesBetween (s.getKey(), 0) == 0, "the first song sets the project's tempo and key");
        check (getOriginalSpeed (s, 0) == 1.0 && clip (0)->getSourceFileReference().getFile() == songs[0].wav && onGrid (barAt (0, a), 2.4), "it plays untouched, with its bars on the grid");

        s.addMatched (songs[1], {}, 0.0);
        check (settle() && s.getTracks().size() == 2, "a second song is added");
        if (s.getTracks().size() != 2)
            return;
        auto m = s.getMatch (*clip (1));
        check (std::abs (m.speed - 100.0 / 92.0) < 1e-4 && onGrid (barAt (1, b), 2.4), "it is sped up to fit, with its bars on the grid");
        check (m.semitones == SongInfo::semitonesBetween (16, 0), "and moved " + String (m.semitones) + " semitones into the project's key");

        // What counts is the sound: every knock on the beat from the first to the last, and the notes where they should be.
        auto soundOf = [&] (const String& name)
        {
            s.getTracks()[0]->setMute (true);
            exportTo (s, out.getChildFile (name));
            s.getTracks()[0]->setMute (false);
            return read (out.getChildFile (name), rate);
        };
        auto sound = soundOf ("matched.wav");
        auto original = read (songs[1].wav, rate);
        auto plain = knocksOffBeat (original, rate, b.firstBar, 60.0 / 92.0, 148.0);
        auto matched = knocksOffBeat (sound, rate, barAt (1, b), 0.6, 130.0);
        std::cout << "  knocks: as recorded " << plain.first << " ms, matched " << matched.first << " ms, drift " << matched.second << " ms" << std::endl;
        check (std::abs (matched.first - plain.first) < 8.0 && matched.second < 6.0, "every beat lands on the project's beat, from start to end");
        const auto second = barAt (1, b) + 0.3;
        check (strength (sound, rate, second, 440.0 * std::pow (2.0, (64 + m.semitones - 69) / 12.0)) > 4 * strength (sound, rate, second, 440.0 * std::pow (2.0, (64 - 69) / 12.0)), "the notes really moved");

        // Clips, songs and drums all follow the tempo box together, in one undo step.
        app.addInstrument (Instrument::drums);
        const auto beats = barAt (1, b) / s.getBeatLength(), length = clip (1)->getPosition().getLength().inSeconds();
        s.setBpm (110);
        check (settle() && std::abs (s.getBpm() - 110) < 0.01, "change the tempo");
        check (std::abs (barAt (1, b) / s.getBeatLength() - beats) < 0.02 && std::abs (clip (1)->getPosition().getLength().inSeconds() - length * 100 / 110) < 0.01
                 && std::abs (getOriginalSpeed (s, 0) - 1.1) < 1e-4 && onGrid (barAt (0, a), 240.0 / 110), "songs stay on the same beats");
        s.undo();
        check (std::abs (s.getBpm() - 100) < 0.01 && getOriginalSpeed (s, 0) == 1.0 && clip (0)->getSourceFileReference().getFile() == songs[0].wav
                 && std::abs (barAt (1, b) / s.getBeatLength() - beats) < 0.02, "one undo puts everything back");

        s.setKey (2);
        check (settle() && s.getMatch (*clip (0)).semitones == 2 && s.getMatch (*clip (1)).semitones == SongInfo::semitonesBetween (16, 2), "a new project key moves the songs");
        s.undo();
        check (s.getMatch (*clip (0)).semitones == 0 && SongInfo::semitonesBetween (s.getKey(), 0) == 0, "undo that");

        s.setMatch ({ clip (1)->itemID }, [] (Session::Match& x) { x.followsTempo = false; x.followsKey = false; });
        check (settle() && clip (1)->getSourceFileReference().getFile() == songs[1].wav, "a clip can go back to how it was recorded");
        s.moveClips ({ clip (1)->itemID }, 0.23, 0);
        s.setMatch ({ clip (1)->itemID }, [] (Session::Match& x) { x.followsTempo = true; });
        check (settle() && std::abs (getOriginalSpeed (s, 1) - 100.0 / 92.0) < 1e-4 && onGrid (barAt (1, b), 0.6), "and follow again, back on the beat");

        s.cutClips ({ clip (1)->itemID }, 24.0);
        auto back = s.getTracks()[1]->getClips()[1]->itemID;
        s.setBpm (90);
        settle();
        auto p = s.getClip (back)->getPosition();
        check (std::abs (p.getStart().inSeconds() - 24.0 * 100 / 90) < 0.01 && onGrid (p.getStart().inSeconds() - p.getOffset().inSeconds() + b.firstBar * 92 / 90, 60.0 / 90), "both halves of a cut clip follow");

        app.timeline.select ({ clip (1)->itemID });
        app.timeline.zoomToFit();
        screenshot (app, out.getChildFile ("5-matching.png"));

        auto project = folder.getChildFile ("matched.zeb");
        s.saveProject (project);
        auto made = clip (1)->getSourceFileReference().getFile();
        s.newProject();
        made.deleteFile();
        check (s.openProject (project, error) && error.isEmpty() && settle() && made.existsAsFile() && made == clip (1)->getSourceFileReference().getFile(), "stretched audio that has gone missing is made again");

        auto info = SongInfo::get (songs[1].wav);
        info.bpm = 184;
        s.correct (songs[1].wav, info);
        check (settle() && std::abs (getOriginalSpeed (s, 1) - 90.0 / 92.0) < 1e-4, "double tempo counts as the same speed");
        info.bpm = 120;
        s.correct (songs[1].wav, info);
        check (settle() && std::abs (getOriginalSpeed (s, 1) - 0.75) < 1e-4, "a corrected tempo is used straight away");
        songs[1].wav.getSiblingFile ("song-info.json").deleteFile();
        s.newProject();
    }

    void testNewParts (MainComponent& app, const File& out)
    {
        std::cout << "New parts" << std::endl;
        auto& s = app.session;
        String error;
        double rate = 0;
        auto pattern = [&] { return app.timeline.selection.empty() ? nullptr : s.getPattern (app.timeline.selection.front()); };
        auto startOf = [&] { return pattern()->getPosition().getStart().inSeconds(); };
        auto endOf = [&] { return pattern()->getPosition().getEnd().inSeconds(); };
        auto numNotes = [&] { return pattern()->getSequence().getNumNotes(); };
        auto at = [&] (double beat, int pitch) { return app.notes.pointFor (beat, pitch); };
        auto tap = [&] (double beat, int pitch) { click (app.notes, at (beat, pitch), at (beat, pitch)); };

        s.newProject();
        app.addInstrument (Instrument::drums);
        check (pattern() != nullptr && app.notes.isVisible() && std::abs (endOf() - 8.0) < 0.001, "a drum pattern is added, selected and opened in the grid");
        if (pattern() == nullptr)
            return;
        for (double b : { 0.1, 2.1 })  tap (b, 36);
        for (double b : { 1.1, 3.1 })  tap (b, 38);
        check (numNotes() == 4, "clicking squares adds hits");
        click (app.notes, at (0.1, 42), at (3.9, 42));
        check (numNotes() == 20, "dragging along a row fills it");
        s.undo();
        check (numNotes() == 4, "one undo takes back the whole drag");
        tap (2.1, 36);
        check (numNotes() == 3, "clicking a hit removes it");
        auto wav = out.getChildFile ("drums.wav");
        check (exportTo (s, wav), "export the drums");
        auto drums = read (wav, rate);
        // 120 beats a minute: kick on 0 s, snares on 0.5 s and 1.5 s, all repeating every 2 s.
        check (loudest (drums, rate, 0.0, 0.03) > 0.3f && loudest (drums, rate, 0.499, 0.53) > 0.2f && loudest (drums, rate, 6.0, 6.03) > 0.3f, "hits sound on the beat and repeat");
        check (loudest (drums, rate, 0.9, 1.4) < 0.01f && loudest (drums, rate, 2.4, 2.498) < 0.05f, "and are silent in between");

        auto id = app.timeline.selection.front();
        s.trimClip (id, false, 16.0);
        check (std::abs (endOf() - 16.0) < 0.001, "pulling the edge repeats the pattern for longer");
        s.trimClip (id, true, 2.5);
        check (std::abs (startOf() - 2.5) < 0.001 && std::abs (pattern()->getPosition().getOffset().inSeconds() - 0.5) < 0.001, "pulling the front edge keeps the beat in place");
        s.trimClip (id, true, 1.5);
        check (std::abs (pattern()->getPosition().getOffset().inSeconds() - 1.5) < 0.001, "and can go back out again");
        s.trimClip (id, true, 0.0);
        s.setBpm (100.0);
        check (std::abs (endOf() - 19.2) < 0.001 && numNotes() == 3, "a new tempo moves the pattern with the beat");
        s.undo();
        check (std::abs (endOf() - 16.0) < 0.001, "undo the tempo");
        s.cutClips ({ id }, 3.0);
        check (s.getTracks()[0]->getClips().size() == 2, "cut a pattern");
        check (exportTo (s, wav), "export it");
        auto cut = read (wav, rate);
        check (loudest (cut, rate, 3.5, 3.53) > 0.2f && loudest (cut, rate, 4.0, 4.03) > 0.3f && loudest (cut, rate, 3.0, 3.4) < 0.1f, "the beat carries on through the cut");
        s.undo();

        app.addInstrument (Instrument::piano);
        check (s.getTracks().size() == 2 && InstrumentPlugin::on (*s.getTracks()[1]) == Instrument::piano, "a piano part gets its own track");
        tap (0.1, 60);
        check (numNotes() == 1 && std::abs (pattern()->getSequence().getNote (0)->getLengthBeats().inBeats() - 1.0) < 0.001, "clicking adds a one-beat note");
        click (app.notes, at (4.05, 64), at (6.0, 64));
        check (numNotes() == 2 && std::abs (pattern()->getSequence().getNote (1)->getLengthBeats().inBeats() - 2.0) < 0.001, "dragging sets its length");
        click (app.notes, at (4.5, 64), at (8.5, 61));
        auto moved = pattern()->getSequence().getNote (1);
        check (moved->getNoteNumber() == 61 && std::abs (moved->getStartBeat().inBeats() - 8.0) < 0.001, "dragging a note moves it in time and pitch");
        click (app.notes, at (0.5, 60), at (0.5, 60), ModifierKeys::shiftModifier | ModifierKeys::leftButtonModifier);
        app.notes.loudness.setValue (80, sendNotificationSync);
        check (pattern()->getSequence().getNote (0)->getVelocity() == 80 && moved->getVelocity() == 80, "loudness applies to every selected note");
        s.undo();
        check (pattern()->getSequence().getNote (0)->getVelocity() == 100, "undo the loudness");
        s.getTracks()[0]->setMute (true);
        check (exportTo (s, wav), "export the piano");
        auto piano = read (wav, rate);
        auto hasPitch = [&] (double time, double hz) { return strength (piano, rate, time, hz) > 4.0 * jmax (strength (piano, rate, time, hz * 1.0595), strength (piano, rate, time, hz / 1.0595)); };
        check (hasPitch (0.05, 261.63), "the first note is a middle C");
        check (hasPitch (4.05, 277.18), "the second is a C sharp");
        check (loudest (piano, rate, 0.0, 0.03) > 0.02f && loudest (piano, rate, 2.5, 3.9) < 0.01f, "notes start on time and stop");
        s.getTracks()[0]->setMute (false);

        auto pianoClip = app.timeline.selection.front();
        s.moveClips ({ pianoClip }, 0.0, -1);
        check (s.getTracks()[1]->getClips().size() == 1, "a piano part can't land on the drum track");
        app.timeline.zoomToFit();
        click (app.notes, at (8.2, 61), at (8.2, 61));
        for (auto [beat, pitch] : { std::pair<double, int> { 2.1, 67 }, { 4.1, 65 }, { 4.1, 69 }, { 6.1, 64 } })
            tap (beat, pitch);
        screenshot (app, out.getChildFile ("4-piano.png"));
        auto before = numNotes();
        app.keyPressed (KeyPress (KeyPress::deleteKey));
        check (pattern() != nullptr && numNotes() == before - 1, "Delete removes the selected note, not the whole part");
        s.undo();

        app.timeline.select ({ id });
        click (app.notes, at (0.1, 42), at (3.9, 42));
        screenshot (app, out.getChildFile ("5-drums.png"));
        tap (3.8, 49); // a crash right at the end, which rings past it

        if (s.engine.getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr)
        {
            auto* drumPlugin = s.getTracks()[0]->pluginList.findFirstPluginOfType<InstrumentPlugin>();
            waitFor ([&] { return drumPlugin->getNumPlaying() == 0; }, 5);
            s.preview (id, 49, 100);
            check (waitFor ([&] { return drumPlugin->getNumPlaying() > 0; }, 5), "a hit can be heard as soon as it is placed");
            s.stopPreview (id);
            waitFor ([&] { return drumPlugin->getNumPlaying() == 0; }, 5);
            app.keyPressed (KeyPress (KeyPress::homeKey));
            app.keyPressed (KeyPress (KeyPress::spaceKey));
            check (waitFor ([&] { return drumPlugin->getNumPlaying() > 0; }, 10), "playing the song plays the drums");
            tap (2.1, 39);
            check (s.edit->getTransport().isPlaying() || drumPlugin->getNumPlaying() > 0, "editing doesn't stop the music");
            s.undo();
            if (s.edit->getTransport().isPlaying())
                app.keyPressed (KeyPress (KeyPress::spaceKey));
        }

        auto project = out.getChildFile ("parts.zeb");
        check (exportTo (s, wav), "export both");
        auto first = read (wav, rate);
        check (first.getNumSamples() / rate > 17.0 && first.getNumSamples() / rate < 20.1, "the last notes ring out, " + String (first.getNumSamples() / rate, 2) + " s");
        check (s.saveProject (project), "save");
        s.newProject();
        check (! app.notes.isVisible(), "a new project closes the editor");
        const bool reopened = s.openProject (project, error) && error.isEmpty();
        check (reopened, "reopen " + error);
        check (exportTo (s, wav), "export again");
        auto d = difference (first, read (wav, rate), 0, (int) (rate * 15.0));
        check (d < -80.0, "it sounds the same after reopening (" + String (d, 1) + " dB)");

        // Every drum on its own beat, as something to listen to.
        s.newProject();
        app.addInstrument (Instrument::drums);
        app.notes.length.setSelectedId (2, sendNotificationSync);
        for (int i = 0; i < numDrums; ++i)
            tap (numDrums - 1 - i + 0.1, drumKit[i].pitch);
        s.trimClip (app.timeline.selection.front(), false, 4.0);
        check (exportTo (s, out.getChildFile ("drum-kit.wav")), "export the whole kit");
        auto kit = read (out.getChildFile ("drum-kit.wav"), rate);
        bool all = true;
        for (int i = 0; i < numDrums; ++i)
            all = all && loudest (kit, rate, i * 0.5, i * 0.5 + 0.05) > 0.15f;
        check (all, "all eight drums sound");
        s.newProject();
    }

    void screenshot (Component& c, const File& f)
    {
        waitFor ([] { return false; }, 2.5);
        f.deleteFile();
        FileOutputStream out (f);
        PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds()), out);
    }

    void testLooks (MainComponent& app, const File& wav, const File& out)
    {
        std::cout << "Colours and names" << std::endl;
        auto f = look::font (14.5f, true);
        auto fits = [&] (const String& s) { return GlyphArrangement::getStringWidth (f, s) <= 200.0f; };
        const String spaced = "A song with quite a long name (Official Video)", solid = "Asongwithnospacesinitsveryverylongname";
        auto a = look::wrap (spaced, f, 200, 2), b = look::wrap (solid, f, 200, 2);
        check (a.size() == 2 && fits (a[0]) && fits (a[1]) && a.joinIntoString (" ") == spaced, "a long name goes over two lines, between words");
        check (b.size() == 2 && fits (b[0]) && b.joinIntoString ({}) == solid, "a name without spaces does too");
        check (look::wrap ("Short", f, 200, 2).size() == 1, "a short name stays on one line");

        // One track of each kind, all playing the same sound.
        auto& s = app.session;
        s.newProject();
        auto song = Session::loadSong (wav);
        song->name = "Nemona Battle Theme - Pokemon Scarlet and Violet (Official Soundtrack)";
        s.addSong (*song, 0.0);
        auto parts = out.getChildFile ("kinds").getChildFile ("parts"); // laid out like the app's own folders
        parts.createDirectory();
        wav.copyFileTo (parts.getSiblingFile ("song.wav"));
        parts.getSiblingFile ("name.txt").replaceWithText (song->name);
        Array<File> files;
        for (auto* p : { "vocals", "drums", "bass", "piano", "guitar", "other" })
        {
            files.add (parts.getChildFile (p + String (".wav")));
            wav.copyFileTo (files.getLast());
        }
        s.addParts (*song, files, 0.0);
        std::set<uint32> colours;
        for (auto t : s.getTracks())
            colours.insert (look::forPart (t->getClips()[0]->getName()).getARGB());
        check (colours.size() == 7, "each kind of audio has its own colour");
        const auto size = app.getBounds();
        app.setSize (1360, 900);
        app.timeline.zoomToFit();
        screenshot (app, out.getChildFile ("10-colours.png"));
        app.setBounds (size);
        s.newProject();
    }

    void testLibrary (MainComponent& app, PropertiesFile& settings, const Array<File>& files, const File& out)
    {
        std::cout << "Library" << std::endl;
        auto& lib = app.library;
        auto& s = app.session;
        const auto before = settings.getValue ("importFolder");
        auto root = out.getChildFile ("My import folder");
        root.deleteRecursively(); // left by an earlier run
        auto games = root.getChildFile ("Game music"), deep = games.getChildFile ("Battle"), empty = root.getChildFile ("Empty");
        deep.createDirectory();
        empty.createDirectory();
        auto a = root.getChildFile ("Top.mp3"), b = deep.getChildFile ("Deep.flac"), twin = games.getChildFile ("Same as top.mp3");
        files[0].copyFileTo (a);
        files[1].copyFileTo (b);
        files[0].copyFileTo (twin);
        root.getChildFile ("notes.txt").replaceWithText ("not a song");
        // Folders the app makes for decoded songs: today's, and version 0.1's. The third only looks a little like one.
        auto coded = root.getChildFile ("5a040b3bb2b6aef7f1550b0178f9da14"), older = root.getChildFile ("3fa9c07d51be2264"), mine = root.getChildFile ("20270101");
        for (auto& f : { coded, older, mine })
        {
            f.createDirectory();
            files[0].copyFileTo (f.getChildFile ("song.wav"));
        }

        s.newProject();
        settings.setValue ("importFolder", root.getFullPathName());
        auto listed = [&] (const File& f) { return lib.findRow (f.getFullPathName()).has_value(); };
        check (waitFor ([&] { return listed (a) && listed (empty); }, 15), "the import folder shows its songs and its subfolders, even an empty one");
        check (listed (games) && ! listed (deep) && ! listed (twin), "a subfolder starts closed");
        lib.setFolderOpen (games, true);
        lib.setFolderOpen (deep, true);
        check (listed (deep) && listed (b) && listed (twin), "opening subfolders shows the songs in them, copies of the same song included");
        check (listed (mine) && ! listed (coded) && ! listed (older) && coded.getChildFile ("song.wav").existsAsFile(), "the app's own folders with random letters are left out, and left alone");
        check (! listed (root.getChildFile ("notes.txt")), "files that aren't audio are left out");

        lib.select ({ a.getFullPathName(), b.getFullPathName() });
        app.timeline.itemDropped ({ LibraryView::dragName, &lib, { Timeline::headerWidth, 60 } });
        check (waitFor ([&] { return s.getTracks().size() == 2; }, 60), "songs dropped on the tracks are added");
        check (waitFor ([&] { return listed (a) && listed (b); }, 5) && lib.getSelectedSongs().size() == 2, "and stay listed and selected");

        // A drop with the mouse, aimed at the folder's row.
        auto* tree = dynamic_cast<DragAndDropTarget*> (lib.getChildComponent (0));
        auto drop = [&] (const StringArray& what, const File& on)
        {
            lib.select (what);
            tree->itemDropped ({ LibraryView::dragName, &lib, *lib.findRow (on.getFullPathName()) - lib.getChildComponent (0)->getPosition() });
        };
        drop ({ a.getFullPathName() }, games);
        auto movedA = games.getChildFile ("Top.mp3");
        check (waitFor ([&] { return movedA.existsAsFile(); }, 5) && ! a.exists() && listed (movedA) && ! listed (a), "dropping a song on a folder moves the real file");
        check (Session::findImported (movedA).has_value() && lib.getSelectedSongs()[0] == movedA.getFullPathName(), "it is still the same song, and still selected");

        check (app.createFolder (empty, "  Drum & bass. ").isEmpty() && empty.getChildFile ("Drum & bass").isDirectory() && listed (empty.getChildFile ("Drum & bass")), "a new folder is made and shown");
        auto made = lib.getCurrentFolder();
        check (made == empty.getChildFile ("Drum & bass"), "and selected");
        check (app.createFolder (empty, "drum & bass").isNotEmpty() != File::areFileNamesCaseSensitive(), "a name that is taken is refused");
        for (auto bad : { "", "..", "a/b", "what?" })
            check (app.createFolder (root, bad).isNotEmpty(), "the name \"" + String (bad) + "\" is refused");

        check (app.moveToFolder ({}, { games }, made).isEmpty() && ! games.exists(), "a folder moves with everything in it");
        auto newGames = made.getChildFile ("Game music"), newB = newGames.getChildFile ("Battle").getChildFile ("Deep.flac");
        lib.setFolderOpen (made, true);
        check (listed (newB) && Session::findImported (newB).has_value(), "its songs are still known and its subfolders still open");
        check (app.moveToFolder ({}, { empty }, newGames).isNotEmpty() && empty.isDirectory(), "a folder can't be moved into itself");
        check (app.renameFolder (newGames, "game music").isEmpty() && made.findChildFiles (File::findDirectories, false)[0].getFileName() == "game music", "a folder can be renamed, even just its capitals");
        newGames = made.getChildFile ("game music");
        newB = newGames.getChildFile ("Battle").getChildFile ("Deep.flac");
        check (listed (newB), "and stays open");

        files[1].copyFileTo (made.getChildFile ("Deep.flac"));
        check (app.moveToFolder ({ newB.getFullPathName() }, {}, made).isNotEmpty() && newB.existsAsFile(), "a move never replaces another file");
        check (app.deleteEmptyFolder (made).isNotEmpty() && made.isDirectory(), "a folder with something in it is never deleted");
        check (app.createFolder (root, "Nothing").isEmpty() && app.deleteEmptyFolder (root.getChildFile ("Nothing")).isEmpty() && ! root.getChildFile ("Nothing").exists(), "an empty one can be");

        auto outside = root.getChildFile ("Moved outside the app.flac");
        newB.moveFileTo (root.getChildFile ("Deep.flac"));
        check (waitFor ([&] { return listed (root.getChildFile ("Deep.flac")) && ! listed (newB); }, 15) && Session::findImported (root.getChildFile ("Deep.flac")).has_value(),
               "a song moved in File Explorer is followed");
        root.getChildFile ("Deep.flac").moveFileTo (outside);
        check (waitFor ([&] { return listed (outside); }, 15), "and so is one that was renamed there");

        auto project = out.getChildFile ("library.zeb");
        String error;
        check (s.saveProject (project) && s.openProject (project, error) && error.isEmpty() && s.getTracks().size() == 2, "projects still open after their songs have moved");

        // Something closer to real use, for the picture.
        empty.deleteRecursively();
        for (auto* name : { "Battle", "Towns" }) root.getChildFile ("Pokemon").getChildFile (name).createDirectory();
        root.getChildFile ("Mashup ideas").createDirectory();
        files[0].copyFileTo (root.getChildFile ("Pokemon").getChildFile ("Battle").getChildFile ("Rival theme.mp3"));
        files[1].copyFileTo (root.getChildFile ("Mashup ideas").getChildFile ("A song with a really long name that does not fit (remastered).flac"));
        waitFor ([&] { return listed (root.getChildFile ("Mashup ideas")); }, 15);
        for (auto* name : { "Pokemon", "Pokemon/Battle", "Mashup ideas" }) lib.setFolderOpen (root.getChildFile (name), true);
        waitFor ([&] { return listed (root.getChildFile ("Pokemon/Battle/Rival theme.mp3")); }, 15);
        lib.select ({ root.getChildFile ("Pokemon/Battle/Rival theme.mp3").getFullPathName() });
        screenshot (app, out.getChildFile ("7-library.png"));
        auto size = app.getBounds();
        app.setSize (1120, 620);
        screenshot (app, out.getChildFile ("7-library-small.png"));
        app.setBounds (size);

        settings.setValue ("importFolder", before);
        check (waitFor ([&] { return listed (files[0]); }, 15) && ! listed (root), "another import folder can be chosen");
        s.newProject();
    }

    /** Stands in for YouTube's search, so the tests need no key. */
    struct PretendYouTube : Thread
    {
        PretendYouTube() : Thread ("Pretend YouTube")     { listener.createListener (0, "127.0.0.1"); startThread(); }
        ~PretendYouTube() override                        { signalThreadShouldExit(); listener.close(); stopThread (5000); }
        String address() const                            { return "http://127.0.0.1:" + String (listener.getBoundPort()); }

        void run() override
        {
            while (! threadShouldExit())
            {
                std::unique_ptr<StreamingSocket> s (listener.waitForNextConnection());
                if (s == nullptr)
                    continue;
                String request;
                char c[1024];
                while (! request.contains ("\r\n\r\n") && s->waitUntilReady (true, 3000) == 1)
                {
                    auto n = s->read (c, sizeof (c), false);
                    if (n <= 0) break;
                    request += String::fromUTF8 (c, n);
                }
                const bool rightKey = request.containsIgnoreCase ("X-Goog-Api-Key: good-key\r\n");
                keyInAddress = keyInAddress || request.upToFirstOccurrenceOf ("\r\n", false, false).contains ("-key");
                String status = "200 OK", body;
                if (! rightKey)
                {
                    const bool used = request.containsIgnoreCase ("used-up-key");
                    status = used ? "403 Forbidden" : "400 Bad Request";
                    body = used ? R"({"error":{"code":403,"errors":[{"reason":"quotaExceeded"}]}})"
                                : R"({"error":{"code":400,"message":"API key not valid.","errors":[{"reason":"badRequest"}],"details":[{"reason":"API_KEY_INVALID"}]}})";
                }
                else if (request.contains ("/youtube/v3/videos?"))
                    body = R"({"items":[{"id":"M7lc1UVf-VE","contentDetails":{"duration":"PT3M5S"}}]})";
                else
                    body = R"({"items":[{"id":{"videoId":"M7lc1UVf-VE"},"snippet":{"title":"Drums &amp; Bass &#39;live&#39;","channelTitle":"Test channel","thumbnails":{"medium":{"url":""}}}},
                                        {"id":{"videoId":"bad/../id"},"snippet":{"title":"Broken"}},
                                        {"id":{"videoId":"aaaaaaaaaaa"},"snippet":{"title":"A second song with a much longer title that has to wrap onto another line and then stop","channelTitle":"Another channel"}}]})";
                auto reply = "HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + String (body.getNumBytesAsUTF8()) + "\r\n\r\n" + body;
                s->write (reply.toRawUTF8(), (int) reply.getNumBytesAsUTF8());
            }
        }
        StreamingSocket listener;
        std::atomic<bool> keyInAddress { false };
    };

    void testYouTube (MainComponent& app, PropertiesFile& settings, const File& out)
    {
        std::cout << "YouTube" << std::endl;
        auto& p = app.youtubePanel;
        PretendYouTube server;
        p.server = server.address();
        auto search = [&] (const String& key)
        {
            settings.setValue ("youtubeKey", key);
            p.search ("drums & bass");
            return waitFor ([&] { return ! p.isSearching(); }, 30);
        };

        app.showYouTube (true);
        screenshot (app, out.getChildFile ("4-youtube-key.png"));
        app.youtubePanel.search ("anything");
        check (! p.isSearching(), "no search without a key");
        check (search ("used-up-key") && p.getMessage().contains ("used up"), "says when the day's searches are used up");
        check (search ("wrong-key") && p.getMessage().contains ("didn't accept this key"), "says when the key is wrong");
        // The panel has to share even the smallest window with the note editor.
        auto size = app.getBounds();
        auto tracks = app.session.getTracks().size();
        app.addInstrument (Instrument::drums);
        app.setSize (1120, 620);
        screenshot (app, out.getChildFile ("6-youtube-and-drums.png"));
        app.setBounds (size);
        app.session.undo();
        check (app.session.getTracks().size() == tracks, "a drum pattern can be added and undone beside the panel");
        app.showYouTube (false);
        check (youtube::readLength ("PT1H2M3S") == "1:02:03" && youtube::readLength ("PT45S") == "0:45" && youtube::readLength ("P0D").isEmpty(), "reads song lengths");

        // A fresh panel picks up the saved key, like restarting the app.
        settings.setValue ("youtubeKey", "good-key");
        MainComponent again (settings);
        auto& q = again.youtubePanel;
        q.server = server.address();
        again.addToDesktop (0);
        again.setVisible (true);
        again.showYouTube (true);
        q.search ("drums & bass");
        check (waitFor ([&] { return ! q.isSearching(); }, 30) && q.getResults().size() == 2, "search lists the songs and skips a broken one");
        if (! q.getResults().empty())
            check (q.getResults()[0].title == "Drums & Bass 'live'" && q.getResults()[0].length == "3:05", "titles and lengths are readable");
        check (! server.keyInAddress, "the key stays out of web addresses");
        screenshot (again, out.getChildFile ("5-youtube-results.png"));

       #if JUCE_WEB_BROWSER
        q.server = "https://www.googleapis.com";
        auto real = youtube::search ("drums", "not-a-real-key");
        check (real.badKey, "YouTube itself turns down a made-up key. " + real.error);

        q.preview (q.getResults()[0]);
        check (q.isPreviewing(), "preview opens");
        // Ask YouTube's player what it loaded, the way its own IFrame API does.
        const String listen = R"((() => {
            if (! window.seen) { window.seen = {}; addEventListener('message', e => { try { const d = JSON.parse(e.data); const v = d.info?.videoData; if (v) seen = { title: v.title, error: v.errorCode ?? '', state: d.info.playerState }; } catch {} }); }
            document.querySelector('iframe')?.contentWindow.postMessage(JSON.stringify({ event: 'listening', id: 1, channel: 'widget' }), '*');
            return JSON.stringify(seen); })())";
        String seen;
        check (waitFor ([&]
        {
            q.askPlayer (listen, [&] (String v) { seen = v; });
            waitFor ([] { return false; }, 1);
            return JSON::parse (seen)["title"].toString().isNotEmpty();
        }, 30), "YouTube's player loads the video");
        waitFor ([] { return false; }, 5);
        q.askPlayer (listen, [&] (String v) { seen = v; });
        waitFor ([] { return false; }, 1);
        std::cout << "  player says: " << seen << std::endl;
        check (! JSON::parse (seen)["error"].toString().contains ("embedder"), "YouTube accepts the app's identity");
        q.stopPreview();
        check (! q.isPreviewing(), "stop closes the player");
       #endif
        settings.removeValue ("youtubeKey");
    }
}

int runSelfTest (const StringArray& args)
{
    File songs (args[args.indexOf ("--selftest") + 1].unquoted());
    auto out = songs.getSiblingFile ("selftest-output");
    out.createDirectory();

    look::Style style;
    LookAndFeel::setDefaultLookAndFeel (&style);
    {
        PropertiesFile::Options o;
        PropertiesFile settings (out.getChildFile ("settings.xml"), o);
        settings.setValue ("importFolder", songs.getFullPathName());
        settings.setValue ("matchNew", false); // the first checks need clips exactly where they were put
        MainComponent app (settings);
        auto& s = app.session;
        app.addToDesktop (0); // waveforms only load for something on screen
        app.setVisible (true);
        screenshot (app, out.getChildFile ("1-empty.png"));

        auto files = songs.findChildFiles (File::findFiles, false, "*.mp3;*.wav;*.flac;*.ogg");
        files.sort();
        check (files.size() >= 2, "two test songs found");
        if (files.size() < 2)
            return 1;

        if (args.contains ("--only-library"))
        {
            testLibrary (app, settings, files, out);
            if (String error; auto song = Session::importAudio (files[0], error))
                testLooks (app, song->wav, out);
            return failures;
        }

        std::cout << "Import" << std::endl;
        app.importFiles ({ files[0].getFullPathName() }, 0.0, true);
        check (waitFor ([&] { return s.getTracks().size() == 1; }, 90), "first song gets its own track");
        app.importFiles ({ files[1].getFullPathName() }, 8.0, true);
        check (waitFor ([&] { return s.getTracks().size() == 2; }, 90), "second song gets its own track");
        if (s.getTracks().size() != 2)
            return 1;
        auto clipOn = [&] (int t, int i = 0) { return dynamic_cast<te::WaveAudioClip*> (s.getTracks()[t]->getClips()[i]); };
        auto startOf = [&] (int t, int i = 0) { return clipOn (t, i)->getPosition().getStart().inSeconds(); };
        check (std::abs (startOf (1) - 8.0) < 0.001, "second song starts where it was dropped");
        String error;
        check (! Session::importAudio (out.getChildFile ("settings.xml"), error) && error.isNotEmpty(), "a file that isn't audio is refused with a message");
        screenshot (app, out.getChildFile ("2-two-songs.png"));

        std::cout << "Edit" << std::endl;
        auto id = clipOn (1)->itemID;
        s.moveClips ({ id }, 2.0, 0);
        check (std::abs (startOf (1) - 10.0) < 0.001, "move later");
        s.undo();
        check (std::abs (startOf (1) - 8.0) < 0.001, "undo the move");
        s.redo();
        check (std::abs (startOf (1) - 10.0) < 0.001, "redo the move");
        s.moveClips ({ id }, -999.0, 0);
        check (std::abs (startOf (1)) < 0.001, "a clip can't go before the start");
        s.cutClips ({ id }, 20.0);
        check (s.getTracks()[1]->getClips().size() == 2, "cut makes two clips");
        check (std::abs (startOf (1, 1) - 20.0) < 0.001 && std::abs (clipOn (1, 1)->getPosition().getOffset().inSeconds() - 20.0) < 0.001, "the second half carries on from the cut");
        auto made = s.repeatClips ({ clipOn (1, 0)->itemID });
        check (made.size() == 1 && std::abs (s.getClip (made[0])->getPosition().getStart().inSeconds() - 20.0) < 0.001, "repeat puts a copy straight after");
        s.deleteClips (made);
        check (s.getTracks()[1]->getClips().size() == 2, "delete removes it");
        s.trimClip (clipOn (1, 1)->itemID, false, 30.0);
        check (std::abs (clipOn (1, 1)->getPosition().getEnd().inSeconds() - 30.0) < 0.001, "trim the end");
        s.trimClip (clipOn (1, 1)->itemID, true, 22.0);
        check (std::abs (clipOn (1, 1)->getPosition().getOffset().inSeconds() - 22.0) < 0.001, "trim the start keeps the music in place");
        s.moveClips ({ clipOn (1, 1)->itemID }, 0.0, -1);
        check (s.getTracks()[0]->getClips().size() == 2 && s.getTracks()[1]->getClips().size() == 1, "move to another track");
        s.undo();

        if (s.engine.getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr)
        {
            std::cout << "Play" << std::endl;
            auto& t = s.edit->getTransport();
            t.setPosition (te::TimePosition::fromSeconds (5.0));
            app.keyPressed (KeyPress (KeyPress::spaceKey));
            // A test sound card can run much faster than real time, so only look for movement.
            check (waitFor ([&] { return t.getPosition().inSeconds() > 5.2; }, 10), "space plays");
            if (t.isPlaying())
                app.keyPressed (KeyPress (KeyPress::spaceKey));
            check (! t.isPlaying(), "space pauses");
        }
        else
            std::cout << "Play: skipped, this machine has no speakers" << std::endl;

        std::cout << "Arrow keys" << std::endl;
        app.timeline.select ({ clipOn (1)->itemID });
        const auto before = startOf (1), beat = s.getBeatLength();
        app.keyPressed (KeyPress (KeyPress::rightKey));
        check (std::abs (startOf (1) - before - beat) < 0.001, "right moves the clip one beat later");
        app.keyPressed (KeyPress (KeyPress::rightKey, ModifierKeys::shiftModifier, 0));
        check (std::abs (startOf (1) - before - 5.0 * beat) < 0.001, "Shift and right moves it a bar");
        app.keyPressed (KeyPress (KeyPress::leftKey));
        check (std::abs (startOf (1) - before - 4.0 * beat) < 0.001, "left moves it back");
        for (int i = 0; i < 3; ++i)
            s.undo();
        check (std::abs (startOf (1) - before) < 0.001, "each press can be undone");
        app.timeline.select ({});

        std::cout << "Save and reopen" << std::endl;
        auto project = out.getChildFile ("elsewhere").getChildFile ("test.zeb");
        project.getParentDirectory().createDirectory();
        s.getTracks()[1]->getVolumePlugin()->setVolumeDb (-6.0f);
        check (s.saveProject (project), "save");
        check (! s.hasUnsavedChanges(), "nothing left unsaved");
        s.newProject();
        check (s.getTracks().isEmpty(), "new project is empty");
        const bool reopened = s.openProject (project, error) && error.isEmpty();
        check (reopened, "reopen " + error);
        check (s.getTracks().size() == 2 && s.getTracks()[1]->getClips().size() == 2, "tracks and clips are back");
        check (std::abs (s.getTracks()[1]->getVolumePlugin()->getVolumeDb() + 6.0f) < 0.1f, "track volume is back");
        check (! s.openProject (out.getChildFile ("settings.xml"), error) && s.getTracks().size() == 2, "a wrong file is refused and the project stays open");

        std::cout << "Export" << std::endl;
        s.newProject();
        auto song = Session::importAudio (files[0], error);
        s.addSong (*song, 0.0);
        auto wav = out.getChildFile ("one-song.wav");
        check (exportTo (s, wav), "export one song");
        double r1 = 0, r2 = 0;
        auto original = read (song->wav, r1), mixed = read (wav, r2);
        check (std::abs (mixed.getNumSamples() / r2 - song->length) < 0.1, "the export is as long as the song");
        if (r1 == r2)
        {
            auto d = difference (original, mixed, (int) r1, (int) r1 * 10);
            check (d < -50.0, "the export matches the song (" + String (d, 1) + " dB)");
        }

        auto mp3 = out.getChildFile ("one-song.mp3");
        check (exportTo (s, mp3), "export an MP3");
        double r3 = 0;
        auto packed = read (mp3, r3);
        check (r3 == r2 && std::abs (packed.getNumSamples() - mixed.getNumSamples()) < 4000, "the MP3 is as long as the WAV");
        // MP3 always adds a short silence at the front, which most players skip.
        double closest = 0;
        int silence = 0;
        for (int i = 0; i < 3000; ++i)
            if (auto d = difference (mixed, packed, (int) r2 * 5, 8192, i); d < closest)
            {
                closest = d;
                silence = i;
            }
        closest = difference (mixed, packed, (int) r2, (int) r2 * 20, silence);
        check (closest < -18.0, "the MP3 sounds like the WAV (" + String (closest, 1) + " dB, " + String (silence) + " samples later)");
        check (mp3.getSize() < wav.getSize() / 5, "and is much smaller (" + String (mp3.getSize() / 1024) + " KB instead of " + String (wav.getSize() / 1024) + " KB)");

        // Three copies at once add up to more than a WAV can hold.
        s.addSong (*song, 0.0);
        s.addSong (*song, 0.0);
        check (exportTo (s, out.getChildFile ("too-loud.wav")), "export a mix that is too loud");
        auto loud = read (out.getChildFile ("too-loud.wav"), r2);
        auto peak = loud.getMagnitude (0, loud.getNumSamples());
        check (peak > 0.99f && peak < 1.0f, "it is turned down instead of distorting");
        check (exportTo (s, out.getChildFile ("too-loud.mp3")), "export it as an MP3");
        loud = read (out.getChildFile ("too-loud.mp3"), r2);
        peak = loud.getMagnitude (0, loud.getNumSamples());
        check (peak > 0.93f && peak < 1.0f, "the MP3 isn't distorted either (peak " + String (peak, 3) + ")");
        s.undo();
        s.undo();
        check (s.getTracks().size() == 1, "undo takes the copies away");

        testLibrary (app, settings, files, out);
        testLooks (app, song->wav, out);
        testMatching (app, out);
        testNewParts (app, out);
        s.addSong (*song, 0.0);
        testYouTube (app, settings, out);

        if (args.contains ("--separate"))
        {
            std::cout << "Separate" << std::endl;
            auto kind = args.contains ("--fast") ? StemSplitter::Kind::withPianoAndGuitar : StemSplitter::Kind::best;
            bool done = false;
            String splitError;
            double highest = 0;
            auto finished = app.splitter.onFinished;
            auto progress = app.splitter.onProgress;
            app.splitter.onProgress = [&] (const String& t, double p) { highest = jmax (highest, p); progress (t, p); };
            app.splitter.onFinished = [&] (Song a, Array<File> p, String e) { finished (a, p, e); splitError = e; done = true; };
            for (auto& old : StemSplitter::findParts (*song, kind))
                old.deleteFile(); // left by an earlier run
            auto began = Time::getMillisecondCounterHiRes();
            check (app.splitter.start (*song, kind), "start");
            const bool separated = waitFor ([&] { return done; }, 2400);
            check (separated && splitError.isEmpty(), "separation finishes. " + splitError);
            std::cout << "  took " << roundToInt ((Time::getMillisecondCounterHiRes() - began) / 1000.0) << " s for a " << roundToInt (song->length) << " s song" << std::endl;
            check (highest > 0.9, "progress reached " + String (highest, 2));
            check (s.getTracks().size() == (kind == StemSplitter::Kind::best ? 4 : 6), "the song is replaced by its parts");
            if (s.getTracks().size() > 2)
            {
                auto wav2 = out.getChildFile ("parts.wav");
                check (exportTo (s, wav2), "export the parts together");
                auto together = read (wav2, r2);
                if (r1 == r2)
                {
                    auto d = difference (original, together, (int) r1, (int) r1 * 20);
                    check (d < -10.0, "the parts add back up to the song, in time (" + String (d, 1) + " dB)");
                }
                app.importFiles ({ files[1].getFullPathName() }, 0.0, true);
                waitFor ([&] { return s.getTracks().size() > 4; }, 60);
                app.timeline.select ({ clipOn (0)->itemID });
                app.timeline.zoomToFit();
                screenshot (app, out.getChildFile ("3-parts.png"));
                s.undo();
                s.undo();
                check (s.getTracks().size() == 1, "undo brings the whole song back");
                check (! StemSplitter::findParts (*song, kind).isEmpty(), "the parts stay on disk, so splitting again is instant");

                auto folder = StemSplitter::getSavedFolder (*song, kind);
                check (folder.getParentDirectory().getFileName() == "Separated songs" && folder.getNumberOfChildFiles (File::findFiles, "*.wav") == StemSplitter::findParts (*song, kind).size(),
                       "the parts are saved in " + folder.getFileName());
                auto vocals = folder.getChildFile (song->name + " - Vocals.wav");
                check (vocals.existsAsFile() && vocals.getSize() == StemSplitter::findParts (*song, kind)[0].getSize(), "under readable names");
                s.newProject();
                auto split = StemSplitter::findSplitSongs();
                check (std::any_of (split.begin(), split.end(), [&] (auto& x) { return x.wav == song->wav && x.name == song->name; }), "a new project can find the split song");
                s.addParts (*song, { StemSplitter::findParts (*song, kind)[1] }, 4.0);
                check (s.getTracks().size() == 1 && std::abs (startOf (0) - 4.0) < 0.001 && clipOn (0)->getName() == "Drums", "one part can be added alone, at the playhead");
                s.newProject();
                s.addMatched (*song, {}, 0.0);
                s.setMatch ({ clipOn (0)->itemID }, [] (Session::Match& x) { x.followsTempo = x.followsKey = true; });
                s.setBpm (s.getBpm() * 1.1);
                s.setKey ((jmax (0, s.getKey()) + 2) % 12);
                waitFor ([&] { return ! s.isMatching(); }, 120);
                const auto whole = s.getMatch (*clipOn (0));
                const auto began2 = startOf (0);
                s.replaceWithParts (*song, StemSplitter::findParts (*song, kind));
                waitFor ([&] { return ! s.isMatching(); }, 120);
                bool alike = s.getTracks().size() == StemSplitter::findParts (*song, kind).size();
                for (auto t : s.getTracks())
                {
                    auto x = s.getMatch (*t->getClips()[0]);
                    alike = alike && std::abs (x.speed - whole.speed) < 1e-9 && x.semitones == (t->getClips()[0]->getName() == "Drums" ? 0 : whole.semitones)
                                  && std::abs (t->getClips()[0]->getPosition().getStart().inSeconds() - began2) < 0.001;
                }
                check (alike && std::abs (whole.speed - 1.0) > 0.01, "splitting a matched song keeps its speed and key, and leaves drums at their own pitch");

                auto copied = out.getChildFile ("Same song, other name.mp3");
                files[0].copyFileTo (copied);
                auto again = Session::importAudio (copied, error);
                check (again && again->wav == song->wav, "a copy of the same file is recognised, so it isn't split again");
            }
        }
    }
    LookAndFeel::setDefaultLookAndFeel (nullptr);
    std::cout << (failures == 0 ? "All checks passed" : String (failures) + " checks failed") << std::endl;
    return failures == 0 ? 0 : 1;
}
