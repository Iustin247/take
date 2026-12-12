#include "engine/Loudness.h"

#include <array>
#include <cmath>

namespace take::loudness
{
namespace
{
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;

        double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    // K-weighting. At 48 kHz the coefficients are the ones printed in BS.1770-4; at other rates the same
    // filters are designed from their analogue description.
    void kWeighting (double sr, Biquad& shelf, Biquad& highPass)
    {
        if (std::abs (sr - 48000.0) < 0.5)
        {
            shelf = { 1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585 };
            highPass = { 1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621 };
            return;
        }

        // Bilinear transform of the analogue filters behind the 48 kHz coefficients (this design gives
        // exactly those coefficients at 48 kHz).
        {
            const double f0 = 1681.974450955533, gainDb = 3.999843853973347, q = 0.7071752369554196;
            const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
            const double Vh = std::pow (10.0, gainDb / 20.0);
            const double Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / q + K * K;
            shelf = { (Vh + Vb * K / q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / q + K * K) / a0,
                      2.0 * (K * K - 1.0) / a0, (1.0 - K / q + K * K) / a0 };
        }
        {
            const double f0 = 38.13547087602444, q = 0.5003270373238773;
            const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
            const double a0 = 1.0 + K / q + K * K;
            highPass = { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / q + K * K) / a0 };
        }
    }
    double toLufs (double meanSquare) { return meanSquare > 0.0 ? -0.691 + 10.0 * std::log10 (meanSquare) : silence; }

    // 4x interpolation filter: windowed sinc, 48 taps per phase; phase p sits p/4 of a sample after the input.
    struct Interpolator
    {
        static constexpr int phases = 4, taps = 48, centre = taps / 2;
        std::array<std::array<float, taps>, phases> h {};

        Interpolator()
        {
            for (int p = 0; p < phases; ++p)
                for (int k = 0; k < taps; ++k)
                {
                    // Tap k multiplies x[out - k]; the output point is (out - centre - p / 4).
                    const double x = (double) (centre - k) + (double) p / phases;
                    const double sinc = std::abs (x) < 1e-12 ? 1.0 : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x);
                    const double w = 0.42 + 0.5 * std::cos (juce::MathConstants<double>::pi * x / (centre + 1))
                                   + 0.08 * std::cos (2.0 * juce::MathConstants<double>::pi * x / (centre + 1));
                    h[(size_t) p][(size_t) k] = (float) (sinc * (std::abs (x) < centre + 1 ? w : 0.0));
                }
        }
    };

    const Interpolator& interpolator()
    {
        static const Interpolator instance;
        return instance;
    }
} // namespace

float truePeakOf (const float* x, int n)
{
    const auto& f = interpolator();
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
        peak = std::max (peak, std::abs (x[i]));

    for (int out = 0; out < n + Interpolator::centre; ++out)
        for (int p = 1; p < Interpolator::phases; ++p)
        {
            double y = 0.0;
            const auto& taps = f.h[(size_t) p];
            const int kFrom = std::max (0, out - n + 1), kTo = std::min (Interpolator::taps - 1, out);
            for (int k = kFrom; k <= kTo; ++k)
                y += (double) taps[(size_t) k] * x[out - k];
            peak = std::max (peak, (float) std::abs (y));
        }
    return peak;
}

