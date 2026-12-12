#pragma once

#include "core/MusicalTime.h"

#include <juce_data_structures/juce_data_structures.h>
#include <vector>

// Comping (spec section 6): a region's takes stacked under the comp; swiping across a take uses that
// part of it. CLIP > COMP > SEG {take start end}, in content ticks (the same time as NOTE.t and the
// region's offset). A comp covers the region's whole window, without gaps or overlaps.
namespace take
{
class Project;

namespace comp
{
    struct Segment
    {
        juce::String take;
        Tick start = 0, end = 0;
    };

    // The comp of a region, sorted; empty if the region has no comp (then the active take plays).
    std::vector<Segment> segments (const juce::ValueTree& clip);

    // Uses take for content ticks [a, b). Makes a comp first (from the active take) if needed;
    // joins neighbours that use the same take. Recorded for undo. Returns false if locked.
    bool useTake (Project& project, juce::ValueTree clip, const juce::String& takeId, Tick a, Tick b);

    // Removes the comp and makes one take play everywhere.
    bool useWholeTake (Project& project, juce::ValueTree clip, const juce::String& takeId);

    // Join length: neighbouring comp parts crossfade over 8 ms.
    inline constexpr double joinSeconds = 0.008;
} // namespace comp
} // namespace take
