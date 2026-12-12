#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "EngineTestUtil.h"
#include "core/Pattern.h"
#include "engine/Synth.h"

#include <set>

using namespace take;

// ---- Sound parameters -------------------------------------------------------------------------------

TEST_CASE ("The 15 factory sounds are there, in order", "[sounds]")
{
    const char* names[] = { "Felt Keys", "Tine Keys", "Round Bass", "Glass Pluck", "Warm Pad", "Supersaw Lead",
                            "Acid Bass", "Wobble Bass", "Sub Bass", "Tremolo Keys", "Brass Stab", "String Pad",
                            "Round Kick", "Wood Rim", "Tight Hat" };
    const auto& sounds = factorySounds();
    REQUIRE (sounds.size() == 15);
    for (size_t i = 0; i < sounds.size(); ++i)
    {
        CHECK (sounds[i].name == names[i]);
        for (int p = 0; p < pp::count; ++p)
            CHECK (sounds[i][p] == clampParam (p, sounds[i][p]));
    }
    CHECK (findFactorySound ("warm pad") != nullptr);
    CHECK (findFactorySound ("Nope") == nullptr);
}

TEST_CASE ("Every sound parameter has a unique key and a default inside its range", "[sounds]")
{
    std::set<std::string> keys;
    for (int i = 0; i < pp::count; ++i)
    {
        const auto& info = paramInfo (i);
        CHECK (keys.insert (info.key).second);
        CHECK (info.minValue <= info.defaultValue);
        CHECK (info.defaultValue <= info.maxValue);
        CHECK (paramIndexForKey (info.key) == i);
    }
    CHECK (pp::layerParam (1, pp::aTone) == pp::bTone);
    CHECK (pp::layerParam (1, pp::aSpread) == pp::bSpread);
    CHECK (paramIndexForKey ("nonsense") == -1);
}

TEST_CASE ("Reading a sound never trusts the file", "[sounds]")
{
    juce::ValueTree node (ids::PATCH);
    node.setProperty (ids::name, "Strange", nullptr);
    node.setProperty ("aUnison", 99, nullptr);
    node.setProperty ("cutoff", -5.0, nullptr);
    node.setProperty ("aOctave", 1.7, nullptr);
    node.setProperty ("gainDb", "loud", nullptr);
    node.setProperty ("aAttack", std::numeric_limits<double>::infinity(), nullptr);

    const auto patch = patchFromTree (node);
    CHECK (patch[pp::aUnison] == 7.0f);
    CHECK (patch[pp::cutoff] == 20.0f);
    CHECK (patch[pp::aOctave] == 2.0f);
    CHECK (patch[pp::gainDb] == paramInfo (pp::gainDb).defaultValue);
    CHECK (patch[pp::aAttack] == paramInfo (pp::aAttack).defaultValue);
}

TEST_CASE ("A sound survives a trip through the document", "[sounds]")
{
    const auto& original = *findFactorySound ("Acid Bass");
    const auto node = patchToTree (original, "p1");
    const auto back = patchFromTree (node);
    CHECK (back.name == "Acid Bass");
    for (int i = 0; i < pp::count; ++i)
        CHECK (back[i] == original[i]);
    CHECK (node.getProperty ("aAttack").toString() == "0.002");   // tidy decimals in files

    // A PATCH with only a name is filled in from the factory sound.
    juce::ValueTree bare (ids::PATCH);
    bare.setProperty (ids::name, "Tight Hat", nullptr);
    CHECK (normalisePatchNode (bare) == pp::count);
    CHECK (patchFromTree (bare).p == findFactorySound ("Tight Hat")->p);
    CHECK (normalisePatchNode (bare) == 0);
}

// ---- Patterns ---------------------------------------------------------------------------------------

