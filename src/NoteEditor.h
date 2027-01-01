#pragma once
#include "Look.h"
#include "Session.h"

/** Edits the notes of one pattern: a grid of squares for drums, a piano roll for piano. */
class NoteEditor : public juce::Component, private juce::Timer, private juce::ScrollBar::Listener
{
public:
    explicit NoteEditor (Session&);
    ~NoteEditor() override;

    /** Shows a pattern, or nothing for an invalid id. Call again whenever the project changes. */
    void show (te::EditItemID);
    void releaseEdit();
    bool deleteSelectedNotes();         // false if no notes are selected
    std::function<void()> onEdit;       // a note changed

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Where a beat and a pitch are drawn, for tests. */
    juce::Point<int> pointFor (double beat, int pitch) const;
    juce::Slider loudness { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::ComboBox length, grid;

private:
    enum class Mode { none, paintHits, erase, move, resize, box, keys };
    struct Original { juce::ValueTree note; double start, length; int pitch; };

    Session& session;
    te::EditItemID clip;
    Instrument instrument = Instrument::none;
    juce::Array<juce::ValueTree> selected;
    juce::Label lengthLabel { {}, "Pattern length" }, gridLabel { {}, "Note grid" }, loudnessLabel { {}, "Loudness" };
    juce::ScrollBar scroll { true };
    juce::Rectangle<int> keysArea, notesArea, hintArea;

    Mode mode = Mode::none;
    juce::ValueTree grabbed;
    std::vector<Original> originals;
    juce::Point<int> dragStart;
    juce::Rectangle<int> box;
    int heardPitch = -1, newVelocity = 100;
    double newLength = 1.0, playBeat = -1;
    bool stepStarted = false;

    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double) override     { repaint(); }
    te::MidiList* getNotes() const;
    bool isDrums() const                { return instrument == Instrument::drums; }
    double getPatternBeats() const;
    double getGridBeats() const;
    float getRowHeight() const;
    float yForPitch (int pitch) const;
    int pitchAt (int y) const;          // -1 if there isn't one
    float xForBeat (double beat) const;
    double beatAt (int x) const;
    juce::Rectangle<float> areaOf (const te::MidiNote&) const;
    te::MidiNote* noteAt (juce::Point<int>) const;
    bool isSelected (const te::MidiNote&) const;
    void beginStep();
    void edited();
    void hear (int pitch, int velocity);
    void remove (te::MidiNote&);
    void grab (te::MidiNote&);
    void dragNotes (const juce::MouseEvent&);
    void dragHits (juce::Point<int>);
    void showLoudness();
    void paintKeys (juce::Graphics&);
};
