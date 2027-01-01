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
                                                       &zoomFit, &position, &tempoLabel, &tempo, &songView, &importButton, &folderButton, &moveLeft, &moveRight,
                                                       &cut, &repeat, &remove, &gain, &fadeIn, &fadeOut, &gainLabel, &fadeInLabel, &fadeOutLabel, &drumsButton, &pianoButton })
        addAndMakeVisible (c);
    addAndMakeVisible (youtubeButton);
    addChildComponent (youtubePanel);
    addChildComponent (notes);
    addChildComponent (bar);
    addChildComponent (cancel);
    songView.setViewedComponent (&songList, false);
    songView.setScrollBarsShown (true, false);

    // Buttons must not swallow the space bar, which always plays and pauses.
    for (auto* b : { &rewind, &play, &undo, &redo, &newButton, &open, &save, &exportButton, &audio, &zoomIn, &zoomOut, &zoomFit,
                     &importButton, &folderButton, &youtubeButton, &moveLeft, &moveRight, &cut, &repeat, &remove, &cancel, &drumsButton, &pianoButton })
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
    moveLeft.setTooltip ("One beat earlier");
    moveRight.setTooltip ("One beat later");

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
    exportButton.onClick = [this]
    {
        auto name = session.projectFile == File() ? String ("My mix") : session.projectFile.getFileNameWithoutExtension();
        chooseFile ("Export the mix", startFolder().getChildFile (name + ".wav"), "*.wav",
                    FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting, [this] (const File& f)
        {
            auto target = f.withFileExtension ("wav");
            say ("Exporting...");
            exportButton.setEnabled (false);
            session.exportWav (target, [this, target] (String error, float turnedDown)
            {
                exportButton.setEnabled (true);
                say (error.isNotEmpty() ? error
                     : "Exported to " + target.getFullPathName()
                         + (turnedDown > 0.05f ? ". The mix was too loud, so it was turned down " + String (turnedDown, 1) + " dB to avoid distortion." : String()));
            });
        });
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

    auto beat = [this] (int n) { session.moveClips (timeline.selection, n * session.getBeatLength(), 0); };
    moveLeft.onClick = [beat] { beat (-1); };
    moveRight.onClick = [beat] { beat (1); };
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
        s.onDragStart = [this] { session.edit->getUndoManager().beginNewTransaction(); };
        s.onValueChange = [&s, apply, this] { apply (s.getValue()); timeline.repaint(); };
    };
    setUp (gain, -30.0, 12.0, 0.1, " dB", [this] (double v) { session.setClipGain (timeline.selection, (float) v); });
    setUp (fadeIn, 0.0, 10.0, 0.05, " s", [this] (double v) { session.setClipFade (timeline.selection, true, v); });
    setUp (fadeOut, 0.0, 10.0, 0.05, " s", [this] (double v) { session.setClipFade (timeline.selection, false, v); });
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
            say (s.name + " is now " + String (parts.size()) + " tracks.");
        }
        resized();
        rebuildSongRows();
    };

    session.onChange = [this] { timeline.rebuild(); refreshSongs(); if (onTitleChange) onTitleChange(); };
    session.onEditSwapped = [this] { timeline.releaseEdit(); notes.releaseEdit(); };
    timeline.onSelectionChange = [this] { refreshSelection(); };
    timeline.onFilesDropped = [this] (const StringArray& f, double t) { importFiles (f, t, true); };

    say ("Import a song, then split it into parts to start a mashup.");
    timeline.rebuild();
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
            MessageManager::callAsync ([weak, song, error, path, start, addToTimeline]
            {
                if (weak == nullptr)
                    return;
                if (! song)
                    return weak->say (error);
                auto known = std::find_if (weak->entries.begin(), weak->entries.end(), [&] (auto& e) { return e.source == File (path) || (e.song && e.song->wav == song->wav); });
                if (known != weak->entries.end()) known->song = song;
                else                              weak->entries.push_back ({ File (path), song, song->name });
                if (addToTimeline)
                {
                    auto first = weak->session.getTracks().isEmpty();
                    weak->session.addSong (*song, start);
                    if (first) weak->timeline.zoomToFit();
                }
                weak->say ("Imported " + song->name + ".");
                weak->rebuildSongRows();
            });
        });
    }
}

