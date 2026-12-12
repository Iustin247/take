#pragma once

#include "core/Hash.h"
#include "core/Patch.h"
#include "engine/RenderPlan.h"

#include <cstdint>

namespace take
{
// ADSR with a linear attack and exponential decay and release.
struct Envelope
{
    enum Stage { Off, Attack, Decay, Sustain, Release };

    Stage stage = Off;
    float level = 0.0f;
    float attackStep = 1.0f;
    float decayCoef = 0.0f;
    float sustain = 0.0f;
    float releaseCoef = 0.0f;

    void start (float attack, float decay, float sustainLevel, float release, double sampleRate) noexcept;
    void release() noexcept { if (stage != Off) stage = Release; }
    float next() noexcept;
    bool isOff() const noexcept { return stage == Off; }
};

// One synth voice (spec section 5). The same voice plays tracks, drum pads, auditioning, bounce
// and the oscilloscope. Everything is preallocated; nothing here allocates.
class Voice
{
public:
    static constexpr int maxUnison = 7;
    static constexpr int controlInterval = 16;   // modulation is updated every 16 samples of the voice's life

    struct Start
    {
        const PatchParams* params = nullptr;   // must stay valid while the voice plays
        float pitch = 60.0f;                   // MIDI note
        float velocity = 1.0f;                 // 0..1
        std::uint64_t uid = 0;
        int row = 0;
        float glideFrom = -1.0f;               // MIDI note to slide from, < 0 for none
        std::int64_t endSample = 0;            // song sample of the note-off
        const SamplerConfig* sampler = nullptr; // plays a sample instead of the synth (must stay valid)
    };

    void start (const Start& s, double sampleRate) noexcept;
    void release() noexcept;   // one-shot sounds ignore it and ring out
    void kill() noexcept { active = false; }

    // Adds n samples to the buffers.
    void render (float* left, float* right, int n) noexcept;

    bool isActive() const noexcept { return active; }
    bool isReleased() const noexcept { return released; }
    bool isOneShot() const noexcept { return oneShot; }
    std::uint64_t uid() const noexcept { return noteUid; }
    int row() const noexcept { return noteRow; }
    float pitch() const noexcept { return targetPitch; }
    std::int64_t age() const noexcept { return ageSamples; }
    std::int64_t endSample() const noexcept { return noteEnd; }
    void setEndSample (std::int64_t s) noexcept { noteEnd = s; }
    float loudness() const noexcept;
    bool playsSample() const noexcept { return smp != nullptr; }
    // Live playing: pitch bend in semitones and mod wheel 0..1 (vibrato).
    void setLive (float bendSemitones, float modWheel) noexcept { liveBend = bendSemitones; liveMod = modWheel; }

private:
    struct Layer
    {
        bool on = false;
        Wave wave = Wave::Saw;
        int unison = 1;
        float gain = 0.0f;
        float noise = 0.0f;
        float tone = 1.0f;
        bool toneOn = false;
        float toneCoef = 1.0f;
        float toneL = 0.0f, toneR = 0.0f;
        float drop = 0.0f;
        float dropLevel = 1.0f;
        float dropCoef = 0.0f;     // per control step
        float octaveSemis = 0.0f;
        float unisonNorm = 1.0f;
        double phase[maxUnison] {};
        double inc[maxUnison] {};
        double detuneRatio[maxUnison] {};
        float panL[maxUnison] {};
        float panR[maxUnison] {};
        Envelope env;
    };

    void startSample (const Start& s) noexcept;
    void renderSample (float* left, float* right, int n) noexcept;
    const SamplerConfig* smp = nullptr;
    double samplePos = 0.0, sampleInc = 1.0, sampleEnd = 0.0;
    float sampleGain = 1.0f, sampleEnv = 0.0f, attackStep = 1.0f, releaseStep = 1.0f;
    bool sampleReleasing = false;
    double sampleBaseInc = 1.0;
    float liveBend = 0.0f, liveMod = 0.0f;

    void updateControl() noexcept;
    float oscillator (Layer& layer, int u) noexcept;

    const PatchParams* p = nullptr;
    double sr = 48000.0;
    bool active = false, released = false, oneShot = false;
    std::uint64_t noteUid = 0;
    int noteRow = 0;
    std::int64_t noteEnd = 0;
    std::int64_t ageSamples = 0;
    float velocity = 1.0f;
    float targetPitch = 60.0f, currentPitch = 60.0f, glideCoef = 0.0f;
    Layer layers[2];
    Envelope filterEnv;
    float svfState[2][2] {};
    double g = 0.1, k = 1.4, a1 = 0.0, a2 = 0.0, a3 = 0.0;
    FilterMode filterMode = FilterMode::LowPass;
    double lfoPhase = 0.0;
    float lfoRandom = 0.0f;
    float outL = 1.0f, outR = 1.0f;
    Rng32 rng;
};
} // namespace take
