#include "ai/Words.h"
#include "core/Hash.h"

#include <cmath>

namespace take::ai::words
{
namespace
{
    struct Instrument
    {
        const char* word;
        const char* also;       // other words for it, space-separated
        const char* factory;    // the factory sound it starts from
    };

    const Instrument instrumentTable[] = {
        { "piano", "keys keyboard", "Felt Keys" },
        { "rhodes", "epiano electric", "Tine Keys" },
        { "organ", "", "Tremolo Keys" },
        { "pad", "pads", "Warm Pad" },
        { "strings", "string violin cello orchestra", "String Pad" },
        { "brass", "horn horns trumpet", "Brass Stab" },
        { "bass", "bassline", "Round Bass" },
        { "sub", "subbass 808", "Sub Bass" },
        { "acid", "303 squelch", "Acid Bass" },
        { "wobble", "dubstep", "Wobble Bass" },
        { "lead", "melody solo", "Supersaw Lead" },
        { "pluck", "plucked harp", "Glass Pluck" },
        { "bell", "bells chime glock", "Glass Pluck" },
        { "choir", "voices vocal ahh", "String Pad" },
        { "flute", "whistle", "Glass Pluck" },
        { "kick", "bassdrum", "Round Kick" },
        { "rim", "snare clap", "Wood Rim" },
        { "hat", "hihat hi-hat cymbal", "Tight Hat" },
    };

    // Each group: words, and what one unit of it does (parameter, amount in that parameter's 0..1 range).
    struct Move
    {
        int param;
        float amount;
    };
    struct Group
    {
        const char* words;       // the first is its name; comparatives included ("darker")
        std::vector<Move> moves;
    };

    const std::vector<Group>& groups()
    {
        using namespace pp;
        static const std::vector<Group> list = {
            { "bright brighter shiny sparkly", { { cutoff, 0.25f }, { aTone, 0.25f }, { bTone, 0.25f } } },
            { "dark darker dull muffled", { { cutoff, -0.25f }, { aTone, -0.25f }, { bTone, -0.25f } } },
            { "warm warmer cozy", { { cutoff, -0.12f }, { aWave, 0.0f }, { resonance, -0.1f }, { blend, -0.1f } } },
            { "cold colder icy sterile", { { cutoff, 0.12f }, { aDetune, -0.15f }, { resonance, 0.1f } } },
            { "soft softer gentle mellow", { { velSens, -0.2f }, { aAttack, 0.12f }, { cutoff, -0.1f } } },
            { "punchy punchier hard harder", { { aAttack, -0.3f }, { aDecay, -0.1f }, { fEnvAmount, 0.2f } } },
            { "airy breathy", { { aNoise, 0.2f }, { bNoise, 0.2f }, { cutoff, 0.1f } } },
            { "thin thinner", { { aUnison, -0.3f }, { filterMode, 0.0f }, { cutoff, 0.1f } } },
            { "thick thicker fat fatter big bigger", { { aUnison, 0.35f }, { bUnison, 0.35f }, { aDetune, 0.15f } } },
            { "wide wider spacious", { { aSpread, 0.4f }, { bSpread, 0.4f }, { aUnison, 0.2f } } },
            { "narrow narrower mono", { { aSpread, -0.5f }, { bSpread, -0.5f } } },
            { "short shorter staccato tight", { { aDecay, -0.2f }, { aSustain, -0.4f }, { aRelease, -0.25f }, { bDecay, -0.2f }, { bSustain, -0.4f } } },
            { "long longer sustained", { { aSustain, 0.3f }, { aRelease, 0.25f }, { bRelease, 0.25f } } },
            { "plucky pluckier", { { aAttack, -0.3f }, { aDecay, -0.15f }, { aSustain, -0.5f }, { fEnvAmount, 0.25f } } },
            { "smooth smoother silky", { { resonance, -0.15f }, { aNoise, -0.2f }, { cutoff, -0.05f } } },
            { "gritty grittier harsh dirty distorted", { { resonance, 0.2f }, { aNoise, 0.1f }, { aWave, 0.0f }, { cutoff, 0.1f } } },
            { "clean cleaner pure", { { aNoise, -0.3f }, { bNoise, -0.3f }, { aDetune, -0.2f } } },
            { "wobbly wobblier wavy", { { lfoDepth, 0.4f }, { lfoTarget, 0.0f } } },
            { "vintage retro old", { { aDetune, 0.1f }, { cutoff, -0.1f }, { aNoise, 0.05f } } },
            { "modern clinical", { { cutoff, 0.1f }, { aDetune, -0.1f } } },
            { "metallic tinny", { { resonance, 0.3f }, { bTune, 0.2f } } },
            { "glassy crystal", { { aTone, 0.2f }, { bOctave, 0.15f }, { aAttack, -0.15f } } },
            { "hollow", { { filterMode, 0.0f }, { resonance, 0.15f }, { blend, 0.2f } } },
            { "round rounder", { { resonance, -0.1f }, { aTone, -0.1f } } },
            { "attack attacks snappy snappier", { { aAttack, -0.35f }, { bAttack, -0.35f }, { fAttack, -0.2f } } },
            { "slow slower swelling", { { aAttack, 0.35f }, { bAttack, 0.35f } } },
            { "lush lusher rich richer", { { aUnison, 0.25f }, { aSpread, 0.2f }, { aDetune, 0.1f }, { lfoDepth, 0.1f } } },
            { "buzzy buzzier nasal", { { resonance, 0.2f }, { aTone, 0.15f } } },
        };
        return list;
    }

