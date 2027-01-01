#include "NoteEditor.h"

using namespace juce;

namespace
{
    constexpr double drumStep = 0.25;
    constexpr int pianoRow = 15;

    te::BeatPosition beatPos (double b)     { return te::BeatPosition::fromBeats (b); }
    te::BeatDuration beatLength (double b)  { return te::BeatDuration::fromBeats (b); }
    bool isBlackKey (int pitch)             { return MidiMessage::isMidiNoteBlack (pitch); }
}

NoteEditor::NoteEditor (Session& s) : session (s)
{
    for (auto* c : std::initializer_list<Component*> { &lengthLabel, &length, &gridLabel, &grid, &loudnessLabel, &loudness, &scroll })
        addAndMakeVisible (c);
    for (auto* l : { &lengthLabel, &gridLabel, &loudnessLabel })
        l->setColour (Label::textColourId, look::quiet);

    length.setTitle ("Pattern length");
    length.setTooltip ("How many bars play before the pattern repeats");
    length.onChange = [this]
    {
        if (length.getSelectedId() > 0)
            session.setPatternLength (clip, length.getSelectedId() * 4.0);
    };

    grid.setTitle ("Note grid");
    grid.setTooltip ("What notes line up to. Hold Alt while dragging to ignore it.");
    int id = 1;
    for (auto* name : { "1/4", "1/8", "1/16", "1/32", "1/8 triplet", "1/16 triplet" })
        grid.addItem (name, id++);
    grid.setSelectedId (3, dontSendNotification);
    grid.onChange = [this] { repaint(); };

    for (auto* c : { &length, &grid })
        c->setWantsKeyboardFocus (false);

    loudness.setRange (1, 127, 1);
    loudness.setValue (newVelocity, dontSendNotification);
    loudness.setTitle ("Loudness of the selected notes");
    loudness.setMouseClickGrabsKeyboardFocus (false);
    loudness.setTextBoxStyle (Slider::TextBoxRight, false, 44, 24);
    loudness.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    loudness.setScrollWheelEnabled (false);
    loudness.onDragStart = [this] { stepStarted = false; };
    loudness.onValueChange = [this]
    {
        newVelocity = roundToInt (loudness.getValue());
        if (selected.isEmpty())
            return;
        if (auto* notes = getNotes())
        {
            if (! loudness.isMouseButtonDown()) stepStarted = false;
            beginStep();
            for (auto& v : selected)
                if (auto* n = notes->getNoteFor (v))
                    n->setVelocity (newVelocity, &session.edit->getUndoManager());
            edited();
        }
    };

    scroll.addListener (this);
    scroll.setAutoHide (false);
    scroll.setRangeLimits (0.0, highestPianoPitch - lowestPianoPitch + 1);
}

NoteEditor::~NoteEditor()   { scroll.removeListener (this); }

//==============================================================================
void NoteEditor::releaseEdit()
{
    stopTimer();
    clip = {};
    instrument = Instrument::none;
    selected.clear();
    originals.clear();
    grabbed = {};
    mode = Mode::none;
}

void NoteEditor::show (te::EditItemID id)
{
    auto* c = session.getPattern (id);
    if (c == nullptr)
        return releaseEdit();

    const bool isNew = id != clip;
    clip = id;
    instrument = c->getAudioTrack() != nullptr ? InstrumentPlugin::on (*c->getAudioTrack()) : Instrument::piano;
    if (isNew)
    {
        selected.clear();
        mode = Mode::none;
    }
    // Undo can take away notes that were selected.
    for (int i = selected.size(); --i >= 0;)
        if (getNotes()->getNoteFor (selected[i]) == nullptr)
            selected.remove (i);

    length.clear (dontSendNotification);
    for (int bars : { 1, 2, 4, 8 })
        if (bars < 8 || ! isDrums())
            length.addItem (bars == 1 ? String ("1 bar") : String (bars) + " bars", bars);
    length.setSelectedId (roundToInt (getPatternBeats() / 4.0), dontSendNotification);
    grid.setVisible (! isDrums());
    gridLabel.setVisible (! isDrums());
    scroll.setVisible (! isDrums());
    resized();

    if (isNew && ! isDrums())
    {
        int low = 127, high = 0;
        for (auto* n : getNotes()->getNotes())
        {
            low = jmin (low, n->getNoteNumber());
            high = jmax (high, n->getNoteNumber());
        }
        auto middle = high >= low ? (low + high) / 2 : 64;
        scroll.setCurrentRangeStart (highestPianoPitch - middle - scroll.getCurrentRangeSize() / 2, dontSendNotification);
    }
    showLoudness();
    startTimerHz (30);
    repaint();
}

