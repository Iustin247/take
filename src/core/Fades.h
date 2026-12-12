#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>

// Fade shapes (spec section 6). Playback, bounce, overviews and the audio editor all use these
// functions, so what is drawn is what is heard.
namespace take
{
enum class FadeCurve
{
    Linear,
    Sine,
    SCurve
};

inline juce::String toString (FadeCurve curve)
{
    switch (curve)
    {
        case FadeCurve::Linear: return "linear";
        case FadeCurve::Sine:   return "sine";
        case FadeCurve::SCurve: return "scurve";
    }
    return "linear";
}

inline FadeCurve fadeCurveFromString (const juce::String& text)
{
    if (text == "sine")   return FadeCurve::Sine;
    if (text == "scurve") return FadeCurve::SCurve;
    return FadeCurve::Linear;
}

// Gain of a fade-in at x in [0, 1]: x, sin(pi*x/2) or x*x*(3-2x).
inline double fadeInShape (double x, FadeCurve curve) noexcept
{
    x = std::clamp (x, 0.0, 1.0);
    switch (curve)
    {
        case FadeCurve::Linear: return x;
        case FadeCurve::Sine:   return std::sin (juce::MathConstants<double>::pi * x / 2.0);
        case FadeCurve::SCurve: return x * x * (3.0 - 2.0 * x);
    }
    return x;
}

// A fade-out is the fade-in reversed: full gain at x = 0, silence at x = 1.
inline double fadeOutShape (double x, FadeCurve curve) noexcept
{
    return fadeInShape (1.0 - x, curve);
}

// Gain at `t` seconds into a region `length` seconds long. Fades longer than the region are
// shortened to it; where the two fades overlap, their gains multiply.
inline double regionFadeGain (double t, double length,
                              double fadeIn, FadeCurve inCurve,
                              double fadeOut, FadeCurve outCurve) noexcept
{
    if (length <= 0.0 || t < 0.0 || t > length)
        return 0.0;

    fadeIn = std::clamp (fadeIn, 0.0, length);
    fadeOut = std::clamp (fadeOut, 0.0, length);

    double gain = 1.0;
    if (fadeIn > 0.0 && t < fadeIn)
        gain *= fadeInShape (t / fadeIn, inCurve);

    const double outStart = length - fadeOut;
    if (fadeOut > 0.0 && t > outStart)
        gain *= fadeOutShape ((t - outStart) / fadeOut, outCurve);

    return gain;
}
} // namespace take