TEST_CASE ("Patterns: levels, swing, chance and ratchets", "[pattern]")
{
    juce::ValueTree node (ids::PATTERN);
    node.setProperty (ids::s0, "9000000090000000", nullptr);
    node.setProperty (ids::s1, "0000900000009000", nullptr);
    node.setProperty (ids::s2, "5555555555555555", nullptr);
    node.setProperty (ids::swing, 0.5, nullptr);
    node.setProperty (ids::ratchets, juce::String::repeatedString ("1", 32) + "3" + juce::String::repeatedString ("1", 15), nullptr);
    node.setProperty (ids::chance, juce::String::repeatedString ("9", 40) + juce::String::repeatedString ("4", 8), nullptr);   // hats 8-15: 50%

    const auto data = patternFromTree (node);
    CHECK (data.level[0][0] == 9);
    CHECK (data.level[1][4] == 9);
    CHECK (data.ratchet[2][0] == 3);
    CHECK (data.swing == 0.5);

    std::vector<StepHit> hits;
    expandPatternBar (data, 3840, 16, 42, hits);

    auto hitsOf = [&] (int row)
    {
        std::vector<StepHit> r;
        for (const auto& h : hits)
            if (h.row == row)
                r.push_back (h);
        return r;
    };

    const auto kicks = hitsOf (0);
    REQUIRE (kicks.size() == 2);
    CHECK (kicks[0].t == 3840);
    CHECK (kicks[1].t == 3840 + 8 * 240);
    CHECK (kicks[0].velocity == 127);

    // Hat step 0 has three ratchet hits inside one 16th; the off-beat 16th is swung by 40 ticks.
    const auto hats = hitsOf (2);
    CHECK (hats[0].t == 3840);
    CHECK (hats[1].t == 3840 + 80);
    CHECK (hats[2].t == 3840 + 160);
    CHECK (hats[3].t == 3840 + 240 + 40);
    CHECK (hats[3].velocity == levelToVelocity (5));

    // Chance steps (50%) play about half the time over many bars, and the same way for the same bar.
    int chanceHits = 0;
    for (std::uint64_t seed = 0; seed < 400; ++seed)
    {
        std::vector<StepHit> bar;
        expandPatternBar (data, 0, 16, seed, bar);
        for (const auto& h : bar)
            if (h.row == 2 && h.t >= 8 * 240)
                ++chanceHits;
    }
    CHECK (chanceHits > 400 * 8 * 0.4);
    CHECK (chanceHits < 400 * 8 * 0.6);

    std::vector<StepHit> again;
    expandPatternBar (data, 3840, 16, 42, again);
    REQUIRE (again.size() == hits.size());
    for (size_t i = 0; i < hits.size(); ++i)
        CHECK (again[i].t == hits[i].t);

    // A 3/4 bar has 12 steps.
    std::vector<StepHit> short_;
    expandPatternBar (data, 0, 12, 42, short_);
    for (const auto& h : short_)
        CHECK (h.t < 12 * 240 + kMaxSwingTicks);

    // Writing it back gives the same strings.
    juce::ValueTree copy (ids::PATTERN);
    writePatternToTree (data, copy, nullptr);
    CHECK (copy.getProperty (ids::s1) == node.getProperty (ids::s1));
    CHECK (copy.getProperty (ids::ratchets) == node.getProperty (ids::ratchets));
}

// ---- The voice --------------------------------------------------------------------------------------

namespace
{
juce::AudioBuffer<float> playVoice (const PatchParams& params, float pitch, double holdSeconds, double totalSeconds)
{
    constexpr double sr = 48000.0;
    juce::AudioBuffer<float> out (2, (int) (totalSeconds * sr));
    out.clear();
    Voice voice;
    Voice::Start s;
    s.params = &params;
    s.pitch = pitch;
    s.velocity = 1.0f;
    s.uid = 99;
    voice.start (s, sr);

    const int hold = (int) (holdSeconds * sr);
    for (int i = 0; i < out.getNumSamples(); i += 256)
    {
        if (i >= hold && ! voice.isReleased())
            voice.release();
        const int n = juce::jmin (256, out.getNumSamples() - i);
        voice.render (out.getWritePointer (0) + i, out.getWritePointer (1) + i, n);
    }
    return out;
}

// Energy of the sample-to-sample differences against total energy: high for bright sound.
double brightness (const juce::AudioBuffer<float>& audio, int from, int to)
{
    double diff = 0.0, total = 0.0;
    const float* d = audio.getReadPointer (0);
    for (int i = from + 1; i < to; ++i)
    {
        diff += (double) (d[i] - d[i - 1]) * (d[i] - d[i - 1]);
        total += (double) d[i] * d[i];
    }
    return total > 0.0 ? diff / total : 0.0;
}

PatchParams noisePatch()
{
    auto p = defaultPatchParams();
    p[pp::aWave] = (float) Wave::Noise;
    p[pp::aTone] = 1.0f;
    p[pp::aAttack] = 0.001f;
    p[pp::aSustain] = 1.0f;
    p[pp::aRelease] = 0.1f;
    p[pp::gainDb] = 0.0f;
    return p;
}
} // namespace

