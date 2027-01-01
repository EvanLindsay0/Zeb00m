#include "Timeline.h"

using namespace juce;

//==============================================================================
struct Timeline::Header : Component, SettableTooltipClient
{
    Header (Timeline& o, te::AudioTrack& t) : owner (o), track (&t)
    {
        for (auto* b : { &mute, &solo, &remove })
            addAndMakeVisible (b);
        mute.setToggleState (t.isMuted (false), dontSendNotification);
        solo.setToggleState (t.isSolo (false), dontSendNotification);
        mute.onClick = [this] { track->setMute (! track->isMuted (false)); mute.setToggleState (track->isMuted (false), dontSendNotification); owner.repaint(); };
        solo.onClick = [this] { track->setSolo (! track->isSolo (false)); solo.setToggleState (track->isSolo (false), dontSendNotification); owner.repaint(); };
        // Separated parts are called "Vocals, Song name".
        part = t.getName().upToFirstOccurrenceOf (", ", false, false);
        if (look::findPartColour (part) && part != t.getName())
            song = t.getName().fromFirstOccurrenceOf (", ", false, false);
        else
            part = t.getName();
        // The engine cuts track names at 64 letters. The clip and the song's own folder have the whole name.
        auto complete = [] (String& s, const String& whole) { if (whole.startsWith (s)) s = whole; };
        if (auto* clip = t.getClips().isEmpty() ? nullptr : t.getClips()[0])
        {
            if (song.isEmpty())                                      complete (part, clip->getName());
            else if (dynamic_cast<te::WaveAudioClip*> (clip))        complete (song, Session::songOf (Session::getOriginal (*clip)).getSiblingFile ("name.txt").loadFileAsString());
        }
        const auto instrument = InstrumentPlugin::on (t);
        colour = instrument == Instrument::drums ? look::forPart ("Drums")
               : instrument == Instrument::piano ? look::forPart ("Piano")
               : look::forPart (song.isNotEmpty() || t.getClips().isEmpty() ? part : t.getClips()[0]->getName());
        setTooltip (song.isEmpty() ? part : part + ", " + song);

        remove.setTooltip ("Delete this track");
        remove.setTitle ("Delete track " + t.getName());
        remove.onClick = [this]
        {
            MessageManager::callAsync ([s = &owner.session, id = track->itemID]
            {
                if (auto t2 = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*s->edit, id)))
                    s->deleteTrack (*t2);
            });
        };
        volume.setRange (-48.0, 6.0, 0.1);
        volume.setSkewFactorFromMidPoint (-12.0);
        volume.setDoubleClickReturnValue (true, 0.0);
        volume.setTitle ("Volume of " + t.getName());
        volume.setTextValueSuffix (" dB");
        volume.setPopupDisplayEnabled (true, true, &owner);
        volume.setScrollWheelEnabled (false);
        volume.setMouseClickGrabsKeyboardFocus (false);
        if (auto v = t.getVolumePlugin())
            volume.setValue (v->getVolumeDb(), dontSendNotification);
        volume.onValueChange = [this]
        {
            if (auto v = track->getVolumePlugin())
                v->setVolumeDb (volume.getValue() <= volume.getMinimum() ? -100.0f : (float) volume.getValue());
        };
        addAndMakeVisible (volume);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (look::panel.interpolatedWith (colour, 0.1f));
        g.setColour (look::line);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
        g.setColour (colour);
        g.fillRect (0, 0, 5, getHeight() - 1);

        int y = 5;
        auto write = [&] (const String& s, const Font& f, int width, int maxLines, int lineHeight)
        {
            g.setFont (f);
            for (auto& line : look::wrap (s, f, width, maxLines))
            {
                g.drawText (line, 14, y, width, lineHeight, Justification::centredLeft, true);
                y += lineHeight;
            }
        };
        g.setColour (look::text);
        const auto big = look::font (14.5f, true);
        const int width = getWidth() - 48;
        if (auto lines = look::wrap (part, big, width, 2); GlyphArrangement::getStringWidth (big, lines[lines.size() - 1]) <= (float) width)
            write (part, big, width, 2, 20);
        else
            write (part, look::font (13.0f, true), width, 3, 16);
        g.setColour (look::quiet);
        write (song, look::font (12.5f), getWidth() - 20, 2, 14);
    }

    void resized() override
    {
        remove.setBounds (getWidth() - 28, 4, 20, 20);
        mute.setBounds (14, 55, 44, 23);
        solo.setBounds (62, 55, 44, 23);
        volume.setBounds (110, 55, getWidth() - 116, 23);
    }

    Timeline& owner;
    te::AudioTrack::Ptr track;
    String part, song; // what it holds, and the song it came from if it is a separated part
    Colour colour;
    TextButton mute { "Mute" }, solo { "Solo" }, remove { "x" };
    Slider volume { Slider::LinearHorizontal, Slider::NoTextBox };
};

