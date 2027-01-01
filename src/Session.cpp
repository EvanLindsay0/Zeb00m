#include "Session.h"
#include "Mp3Writer.h"

using namespace juce;

namespace
{
    struct Behaviour : te::EngineBehaviour
    {
        bool shouldOpenAudioInputByDefault() override   { return false; } // no microphone until recording exists
    };

    te::TimePosition at (double s)      { return te::TimePosition::fromSeconds (s); }
    te::TimeDuration lasting (double s) { return te::TimeDuration::fromSeconds (s); }

    void registerFormats (AudioFormatManager& m)    { m.registerBasicFormats(); }
}

Session::Session() : engine ("Zeb00m", std::make_unique<te::UIBehaviour>(), std::make_unique<Behaviour>())
{
    engine.getPluginManager().createBuiltInType<InstrumentPlugin>();
    newProject();
}

Session::~Session()
{
    stopRendering = true;
    renderers.removeAllJobs (true, 30000);
    exportHandle.reset();
    if (edit != nullptr)
        edit->getTransport().stop (false, true);
}

//==============================================================================
void Session::adopt (std::unique_ptr<te::Edit> newEdit, const File& file)
{
    waiting.clear(); // changes meant for the old project
    exportHandle.reset();
    auto old = std::move (edit);
    if (old != nullptr)
        old->getTransport().stop (false, true);

    edit = std::move (newEdit);
    projectFile = file;
    edit->getUndoManager().clearUndoHistory();
    edit->resetChangedStatus();
    if (onEditSwapped) onEditSwapped(); // lets go of the old edit before it is deleted
    old.reset();
    changed();
}

void Session::newProject()
{
    auto e = te::createEmptyEdit (engine, getLibraryFolder().getChildFile ("Untitled.zeb"));
    for (auto t : te::getAudioTracks (*e))
        e->deleteTrack (t);
    e->setMasterVolumeSliderPos (te::decibelsToVolumeFaderPosition (0.0f)); // the engine starts at -3 dB
    adopt (std::move (e), {});
}