Result measure (const juce::AudioBuffer<float>& audio, double sr)
{
    Result r;
    const int n = audio.getNumSamples();
    const int channels = std::min (2, audio.getNumChannels());
    r.seconds = sr > 0.0 ? n / sr : 0.0;
    if (n == 0 || channels == 0 || sr <= 0.0)
        return r;

    // K-weighted squares, summed into 100 ms steps.
    const int step = (int) std::llround (sr * 0.1);
    const int numSteps = n / step;
    std::vector<double> stepEnergy ((size_t) numSteps + 1, 0.0);
    float samplePeak = 0.0f, truePeak = 0.0f;
    for (int ch = 0; ch < channels; ++ch)
    {
        Biquad shelf, hp;
        kWeighting (sr, shelf, hp);
        const float* x = audio.getReadPointer (ch);
        for (int i = 0; i < n; ++i)
        {
            const double y = hp.process (shelf.process ((double) x[i]));
            const int s = i / step;
            if (s < (int) stepEnergy.size())
                stepEnergy[(size_t) s] += y * y;
            samplePeak = std::max (samplePeak, std::abs (x[i]));
        }
        truePeak = std::max (truePeak, truePeakOf (x, n));
    }
    r.samplePeak = samplePeak > 0.0f ? 20.0 * std::log10 ((double) samplePeak) : silence;
    r.truePeak = truePeak > 0.0f ? 20.0 * std::log10 ((double) truePeak) : silence;

    // Window energies (mean square summed over channels) over windowSteps steps, every step.
    auto windows = [&] (int windowSteps)
    {
        std::vector<double> list;
        for (int s = 0; s + windowSteps <= numSteps; ++s)
        {
            double e = 0.0;
            for (int k = 0; k < windowSteps; ++k)
                e += stepEnergy[(size_t) (s + k)];
            list.push_back (e / (double) (windowSteps * step));
        }
        return list;
    };

    // Integrated: 400 ms blocks with 75% overlap, absolute gate -70 LUFS, relative gate -10 LU.
    const auto blocks = windows (4);
    double sum = 0.0;
    int count = 0;
    for (const double z : blocks)
        if (toLufs (z) > -70.0)
        {
            sum += z;
            ++count;
        }
    if (count > 0)
    {
        const double relativeGate = toLufs (sum / count) - 10.0;
        double gatedSum = 0.0;
        int gated = 0;
        for (const double z : blocks)
        {
            const double l = toLufs (z);
            if (l > -70.0 && l > relativeGate)
            {
                gatedSum += z;
                ++gated;
            }
        }
        if (gated > 0)
            r.integrated = toLufs (gatedSum / gated);
    }

    for (const double z : blocks)
        r.maxMomentary = std::max (r.maxMomentary, toLufs (z));
    const auto shortTerm = windows (30);
    for (const double z : shortTerm)
        r.maxShortTerm = std::max (r.maxShortTerm, toLufs (z));
    if (shortTerm.empty())
        r.maxShortTerm = r.maxMomentary;   // shorter than 3 s
    return r;
}

std::vector<Streaming> streamingPreview (const Result& r)
{
    std::vector<Streaming> list = {
        { "Most streaming services", -14.0 },
        { "Some music services", -16.0 },
        { "Broadcast (EBU R 128)", -23.0 },
    };
    for (auto& s : list)
    {
        if (r.integrated <= silence)
            continue;
        s.change = s.target - r.integrated;
        if (s.change > 0.0 && r.truePeak + s.change > -1.0)
        {
            s.change = std::max (0.0, -1.0 - r.truePeak);
            s.limitedByPeak = true;
        }
    }
    return list;
}

juce::String formatLufs (double value)
{
    return value <= silence ? juce::String ("-inf") : juce::String (value, 1);
}

juce::String report (const Result& r, const juce::String& title)
{
    juce::String text;
    text << "Loudness report: " << title << "\n"
         << "Measured with ITU-R BS.1770-4 (gated), true peak 4x oversampled.\n\n"
         << "Length:               " << juce::String (r.seconds, 1) << " s\n"
         << "Integrated loudness:  " << formatLufs (r.integrated) << " LUFS\n"
         << "Max short-term:       " << formatLufs (r.maxShortTerm) << " LUFS\n"
         << "Max momentary:        " << formatLufs (r.maxMomentary) << " LUFS\n"
         << "Sample peak:          " << formatLufs (r.samplePeak) << " dBFS\n"
         << "True peak:            " << formatLufs (r.truePeak) << " dBTP\n\n"
         << "What playback services would do:\n";
    for (const auto& s : streamingPreview (r))
    {
        text << "  " << s.name << " (" << juce::String (s.target, 0) << " LUFS): ";
        if (r.integrated <= silence)
            text << "nothing to measure";
        else if (std::abs (s.change) < 0.05)
            text << "no change";
        else
            text << (s.change < 0 ? "turned down " : "turned up ") << juce::String (std::abs (s.change), 1) << " dB"
                 << (s.limitedByPeak ? " (held back by the peaks)" : "");
        text << "\n";
    }
    if (r.truePeak > -1.0)
        text << "\nThe true peak is above -1 dBTP: lossy encoding may clip it.\n";
    return text;
}
} // namespace take::loudness
