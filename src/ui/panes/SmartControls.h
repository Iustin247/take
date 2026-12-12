#pragma once

#include "core/SmartControls.h"
#include "ui/widgets/Bindings.h"

namespace take::ui
{
// The Smart Controls pane (spec section 7): eight knobs for the selected track. Right-click: automate, reset,
// MIDI learn.
class SmartControlsView : public juce::Component, private Session::Listener
{
public:
    explicit SmartControlsView (Session& session);
    ~SmartControlsView() override;

    Knob* knob (int index) { return index >= 0 && index < (int) knobs.size() ? knobs[(size_t) index].get() : nullptr; }
    int numKnobs() const { return (int) knobs.size(); }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void rebuild();
    void selectionChanged() override { rebuild(); }
    void documentReplaced() override { rebuild(); }
    void documentChanged() override;
    void appearanceChanged() override { repaint(); }

    Session& session;
    juce::ValueTree track;
    smart::Kind kind = smart::Kind::Audio;
    std::vector<std::unique_ptr<Knob>> knobs;
};
} // namespace take::ui