te::MidiList* NoteEditor::getNotes() const
{
    auto* c = session.getPattern (clip);
    return c != nullptr ? &c->getSequence() : nullptr;
}

double NoteEditor::getPatternBeats() const
{
    auto* c = session.getPattern (clip);
    auto beats = c != nullptr ? c->getLoopLengthBeats().inBeats() : 0.0;
    return beats > 0 ? beats : 4.0;
}

double NoteEditor::getGridBeats() const
{
    static constexpr double beats[] { 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0 };
    return isDrums() ? drumStep : beats[jlimit (0, 5, grid.getSelectedId() - 1)];
}

//==============================================================================
float NoteEditor::getRowHeight() const  { return isDrums() ? (float) notesArea.getHeight() / numDrums : (float) pianoRow; }

float NoteEditor::yForPitch (int pitch) const
{
    if (! isDrums())
        return notesArea.getY() + (float) (highestPianoPitch - pitch - scroll.getCurrentRangeStart()) * pianoRow;
    for (int i = 0; i < numDrums; ++i)
        if (drumKit[i].pitch == pitch)
            return notesArea.getY() + i * getRowHeight();
    return -1000.0f;
}

int NoteEditor::pitchAt (int y) const
{
    if (y < notesArea.getY() || y >= notesArea.getBottom())
        return -1;
    if (isDrums())
        return drumKit[jlimit (0, numDrums - 1, (int) ((y - notesArea.getY()) / getRowHeight()))].pitch;
    auto p = highestPianoPitch - (int) std::floor ((y - notesArea.getY()) / (double) pianoRow + scroll.getCurrentRangeStart());
    return p >= lowestPianoPitch && p <= highestPianoPitch ? p : -1;
}

float NoteEditor::xForBeat (double beat) const  { return notesArea.getX() + (float) (beat / getPatternBeats() * notesArea.getWidth()); }
double NoteEditor::beatAt (int x) const         { return (x - notesArea.getX()) * getPatternBeats() / jmax (1, notesArea.getWidth()); }

Point<int> NoteEditor::pointFor (double beat, int pitch) const
{
    return { roundToInt (xForBeat (beat)), roundToInt (yForPitch (pitch) + getRowHeight() * 0.5f) };
}

Rectangle<float> NoteEditor::areaOf (const te::MidiNote& n) const
{
    auto start = n.getStartBeat().inBeats();
    auto end = isDrums() ? start + drumStep : jmin (getPatternBeats(), n.getEndBeat().inBeats());
    auto x = xForBeat (start);
    return { x, yForPitch (n.getNoteNumber()), jmax (4.0f, xForBeat (end) - x), getRowHeight() };
}

te::MidiNote* NoteEditor::noteAt (Point<int> p) const
{
    auto* list = getNotes();
    if (list == nullptr || ! notesArea.contains (p))
        return nullptr;
    auto& notes = list->getNotes();
    for (int i = notes.size(); --i >= 0;)
        if (notes[i]->getStartBeat().inBeats() < getPatternBeats() - 1e-6 && areaOf (*notes[i]).contains (p.toFloat()))
            return notes[i];
    return nullptr;
}

bool NoteEditor::isSelected (const te::MidiNote& n) const   { return selected.contains (n.state); }

