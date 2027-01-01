#include "MainComponent.h"

using namespace juce;

struct MainComponent::SongRow : Component
{
    SongRow (const String& n, const String& i) : name (n), info (i)
    {
        addAndMakeVisible (add);
        addAndMakeVisible (splitButton);
        look::makePrimary (splitButton);
        add.setTitle ("Add " + n);
        splitButton.setTitle ("Split " + n);
    }
    void paint (Graphics& g) override
    {
        g.setColour (look::raised.withAlpha (0.7f));
        g.fillRoundedRectangle (getLocalBounds().withTrimmedBottom (8).toFloat(), 7.0f);
        g.setColour (look::text);
        g.setFont (look::font (14.0f, true));
        g.drawText (name, 10, 7, getWidth() - 20, 20, Justification::centredLeft, true);
        g.setColour (look::quiet);
        g.setFont (look::font (12.5f));
        g.drawText (info, 10, 26, getWidth() - 20, 18, Justification::centredLeft, true);
    }
    void resized() override
    {
        auto r = getLocalBounds().withTrimmedBottom (8).reduced (10, 8).removeFromBottom (32);
        add.setBounds (r.removeFromLeft (52));
        r.removeFromLeft (6);
        splitButton.setBounds (r);
    }
    String name, info;
    TextButton add { "Add" }, splitButton { "Split into parts" };
};

