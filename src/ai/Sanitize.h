#pragma once

#include "ai/Generate.h"
#include "core/Patch.h"

// Never trust a model's answer (spec section 10): clamp every number, drop unknown effects, tracks and blocks,
// cap counts, ignore what was not asked for. Every answer from the music model or Gemini comes through here.
namespace take::ai::sanitize
{
inline constexpr int maxNotesPerPart = 4000;

// Notes for the plan's parts. Accepts {"parts":[{"role":"bass","notes":[{"pitch","start","length","velocity"}]}]}
// with start and length in beats from the plan's first bar (or [pitch, start, length, velocity] arrays). Parts not
// in the plan are dropped, pitches kept to each part's range, times to the range, counts capped. `notes` says what
// was dropped, in plain words.
Take take (const juce::var& answer, const Plan& plan, int number, const juce::String& engine, juce::StringArray& notes);

// A synth sound: {"name": ..., "params": {"cutoff": 1200, ...}} or a flat object. Unknown keys are ignored,
// every value clamped; a missing value keeps `start`'s.
Patch patch (const juce::var& answer, const Patch& start, juce::StringArray& notes);

// A rack: {"name", "why", "devices": [{"fx": "echo", "params": [..3]}], "macros": [{"name", "moves": [{device, param, from, to}]}]}.
// Unknown effects dropped, at most 4 devices and 3 macros, values clamped. Invalid if nothing usable is left.
juce::ValueTree rack (const juce::var& answer, juce::StringArray& notes);

// The range a part's notes are kept to.
std::pair<int, int> pitchRange (Role role);
} // namespace take::ai::sanitize
