#pragma once

#include "core/Pattern.h"

// Patterns shared by several regions, the Drummer, and making a pattern unique (spec section 6).
namespace take
{
class Project;

namespace patterns
{
    // The pattern ids a region plays, one per bar of its content, cycling: "q1,q1,q1,q2".
    juce::StringArray patternIdsOf (const juce::ValueTree& clip);

    // The pattern a region plays at a content bar (0-based), or an invalid tree.
    juce::ValueTree patternAtBar (const juce::ValueTree& root, const juce::ValueTree& clip, int bar);

    // How many regions (arrangement and live grid) use this pattern.
    int usersOf (const juce::ValueTree& root, const juce::String& patternId);

    // Copies the pattern to a new PATTERN that only this region uses: for all its bars (bar < 0),
    // or for one content bar. Returns the new pattern, or an invalid tree when the region is locked.
    juce::ValueTree makeUnique (Project& project, juce::ValueTree clip, int bar = -1);

    // A new pattern node in the project.
    juce::ValueTree addPattern (Project& project, const juce::String& name, const PatternData& data);

    void write (Project& project, juce::ValueTree pattern, const PatternData& data);

    // The Drummer's grooves (rule-based): "pop", "rock", "hip-hop", "house", "funk", "half-time".
    juce::StringArray grooveStyles();
    PatternData groove (const juce::String& style, bool fill);
} // namespace patterns
} // namespace take
