#include "core/Pattern.h"
#include "core/Hash.h"
#include "core/Ids.h"

#include <cmath>

namespace take
{
PatternData::PatternData()
{
    for (auto& row : chance)
        row.fill (9);
    for (auto& row : ratchet)
        row.fill (1);
}

namespace
{
    int digitAt (const juce::String& text, int index, int fallback, int lo, int hi)
    {
        if (index >= text.length())
            return fallback;
        const auto c = text[index];
        if (c < '0' || c > '9')
            return fallback;
        return juce::jlimit (lo, hi, (int) (c - '0'));
    }

    juce::String digits (const std::array<std::uint8_t, kPatternSteps>& row)
    {
        juce::String s;
        for (auto v : row)
            s << juce::String::charToString ((juce::juce_wchar) ('0' + v));
        return s;
    }
} // namespace

PatternData patternFromTree (const juce::ValueTree& node)
{
    PatternData data;
    const juce::Identifier* rows[kPatternRows] = { &ids::s0, &ids::s1, &ids::s2 };
    const auto chance = node.getProperty (ids::chance).toString();
    const auto ratchets = node.getProperty (ids::ratchets).toString();

    for (int r = 0; r < kPatternRows; ++r)
    {
        const auto levels = node.getProperty (*rows[r]).toString();
        for (int s = 0; s < kPatternSteps; ++s)
        {
            data.level[(size_t) r][(size_t) s] = (std::uint8_t) digitAt (levels, s, 0, 0, 9);
            data.chance[(size_t) r][(size_t) s] = (std::uint8_t) digitAt (chance, r * kPatternSteps + s, 9, 0, 9);
            data.ratchet[(size_t) r][(size_t) s] = (std::uint8_t) digitAt (ratchets, r * kPatternSteps + s, 1, 1, 4);
        }
    }

    const double swing = (double) node.getProperty (ids::swing, 0.0);
    data.swing = std::isfinite (swing) ? juce::jlimit (0.0, 1.0, swing) : 0.0;
    return data;
}

void writePatternToTree (const PatternData& data, juce::ValueTree& node, juce::UndoManager* undo)
{
    node.setProperty (ids::s0, digits (data.level[0]), undo);
    node.setProperty (ids::s1, digits (data.level[1]), undo);
    node.setProperty (ids::s2, digits (data.level[2]), undo);
    node.setProperty (ids::swing, data.swing, undo);
    node.setProperty (ids::chance, digits (data.chance[0]) + digits (data.chance[1]) + digits (data.chance[2]), undo);
    node.setProperty (ids::ratchets, digits (data.ratchet[0]) + digits (data.ratchet[1]) + digits (data.ratchet[2]), undo);
}

int levelToVelocity (int level) noexcept
{
    return juce::jlimit (1, 127, (int) std::lround (juce::jlimit (0, 9, level) * 127.0 / 9.0));
}

void expandPatternBar (const PatternData& data, Tick barStart, int stepsPerBar, std::uint64_t seed,
                       std::vector<StepHit>& out)
{
    const int steps = juce::jlimit (0, kPatternSteps, stepsPerBar);
    const Tick swingTicks = (Tick) std::llround (data.swing * (double) kMaxSwingTicks);

    for (int s = 0; s < steps; ++s)
    {
        const Tick stepStart = barStart + (Tick) s * kTicksPerSixteenth + ((s % 2 == 1) ? swingTicks : 0);

        for (int r = 0; r < kPatternRows; ++r)
        {
            const int level = data.level[(size_t) r][(size_t) s];
            if (level == 0)
                continue;

            const int hits = data.ratchet[(size_t) r][(size_t) s];
            const double probability = (data.chance[(size_t) r][(size_t) s] + 1) / 10.0;

            for (int h = 0; h < hits; ++h)
            {
                if (probability < 1.0)
                {
                    const auto hash = hashMix (hashMix (hashMix (hashMix (seed, (std::uint64_t) s), (std::uint64_t) r), (std::uint64_t) h), 0x5eedu);
                    if (unitFromHash (hash) >= probability)
                        continue;
                }

                // Later hits of a ratchet are a little softer.
                const int velocity = juce::jmax (1, levelToVelocity (level) - h * 12);
                out.push_back ({ stepStart + (Tick) h * kTicksPerSixteenth / hits, r, velocity });
            }
        }
    }
}
} // namespace take
