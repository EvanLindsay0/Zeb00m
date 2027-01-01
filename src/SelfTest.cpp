#include "SelfTest.h"
#include "MainComponent.h"
#include <iostream>

using namespace juce;

namespace
{
    int failures = 0;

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
        s.exportWav (f, [&] (String e, float) { done = true; error = e; });
        if (! waitFor ([&] { return done; }, 240) || error.isNotEmpty())
            std::cout << "  export: " << (error.isEmpty() ? String ("timed out") : error) << std::endl;
        return done && error.isEmpty() && f.existsAsFile();
    }

    void screenshot (Component& c, const File& f)
    {
        waitFor ([] { return false; }, 2.5);
        f.deleteFile();
        FileOutputStream out (f);
        PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds()), out);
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
        String seen;
        waitFor ([&]
        {
            bool answered = false;
            q.askPlayer ("location.href + ' | ' + document.title + ' | error: ' + (document.querySelector('.ytp-error')?.innerText ?? 'none') + ' | referrer: ' + document.referrer"
                         " + ' | video: ' + (document.querySelector('video')?.readyState ?? 'none') + ' at ' + (document.querySelector('video')?.currentTime ?? 0)",
                         [&] (String s) { seen = s; answered = true; });
            waitFor ([&] { return answered; }, 5);
            waitFor ([] { return false; }, 1);
            return seen.contains ("error: ") && ! seen.contains ("error: none");
        }, 20);
        std::cout << "  player says: " << seen.replace ("\n", " ") << std::endl;
        check (seen.contains ("youtube.com/embed/M7lc1UVf-VE"), "YouTube's player loads");
        check (seen.contains ("error: ") && ! seen.contains ("153"), "YouTube accepts the app's identity");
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

        // Three copies at once add up to more than a WAV can hold.
        s.addSong (*song, 0.0);
        s.addSong (*song, 0.0);
        check (exportTo (s, out.getChildFile ("too-loud.wav")), "export a mix that is too loud");
        auto loud = read (out.getChildFile ("too-loud.wav"), r2);
        auto peak = loud.getMagnitude (0, loud.getNumSamples());
        check (peak > 0.99f && peak < 1.0f, "it is turned down instead of distorting");
        s.undo();
        s.undo();
        check (s.getTracks().size() == 1, "undo takes the copies away");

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
            }
        }
    }
    LookAndFeel::setDefaultLookAndFeel (nullptr);
    std::cout << (failures == 0 ? "All checks passed" : String (failures) + " checks failed") << std::endl;
    return failures == 0 ? 0 : 1;
}