bool Session::openProject (const File& file, String& error)
{
    error.clear();
    auto xml = parseXML (file);
    if (xml == nullptr || ! xml->hasTagName ("EDIT"))
    {
        error = "That file isn't a Zeb00m project.";
        return false;
    }

    auto e = te::loadEditFromFile (engine, file);
    if (e == nullptr)
    {
        error = "That project couldn't be opened.";
        return false;
    }

    StringArray missing;
    for (auto t : te::getAudioTracks (*e))
        for (auto c : t->getClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                if (auto source = w->getSourceFileReference().getFile(); ! source.existsAsFile() && (getOriginal (*w) == source || ! getOriginal (*w).existsAsFile()))
                    missing.addIfNotAlreadyThere (w->getName());

    if (! missing.isEmpty())
        error = "Opened, but some audio is missing: " + missing.joinIntoString (", ");

    adopt (std::move (e), file);
    restoreMissing();
    return true;
}

bool Session::saveProject (const File& file)
{
    // Write beside the target first, so a failed save never damages the last good one.
    TemporaryFile temp (file);
    if (! te::EditFileOperations (*edit).writeToFile (temp.getFile(), false) || ! temp.overwriteTargetFileWithTemporary())
        return false;

    projectFile = file;
    edit->resetChangedStatus();
    return true;
}

bool Session::hasUnsavedChanges() const     { return edit->hasChangedSinceSaved() && ! getTracks().isEmpty(); }

//==============================================================================
File Session::getLibraryFolder()
{
    auto f = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Zeb00m");
    auto overridden = SystemStats::getEnvironmentVariable ("ZEB00M_HOME", {});
    if (overridden.isNotEmpty())
        f = File (overridden);
    f.createDirectory();
    return f;
}

String Session::getImportWildcard()
{
    AudioFormatManager m;
    registerFormats (m);
    return m.getWildcardForAllFormats();
}

namespace
{
    File audioFolder()      { return Session::getLibraryFolder().getChildFile ("Audio"); }

    /** Where a file was last seen: its place, size and date. */
    String placeKey (const File& f)
    {
        return String::toHexString (f.getFullPathName().hashCode64() ^ f.getSize() ^ f.getLastModificationTime().toMilliseconds());
    }

    /** Remembers which song a file turned out to be. */
    File placeNote (const File& f)  { return audioFolder().getChildFile (placeKey (f) + ".txt"); }
}

std::optional<Song> Session::loadSong (const File& wav)
{
    AudioFormatManager formats;
    registerFormats (formats);
    std::unique_ptr<AudioFormatReader> reader (wav.existsAsFile() ? formats.createReaderFor (wav) : nullptr);
    if (reader == nullptr || reader->sampleRate <= 0)
        return {};
    auto name = wav.getSiblingFile ("name.txt").loadFileAsString();
    return Song { name.isEmpty() ? String ("Song") : name, wav, (double) reader->lengthInSamples / reader->sampleRate };
}

std::optional<Song> Session::findImported (const File& source)
{
    for (auto key : { placeKey (source), placeNote (source).loadFileAsString().trim() })
        if (key.isNotEmpty())
            if (auto song = loadSong (audioFolder().getChildFile (key).getChildFile ("song.wav")))
                return song;
    return {};
}

void Session::rememberPlace (const File& source, const Song& song)
{
    placeNote (source).replaceWithText (song.wav.getParentDirectory().getFileName());
}

std::optional<Song> Session::importAudio (const File& source, String& error)
{
    if (auto known = findImported (source))
        return known;

    AudioFormatManager formats;
    registerFormats (formats);
    std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (source));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
    {
        error = source.getFileName() + " isn't an audio file this app can read.";
        return {};
    }

    // Plain ASCII folder names: the separation tool is a separate program and trips over some characters.
    // Named after the contents, so a copy of the same file is recognised and never separated twice.
    auto key = MD5 (source).toHexString();
    Song song;
    song.name = source.getFileNameWithoutExtension();
    song.wav = getLibraryFolder().getChildFile ("Audio").getChildFile (key).getChildFile ("song.wav");
    song.length = (double) reader->lengthInSamples / reader->sampleRate;

    if (auto known = loadSong (song.wav))
    {
        placeNote (source).replaceWithText (key);
        return known;
    }

    if (auto r = song.wav.getParentDirectory().createDirectory(); r.failed())
    {
        error = "Couldn't create a folder for the song: " + r.getErrorMessage();
        return {};
    }

    TemporaryFile temp (song.wav);
    {
        std::unique_ptr<OutputStream> out = temp.getFile().createOutputStream();
        std::unique_ptr<AudioFormatWriter> writer;
        if (out != nullptr)
            writer = WavAudioFormat().createWriterFor (out, AudioFormatWriterOptions()
                                                               .withSampleRate (reader->sampleRate)
                                                               .withNumChannels ((int) jmin (2u, reader->numChannels))
                                                               .withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioReader (*reader, 0, reader->lengthInSamples))
        {
            error = "Couldn't write the decoded song. Is the disk full?";
            return {};
        }
    }

    if (! temp.overwriteTargetFileWithTemporary())
    {
        error = "Couldn't save the decoded song.";
        return {};
    }

    // Version 0.1 named these folders after the file's place, so a copy of a song from back then shows up only now.
    for (auto& folder : audioFolder().findChildFiles (File::findDirectories, false))
        if (auto other = folder.getChildFile ("song.wav"); other != song.wav && other.getSize() == song.wav.getSize())
            if (auto known = loadSong (other); known && other.hasIdenticalContentTo (song.wav))
            {
                song.wav.getParentDirectory().deleteRecursively();
                placeNote (source).replaceWithText (folder.getFileName());
                return known;
            }

    song.wav.getSiblingFile ("name.txt").replaceWithText (song.name);
    placeNote (source).replaceWithText (key);
    return song;
}

