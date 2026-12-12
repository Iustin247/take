#include "engine/Analysis.h"

#include <cmath>

namespace take::analysis
{
namespace
{
    constexpr int hop = 256;

    // Energy of the sample-to-sample change per hop: rises sharply at hits and plucks, and ignores
    // slow swells and low hum better than plain level.
    std::vector<double> onsetEnergy (const juce::AudioBuffer<float>& audio)
    {
        const int n = audio.getNumSamples();
        const int frames = n / hop;
        std::vector<double> energy ((size_t) frames, 0.0);
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            const float* d = audio.getReadPointer (ch);
            for (int f = 0; f < frames; ++f)
            {
                double sum = 0.0;
                for (int i = f * hop + 1; i < (f + 1) * hop; ++i)
                {
                    const double diff = (double) d[i] - d[i - 1];
                    sum += diff * diff;
                }
                energy[(size_t) f] += sum;
            }
        }
        for (auto& e : energy)
            e = std::sqrt (e / hop);
        return energy;
    }
} // namespace

float peak (const juce::AudioBuffer<float>& audio)
{
    float p = 0.0f;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        p = std::max (p, audio.getMagnitude (ch, 0, audio.getNumSamples()));
    return p;
}

std::vector<std::int64_t> transients (const juce::AudioBuffer<float>& audio, double sr, double sensitivity)
{
    std::vector<std::int64_t> onsets;
    const auto energy = onsetEnergy (audio);
    if (energy.size() < 4)
        return onsets;

    double maxEnergy = 0.0;
    for (double e : energy)
        maxEnergy = std::max (maxEnergy, e);
    if (maxEnergy <= 1.0e-9)
        return onsets;

    sensitivity = juce::jlimit (0.0, 1.0, sensitivity);
    const double floorLevel = maxEnergy * std::pow (10.0, -(1.0 + 2.5 * sensitivity));   // ignore near-silence
    const double ratio = 3.0 - 1.8 * sensitivity;                                         // how sharp a rise counts
    const auto minGap = (std::int64_t) (0.07 * sr);

    double slow = energy[0];
    std::int64_t last = -minGap;
    for (size_t f = 1; f < energy.size(); ++f)
    {
        const double e = energy[f];
        const bool rising = e > floorLevel && e > slow * ratio && e > energy[f - 1];
        const auto position = (std::int64_t) f * hop;
        if (rising && position - last >= minGap)
        {
            // Step back to where the rise began.
            auto start = position;
            if (f > 0 && energy[f - 1] < e * 0.5)
                start = (std::int64_t) (f - 1) * hop + hop / 2;
            onsets.push_back (start);
            last = position;
        }
        slow = slow * 0.85 + e * 0.15;
    }
    return onsets;
}

std::vector<Range> silences (const juce::AudioBuffer<float>& audio, double sr, double thresholdDb, double minSeconds)
{
    std::vector<Range> result;
    const int window = juce::jmax (1, (int) (0.01 * sr));
    const int n = audio.getNumSamples();
    const double threshold = std::pow (10.0, thresholdDb / 20.0);
    const auto minLength = (std::int64_t) (minSeconds * sr);

    std::int64_t silentStart = -1;
    for (int w = 0; w < n; w += window)
    {
        const int len = juce::jmin (window, n - w);
        double sum = 0.0;
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            const float* d = audio.getReadPointer (ch, w);
            for (int i = 0; i < len; ++i)
                sum += (double) d[i] * d[i];
        }
        const double rms = std::sqrt (sum / (double) juce::jmax (1, len * audio.getNumChannels()));
        if (rms < threshold)
        {
            if (silentStart < 0)
                silentStart = w;
        }
        else if (silentStart >= 0)
        {
            if (w - silentStart >= minLength)
                result.push_back ({ silentStart, w });
            silentStart = -1;
        }
    }
    if (silentStart >= 0 && n - silentStart >= minLength)
        result.push_back ({ silentStart, n });
    return result;
}

double tempo (const juce::AudioBuffer<float>& audio, double sr)
{
    // Rises of the onset energy, then the beat period that best repeats them.
    const auto energy = onsetEnergy (audio);
    if (energy.size() < 64)
        return 0.0;
    // Only real onsets count: a rise of at least a tenth of the loudest level. A steady tone's tiny
    // frame-to-frame wobbles must not look like a beat.
    double maxEnergy = 0.0;
    for (double e : energy)
        maxEnergy = std::max (maxEnergy, e);
    std::vector<double> rise (energy.size(), 0.0);
    int onsets = 0;
    for (size_t f = 1; f < energy.size(); ++f)
    {
        const double r = energy[f] - energy[f - 1];
        if (r >= 0.1 * maxEnergy)
        {
            rise[f] = r;
            ++onsets;
        }
    }
    if (onsets < 4)
        return 0.0;

    const double framesPerSecond = sr / hop;
    double best = 0.0, bestBpm = 0.0, total = 0.0;
    for (double r : rise)
        total += r * r;
    if (total <= 1.0e-12)
        return 0.0;

    for (double bpm = 60.0; bpm <= 180.0; bpm += 0.25)
    {
        const double lag = framesPerSecond * 60.0 / bpm;
        double score = 0.0;
        // The beat and its double both count, which favours the main pulse over its half.
        for (double multiple : { 1.0, 2.0 })
        {
            const double l = lag * multiple;
            const auto whole = (size_t) l;
            const double frac = l - (double) whole;
            for (size_t f = 0; f + whole + 1 < rise.size(); ++f)
                score += rise[f] * (rise[f + whole] * (1.0 - frac) + rise[f + whole + 1] * frac) / multiple;
        }
        if (score > best)
        {
            best = score;
            bestBpm = bpm;
        }
    }
    return best / total > 0.05 ? bestBpm : 0.0;
}
} // namespace take::analysis
