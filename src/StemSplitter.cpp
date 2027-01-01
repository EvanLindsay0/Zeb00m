#include "StemSplitter.h"
#include <filesystem>

using namespace juce;

namespace
{
    const String demucsVersion = "4.1.0";

    File toolFolder()
    {
        auto overridden = SystemStats::getEnvironmentVariable ("ZEB00M_HOME", {});
       #if JUCE_WINDOWS
        const auto appData = File::windowsLocalAppData; // doesn't roam, because this folder is large
       #else
        const auto appData = File::userApplicationDataDirectory;
       #endif
        auto base = overridden.isNotEmpty() ? File (overridden) : File::getSpecialLocation (appData).getChildFile ("Zeb00m");
        return base.getChildFile ("separation");
    }

    File python()
    {
       #if JUCE_WINDOWS
        return toolFolder().getChildFile ("env/Scripts/python.exe");
       #else
        return toolFolder().getChildFile ("env/bin/python");
       #endif
    }

    File installedMarker()  { return toolFolder().getChildFile ("installed-demucs-" + demucsVersion); }

    String modelName (StemSplitter::Kind k)     { return k == StemSplitter::Kind::best ? "htdemucs_ft" : "htdemucs_6s"; }

    StringArray partNames (StemSplitter::Kind k)
    {
        StringArray n { "vocals", "drums", "bass" };
        if (k == StemSplitter::Kind::withPianoAndGuitar)
            n.addArray (StringArray { "piano", "guitar" });
        n.add ("other");
        return n;
    }

    File partsFolder (const Song& s, StemSplitter::Kind k)     { return s.wav.getSiblingFile (modelName (k)); }

    File savedNote (const Song& s, StemSplitter::Kind k)       { return partsFolder (s, k).getChildFile ("saved-to.txt"); }

    /** uv ships beside the app on Windows. Elsewhere it has to be on the path. */
    String uvProgram()
    {
        auto beside = File::getSpecialLocation (File::currentExecutableFile).getSiblingFile ("uv.exe");
        return beside.existsAsFile() ? beside.getFullPathName() : String ("uv");
    }
}

bool StemSplitter::isInstalled()    { return installedMarker().existsAsFile() && python().existsAsFile(); }

Array<File> StemSplitter::findParts (const Song& s, Kind k)
{
    Array<File> files;
    for (auto& n : partNames (k))
    {
        auto f = partsFolder (s, k).getChildFile (n + ".wav");
        if (! f.existsAsFile())
            return {};
        files.add (f);
    }
    return files;
}

std::vector<Song> StemSplitter::findSplitSongs()
{
    std::vector<std::pair<Time, Song>> found;
    for (auto& folder : Session::getLibraryFolder().getChildFile ("Audio").findChildFiles (File::findDirectories, false))
    {
        Song s { {}, folder.getChildFile ("song.wav") };
        auto parts = findParts (s, Kind::best);
        if (parts.isEmpty())
            parts = findParts (s, Kind::withPianoAndGuitar);
        if (! parts.isEmpty())
            if (auto song = Session::loadSong (s.wav))
                found.push_back ({ parts[0].getCreationTime(), *song });
    }
    std::stable_sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.first > b.first; });
    std::vector<Song> songs;
    for (auto& f : found)
        songs.push_back (f.second);
    return songs;
}

bool StemSplitter::wasSaved (const Song& s, Kind k)     { return savedNote (s, k).existsAsFile(); }

File StemSplitter::getSavedFolder (const Song& s, Kind k)
{
    auto path = savedNote (s, k).loadFileAsString().trim();
    File f = File::isAbsolutePath (path) ? File (path) : File();
    return f.isDirectory() ? f : File();
}

File StemSplitter::saveReadableCopies (const Song& s, Kind k, String& error)
{
    static CriticalSection oneAtATime;
    const ScopedLock sl (oneAtATime);
    auto parts = findParts (s, k);
    auto folder = getSavedFolder (s, k);
    if (parts.isEmpty())
        return {};

    // Windows doesn't allow names that end in a dot or a space.
    auto name = File::createLegalFileName (s.name).substring (0, 80).trimCharactersAtEnd (". ").trim();
    if (name.isEmpty())
        name = "Song";
    if (folder == File())
    {
        auto all = Session::getLibraryFolder().getChildFile ("Separated songs");
        folder = all.getNonexistentChildFile (name + (k == Kind::best ? "" : " (with piano and guitar)"), {});
        if (folder.createDirectory().failed())
        {
            error = "Couldn't create " + folder.getFullPathName() + ".";
            return {};
        }
    }

    for (auto& part : parts)
    {
        auto target = folder.getChildFile (name + " - " + Session::partName (part) + ".wav");
        if (target.existsAsFile())
            continue;
        // A second name for the same file, so the parts don't take up the disk space twice.
        // Renaming or deleting it leaves projects alone. Some disks can't do this, so fall back to a copy.
        std::error_code failed;
       #if JUCE_WINDOWS
        std::filesystem::create_hard_link (part.getFullPathName().toWideCharPointer(), target.getFullPathName().toWideCharPointer(), failed);
       #else
        std::filesystem::create_hard_link (part.getFullPathName().toStdString(), target.getFullPathName().toStdString(), failed);
       #endif
        if (failed)
        {
            TemporaryFile temp (target);
            if (! part.copyFileTo (temp.getFile()) || ! temp.overwriteTargetFileWithTemporary())
            {
                error = "Couldn't save the parts to " + folder.getFullPathName() + ". Is the disk full?";
                return {};
            }
        }
    }
    savedNote (s, k).replaceWithText (folder.getFullPathName());
    return folder;
}

