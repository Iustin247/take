#pragma once

#include "core/Patch.h"

// Describing a sound with the built-in rules (spec section 10): 18 instruments, 28 groups of adjectives,
// "very" and "slightly", and refusals ("not bright"). It is labelled "not AI".
namespace take::ai::words
{
struct Result
{
    Patch idea1, idea2;
    juce::StringArray understood;    // "warm", "very bright", "not plucky", "pad"
    juce::StringArray unknown;       // words it did not recognise
    juce::String message;            // what it did, or that it recognised nothing
    bool changed = false;            // false: nothing recognised, the ideas are the sound you started from
};

juce::StringArray instruments();     // the 18
juce::StringArray adjectiveGroups(); // the 28, by their first word

// A new sound from words ("a warm, very bright pad"). With an instrument word, that instrument is the start;
// otherwise `current`. Comparatives ("darker", "more attack") change `current`.
Result describe (const juce::String& prompt, const Patch& current, std::uint32_t seed = 1);
} // namespace take::ai::words
