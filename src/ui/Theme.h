#pragma once

#include "core/Doc.h"

#include <juce_gui_basics/juce_gui_basics.h>

// Colours, fonts and sizes (spec section 11). Components ask the Theme; nothing hard-codes colours.
namespace take::ui
{
enum class ThemeName { Graphite, Ivory };

struct Palette
{
    juce::Colour canvas, arrangement, panel, raised, well, text, dim, topBar, topBarInk, topBarDim, accent, record;
    juce::Colour ink;         // dark ink on family colours
    juce::Colour grid, gridStrong, selection, focus;
};

class Theme
{
public:
    static Theme& get();

    ThemeName name() const noexcept { return themeName; }
    void setName (ThemeName n);
    const Palette& c() const noexcept { return palette; }

    // 0.85 small, 1.0 normal, 1.15 large, 1.3 larger
    float textScale() const noexcept { return scale; }
    void setTextScale (float s) noexcept { scale = juce::jlimit (0.8f, 1.4f, s); }

    juce::Font sans (float size, bool medium = false) const;
    juce::Font mono (float size, bool medium = false) const;
    juce::Font control() const { return sans (13.0f); }
    juce::Font label() const { return sans (11.5f); }
    juce::Font value() const { return mono (12.5f); }

    juce::Colour familyColour (Family family) const;
    juce::Colour trackColour (const juce::ValueTree& track) const;

    // Sizes
    static constexpr int topBarHeight = 56;
    static constexpr int statusHeight = 26;
    static constexpr int gap = 8;
    static constexpr float paneRadius = 14.0f;
    static constexpr float controlRadius = 8.0f;
    static constexpr float regionRadius = 5.5f;

    static juce::String themeKey (ThemeName n) { return n == ThemeName::Ivory ? "ivory" : "graphite"; }
    static ThemeName themeFromKey (const juce::String& key) { return key == "ivory" ? ThemeName::Ivory : ThemeName::Graphite; }

private:
    Theme();
    ThemeName themeName = ThemeName::Graphite;
    Palette palette;
    float scale = 1.0f;
    juce::Typeface::Ptr sansRegular, sansMedium, monoRegular, monoMedium;
};

// Look and feel for JUCE's own pieces: menus, tooltips, scrollbars, text editors, dialogs.
class TakeLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TakeLookAndFeel();
    void refreshColours();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                            bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                            const juce::String& shortcutKeyText, const juce::Drawable* icon, const juce::Colour* textColour) override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                    int& idealWidth, int& idealHeight) override;
    int getPopupMenuBorderSize() override { return 6; }
    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                       int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getLabelFont (juce::Label&) override;
};
} // namespace take::ui