//==============================================================================
struct Timeline::Playhead : Component
{
    Playhead()                          { setInterceptsMouseClicks (false, false); }
    void paint (Graphics& g) override   { g.fillAll (Colours::white); }
};

struct Timeline::Ruler : Component
{
    explicit Ruler (Timeline& o) : owner (o) {}

    void paint (Graphics& g) override
    {
        g.fillAll (look::panel);
        auto bar = owner.session.getBeatLength() * 4.0;
        int step = 1;
        while (bar * step * owner.pixelsPerSecond < 44.0)
            step *= 2;
        auto scroll = owner.view.getViewPositionX();
        g.setFont (look::font (12.0f));
        for (int i = (int) (scroll / owner.pixelsPerSecond / bar / step) * step;; i += step)
        {
            auto x = owner.xFor (i * bar) - scroll;
            if (x > getWidth())
                break;
            g.setColour (look::line);
            g.fillRect (x, 0, 1, getHeight());
            g.setColour (look::quiet);
            g.drawText (String (i + 1), x + 5, 0, 50, getHeight(), Justification::centredLeft);
        }
        g.setColour (Colours::white);
        g.fillRect (owner.xFor (owner.getPlayhead()) - scroll, 0, 2, getHeight());
    }

    void mouseDown (const MouseEvent& e) override   { mouseDrag (e); }
    void mouseDrag (const MouseEvent& e) override
    {
        owner.setPlayheadTo (owner.snap (jmax (0.0, (e.x + owner.view.getViewPositionX()) / owner.pixelsPerSecond), ! e.mods.isAltDown()));
    }

    Timeline& owner;
};

//==============================================================================
struct Timeline::Lanes : Component
{
    explicit Lanes (Timeline& o) : owner (o) {}

    enum class Mode { none, move, trimLeft, trimRight };
    struct Hit { te::Clip* clip = nullptr; Rectangle<int> area; };

    Rectangle<int> areaOf (te::Clip& c, int trackIndex) const
    {
        auto p = c.getPosition();
        auto x = owner.xFor (p.getStart().inSeconds());
        return { x, trackIndex * trackHeight + 4, jmax (4, owner.xFor (p.getEnd().inSeconds()) - x), trackHeight - 9 };
    }

    Hit find (Point<int> pos) const
    {
        auto tracks = owner.session.getTracks();
        if (auto t = tracks[pos.y / trackHeight])
            for (int i = t->getClips().size(); --i >= 0;)
            {
                auto c = t->getClips()[i];
                if (auto a = areaOf (*c, pos.y / trackHeight); a.contains (pos))
                    return { c, a };
            }
        return {};
    }

