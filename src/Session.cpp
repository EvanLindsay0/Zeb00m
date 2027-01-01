#include "Session.h"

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
    exportHandle.reset();
    if (edit != nullptr)
        edit->getTransport().stop (false, true);
}

//==============================================================================
void Session::adopt (std::unique_ptr<te::Edit> newEdit, const File& file)
{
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
                if (! w->getSourceFileReference().getFile().existsAsFile())
                    missing.addIfNotAlreadyThere (w->getName());

    if (! missing.isEmpty())
        error = "Opened, but some audio is missing: " + missing.joinIntoString (", ");

    adopt (std::move (e), file);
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
                auto f = w->getSourceFileReference().getFile();
                if (f.getFileName() != "song.wav")
                    f = f.getParentDirectory().getSiblingFile ("song.wav");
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
    startStep();
    bool found = false;

    for (auto track : getTracks())
    {
        Array<te::WaveAudioClip*> uses;
        for (auto c : track->getClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                if (w->getSourceFileReference().getFile() == song.wav)
                    uses.add (w);
        if (uses.isEmpty())
            continue;

        found = true;
        te::Track* after = track;
        for (auto& part : parts)
        {
            auto t = edit->insertNewAudioTrack (te::TrackInsertPoint (*after, false), nullptr);
            t->setName (partName (part) + ", " + song.name);
            t->getVolumePlugin()->setVolumeDb (track->getVolumePlugin()->getVolumeDb());
            for (auto u : uses)
                if (auto c = insertClip (*t, partName (part), part, u->getPosition()))
                {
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

    if (! found)
        insertParts (song, parts, startIfUnused);
    changed();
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
    startStep();
    edit->tempoSequence.getTempo (0)->setBpm (jlimit (40.0, 240.0, bpm));
    changed();
}

//==============================================================================
namespace
{
    /** Writes the finished file. Stacked songs can add up to more than a WAV can hold, which would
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
        const auto gain = peak > 1.0f ? 0.999f / peak : 1.0f;
        turnedDownDb = peak > 1.0f ? -Decibels::gainToDecibels (gain) : 0.0f;

        TemporaryFile temp (target);
        {
            std::unique_ptr<OutputStream> out = temp.getFile().createOutputStream();
            std::unique_ptr<AudioFormatWriter> writer;
            if (out != nullptr)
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
        }
        return temp.overwriteTargetFileWithTemporary() ? String() : String ("Couldn't write to that file. Is it open in another app?");
    }
}

void Session::exportWav (const File& file, std::function<void (String, float)> finished)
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
