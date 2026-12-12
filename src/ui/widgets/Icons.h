#pragma once

#include <juce_graphics/juce_graphics.h>

// TAKE's own icons, drawn as simple paths on a 24 x 24 grid.
namespace take::ui
{
enum class Icon
{
    Play, Stop, Return, Record, Cycle, Metronome, Undo, Redo, Search, Menu, ChevronDown,
    Lock, Pointer, Scissors, Pencil, Plus, Collapsed, Expanded, Speaker, Close
};

// The icon's outline (to stroke) and its solid parts (to fill), on a 24 x 24 grid.
struct IconShape
{
    juce::Path stroke;
    juce::Path fill;
};

IconShape iconShape (Icon icon);

// Draws an icon centred in `area` with the given colour.
void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour, float strokeWidth = 1.7f);
} // namespace take::ui
