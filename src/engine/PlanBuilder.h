#pragma once

#include "engine/RenderPlan.h"

namespace take
{
class AssetPool;
class ProcessorRegistry;

struct PlanOptions
{
    bool ignoreLoop = false;   // bounces play straight through
};

// Builds the RenderPlan for a project. Message thread only.
std::unique_ptr<RenderPlan> buildPlan (const juce::ValueTree& project, const AssetPool& assets, double sampleRate,
                                       ProcessorRegistry& registry, const PlanOptions& options = {});

// Where the song ends: the end of its last region (0 for an empty song).
Tick projectEndTick (const juce::ValueTree& project);

// The sound a track (or drum pad) uses: its PATCH, else a sensible factory sound.
PatchParams soundForTrack (const juce::ValueTree& project, const juce::ValueTree& track);
PatchParams soundForPatchId (const juce::ValueTree& project, const juce::String& patchId, const juce::String& fallbackFactory);

// Mute/solo flags of every track, in document order.
std::vector<MixFlags> mixFlagsOf (const juce::ValueTree& project);
} // namespace take