    void paint (Graphics& g) override
    {
        g.fillAll (look::ground);
        auto seen = g.getClipBounds();
        auto bar = owner.session.getBeatLength() * 4.0;
        int step = 1;
        while (bar * step * owner.pixelsPerSecond < 24.0)
            step *= 2;
        g.setColour (look::stripe);
        for (int i = (int) (seen.getX() / owner.pixelsPerSecond / bar / step); owner.xFor (i * step * bar) < seen.getRight(); ++i)
            if (i % 2 == 0)
                g.fillRect (owner.xFor (i * step * bar), 0, owner.xFor (step * bar), getHeight());

        auto tracks = owner.session.getTracks();
        bool anySolo = false;
        for (auto t : tracks)
            anySolo = anySolo || t->isSolo (false);

        for (int i = 0; i < tracks.size(); ++i)
        {
            auto t = tracks[i];
            g.setColour (look::line.withAlpha (0.6f));
            g.fillRect (seen.getX(), (i + 1) * trackHeight - 1, seen.getWidth(), 1);
            const bool quiet = t->isMuted (false) || (anySolo && ! t->isSolo (false));
            for (auto c : t->getClips())
                drawClip (g, *c, previewed (*c, areaOf (*c, i)), seen, quiet);
        }
    }

    Rectangle<int> previewed (te::Clip& c, Rectangle<int> a) const
    {
        if (mode == Mode::move && owner.isSelected (c.itemID))
            return a.translated (owner.xFor (delta), laneDelta * trackHeight);
        if (c.itemID == active && mode == Mode::trimLeft)
            return a.withLeft (jmin (a.getRight() - 4, a.getX() + owner.xFor (delta)));
        if (c.itemID == active && mode == Mode::trimRight)
            return a.withRight (jmax (a.getX() + 4, a.getRight() + owner.xFor (delta)));
        return a;
    }

    void drawNotes (Graphics& g, te::MidiClip& c, Rectangle<int> a, Rectangle<int> shown, bool quiet)
    {
        const auto pixelsPerBeat = owner.session.getBeatLength() * owner.pixelsPerSecond;
        const auto repeat = c.getLoopLengthBeats().inBeats();
        if (repeat <= 0)
            return;
        const bool drums = c.getAudioTrack() != nullptr && InstrumentPlugin::on (*c.getAudioTrack()) == Instrument::drums;
        const auto moved = mode == Mode::trimLeft && c.itemID == active ? delta / owner.session.getBeatLength() : 0.0;
        const auto origin = a.getX() - (c.getPosition().getOffset().inSeconds() / owner.session.getBeatLength() + moved) * pixelsPerBeat;
        const auto& notes = c.getSequence().getNotes();

        int lowest = 127, highest = 0;
        for (auto n : notes)
        {
            lowest = jmin (lowest, n->getNoteNumber());
            highest = jmax (highest, n->getNoteNumber());
        }
        const auto rows = drums ? numDrums : jmax (12, highest - lowest + 1);
        const auto rowHeight = shown.getHeight() / (float) rows;

        Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (shown);
        for (auto i = (int) std::floor ((shown.getX() - origin) / (repeat * pixelsPerBeat)); origin + i * repeat * pixelsPerBeat < shown.getRight(); ++i)
        {
            const auto left = origin + i * repeat * pixelsPerBeat;
            g.setColour (look::ground.withAlpha (0.35f));
            if (left > a.getX() + 1)
                g.fillRect ((float) left, (float) shown.getY(), 1.0f, (float) shown.getHeight());
            g.setColour (look::ground.withAlpha (quiet ? 0.5f : 0.78f));
            for (auto n : notes)
            {
                const auto start = n->getStartBeat().inBeats();
                if (start >= repeat - 1e-6)
                    continue;
                int row = highest - n->getNoteNumber() + (rows - (highest - lowest + 1)) / 2;
                if (drums)
                    for (int d = 0; d < numDrums; ++d)
                        if (drumKit[d].pitch == n->getNoteNumber())
                            row = d;
                const auto length = jmin (repeat - start, n->getLengthBeats().inBeats());
                g.fillRect (Rectangle<float> ((float) (left + start * pixelsPerBeat), shown.getY() + row * rowHeight,
                                              (float) jmax (2.0, length * pixelsPerBeat - 1.0), jmax (2.0f, rowHeight - 1.0f)));
            }
        }
    }