void MainComponent::refreshSongs()
{
    bool added = false;
    for (auto& s : session.getSongsInProject())
        if (std::none_of (entries.begin(), entries.end(), [&] (auto& e) { return e.song && e.song->wav == s.wav; }))
        {
            entries.push_back ({ File(), s, s.name });
            added = true;
        }
    if (added)
        rebuildSongRows();
}

void MainComponent::scanImportFolder()
{
    auto path = settings.getValue ("importFolder");
    if (path.isEmpty())
        return;
    folderButton.setButtonText ("Folder: " + File (path).getFileName());
    folderButton.setTooltip (path + ". Click to change it.");

    bool changed = false;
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
        }
    }
    if (std::erase_if (entries, [&] (auto& e) { return ! e.song && ! found.contains (e.source); }) > 0 || changed)
        rebuildSongRows();
}

void MainComponent::withSong (size_t index, std::function<void (const Song&)> use)
{
    if (index >= entries.size())
        return;
    if (entries[index].song)
        return use (*entries[index].song);

    auto source = entries[index].source;
    say ("Importing " + entries[index].name + "...");
    decoder.addJob ([weak = WeakReference<MainComponent> (this), source, use]
    {
        String error;
        auto song = Session::importAudio (source, error);
        MessageManager::callAsync ([weak, song, error, source, use]
        {
            if (weak == nullptr)
                return;
            if (! song)
                return weak->say (error);
            for (auto& e : weak->entries)
                if (e.source == source)
                    e.song = song;
            weak->say ("Imported " + song->name + ".");
            use (*song);
            weak->rebuildSongRows();
        });
    });
}

