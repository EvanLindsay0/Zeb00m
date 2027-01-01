#pragma once
#include "Look.h"
#include "Session.h"

/** Bars along the top, track controls down the left, clips in the middle. */
class Timeline : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget, private juce::Timer
{
public:
    explicit Timeline (Session&);
    ~Timeline() override;

    std::function<void()> onSelectionChange;
    std::function<void (const juce::StringArray&, double seconds)> onFilesDropped;
    std::function<void (double seconds)> onLibraryDropped; // the songs selected in the library

    std::vector<te::EditItemID> selection;
    void select (std::vector<te::EditItemID>);
    void selectAll();

    void rebuild();         // after tracks or clips change
    void releaseEdit();     // before the open project goes away
    void zoomBy (double factor, int anchorX);
    void zoomToFit();
    double getPlayhead() const;
    double barBefore (double seconds) const;

    void resized() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override     { return true; }
    void fileDragEnter (const juce::StringArray&, int, int) override    { dropping = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override               { dropping = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;
    bool isInterestedInDragSource (const SourceDetails& d) override     { return d.description == juce::var ("library"); }
    void itemDragEnter (const SourceDetails&) override                  { dropping = true; repaint(); }
    void itemDragExit (const SourceDetails&) override                   { dropping = false; repaint(); }
    void itemDropped (const SourceDetails&) override;

    static constexpr int headerWidth = 216, rulerHeight = 30, trackHeight = 72;

private:
    double dropTime (int x) const;
    struct Lanes; struct Ruler; struct Header; struct Playhead;
    struct View : juce::Viewport
    {
        std::function<void()> onScroll;
        std::function<void (const juce::MouseEvent&, const juce::MouseWheelDetails&)> onZoomWheel;
        void visibleAreaChanged (const juce::Rectangle<int>&) override  { if (onScroll) onScroll(); }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (e.mods.isCtrlDown() && onZoomWheel) onZoomWheel (e, w); else juce::Viewport::mouseWheelMove (e, w);
        }
    };

    Session& session;
    View view;
    std::unique_ptr<Lanes> lanes;
    std::unique_ptr<Ruler> ruler;
    std::unique_ptr<Playhead> playhead;
    juce::Component headerClip, headerColumn;
    juce::OwnedArray<Header> headers;
    std::map<juce::String, std::unique_ptr<te::SmartThumbnail>> waves;
    double pixelsPerSecond = 8.0;
    bool dropping = false;

    void timerCallback() override;
    void layoutContent();
    void followScroll();
    void setPlayheadTo (double seconds);
    double snap (double seconds, bool enabled) const;
    bool isSelected (te::EditItemID) const;
    te::SmartThumbnail& waveFor (const juce::File&);
    int xFor (double seconds) const     { return juce::roundToInt (seconds * pixelsPerSecond); }
};