//==============================================================================
void NoteEditor::beginStep()
{
    if (! std::exchange (stepStarted, true))
        session.startStep();
}

void NoteEditor::edited()
{
    repaint();
    if (onEdit) onEdit();
}

void NoteEditor::hear (int pitch, int velocity)
{
    if (pitch < 0 || pitch == heardPitch)
        return;
    heardPitch = pitch;
    session.preview (clip, pitch, velocity);
}

void NoteEditor::showLoudness()
{
    auto* list = getNotes();
    if (list != nullptr && ! selected.isEmpty())
        if (auto* n = list->getNoteFor (selected.getLast()))
            newVelocity = n->getVelocity();
    loudness.setValue (newVelocity, dontSendNotification);
}

void NoteEditor::remove (te::MidiNote& n)
{
    beginStep();
    selected.removeAllInstancesOf (n.state);
    getNotes()->removeNote (n, &session.edit->getUndoManager());
}

bool NoteEditor::deleteSelectedNotes()
{
    auto* list = getNotes();
    if (list == nullptr || isDrums() || selected.isEmpty())
        return false;
    stepStarted = false;
    for (auto& v : Array<ValueTree> (selected))
        if (auto* n = list->getNoteFor (v))
            remove (*n);
    selected.clear();
    edited();
    return true;
}

void NoteEditor::grab (te::MidiNote& n)
{
    grabbed = n.state;
    originals.clear();
    for (auto& v : selected)
        if (auto* s = getNotes()->getNoteFor (v))
            originals.push_back ({ v, s->getStartBeat().inBeats(), s->getLengthBeats().inBeats(), s->getNoteNumber() });
}

//==============================================================================
void NoteEditor::mouseMove (const MouseEvent& e)
{
    auto* n = isDrums() ? nullptr : noteAt (e.getPosition());
    if (n == nullptr)
        return setMouseCursor (MouseCursor::NormalCursor);
    auto a = areaOf (*n);
    setMouseCursor (e.x > a.getRight() - jmin (7.0f, a.getWidth() / 3.0f) ? MouseCursor::LeftRightResizeCursor : MouseCursor::DraggingHandCursor);
}

void NoteEditor::mouseDown (const MouseEvent& e)
{
    auto* list = getNotes();
    if (list == nullptr)
        return;
    stepStarted = false;
    heardPitch = -1;
    dragStart = e.getPosition();
    mode = Mode::none;

    if (keysArea.contains (e.getPosition()))
    {
        mode = Mode::keys;
        return hear (pitchAt (e.y), newVelocity);
    }
    if (! notesArea.contains (e.getPosition()))
        return;

    auto* n = noteAt (e.getPosition());
    if (isDrums())
    {
        mode = n != nullptr || e.mods.isPopupMenu() ? Mode::erase : Mode::paintHits;
        return dragHits (e.getPosition());
    }
    if (e.mods.isPopupMenu())
    {
        mode = Mode::erase;
        if (n != nullptr)
        {
            remove (*n);
            edited();
        }
        return;
    }
    if (e.mods.isShiftDown())
    {
        if (n == nullptr)
        {
            mode = Mode::box;
            box = {};
        }
        else if (isSelected (*n))   selected.removeAllInstancesOf (n->state);
        else                        selected.add (n->state);
        showLoudness();
        return repaint();
    }

    if (n == nullptr)
    {
        auto pitch = pitchAt (e.y);
        if (pitch < 0)
            return;
        auto step = getGridBeats();
        auto start = jlimit (0.0, getPatternBeats() - step, std::floor (beatAt (e.x) / step + 1e-6) * step);
        beginStep();
        n = list->addNote (pitch, beatPos (start), beatLength (jmin (newLength, getPatternBeats() - start)), newVelocity, 0, &session.edit->getUndoManager());
        if (n == nullptr)
            return;
        selected.clear();
        selected.add (n->state);
        mode = Mode::resize;
        edited();
    }
    else
    {
        if (! isSelected (*n))
        {
            selected.clear();
            selected.add (n->state);
        }
        auto a = areaOf (*n);
        mode = e.x > a.getRight() - jmin (7.0f, a.getWidth() / 3.0f) ? Mode::resize : Mode::move;
        newLength = n->getLengthBeats().inBeats();
        showLoudness();
        repaint();
    }
    grab (*n);
    hear (n->getNoteNumber(), n->getVelocity());
}