//==============================================================================
MainComponent::MainComponent (PropertiesFile& p) : youtubePanel (p), settings (p)
{
    for (auto* c : std::initializer_list<Component*> { &timeline, &rewind, &play, &undo, &redo, &newButton, &open, &save, &exportButton, &audio, &zoomIn, &zoomOut,
                                                       &zoomFit, &position, &tempoLabel, &tempo, &keyLabel, &key, &matchNew, &songView, &importButton, &folderButton, 
                                                       &cut, &repeat, &remove, &gain, &fadeIn, &fadeOut, &gainLabel, &fadeInLabel, &fadeOutLabel, &drumsButton, &pianoButton,
                                                       &followTempo, &followKey, &pitch, &pitchLabel, &matchInfo, &correct })
        addAndMakeVisible (c);
    addAndMakeVisible (youtubeButton);
    addChildComponent (youtubePanel);
    addChildComponent (notes);
    addChildComponent (bar);
    addChildComponent (cancel);
    songView.setViewedComponent (&songList, false);
    songView.setScrollBarsShown (true, false);
    songView.setWantsKeyboardFocus (false);

    // Buttons must not swallow the space bar, which always plays and pauses.
    for (auto* b : std::initializer_list<Component*> { &rewind, &play, &undo, &redo, &newButton, &open, &save, &exportButton, &audio, &zoomIn, &zoomOut, &zoomFit,
                     &importButton, &folderButton, &youtubeButton, &cut, &repeat, &remove, &cancel, &drumsButton, &pianoButton,
                     &key, &matchNew, &followTempo, &followKey, &correct })
        b->setWantsKeyboardFocus (false);
    setWantsKeyboardFocus (true);

    look::makePrimary (play);
    rewind.setTooltip ("Back to the start (Home)");
    play.setTooltip ("Play or pause (Space)");
    undo.setTooltip ("Undo (Ctrl+Z)");
    redo.setTooltip ("Redo (Ctrl+Y)");
    save.setTooltip ("Save (Ctrl+S)");
    open.setTooltip ("Open a project (Ctrl+O)");
    audio.setTooltip ("Choose speakers or headphones");
    zoomIn.setTooltip ("Zoom in (Ctrl+mouse wheel)");
    zoomOut.setTooltip ("Zoom out (Ctrl+mouse wheel)");
    cut.setTooltip ("Cut the selected clips at the playhead (C)");
    repeat.setTooltip ("Add a copy straight after (Ctrl+D)");
    remove.setTooltip ("Delete the selected clips (Delete)");

    position.setFont (look::font (18.0f, true));
    position.setJustificationType (Justification::centred);
    tempoLabel.setColour (Label::textColourId, look::quiet);
    tempo.setFont (look::font (15.0f));
    tempo.setInputRestrictions (6, "0123456789.");
    tempo.setJustification (Justification::centred);
    tempo.setTitle ("Tempo in beats per minute");
    tempo.onReturnKey = [this] { applyTempo(); grabKeyboardFocus(); };
    tempo.onEscapeKey = [this] { tempo.setText (String (session.getBpm()), false); grabKeyboardFocus(); };
    tempo.onFocusLost = [this] { applyTempo(); };

    keyLabel.setColour (Label::textColourId, look::quiet);
    key.setTitle ("Key of the project");
    key.setTooltip ("Songs that follow the project's key are moved up or down to fit it");
    key.addItem ("None", 1);
    key.addSeparator();
    for (int i = 0; i < 24; ++i)
    {
        if (i == 12) key.addSeparator();
        key.addItem (SongInfo::keyName (i), i + 2);
    }
    key.onChange = [this] { if (auto id = key.getSelectedId(); id > 0 && jmax (-1, id - 2) != session.getKey()) session.setKey (jmax (-1, id - 2)); };
    matchNew.setTooltip ("Play songs you add at the project's tempo and in its key, with their beats lined up");
    matchNew.setToggleState (settings.getBoolValue ("matchNew", true), dontSendNotification);
    matchNew.onClick = [this] { settings.setValue ("matchNew", matchNew.getToggleState()); };

    rewind.onClick = [this] { session.edit->getTransport().setPosition ({}); };
    play.onClick = [this] { togglePlay(); };
    undo.onClick = [this] { session.undo(); };
    redo.onClick = [this] { session.redo(); };
    newButton.onClick = [this] { saveIfNeededThen ([this] { session.newProject(); say ("New project."); }); };
    open.onClick = [this]
    {
        saveIfNeededThen ([this]
        {
            chooseFile ("Open a project", startFolder(), "*.zeb", FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                        [this] (const File& f) { openProject (f); });
        });
    };
    save.onClick = [this] { saveProject(); };
    audio.onClick = [this] { showAudioSettings(); };
    zoomIn.onClick = [this] { timeline.zoomBy (1.5, 200); };
    zoomOut.onClick = [this] { timeline.zoomBy (1.0 / 1.5, 200); };
    zoomFit.onClick = [this] { timeline.zoomToFit(); };
    exportButton.setTooltip ("Save the whole mix as a sound file");
    exportButton.onClick = [this]
    {
        PopupMenu m;
        m.addItem ("MP3 (small, easy to share)", [this] { exportMix ("mp3"); });
        m.addItem ("WAV (full quality)", [this] { exportMix ("wav"); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (exportButton));
    };

    importButton.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Import songs", File (settings.getValue ("lastImport")), Session::getImportWildcard());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems, [this] (const FileChooser& c)
        {
            StringArray files;
            for (auto& f : c.getResults())
                files.add (f.getFullPathName());
            if (files.isEmpty())
                return;
            settings.setValue ("lastImport", File (files[0]).getParentDirectory().getFullPathName());
            importFiles (files, 0.0, true);
        });
    };
    folderButton.onClick = [this]
    {
        chooseFile ("Choose a folder to watch for songs", startFolder(), {}, FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const File& f)
        {
            settings.setValue ("importFolder", f.getFullPathName());
            std::erase_if (entries, [] (auto& e) { return ! e.song; });
            scanImportFolder();
            say ("Songs you put in " + f.getFileName() + " will show up in the list.");
        });
    };

    youtubeButton.onClick = [this] { showYouTube (! youtubePanel.isVisible()); };
    youtubePanel.onClose = [this] { showYouTube (false); };
    youtubePanel.onPreview = [this] { if (session.edit->getTransport().isPlaying()) togglePlay(); };

    drumsButton.setTooltip ("Add a drum track at the playhead");
    pianoButton.setTooltip ("Add a piano track at the playhead");
    drumsButton.onClick = [this] { addInstrument (Instrument::drums); };
    pianoButton.onClick = [this] { addInstrument (Instrument::piano); };
    notes.onEdit = [this] { timeline.repaint(); };

    cut.onClick = [this]
    {
        auto t = timeline.getPlayhead();
        bool hit = false;
        for (auto id : timeline.selection)
            if (auto c = session.getClip (id))
                hit = hit || (t > c->getPosition().getStart().inSeconds() && t < c->getPosition().getEnd().inSeconds());
        if (! hit)
            return say ("Put the playhead inside the clip first: click the bar numbers above it.");
        session.cutClips (timeline.selection, t);
    };
    repeat.onClick = [this] { timeline.select (session.repeatClips (timeline.selection)); };
    remove.onClick = [this] { session.deleteClips (timeline.selection); };

    auto setUp = [this] (Slider& s, double min, double max, double step, const String& suffix, std::function<void (double)> apply)
    {
        s.setSliderStyle (Slider::LinearHorizontal);
        s.setTextBoxStyle (Slider::TextBoxRight, false, 64, 24);
        s.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        s.setRange (min, max, step);
        s.setTextValueSuffix (suffix);
        s.setScrollWheelEnabled (false);
        s.setMouseClickGrabsKeyboardFocus (false); // the arrow keys belong to the clips
        s.onDragStart = [this] { session.edit->getUndoManager().beginNewTransaction(); };
        s.onValueChange = [&s, apply, this] { apply (s.getValue()); timeline.repaint(); };
    };
    setUp (gain, -30.0, 12.0, 0.1, " dB", [this] (double v) { session.setClipGain (timeline.selection, (float) v); });
    setUp (fadeIn, 0.0, 10.0, 0.05, " s", [this] (double v) { session.setClipFade (timeline.selection, true, v); });
    setUp (fadeOut, 0.0, 10.0, 0.05, " s", [this] (double v) { session.setClipFade (timeline.selection, false, v); });
    pitch.setSliderStyle (Slider::LinearHorizontal);
    pitch.setTextBoxStyle (Slider::TextBoxRight, false, 64, 24);
    pitch.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    pitch.setRange (-12.0, 12.0, 1.0);
    pitch.setScrollWheelEnabled (false);
    pitch.setMouseClickGrabsKeyboardFocus (false);
    pitch.setChangeNotificationOnlyOnRelease (true); // each new pitch takes a moment to make
    pitch.setDoubleClickReturnValue (true, 0.0);
    pitch.setTitle ("Pitch in semitones");
    pitch.setTooltip ("Semitones up or down, on top of following the key. Double-click for none.");
    pitch.onValueChange = [this] { session.setMatch (timeline.selection, [v = roundToInt (pitch.getValue())] (Session::Match& m) { m.extraSemitones = v; }); };
    followTempo.onClick = [this] { session.setMatch (timeline.selection, [on = followTempo.getToggleState()] (Session::Match& m) { m.followsTempo = on; }); };
    followKey.onClick = [this]
    {
        const bool on = followKey.getToggleState();
        if (auto c = selectedAudio(); on && c != nullptr && session.getKey() < 0)
            if (auto info = SongInfo::load (Session::songOf (Session::getOriginal (*c))))
                session.setKey (info->key); // nothing to follow yet, so this song sets it
        session.setMatch (timeline.selection, [on] (Session::Match& m) { m.followsKey = on; });
    };
    correct.setTooltip ("Fix the song's tempo, beat or key if the app heard it wrong");
    correct.onClick = [this] { showCorrections(); };
    matchInfo.setColour (Label::textColourId, look::quiet);
    matchInfo.setMinimumHorizontalScale (0.8f);

    gain.setDoubleClickReturnValue (true, 0.0);
    gain.setTitle ("Clip volume");
    fadeIn.setTitle ("Fade in");
    fadeOut.setTitle ("Fade out");

    cancel.onClick = [this] { splitter.cancel(); working = false; say ("Separation cancelled."); resized(); rebuildSongRows(); };
    splitter.onProgress = [this] (const String& text, double p) { progress = p; say (text); };
    splitter.onFinished = [this] (Song s, Array<File> parts, String error)
    {
        working = false;
        if (error.isNotEmpty())
            say ("Couldn't split " + s.name + ". " + error);
        else
        {
            session.replaceWithParts (s, parts);
            auto saved = StemSplitter::getSavedFolder (s, parts.size() > 4 ? StemSplitter::Kind::withPianoAndGuitar : StemSplitter::Kind::best);
            say (s.name + " is now " + String (parts.size()) + " tracks."
                 + (saved == File() ? String (" The parts couldn't be saved to your Separated songs folder.") : " Saved in " + saved.getFullPathName() + "."));
        }
        resized();
        rebuildSongRows();
    };

    session.onChange = [this] { timeline.rebuild(); refreshSongs(); refreshSelection(); if (onTitleChange) onTitleChange(); };
    session.onMatching = [this] (bool busy, String error)
    {
        say (busy ? "Matching tempo and key..." : error.isNotEmpty() ? error : "Matched.");
        refreshSelection();
    };
    session.onEditSwapped = [this] { timeline.releaseEdit(); notes.releaseEdit(); };
    timeline.onSelectionChange = [this] { refreshSelection(); };
    timeline.onFilesDropped = [this] (const StringArray& f, double t) { importFiles (f, t, true); };

    say ("Import a song, then split it into parts to start a mashup.");
    timeline.rebuild();
    loadSplitSongs();
    scanImportFolder();
    rebuildSongRows();
    startTimerHz (15);
    setSize (1360, 820);
}

