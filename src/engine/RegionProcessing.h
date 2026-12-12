#pragma once

#include "assets/AssetPool.h"
#include "core/MusicalTime.h"

#include <functional>

// Region menu operations that need audio (spec section 6). Processing audio makes a new take and
// keeps the original (spec section 1). Everything is one undo step; the caller begins the gesture.
// Message thread only.
namespace take
{
class Project;

namespace processing
{
    struct Result
    {
        bool ok = false;
        juce::String message;              // what happened, in plain words
        juce::StringArray made;            // ids of new takes, regions or tracks
    };

    // The audio a region plays from its active take (its window of the asset), without gain or fades.
    juce::AudioBuffer<float> regionAudio (const Project& project, const AssetPool& assets, const juce::ValueTree& clip, double& sampleRate);

    // The folder new audio goes into; for a song that was never saved, a folder under ~/.take/unsaved.
    juce::File audioFolder (Project& project);

    using AudioFn = std::function<juce::AudioBuffer<float> (const juce::AudioBuffer<float>&, double sampleRate)>;

    // Runs fn over the region's audio and adds the result as a new active take named `label`.
    // The region's length is multiplied by lengthRatio.
    Result processRegion (Project& project, AssetPool& assets, juce::ValueTree clip, const juce::String& label,
                          const AudioFn& fn, double lengthRatio = 1.0);

    Result reverse (Project&, AssetPool&, juce::ValueTree clip);
    Result changeSpeed (Project&, AssetPool&, juce::ValueTree clip, double speed, bool keepPitch);   // 2 = twice as fast
    Result pitchShift (Project&, AssetPool&, juce::ValueTree clip, double semitones);
    Result matchTempo (Project&, AssetPool&, juce::ValueTree clip, double fromBpm, double toBpm);

    // Region gain so the loudest sample reaches -1 dBFS.
    Result normalize (Project&, AssetPool&, juce::ValueTree clip);

    double detectTempo (const Project&, const AssetPool&, const juce::ValueTree& clip);

    // Song positions of the transients inside a region, and its silent stretches (as song ticks).
    std::vector<Tick> transientTicks (const Project&, const AssetPool&, const juce::ValueTree& clip, double sensitivity);
    std::vector<std::pair<Tick, Tick>> silentTicks (const Project&, const AssetPool&, const juce::ValueTree& clip,
                                                    double thresholdDb, double minSeconds);

    Result splitAtTransients (Project&, AssetPool&, juce::ValueTree clip, double sensitivity);
    Result removeSilence (Project&, AssetPool&, juce::ValueTree clip, double thresholdDb, double minSeconds);

    // Renders a MIDI or pattern region (through its track's sound and effects) to a new audio track.
    // Slices an audio region (at its transients, or into `evenSlices` equal parts) into a new instrument track
    // with a Slice sampler, plus a MIDI region that plays it back the same; the original region is muted.
    Result sliceToSampler (Project&, AssetPool&, juce::ValueTree clip, bool atTransients, int evenSlices = 8);

    Result bounceRegion (Project&, AssetPool&, juce::ValueTree clip);
} // namespace processing
} // namespace take
