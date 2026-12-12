#include "engine/Dsp.h"

namespace take::dsp
{
const SineTable SineTable::instance;

void Biquad::set (double nb0, double nb1, double nb2, double na0, double na1, double na2) noexcept
{
    b0 = nb0 / na0;
    b1 = nb1 / na0;
    b2 = nb2 / na0;
    a1 = na1 / na0;
    a2 = na2 / na0;
}

// RBJ audio EQ cookbook.

void Biquad::setLowShelf (double sr, double freq, double gainDb, double q)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w = juce::MathConstants<double>::twoPi * freq / sr;
    const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    const double s = 2.0 * std::sqrt (A) * alpha;
    set (A * ((A + 1) - (A - 1) * cw + s), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - s),
         (A + 1) + (A - 1) * cw + s, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - s);
}

void Biquad::setHighShelf (double sr, double freq, double gainDb, double q)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w = juce::MathConstants<double>::twoPi * freq / sr;
    const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    const double s = 2.0 * std::sqrt (A) * alpha;
    set (A * ((A + 1) + (A - 1) * cw + s), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - s),
         (A + 1) - (A - 1) * cw + s, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - s);
}

void Biquad::setPeak (double sr, double freq, double gainDb, double q)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w = juce::MathConstants<double>::twoPi * freq / sr;
    const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    set (1 + alpha * A, -2 * cw, 1 - alpha * A, 1 + alpha / A, -2 * cw, 1 - alpha / A);
}

void Biquad::setBandPass (double sr, double freq, double q)
{
    const double w = juce::MathConstants<double>::twoPi * freq / sr;
    const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    set (alpha, 0, -alpha, 1 + alpha, -2 * cw, 1 - alpha);
}

void Biquad::setLowPass (double sr, double freq, double q)
{
    const double w = juce::MathConstants<double>::twoPi * freq / sr;
    const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    set ((1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
}

void Biquad::setHighPass (double sr, double freq, double q)
{
    const double w = juce::MathConstants<double>::twoPi * freq / sr;
    const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    set ((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
}
} // namespace take::dsp