std::vector<Song> Session::getSongsInProject() const
{
    std::vector<Song> songs;
    for (auto t : getTracks())
        for (auto c : t->getClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
            {
                auto f = songOf (getOriginal (*w));
                if (! f.existsAsFile() || std::any_of (songs.begin(), songs.end(), [&] (auto& s) { return s.wav == f; }))
                    continue;
                auto name = f.getSiblingFile ("name.txt").loadFileAsString();
                songs.push_back ({ name.isEmpty() ? w->getName() : name, f, te::AudioFile (w->edit.engine, f).getLength() });
            }
    return songs;
}

String Session::partName (const File& part)
{
    auto n = part.getFileNameWithoutExtension();
    return n.substring (0, 1).toUpperCase() + n.substring (1);
}

//==============================================================================
void Session::startStep()   { edit->getUndoManager().beginNewTransaction(); }
void Session::changed()     { if (onChange) onChange(); }
void Session::undo()        { edit->undo(); changed(); }
void Session::redo()        { edit->redo(); changed(); }

Array<te::AudioTrack*> Session::getTracks() const   { return te::getAudioTracks (*edit); }

te::Clip* Session::getClip (te::EditItemID id) const                { return te::findClipForID (*edit, id); }
te::WaveAudioClip* Session::getAudioClip (te::EditItemID id) const  { return dynamic_cast<te::WaveAudioClip*> (getClip (id)); }
te::MidiClip* Session::getPattern (te::EditItemID id) const         { return dynamic_cast<te::MidiClip*> (getClip (id)); }

te::WaveAudioClip* Session::insertClip (te::AudioTrack& track, const String& name, const File& file, te::ClipPosition pos)
{
    auto clip = track.insertWaveClip (name, file, pos, false);
    if (clip == nullptr)
        return nullptr;
    // Absolute, so a project can be saved anywhere without losing its audio.
    clip->getSourceFileReference().setToFile (file, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
    return clip.get();
}

te::AudioTrack* Session::addSong (const Song& song, double start)
{
    startStep();
    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (track == nullptr)
        return nullptr;
    track->setName (song.name);
    insertClip (*track, song.name, song.wav, { { at (start), lasting (song.length) }, {} });
    changed();
    return track.get();
}

void Session::insertParts (const Song& song, const Array<File>& parts, double start)
{
    for (auto& part : parts)
        if (auto t = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr))
        {
            t->setName (partName (part) + ", " + song.name);
            insertClip (*t, partName (part), part, { { at (start), lasting (song.length) }, {} });
        }
}

void Session::addParts (const Song& song, const Array<File>& parts, double start)
{
    startStep();
    insertParts (song, parts, start);
    changed();
}

void Session::replaceWithParts (const Song& song, const Array<File>& parts, double startIfUnused)
{
    auto usesSong = [this, wav = song.wav]
    {
        std::vector<te::WaveAudioClip*> uses;
        for (auto c : getAudioClips())
            if (getOriginal (*c) == wav)
                uses.push_back (c);
        return uses;
    };
    if (usesSong().empty())
        return addMatched (song, parts, startIfUnused);

    // Each part takes over the speed and pitch of the clip it replaces. Drums have no key to change.
    auto partMatch = [] (const File& part, Match m)
    {
        if (part.getFileName() == "drums.wav")
        {
            m.followsKey = false;
            m.semitones = m.extraSemitones;
        }
        return m;
    };
    make ({ [this, parts, usesSong, partMatch]
    {
        std::vector<stretching::Recipe> needs;
        for (auto u : usesSong())
            for (auto& p : parts)
                needs.push_back (recipeFor (p, partMatch (p, getMatch (*u))));
        return needs;
    },
    [this, song, parts, partMatch]
    {
    startStep();

    for (auto track : getTracks())
    {
        Array<te::WaveAudioClip*> uses;
        for (auto c : track->getClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                if (getOriginal (*w) == song.wav)
                    uses.add (w);
        if (uses.isEmpty())
            continue;

        te::Track* after = track;
        for (auto& part : parts)
        {
            auto t = edit->insertNewAudioTrack (te::TrackInsertPoint (*after, false), nullptr);
            t->setName (partName (part) + ", " + song.name);
            t->getVolumePlugin()->setVolumeDb (track->getVolumePlugin()->getVolumeDb());
            for (auto u : uses)
                if (auto match = partMatch (part, getMatch (*u)); auto c = insertClip (*t, partName (part), recipeFor (part, match).result(), u->getPosition()))
                {
                    setMatchOf (*c, part, match);
                    c->setGainDB (u->getGainDB());
                    c->setFadeIn (u->getFadeIn());
                    c->setFadeOut (u->getFadeOut());
                }
            after = t.get();
        }

        for (auto u : uses)
            u->removeFromParent();
        if (track->getClips().isEmpty())
            edit->deleteTrack (track);
    }

    changed();
    } });
}

//==============================================================================
namespace
{
    const Identifier originalID ("zebOriginal"), followsTempoID ("zebFollowsTempo"), followsKeyID ("zebFollowsKey"), extraID ("zebExtraSemitones"),
                     speedID ("zebSpeed"), semitonesID ("zebSemitones"), keyID ("zebKey");
}

File Session::getOriginal (te::Clip& c)
{
    auto path = c.state[originalID].toString();
    return File::isAbsolutePath (path) ? File (path) : c.getSourceFileReference().getFile();
}

File Session::songOf (const File& original)
{
    return original.getFileName() == "song.wav" ? original : original.getParentDirectory().getSiblingFile ("song.wav");
}

Session::Match Session::getMatch (te::Clip& c) const
{
    return { c.state[followsTempoID], c.state[followsKeyID], c.state[extraID], c.state.getProperty (speedID, 1.0), c.state[semitonesID] };
}

void Session::setMatchOf (te::WaveAudioClip& c, const File& original, const Match& m)
{
    auto um = &edit->getUndoManager();
    c.state.setProperty (originalID, original.getFullPathName(), um);
    c.state.setProperty (followsTempoID, m.followsTempo, um);
    c.state.setProperty (followsKeyID, m.followsKey, um);
    c.state.setProperty (extraID, m.extraSemitones, um);
    c.state.setProperty (speedID, m.speed, um);
    c.state.setProperty (semitonesID, m.semitones, um);
}

stretching::Recipe Session::recipeFor (const File& original, const Match& m)    { return { original, m.speed, m.semitones }; }

int Session::getKey() const     { return edit->state.getProperty (keyID, -1); }

double Session::speedFor (const SongInfo& info, double projectBpm) const
{
    if (info.bpm <= 0)
        return 1.0;
    double best = projectBpm / info.bpm;
    for (auto times : { 0.25, 0.5, 2.0, 4.0 })
        if (auto s = projectBpm / (info.bpm * times); std::abs (std::log (s)) < std::abs (std::log (best)) - 1e-9)
            best = s;
    return best;
}

std::vector<te::WaveAudioClip*> Session::getAudioClips() const
{
    std::vector<te::WaveAudioClip*> clips;
    for (auto t : getTracks())
        for (auto c : t->getClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                clips.push_back (w);
    return clips;
}

std::vector<Session::Target> Session::targetsFor (double bpm, int key, const std::function<void (te::WaveAudioClip&, Match&)>& change) const
{
    std::vector<Target> targets;
    for (auto c : getAudioClips())
    {
        auto now = getMatch (*c), m = now;
        if (change)
            change (*c, m);
        auto original = getOriginal (*c);
        auto info = SongInfo::load (songOf (original)).value_or (SongInfo());
        m.speed = m.followsTempo ? speedFor (info, bpm) : 1.0;
        m.semitones = jlimit (-24, 24, m.extraSemitones + (m.followsKey ? SongInfo::semitonesBetween (info.key, key) : 0));
        if (! original.existsAsFile())
        {
            m.speed = now.speed; // nothing to make a new version from
            m.semitones = now.semitones;
        }
        targets.push_back ({ c, m, recipeFor (original, m) });
    }
    return targets;
}

/** Swaps the clip's audio for the version at the new speed and pitch. It keeps its start and the same piece of music. */
void Session::retune (const Target& t)
{
    auto was = getMatch (*t.clip);
    auto pos = t.clip->getPosition();
    const auto scale = was.speed / t.match.speed;
    const auto file = t.recipe.result();
    if (t.clip->getSourceFileReference().getFile() != file)
        t.clip->getSourceFileReference().setToFile (file, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
    if (std::abs (scale - 1.0) > 1e-9)
        t.clip->setPosition ({ { pos.getStart(), pos.getLength() * scale }, pos.getOffset() * scale });
    setMatchOf (*t.clip, t.recipe.original, t.match);
}

/** Moves a clip by as little as possible so that the song's bars start on the project's grid. */
void Session::putOnBeat (te::WaveAudioClip& c, const SongInfo& info, double grid)
{
    if (info.bpm <= 0)
        return;
    auto pos = c.getPosition();
    auto bar = pos.getStart().inSeconds() - pos.getOffset().inSeconds() + info.firstBar / getMatch (c).speed;
    auto start = pos.getStart().inSeconds() + std::round (bar / grid) * grid - bar;
    while (start < -1e-6)
        start += grid;
    c.setStart (at (jmax (0.0, start)), false, true);
}

void Session::make (Change c)
{
    waiting.push_back (std::move (c));
    if (waiting.size() == 1 && ! rendering)
        runNextChange();
}

void Session::runNextChange()
{
    while (! waiting.empty())
    {
        std::vector<stretching::Recipe> missing;
        for (auto& r : waiting.front().needs())
            if (! r.isReady() && std::find (missing.begin(), missing.end(), r) == missing.end())
                missing.push_back (r);

        if (missing.empty())
        {
            auto next = std::move (waiting.front());
            waiting.pop_front();
            next.apply();
            continue;
        }
        if (++waiting.front().attempts > 5)
        {
            waiting.pop_front();
            if (onMatching) onMatching (isMatching(), "Couldn't match the songs, because the project kept changing. Try again.");
            continue;
        }
        if (onMatching) onMatching (true, {});
        return render (missing, [this] (bool ok)
        {
            String error;
            if (! ok && ! waiting.empty())
            {
                waiting.pop_front();
                error = "Couldn't change the song's speed or pitch. Is the disk full?";
            }
            runNextChange();
            if (onMatching && waiting.empty()) onMatching (false, error);
        });
    }
}

void Session::render (std::vector<stretching::Recipe> recipes, std::function<void (bool)> done)
{
    struct Batch { std::atomic<int> left; std::atomic<bool> ok { true }; };
    auto batch = std::make_shared<Batch>();
    batch->left = (int) recipes.size();
    rendering = true;
    for (auto& r : recipes)
        renderers.addJob ([this, r, batch, done, weak = WeakReference<Session> (this)]
        {
            if (! stretching::make (r, stopRendering))
                batch->ok = false;
            if (--batch->left == 0)
                MessageManager::callAsync ([weak, batch, done]
                {
                    if (weak == nullptr)
                        return;
                    weak->rendering = false;
                    done (batch->ok);
                });
        });
}

void Session::addMatched (const Song& song, const Array<File>& parts, double start, std::function<void (te::EditItemID)> done)
{
    // Worked out again at each step, since the project's tempo may change while audio is being made.
    auto files = parts.isEmpty() ? Array<File> { song.wav } : parts;
    auto plan = [this, song] (const File& file)
    {
        auto info = SongInfo::load (song.wav).value_or (SongInfo());
        const bool first = getTracks().isEmpty();
        Match m;
        m.followsTempo = info.bpm > 0 && info.steady;
        m.followsKey = info.key >= 0 && info.keyIsClear && file.getFileName() != "drums.wav";
        if (m.followsTempo && ! first)
            m.speed = speedFor (info, getBpm());
        if (m.followsKey && ! first)
            m.semitones = SongInfo::semitonesBetween (info.key, getKey());
        return m;
    };
    make ({ [files, plan]
    {
        std::vector<stretching::Recipe> needs;
        for (auto& f : files)
            needs.push_back (recipeFor (f, plan (f)));
        return needs;
    },
    [this, song, parts, files, plan, start, done]
    {
        auto info = SongInfo::load (song.wav).value_or (SongInfo());
        std::vector<Match> matches;
        for (auto& f : files)
            matches.push_back (plan (f));
        const bool first = getTracks().isEmpty();
        startStep();
        if (first && info.bpm > 0 && info.steady)
            edit->tempoSequence.getTempo (0)->setBpm (jlimit (40.0, 240.0, info.bpm));
        if ((first || getKey() < 0) && info.key >= 0 && info.keyIsClear)
            edit->state.setProperty (keyID, info.key, &edit->getUndoManager());

        te::EditItemID firstClip;
        for (size_t i = 0; i < matches.size(); ++i)
        {
            auto& f = files.getReference ((int) i);
            auto name = parts.isEmpty() ? song.name : partName (f);
            if (auto t = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr))
            {
                t->setName (parts.isEmpty() ? name : name + ", " + song.name);
                if (auto c = insertClip (*t, name, recipeFor (f, matches[i]).result(), { { at (start), lasting (song.length / matches[i].speed) }, {} }))
                {
                    setMatchOf (*c, f, matches[i]);
                    if (! firstClip.isValid()) firstClip = c->itemID;
                    if (matches[i].followsTempo)
                    {
                        // The song's first bar goes on the beat that was asked for, a bar later if its lead-in wouldn't fit.
                        auto s = std::round (start / getBeatLength()) * getBeatLength() - info.firstBar / matches[i].speed;
                        while (s < -1e-6)
                            s += getBeatLength() * 4;
                        c->setStart (at (jmax (0.0, s)), false, true);
                    }
                }
            }
        }
        changed();
        if (done) done (firstClip);
    } });
}

void Session::setMatch (const std::vector<te::EditItemID>& ids, std::function<void (Match&)> change)
{
    auto wanted = [ids, change] (te::WaveAudioClip& c, Match& m)
    {
        if (std::find (ids.begin(), ids.end(), c.itemID) != ids.end())
            change (m);
    };
    make ({ [this, wanted]
    {
        std::vector<stretching::Recipe> needs;
        for (auto& t : targetsFor (getBpm(), getKey(), wanted))
            needs.push_back (t.recipe);
        return needs;
    },
    [this, wanted]
    {
        startStep();
        for (auto& t : targetsFor (getBpm(), getKey(), wanted))
        {
            const bool starting = t.match.followsTempo && ! getMatch (*t.clip).followsTempo;
            retune (t);
            if (starting)
                if (auto info = SongInfo::load (songOf (t.recipe.original)))
                    putOnBeat (*t.clip, *info, getBeatLength());
        }
        changed();
    } });
}

void Session::correct (const File& songWav, const SongInfo& info)
{
    info.save (songWav);
    auto concerned = [songWav] (const Target& t) { return songOf (t.recipe.original) == songWav; };
    make ({ [this, concerned]
    {
        std::vector<stretching::Recipe> needs;
        for (auto& t : targetsFor (getBpm(), getKey()))
            if (concerned (t))
                needs.push_back (t.recipe);
        return needs;
    },
    [this, concerned, info]
    {
        startStep();
        for (auto& t : targetsFor (getBpm(), getKey()))
            if (concerned (t))
            {
                retune (t);
                if (t.match.followsTempo)
                    putOnBeat (*t.clip, info, getBeatLength());
            }
        changed();
    } });
}

void Session::setKey (int key)
{
    make ({ [this, key]
    {
        std::vector<stretching::Recipe> needs;
        for (auto& t : targetsFor (getBpm(), key))
            needs.push_back (t.recipe);
        return needs;
    },
    [this, key]
    {
        startStep();
        edit->state.setProperty (keyID, key, &edit->getUndoManager());
        for (auto& t : targetsFor (getBpm(), key))
            retune (t);
        changed();
    } });
}

void Session::tidyLibrary()
{
    const auto old = Time::getCurrentTime() - RelativeTime::days (30);
    for (auto& song : audioFolder().findChildFiles (File::findDirectories, false))
        for (auto& f : song.getChildFile ("matched").findChildFiles (File::findFiles, false, "*.wav"))
            if (f.getLastModificationTime() < old)
                f.deleteFile();
}

void Session::restoreMissing()
{
    // Stretched audio can always be made again from the song, so a missing file is no loss.
    std::vector<stretching::Recipe> missing;
    for (auto c : getAudioClips())
    {
        auto r = recipeFor (getOriginal (*c), getMatch (*c));
        if (! r.isReady() && r.original.existsAsFile())
            missing.push_back (r);
        else if (! r.changesNothing())
            r.result().setLastModificationTime (Time::getCurrentTime()); // still in use, see tidyLibrary
    }
    if (missing.empty())
        return;
    make ({ [missing] { return missing; }, [this, missing]
    {
        for (auto& r : missing)
            engine.getAudioFileManager().forceFileUpdate (te::AudioFile (engine, r.result()));
        edit->restartPlayback();
        changed();
    } });
}

//==============================================================================
te::MidiClip* Session::insertPattern (te::AudioTrack& track, Instrument instrument, double start)
{
    const bool drums = instrument == Instrument::drums;
    const auto length = 16.0 * getBeatLength(); // four bars
    auto clip = track.insertMIDIClip (drums ? "Drum pattern" : "Piano part", { at (start), lasting (length) }, nullptr);
    if (clip != nullptr)
        clip->setLoopRangeBeats ({ te::BeatPosition(), te::BeatDuration::fromBeats (drums ? 4.0 : 16.0) });
    return clip.get();
}

te::EditItemID Session::addInstrument (Instrument instrument, double start)
{
    startStep();
    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (track == nullptr)
        return {};

    StringArray taken;
    for (auto t : getTracks())
        taken.add (t->getName());
    const String base = instrument == Instrument::drums ? "New drums" : "New piano";
    auto name = base;
    for (int n = 2; taken.contains (name); ++n)
        name = base + " " + String (n);
    track->setName (name);
    track->pluginList.insertPlugin (InstrumentPlugin::createState (instrument), 0); // before the track's volume
    auto clip = insertPattern (*track, instrument, start);
    changed();
    return clip != nullptr ? clip->itemID : te::EditItemID();
}

te::EditItemID Session::addPattern (te::AudioTrack& track, double start)
{
    auto instrument = InstrumentPlugin::on (track);
    if (instrument == Instrument::none)
        return {};
    startStep();
    auto end = 1e9;
    for (auto c : track.getClips())
        if (auto s = c->getPosition().getStart().inSeconds(); s > start + 0.01)
            end = jmin (end, s);
    auto clip = insertPattern (track, instrument, start);
    if (clip != nullptr && clip->getPosition().getEnd().inSeconds() > end)
        clip->setEnd (at (end), true); // stops at the next clip instead of playing over it
    changed();
    return clip != nullptr ? clip->itemID : te::EditItemID();
}

void Session::setPatternLength (te::EditItemID id, double beats)
{
    auto c = getPattern (id);
    if (c == nullptr || beats <= 0)
        return;
    startStep();
    c->setLoopRangeBeats ({ te::BeatPosition(), te::BeatDuration::fromBeats (beats) });
    if (auto needed = beats * getBeatLength(); c->getPosition().getLength().inSeconds() < needed - 1e-6)
        c->setLength (lasting (needed), true); // so the whole pattern can be heard
    changed();
}

void Session::preview (te::EditItemID id, int pitch, int velocity)
{
    if (auto c = getPattern (id); c != nullptr && ! isExporting())
        if (auto t = c->getAudioTrack())
        {
            edit->getTransport().ensureContextAllocated();
            t->playGuideNote (pitch, te::MidiChannel (1), velocity, true, true, false);
        }
}

void Session::stopPreview (te::EditItemID id)
{
    if (auto c = getPattern (id))
        if (auto t = c->getAudioTrack())
            t->turnOffGuideNotes();
}

//==============================================================================
void Session::moveClips (const std::vector<te::EditItemID>& ids, double delta, int trackDelta)
{
    auto tracks = getTracks();
    double earliest = 1e9;
    int top = tracks.size(), bottom = 0;
    for (auto id : ids)
        if (auto c = getClip (id))
        {
            earliest = jmin (earliest, c->getPosition().getStart().inSeconds());
            auto i = tracks.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack()));
            top = jmin (top, i);
            bottom = jmax (bottom, i);
        }
    if (bottom < top)
        return;

    delta = jmax (delta, -earliest);
    trackDelta = jlimit (-top, tracks.size() - 1 - bottom, trackDelta);
    // Notes only make sense to the instrument they were written for, and songs have no business on its track.
    for (auto id : ids)
        if (auto c = getClip (id); c != nullptr && trackDelta != 0)
            if (auto from = dynamic_cast<te::AudioTrack*> (c->getTrack()))
                if (InstrumentPlugin::on (*from) != InstrumentPlugin::on (*tracks[tracks.indexOf (from) + trackDelta]))
                    trackDelta = 0;
    if (std::abs (delta) < 1e-9 && trackDelta == 0)
        return;

    startStep();
    for (auto id : ids)
        if (auto c = getClip (id))
        {
            auto i = tracks.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack()));
            c->setStart (c->getPosition().getStart() + lasting (delta), false, true);
            if (trackDelta != 0)
                c->moveTo (*tracks[i + trackDelta]);
        }
    changed();
}