MainComponent::~MainComponent()
{
    stopTimer();
    splitter.cancel();
    decoder.removeAllJobs (true, 30000);
    session.onChange = nullptr;
    session.onMatching = nullptr;
    session.onEditSwapped = nullptr;
    timeline.onSelectionChange = nullptr;
}

//==============================================================================
String MainComponent::getTitle() const
{
    return (session.projectFile == File() ? String ("Untitled") : session.projectFile.getFileNameWithoutExtension()) + " - Zeb00m";
}

File MainComponent::startFolder() const
{
    return session.projectFile == File() ? Session::getLibraryFolder() : session.projectFile.getParentDirectory();
}

void MainComponent::say (const String& s)   { status = s; repaint (statusArea); }

void MainComponent::chooseFile (const String& title, const File& start, const String& pattern, int flags, std::function<void (const File&)> done)
{
    chooser = std::make_unique<FileChooser> (title, start, pattern);
    chooser->launchAsync (flags, [this, done] (const FileChooser& c)
    {
        if (auto f = c.getResult(); f != File())
            done (f);
        grabKeyboardFocus();
    });
}

void MainComponent::showYouTube (bool on)
{
    if (! on)
        youtubePanel.stopPreview();
    youtubePanel.setVisible (on);
    resized();
    if (on) youtubePanel.focusInput();
    else    grabKeyboardFocus();
}

void MainComponent::togglePlay()
{
    auto& t = session.edit->getTransport();
    if (session.isExporting())
        return say ("Wait for the export to finish first.");
    if (t.isPlaying())
        return t.stop (false, false);
    if (session.edit->getLength().inSeconds() <= 0)
        return say ("Nothing to play yet. Import a song first.");
    if (t.getPosition() >= te::TimePosition() + session.edit->getLength())
        t.setPosition ({});
    if (session.engine.getDeviceManager().deviceManager.getCurrentAudioDevice() == nullptr)
        say ("No speakers or headphones found. Click Audio to choose some.");
    t.play (false);
}

void MainComponent::applyTempo()
{
    auto v = tempo.getText().getDoubleValue();
    if (v > 0 && std::abs (v - session.getBpm()) > 0.001)
        session.setBpm (v);
    tempo.setText (String (session.getBpm()), false);
}

void MainComponent::openProject (const File& f)
{
    String error;
    if (session.openProject (f, error))
        timeline.zoomToFit();
    say (error.isEmpty() ? "Opened " + f.getFileNameWithoutExtension() + "." : error);
}

void MainComponent::saveProject (std::function<void()> then)
{
    auto write = [this, then] (const File& target)
    {
        auto f = target.withFileExtension ("zeb");
        if (! session.saveProject (f))
            return say ("Couldn't save to " + f.getFullPathName() + ".");
        say ("Saved " + f.getFileName() + ".");
        if (onTitleChange) onTitleChange();
        if (then) then();
    };
    if (session.projectFile != File())
        return write (session.projectFile);
    chooseFile ("Save the project", startFolder().getChildFile ("My mashup.zeb"), "*.zeb",
                FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting, write);
}

void MainComponent::addInstrument (Instrument instrument)
{
    const bool first = session.getTracks().isEmpty();
    auto id = session.addInstrument (instrument, timeline.barBefore (timeline.getPlayhead()));
    if (! id.isValid())
        return say ("Couldn't add a track.");
    if (first)
    {
        timeline.zoomToFit();
        timeline.zoomBy (0.5, 0); // leaves room to make it longer
    }
    timeline.select ({ id });
    say ("Added at bar " + String (roundToInt (session.getClip (id)->getPosition().getStart().inSeconds() / session.getBeatLength() / 4.0) + 1)
         + ". Drag the clip's right edge to repeat the pattern for longer.");
}

void MainComponent::saveIfNeededThen (std::function<void()> next)
{
    if (! session.hasUnsavedChanges())
        return next();
    AlertWindow::showYesNoCancelBox (MessageBoxIconType::QuestionIcon, "Save your changes?", "This project has changes you haven't saved.",
                                     "Save", "Don't save", "Cancel", this, ModalCallbackFunction::create ([this, next] (int r)
    {
        if (r == 1)      saveProject (next);
        else if (r == 2) next();
    }));
}