void MainComponent::splitEntry (size_t index, Component& button)
{
    PopupMenu m;
    m.addItem ("Vocals, drums, bass and other (best quality)", [this, index] { withSong (index, [this] (const Song& s) { split (s, StemSplitter::Kind::best); }); });
    m.addItem ("Piano and guitar too (faster, less clean)", [this, index] { withSong (index, [this] (const Song& s) { split (s, StemSplitter::Kind::withPianoAndGuitar); }); });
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
            auto* row = m.rows.add (new SongRow (e.name, e.song ? String (secs / 60) + ":" + String (secs % 60).paddedLeft ('0', 2) : String ("In your import folder")));
            row->add.onClick = [&m, i] { m.withSong (i, [&m] (const Song& s) { m.session.addSong (s, m.timeline.getPlayhead()); }); };
            row->splitButton.onClick = [&m, i, row] { m.splitEntry (i, row->splitButton); };
            row->splitButton.setEnabled (! m.working);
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

void MainComponent::refreshSelection()
{
    const bool any = ! timeline.selection.empty();
    for (auto* c : std::initializer_list<Component*> { &moveLeft, &moveRight, &cut, &repeat, &remove })
        c->setVisible (any);

    te::WaveAudioClip* audioClip = nullptr;
    for (auto id : timeline.selection)
        if (audioClip == nullptr)
            audioClip = session.getAudioClip (id);
    for (auto* c : std::initializer_list<Component*> { &gain, &fadeIn, &fadeOut, &gainLabel, &fadeInLabel, &fadeOutLabel })
        c->setVisible (audioClip != nullptr);
    if (audioClip != nullptr)
    {
        gain.setValue (audioClip->getGainDB(), dontSendNotification);
        fadeIn.setValue (audioClip->getFadeIn().inSeconds(), dontSendNotification);
        fadeOut.setValue (audioClip->getFadeOut().inSeconds(), dontSendNotification);
    }

    notes.show (isEditingNotes() ? timeline.selection.front() : te::EditItemID());
    if (notes.isVisible() != isEditingNotes())
    {
        notes.setVisible (isEditingNotes());
        resized(); // the panel is taller for notes
    }
    repaint (panelArea);
}

void MainComponent::timerCallback()
{
    auto& t = session.edit->getTransport();
    play.setButtonText (t.isPlaying() ? "Pause" : "Play");
    auto beats = t.getPosition().inSeconds() / session.getBeatLength() + 1e-6;
    position.setText (String ((int) (beats / 4) + 1) + "." + String ((int) std::fmod (beats, 4.0) + 1), dontSendNotification);
    undo.setEnabled (session.edit->getUndoManager().canUndo());
    redo.setEnabled (session.edit->getUndoManager().canRedo());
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
    g.drawText ("Zeb00m", 16, 0, 90, 60, Justification::centredLeft);
    g.setFont (look::font (15.5f, true));
    g.drawText ("Songs", sidebarArea.getX() + 16, sidebarArea.getY() + 10, 150, 24, Justification::centredLeft);

    g.drawText ("Add something new", addTitleArea, Justification::centredLeft);

    auto title = panelArea.reduced (16, 0).removeFromTop (56);
    if (timeline.selection.empty())
    {
        g.setColour (look::quiet);
        g.setFont (look::font (14.5f));
        g.drawText ("Click a clip to edit it. Shift-click to pick several, drag to move, drag an edge to trim.", panelArea.reduced (16, 0), Justification::centredLeft, true);
    }
    else if (auto c = session.getClip (timeline.selection.front()))
    {
        g.setFont (look::font (16.0f, true));
        g.drawText (timeline.selection.size() == 1 ? c->getName() : String ((int) timeline.selection.size()) + " clips selected",
                    title.withWidth (jmax (0, title.getWidth() - 520)), Justification::centredLeft, true);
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
    panelArea = r.removeFromBottom (isEditingNotes() ? jmin (330, getHeight() * 45 / 100) : 132);
    timeline.setBounds (r);

    auto h = headerArea.reduced (12, 11);
    h.removeFromLeft (100);
    auto place = [&h] (Component& c, int w, int gap = 6) { c.setBounds (h.removeFromLeft (w)); h.removeFromLeft (gap); };
    place (newButton, 52); place (open, 56); place (save, 56); place (exportButton, 100, 22);
    place (rewind, 40); place (play, 84); place (position, 74, 14);
    place (tempoLabel, 54, 2); place (tempo, 62, 22);
    place (undo, 58); place (redo, 58);
    auto right = [&h] (Component& c, int w) { c.setBounds (h.removeFromRight (w)); h.removeFromRight (6); };
    right (audio, 64); right (zoomFit, 42); right (zoomIn, 34); right (zoomOut, 34);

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
    for (auto [c, w] : { std::pair<Component*, int> { &remove, 72 }, { &repeat, 76 }, { &cut, 128 }, { &moveRight, 94 }, { &moveLeft, 90 } })
    {
        c->setBounds (tools.removeFromRight (w));
        tools.removeFromRight (6);
    }
    notes.setBounds (p);
    auto w = p.getWidth() / 3;
    for (auto [l, sl] : { std::pair<Label*, Slider*> { &gainLabel, &gain }, { &fadeInLabel, &fadeIn }, { &fadeOutLabel, &fadeOut } })
    {
        auto a = p.removeFromLeft (w).withTrimmedRight (20).withHeight (60);
        l->setBounds (a.removeFromTop (22));
        sl->setBounds (a.removeFromTop (30));
    }

    bar.setVisible (working);
    cancel.setVisible (working);
    auto st = statusArea.reduced (12, 5);
    cancel.setBounds (st.removeFromRight (70));
    st.removeFromRight (8);
    bar.setBounds (st.removeFromRight (230));
    repaint();
}