bool StemSplitter::start (const Song& s, Kind k)
{
    if (busy)
        return false;
    stopThread (2000);
    song = s;
    kind = k;
    busy = true;
    startThread();
    return true;
}

void StemSplitter::cancel()
{
    signalThreadShouldExit();
    stopThread (15000);
    busy = false;
}

void StemSplitter::report (const String& text, double progress)
{
    MessageManager::callAsync ([weak = WeakReference<StemSplitter> (this), text, progress]
    {
        if (weak != nullptr && weak->busy && weak->onProgress)
            weak->onProgress (text, progress);
    });
}

bool StemSplitter::runProgram (const StringArray& args, const std::function<void (const String&)>& onLine, String& error)
{
    // Read on another thread, so that Cancel works even while the program prints nothing.
    struct Reader : Thread
    {
        Reader (ChildProcess& p) : Thread ("Separation output"), process (p) {}
        void run() override
        {
            char c;
            MemoryOutputStream line;
            auto flush = [&]
            {
                auto text = line.toUTF8().trim();
                line.reset();
                if (text.isEmpty())
                    return;
                const ScopedLock sl (lock);
                lines.add (text);
            };
            while (process.readProcessOutput (&c, 1) == 1)
                if (c == '\r' || c == '\n') flush(); else line.writeByte (c);
            flush();
        }
        ChildProcess& process;
        CriticalSection lock;
        StringArray lines;
    };

    ChildProcess process;
    if (! process.start (args))
    {
        error = "Couldn't start " + File::createFileWithoutCheckingPath (args[0]).getFileName() + ".";
        return false;
    }

    Reader reader (process);
    reader.startThread();
    StringArray recent;
    auto drain = [&]
    {
        StringArray fresh;
        {
            const ScopedLock sl (reader.lock);
            fresh.swapWith (reader.lines);
        }
        for (auto& l : fresh)
        {
            if (! l.contains ("%|"))
                recent.add (l);
            onLine (l);
        }
        while (recent.size() > 12)
            recent.remove (0);
    };

    while (reader.isThreadRunning())
    {
        if (threadShouldExit())
        {
            process.kill();
            reader.stopThread (5000);
            error = "Cancelled.";
            return false;
        }
        drain();
        wait (100);
    }
    drain();
    process.waitForProcessToFinish (10000);

    if (process.getExitCode() != 0)
    {
        toolFolder().createDirectory();
        toolFolder().getChildFile ("last-error.txt").replaceWithText (args.joinIntoString (" ") + "\n" + recent.joinIntoString ("\n"));
        error = recent.isEmpty() ? String ("It stopped without saying why.") : recent[recent.size() - 1];
        return false;
    }
    return true;
}

bool StemSplitter::install (String& error)
{
    if (isInstalled())
        return true;

    toolFolder().createDirectory();
    auto show = [this] (const String& l) { report ("Setting up separation (first time only): " + l.substring (0, 80), -1); };
    show ("downloading, about 1 GB of disk space");

    auto env = toolFolder().getChildFile ("env");
    if (! runProgram ({ uvProgram(), "venv", "--clear", "--python", "3.12", env.getFullPathName() }, show, error)
        || ! runProgram ({ uvProgram(), "pip", "install", "--python", python().getFullPathName(), "demucs==" + demucsVersion, "numpy" }, show, error))
    {
        error = "Setting up separation failed: " + error;
        return false;
    }
    installedMarker().create();
    return true;
}

void StemSplitter::run()
{
    String error;
    auto parts = findParts (song, kind);

    if (parts.isEmpty() && install (error))
    {
        auto work = song.wav.getSiblingFile ("working");
        work.deleteRecursively();
        const int passes = kind == Kind::best ? 4 : 1;
        int pass = 0;
        double last = 0;
        report ("Splitting " + song.name, -1);

        // Separation bars read "34%|###   | 70/204 [00:56<01:47, 1.25seconds/s]", or
        // "1.06s/seconds" on a slow computer. Model downloads also print bars, in MB.
        auto onLine = [&] (const String& l)
        {
            if (! l.contains ("seconds"))
                return;
            auto p = l.upToFirstOccurrenceOf ("%", false, false).trim().getDoubleValue() / 100.0;
            if (p < last - 0.5)
                pass = jmin (pass + 1, passes - 1);
            last = p;
            report ("Splitting " + song.name, (pass + p) / passes);
        };

        if (runProgram ({ python().getFullPathName(), "-X", "utf8", "-m", "demucs", "-n", modelName (kind), "--float32",
                          "--filename", "{stem}.{ext}", "-o", work.getFullPathName(), song.wav.getFullPathName() }, onLine, error))
        {
            auto dest = partsFolder (song, kind);
            dest.deleteRecursively();
            if (! work.getChildFile (modelName (kind)).moveFileTo (dest))
                error = "Couldn't save the parts.";
            parts = findParts (song, kind);
            if (parts.isEmpty() && error.isEmpty())
                error = "The separation finished but some parts are missing.";
        }
        work.deleteRecursively();
    }

    // A failure here doesn't lose anything: the parts are still in the library and in the project.
    if (String ignored; ! parts.isEmpty() && ! threadShouldExit())
        saveReadableCopies (song, kind, ignored);

    if (threadShouldExit())
        return;

    MessageManager::callAsync ([weak = WeakReference<StemSplitter> (this), s = song, parts, error]
    {
        if (weak == nullptr)
            return;
        weak->busy = false;
        if (weak->onFinished)
            weak->onFinished (s, parts, parts.isEmpty() ? error : String());
    });
}
