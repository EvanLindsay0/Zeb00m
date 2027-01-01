#include "MainComponent.h"
#include "TitleBar.h"

using namespace juce;

//==============================================================================
MainComponent::MainComponent (PropertiesFile& p) : youtubePanel (p), library (p), settings (p)
{
    for (auto* c : std::initializer_list<Component*> { &timeline, &rewind, &play, &undo, &redo, &newButton, &open, &save, &exportButton, &audio, &zoomIn, &zoomOut,
                                                       &zoomFit, &position, &tempoLabel, &tempo, &keyLabel, &key, &matchNew, &library, &addButton, &splitButton, &importButton, &folderButton, &newFolderButton,
                                                       &cut, &repeat, &remove, &gain, &fadeIn, &fadeOut, &gainLabel, &fadeInLabel, &fadeOutLabel, &drumsButton, &pianoButton,
                                                       &followTempo, &followKey, &pitch, &pitchLabel, &matchInfo, &correct })
        addAndMakeVisible (c);
    addAndMakeVisible (youtubeButton);
    addChildComponent (youtubePanel);
    addChildComponent (notes);
    addChildComponent (bar);
    addChildComponent (cancel);

    // Buttons must not swallow the space bar, which always plays and pauses.
    for (auto* b : std::initializer_list<Component*> { &rewind, &play, &undo, &redo, &newButton, &open, &save, &exportButton, &audio, &zoomIn, &zoomOut, &zoomFit,
                     &addButton, &splitButton, &importButton, &folderButton, &newFolderButton, &youtubeButton, &cut, &repeat, &remove, &cancel, &drumsButton, &pianoButton,
                     &key, &matchNew, &followTempo, &followKey, &correct })
        b->setWantsKeyboardFocus (false);
    setWantsKeyboardFocus (true);

    look::makePrimary (play);
    look::makePrimary (splitButton);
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
            ++folderVersion;
            scanImportFolder();
            say ("Songs you put in " + f.getFileName() + " and its subfolders will show up in the list.");
        });
    };
    newFolderButton.setTooltip ("Make a folder inside the one you've picked in the list");
    newFolderButton.onClick = [this] { askForNewFolder (library.getCurrentFolder()); };

    addButton.setTooltip ("Add the picked songs at the playhead. You can also double-click a song, or drag it onto the tracks.");
    addButton.onClick = [this] { addFromLibrary (library.getSelectedSongs(), timeline.getPlayhead()); };
    splitButton.onClick = [this]
    {
        if (auto* e = findEntry (library.getSelectedSongs()[0]))
        {
            if (e->song && isSplit (*e->song)) showPartsMenu (*e->song, splitButton);
            else                               showSplitMenu (*e, splitButton);
        }
    };
    library.onSelectionChange = [this] { refreshLibraryButtons(); };
    library.onDoubleClick = [this] { addButton.onClick(); };
    library.onDropInFolder = [this] (const File& f) { moveSelection (f); };
    library.onHoverFolder = [this] (const File& f) { say ("Move to " + f.getFileName()); };
    library.onMenu = [this] { showLibraryMenu(); };
    timeline.onLibraryDropped = [this] (double t) { addFromLibrary (library.getSelectedSongs(), t); };

    youtubeButton.onClick = [this] { showYouTube (! youtubePanel.isVisible()); };
    youtubePanel.onClose = [this] { showYouTube (false); };
    youtubePanel.onPreview = [this] { if (session.edit->getTransport().isPlaying()) togglePlay(); };

    drumsButton.setTooltip ("Add a drum track at the playhead");
    pianoButton.setTooltip ("Add a piano track at the playhead");
    drumsButton.getProperties().set ("part", "Drums");
    pianoButton.getProperties().set ("part", "Piano");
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

    cancel.onClick = [this] { splitter.cancel(); working = false; say ("Separation cancelled."); resized(); rebuildLibrary(); };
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
        rebuildLibrary();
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
    rebuildLibrary();
    startTimerHz (15);
    setSize (1360, 820);
}

MainComponent::~MainComponent()
{
    stopTimer();
    closing = true;
    scanner.removeAllJobs (true, 30000);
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
    if (auto* window = o.launchAsync())
        matchTitleBar (*window);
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
                for (auto& e : weak->entries)
                    if (e.settled && (e.source == File (path) || (! e.inFolder && e.song && e.song->wav == song->wav)))
                        weak->library.select ({ e.id() });
                weak->say ("Imported " + song->name + ".");
                if (addToTimeline)
                    weak->add (*song, {}, start);
                weak->rebuildLibrary();
            });
        });
    }
}

