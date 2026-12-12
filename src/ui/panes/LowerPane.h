#pragma once

#include "ui/editors/Editors.h"
#include "ui/panes/Mixer.h"

namespace take::ui
{
// The lower pane (spec section 11). Its title is a dropdown that switches it: Editor or Mixer (Smart
// Controls, Live grid and Sound designer join it in stage 6), and Takes shows the take folder. The Editor shows the audio editor, the
// piano roll or the step sequencer for the selected region.
class LowerPaneView : public juce::Component, private Session::Listener
{
public:
    explicit LowerPaneView (Session& session);
    ~LowerPaneView() override;

    static constexpr int headerHeight = 40;

    juce::Component* content() const noexcept { return body.get(); }
    template <typename T> T* contentAs() const { return dynamic_cast<T*> (body.get()); }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void refresh();
    void viewChanged() override { refresh(); }
    void selectionChanged() override { refresh(); }
    void documentChanged() override { refresh(); }
    void documentReplaced() override { shownKey.clear(); refresh(); }
    void appearanceChanged() override { repaint(); }

    Session& session;
    DropdownButton title { "Lower pane" };
    IconButton close { "Close the lower pane", Icon::Close };
    std::unique_ptr<juce::Component> body;
    juce::String shownKey;     // what the body shows: "mixer", "audio:c12", ...
    juce::String message;      // shown when there is nothing to edit
};
} // namespace take::ui
