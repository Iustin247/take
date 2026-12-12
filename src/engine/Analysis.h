#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <cstdint>
#include <vector>

// Looking at audio: transients, silence, tempo, peaks (spec section 6). Message thread only.
namespace take::analysis
{
// Sample positions where something starts (a hit, a pluck, a syllable). Sensitivity 0..1:
// higher finds quieter onsets. Onsets are at least 70 ms apart.
std::vector<std::int64_t> transients (const juce::AudioBuffer<float>& audio, double sampleRate, double sensitivity);

struct Range
{
    std::int64_t start, end;
};

// Stretches quieter than thresholdDb (RMS over 10 ms) that last at least minSeconds.
std::vector<Range> silences (const juce::AudioBuffer<float>& audio, double sampleRate, double thresholdDb, double minSeconds);

// The tempo the audio seems to be played at, 60..180 BPM, or 0 if there is too little to go on.
double tempo (const juce::AudioBuffer<float>& audio, double sampleRate);

float peak (const juce::AudioBuffer<float>& audio);
} // namespace take::analysis