void MainComponent::exportMix (const String& extension)
{
    auto name = session.projectFile == File() ? String ("My mix") : session.projectFile.getFileNameWithoutExtension();
    chooseFile ("Export the mix", startFolder().getChildFile (name + "." + extension), "*." + extension,
                FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting, [this, extension] (const File& f)
    {
        auto target = f;
        if (! f.hasFileExtension (extension)) // typed without it, so the save window hasn't asked about replacing this name
            target = f.getSiblingFile (f.getFileName() + "." + extension).getNonexistentSibling();
        say ("Exporting...");
        exportButton.setEnabled (false);
        session.exportMix (target, [this, target] (String error, float turnedDown)
        {
            exportButton.setEnabled (true);
            say (error.isNotEmpty() ? error
                 : "Exported to " + target.getFullPathName()
                     + (turnedDown > 0.05f ? ". The mix was too loud, so it was turned down " + String (turnedDown, 1) + " dB to avoid distortion." : String()));
        });
    });
}

void MainComponent::showAudioSettings()
{
    DialogWindow::LaunchOptions o;
    o.dialogTitle = "Audio";
    o.dialogBackgroundColour = look::panel;
    auto* c = new AudioDeviceSelectorComponent (session.engine.getDeviceManager().deviceManager, 0, 0, 1, 2, false, false, true, false);
    c->setSize (480, 320);
    o.content.setOwned (c);
    o.launchAsync();
}

//==============================================================================
void MainComponent::importFiles (const StringArray& files, double start, bool addToTimeline)
{
    for (auto& path : files)
    {
        say ("Importing " + File (path).getFileNameWithoutExtension() + "...");
        decoder.addJob ([weak = WeakReference<MainComponent> (this), path, start, addToTimeline]
        {
            String error;
            auto song = Session::importAudio (File (path), error);
            if (song) SongInfo::get (song->wav);
            MessageManager::callAsync ([weak, song, error, path, start, addToTimeline]
            {
                if (weak == nullptr)
                    return;
                if (! song)
                    return weak->say (error);
                weak->listSong (File (path), *song);
                weak->say ("Imported " + song->name + ".");
                if (addToTimeline)
                    weak->add (*song, {}, start);
                weak->rebuildSongRows();
            });
        });
    }
}

void MainComponent::listSong (const File& source, const Song& song)
{
    // One row for each song, however many files or projects it came from.
    auto e = std::find_if (entries.begin(), entries.end(), [&] (auto& x) { return x.source == source || (x.song && x.song->wav == song.wav); });
    if (e == entries.end())
        e = entries.insert (entries.end(), { source, song, song.name });
    e->song = song;
    e->settled = true;
    auto keep = (size_t) std::distance (entries.begin(), e);
    for (size_t i = entries.size(); --i > keep;)
        if (entries[i].source == source || (entries[i].song && entries[i].song->wav == song.wav))
        {
            if (entries[keep].source == File())
                entries[keep].source = entries[i].source;
            entries.erase (entries.begin() + (int) i);
        }
}

void MainComponent::loadSplitSongs()
{
    decoder.addJob ([weak = WeakReference<MainComponent> (this)]
    {
        Session::tidyLibrary();
        auto songs = StemSplitter::findSplitSongs();
        // Songs split before this folder existed get their readable copies now.
        for (auto& s : songs)
            for (auto k : { StemSplitter::Kind::best, StemSplitter::Kind::withPianoAndGuitar })
                if (String ignored; StemSplitter::getSavedFolder (s, k) == File() && ! StemSplitter::wasSaved (s, k))
                    StemSplitter::saveReadableCopies (s, k, ignored);

        MessageManager::callAsync ([weak, songs]
        {
            if (weak == nullptr)
                return;
            for (auto& s : songs)
                weak->listSong (File(), s);
            weak->rebuildSongRows();
            weak->listenTo (songs);
        });
    });
}

void MainComponent::listenTo (std::vector<Song> songs)
{
    std::erase_if (songs, [] (auto& s) { return SongInfo::load (s.wav).has_value(); });
    if (! songs.empty())
        decoder.addJob ([weak = WeakReference<MainComponent> (this), songs]
        {
            for (auto& s : songs)
                SongInfo::get (s.wav);
            MessageManager::callAsync ([weak] { if (weak != nullptr) { weak->rebuildSongRows(); weak->refreshSelection(); } });
        });
}

void MainComponent::withInfo (const Song& s, std::function<void()> use)
{
    if (SongInfo::load (s.wav))
        return use();
    say ("Listening to " + s.name + "...");
    decoder.addJob ([weak = WeakReference<MainComponent> (this), s, use]
    {
        SongInfo::get (s.wav);
        MessageManager::callAsync ([weak, use] { if (weak != nullptr) { use(); weak->rebuildSongRows(); } });
    });
}

void MainComponent::add (const Song& s, const Array<File>& parts, double start)
{
    withInfo (s, [this, s, parts, start]
    {
        const bool first = session.getTracks().isEmpty();
        if (! matchNew.getToggleState())
        {
            if (parts.isEmpty()) session.addSong (s, start);
            else                 session.addParts (s, parts, start);
            if (first) timeline.zoomToFit();
            return;
        }
        session.addMatched (s, parts, start, [this, s, first] (te::EditItemID id)
        {
            if (first) timeline.zoomToFit();
            auto c = session.getClip (id);
            if (c == nullptr)
                return;
            auto info = SongInfo::load (s.wav).value_or (SongInfo());
            auto m = session.getMatch (*c);
            String text;
            if (info.bpm <= 0)          text = "No clear beat found in " + s.name + ", so it plays at its own speed.";
            else if (! info.steady)     text = "The tempo of " + s.name + " changes along the way, so it plays at its own speed.";
            else if (first)             text = s.name + " sets the project to " + SongInfo::bpmText (info.bpm) + " BPM" + (info.key >= 0 && info.keyIsClear ? ", " + info.describe().fromFirstOccurrenceOf (", ", false, false) : String()) + ".";
            else                        text = s.name + " p" + describeMatch (*c).substring (1) + (std::abs (std::log (m.speed)) > 0.2 ? " That's a big change in speed, so it may sound rough." : "");
            if (info.bpm > 0 && ! info.keyIsClear)
                text << " Its key isn't clear, so that was left alone. Click the clip, then Correct, to set it.";
            // Said last, after the general message that matching has finished.
            MessageManager::callAsync ([weak = WeakReference<MainComponent> (this), text] { if (weak != nullptr) weak->say (text); });
        });
    });
}

