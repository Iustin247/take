#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <vector>

// A synth sound (spec section 5): two layers, A and B, and shared filter, envelopes and LFO.
// All parameters live in one flat table so that saving, clamping, the sound designer, Smart
// Controls and randomizing all use the same list. The table here is the one place that knows the
// PATCH property names.
namespace take
{
enum class Wave { Sine, Triangle, Saw, Square, Noise, Felt };
enum class FilterMode { LowPass, HighPass, BandPass };
enum class LfoShape { Sine, Triangle, Square, Random };
enum class LfoTarget { Pitch, Filter, Volume, Pan };

namespace pp
{
    enum : int
    {
        // Layer A
        aWave, aTone, aAttack, aDecay, aSustain, aRelease, aDrop, aDropTime, aNoise, aLevel, aDetune, aOctave, aUnison, aSpread,
        // Layer B (same order)
        bWave, bTone, bAttack, bDecay, bSustain, bRelease, bDrop, bDropTime, bNoise, bLevel, bDetune, bOctave, bUnison, bSpread,
        // Shared
        blend, bTune, hitPitch, gainDb,
        filterMode, cutoff, resonance, fAttack, fDecay, fSustain, fRelease, fEnvAmount, fVelAmount,
        lfoShape, lfoTarget, lfoRate, lfoDepth, lfoFade,
        glide, velSens,
        count
    };

    inline constexpr int layerStride = bWave - aWave;

    // Index of a layer parameter: layerParam (1, aTone) == bTone.
    constexpr int layerParam (int layer, int layerAParam) noexcept { return layerAParam + layer * layerStride; }
} // namespace pp

struct ParamInfo
{
    enum class Kind { Continuous, Integer, Choice };

    const char* key;      // property name in PATCH nodes and sound files
    const char* label;    // musicians' words
    float minValue;
    float maxValue;
    float defaultValue;
    Kind kind;
    bool logarithmic;     // knobs and macro moves travel geometrically
    const char* unit;     // "s", "Hz", "dB", "st", "ct", "oct", ""
};

const ParamInfo& paramInfo (int index);
int paramIndexForKey (const juce::String& key);   // -1 if unknown

using PatchParams = std::array<float, pp::count>;

PatchParams defaultPatchParams();
float clampParam (int index, float value) noexcept;   // also rounds integer and choice parameters

struct Patch
{
    juce::String name;
    PatchParams p = defaultPatchParams();

    float& operator[] (int index) noexcept { return p[(size_t) index]; }
    float operator[] (int index) const noexcept { return p[(size_t) index]; }
};

// The 15 factory sounds, in the spec's order.
const std::vector<Patch>& factorySounds();
const Patch* findFactorySound (const juce::String& name);

// PATCH nodes. Reading never trusts the node: every value is clamped, and missing values come
// from the factory sound of the same name, or from the defaults.
Patch patchFromTree (const juce::ValueTree& patchNode);
juce::ValueTree patchToTree (const Patch& patch, const juce::String& id);

// Fills in missing parameters of a PATCH node (from the factory sound of the same name, or the
// defaults). Returns the number added.
int normalisePatchNode (juce::ValueTree& patchNode);
} // namespace take
