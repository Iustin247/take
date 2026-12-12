#include "core/Patch.h"
#include "core/Ids.h"

#include <charconv>
#include <cmath>
#include <cstdlib>

namespace take
{
namespace
{
    using K = ParamInfo::Kind;

    // Order must match the pp enum.
    const ParamInfo paramTable[pp::count] = {
        // key          label              min      max       default  kind           log    unit
        { "aWave",      "A wave",          0.0f,    5.0f,     2.0f,    K::Choice,     false, "" },
        { "aTone",      "A tone",          0.0f,    1.0f,     0.8f,    K::Continuous, false, "" },
        { "aAttack",    "A attack",        0.001f,  10.0f,    0.005f,  K::Continuous, true,  "s" },
        { "aDecay",     "A decay",         0.005f,  10.0f,    0.3f,    K::Continuous, true,  "s" },
        { "aSustain",   "A sustain",       0.0f,    1.0f,     0.7f,    K::Continuous, false, "" },
        { "aRelease",   "A release",       0.005f,  10.0f,    0.25f,   K::Continuous, true,  "s" },
        { "aDrop",      "A pitch drop",    -48.0f,  48.0f,    0.0f,    K::Continuous, false, "st" },
        { "aDropTime",  "A drop time",     0.005f,  2.0f,     0.05f,   K::Continuous, true,  "s" },
        { "aNoise",     "A noise",         0.0f,    1.0f,     0.0f,    K::Continuous, false, "" },
        { "aLevel",     "A level",         0.0f,    1.0f,     1.0f,    K::Continuous, false, "" },
        { "aDetune",    "A detune",        0.0f,    100.0f,   0.0f,    K::Continuous, false, "ct" },
        { "aOctave",    "A octave",        -3.0f,   3.0f,     0.0f,    K::Integer,    false, "" },
        { "aUnison",    "A unison",        1.0f,    7.0f,     1.0f,    K::Integer,    false, "" },
        { "aSpread",    "A spread",        0.0f,    1.0f,     0.0f,    K::Continuous, false, "" },

        { "bWave",      "B wave",          0.0f,    5.0f,     0.0f,    K::Choice,     false, "" },
        { "bTone",      "B tone",          0.0f,    1.0f,     0.8f,    K::Continuous, false, "" },
        { "bAttack",    "B attack",        0.001f,  10.0f,    0.005f,  K::Continuous, true,  "s" },
        { "bDecay",     "B decay",         0.005f,  10.0f,    0.3f,    K::Continuous, true,  "s" },
        { "bSustain",   "B sustain",       0.0f,    1.0f,     0.7f,    K::Continuous, false, "" },
        { "bRelease",   "B release",       0.005f,  10.0f,    0.25f,   K::Continuous, true,  "s" },
        { "bDrop",      "B pitch drop",    -48.0f,  48.0f,    0.0f,    K::Continuous, false, "st" },
        { "bDropTime",  "B drop time",     0.005f,  2.0f,     0.05f,   K::Continuous, true,  "s" },
        { "bNoise",     "B noise",         0.0f,    1.0f,     0.0f,    K::Continuous, false, "" },
        { "bLevel",     "B level",         0.0f,    1.0f,     1.0f,    K::Continuous, false, "" },
        { "bDetune",    "B detune",        0.0f,    100.0f,   0.0f,    K::Continuous, false, "ct" },
        { "bOctave",    "B octave",        -3.0f,   3.0f,     0.0f,    K::Integer,    false, "" },
        { "bUnison",    "B unison",        1.0f,    7.0f,     1.0f,    K::Integer,    false, "" },
        { "bSpread",    "B spread",        0.0f,    1.0f,     0.0f,    K::Continuous, false, "" },

        { "blend",      "Blend",           0.0f,    1.0f,     0.0f,    K::Continuous, false, "" },
        { "bTune",      "B tuning",        -24.0f,  24.0f,    0.0f,    K::Continuous, false, "st" },
        { "hitPitch",   "Hit pitch",       -1.0f,   127.0f,   -1.0f,   K::Integer,    false, "" },
        { "gainDb",     "Gain",            -36.0f,  12.0f,    -6.0f,   K::Continuous, false, "dB" },
        { "filterMode", "Filter",          0.0f,    2.0f,     0.0f,    K::Choice,     false, "" },
        { "cutoff",     "Cutoff",          20.0f,   20000.0f, 18000.0f, K::Continuous, true, "Hz" },
        { "resonance",  "Resonance",       0.0f,    1.0f,     0.1f,    K::Continuous, false, "" },
        { "fAttack",    "Filter attack",   0.001f,  10.0f,    0.005f,  K::Continuous, true,  "s" },
        { "fDecay",     "Filter decay",    0.005f,  10.0f,    0.3f,    K::Continuous, true,  "s" },
        { "fSustain",   "Filter sustain",  0.0f,    1.0f,     1.0f,    K::Continuous, false, "" },
        { "fRelease",   "Filter release",  0.005f,  10.0f,    0.3f,    K::Continuous, true,  "s" },
        { "fEnvAmount", "Filter envelope", -4.0f,   4.0f,     0.0f,    K::Continuous, false, "oct" },
        { "fVelAmount", "Filter velocity", 0.0f,    4.0f,     0.0f,    K::Continuous, false, "oct" },
        { "lfoShape",   "LFO shape",       0.0f,    3.0f,     0.0f,    K::Choice,     false, "" },
        { "lfoTarget",  "LFO to",          0.0f,    3.0f,     0.0f,    K::Choice,     false, "" },
        { "lfoRate",    "LFO rate",        0.05f,   20.0f,    5.0f,    K::Continuous, true,  "Hz" },
        { "lfoDepth",   "LFO depth",       0.0f,    1.0f,     0.0f,    K::Continuous, false, "" },
        { "lfoFade",    "LFO fade-in",     0.0f,    5.0f,     0.0f,    K::Continuous, false, "s" },
        { "glide",      "Glide",           0.0f,    2.0f,     0.0f,    K::Continuous, false, "s" },
        { "velSens",    "Velocity",        0.0f,    1.0f,     0.7f,    K::Continuous, false, "" },
    };

