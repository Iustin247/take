#include "ui/widgets/Widgets.h"

namespace take::ui
{
void drawFocusRing (juce::Graphics& g, juce::Rectangle<float> area, float radius)
{
    g.setColour (Theme::get().c().focus);
    g.drawRoundedRectangle (area.reduced (0.75f), radius, 1.5f);
}

// ---- IconButton --------------------------------------------------------------------------------------

IconButton::IconButton (const juce::String& name, Icon i, Style s)
    : juce::Button (name), icon (i), style (s)
{
    setWantsKeyboardFocus (true);
    setTitle (name);
}

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& c = Theme::get().c();
    const auto ink = topBar ? c.topBarInk : c.text;
    auto area = getLocalBounds().toFloat();
    const bool on = getToggleState();

    if (style == Style::Accent)
    {
        const float d = juce::jmin (area.getWidth(), area.getHeight());
        auto circle = juce::Rectangle<float> (d, d).withCentre (area.getCentre());
        g.setColour (down ? c.accent.darker (0.1f) : highlighted ? c.accent.brighter (0.08f) : c.accent);
        g.fillEllipse (circle);
        drawIcon (g, icon, circle.reduced (d * 0.2f), c.ink);
        if (hasKeyboardFocus (false))
        {
            g.setColour (c.focus);
            g.drawEllipse (circle.expanded (2.0f), 1.5f);
        }
        return;
    }

    const float radius = Theme::controlRadius;
    if (style == Style::Filled || highlighted || down)
    {
        auto fill = topBar ? ink.withAlpha (down ? 0.16f : highlighted ? 0.10f : 0.07f)
                           : (style == Style::Filled ? c.raised : c.text.withAlpha (0.06f));
        if (style == Style::Filled && (highlighted || down))
            fill = fill.brighter (down ? 0.12f : 0.06f);
        g.setColour (fill);
        g.fillRoundedRectangle (area, radius);
    }

    auto colour = on && onColour.has_value() ? *onColour : ink;
    if (! isEnabled())
        colour = colour.withAlpha (0.35f);
    const float side = juce::jmin (area.getWidth(), area.getHeight());
    drawIcon (g, icon, area.withSizeKeepingCentre (side * 0.78f, side * 0.78f), colour);

    if (hasKeyboardFocus (false))
        drawFocusRing (g, area, radius);
}

void IconButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && onRightClick)
    {
        onRightClick();
        return;
    }
    juce::Button::mouseDown (e);
}

void IconButton::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && onRightClick)
        return;
    juce::Button::mouseUp (e);
}

// ---- DropdownButton ----------------------------------------------------------------------------------

DropdownButton::DropdownButton (const juce::String& name)
    : juce::Button (name)
{
    setWantsKeyboardFocus (true);
    setTitle (name);
}

int DropdownButton::idealWidth() const
{
    const auto font = Theme::get().control();
    const auto full = label.isNotEmpty() ? label + ": " + value : value;
    return juce::GlyphArrangement::getStringWidthInt (font, full) + 40;
}

void DropdownButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& c = Theme::get().c();
    const auto ink = topBar ? c.topBarInk : c.text;
    const auto dim = topBar ? c.topBarDim : c.dim;
    auto area = getLocalBounds().toFloat();

    g.setColour (topBar ? ink.withAlpha (down ? 0.16f : highlighted ? 0.11f : 0.07f)
                        : (down ? c.raised.brighter (0.12f) : highlighted ? c.raised.brighter (0.06f) : c.raised));
    g.fillRoundedRectangle (area, Theme::controlRadius);

    // Narrow dropdowns (mixer strips) drop the chevron so the value fits.
    const bool narrow = compact;
    auto textArea = getLocalBounds().reduced (narrow ? 6 : 12, 0);
    if (! narrow)
    {
        auto chevron = textArea.removeFromRight (14).toFloat();
        drawIcon (g, Icon::ChevronDown, chevron.withSizeKeepingCentre (16.0f, 16.0f), dim, 1.6f);
    }

    const auto font = Theme::get().control();
    g.setFont (font);
    if (label.isNotEmpty())
    {
        const auto labelText = label + ": ";
        const int w = juce::GlyphArrangement::getStringWidthInt (font, labelText);
        g.setColour (dim);
        g.drawText (labelText, textArea.removeFromLeft (w), juce::Justification::centredLeft, false);
    }
    g.setColour (isEnabled() ? ink : ink.withAlpha (0.4f));
    g.drawFittedText (value, textArea, narrow ? juce::Justification::centred : juce::Justification::centredLeft, 1, 0.8f);

    if (hasKeyboardFocus (false))
        drawFocusRing (g, area, Theme::controlRadius);
}

void DropdownButton::clicked()
{
    if (! buildMenu)
        return;
    auto menu = buildMenu();
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()));
}

// ---- LetterToggle ------------------------------------------------------------------------------------

LetterToggle::LetterToggle (const juce::String& name, const juce::String& l, juce::Colour fill)
    : juce::Button (name), letter (l), onFill (fill)
{
    setClickingTogglesState (false);
    setWantsKeyboardFocus (true);
    setTitle (name);
}

void LetterToggle::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& c = Theme::get().c();
    auto area = getLocalBounds().toFloat();
    const bool on = getToggleState();

    auto fill = on ? onFill : c.text.withAlpha (0.07f);
    if (highlighted || down)
        fill = on ? fill.brighter (0.08f) : c.text.withAlpha (down ? 0.16f : 0.12f);
    if (! isEnabled())
        fill = c.text.withAlpha (0.035f);
    g.setColour (fill);
    g.fillRoundedRectangle (area, 6.0f);

    g.setColour (on ? c.ink : (isEnabled() ? c.dim : c.dim.withAlpha (0.35f)));
    g.setFont (Theme::get().sans (11.5f, true));
    g.drawText (letter, getLocalBounds(), juce::Justification::centred, false);

    if (hasKeyboardFocus (false))
        drawFocusRing (g, area, 6.0f);
}

// ---- SoftButton --------------------------------------------------------------------------------------

SoftButton::SoftButton (const juce::String& text, bool isAccent)
    : juce::Button (text), accent (isAccent)
{
    setWantsKeyboardFocus (true);
    setTitle (text);
}

int SoftButton::idealWidth() const
{
    return juce::GlyphArrangement::getStringWidthInt (Theme::get().control(), getButtonText()) + 32;
}

void SoftButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& c = Theme::get().c();
    auto area = getLocalBounds().toFloat();
    auto fill = accent ? c.accent : c.raised;
    if (down)
        fill = fill.brighter (0.12f);
    else if (highlighted)
        fill = fill.brighter (0.06f);
    g.setColour (isEnabled() ? fill : fill.withAlpha (0.4f));
    g.fillRoundedRectangle (area, Theme::controlRadius);
    g.setColour (accent ? c.ink : c.text);
    g.setFont (Theme::get().sans (13.0f, accent));
    g.drawText (getButtonText(), getLocalBounds().reduced (10, 0), juce::Justification::centred, true);
    if (hasKeyboardFocus (false))
        drawFocusRing (g, area, Theme::controlRadius);
}
} // namespace take::ui