void Session::trimClip (te::EditItemID id, bool leftEdge, double time)
{
    auto c = getClip (id);
    if (c == nullptr)
        return;
    auto pos = c->getPosition();
    auto start = pos.getStart().inSeconds(), end = pos.getEnd().inSeconds(), offset = pos.getOffset().inSeconds();
    startStep();
    if (auto pattern = getPattern (id))
    {
        // A pattern repeats in both directions, so either edge can be pulled out as far as you like.
        if (leftEdge)
        {
            auto s = jlimit (0.0, end - 0.05, time);
            auto repeat = pattern->getLoopLengthBeats().inBeats() * getBeatLength();
            auto o = offset + s - start;
            if (repeat > 0)
                o = std::fmod (std::fmod (o, repeat) + repeat, repeat);
            if (repeat - o < 1e-6)
                o = 0;
            c->setPosition ({ { at (s), at (end) }, lasting (o) });
        }
        else
            c->setPosition ({ { at (start), at (jmax (start + 0.05, time)) }, lasting (offset) });
        return changed();
    }

    auto sourceLength = getAudioClip (id) != nullptr ? getAudioClip (id)->getAudioFile().getLength() : end - start;
    if (leftEdge)
    {
        auto s = jlimit (jmax (0.0, start - offset), end - 0.05, time);
        c->setPosition ({ { at (s), at (end) }, lasting (offset + s - start) });
    }
    else
    {
        auto e = jlimit (start + 0.05, jmax (start + 0.05, start + sourceLength - offset), time);
        c->setPosition ({ { at (start), at (e) }, lasting (offset) });
    }
    changed();
}

