#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>

// Small, allocation-free DSP helpers used on the audio thread.
namespace take::dsp
{
inline float dbToGain (float db) noexcept { return db <= -120.0f ? 0.0f : std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float gain) noexcept { return gain <= 1.0e-6f ? -120.0f : 20.0f * std::log10 (gain); }
inline double midiToHz (double note) noexcept { return 440.0 * std::exp2 ((note - 69.0) / 12.0); }

// A sine table with linear interpolation. Filled once before any audio runs.
class SineTable
{
public:
    static constexpr int size = 4096;

    static const SineTable& get() noexcept { return instance; }

    // phase in cycles, any value
    float operator() (double phase) const noexcept
    {
        const double x = (phase - std::floor (phase)) * size;
        const int i = (int) x;
        const float f = (float) (x - i);
        return table[(size_t) i] + f * (table[(size_t) i + 1] - table[(size_t) i]);
    }

private:
    SineTable()
    {
        for (int i = 0; i <= size; ++i)
            table[(size_t) i] = (float) std::sin (juce::MathConstants<double>::twoPi * i / size);
    }

    std::array<float, size + 1> table {};
    static const SineTable instance;
};

// Band-limited step correction for saw and square oscillators.
inline float polyBlep (double t, double dt) noexcept
{
    if (dt <= 0.0)
        return 0.0f;
    if (t < dt)
    {
        t /= dt;
        return (float) (t + t - t * t - 1.0);
    }
    if (t > 1.0 - dt)
    {
        t = (t - 1.0) / dt;
        return (float) (t * t + t + t + 1.0);
    }
    return 0.0f;
}

// Constant-power pan with unity at the centre: pan -1 (left) .. 1 (right).
inline void panGains (float pan, float& left, float& right) noexcept
{
    const float angle = (juce::jlimit (-1.0f, 1.0f, pan) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
    left = std::cos (angle) * juce::MathConstants<float>::sqrt2;
    right = std::sin (angle) * juce::MathConstants<float>::sqrt2;
}

// One-pole smoothing toward a target, per sample. Block size never matters.
struct Smoothed
{
    float current = 0.0f;
    float coef = 0.999f;

    void setTime (double seconds, double sampleRate) noexcept
    {
        coef = (float) std::exp (-1.0 / juce::jmax (1.0, seconds * sampleRate));
    }

    float next (float target) noexcept
    {
        current = target + (current - target) * coef;
        return current;
    }
};

// Biquad, transposed direct form II, double state.
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1[2] {}, z2[2] {};

    void reset() noexcept { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }

    float process (int ch, float x) noexcept
    {
        const double y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return (float) y;
    }

    void setLowShelf (double sr, double freq, double gainDb, double q = 0.707);
    void setHighShelf (double sr, double freq, double gainDb, double q = 0.707);
    void setPeak (double sr, double freq, double gainDb, double q);
    void setBandPass (double sr, double freq, double q);
    void setLowPass (double sr, double freq, double q = 0.707);
    void setHighPass (double sr, double freq, double q = 0.707);

private:
    void set (double nb0, double nb1, double nb2, double na0, double na1, double na2) noexcept;
};
} // namespace take::dsp