te::WaveAudioClip* MainComponent::selectedAudio() const
{
    for (auto id : timeline.selection)
        if (auto c = session.getAudioClip (id))
            return c;
    return nullptr;
}

String MainComponent::describeMatch (te::Clip& c) const
{
    auto m = session.getMatch (c);
    StringArray s;
    if (auto percent = (m.speed - 1.0) * 100.0; std::abs (percent) >= 0.05)
        s.add ((std::abs (percent) < 9.95 ? String (std::abs (percent), 1) : String (roundToInt (std::abs (percent)))) + (percent > 0 ? "% faster" : "% slower"));
    if (m.semitones != 0)
        s.add (String (std::abs (m.semitones)) + (std::abs (m.semitones) == 1 ? " semitone " : " semitones ") + (m.semitones > 0 ? "up" : "down"));
    return s.isEmpty() ? String ("Plays as recorded.") : "Plays " + s.joinIntoString (", ") + ".";
}

void MainComponent::showCorrections()
{
    auto c = selectedAudio();
    if (c == nullptr)
        return;
    const auto wav = Session::songOf (Session::getOriginal (*c));
    const auto info = SongInfo::load (wav).value_or (SongInfo());
    const auto id = c->itemID;
    auto fix = [this, wav, info] (std::function<void (SongInfo&)> change)
    {
        auto i = info;
        change (i);
        if (i.bpm > 0)
            i.firstBar = std::fmod (i.firstBar, i.barLength());
        session.correct (wav, i);
        rebuildSongRows();
    };
    auto setTempo = [fix] (double bpm) { fix ([bpm] (SongInfo& i) { i.bpm = bpm; i.steady = true; }); };

    PopupMenu m, keys;
    if (info.bpm > 0)
    {
        m.addItem ("Tempo is double: " + SongInfo::bpmText (info.bpm * 2) + " BPM", info.bpm * 2 <= 400, false, [=] { setTempo (info.bpm * 2); });
        m.addItem ("Tempo is half: " + SongInfo::bpmText (info.bpm / 2) + " BPM", info.bpm / 2 >= 20, false, [=] { setTempo (info.bpm / 2); });
    }
    m.addItem ("Type the tempo...", [this, info, setTempo]
    {
        auto* w = new AlertWindow ("Song tempo", "Beats per minute:", MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("bpm", info.bpm > 0 ? SongInfo::bpmText (info.bpm) : String());
        w->getTextEditor ("bpm")->setInputRestrictions (7, "0123456789.");
        w->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([w, setTempo] (int r)
        {
            if (auto v = w->getTextEditorContents ("bpm").getDoubleValue(); r == 1 && v >= 20 && v <= 400)
                setTempo (v);
        }), true);
    });
    m.addItem ("A bar starts at the playhead", info.bpm > 0, false, [this, id, fix]
    {
        if (auto clip = session.getClip (id))
        {
            auto p = clip->getPosition();
            auto inSong = (timeline.getPlayhead() - p.getStart().inSeconds() + p.getOffset().inSeconds()) * session.getMatch (*clip).speed;
            fix ([inSong] (SongInfo& i) { i.firstBar = inSong - std::floor (inSong / i.barLength()) * i.barLength(); });
        }
    });
    m.addSeparator();
    for (int k = 0; k < 24; ++k)
    {
        if (k == 12) keys.addColumnBreak();
        keys.addItem (SongInfo::keyName (k), true, k == info.key, [fix, k] { fix ([k] (SongInfo& i) { i.key = k; i.keyIsClear = true; }); });
    }
    m.addSubMenu ("The key is", keys);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (correct));
}

void MainComponent::nudge (double beats)
{
    session.moveClips (timeline.selection, beats * session.getBeatLength(), 0);
}

void MainComponent::refreshSongs()
{
    bool added = false;
    std::vector<Song> unheard;
    for (auto& s : session.getSongsInProject())
        if (std::none_of (entries.begin(), entries.end(), [&] (auto& e) { return e.song && e.song->wav == s.wav; }))
        {
            entries.push_back ({ File(), s, s.name });
            added = true;
            unheard.push_back (s);
        }
    if (added)
    {
        rebuildSongRows();
        listenTo (unheard);
    }
}

void MainComponent::scanImportFolder()
{
    auto path = settings.getValue ("importFolder");
    if (path.isEmpty())
        return;
    folderButton.setButtonText ("Folder: " + File (path).getFileName());
    folderButton.setTooltip (path + ". Click to change it.");

    bool changed = false;
    std::vector<std::pair<File, Song>> imported;
    auto found = File (path).findChildFiles (File::findFiles, false, Session::getImportWildcard());
    for (auto& f : found)
    {
        auto e = std::find_if (entries.begin(), entries.end(), [&] (auto& x) { return x.source == f; });
        if (e == entries.end())
            entries.push_back ({ f, {}, f.getFileNameWithoutExtension(), f.getSize(), false });
        else if (! e->settled)
        {
            // Listed only once its size holds still, so a half-copied file is never decoded.
            auto size = f.getSize();
            e->settled = size == e->size && size > 0;
            e->size = size;
            changed = changed || e->settled;
            if (e->settled)
                if (auto song = Session::findImported (f))
                    imported.push_back ({ f, *song });
        }
    }
    for (auto& [file, song] : imported)
        listSong (file, song);
    if (std::erase_if (entries, [&] (auto& e) { return ! e.song && ! found.contains (e.source); }) > 0 || changed)
        rebuildSongRows();
}

