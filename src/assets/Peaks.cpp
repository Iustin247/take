#include "assets/Peaks.h"

#include <algorithm>

namespace take
{
namespace
{
    Peaks::Range combine (Peaks::Range a, Peaks::Range b, bool aEmpty) noexcept
    {
        if (aEmpty)
            return b;
        return { std::min (a.min, b.min), std::max (a.max, b.max) };
    }
} // namespace

std::int64_t Peaks::bucketSize (int level) const noexcept
{
    std::int64_t size = baseBucket;
    for (int i = 0; i < level; ++i)
        size *= levelFactor;
    return size;
}

void Peaks::build (const juce::AudioBuffer<float>& audio)
{
    levels.clear();
    numSamples = audio.getNumSamples();
    const int channels = audio.getNumChannels();

    // Level 0 straight from the audio.
    {
        const auto buckets = (size_t) ((numSamples + baseBucket - 1) / baseBucket);
        std::vector<std::vector<Range>> level ((size_t) channels, std::vector<Range> (buckets));
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* data = audio.getReadPointer (ch);
            for (size_t b = 0; b < buckets; ++b)
            {
                const auto from = (std::int64_t) b * baseBucket;
                const auto to = std::min<std::int64_t> (numSamples, from + baseBucket);
                Range r { data[from], data[from] };
                for (auto i = from + 1; i < to; ++i)
                {
                    r.min = std::min (r.min, data[i]);
                    r.max = std::max (r.max, data[i]);
                }
                level[(size_t) ch][b] = r;
            }
        }
        levels.push_back (std::move (level));
    }

    // Each further level combines levelFactor buckets of the one below.
    while (levels.back().empty() == false && levels.back()[0].size() > (size_t) levelFactor)
    {
        const auto& below = levels.back();
        const auto belowCount = below[0].size();
        const auto buckets = (belowCount + levelFactor - 1) / levelFactor;
        std::vector<std::vector<Range>> level ((size_t) channels, std::vector<Range> (buckets));
        for (int ch = 0; ch < channels; ++ch)
        {
            for (size_t b = 0; b < buckets; ++b)
            {
                Range r = below[(size_t) ch][b * levelFactor];
                for (size_t i = b * levelFactor + 1; i < std::min (belowCount, (b + 1) * levelFactor); ++i)
                    r = combine (r, below[(size_t) ch][i], false);
                level[(size_t) ch][b] = r;
            }
        }
        levels.push_back (std::move (level));
    }
}

Peaks::Range Peaks::get (const juce::AudioBuffer<float>& audio, int channel, std::int64_t start, std::int64_t end) const
{
    start = std::max<std::int64_t> (0, start);
    end = std::min<std::int64_t> ({ end, numSamples, (std::int64_t) audio.getNumSamples() });
    if (end <= start || channel < 0 || channel >= audio.getNumChannels())
        return {};
    return query (audio, channel, numLevels() - 1, start, end);
}

Peaks::Range Peaks::query (const juce::AudioBuffer<float>& audio, int channel, int level, std::int64_t start, std::int64_t end) const
{
    if (level < 0 || levels.empty())
    {
        const float* data = audio.getReadPointer (channel);
        Range r { data[start], data[start] };
        for (auto i = start + 1; i < end; ++i)
        {
            r.min = std::min (r.min, data[i]);
            r.max = std::max (r.max, data[i]);
        }
        return r;
    }

    const auto size = bucketSize (level);
    const auto firstWhole = (start + size - 1) / size;
    // A bucket counts as whole if it is full, or if it is the last bucket and the range reaches the end.
    auto lastWhole = end / size;
    if (end == numSamples)
        lastWhole = (end + size - 1) / size;

    if (firstWhole >= lastWhole)
        return query (audio, channel, level - 1, start, end);

    Range result;
    bool empty = true;
    if (start < firstWhole * size)
    {
        result = query (audio, channel, level - 1, start, firstWhole * size);
        empty = false;
    }

    const auto& buckets = levels[(size_t) level][(size_t) channel];
    for (auto b = firstWhole; b < lastWhole; ++b)
    {
        result = combine (result, buckets[(size_t) b], empty);
        empty = false;
    }

    const auto wholeEnd = std::min (lastWhole * size, numSamples);
    if (wholeEnd < end)
        result = combine (result, query (audio, channel, level - 1, wholeEnd, end), empty);

    return result;
}
} // namespace take