void Session::cutClips (const std::vector<te::EditItemID>& ids, double time)
{
    startStep();
    for (auto id : ids)
        if (auto c = getClip (id))
            if (time > c->getPosition().getStart().inSeconds() + 0.01 && time < c->getPosition().getEnd().inSeconds() - 0.01)
                if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
                    t->splitClip (*c, at (time));
    changed();
}

std::vector<te::EditItemID> Session::repeatClips (const std::vector<te::EditItemID>& ids)
{
    // The copies go straight after the whole selection, so parts stay lined up with each other.
    double first = 1e9, last = 0;
    for (auto id : ids)
        if (auto c = getClip (id))
        {
            first = jmin (first, c->getPosition().getStart().inSeconds());
            last = jmax (last, c->getPosition().getEnd().inSeconds());
        }

    std::vector<te::EditItemID> made;
    startStep();
    for (auto id : ids)
        if (auto c = getClip (id))
            if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
            {
                auto state = c->state.createCopy();
                edit->createNewItemID().writeID (state, nullptr);
                if (auto copy = t->insertClipWithState (state))
                {
                    copy->setStart (c->getPosition().getStart() + lasting (last - first), false, true);
                    made.push_back (copy->itemID);
                }
            }
    changed();
    return made;
}

void Session::deleteClips (const std::vector<te::EditItemID>& ids)
{
    startStep();
    for (auto id : ids)
        if (auto c = getClip (id))
            c->removeFromParent();
    changed();
}

