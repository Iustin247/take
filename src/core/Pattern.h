#pragma once

#include "core/MusicalTime.h"

#include <array>
#include <cstdint>
#include <vector>

// Step patterns for the drum machine (spec section 6): three rows by sixteen steps.
//
// PATTERN {s0 s1 s2 swing chance ratchets}
//   s0, s1, s2  16 characters each, '0' (off) to '9' (loudest)
//   swing       0..1: how late the off-beat 16ths come (1 = a triplet feel, 80 ticks)
//   chance      48 characters (row 0, then 1, then 2), '0' = 10% ... '9' = always
//   ratchets    48 characters, '1' to '4' hits in the step
namespace take
{
inline constexpr int kPatternRows = 3;
inline constexpr int kPatternSteps = 16;
inline constexpr Tick kMaxSwingTicks = 80;

struct PatternData
{
    std::array<std::array<std::uint8_t, kPatternSteps>, kPatternRows> level {};    // 0..9
    std::array<std::array<std::uint8_t, kPatternSteps>, kPatternRows> chance {};   // 0..9 (9 = always)
    std::array<std::array<std::uint8_t, kPatternSteps>, kPatternRows> ratchet {};  // 1..4
    double swing = 0.0;

    PatternData();
};

struct StepHit
{
    Tick t;          // song position
    int row;
    int velocity;    // 1..127
};

PatternData patternFromTree (const juce::ValueTree& patternNode);
void writePatternToTree (const PatternData& data, juce::ValueTree& patternNode, juce::UndoManager* undo);

// Velocity of a step level 1..9.
int levelToVelocity (int level) noexcept;

// Appends the hits of one bar starting at barStart. stepsPerBar limits the bar for short meters.
// Chance steps are decided by a hash of (seed, step, row, ratchet), so the same bar always plays
// the same way.
void expandPatternBar (const PatternData& data, Tick barStart, int stepsPerBar, std::uint64_t seed,
                       std::vector<StepHit>& out);
} // namespace take
