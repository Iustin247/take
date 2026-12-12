#pragma once

#include "ui/Theme.h"
#include "ui/widgets/Icons.h"

#include <functional>
#include <optional>

// Small custom-drawn controls: soft filled shapes, no outlines, a visible focus ring (spec section 11).
namespace take::ui
{
class IconButton : public juce::Button
{
public:
    enum class Style
    {
        Plain,     // icon on a soft fill when hovered
        Filled,    // icon on a raised fill
        Accent,    // the round accent button (Play)
    };

    IconButton (const juce::String& name, Icon icon, Style style = Style::Plain);

    void setIcon (Icon newIcon) { icon = newIcon; repaint(); }
    // While toggled on, the icon takes this colour (e.g. Cycle in the accent colour).
    void setOnColour (juce::Colour colour) { onColour = colour; repaint(); }
    void setOnTopBar (bool onTopBar) { topBar = onTopBar; repaint(); }

    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    // Right-click (or the context-menu key) opens this instead of clicking the button.
    std::function<void()> onRightClick;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    Icon icon;
    Style style;
    std::optional<juce::Colour> onColour;
    bool topBar = false;
};

// A setting shown as a button with its name inside ("Tool: Pointer"). Clicking opens a menu.
class DropdownButton : public juce::Button
{
public:
    explicit DropdownButton (const juce::String& name);

    void setLabel (const juce::String& newLabel) { label = newLabel; repaint(); }
    void setValue (const juce::String& newValue) { value = newValue; repaint(); }
    juce::String getValue() const { return value; }
    void setOnTopBar (bool onTopBar) { topBar = onTopBar; repaint(); }
    // Compact: no chevron, value centred (for narrow places like mixer strips).
    void setCompact (bool c) { compact = c; repaint(); }

    // Builds the menu each time it opens.
    std::function<juce::PopupMenu()> buildMenu;

    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    void clicked() override;
    int idealWidth() const;

private:
    juce::String label, value;
    bool topBar = false, compact = false;
};

// One letter that toggles: M (mute), S (solo), R (arm), I (input monitor).
class LetterToggle : public juce::Button
{
public:
    LetterToggle (const juce::String& name, const juce::String& letter, juce::Colour onFill);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    juce::String letter;
    juce::Colour onFill;
};

// A plain text button with a soft fill; `accent` makes it one of the (at most two) accent buttons.
class SoftButton : public juce::Button
{
public:
    SoftButton (const juce::String& text, bool accent = false);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    int idealWidth() const;

private:
    bool accent;
};

// Draws the keyboard focus ring used by every control.
void drawFocusRing (juce::Graphics&, juce::Rectangle<float> area, float radius);
} // namespace take::ui