    // The float's shortest decimal form as a double, so files read 0.003 rather than 0.003000000026.
    double tidy (float value)
    {
        char buffer[32] {};
        const auto result = std::to_chars (buffer, buffer + sizeof (buffer) - 1, value);
        *result.ptr = 0;
        return std::strtod (buffer, nullptr);
    }

    void set (Patch& patch, int index, float value) { patch[index] = clampParam (index, value); }

    // Sets the same parameter on one layer: layer 0 = A, 1 = B.
    void setL (Patch& patch, int layer, int layerAParam, float value) { set (patch, pp::layerParam (layer, layerAParam), value); }

    void envelope (Patch& patch, int layer, float a, float d, float s, float r)
    {
        setL (patch, layer, pp::aAttack, a);
        setL (patch, layer, pp::aDecay, d);
        setL (patch, layer, pp::aSustain, s);
        setL (patch, layer, pp::aRelease, r);
    }

    void filterEnvelope (Patch& patch, float a, float d, float s, float r, float amount)
    {
        set (patch, pp::fAttack, a);
        set (patch, pp::fDecay, d);
        set (patch, pp::fSustain, s);
        set (patch, pp::fRelease, r);
        set (patch, pp::fEnvAmount, amount);
    }

    Patch named (const char* name)
    {
        Patch patch;
        patch.name = name;
        return patch;
    }

