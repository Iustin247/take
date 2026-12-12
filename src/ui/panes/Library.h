#pragma once

#include "ui/Session.h"
#include "ui/widgets/Widgets.h"

namespace take::ui
{
// The Library pane (spec section 11): sounds (Factory, My sounds) and plugins (Racks, My plugins). Click a
// sound to give it to the selected instrument track or pad, a plugin to add it to the selected track.
class LibraryPane : public juce::Component, public juce::SettableTooltipClient, private Session::Listener, private juce::TextEditor::Listener
{
public:
    explicit LibraryPane (Session& session);
    ~LibraryPane() override;

    struct Item
    {
        juce::String header;          // a heading row when not empty
        juce::String name, detail;
        std::function<void()> apply;
    };
    const std::vector<Item>& items() const noexcept { return shown; }
    void setQuery (const juce::String& q);
    bool applyItem (const juce::String& name);    // for tests

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void rebuild();
    void textEditorTextChanged (juce::TextEditor&) override { setQuery (search.getText()); }
    void selectionChanged() override { repaint(); }
    void appearanceChanged() override { repaint(); }
    int rowAt (juce::Point<int> p) const;
    juce::Rectangle<int> listArea() const;

    Session& session;
    juce::TextEditor search;
    std::vector<Item> shown;
    int scroll = 0, hover = -1;
    static constexpr int rowHeight = 26, headerHeight = 28;
};
} // namespace take::ui