    void drawClip (Graphics& g, te::Clip& c, Rectangle<int> a, Rectangle<int> seen, bool quiet)
    {
        if (! a.intersects (seen))
            return;
        const auto colour = look::forPart (c.getName()).withMultipliedAlpha (quiet ? 0.35f : 1.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (a.toFloat(), 4.0f);

        // Only ask for the part of the waveform that is on screen.
        auto body = a.withTrimmedTop (18).reduced (1, 2);
        auto shown = body.getIntersection (seen.withY (body.getY()).withHeight (body.getHeight()));
        if (auto pattern = dynamic_cast<te::MidiClip*> (&c))
        {
            if (! shown.isEmpty())
                drawNotes (g, *pattern, a, shown, quiet);
        }
        else if (auto wave = dynamic_cast<te::WaveAudioClip*> (&c); wave != nullptr && ! shown.isEmpty())
        {
            auto offset = c.getPosition().getOffset().inSeconds() + (mode == Mode::trimLeft && c.itemID == active ? delta : 0.0);
            auto from = offset + (shown.getX() - a.getX()) / owner.pixelsPerSecond;
            g.setColour (look::ground.withAlpha (quiet ? 0.5f : 0.78f));
            owner.waveFor (c.getSourceFileReference().getFile())
                .drawChannel (g, shown, { te::TimePosition::fromSeconds (from), te::TimePosition::fromSeconds (from + shown.getWidth() / owner.pixelsPerSecond) },
                              0, 1.5f * Decibels::decibelsToGain (wave->getGainDB())); // a little taller, so quiet parts can be read
        }

        // The name stays visible while any of the clip is.
        auto label = a.withHeight (18).reduced (6, 0);
        label.setLeft (jmax (label.getX(), owner.view.getViewPositionX() + 6));
        g.setColour (look::ground);
        g.setFont (look::font (12.5f, true));
        if (label.getWidth() > 14)
            g.drawText (c.getName(), label, Justification::centredLeft, true);

        if (owner.isSelected (c.itemID))
        {
            g.setColour (Colours::white);
            g.drawRoundedRectangle (a.toFloat().reduced (1.0f), 4.0f, 2.5f);
        }
    }

    Mode modeFor (const Hit& h, int x) const
    {
        if (h.clip == nullptr)                                   return Mode::none;
        if (h.area.getWidth() > 24 && x < h.area.getX() + 7)     return Mode::trimLeft;
        if (h.area.getWidth() > 24 && x > h.area.getRight() - 7) return Mode::trimRight;
        return Mode::move;
    }

    void mouseMove (const MouseEvent& e) override
    {
        auto m = modeFor (find (e.getPosition()), e.x);
        setMouseCursor (m == Mode::none ? MouseCursor::NormalCursor : m == Mode::move ? MouseCursor::DraggingHandCursor : MouseCursor::LeftRightResizeCursor);
    }

    void mouseDown (const MouseEvent& e) override
    {
        mode = Mode::none;
        delta = 0;
        laneDelta = 0;
        auto h = find (e.getPosition());
        if (h.clip == nullptr)
        {
            owner.select ({});
            owner.setPlayheadTo (owner.snap (e.x / owner.pixelsPerSecond, ! e.mods.isAltDown()));
            return;
        }

        active = h.clip->itemID;
        pending = modeFor (h, e.x);
        auto picked = owner.selection;
        if (e.mods.isShiftDown() || e.mods.isCommandDown())
        {
            if (owner.isSelected (active)) picked.erase (std::find (picked.begin(), picked.end(), active));
            else                           picked.push_back (active);
            pending = Mode::none;
            owner.select (picked);
        }
        else if (! owner.isSelected (active))
            owner.select ({ active });
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (find (e.getPosition()).clip != nullptr)
            return;
        if (auto t = owner.session.getTracks()[e.y / trackHeight])
            if (auto id = owner.session.addPattern (*t, owner.barBefore (e.x / owner.pixelsPerSecond)); id.isValid())
                owner.select ({ id });
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (pending == Mode::none || (mode == Mode::none && e.getDistanceFromDragStart() < 4))
            return;
        auto c = owner.session.getClip (active);
        if (c == nullptr)
            return;
        mode = pending;
        auto p = c->getPosition();
        auto edge = (mode == Mode::trimRight ? p.getEnd() : p.getStart()).inSeconds();
        delta = owner.snap (jmax (0.0, edge + e.getDistanceFromDragStartX() / owner.pixelsPerSecond), ! e.mods.isAltDown()) - edge;
        laneDelta = mode == Mode::move ? roundToInt (e.getDistanceFromDragStartY() / (double) trackHeight) : 0;
        repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        auto m = std::exchange (mode, Mode::none);
        pending = Mode::none;
        auto c = owner.session.getClip (active);
        if (c == nullptr || m == Mode::none)
            return;
        if (m == Mode::move)            owner.session.moveClips (owner.selection, delta, laneDelta);
        else if (m == Mode::trimLeft)   owner.session.trimClip (active, true, c->getPosition().getStart().inSeconds() + delta);
        else                            owner.session.trimClip (active, false, c->getPosition().getEnd().inSeconds() + delta);
        repaint();
    }

    Timeline& owner;
    Mode mode = Mode::none, pending = Mode::none;
    te::EditItemID active;
    double delta = 0;
    int laneDelta = 0;
};

//==============================================================================
Timeline::Timeline (Session& s) : session (s)
{
    lanes = std::make_unique<Lanes> (*this);
    ruler = std::make_unique<Ruler> (*this);
    playhead = std::make_unique<Playhead>();
    lanes->addAndMakeVisible (*playhead);
    view.setViewedComponent (lanes.get(), false);
    view.setScrollBarsShown (true, true);
    view.setWantsKeyboardFocus (false); // or it would scroll on the arrow keys, which move clips
    view.onScroll = [this] { followScroll(); };
    view.onZoomWheel = [this] (const MouseEvent& e, const MouseWheelDetails& w) { zoomBy (std::pow (1.8, w.deltaY * 2.0), e.getEventRelativeTo (&view).x); };
    addAndMakeVisible (view);
    addAndMakeVisible (*ruler);
    addAndMakeVisible (headerClip);
    headerClip.addAndMakeVisible (headerColumn);
    startTimerHz (30);
}

Timeline::~Timeline()   { releaseEdit(); }

void Timeline::releaseEdit()
{
    selection.clear();
    headers.clear();
    waves.clear();
}

te::SmartThumbnail& Timeline::waveFor (const File& f)
{
    auto& w = waves[f.getFullPathName()];
    if (w == nullptr)
        w = std::make_unique<te::SmartThumbnail> (session.engine, te::AudioFile (session.engine, f), *lanes, nullptr);
    return *w;
}

bool Timeline::isSelected (te::EditItemID id) const     { return std::find (selection.begin(), selection.end(), id) != selection.end(); }

void Timeline::select (std::vector<te::EditItemID> ids)
{
    selection = std::move (ids);
    lanes->repaint();
    if (onSelectionChange) onSelectionChange();
}

void Timeline::selectAll()
{
    std::vector<te::EditItemID> ids;
    for (auto t : session.getTracks())
        for (auto c : t->getClips())
            ids.push_back (c->itemID);
    select (ids);
}

void Timeline::rebuild()
{
    std::erase_if (selection, [this] (auto id) { return session.getClip (id) == nullptr; });
    headers.clear();
    for (auto t : session.getTracks())
        headerColumn.addAndMakeVisible (headers.add (new Header (*this, *t)));
    layoutContent();
    lanes->repaint();
    repaint();
    if (onSelectionChange) onSelectionChange();
}

void Timeline::layoutContent()
{
    auto length = session.edit->getLength().inSeconds();
    lanes->setSize (jmax (view.getMaximumVisibleWidth(), xFor (length * 1.15 + 20.0)),
                    jmax (view.getMaximumVisibleHeight(), headers.size() * trackHeight));
    headerColumn.setSize (headerWidth, jmax (1, headers.size() * trackHeight));
    for (int i = 0; i < headers.size(); ++i)
        headers[i]->setBounds (0, i * trackHeight, headerWidth, trackHeight);
    followScroll();
}

void Timeline::followScroll()
{
    headerColumn.setTopLeftPosition (0, -view.getViewPositionY());
    ruler->repaint();
    timerCallback();
}

void Timeline::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (rulerHeight);
    ruler->setBounds (top.withTrimmedLeft (headerWidth));
    headerClip.setBounds (r.removeFromLeft (headerWidth).withTrimmedBottom (view.getScrollBarThickness()));
    view.setBounds (r);
    layoutContent();
}

