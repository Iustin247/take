#pragma once

#include "ui/Session.h"
#include "ui/widgets/Widgets.h"

namespace take::ui
{
class TrackHeader;

// The arrangement (spec section 6): track headers, sections over the bar ruler, the cycle band,
// regions with real waveforms and notes, zoom, scroll and snap.
class ArrangementView : public juce::Component,
                        public juce::TooltipClient,
                        private Session::Listener,
                        private juce::ScrollBar::Listener
{
public:
    explicit ArrangementView (Session& session);
    ~ArrangementView() override;

    static constexpr int headerWidth = 224;
    static constexpr int sectionHeight = 22;
    static constexpr int rulerHeight = 28;
    static constexpr int cycleBandHeight = 9;
    static constexpr int groupRowHeight = 40;
    static constexpr int scrollbarSize = 10;
    static constexpr int autoLaneHeight = 56;

    struct Row
    {
        juce::ValueTree track;
        int y = 0;          // in lane coordinates (before scrolling)
        int height = 72;
        bool member = false;
        int lane = 0;       // height of the automation lane under the regions (0: hidden)
    };

    const std::vector<Row>& rows() const noexcept { return rowList; }

    // Geometry in this component's coordinates.
    juce::Rectangle<int> lanesArea() const;
    juce::Rectangle<int> rulerArea() const;
    juce::Rectangle<int> sectionsArea() const;
    juce::Rectangle<int> regionBounds (const juce::String& regionId) const;
    juce::Rectangle<int> rowBounds (const juce::String& trackId) const;
    // The automation lane strip under a track's regions (empty if hidden), and its name chip.
    juce::Rectangle<int> autoLaneBounds (const juce::String& trackId) const;
    juce::Rectangle<int> autoLaneNameBounds (const juce::String& trackId) const;
    int xForTick (Tick t) const;
    Tick tickAtX (int x) const;

    // Gestures. The mouse handlers call these, and so does the self-test.
    void pressAt (juce::Point<int> position, juce::ModifierKeys mods, int clicks = 1);
    void dragTo (juce::Point<int> position, juce::ModifierKeys mods);
    void release (juce::Point<int> position, juce::ModifierKeys mods);

    void startRename (const juce::String& regionId);
    bool isRenaming() const noexcept { return renameEditor != nullptr; }
    void finishRename (bool commit);

    void zoomBy (double factor, int aroundX);
    void zoomToFit();
    void scrollToShow (Tick t);

    // Region context menu (right-click, the more button, Shift+F10). The main component provides it.
    juce::PopupMenu regionMenu();
    std::function<juce::PopupMenu()> regionMenuProvider;

    // Comments sit on the bar ruler; clicking one asks the main component to edit it.
    std::function<void (const juce::String& commentId)> onCommentClicked;
    juce::Rectangle<int> commentBounds (const juce::String& commentId) const;
    // The "3 takes" badge on a region with more than one take; clicking it opens the take folder.
    juce::Rectangle<int> takeBadgeBounds (const juce::String& regionId) const;

    juce::String getTooltip() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;

private:
    enum class Drag { None, Move, TrimStart, TrimEnd, Marquee, Scrub, CycleNew, CycleMove, CycleStart, CycleEnd, AutoPoint };
    void paintAutoLane (juce::Graphics&, const Row& row);
    bool pressAutoLane (juce::Point<int> p, juce::ModifierKeys mods, int clicks);
    double laneValueAtY (const juce::ValueTree& track, int y) const;
    juce::ValueTree autoPoint;

    void rebuildRows();
    void rebuildHeaders();
    void layoutHeaders();
    void updateScrollbars();
    void showEmptyState();

    struct Hit
    {
        juce::ValueTree region;
        juce::ValueTree track;
        bool nearStart = false, nearEnd = false;
    };
    Hit hitTest (juce::Point<int> p) const;
    const Row* rowAt (int y) const;
    juce::Array<juce::ValueTree> visibleRegions (const Row& row) const;

    void paintRuler (juce::Graphics&);
    void paintSections (juce::Graphics&);
    void paintLanes (juce::Graphics&);
    void paintRegion (juce::Graphics&, const juce::ValueTree& region, const juce::ValueTree& track, juce::Rectangle<int> r);
    void paintAudio (juce::Graphics&, const juce::ValueTree& region, juce::Rectangle<int> r, juce::Colour ink);
    void paintNotes (juce::Graphics&, const juce::ValueTree& region, juce::Rectangle<int> r, juce::Colour ink);
    void paintPattern (juce::Graphics&, const juce::ValueTree& region, juce::Rectangle<int> r, juce::Colour ink);
    void showContextMenu (juce::Point<int> p);

    void documentChanged() override;
    void documentReplaced() override;
    void selectionChanged() override { repaint(); }
    void viewChanged() override;
    void transportMoved() override;
    void appearanceChanged() override;
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;

    Session& session;
    std::vector<Row> rowList;
    int contentHeight = 0;
    int scrollY = 0;
    std::vector<std::unique_ptr<TrackHeader>> headers;
    juce::Component headerColumn;
    juce::ScrollBar hScroll { false }, vScroll { true };
    std::unique_ptr<juce::TextEditor> renameEditor;
    juce::String renamingId;

    SoftButton generate { "Generate", true }, addAudio { "Record audio" }, addInstrument { "Add instrument" }, importFiles { "Import files" },
        openDemo { "Open the demo song" };

    Drag drag = Drag::None;
    juce::Point<int> pressPos;
    bool dragged = false;
    juce::String anchorId;
    Tick anchorOriginalStart = 0, anchorOriginalEnd = 0;
    Tick appliedDelta = 0;
    Tick cycleOriginalStart = 0, cycleOriginalEnd = 0;
    juce::Rectangle<int> marquee;
    juce::StringArray marqueeBase;
    Tick lastPlayheadX = -1;
};
} // namespace take::ui