void NoteEditor::mouseDrag (const MouseEvent& e)
{
    auto* list = getNotes();
    if (list == nullptr)
        return;
    if (mode == Mode::keys)
        hear (pitchAt (e.y), newVelocity);
    else if (isDrums() && (mode == Mode::paintHits || mode == Mode::erase))
        dragHits (e.getPosition());
    else if (mode == Mode::erase)
    {
        if (auto* n = noteAt (e.getPosition()))
        {
            remove (*n);
            edited();
        }
    }
    else if (mode == Mode::box)
    {
        box = Rectangle<int> (dragStart, e.getPosition()).getIntersection (notesArea);
        selected.clear();
        for (auto* n : list->getNotes())
            if (areaOf (*n).intersects (box.toFloat()))
                selected.add (n->state);
        showLoudness();
        repaint();
    }
    else if (mode == Mode::move || mode == Mode::resize)
        dragNotes (e);
}

/** Squares between two mouse events are filled in too, so a fast drag leaves no gaps. */
void NoteEditor::dragHits (Point<int> to)
{
    auto* list = getNotes();
    const auto pitch = pitchAt (dragStart.y); // a drag stays on the row it began on
    const int steps = roundToInt (getPatternBeats() / drumStep);
    auto stepAt = [&] (int x) { return jlimit (0, steps - 1, (int) std::floor (beatAt (x) / drumStep)); };
    const int a = stepAt (dragStart.x), b = stepAt (to.x);
    bool any = false;

    for (int step = jmin (a, b); step <= jmax (a, b); ++step)
    {
        te::MidiNote* hit = nullptr;
        for (auto* n : list->getNotes())
            if (n->getNoteNumber() == pitch && (int) std::floor (n->getStartBeat().inBeats() / drumStep + 1e-6) == step)
                hit = n;
        if (mode == Mode::erase && hit != nullptr)
        {
            remove (*hit);
            any = true;
        }
        else if (mode == Mode::paintHits && hit == nullptr)
        {
            beginStep();
            list->addNote (pitch, beatPos (step * drumStep), beatLength (drumStep), newVelocity, 0, &session.edit->getUndoManager());
            any = true;
        }
    }
    if (any)
    {
        if (mode == Mode::paintHits)
            hear (pitch, newVelocity);
        edited();
    }
}

void NoteEditor::dragNotes (const MouseEvent& e)
{
    auto it = std::find_if (originals.begin(), originals.end(), [this] (auto& o) { return o.note == grabbed; });
    if (it == originals.end() || e.getDistanceFromDragStart() < 4)
        return;

    auto* list = getNotes();
    auto* um = &session.edit->getUndoManager();
    const auto total = getPatternBeats(), step = getGridBeats();
    const auto moved = (e.x - dragStart.x) * total / jmax (1, notesArea.getWidth());
    auto snap = [&] (double b) { return e.mods.isAltDown() ? b : std::round (b / step) * step; };

    if (mode == Mode::resize)
    {
        auto end = snap (jlimit (0.0, total, beatAt (e.x)));
        auto change = end - (it->start + it->length);
        const auto shortest = e.mods.isAltDown() ? 0.03 : step;
        beginStep();
        for (auto& o : originals)
            if (auto* n = list->getNoteFor (o.note))
                n->setStartAndLength (beatPos (o.start), beatLength (jlimit (jmin (shortest, total - o.start), total - o.start, o.length + change)), um);
        if (auto* n = list->getNoteFor (grabbed))
            newLength = n->getLengthBeats().inBeats();
        return edited();
    }

    // Everything moves together, and stops together at the edges.
    double first = 1e9, last = 0;
    int low = 127, high = 0;
    for (auto& o : originals)
    {
        first = jmin (first, o.start);
        last = jmax (last, o.start + jmin (o.length, total - o.start));
        low = jmin (low, o.pitch);
        high = jmax (high, o.pitch);
    }
    const auto change = jlimit (-first, jmax (-first, total - last), snap (it->start + moved) - it->start);
    const auto rows = jlimit (lowestPianoPitch - low, highestPianoPitch - high, roundToInt ((dragStart.y - e.y) / (double) pianoRow));
    beginStep();
    for (auto& o : originals)
        if (auto* n = list->getNoteFor (o.note))
        {
            n->setStartAndLength (beatPos (o.start + change), beatLength (o.length), um);
            n->setNoteNumber (o.pitch + rows, um);
        }
    hear (it->pitch + rows, newVelocity);
    edited();
}

