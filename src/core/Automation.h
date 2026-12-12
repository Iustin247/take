#pragma once

#include "core/FxTable.h"
#include "core/MusicalTime.h"

// Automation (spec section 7): TRACK > AUTOMATION > LANE {param} > POINT {t v}, for volume, pan, both sends
// and every plugin parameter. Values are in the parameter's own units.
namespace take
{
class Project;

namespace automation
{
    struct Target
    {
        juce::String param;     // "volume", "pan", "reverbSend", "echoSend", "fx:<insert id>:<n>"
        juce::String name;      // "Volume", "Drive: Mix"
        FxParam range;          // min, max, default, log, unit
    };

    // What can be automated on this track, in menu order.
    std::vector<Target> targets (const juce::ValueTree& track);
    Target targetFor (const juce::ValueTree& track, const juce::String& param);   // name empty if unknown

    // The setting the lane overrides (where a new lane starts).
    double currentValue (const juce::ValueTree& track, const juce::String& param);
    juce::String format (const Target& target, double value);

    juce::ValueTree lane (const juce::ValueTree& track, const juce::String& param);   // invalid if none
    // ---- edits (recorded for undo; the caller begins the gesture)
    juce::ValueTree addPoint (Project& project, juce::ValueTree track, const juce::String& param, Tick t, double value);
    void movePoint (Project& project, juce::ValueTree point, Tick t, double value);
    void removePoint (Project& project, juce::ValueTree point);
    // Shows a lane under the track: showAuto on, autoParam = param.
    void show (Project& project, juce::ValueTree track, const juce::String& param);

    // The value of a lane at a tick (linear between points), or the setting if the lane is empty.
    double valueAt (const juce::ValueTree& track, const juce::String& param, Tick t);
} // namespace automation
} // namespace take
