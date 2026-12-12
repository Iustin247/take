#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <vector>

// Scales for key shading, snap to scale and chords (spec section 6). Stored in the PROJECT as
// scaleRoot (pitch class) and scaleType (a key below, or "off").
namespace take
{
struct ScaleType
{
    const char* key;
    const char* name;
    std::array<int, 7> steps;   // semitones above the root; unused entries are -1
};

const std::vector<ScaleType>& scaleTypes();
const ScaleType* findScale (const juce::String& key);   // nullptr for "off" or unknown

bool isInScale (int pitch, int root, const juce::String& type);   // always true when the scale is off
int snapToScale (int pitch, int root, const juce::String& type);  // nearest scale note (ties go down)

enum class ChordKind { Off, Triad, Seventh, Power };
juce::String toString (ChordKind kind);
ChordKind chordKindFromString (const juce::String& text);

// The notes of a chord on `root`. With a scale on, triads and sevenths are built from the scale's
// own notes (so they stay in key); with it off, they are major.
std::vector<int> chordPitches (int root, ChordKind kind, int scaleRoot, const juce::String& scaleType);

juce::String pitchName (int pitch);       // "C4" for 60
juce::String pitchClassName (int pc);     // "C", "C#", ...
} // namespace take
