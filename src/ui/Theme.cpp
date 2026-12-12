#include "ui/Theme.h"

#include "TakeResources.h"

namespace take::ui
{
namespace
{
    juce::Colour hex (std::uint32_t rgb) { return juce::Colour (0xff000000u | rgb); }

    Palette graphite()
    {
        Palette p;
        p.canvas = hex (0x121316);
        p.arrangement = hex (0x1B1C20);
        p.panel = hex (0x24262B);
        p.raised = hex (0x343740);
        p.well = hex (0x16171A);
        p.text = hex (0xF1F1F4);
        p.dim = hex (0xA0A4AF);
        p.topBar = hex (0x24262B);
        p.topBarInk = p.text;
        p.topBarDim = p.dim;
        p.accent = hex (0xFFB57D);
        p.record = hex (0xF0604F);
        p.ink = hex (0x17181B);
        p.grid = p.text.withAlpha (0.05f);
        p.gridStrong = p.text.withAlpha (0.11f);
        p.selection = p.text.withAlpha (0.85f);
        p.focus = p.accent.withAlpha (0.8f);
        return p;
    }

    Palette ivory()
    {
        Palette p;
        p.canvas = hex (0x15140F);
        p.arrangement = hex (0x1F1E1A);
        p.panel = hex (0x2B2A25);
        p.raised = hex (0x3B3932);
        p.well = hex (0x1A1915);
        p.text = hex (0xF3EFE4);
        p.dim = hex (0xAFA998);
        p.topBar = hex (0xEFE8D6);
        p.topBarInk = hex (0x1E1C16);
        p.topBarDim = hex (0x1E1C16).withAlpha (0.62f);
        p.accent = hex (0xF2985B);
        p.record = hex (0xF0604F);
        p.ink = hex (0x1E1C16);
        p.grid = p.text.withAlpha (0.05f);
        p.gridStrong = p.text.withAlpha (0.11f);
        p.selection = p.text.withAlpha (0.85f);
        p.focus = p.accent.withAlpha (0.8f);
        return p;
    }

    juce::Typeface::Ptr load (const char* data, int size)
    {
        return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
    }
} // namespace

Theme& Theme::get()
{
    static Theme theme;
    return theme;
}

Theme::Theme()
    : palette (graphite())
{
    sansRegular = load (TakeRes::IBMPlexSansRegular_ttf, TakeRes::IBMPlexSansRegular_ttfSize);
    sansMedium = load (TakeRes::IBMPlexSansMedium_ttf, TakeRes::IBMPlexSansMedium_ttfSize);
    monoRegular = load (TakeRes::IBMPlexMonoRegular_ttf, TakeRes::IBMPlexMonoRegular_ttfSize);
    monoMedium = load (TakeRes::IBMPlexMonoMedium_ttf, TakeRes::IBMPlexMonoMedium_ttfSize);
}

void Theme::setName (ThemeName n)
{
    themeName = n;
    palette = n == ThemeName::Ivory ? ivory() : graphite();
}

juce::Font Theme::sans (float size, bool medium) const
{
    return juce::Font (juce::FontOptions (medium ? sansMedium : sansRegular).withPointHeight (size * scale));
}

juce::Font Theme::mono (float size, bool medium) const
{
    return juce::Font (juce::FontOptions (medium ? monoMedium : monoRegular).withPointHeight (size * scale));
}

juce::Colour Theme::familyColour (Family family) const
{
    return hex (take::familyColour (family));
}

juce::Colour Theme::trackColour (const juce::ValueTree& track) const
{
    const auto fallback = take::familyColour (doc::familyOf (track));
    return hex (colourFromHex (track.getProperty (ids::colour).toString(), fallback));
}

// ---- TakeLookAndFeel --------------------------------------------------------------------------------

TakeLookAndFeel::TakeLookAndFeel()
{
    refreshColours();
}

void TakeLookAndFeel::refreshColours()
{
    const auto& c = Theme::get().c();
    setColour (juce::PopupMenu::backgroundColourId, c.raised);
    setColour (juce::PopupMenu::textColourId, c.text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, c.accent.withAlpha (0.22f));
    setColour (juce::PopupMenu::highlightedTextColourId, c.text);
    setColour (juce::TooltipWindow::backgroundColourId, c.raised);
    setColour (juce::TooltipWindow::textColourId, c.text);
    setColour (juce::TextEditor::backgroundColourId, c.well);
    setColour (juce::TextEditor::textColourId, c.text);
    setColour (juce::TextEditor::highlightColourId, c.accent.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, c.text);
    setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::focusedOutlineColourId, c.focus);
    setColour (juce::CaretComponent::caretColourId, c.accent);
    setColour (juce::Label::textColourId, c.text);
    setColour (juce::TextButton::buttonColourId, c.raised);
    setColour (juce::TextButton::buttonOnColourId, c.accent);
    setColour (juce::TextButton::textColourOffId, c.text);
    setColour (juce::TextButton::textColourOnId, c.ink);
    setColour (juce::ComboBox::backgroundColourId, c.raised);
    setColour (juce::ComboBox::textColourId, c.text);
    setColour (juce::ComboBox::arrowColourId, c.dim);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ListBox::backgroundColourId, c.panel);
    setColour (juce::ResizableWindow::backgroundColourId, c.panel);
    setColour (juce::DocumentWindow::textColourId, c.text);
    setColour (juce::ScrollBar::thumbColourId, c.text.withAlpha (0.25f));
    setColour (juce::ToggleButton::textColourId, c.text);
    setColour (juce::ToggleButton::tickColourId, c.accent);
    setColour (juce::ToggleButton::tickDisabledColourId, c.dim);
    setColour (juce::Slider::thumbColourId, c.accent);
    setColour (juce::Slider::trackColourId, c.raised);
    setColour (juce::Slider::backgroundColourId, c.well);
    setColour (juce::AlertWindow::backgroundColourId, c.panel);
    setColour (juce::AlertWindow::textColourId, c.text);
    setColour (juce::AlertWindow::outlineColourId, juce::Colours::transparentBlack);

    auto scheme = getDarkColourScheme();
    scheme.setUIColour (ColourScheme::windowBackground, c.panel);
    scheme.setUIColour (ColourScheme::widgetBackground, c.raised);
    scheme.setUIColour (ColourScheme::menuBackground, c.raised);
    scheme.setUIColour (ColourScheme::outline, c.raised);
    scheme.setUIColour (ColourScheme::defaultText, c.text);
    scheme.setUIColour (ColourScheme::defaultFill, c.accent);
    scheme.setUIColour (ColourScheme::highlightedText, c.ink);
    scheme.setUIColour (ColourScheme::highlightedFill, c.accent);
    scheme.setUIColour (ColourScheme::menuText, c.text);
    setColourScheme (scheme);
}

