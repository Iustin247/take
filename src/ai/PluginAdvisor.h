#pragma once

#include "assets/AssetPool.h"

// Plugin ideas (spec section 10). An empty prompt suggests one plugin per track by measuring it (peak against
// average, noise floor, dryness, what it already has), with the reason in a sentence or two. A prompt builds
// a rack. Echo times follow the song's tempo. Built-in rules, "not AI".
namespace take::ai::advisor
{
struct Measure
{
    float peakDb = -120.0f, averageDb = -120.0f;   // dBFS; average is RMS over the sounding parts
    float noiseFloorDb = -120.0f;                  // the quietest tenth of the sounding parts
    bool dry = true;                               // no reverb send or reverb plugin
    bool hasCompressor = false, hasGate = false;
    float crestDb() const { return peakDb - averageDb; }
};

// Plays the track alone (at most the first minute) and measures it.
Measure measure (const juce::ValueTree& project, const AssetPool& assets, const juce::String& trackId);

struct Idea
{
    juce::String trackId, trackName;
    juce::ValueTree insert;      // an INSERT to add (a plain effect or a rack), without an id
    juce::String name;           // "Compressor", or the rack's name
    juce::String reason;         // one or two sentences
};

// One idea per track that needs one, by measuring.
std::vector<Idea> suggest (const juce::ValueTree& project, const AssetPool& assets);

// A rack built from words ("warm tape echo"). `understood` says which words it used; an invalid insert means
// it recognised none.
Idea fromPrompt (const juce::String& prompt, const juce::ValueTree& project, const juce::String& trackId, juce::StringArray& understood);
} // namespace take::ai::advisor