void Session::setClipGain (const std::vector<te::EditItemID>& ids, float db)
{
    for (auto id : ids)
        if (auto c = getAudioClip (id))
            c->setGainDB (db);
}

void Session::setClipFade (const std::vector<te::EditItemID>& ids, bool fadeIn, double seconds)
{
    for (auto id : ids)
        if (auto c = getAudioClip (id))
            fadeIn ? c->setFadeIn (lasting (seconds)) : c->setFadeOut (lasting (seconds));
}

void Session::deleteTrack (te::AudioTrack& t)
{
    startStep();
    edit->deleteTrack (&t);
    changed();
}

double Session::getBpm() const      { return edit->tempoSequence.getTempo (0)->getBpm(); }

void Session::setBpm (double bpm)
{
    bpm = jlimit (40.0, 240.0, bpm);
    make ({ [this, bpm]
    {
        std::vector<stretching::Recipe> needs;
        for (auto& t : targetsFor (bpm, getKey()))
            needs.push_back (t.recipe);
        return needs;
    },
    [this, bpm]
    {
        // Clips that follow the tempo stay on the same beat.
        auto targets = targetsFor (bpm, getKey());
        std::vector<double> beats;
        for (auto& t : targets)
            beats.push_back (t.clip->getPosition().getStart().inSeconds() / getBeatLength());
        startStep();
        std::vector<te::ClipPosition> before;
        for (auto& t : targets)
            before.push_back (t.clip->getPosition());
        edit->tempoSequence.getTempo (0)->setBpm (bpm);
        for (size_t i = 0; i < targets.size(); ++i)
            if (targets[i].match.followsTempo)
            {
                targets[i].clip->setPosition (before[i]); // the engine may have moved it already
                retune (targets[i]);
                targets[i].clip->setStart (at (beats[i] * getBeatLength()), false, true);
            }
        changed();
    } });
}