juce::Typeface::Ptr TakeLookAndFeel::getTypefaceForFont (const juce::Font& font)
{
    // Everything that asks for a default font gets Plex Sans.
    if (font.getTypefaceName() == juce::Font::getDefaultSansSerifFontName() || font.getTypefaceName().isEmpty())
        return Theme::get().sans (13.0f, font.isBold()).getTypefacePtr();
    return LookAndFeel_V4::getTypefaceForFont (font);
}

juce::Font TakeLookAndFeel::getPopupMenuFont() { return Theme::get().control(); }

void TakeLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (Theme::get().c().raised);
    juce::ignoreUnused (width, height);
}

void TakeLookAndFeel::getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                                 int& idealWidth, int& idealHeight)
{
    if (isSeparator)
    {
        idealWidth = 50;
        idealHeight = 9;
        return;
    }
    juce::ignoreUnused (standardMenuItemHeight);
    const auto font = getPopupMenuFont();
    idealHeight = juce::roundToInt (font.getHeight() * 1.9f);
    idealWidth = juce::GlyphArrangement::getStringWidthInt (font, text) + idealHeight * 2 + 60;
}

void TakeLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                         bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                                         const juce::String& shortcutKeyText, const juce::Drawable* icon, const juce::Colour* textColour)
{
    juce::ignoreUnused (icon);
    const auto& c = Theme::get().c();
    if (isSeparator)
    {
        g.setColour (c.text.withAlpha (0.08f));
        g.fillRect (area.reduced (10, 0).withSizeKeepingCentre (area.getWidth() - 20, 1));
        return;
    }

    auto r = area.reduced (4, 1);
    if (isHighlighted && isActive)
    {
        g.setColour (c.text.withAlpha (0.09f));
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
    }

    const auto colour = textColour != nullptr ? *textColour : c.text;
    g.setColour (isActive ? colour : colour.withAlpha (0.38f));
    g.setFont (getPopupMenuFont());

    auto tickArea = r.removeFromLeft (r.getHeight());
    if (isTicked)
    {
        const auto centre = tickArea.toFloat().getCentre();
        g.setColour (c.accent);
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (centre));
        g.setColour (isActive ? colour : colour.withAlpha (0.38f));
    }

    if (hasSubMenu)
    {
        auto arrow = r.removeFromRight (r.getHeight()).toFloat().reduced (r.getHeight() * 0.36f);
        juce::Path p;
        p.startNewSubPath (arrow.getX(), arrow.getY());
        p.lineTo (arrow.getRight(), arrow.getCentreY());
        p.lineTo (arrow.getX(), arrow.getBottom());
        g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.drawFittedText (text, r.reduced (2, 0), juce::Justification::centredLeft, 1);
    if (shortcutKeyText.isNotEmpty())
    {
        g.setColour (c.dim.withAlpha (isActive ? 1.0f : 0.5f));
        g.setFont (Theme::get().mono (11.5f));
        g.drawText (shortcutKeyText, r.reduced (8, 0), juce::Justification::centredRight);
    }
}