void MainComponent::listSong (const File& source, const Song& song)
{
    // Every file in the import folder has a row of its own. Other songs get one only if the folder doesn't have them.
    auto known = std::find_if (entries.begin(), entries.end(), [&] (auto& e) { return source != File() && e.source == source; });
    if (known != entries.end())
        known->song = song;
    else if (libraryRoot != File() && source.isAChildOf (libraryRoot) && source.existsAsFile())
        entries.push_back ({ source, song, source.getFileNameWithoutExtension(), source.getSize(), source.getLastModificationTime().toMilliseconds(), true, true });
    else if (std::none_of (entries.begin(), entries.end(), [&] (auto& e) { return e.song && e.song->wav == song.wav; }))
        entries.push_back ({ source, song, song.name });

    const bool inFolder = std::any_of (entries.begin(), entries.end(), [&] (auto& e) { return e.inFolder && e.song && e.song->wav == song.wav; });
    if (inFolder)
        std::erase_if (entries, [&] (auto& e) { return ! e.inFolder && e.song && e.song->wav == song.wav; });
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
            weak->rebuildLibrary();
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
            MessageManager::callAsync ([weak] { if (weak != nullptr) { weak->rebuildLibrary(); weak->refreshSelection(); } });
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
        MessageManager::callAsync ([weak, use] { if (weak != nullptr) { use(); weak->rebuildLibrary(); } });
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
        rebuildLibrary();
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
        rebuildLibrary();
        listenTo (unheard);
    }
}

void MainComponent::scanImportFolder()
{
    auto path = settings.getValue ("importFolder");
    if (path.isEmpty() || scanning)
        return;
    folderButton.setButtonText ("Folder: " + File (path).getFileName());
    folderButton.setTooltip (path + ". Click to change it.");

    std::set<String> known;
    for (auto& e : entries)
        if (e.inFolder && e.settled)
            known.insert (e.source.getFullPathName());

    // Away from the window, because a big folder or a slow disk takes a while to read.
    scanning = true;
    scanner.addJob ([this, weak = WeakReference<MainComponent> (this), root = File (path), known, version = folderVersion]
    {
        const auto began = Time::getMillisecondCounter();
        auto found = FolderContents::read (root, known, closing);
        const auto took = Time::getMillisecondCounter() - began;
        MessageManager::callAsync ([weak, root, found, version, took]
        {
            if (weak == nullptr)
                return;
            weak->scanning = false;
            weak->nextScan = Time::getMillisecondCounter() + jmax (2000u, took * 10);
            if (version == weak->folderVersion)
                weak->showFolder (root, found);
            else
                weak->scanImportFolder(); // something moved in the meantime
        });
    });
}

void MainComponent::showFolder (const File& root, FolderContents found)
{
    bool changed = root != libraryRoot || found.exists != rootFound || found.folders != folders;
    libraryRoot = root;
    rootFound = found.exists;
    folders = std::move (found.folders);

    std::map<String, Entry> before;
    std::vector<Entry> now, elsewhere;
    for (auto& e : entries)
        if (e.inFolder) before[e.source.getFullPathName()] = e;
        else            elsewhere.push_back (e);

    std::vector<FolderContents::Found> fresh;
    for (auto& f : found.files)
    {
        auto known = before.find (f.file.getFullPathName());
        if (known == before.end())
        {
            fresh.push_back (f);
            continue;
        }
        auto e = known->second;
        before.erase (known);
        if (e.size == f.size && e.modified == f.modified)
        {
            // Listed only once it holds still, so a half-copied file is never decoded.
            if (! e.settled && f.size > 0)
            {
                e.settled = changed = true;
                if (! e.song) e.song = f.song;
            }
        }
        else
        {
            changed = changed || e.settled;
            e = { f.file, {}, e.name, f.size, f.modified, false, true };
        }
        now.push_back (e);
    }
    changed = changed || ! before.empty();

    for (auto& f : fresh)
    {
        // A file that was moved or renamed outside the app is still the same song.
        auto moved = std::find_if (before.begin(), before.end(), [&] (auto& b)
        {
            auto& e = b.second;
            return e.settled && e.size == f.size && e.modified == f.modified
                && (e.source.getFileName() == f.file.getFileName() || e.source.getParentDirectory() == f.file.getParentDirectory());
        });
        Entry e { f.file, {}, f.file.getFileNameWithoutExtension(), f.size, f.modified, false, true };
        if (moved != before.end())
        {
            e.song = moved->second.song;
            e.settled = true;
            if (e.song)
                Session::rememberPlace (f.file, *e.song);
            before.erase (moved);
        }
        now.push_back (e);
    }

    // Songs whose file has gone stay in the list if they are in use or already split.
    const auto inProject = session.getSongsInProject();
    for (auto& [path, e] : before)
        if (e.song && (isSplit (*e.song) || std::any_of (inProject.begin(), inProject.end(), [&, &gone = e] (auto& s) { return s.wav == gone.song->wav; })))
            elsewhere.push_back ({ File(), e.song, e.song->name });

    std::set<String> listed;
    for (auto& e : now)
        if (e.song) listed.insert (e.song->wav.getFullPathName());
    entries = std::move (now);
    for (auto& e : elsewhere)
        if (e.song && listed.insert (e.song->wav.getFullPathName()).second)
            entries.push_back (e);

    if (changed)
        rebuildLibrary();
}