TEST_CASE ("Envelopes: attack rises over its time, release falls to silence", "[synth]")
{
    auto p = noisePatch();
    p[pp::aAttack] = 0.2f;
    p[pp::aRelease] = 0.3f;
    const auto out = playVoice (p, 60.0f, 0.5, 1.5);

    const double early = test::rms (out, 0, 0, 2400);           // first 50 ms
    const double full = test::rms (out, 0, 14400, 19200);       // 0.3 to 0.4 s
    CHECK (early < full * 0.3);
    CHECK (full > 0.05);

    const double afterRelease = test::rms (out, 0, 48000, 52800);   // 0.5 s after the note-off
    CHECK (afterRelease < full * 0.001);
}

TEST_CASE ("The filter shapes noise: low-pass darkens, high-pass thins", "[synth]")
{
    auto open = noisePatch();
    auto low = noisePatch();
    low[pp::cutoff] = 400.0f;
    auto high = noisePatch();
    high[pp::filterMode] = (float) FilterMode::HighPass;
    high[pp::cutoff] = 6000.0f;

    const auto a = playVoice (open, 60.0f, 1.0, 0.5);
    const auto b = playVoice (low, 60.0f, 1.0, 0.5);
    const auto c = playVoice (high, 60.0f, 1.0, 0.5);
    CHECK (brightness (b, 2400, 24000) < brightness (a, 2400, 24000) * 0.1);
    CHECK (brightness (c, 2400, 24000) > brightness (a, 2400, 24000) * 1.2);

    // A sweep of the cutoff with the filter envelope: bright at the start, dark later.
    auto sweep = noisePatch();
    sweep[pp::cutoff] = 300.0f;
    sweep[pp::fEnvAmount] = 4.0f;
    sweep[pp::fDecay] = 0.15f;
    sweep[pp::fSustain] = 0.0f;
    const auto d = playVoice (sweep, 60.0f, 1.0, 1.0);
    CHECK (brightness (d, 240, 2400) > brightness (d, 24000, 36000) * 3.0);
}

TEST_CASE ("Drum hits ring out by themselves and ignore the note-off", "[synth]")
{
    const auto& kick = findFactorySound ("Round Kick")->p;
    const auto out = playVoice (kick, 60.0f, 0.001, 1.0);
    CHECK (test::rms (out, 0, 480, 4800) > 0.05);        // still sounding after the note-off
    CHECK (test::rms (out, 0, 40000, 48000) < 1.0e-4);   // and gone a second later
}

TEST_CASE ("Unison spread makes the two sides differ; a centred voice is the same on both", "[synth]")
{
    const auto& wide = findFactorySound ("Supersaw Lead")->p;
    const auto out = playVoice (wide, 60.0f, 0.5, 0.5);
    double difference = 0.0;
    for (int i = 0; i < out.getNumSamples(); ++i)
        difference += std::abs (out.getSample (0, i) - out.getSample (1, i));
    CHECK (difference > 10.0);

    const auto& sub = findFactorySound ("Sub Bass")->p;
    const auto mono = playVoice (sub, 40.0f, 0.5, 0.5);
    for (int i = 0; i < mono.getNumSamples(); i += 97)
        CHECK (mono.getSample (0, i) == mono.getSample (1, i));
}

TEST_CASE ("Every factory sound plays, stays finite and stops after its release", "[synth]")
{
    for (const auto& sound : factorySounds())
    {
        INFO (sound.name);
        const auto out = playVoice (sound.p, 57.0f, 0.4, 5.0);
        float peak = 0.0f;
        bool finite = true;
        for (int i = 0; i < out.getNumSamples(); ++i)
        {
            finite = finite && std::isfinite (out.getSample (0, i));
            peak = std::max (peak, std::abs (out.getSample (0, i)));
        }
        CHECK (finite);
        CHECK (peak > 0.01f);
        CHECK (peak < 4.0f);
        CHECK (test::rms (out, 0, out.getNumSamples() - 4800, out.getNumSamples()) < 1.0e-3);
    }
}
