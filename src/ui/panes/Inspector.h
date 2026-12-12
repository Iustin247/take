#pragma once

#include "ui/widgets/Bindings.h"

namespace take::ui
{
// The Inspector (spec section 11): the selected region's and track's settings.
class Inspector : public juce::Component, private Session::Listener
{
public:
    explicit Inspector (Session& session);
    ~Inspector() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // For tests: the controls by name ("Volume", "Fade in", ...).
    ValueControl* control (const juce::String& name);
    juce::TextEditor* nameField (bool region);

private:
    void rebuild();
    void documentChanged() override;
    void documentReplaced() override { rebuild(); }
    void selectionChanged() override { rebuild(); }
    void appearanceChanged() override { rebuild(); }

    struct Section
    {
        juce::String title;
        int y = 0;
    };

    juce::TextEditor* addNameField (juce::ValueTree node, const juce::String& title);
    Knob* addKnob (Binding b);
    DropdownButton* addDropdown (const juce::String& label, std::function<juce::String()> value, std::function<juce::PopupMenu()> menu);
    void addSection (const juce::String& title);
    void addInfo (std::function<juce::String()> text);

    Session& session;
    juce::Viewport viewport;
    juce::Component content;
    std::vector<std::unique_ptr<juce::Component>> owned;

    // Layout: rows of components
    struct Row
    {
        enum Kind { Header, Field, Knobs, Dropdown, Info } kind;
        juce::String title;
        std::vector<juce::Component*> items;
        std::function<juce::String()> text;
    };
    std::vector<Row> rows;
    std::vector<std::pair<std::function<juce::String()>, DropdownButton*>> dropdownValues;
    juce::String regionShown, trackShown, structureShown;
    juce::String structureOf (const juce::ValueTree& track) const;
};
} // namespace take::ui