void NoteEditor::mouseUp (const MouseEvent&)
{
    if (std::exchange (heardPitch, -1) >= 0)
        session.stopPreview (clip);
    mode = Mode::none;
    originals.clear();
    grabbed = {};
    box = {};
    stepStarted = false;
    repaint();
}

void NoteEditor::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (! isDrums())
        return scroll.mouseWheelMove (e.getEventRelativeTo (&scroll), w);
    if (auto* n = noteAt (e.getPosition()))
    {
        if (! selected.contains (n->state)) // one undo step for each hit, however far the wheel turns
        {
            stepStarted = false;
            selected.clear();
            selected.add (n->state);
        }
        beginStep();
        n->setVelocity (jlimit (1, 127, n->getVelocity() + (w.deltaY > 0 ? 8 : -8)), &session.edit->getUndoManager());
        showLoudness();
        edited();
    }
}

//==============================================================================
void NoteEditor::timerCallback()
{
    auto* c = session.getPattern (clip);
    if (c == nullptr)
        return;
    auto now = session.edit->getTransport().getPosition();
    auto p = c->getPosition();
    double beat = -1;
    if (now >= p.getStart() && now < p.getEnd())
        beat = std::fmod (((now - p.getStart()) + p.getOffset()).inSeconds() / session.getBeatLength(), getPatternBeats());
    if (std::abs (beat - playBeat) > 1e-6)
    {
        playBeat = beat;
        repaint (notesArea);
    }
}

void NoteEditor::paintKeys (Graphics& g)
{
    Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (keysArea);
    if (isDrums())
    {
        g.setColour (look::text);
        g.setFont (look::font (13.0f));
        for (auto& d : drumKit)
            g.drawText (d.name, keysArea.withY (roundToInt (yForPitch (d.pitch))).withHeight (roundToInt (getRowHeight())), Justification::centredLeft);
        return;
    }
    g.setFont (look::font (11.0f, true));
    for (int p = lowestPianoPitch; p <= highestPianoPitch; ++p)
    {
        auto r = Rectangle<float> ((float) keysArea.getX(), yForPitch (p), (float) keysArea.getWidth() - 2.0f, (float) pianoRow);
        if (! r.intersects (keysArea.toFloat()))
            continue;
        g.setColour (p == heardPitch ? look::forPart ("Piano") : isBlackKey (p) ? look::ground : look::text);
        g.fillRect (r.withTrimmedBottom (1.0f));
        if (p % 12 == 0)
        {
            g.setColour (look::ground);
            g.drawText ("C" + String (p / 12 - 1), r.reduced (6.0f, 0.0f), Justification::centredRight);
        }
    }
}