    float toN (int p, float v)
    {
        const auto& info = paramInfo (p);
        if (info.logarithmic && info.minValue > 0.0f)
            return std::log (juce::jlimit (info.minValue, info.maxValue, v) / info.minValue) / std::log (info.maxValue / info.minValue);
        return (juce::jlimit (info.minValue, info.maxValue, v) - info.minValue) / (info.maxValue - info.minValue);
    }

    float fromN (int p, float n)
    {
        const auto& info = paramInfo (p);
        n = juce::jlimit (0.0f, 1.0f, n);
        const float v = info.logarithmic && info.minValue > 0.0f ? info.minValue * std::pow (info.maxValue / info.minValue, n)
                                                                 : info.minValue + n * (info.maxValue - info.minValue);
        return clampParam (p, v);
    }

    void applyGroup (Patch& patch, const Group& g, float strength)
    {
        for (const auto& m : g.moves)
            if (m.amount != 0.0f)
                patch[m.param] = fromN (m.param, toN (m.param, patch[m.param]) + m.amount * strength);
    }

    juce::StringArray tokens (const juce::String& prompt)
    {
        juce::StringArray t;
        t.addTokens (prompt.toLowerCase().replaceCharacters (",.;:!?()", "        "), " ", "");
        t.removeEmptyStrings();
        return t;
    }

    bool listContains (const char* list, const juce::String& word)
    {
        juce::StringArray w;
        w.addTokens (list, " ", "");
        return w.contains (word);
    }
} // namespace

juce::StringArray instruments()
{
    juce::StringArray list;
    for (const auto& i : instrumentTable)
        list.add (i.word);
    return list;
}

juce::StringArray adjectiveGroups()
{
    juce::StringArray list;
    for (const auto& g : groups())
        list.add (juce::String (g.words).upToFirstOccurrenceOf (" ", false, false));
    return list;
}

Result describe (const juce::String& prompt, const Patch& current, std::uint32_t seed)
{
    Result r;
    Patch base = current;
    const auto words = tokens (prompt);
    static const juce::StringArray fillers { "a", "an", "the", "sound", "sounding", "with", "and", "make", "it", "bit", "little",
                                             "please", "more", "less", "of", "like", "some", "kind", "sort", "synth", "that", "is" };

    // The instrument, if one is named.
    for (const auto& w : words)
        for (const auto& inst : instrumentTable)
            if (w == inst.word || listContains (inst.also, w))
            {
                base = *findFactorySound (inst.factory);
                r.understood.addIfNotAlreadyThere (inst.word);
            }

    // Adjectives, with "very", "slightly" and "not" (also "less x", which is "not x" gently).
    std::vector<std::pair<const Group*, float>> chosen;
    for (int i = 0; i < words.size(); ++i)
    {
        const auto& w = words[i];
        bool known = r.understood.contains (w) || fillers.contains (w) || w == "very" || w == "slightly" || w == "not" || w == "really" || w == "super";
        for (const auto& inst : instrumentTable)
            known = known || w == inst.word || listContains (inst.also, w);
        for (const auto& g : groups())
        {
            if (! listContains (g.words, w))
                continue;
            float strength = 1.0f;
            juce::String said = w;
            const auto prev = i > 0 ? words[i - 1] : juce::String();
            if (prev == "very" || prev == "really" || prev == "super") { strength = 2.0f; said = "very " + w; }
            if (prev == "slightly" || prev == "bit") { strength = 0.5f; said = "slightly " + w; }
            if (prev == "not" || prev == "less" || (i > 1 && words[i - 2] == "not")) { strength = -std::abs (strength); said = "not " + w; }
            chosen.push_back ({ &g, strength });
            r.understood.add (said);
            known = true;
        }
        if (! known)
            r.unknown.add (w);
    }

    if (r.understood.isEmpty())
    {
        r.idea1 = r.idea2 = current;
        r.message = "TAKE did not recognise any of these words. It knows instruments like " + instruments().joinIntoString (", ", 0, 6)
                  + " and words like " + adjectiveGroups().joinIntoString (", ", 0, 8) + ".";
        return r;
    }

    r.idea1 = base;
    for (const auto& [g, s] : chosen)
        applyGroup (r.idea1, *g, s);

    // Idea 2: the same words, a little further, with a small seeded variation.
    r.idea2 = base;
    for (const auto& [g, s] : chosen)
        applyGroup (r.idea2, *g, s * 1.5f);
    Rng32 rng (seed * 2654435761u + 7u);
    for (int p : { pp::cutoff, pp::aDetune, pp::blend, pp::aSpread })
        r.idea2[p] = fromN (p, toN (p, r.idea2[p]) + 0.08f * rng.bipolar());

    const auto name = r.understood.joinIntoString (" ");
    r.idea1.name = name.substring (0, 1).toUpperCase() + name.substring (1);
    r.idea2.name = r.idea1.name + " 2";
    r.changed = true;
    r.message = "Understood: " + r.understood.joinIntoString (", ") + "."
              + (r.unknown.isEmpty() ? juce::String() : " Not recognised: " + r.unknown.joinIntoString (", ") + ".");
    return r;
}
} // namespace take::ai::words