//==============================================================================
namespace
{
    /** Writes the finished file. Stacked songs can add up to more than a file can hold, which would
        distort, so a mix that is too loud is turned down by just enough. */
    String finishExport (const File& mix, const File& target, float& turnedDownDb)
    {
        AudioFormatManager formats;
        registerFormats (formats);
        std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (mix));
        if (reader == nullptr)
            return "The mix couldn't be read back.";

        float lowL, highL, lowR, highR;
        reader->readMaxLevels (0, reader->lengthInSamples, lowL, highL, lowR, highR);
        const auto peak = jmax (-lowL, highL, -lowR, highR);
        const bool isMp3 = target.hasFileExtension ("mp3");
        const auto limit = isMp3 ? 0.97f : 1.0f; // an MP3's peaks can come out slightly higher than they went in
        const auto gain = peak > limit ? limit * 0.999f / peak : 1.0f;
        turnedDownDb = peak > limit ? -Decibels::gainToDecibels (gain) : 0.0f;

        TemporaryFile temp (target);
        {
            std::unique_ptr<OutputStream> out = temp.getFile().createOutputStream();
            std::unique_ptr<AudioFormatWriter> writer;
            if (out != nullptr && isMp3)
                writer = createMp3Writer (out, reader->sampleRate);
            else if (out != nullptr)
                writer = WavAudioFormat().createWriterFor (out, AudioFormatWriterOptions().withSampleRate (reader->sampleRate)
                                                                    .withNumChannels (2).withBitsPerSample (24));
            if (writer == nullptr)
                return "Couldn't write to that folder.";

            AudioBuffer<float> block (2, 65536);
            for (int64 pos = 0; pos < reader->lengthInSamples; pos += block.getNumSamples())
            {
                auto n = (int) jmin ((int64) block.getNumSamples(), reader->lengthInSamples - pos);
                reader->read (&block, 0, n, pos, true, true);
                block.applyGain (0, n, gain);
                if (! writer->writeFromAudioSampleBuffer (block, 0, n))
                    return "Couldn't finish writing. Is the disk full?";
            }
            if (! writer->flush())
                return "Couldn't finish writing. Is the disk full?";
        }
        return temp.overwriteTargetFileWithTemporary() ? String() : String ("Couldn't write to that file. Is it open in another app?");
    }
}