void Timeline::paint (Graphics& g)
{
    g.fillAll (look::ground);
    g.setColour (look::panel);
    g.fillRect (0, 0, headerWidth, rulerHeight);
}

void Timeline::paintOverChildren (Graphics& g)
{
    if (headers.isEmpty())
    {
        g.setColour (look::text);
        g.setFont (look::font (20.0f, true));
        auto r = getLocalBounds();
        g.drawText ("Drop a song here to start", r.withTrimmedBottom (34), Justification::centred);
        g.setColour (look::quiet);
        g.setFont (look::font (14.5f));
        g.drawText ("or click Import a song, Drum pattern or Piano part on the left", r.withTrimmedTop (34), Justification::centred);
    }
    if (dropping)
    {
        g.setColour (Colours::white);
        g.drawRect (getLocalBounds(), 3);
    }
}

void Timeline::filesDropped (const StringArray& files, int x, int)
{
    dropping = false;
    repaint();
    if (onFilesDropped) onFilesDropped (files, dropTime (x));
}

void Timeline::itemDropped (const SourceDetails& d)
{
    dropping = false;
    repaint();
    if (onLibraryDropped) onLibraryDropped (dropTime (d.localPosition.x));
}

double Timeline::dropTime (int x) const
{
    return snap (headers.isEmpty() ? 0.0 : jmax (0.0, (x - headerWidth + view.getViewPositionX()) / pixelsPerSecond), true);
}

