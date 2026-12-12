#pragma once

#include "core/MusicalTime.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

namespace take
{
class AssetPool;

// Renders a project with the same engine code as live playback (spec section 4). The result is the
// same every time for the same project.
struct RenderRequest
{
    Tick start = 0;
    Tick end = -1;                 // -1: the end of the last region
    double sampleRate = 48000.0;
    int blockSize = 512;
    double maxTailSeconds = 4.0;   // keep going after the end while reverb, echoes and releases ring
    std::function<bool (double progress)> progress;   // return false to stop
};

struct RenderResult
{
    juce::AudioBuffer<float> audio;
    double sampleRate = 48000.0;
    bool cancelled = false;
};

RenderResult renderProject (const juce::ValueTree& project, const AssetPool& assets, const RenderRequest& request);

// 24-bit PCM WAV with no metadata, so the bytes depend only on the audio.
juce::Result writeWav24 (const juce::AudioBuffer<float>& audio, double sampleRate, const juce::File& file);

// Render and write in one go: 48 kHz, 24-bit.
juce::Result bounceToWav (const juce::ValueTree& project, const AssetPool& assets, const juce::File& file,
                          RenderRequest request = {});
} // namespace take
