#pragma once

#include "assets/AssetPool.h"
#include "core/MusicalTime.h"
#include "engine/Recorder.h"

// Turning what the Recorder captured into regions and takes (spec section 4).
// With Cycle on, each pass is a take of one region (the cycle range). Autopunch keeps only the punch range.
namespace take
{
class Project;

namespace recording
{
    struct Settings
    {
        bool cycle = false;
        Tick loopStart = 0, loopEnd = 0;
        bool punch = false;
        Tick punchIn = 0, punchOut = 0;
        double latencySeconds = 0.0;   // input plus output latency, moved out of the takes
    };

    Settings settingsOf (const juce::ValueTree& project, double latencySeconds = 0.0);

    // A track's input setting: "1", "2", ... (mono) or "1+2", "3+4" (stereo).
    void parseInput (const juce::String& input, int& firstChannel, int& numChannels);
    juce::StringArray inputChoices (int numDeviceInputs);

    // Armed audio tracks and the files their audio goes to (new, unique names in folder).
    std::vector<Recorder::Target> targetsFor (const juce::ValueTree& project, const juce::File& folder);

    struct Made
    {
        juce::StringArray regions;
        juce::StringArray takes;
        juce::String message;
    };

    // Adds the recorded audio as assets, regions and takes. Recorded for undo; the caller begins the gesture.
    Made addTakes (Project& project, AssetPool& assets, const Recorder::Captured& captured, const Settings& settings);
} // namespace recording
} // namespace take
