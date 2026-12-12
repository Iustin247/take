#include "engine/Stretch.h"

#include <cmath>
#include <vector>

namespace take::stretch
{
namespace
{
    float at (const float* d, int n, int i) noexcept { return (i >= 0 && i < n) ? d[i] : 0.0f; }

    float cubicAt (const float* d, int n, double pos) noexcept
    {
        const int i = (int) std::floor (pos);
        const float f = (float) (pos - i);
        const float y0 = at (d, n, i - 1), y1 = at (d, n, i), y2 = at (d, n, i + 1), y3 = at (d, n, i + 2);
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
} // namespace

juce::AudioBuffer<float> reversed (const juce::AudioBuffer<float>& input)
{
    juce::AudioBuffer<float> out (input.getNumChannels(), input.getNumSamples());
    const int n = input.getNumSamples();
    for (int ch = 0; ch < input.getNumChannels(); ++ch)
        for (int i = 0; i < n; ++i)
            out.setSample (ch, i, input.getSample (ch, n - 1 - i));
    return out;
}

juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& input, double ratio)
{
    const int n = input.getNumSamples();
    const int outLength = juce::jmax (1, (int) std::lround (n * ratio));
    juce::AudioBuffer<float> out (input.getNumChannels(), outLength);
    const double step = (double) n / (double) outLength;
    for (int ch = 0; ch < input.getNumChannels(); ++ch)
    {
        const float* d = input.getReadPointer (ch);
        float* o = out.getWritePointer (ch);
        for (int i = 0; i < outLength; ++i)
            o[i] = cubicAt (d, n, i * step);
    }
    return out;
}

juce::AudioBuffer<float> timeStretch (const juce::AudioBuffer<float>& input, double ratio, double sr)
{
    const int n = input.getNumSamples();
    const int channels = input.getNumChannels();
    ratio = juce::jlimit (0.25, 4.0, ratio);
    const int outLength = juce::jmax (1, (int) std::lround (n * ratio));
    juce::AudioBuffer<float> out (channels, outLength);
    out.clear();
    if (n == 0)
        return out;

    // 40 ms frames, half overlap, Hann window. Each new frame is taken from near its nominal place
    // in the input, shifted by up to a quarter frame to line up with the natural continuation of the
    // previous frame (waveform similarity), so the pitch and the waveform stay intact.
    const int frame = juce::jmax (64, (int) (0.04 * sr) & ~1);
    const int hopOut = frame / 2;
    const double hopIn = hopOut / ratio;
    const int tolerance = frame / 4;

    std::vector<float> window ((size_t) frame);
    for (int i = 0; i < frame; ++i)
        window[(size_t) i] = 0.5f - 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * i / frame);

    // A mono guide for matching.
    std::vector<float> guide ((size_t) n, 0.0f);
    for (int ch = 0; ch < channels; ++ch)
    {
        const float* d = input.getReadPointer (ch);
        for (int i = 0; i < n; ++i)
            guide[(size_t) i] += d[i];
    }
    auto g = [&guide, n] (int i) { return (i >= 0 && i < n) ? guide[(size_t) i] : 0.0f; };

    std::vector<float> norm ((size_t) outLength + (size_t) frame, 0.0f);
    int previous = 0;   // input position of the previous frame
    const int frames = outLength / hopOut + 1;

    for (int k = 0; k < frames; ++k)
    {
        const int outPos = k * hopOut;
        const int nominal = (int) std::lround (k * hopIn);
        int chosen = nominal;

        if (k > 0)
        {
            // Compare candidates with what would naturally follow the previous frame.
            const int natural = previous + hopOut;
            auto similarity = [&] (int candidate, int stride)
            {
                double sum = 0.0;
                for (int i = 0; i < hopOut; i += stride)
                    sum += (double) g (natural + i) * g (candidate + i);
                return sum;
            };

            double best = -1.0e300;
            for (int delta = -tolerance; delta <= tolerance; delta += 4)
            {
                const double s = similarity (nominal + delta, 4);
                if (s > best)
                {
                    best = s;
                    chosen = nominal + delta;
                }
            }
            const int coarse = chosen;
            for (int delta = -3; delta <= 3; ++delta)
            {
                const double s = similarity (coarse + delta, 1);
                if (delta == -3 || s > best)
                {
                    best = s;
                    chosen = coarse + delta;
                }
            }
        }
        previous = chosen;

        for (int ch = 0; ch < channels; ++ch)
        {
            const float* d = input.getReadPointer (ch);
            float* o = out.getWritePointer (ch);
            for (int i = 0; i < frame && outPos + i < outLength; ++i)
                o[outPos + i] += at (d, n, chosen + i) * window[(size_t) i];
        }
        for (int i = 0; i < frame && outPos + i < outLength; ++i)
            norm[(size_t) (outPos + i)] += window[(size_t) i];
    }

    for (int ch = 0; ch < channels; ++ch)
    {
        float* o = out.getWritePointer (ch);
        for (int i = 0; i < outLength; ++i)
            if (norm[(size_t) i] > 1.0e-3f)
                o[i] /= norm[(size_t) i];
    }
    return out;
}

juce::AudioBuffer<float> pitchShift (const juce::AudioBuffer<float>& input, double semitones, double sr)
{
    const double factor = std::exp2 (semitones / 12.0);
    // Stretch longer by the factor, then play it back faster by the same factor.
    const auto longer = timeStretch (input, factor, sr);
    auto out = resample (longer, (double) input.getNumSamples() / juce::jmax (1, longer.getNumSamples()));
    if (out.getNumSamples() != input.getNumSamples())
        out.setSize (out.getNumChannels(), input.getNumSamples(), true, true);
    return out;
}
} // namespace take::stretch
