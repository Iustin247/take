#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

// Loudness (spec section 7): ITU-R BS.1770-4 gated integrated loudness, maximum short-term and momentary
// loudness, sample peak and 4x oversampled true peak, and what streaming services would do with the song.
namespace take::loudness
{
inline constexpr double silence = -120.0;   // reported for "nothing there"

struct Result
{
    double integrated = silence;     // LUFS
    double maxShortTerm = silence;   // LUFS, 3 s windows
    double maxMomentary = silence;   // LUFS, 400 ms windows
    double samplePeak = silence;     // dBFS
    double truePeak = silence;       // dBTP
    double seconds = 0.0;
};

// Channels 0 and 1 are left and right (weight 1). Other channels are ignored.
Result measure (const juce::AudioBuffer<float>& audio, double sampleRate);

// Largest absolute value between and on the samples of one channel, 4x oversampled. Linear.
float truePeakOf (const float* samples, int numSamples);

struct Streaming
{
    juce::String name;      // "Most streaming services"
    double target = -14.0;  // LUFS
    double change = 0.0;    // dB the service would apply
    bool limitedByPeak = false;   // it would turn up less, to keep peaks below -1 dBTP
};

// Services that turn loud songs down and, within their peak limit, quiet songs up.
std::vector<Streaming> streamingPreview (const Result& r);

juce::String formatLufs (double value);   // "-14.2 LUFS" or "-inf"
juce::String report (const Result& r, const juce::String& title);   // the loudness report, plain text
} // namespace take::loudness