void MainComponent::withSong (const Entry& entry, std::function<void (const Song&)> use)
{
    if (entry.song)
        return withInfo (*entry.song, [use, s = *entry.song] { use (s); });

    auto source = entry.source;
    say ("Importing " + entry.name + "...");
    decoder.addJob ([weak = WeakReference<MainComponent> (this), source, use]
    {
        String error;
        auto song = Session::importAudio (source, error);
        if (song) SongInfo::get (song->wav);
        MessageManager::callAsync ([weak, song, error, source, use]
        {
            if (weak == nullptr)
                return;
            if (! song)
                return weak->say (error);
            weak->listSong (source, *song);
            weak->say ("Imported " + song->name + ".");
            use (*song);
            weak->rebuildSongRows();
        });
    });
}

void MainComponent::showSplitMenu (const Entry& e, Component& button)
{
    PopupMenu m;
    m.addItem ("Vocals, drums, bass and other (best quality)", [this, e] { withSong (e, [this] (const Song& s) { split (s, StemSplitter::Kind::best); }); });
    m.addItem ("Piano and guitar too (faster, less clean)", [this, e] { withSong (e, [this] (const Song& s) { split (s, StemSplitter::Kind::withPianoAndGuitar); }); });
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (button));
}

void MainComponent::showPartsMenu (const Song& s, Component& button)
{
    using Kind = StemSplitter::Kind;
    PopupMenu m;
    bool both = ! StemSplitter::findParts (s, Kind::best).isEmpty() && ! StemSplitter::findParts (s, Kind::withPianoAndGuitar).isEmpty();
    for (auto k : { Kind::best, Kind::withPianoAndGuitar })
    {
        auto parts = StemSplitter::findParts (s, k);
        if (parts.isEmpty())
            continue;
        if (both)
            m.addSectionHeader (k == Kind::best ? "Best quality" : "With piano and guitar");
        m.addItem ("All " + String (parts.size()) + " parts", [this, s, parts]
        {
            // Takes the place of the whole song where the project uses it.
            bool used = false;
            for (auto t : session.getTracks())
                for (auto c : t->getClips())
                    used = used || Session::getOriginal (*c) == s.wav;
            if (used) session.replaceWithParts (s, parts);
            else      add (s, parts, timeline.getPlayhead());
        });
        for (auto& p : parts)
            m.addItem ("Only " + Session::partName (p).toLowerCase(), [this, s, p] { add (s, { p }, timeline.getPlayhead()); });
        m.addItem ("Show the files", [this, s, k]
        {
            String error;
            auto folder = StemSplitter::saveReadableCopies (s, k, error);
            if (folder == File())
                return say (error);
            folder.startAsProcess();
        });
        m.addSeparator();
    }
    if (! both)
    {
        auto other = StemSplitter::findParts (s, Kind::best).isEmpty() ? Kind::best : Kind::withPianoAndGuitar;
        m.addItem (other == Kind::best ? "Split again in best quality" : "Split again with piano and guitar", ! working, false, [this, s, other] { split (s, other); });
    }
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (button));
}

void MainComponent::split (const Song& s, StemSplitter::Kind kind)
{
    if (! splitter.start (s, kind))
        return say ("Another song is being split. Try again when it finishes.");
    working = true;
    progress = -1;
    say ("Splitting " + s.name);
    resized();
    rebuildSongRows();
}

void MainComponent::rebuildSongRows()
{
    // Deferred, because a row's own button can be what caused this.
    MessageManager::callAsync ([weak = WeakReference<MainComponent> (this)]
    {
        if (weak == nullptr)
            return;
        auto& m = *weak;
        m.rows.clear();
        int y = 0;
        for (size_t i = 0; i < m.entries.size(); ++i)
        {
            auto& e = m.entries[i];
            if (! e.settled)
                continue;
            auto secs = e.song ? roundToInt (e.song->length) : 0;
            const bool hasParts = e.song && (! StemSplitter::findParts (*e.song, StemSplitter::Kind::best).isEmpty()
                                             || ! StemSplitter::findParts (*e.song, StemSplitter::Kind::withPianoAndGuitar).isEmpty());
            auto heard = e.song ? SongInfo::load (e.song->wav).value_or (SongInfo()).describe() : String();
            auto* row = m.rows.add (new SongRow (e.name, e.song ? String (secs / 60) + ":" + String (secs % 60).paddedLeft ('0', 2) + (heard.isEmpty() ? "" : ", " + heard)
                                                                : String ("In your import folder")));
            row->add.onClick = [&m, e] { m.withSong (e, [&m] (const Song& s) { m.add (s, {}, m.timeline.getPlayhead()); }); };
            if (hasParts)
            {
                row->splitButton.setButtonText ("Add parts");
                row->splitButton.setTitle ("Add parts of " + e.name);
                row->splitButton.onClick = [&m, song = *e.song, row] { m.showPartsMenu (song, row->splitButton); };
            }
            else
            {
                row->splitButton.onClick = [&m, e, row] { m.showSplitMenu (e, row->splitButton); };
                row->splitButton.setEnabled (! m.working);
            }
            for (auto* b : { &row->add, &row->splitButton })
                b->setWantsKeyboardFocus (false);
            row->setBounds (0, y, m.songView.getMaximumVisibleWidth(), 98);
            y += 98;
            m.songList.addAndMakeVisible (row);
        }
        m.songList.setSize (m.songView.getMaximumVisibleWidth(), jmax (1, y));
        for (auto* r : m.rows)
            r->setSize (m.songView.getMaximumVisibleWidth(), 98);
    });
}

