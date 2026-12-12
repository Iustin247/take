#pragma once

#include "core/MusicalTime.h"
#include "engine/Loudness.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>

// Export deliverables (spec section 7): master, instrumental, a cappella, stems, a 15/30/60 s snippet and a
// loudness report. Also the cycle-range bounce and MIDI export. Everything is rendered offline, 48 kHz, 24-bit.
namespace take
{
class AssetPool;

namespace deliverables
{
    struct Options
    {
        bool master = true;
        bool instrumental = false;   // everything but vocals
        bool acappella = false;      // vocals only
        bool stems = false;          // one file per group and per track outside a group
        bool snippet = false;
        int snippetSeconds = 30;     // 15, 30 or 60
        bool report = true;          // loudness of the master, as text
    };

    // Progress: 0..1 and what is being made. Return false to stop.
    using Progress = std::function<bool (double, const juce::String&)>;

    struct Output
    {
        bool ok = false;
        bool cancelled = false;
        juce::Array<juce::File> files;
        loudness::Result loudness;
        juce::String message;
    };

    Output exportAll (const juce::ValueTree& project, const AssetPool& assets, const juce::File& folder,
                      const Options& options, const Progress& progress = {});

    // Copies of the song for one deliverable (solos cleared first).
    juce::ValueTree instrumentalOf (const juce::ValueTree& project);
    juce::ValueTree acappellaOf (const juce::ValueTree& project);
    // One stem per group and per ungrouped track that is not muted: (name, song copy with only that soloed).
    std::vector<std::pair<juce::String, juce::ValueTree>> stemsOf (const juce::ValueTree& project);

    // Where the snippet starts: the first section called Chorus, else the second section, else bar 1.
    Tick snippetStart (const juce::ValueTree& project);

    // The cycle range, without the tail, so it loops cleanly.
    juce::Result bounceCycle (const juce::ValueTree& project, const AssetPool& assets, const juce::File& file);

    // Standard MIDI file (type 1, 960 ticks per quarter): tempo, meter, and one track per instrument or
    // drum machine track, as heard (comps, patterns, transpose and velocity included). Muted tracks are left out.
    juce::Result exportMidi (const juce::ValueTree& project, const juce::File& file);

    // "Low Water - master.wav"
    juce::String fileNameFor (const juce::ValueTree& project, const juce::String& what, const juce::String& extension = ".wav");
} // namespace deliverables
} // namespace take
