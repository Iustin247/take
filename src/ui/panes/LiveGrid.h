#pragma once

#include "ui/Session.h"
#include "ui/widgets/Widgets.h"

namespace take::ui
{
// The Live grid (spec section 6): tracks by scenes. Click a loop to start it on the next bar, click again to
// stop; launch whole scenes; that track's arrangement is silent meanwhile. Launching is never saved. A scene
// can be copied into the song (right-click its name).
class LiveGrid : public juce::Component, public juce::SettableTooltipClient, private Session::Listener, private juce::Timer
{
public:
    explicit LiveGrid (Session& session);
    ~LiveGrid() override;

    static constexpr int nameWidth = 150, headerHeight = 34, rowHeight = 40, cellWidth = 132;

    int numScenes() const;
    juce::Rectangle<int> cellBounds (int row, int scene) const;
    juce::Rectangle<int> sceneBounds (int scene) const;
    juce::String cellAt (int row, int scene) const;   // the loop's id, or empty

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    std::vector<juce::ValueTree> tracks() const;
    void timerCallback() override { repaint(); }
    void documentChanged() override { repaint(); }
    void documentReplaced() override { repaint(); }
    void transportMoved() override { repaint(); }
    void appearanceChanged() override { repaint(); }

    Session& session;
    int scrollY = 0;
};
} // namespace take::ui