//==============================================================================
bool MainComponent::isEditingNotes() const
{
    return timeline.selection.size() == 1 && session.getPattern (timeline.selection.front()) != nullptr;
}

int MainComponent::panelHeight() const
{
    return isEditingNotes() ? jmin (330, getHeight() * 45 / 100) : selectedAudio() != nullptr ? 192 : 132;
}

void MainComponent::refreshSelection()
{
    const bool any = ! timeline.selection.empty();
    for (auto* c : std::initializer_list<Component*> { &cut, &repeat, &remove })
        c->setVisible (any);

    auto audioClip = selectedAudio();
    for (auto* c : std::initializer_list<Component*> { &gain, &fadeIn, &fadeOut, &gainLabel, &fadeInLabel, &fadeOutLabel,
                                                       &followTempo, &followKey, &pitch, &pitchLabel, &matchInfo, &correct })
        c->setVisible (audioClip != nullptr);
    if (audioClip != nullptr)
    {
        gain.setValue (audioClip->getGainDB(), dontSendNotification);
        fadeIn.setValue (audioClip->getFadeIn().inSeconds(), dontSendNotification);
        fadeOut.setValue (audioClip->getFadeOut().inSeconds(), dontSendNotification);
    }

    if (audioClip != nullptr)
    {
        const auto original = Session::getOriginal (*audioClip);
        const auto info = SongInfo::load (Session::songOf (original)).value_or (SongInfo());
        const auto m = session.getMatch (*audioClip);
        const bool drums = original.getFileName() == "drums.wav";
        followTempo.setToggleState (m.followsTempo, dontSendNotification);
        followTempo.setEnabled (info.bpm > 0);
        followKey.setToggleState (m.followsKey, dontSendNotification);
        followKey.setEnabled (info.key >= 0 && ! drums);
        pitch.setValue (m.extraSemitones, dontSendNotification);
        matchInfo.setText ((info.describe().isEmpty() ? String ("No beat or key found.") : "Song: " + info.describe() + ".") + " "
                               + describeMatch (*audioClip), dontSendNotification);
    }

    notes.show (isEditingNotes() ? timeline.selection.front() : te::EditItemID());
    notes.setVisible (isEditingNotes());
    if (panelArea.getHeight() != panelHeight())
        resized(); // notes need the most room, and a plain hint the least
    repaint (panelArea);
}

void MainComponent::timerCallback()
{
    auto& t = session.edit->getTransport();
    play.show (t.isPlaying() ? look::TransportButton::Shape::pause : look::TransportButton::Shape::play);
    auto beats = t.getPosition().inSeconds() / session.getBeatLength() + 1e-6;
    position.setText (String ((int) (beats / 4) + 1) + "." + String ((int) std::fmod (beats, 4.0) + 1), dontSendNotification);
    undo.setEnabled (session.edit->getUndoManager().canUndo());
    redo.setEnabled (session.edit->getUndoManager().canRedo());
    if (! key.isPopupActive())
    {
        if (session.getKey() >= 24) key.setText (SongInfo::keyName (session.getKey()), dontSendNotification); // major or minor isn't known
        else                        key.setSelectedId (session.getKey() < 0 ? 1 : session.getKey() + 2, dontSendNotification);
    }
    if (! tempo.hasKeyboardFocus (true))
        tempo.setText (String (session.getBpm()), false);
    if (t.isPlaying() && t.getPosition() >= te::TimePosition() + session.edit->getLength() + te::TimeDuration::fromSeconds (0.5))
        t.stop (false, false);
    if (++tick % 30 == 0)
        scanImportFolder();
}

bool MainComponent::keyPressed (const KeyPress& k)
{
    auto ctrl = k.getModifiers().isCommandDown();
    auto pressed = k.getKeyCode() >= 'a' && k.getKeyCode() <= 'z' ? k.getKeyCode() - 'a' + 'A' : k.getKeyCode(); // letters come in either case
    auto is = [&] (int code) { return pressed == code; };
    if (k == KeyPress::spaceKey)                                     { togglePlay(); return true; }
    if (is (KeyPress::homeKey))                                      { rewind.triggerClick(); return true; }
    if (is (KeyPress::deleteKey) || is (KeyPress::backspaceKey))     { if (! notes.deleteSelectedNotes() && ! timeline.selection.empty()) remove.triggerClick(); return true; }
    if (is (KeyPress::escapeKey))                                    { timeline.select ({}); return true; }
    if (is (KeyPress::leftKey) || is (KeyPress::rightKey))
    {
        // One beat, a whole bar with Shift, or a hundredth of a beat with Alt for lining things up by ear.
        auto step = k.getModifiers().isShiftDown() ? 4.0 : k.getModifiers().isAltDown() ? 0.01 : 1.0;
        nudge (is (KeyPress::leftKey) ? -step : step);
        return true;
    }
    if (ctrl && is ('Z'))    { k.getModifiers().isShiftDown() ? session.redo() : session.undo(); return true; }
    if (ctrl && is ('Y'))    { session.redo(); return true; }
    if (ctrl && is ('S'))    { saveProject(); return true; }
    if (ctrl && is ('O'))    { open.triggerClick(); return true; }
    if (ctrl && is ('A'))    { timeline.selectAll(); return true; }
    if (ctrl && is ('D'))    { if (! timeline.selection.empty()) repeat.triggerClick(); return true; }
    if (! ctrl && is ('C'))  { if (! timeline.selection.empty()) cut.triggerClick(); return true; }
    return false;
}

