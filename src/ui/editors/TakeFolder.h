#pragma once

#include "ui/Session.h"

namespace take::ui
{
// The take folder (spec section 6): a region's takes stacked under its comp. Swiping across a take uses
// that part of it; the joins crossfade over 8 ms. Clicking a take's name uses all of it.
class TakeFolder : public juce::Component, private Session::Listener
{
public:
    TakeFolder (Session& session, const juce::String& regionId);
    ~TakeFolder() override;

    static constexpr int labelWidth = 120;
    static constexpr int hintHeight = 30;
    static constexpr int compHeight = 40;
    static constexpr int laneHeight = 38;

    int numTakes() const;
    juce::Rectangle<int> compBounds() const;
    juce::Rectangle<int> laneBounds (int takeIndex) const;      // the swipe area of one take
    juce::Rectangle<int> labelBounds (int takeIndex) const;

    // Gestures (the mouse calls these, and so does the self-test).
    void swipe (int takeIndex, int fromX, int toX);
    void useWhole (int takeIndex);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    juce::ValueTree region() const;
    std::vector<juce::ValueTree> takes() const;
    Tick tickAtX (int x) const;
    int xForTick (Tick t) const;
    void paintTake (juce::Graphics&, const juce::ValueTree& take, juce::Rectangle<int> r, juce::Colour colour, bool audio) const;

    void documentChanged() override { repaint(); }
    void appearanceChanged() override { repaint(); }

    Session& session;
    juce::String regionId;
    int dragLane = -1, dragFromX = 0, dragToX = 0;
    int scrollY = 0;
};
} // namespace take::ui
