#pragma once

#include "ui/widgets/Bindings.h"

namespace take::ui
{
// The Mixer (spec section 7): a strip per track in track order with output, pan, the effects line,
// fader, dBFS meter with peak hold, M and S; then the two returns and Main. Strips narrow before the
// mixer scrolls, so Main stays in view.
class Mixer : public juce::Component, private Session::Listener, private juce::Timer
{
public:
    explicit Mixer (Session& session);
    ~Mixer() override;

    static constexpr int widestStrip = 96;
    static constexpr int narrowestStrip = 68;

    class Strip;
    int numTrackStrips() const { return (int) strips.size(); }
    Strip* stripFor (const juce::String& trackId);
    Strip* mainStrip() { return main.get(); }
    juce::Rectangle<int> mainStripBounds() const;
    void nudgeMainFader (double normalDelta);
    int stripWidth() const noexcept { return width; }
    Fader& faderOf (Strip&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void rebuild();
    void documentChanged() override;
    void documentReplaced() override { rebuild(); }
    void selectionChanged() override { repaint(); }
    void appearanceChanged() override { repaint(); }
    void timerCallback() override;

    Session& session;
    juce::Viewport viewport;
    juce::Component stripHolder;
    std::vector<std::unique_ptr<Strip>> strips;
    std::unique_ptr<Strip> reverb, echo, main;
    int width = widestStrip;
    juce::StringArray shownIds;
};
} // namespace take::ui
