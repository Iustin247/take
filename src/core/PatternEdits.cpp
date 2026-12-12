#include "core/PatternEdits.h"
#include "core/Doc.h"
#include "core/Ids.h"
#include "core/Project.h"

namespace take::patterns
{
juce::StringArray patternIdsOf (const juce::ValueTree& clip)
{
    juce::StringArray list;
    list.addTokens (clip.getProperty (ids::pattern).toString(), ",", {});
    list.trim();
    list.removeEmptyStrings();
    return list;
}

juce::ValueTree patternAtBar (const juce::ValueTree& root, const juce::ValueTree& clip, int bar)
{
    const auto list = patternIdsOf (clip);
    if (list.isEmpty())
        return {};
    const auto node = doc::findById (root, list[juce::jmax (0, bar) % list.size()]);
    return node.hasType (ids::PATTERN) ? node : juce::ValueTree();
}

int usersOf (const juce::ValueTree& root, const juce::String& patternId)
{
    int users = 0;
    doc::forEach (root, ids::CLIP, [&] (const juce::ValueTree& clip)
    {
        if (patternIdsOf (clip).contains (patternId))
            ++users;
    });
    return users;
}

juce::ValueTree addPattern (Project& project, const juce::String& name, const PatternData& data)
{
    juce::ValueTree node (ids::PATTERN);
    node.setProperty (ids::id, project.newId ('q'), nullptr);
    node.setProperty (ids::name, name, nullptr);
    writePatternToTree (data, node, nullptr);
    doc::container (project.state(), ids::PATTERNS).appendChild (node, project.um());
    return node;
}

void write (Project& project, juce::ValueTree pattern, const PatternData& data)
{
    writePatternToTree (data, pattern, project.um());
}

juce::ValueTree makeUnique (Project& project, juce::ValueTree clip, int bar)
{
    if (doc::isRegionLocked (clip))
        return {};
    auto list = patternIdsOf (clip);
    if (list.isEmpty())
        return {};

    const auto source = patternAtBar (project.state(), clip, juce::jmax (0, bar));
    const auto data = source.isValid() ? patternFromTree (source) : PatternData();
    const auto baseName = source.isValid() ? source.getProperty (ids::name).toString() : juce::String ("Pattern");
    auto copy = addPattern (project, baseName + " (" + clip.getProperty (ids::name).toString() + ")", data);
    const auto copyId = copy.getProperty (ids::id).toString();

    if (bar < 0)
    {
        // Every bar that used the source now uses the copy; other bars keep theirs.
        for (auto& id : list)
            if (source.isValid() && id == source.getProperty (ids::id).toString())
                id = copyId;
    }
    else
    {
        // Spell the list out bar by bar, then change one bar.
        const Tick barTicks = project.tempo().ticksPerBar();
        const Tick contentEnd = doc::getTick (clip, ids::offset) + doc::getTick (clip, ids::length);
        const int bars = (int) juce::jmax<Tick> (1, (contentEnd + barTicks - 1) / barTicks);
        juce::StringArray full;
        for (int b = 0; b < juce::jmax (bars, bar + 1); ++b)
            full.add (list[b % list.size()]);
        full.set (bar, copyId);
        list = full;
    }

    clip.setProperty (ids::pattern, list.joinIntoString (","), project.um());
    return copy;
}

juce::StringArray grooveStyles()
{
    return { "pop", "rock", "hip-hop", "house", "funk", "half-time" };
}

PatternData groove (const juce::String& style, bool fill)
{
    struct Groove
    {
        const char* s0;
        const char* s1;
        const char* s2;
        double swing;
        const char* hatChance;   // 16 chance digits for the hat row
    };

    Groove g { "9000000090000000", "0000900000009000", "6060606060606060", 0.0, "9999999999999999" };
    if (style == "rock")
        g = { "9000009090000000", "0000900000009000", "7070707070707070", 0.0, "9999999999999999" };
    else if (style == "hip-hop")
        g = { "9000000900900000", "0000900000009000", "6060606060606065", 0.45, "9999999999999969" };
    else if (style == "house")
        g = { "9000900090009000", "0000900000009000", "0060006000600060", 0.1, "9999999999999999" };
    else if (style == "funk")
        g = { "9000000090100100", "0000930000309030", "6565656565656565", 0.15, "9696969696969696" };
    else if (style == "half-time")
        g = { "9000000000000000", "0000000090000000", "6060606060606060", 0.0, "9999999999999999" };

    PatternData d;
    const char* rows[3] = { g.s0, g.s1, g.s2 };
    for (int r = 0; r < kPatternRows; ++r)
        for (int s = 0; s < kPatternSteps; ++s)
            d.level[(size_t) r][(size_t) s] = (std::uint8_t) (rows[r][s] - '0');
    for (int s = 0; s < kPatternSteps; ++s)
        d.chance[2][(size_t) s] = (std::uint8_t) (g.hatChance[s] - '0');
    d.swing = g.swing;

    if (fill)
    {
        // A fill on the last beat: rim hits with ratchets.
        for (int s = 12; s < 16; ++s)
        {
            d.level[1][(size_t) s] = (std::uint8_t) (5 + (s - 12));
            d.ratchet[1][(size_t) s] = (std::uint8_t) (s >= 14 ? 2 : 1);
        }
        d.level[0][14] = 7;
    }
    return d;
}
} // namespace take::patterns
