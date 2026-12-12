#pragma once

#include "core/Patch.h"

// Sounds for the sound designer and the library (spec section 5): user sounds as JSON in ~/.take/sounds,
// shared by all projects; the Sound page's eight plain knobs; Randomize, repeatable from a seed.
namespace take::sounds
{
// ---- user sounds ------------------------------------------------------------------------------------------
std::vector<Patch> userSounds();                         // sorted by name; files that do not read are skipped
juce::Result saveUserSound (const Patch& patch);         // "<name>.json"
juce::String toJson (const Patch& patch);
bool fromJson (const juce::String& json, Patch& out);    // every value clamped; false if unusable

// ---- the Sound page: eight plain knobs, each 0..1 ----------------------------------------------------------
inline constexpr int numMacros = 8;
juce::String macroName (int index);   // Brightness, Character, Attack, Release, Movement, Thickness, Glide, Volume
float macroGet (const Patch& patch, int index);
void macroSet (Patch& patch, int index, float normal);

// ---- Randomize ------------------------------------------------------------------------------------------------
// A new sound from `seed`: the same seed always gives the same sound. Kept playable (levels, envelopes,
// filter in musical ranges).
Patch randomize (std::uint32_t seed, const juce::String& name = "Random");

// Puts the draft on its own layer for the oscilloscope: 0 = A only, 1 = B only, 2 = both.
PatchParams soloLayer (const PatchParams& params, int which);
} // namespace take::sounds