//==============================================================================
namespace
{
    /** The name as it can be used for a folder, or what is wrong with it. */
    String checkFolderName (String& name)
    {
        name = name.trim().trimCharactersAtEnd (". ");
        if (name.isEmpty())
            return "Type a name for the folder.";
        if (name != File::createLegalFileName (name) || name.startsWithChar ('.'))
            return "A folder name can't start with a dot or contain any of these: \\ / : * ? \" < > |";
        return {};
    }
}

String MainComponent::createFolder (const File& parent, const String& wanted)
{
    auto name = wanted;
    if (auto wrong = checkFolderName (name); wrong.isNotEmpty())
        return wrong;
    auto f = parent.getChildFile (name);
    if (f.exists())
        return parent.getFileName() + " already has something called " + name + ".";
    if (! parent.isDirectory() || f.createDirectory().failed())
        return "Couldn't make the folder " + name + ".";
    ++folderVersion;
    folders.push_back (f);
    library.select ({ f.getFullPathName() });
    rebuildLibrary();
    scanImportFolder();
    return {};
}

String MainComponent::renameFolder (const File& folder, const String& wanted)
{
    auto name = wanted;
    if (auto wrong = checkFolderName (name); wrong.isNotEmpty())
        return wrong;
    auto to = folder.getSiblingFile (name);
    if (to.getFullPathName() == folder.getFullPathName())
        return {};
    if (to.exists() && to != folder) // they are equal when only capitals change
        return folder.getParentDirectory().getFileName() + " already has something called " + name + ".";
    if (! folder.moveFileTo (to))
        return "Couldn't rename " + folder.getFileName() + ". Something in it may be open in another program.";
    folderChanged (folder, to);
    rebuildLibrary();
    scanImportFolder();
    return {};
}

String MainComponent::deleteEmptyFolder (const File& folder)
{
    if (folder.getNumberOfChildFiles (File::findFilesAndDirectories) > 0)
        return folder.getFileName() + " isn't empty. Move what is in it somewhere else first.";
    if (! folder.deleteFile())
        return "Couldn't delete " + folder.getFileName() + ".";
    ++folderVersion;
    std::erase (folders, folder);
    rebuildLibrary();
    scanImportFolder();
    return {};
}

String MainComponent::moveToFolder (const StringArray& songs, const Array<File>& movedFolders, const File& target)
{
    // A song inside a folder that moves too goes along with it.
    auto travels = [&] (const File& f) { return std::any_of (movedFolders.begin(), movedFolders.end(), [&] (auto& d) { return f.isAChildOf (d); }); };
    Array<File> moving;
    StringArray problems;
    for (auto& d : movedFolders)
        if (! travels (d))
            moving.add (d);
    for (auto& id : songs)
        if (auto* e = findEntry (id))
        {
            if (! e->inFolder)               problems.add (e->name + " isn't in your import folder, so it can't be moved.");
            else if (! travels (e->source))  moving.add (e->source);
        }

    int moved = 0;
    for (auto& from : moving)
    {
        auto to = target.getChildFile (from.getFileName());
        if (from.getParentDirectory() == target)
            continue;
        if (target == from || target.isAChildOf (from))
            problems.add ("A folder can't go inside itself.");
        else if (to.exists())
            problems.add (target.getFileName() + " already has something called " + from.getFileName() + ".");
        else if (! from.moveFileTo (to))
            problems.add ("Couldn't move " + from.getFileName() + ". It may be open in another program.");
        else
        {
            folderChanged (from, to);
            ++moved;
        }
    }
    if (moved > 0)
    {
        say ("Moved " + (moved == 1 ? moving.size() == 1 ? moving[0].getFileName() : String ("1 item") : String (moved) + " items") + " to " + target.getFileName() + ".");
        rebuildLibrary();
        scanImportFolder();
    }
    return problems.isEmpty() ? String() : problems[0] + (problems.size() > 1 ? " " + String (problems.size() - 1) + " more couldn't be moved." : String());
}