double Timeline::getPlayhead() const    { return session.edit->getTransport().getPosition().inSeconds(); }

void Timeline::setPlayheadTo (double s)
{
    session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (s));
    ruler->repaint();
    timerCallback();
}

double Timeline::snap (double s, bool enabled) const
{
    auto beat = session.getBeatLength();
    return enabled ? std::round (s / beat) * beat : s;
}

double Timeline::barBefore (double s) const
{
    auto bar = session.getBeatLength() * 4.0;
    return std::floor (jmax (0.0, s) / bar + 1e-6) * bar;
}

void Timeline::timerCallback()
{
    if (session.edit == nullptr)
        return;
    auto x = xFor (getPlayhead());
    auto wanted = Rectangle<int> (x, 0, 2, lanes->getHeight());
    if (playhead->getBounds() != wanted)
    {
        playhead->setBounds (wanted);
        ruler->repaint();
        if (session.edit->getTransport().isPlaying() && ! Component::isMouseButtonDownAnywhere()
            && (x > view.getViewPositionX() + view.getViewWidth() || x < view.getViewPositionX()))
            view.setViewPosition (jmax (0, x - 40), view.getViewPositionY());
    }
}

void Timeline::zoomBy (double factor, int anchorX)
{
    auto time = (view.getViewPositionX() + anchorX) / pixelsPerSecond;
    pixelsPerSecond = jlimit (1.0, 400.0, pixelsPerSecond * factor);
    layoutContent();
    view.setViewPosition (jmax (0, xFor (time) - anchorX), view.getViewPositionY());
    lanes->repaint();
    followScroll();
}

void Timeline::zoomToFit()
{
    auto length = session.edit->getLength().inSeconds();
    if (length <= 0 || view.getWidth() <= 0)
        return;
    pixelsPerSecond = jlimit (1.0, 400.0, (view.getWidth() - 40) / length);
    layoutContent();
    view.setViewPosition (0, view.getViewPositionY());
    lanes->repaint();
}
