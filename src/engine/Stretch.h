#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// Changing the length and pitch of audio (spec section 6). Message thread only.
namespace take::stretch
{
// WSOLA: the output is `ratio` times as long, at the same pitch.
juce::AudioBuffer<float> timeStretch (const juce::AudioBuffer<float>& input, double ratio, double sampleRate);

// Tape style: the output is `ratio` times as long, and pitch moves with it.
juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& input, double ratio);

// The same length, `semitones` higher or lower.
juce::AudioBuffer<float> pitchShift (const juce::AudioBuffer<float>& input, double semitones, double sampleRate);

juce::AudioBuffer<float> reversed (const juce::AudioBuffer<float>& input);
} // namespace take::stretch
