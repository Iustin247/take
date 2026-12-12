#pragma once

#include "core/FxTable.h"

// Smart Controls (spec section 7): eight knobs for the selected track.
//   Instruments: Brightness, Attack, Release, Movement, Drive, Space, Echo, Volume.
//   Samplers:    Tone, Attack, Release, Drive, Width, Space, Echo, Volume.
//   Audio, drums and groups: Low, High, Compress, Drive, Width, Space, Echo, Volume.
// A sound shared with another track is copied before a knob changes it. Drive, Width and Tone add their
// plugin the first time they move away from their resting value.
namespace take
{
class Project;

namespace smart
{
    enum class Kind { Instrument, Sampler, Audio };
    inline constexpr int numKnobs = 8;

    struct Knob
    {
        juce::String name;
        FxParam range;         // min, max, default, log, unit
    };

    Kind kindOf (const juce::ValueTree& track);
    Knob knob (Kind kind, int index);

    double get (const juce::ValueTree& root, const juce::ValueTree& track, int index);
    // Recorded for undo; the caller begins the gesture (or a control edit while dragging).
    void set (Project& project, juce::ValueTree track, int index, double value);
    // What automating this knob automates ("volume", "fx:f3:0", ...). May add the plugin it needs.
    juce::String automationParam (Project& project, juce::ValueTree track, int index);
    juce::String format (const Knob& knob, double value);

    // The track's own copy of its sound: copied if another track or pad shares it, made from the factory
    // sound it falls back to if it has none. Returns the PATCH node.
    juce::ValueTree ownSound (Project& project, juce::ValueTree track);
} // namespace smart
} // namespace take