//==============================================================================
void MainComponent::paint (Graphics& g)
{
    g.fillAll (look::ground);
    g.setColour (look::panel);
    g.fillRect (headerArea);
    g.fillRect (panelArea);
    g.setColour (look::raised);
    g.fillRect (statusArea);
    g.setColour (look::line);
    g.fillRect (headerArea.withTop (headerArea.getBottom() - 1));
    g.fillRect (sidebarArea.getRight() - 1, sidebarArea.getY(), 1, sidebarArea.getHeight());
    g.fillRect (panelArea.getX(), panelArea.getY(), panelArea.getWidth(), 1);

    g.setColour (look::text);
    g.setFont (look::font (20.0f, true));
    if (getWidth() >= 1290)
        g.drawText ("Zeb00m", 16, 0, 90, 60, Justification::centredLeft);
    g.setFont (look::font (15.5f, true));
    g.drawText ("Songs", sidebarArea.getX() + 16, sidebarArea.getY() + 10, 80, 24, Justification::centredLeft);

    g.drawText ("Add something new", addTitleArea, Justification::centredLeft);

    auto title = panelArea.reduced (16, 0).removeFromTop (56);
    if (timeline.selection.empty())
    {
        g.setColour (look::quiet);
        g.setFont (look::font (14.5f));
        g.drawText ("Click a clip to edit it. Shift-click to pick several, drag or use the left and right arrow keys to move, drag an edge to trim.", panelArea.reduced (16, 0), Justification::centredLeft, true);
    }
    else if (auto c = session.getClip (timeline.selection.front()))
    {
        g.setFont (look::font (16.0f, true));
        g.drawText (timeline.selection.size() == 1 ? c->getName() : String ((int) timeline.selection.size()) + " clips selected",
                    title.withWidth (jmax (0, title.getWidth() - 310)), Justification::centredLeft, true);
    }

    g.setColour (look::text);
    g.setFont (look::font (13.5f));
    g.drawText (status, statusArea.reduced (16, 0).withTrimmedRight (working ? 330 : 0), Justification::centredLeft, true);
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    headerArea = r.removeFromTop (60);
    statusArea = r.removeFromBottom (34);
    sidebarArea = r.removeFromLeft (248);
    if (youtubePanel.isVisible())
        youtubePanel.setBounds (r.removeFromRight (jlimit (340, 410, getWidth() * 3 / 10)));
    panelArea = r.removeFromBottom (panelHeight());
    timeline.setBounds (r);

    auto h = headerArea.reduced (12, 11);
    const bool narrow = getWidth() < 1290; // leaves out the name and the wider gaps
    const int wide = narrow ? 8 : 20;
    if (! narrow)
        h.removeFromLeft (100);
    auto place = [&h] (Component& c, int w, int gap = 6) { c.setBounds (h.removeFromLeft (w)); h.removeFromLeft (gap); };
    place (newButton, 52); place (open, 56); place (save, 56); place (exportButton, 100, wide);
    place (rewind, 40); place (play, 84); place (position, narrow ? 60 : 74, narrow ? 2 : 8);
    place (tempoLabel, 54, 0); place (tempo, 58, narrow ? 2 : 8);
    place (keyLabel, 34, 0); place (key, 104, wide);
    place (undo, 58); place (redo, 58);
    auto right = [&h] (Component& c, int w) { c.setBounds (h.removeFromRight (w)); h.removeFromRight (6); };
    right (audio, 64); right (zoomFit, 42); right (zoomIn, 34); right (zoomOut, 34);

    matchNew.setBounds (sidebarArea.getRight() - 160, sidebarArea.getY() + 9, 152, 26);
    auto s = sidebarArea.reduced (14, 0).withTrimmedTop (40);
    auto adders = s.removeFromBottom (98);
    addTitleArea = adders.removeFromTop (34);
    drumsButton.setBounds (adders.removeFromTop (38).removeFromLeft (adders.getWidth() / 2 - 4));
    pianoButton.setBounds (drumsButton.getBounds().withX (drumsButton.getRight() + 8));
    auto buttons = s.removeFromBottom (138);
    importButton.setBounds (buttons.removeFromTop (38));
    buttons.removeFromTop (8);
    folderButton.setBounds (buttons.removeFromTop (38));
    buttons.removeFromTop (8);
    youtubeButton.setBounds (buttons.removeFromTop (38));
    songView.setBounds (s.withTrimmedBottom (8));
    songList.setSize (songView.getMaximumVisibleWidth(), songList.getHeight());
    for (auto* row : rows)
        row->setSize (songView.getMaximumVisibleWidth(), 98);

    auto p = panelArea.reduced (16, 0);
    auto tools = p.removeFromTop (56).withSizeKeepingCentre (p.getWidth(), 36);
    for (auto [c, w] : { std::pair<Component*, int> { &remove, 72 }, { &repeat, 76 }, { &cut, 128 } })
    {
        c->setBounds (tools.removeFromRight (w));
        tools.removeFromRight (6);
    }
    notes.setBounds (p);
    auto second = p.withTrimmedTop (62).withHeight (60);
    auto w = p.getWidth() / 3;
    for (auto [l, sl] : { std::pair<Label*, Slider*> { &gainLabel, &gain }, { &fadeInLabel, &fadeIn }, { &fadeOutLabel, &fadeOut } })
    {
        auto a = p.removeFromLeft (w).withTrimmedRight (20).withHeight (60);
        l->setBounds (a.removeFromTop (22));
        sl->setBounds (a.removeFromTop (30));
    }
    auto pitchArea = second.removeFromLeft (w).withTrimmedRight (20);
    pitchLabel.setBounds (pitchArea.removeFromTop (22));
    pitch.setBounds (pitchArea.removeFromTop (30));
    auto toggles = second.removeFromTop (28);
    followTempo.setBounds (toggles.removeFromLeft (180));
    followKey.setBounds (toggles.removeFromLeft (170));
    correct.setBounds (toggles.removeFromLeft (92).reduced (0, 1));
    matchInfo.setBounds (second.removeFromTop (26));

    bar.setVisible (working);
    cancel.setVisible (working);
    auto st = statusArea.reduced (12, 5);
    cancel.setBounds (st.removeFromRight (70));
    st.removeFromRight (8);
    bar.setBounds (st.removeFromRight (230));
    repaint();
}