void NoteEditor::paint (Graphics& g)
{
    auto* list = getNotes();
    if (list == nullptr)
        return;

    paintKeys (g);
    g.setColour (look::quiet);
    g.setFont (look::font (13.0f));
    g.drawText (isDrums() ? "Click squares to add or remove hits. Turn the mouse wheel over a hit to change its loudness."
                          : "Click adds, right-click deletes, drag an end to resize.",
                hintArea, Justification::centredLeft, true);

    Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (notesArea);
    const auto total = getPatternBeats(), step = getGridBeats();
    const auto colour = look::forPart (isDrums() ? "Drums" : "Piano");
    const auto rowHeight = getRowHeight();

    if (isDrums())
    {
        for (auto& d : drumKit)
            for (int i = 0; i < roundToInt (total / step); ++i)
            {
                auto r = Rectangle<float> (xForBeat (i * step), yForPitch (d.pitch), xForBeat (step) - xForBeat (0), rowHeight).reduced (1.5f);
                g.setColour ((i / 4) % 2 == 0 ? look::raised : look::line);
                g.fillRoundedRectangle (r, 3.0f);
            }
    }
    else
    {
        g.fillAll (look::ground);
        for (int p = lowestPianoPitch; p <= highestPianoPitch; ++p)
        {
            auto y = yForPitch (p);
            if (y > notesArea.getBottom() || y + rowHeight < notesArea.getY())
                continue;
            g.setColour (isBlackKey (p) ? look::stripe : look::raised);
            g.fillRect ((float) notesArea.getX(), y, (float) notesArea.getWidth(), rowHeight - 1.0f);
        }
        const bool showGrid = xForBeat (step) - xForBeat (0) >= 6.0f;
        for (int i = 0; i * step < total + 1e-6; ++i)
        {
            const auto beat = i * step;
            const bool onBeat = std::abs (beat - std::round (beat)) < 1e-6, onBar = onBeat && roundToInt (beat) % 4 == 0;
            if (! onBeat && ! showGrid)
                continue;
            g.setColour (onBar ? Colour (0xff6b6e74) : onBeat ? Colour (0xff4a4d53) : look::line.withAlpha (0.7f));
            g.fillRect (xForBeat (beat), (float) notesArea.getY(), onBar ? 2.0f : 1.0f, (float) notesArea.getHeight());
        }
    }

    for (auto* n : list->getNotes())
    {
        if (n->getStartBeat().inBeats() >= total - 1e-6)
            continue;
        auto r = areaOf (*n).reduced (isDrums() ? 1.5f : 0.5f);
        g.setColour (colour.withMultipliedBrightness (0.45f + 0.55f * (float) n->getVelocity() / 127.0f));
        g.fillRoundedRectangle (r, 3.0f);
        if (isSelected (*n))
        {
            g.setColour (Colours::white);
            g.drawRoundedRectangle (r.reduced (0.75f), 3.0f, 1.5f);
        }
    }

    if (playBeat >= 0)
    {
        g.setColour (Colours::white);
        g.fillRect (xForBeat (playBeat), (float) notesArea.getY(), 2.0f, (float) notesArea.getHeight());
    }
    if (! box.isEmpty())
    {
        g.setColour (Colours::white.withAlpha (0.15f));
        g.fillRect (box);
        g.setColour (Colours::white);
        g.drawRect (box);
    }
}

void NoteEditor::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (34).withTrimmedBottom (6);
    auto place = [&top] (Component& c, int w, int gap) { c.setBounds (top.removeFromLeft (w)); top.removeFromLeft (gap); };
    place (lengthLabel, 104, 2);
    place (length, 92, 16);
    if (! isDrums())
    {
        place (gridLabel, 72, 2);
        place (grid, 120, 16);
    }
    place (loudnessLabel, 70, 2);
    place (loudness, 190, 16);
    hintArea = top;
    r.removeFromBottom (10);
    if (! isDrums())
        scroll.setBounds (r.removeFromRight (12));
    keysArea = r.removeFromLeft (isDrums() ? 84 : 64);
    notesArea = r;
    if (! isDrums())
        scroll.setCurrentRange (scroll.getCurrentRangeStart(), jmax (1.0, notesArea.getHeight() / (double) pianoRow), dontSendNotification);
}