    std::vector<Patch> makeFactorySounds()
    {
        std::vector<Patch> sounds;
        const float felt = (float) Wave::Felt, sine = (float) Wave::Sine, tri = (float) Wave::Triangle,
                    saw = (float) Wave::Saw, square = (float) Wave::Square, noise = (float) Wave::Noise;

        {
            auto p = named ("Felt Keys");
            setL (p, 0, pp::aWave, felt); setL (p, 0, pp::aTone, 0.55f); envelope (p, 0, 0.003f, 1.4f, 0.22f, 0.45f);
            setL (p, 1, pp::aWave, sine); setL (p, 1, pp::aOctave, 1); setL (p, 1, pp::aLevel, 0.3f); envelope (p, 1, 0.002f, 0.5f, 0.0f, 0.3f);
            set (p, pp::blend, 0.35f); set (p, pp::cutoff, 4200.0f); filterEnvelope (p, 0.002f, 0.8f, 0.4f, 0.4f, 1.0f);
            set (p, pp::fVelAmount, 1.0f); set (p, pp::velSens, 0.8f); set (p, pp::gainDb, -9.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Tine Keys");
            setL (p, 0, pp::aWave, sine); envelope (p, 0, 0.002f, 2.0f, 0.3f, 0.5f);
            setL (p, 1, pp::aWave, tri); setL (p, 1, pp::aOctave, 2); setL (p, 1, pp::aLevel, 0.4f); envelope (p, 1, 0.001f, 0.18f, 0.0f, 0.2f);
            set (p, pp::blend, 0.45f); set (p, pp::velSens, 0.85f); set (p, pp::gainDb, -9.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Round Bass");
            setL (p, 0, pp::aWave, tri); setL (p, 0, pp::aTone, 0.5f); envelope (p, 0, 0.004f, 0.6f, 0.65f, 0.08f);
            setL (p, 1, pp::aWave, sine); setL (p, 1, pp::aOctave, -1); setL (p, 1, pp::aLevel, 0.6f); envelope (p, 1, 0.004f, 0.6f, 0.8f, 0.08f);
            set (p, pp::blend, 0.5f); set (p, pp::cutoff, 1400.0f); set (p, pp::gainDb, -5.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Glass Pluck");
            setL (p, 0, pp::aWave, tri); envelope (p, 0, 0.001f, 0.6f, 0.0f, 0.4f);
            setL (p, 1, pp::aWave, sine); setL (p, 1, pp::aOctave, 2); setL (p, 1, pp::aLevel, 0.35f); envelope (p, 1, 0.001f, 0.25f, 0.0f, 0.3f);
            set (p, pp::blend, 0.4f); set (p, pp::cutoff, 3000.0f); filterEnvelope (p, 0.001f, 0.3f, 0.2f, 0.3f, 2.0f);
            setL (p, 0, pp::aSpread, 0.3f); set (p, pp::gainDb, -8.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Warm Pad");
            setL (p, 0, pp::aWave, saw); setL (p, 0, pp::aUnison, 5); setL (p, 0, pp::aDetune, 18.0f); setL (p, 0, pp::aSpread, 0.8f);
            envelope (p, 0, 0.8f, 1.0f, 0.85f, 1.6f);
            set (p, pp::cutoff, 1800.0f); set (p, pp::resonance, 0.15f);
            set (p, pp::lfoTarget, (float) LfoTarget::Filter); set (p, pp::lfoRate, 0.3f); set (p, pp::lfoDepth, 0.2f);
            set (p, pp::velSens, 0.3f); set (p, pp::gainDb, -14.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Supersaw Lead");
            setL (p, 0, pp::aWave, saw); setL (p, 0, pp::aUnison, 7); setL (p, 0, pp::aDetune, 25.0f); setL (p, 0, pp::aSpread, 0.9f);
            envelope (p, 0, 0.005f, 0.4f, 0.8f, 0.3f);
            setL (p, 1, pp::aWave, square); setL (p, 1, pp::aOctave, -1); setL (p, 1, pp::aLevel, 0.4f); envelope (p, 1, 0.005f, 0.4f, 0.8f, 0.3f);
            set (p, pp::blend, 0.3f); set (p, pp::cutoff, 9000.0f); set (p, pp::glide, 0.04f);
            set (p, pp::lfoTarget, (float) LfoTarget::Pitch); set (p, pp::lfoRate, 5.5f); set (p, pp::lfoDepth, 0.08f); set (p, pp::lfoFade, 0.4f);
            set (p, pp::gainDb, -14.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Acid Bass");
            setL (p, 0, pp::aWave, saw); envelope (p, 0, 0.002f, 0.4f, 0.6f, 0.06f);
            set (p, pp::cutoff, 280.0f); set (p, pp::resonance, 0.75f); filterEnvelope (p, 0.002f, 0.22f, 0.0f, 0.1f, 3.5f);
            set (p, pp::fVelAmount, 1.0f); set (p, pp::glide, 0.06f); set (p, pp::gainDb, -8.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Wobble Bass");
            setL (p, 0, pp::aWave, saw); setL (p, 0, pp::aUnison, 3); setL (p, 0, pp::aDetune, 12.0f); envelope (p, 0, 0.004f, 0.5f, 0.9f, 0.1f);
            setL (p, 1, pp::aWave, square); setL (p, 1, pp::aOctave, -1); setL (p, 1, pp::aLevel, 0.6f); envelope (p, 1, 0.004f, 0.5f, 0.9f, 0.1f);
            set (p, pp::blend, 0.4f); set (p, pp::cutoff, 500.0f); set (p, pp::resonance, 0.5f);
            set (p, pp::lfoTarget, (float) LfoTarget::Filter); set (p, pp::lfoRate, 2.0f); set (p, pp::lfoDepth, 0.8f);
            set (p, pp::gainDb, -10.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Sub Bass");
            setL (p, 0, pp::aWave, sine); envelope (p, 0, 0.004f, 0.3f, 1.0f, 0.1f);
            set (p, pp::cutoff, 500.0f); set (p, pp::velSens, 0.4f); set (p, pp::gainDb, -3.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Tremolo Keys");
            setL (p, 0, pp::aWave, sine); envelope (p, 0, 0.002f, 2.0f, 0.35f, 0.5f);
            setL (p, 1, pp::aWave, tri); setL (p, 1, pp::aOctave, 2); setL (p, 1, pp::aLevel, 0.35f); envelope (p, 1, 0.001f, 0.2f, 0.0f, 0.2f);
            set (p, pp::blend, 0.4f);
            set (p, pp::lfoTarget, (float) LfoTarget::Volume); set (p, pp::lfoRate, 5.0f); set (p, pp::lfoDepth, 0.6f);
            set (p, pp::gainDb, -9.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Brass Stab");
            setL (p, 0, pp::aWave, saw); setL (p, 0, pp::aUnison, 2); setL (p, 0, pp::aDetune, 8.0f); envelope (p, 0, 0.02f, 0.3f, 0.6f, 0.12f);
            set (p, pp::cutoff, 900.0f); filterEnvelope (p, 0.04f, 0.3f, 0.3f, 0.15f, 2.5f);
            set (p, pp::gainDb, -11.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("String Pad");
            setL (p, 0, pp::aWave, saw); setL (p, 0, pp::aUnison, 4); setL (p, 0, pp::aDetune, 10.0f); setL (p, 0, pp::aSpread, 0.7f);
            envelope (p, 0, 0.5f, 1.0f, 0.9f, 1.2f);
            setL (p, 1, pp::aWave, tri); setL (p, 1, pp::aOctave, 1); setL (p, 1, pp::aLevel, 0.3f); envelope (p, 1, 0.6f, 1.0f, 0.9f, 1.2f);
            set (p, pp::blend, 0.3f); set (p, pp::cutoff, 3500.0f);
            set (p, pp::lfoTarget, (float) LfoTarget::Pitch); set (p, pp::lfoRate, 4.8f); set (p, pp::lfoDepth, 0.05f); set (p, pp::lfoFade, 0.8f);
            set (p, pp::velSens, 0.4f); set (p, pp::gainDb, -14.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Round Kick");
            setL (p, 0, pp::aWave, sine); setL (p, 0, pp::aDrop, 30.0f); setL (p, 0, pp::aDropTime, 0.05f);
            setL (p, 0, pp::aNoise, 0.04f); envelope (p, 0, 0.001f, 0.38f, 0.0f, 0.05f);
            set (p, pp::hitPitch, 33.0f); set (p, pp::cutoff, 6000.0f); set (p, pp::velSens, 0.6f); set (p, pp::gainDb, -2.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Wood Rim");
            setL (p, 0, pp::aWave, tri); envelope (p, 0, 0.001f, 0.06f, 0.0f, 0.03f);
            setL (p, 1, pp::aWave, noise); setL (p, 1, pp::aLevel, 0.5f); envelope (p, 1, 0.001f, 0.03f, 0.0f, 0.02f);
            set (p, pp::blend, 0.5f); set (p, pp::hitPitch, 76.0f);
            set (p, pp::filterMode, (float) FilterMode::BandPass); set (p, pp::cutoff, 1800.0f); set (p, pp::resonance, 0.45f);
            set (p, pp::gainDb, -4.0f);
            sounds.push_back (p);
        }
        {
            auto p = named ("Tight Hat");
            setL (p, 0, pp::aWave, noise); envelope (p, 0, 0.001f, 0.05f, 0.0f, 0.03f);
            set (p, pp::hitPitch, 90.0f);
            set (p, pp::filterMode, (float) FilterMode::HighPass); set (p, pp::cutoff, 7000.0f); set (p, pp::resonance, 0.2f);
            set (p, pp::gainDb, -10.0f);
            sounds.push_back (p);
        }
        return sounds;
    }
} // namespace

const ParamInfo& paramInfo (int index)
{
    jassert (index >= 0 && index < pp::count);
    return paramTable[juce::jlimit (0, pp::count - 1, index)];
}

int paramIndexForKey (const juce::String& key)
{
    for (int i = 0; i < pp::count; ++i)
        if (key == paramTable[i].key)
            return i;
    return -1;
}

PatchParams defaultPatchParams()
{
    PatchParams params {};
    for (int i = 0; i < pp::count; ++i)
        params[(size_t) i] = paramTable[i].defaultValue;
    return params;
}

float clampParam (int index, float value) noexcept
{
    const auto& info = paramTable[juce::jlimit (0, pp::count - 1, index)];
    if (! std::isfinite (value))
        return info.defaultValue;
    value = juce::jlimit (info.minValue, info.maxValue, value);
    if (info.kind != ParamInfo::Kind::Continuous)
        value = std::round (value);
    return value;
}

const std::vector<Patch>& factorySounds()
{
    static const std::vector<Patch> sounds = makeFactorySounds();
    return sounds;
}

const Patch* findFactorySound (const juce::String& name)
{
    for (const auto& sound : factorySounds())
        if (sound.name.equalsIgnoreCase (name.trim()))
            return &sound;
    return nullptr;
}

Patch patchFromTree (const juce::ValueTree& patchNode)
{
    Patch patch;
    patch.name = patchNode.getProperty (ids::name).toString();
    if (const auto* factory = findFactorySound (patch.name))
        patch.p = factory->p;

    for (int i = 0; i < pp::count; ++i)
    {
        const auto& value = patchNode.getProperty (paramTable[i].key);
        if (value.isInt() || value.isInt64() || value.isDouble() || value.isBool())
            patch.p[(size_t) i] = clampParam (i, (float) (double) value);
    }
    return patch;
}

juce::ValueTree patchToTree (const Patch& patch, const juce::String& id)
{
    juce::ValueTree node (ids::PATCH);
    node.setProperty (ids::id, id, nullptr);
    node.setProperty (ids::name, patch.name, nullptr);
    for (int i = 0; i < pp::count; ++i)
        node.setProperty (paramTable[i].key, tidy (clampParam (i, patch.p[(size_t) i])), nullptr);
    return node;
}

int normalisePatchNode (juce::ValueTree& patchNode)
{
    const auto* factory = findFactorySound (patchNode.getProperty (ids::name).toString());
    const auto defaults = defaultPatchParams();
    int added = 0;
    for (int i = 0; i < pp::count; ++i)
    {
        const juce::Identifier key (paramTable[i].key);
        if (! patchNode.hasProperty (key))
        {
            patchNode.setProperty (key, tidy (factory != nullptr ? factory->p[(size_t) i] : defaults[(size_t) i]), nullptr);
            ++added;
        }
    }
    return added;
}
} // namespace take