void Session::exportMix (const File& file, std::function<void (String, float)> finished)
{
    if (exportHandle != nullptr)
        return finished ("An export is already running.", 0);
    if (edit->getLength().inSeconds() <= 0)
        return finished ("There's nothing to export yet.", 0);

    edit->getTransport().stop (false, true);

    auto temp = std::make_shared<TemporaryFile> (".wav");
    te::Renderer::Parameters p (*edit);
    p.tracksToDo = te::toBitSet (te::getAllTracks (*edit));
    p.destFile = temp->getFile();
    p.audioFormat = engine.getAudioFileFormatManager().getWavFormat();
    p.bitDepth = 32;
    p.sampleRateForAudio = 44100.0;
    p.time = { at (0), edit->getLength() };
    p.canRenderInMono = false;
    p.useMasterPlugins = true;
    p.checkNodesForAudio = false;
    for (auto t : getTracks())
        if (InstrumentPlugin::on (*t) != Instrument::none)
            p.endAllowance = lasting (4.0); // lets the last notes ring out, and stops early once they have

    exportHandle = te::EditRenderer::render (p, [weak = WeakReference<Session> (this), temp, file, finished] (tl::expected<File, std::string> result)
    {
        // Comes from the render thread, so finish on the message thread.
        float turnedDown = 0;
        String error = result ? finishExport (temp->getFile(), file, turnedDown) : String (result.error());
        MessageManager::callAsync ([weak, temp, finished, error, turnedDown]
        {
            if (weak == nullptr)
                return;
            weak->exportHandle.reset();
            finished (error, turnedDown);
        });
    });
}