void MainComponent::folderChanged (const File& from, const File& to)
{
    ++folderVersion;
    auto moved = [&] (const File& f)
    {
        return f == from || f.isAChildOf (from) ? File (to.getFullPathName() + f.getFullPathName().substring (from.getFullPathName().length())) : f;
    };
    for (auto& f : folders)
        f = moved (f);
    for (auto& e : entries)
        if (auto f = moved (e.source); e.inFolder && f.getFullPathName() != e.source.getFullPathName())
        {
            e.source = f;
            if (e.song)
                Session::rememberPlace (f, *e.song);
        }
    library.pathChanged (from, to);
}

void MainComponent::moveSelection (const File& target)
{
    if (auto problem = moveToFolder (library.getSelectedSongs(), library.getSelectedFolders(), target); problem.isNotEmpty())
        say (problem);
}

void MainComponent::askForName (const String& title, const String& name, const String& button, std::function<void (const String&)> use)
{
    auto* w = new AlertWindow (title, {}, MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", name);
    w->addButton (button, 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    w->enterModalState (true, ModalCallbackFunction::create ([weak = WeakReference<MainComponent> (this), w, use] (int result)
    {
        if (weak == nullptr)
            return;
        if (result == 1)
            use (w->getTextEditorContents ("name"));
        weak->grabKeyboardFocus();
    }), true);
    if (auto* t = w->getTextEditor ("name"))
    {
        t->grabKeyboardFocus();
        t->selectAll();
    }
}

void MainComponent::askForNewFolder (const File& parent, std::function<void (const File&)> then)
{
    if (parent == File() || ! rootFound)
        return say ("Choose your import folder first. New folders go inside it.");
    askForName ("New folder in " + parent.getFileName(), {}, "Create", [this, parent, then] (const String& name)
    {
        if (auto problem = createFolder (parent, name); problem.isNotEmpty())
            return say (problem);
        auto made = library.getCurrentFolder();
        say ("Made the folder " + made.getFileName() + ". Drag songs onto it to move them there.");
        if (then) then (made);
    });
}

void MainComponent::showLibraryMenu()
{
    const auto songs = library.getSelectedSongs();
    const auto picked = library.getSelectedFolders();
    const auto current = library.getCurrentFolder();
    auto* song = songs.size() == 1 && picked.isEmpty() ? findEntry (songs[0]) : nullptr;
    const bool movable = ! picked.isEmpty() || std::any_of (songs.begin(), songs.end(), [this] (auto& id) { auto* e = findEntry (id); return e != nullptr && e->inFolder; });

    PopupMenu m;
    if (! songs.isEmpty())
        m.addItem ("Add at the playhead", [this, songs] { addFromLibrary (songs, timeline.getPlayhead()); });
    if (song != nullptr)
        m.addItem (splitButton.getButtonText() + "...", splitButton.isEnabled(), false, [this] { splitButton.onClick(); });
    if (movable)
    {
        PopupMenu to;
        to.addItem ("New folder...", [this, songs, picked]
        {
            askForNewFolder (libraryRoot, [this, songs, picked] (const File& made)
            {
                if (auto problem = moveToFolder (songs, picked, made); problem.isNotEmpty())
                    say (problem);
            });
        });
        to.addSeparator();
        auto offer = [&] (const File& f, int depth)
        {
            to.addItem (String::repeatedString ("    ", depth) + f.getFileName(), [this, songs, picked, f]
            {
                if (auto problem = moveToFolder (songs, picked, f); problem.isNotEmpty())
                    say (problem);
            });
        };
        offer (libraryRoot, 0);
        auto sorted = folders;
        std::sort (sorted.begin(), sorted.end(), [] (auto& a, auto& b) { return a.getFullPathName().compareNatural (b.getFullPathName()) < 0; });
        for (auto& f : sorted)
            offer (f, StringArray::fromTokens (f.getRelativePathFrom (libraryRoot), File::getSeparatorString(), {}).size());
        m.addSubMenu ("Move to", to);
    }
    m.addSeparator();
    if (songs.isEmpty() && current != File())
        m.addItem ("New folder inside...", [this, current] { askForNewFolder (current); });
    if (songs.isEmpty() && picked.size() == 1)
    {
        m.addItem ("Rename...", [this, f = picked[0]]
        {
            askForName ("Rename " + f.getFileName(), f.getFileName(), "Rename", [this, f] (const String& name)
            {
                if (auto problem = renameFolder (f, name); problem.isNotEmpty())
                    say (problem);
            });
        });
        m.addItem ("Delete empty folder", [this, f = picked[0]]
        {
            auto problem = deleteEmptyFolder (f);
            say (problem.isEmpty() ? "Deleted the empty folder " + f.getFileName() + "." : problem);
        });
    }
    if (song != nullptr && song->inFolder)
        m.addItem ("Show in File Explorer", [f = song->source] { f.revealToUser(); });
    else if (songs.isEmpty() && current != File())
        m.addItem ("Show in File Explorer", [current] { current.revealToUser(); });
    m.showMenuAsync (PopupMenu::Options().withMousePosition());
}

const MainComponent::Entry* MainComponent::findEntry (const String& id) const
{
    auto e = std::find_if (entries.begin(), entries.end(), [&] (auto& x) { return id.isNotEmpty() && x.id() == id; });
    return e == entries.end() ? nullptr : &*e;
}

bool MainComponent::isSplit (const Song& s)
{
    return ! StemSplitter::findParts (s, StemSplitter::Kind::best).isEmpty() || ! StemSplitter::findParts (s, StemSplitter::Kind::withPianoAndGuitar).isEmpty();
}

void MainComponent::addFromLibrary (const StringArray& songs, double start)
{
    for (auto& id : songs)
        if (auto* e = findEntry (id))
            withSong (Entry (*e), [this, start] (const Song& s) { add (s, {}, start); });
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
            weak->rebuildLibrary();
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
    rebuildLibrary();
}

void MainComponent::rebuildLibrary()
{
    libraryStale = ! library.canShow(); // the timer tries again once the mouse lets go
    if (libraryStale)
        return;
    LibraryView::Contents c { libraryRoot, rootFound, folders, {} };
    for (auto& e : entries)
    {
        if (! e.settled)
            continue;
        auto info = e.source.getFileExtension().substring (1).toUpperCase();
        if (e.song)
        {
            const auto secs = roundToInt (e.song->length);
            const auto heard = SongInfo::load (e.song->wav).value_or (SongInfo()).describe();
            info = String (secs / 60) + ":" + String (secs % 60).paddedLeft ('0', 2) + (heard.isEmpty() ? "" : ", " + heard) + (isSplit (*e.song) ? ", split" : "");
        }
        c.songs.push_back ({ e.id(), e.name, info, e.inFolder ? e.source.getParentDirectory() : File() });
    }
    auto byName = [] (const String& a, const String& b) { return a.compareNatural (b) < 0; };
    std::sort (c.folders.begin(), c.folders.end(), [&] (auto& a, auto& b) { return byName (a.getFullPathName(), b.getFullPathName()); });
    std::sort (c.songs.begin(), c.songs.end(), [&] (auto& a, auto& b) { return byName (a.name, b.name); });
    library.show (c);
}

void MainComponent::refreshLibraryButtons()
{
    const auto songs = library.getSelectedSongs();
    auto* one = songs.size() == 1 ? findEntry (songs[0]) : nullptr;
    const bool parts = one != nullptr && one->song && isSplit (*one->song);
    addButton.setEnabled (! songs.isEmpty());
    splitButton.setButtonText (parts ? "Add parts" : "Split into parts");
    splitButton.setEnabled (parts || (one != nullptr && ! working));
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
    if (libraryStale)
        rebuildLibrary();
    if (++tick % 15 == 0 && Time::getMillisecondCounter() >= nextScan)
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
    sidebarArea = r.removeFromLeft (272);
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
    auto pair = [&s] (Component& left, int w, Component& other)
    {
        auto row = s.removeFromBottom (36);
        left.setBounds (row.removeFromLeft (w));
        other.setBounds (row.withTrimmedLeft (8));
        s.removeFromBottom (8);
    };
    pair (importButton, s.getWidth() / 2 - 4, youtubeButton);
    pair (folderButton, s.getWidth() - 104, newFolderButton);
    s.removeFromBottom (6);
    pair (addButton, 72, splitButton);
    library.setBounds (s);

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
