#pragma once

#include "engine/Dsp.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <memory>
#include <vector>

// The built-in track effects and the two buses (spec section 4). Everything runs per sample, so the
// result does not depend on the block size; memory is allocated on the message thread.
namespace take
{
// Low shelf 120 Hz, peak 1 kHz, high shelf 8 kHz; gains in dB. Flat settings pass audio untouched.
class Eq3
{
public:
    void prepare (double sampleRate) noexcept { sr = sampleRate; dirty = true; }
    void setGains (float lowDb, float midDb, float highDb) noexcept;
    void process (float* left, float* right, int n) noexcept;
    bool isFlat() const noexcept { return flat; }

private:
    double sr = 48000.0;
    float low = 0.0f, mid = 0.0f, high = 0.0f;
    bool flat = true, dirty = true;
    dsp::Biquad bands[3];
};

// A stereo-linked compressor: 4:1, 5 ms attack, 120 ms release, half the reduction made up.
class Compressor
{
public:
    static constexpr float ratio = 4.0f;

    void prepare (double sampleRate) noexcept;
    void process (float* left, float* right, int n, float thresholdDb) noexcept;
    void reset() noexcept { envelope = 0.0f; }
    float lastReductionDb() const noexcept { return reductionDb; }

private:
    float attackCoef = 0.0f, releaseCoef = 0.0f;
    float envelope = 0.0f;
    float reductionDb = 0.0f;
};

// Delay memory, made on the message thread and handed to the audio thread through an atomic pointer.
struct DelayMemory
{
    explicit DelayMemory (int samples) : left ((size_t) samples, 0.0f), right ((size_t) samples, 0.0f) {}
    std::vector<float> left, right;
    int size() const noexcept { return (int) left.size(); }
};

// The track's tempo delay: an eighth note, with feedback, added on top of the dry sound.
class TempoDelay
{
public:
    void process (DelayMemory& memory, float* left, float* right, int n, int delaySamples, float mix, float feedback) noexcept;

private:
    int writeIndex = 0;
};

// Bus 2 Echo: tempo-synced ping-pong (a dotted eighth), damped feedback. Returns wet only.
class EchoBus
{
public:
    void prepare (double sampleRate, double maxSeconds);
    void process (float* left, float* right, int n, int delaySamples) noexcept;
    int maxDelay() const noexcept { return memory ? memory->size() - 1 : 0; }

private:
    std::unique_ptr<DelayMemory> memory;
    int writeIndex = 0;
    float dampL = 0.0f, dampR = 0.0f, dampCoef = 0.5f;
    static constexpr float feedback = 0.45f;
};

// Bus 1 Reverb. Returns wet only.
class ReverbBus
{
public:
    void prepare (double sampleRate);
    void process (float* left, float* right, int n) noexcept { reverb.processStereo (left, right, n); }

private:
    juce::Reverb reverb;
};

// The metronome click: a short decaying tone, higher on the first beat of a bar.
class Click
{
public:
    void trigger (bool accent, double sampleRate) noexcept;
    void render (float* left, float* right, int n) noexcept;

private:
    double phase = 0.0, inc = 0.0;
    float level = 0.0f, decay = 0.0f;
};
} // namespace take