juce::Rectangle<int> TakeLookAndFeel::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea)
{
    const auto font = Theme::get().label();
    const int w = juce::jmin (360, juce::GlyphArrangement::getStringWidthInt (font, tipText) + 20);
    const int h = juce::roundToInt (font.getHeight()) + 12;
    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 16,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 18, w, h)
        .constrainedWithin (parentArea);
}

void TakeLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto& c = Theme::get().c();
    g.setColour (c.raised);
    g.fillRoundedRectangle (0.0f, 0.0f, (float) width, (float) height, 6.0f);
    g.setColour (c.text);
    g.setFont (Theme::get().label());
    g.drawFittedText (text, 10, 0, width - 20, height, juce::Justification::centredLeft, 2);
}

void TakeLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height, bool isVertical,
                                     int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown)
{
    juce::Rectangle<float> thumb = isVertical
        ? juce::Rectangle<float> ((float) x, (float) thumbStartPosition, (float) width, (float) thumbSize)
        : juce::Rectangle<float> ((float) thumbStartPosition, (float) y, (float) thumbSize, (float) height);
    thumb = thumb.reduced (isVertical ? 3.0f : 2.0f, isVertical ? 2.0f : 3.0f);
    g.setColour (Theme::get().c().text.withAlpha (isMouseDown ? 0.4f : isMouseOver ? 0.3f : 0.18f));
    g.fillRoundedRectangle (thumb, juce::jmin (thumb.getWidth(), thumb.getHeight()) * 0.5f);
}

void TakeLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    g.setColour (Theme::get().c().well);
    g.fillRoundedRectangle (0.0f, 0.0f, (float) width, (float) height, Theme::controlRadius);
}

void TakeLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    if (editor.hasKeyboardFocus (true) && ! editor.isReadOnly())
    {
        g.setColour (Theme::get().c().focus);
        g.drawRoundedRectangle (0.75f, 0.75f, (float) width - 1.5f, (float) height - 1.5f, Theme::controlRadius, 1.5f);
    }
}

void TakeLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                            bool highlighted, bool down)
{
    auto colour = backgroundColour;
    if (down)
        colour = colour.brighter (0.12f);
    else if (highlighted)
        colour = colour.brighter (0.06f);
    g.setColour (colour);
    g.fillRoundedRectangle (button.getLocalBounds().toFloat(), Theme::controlRadius);
    if (button.hasKeyboardFocus (false))
    {
        g.setColour (Theme::get().c().focus);
        g.drawRoundedRectangle (button.getLocalBounds().toFloat().reduced (0.75f), Theme::controlRadius, 1.5f);
    }
}

juce::Font TakeLookAndFeel::getTextButtonFont (juce::TextButton&, int) { return Theme::get().control(); }

void TakeLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto& c = Theme::get().c();
    g.setColour (c.raised);
    g.fillRoundedRectangle (0.0f, 0.0f, (float) width, (float) height, Theme::controlRadius);
    juce::Path arrow;
    const float cx = (float) width - 14.0f, cy = (float) height * 0.5f;
    arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
    arrow.lineTo (cx, cy + 2.0f);
    arrow.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (c.dim);
    g.strokePath (arrow, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (box.hasKeyboardFocus (true))
    {
        g.setColour (c.focus);
        g.drawRoundedRectangle (0.75f, 0.75f, (float) width - 1.5f, (float) height - 1.5f, Theme::controlRadius, 1.5f);
    }
}

juce::Font TakeLookAndFeel::getComboBoxFont (juce::ComboBox&) { return Theme::get().control(); }
juce::Font TakeLookAndFeel::getLabelFont (juce::Label&) { return Theme::get().control(); }
} // namespace take::ui
