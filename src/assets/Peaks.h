#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <cstdint>
#include <vector>

namespace take
{
// Real min/max peaks of a piece of audio, kept at several zoom levels (32, 256, 2048, ... samples per
// bucket). A query over any sample range is exact: whole buckets come from the levels, and the
// ragged edges are read from the audio itself. Waveforms are drawn from these.
class Peaks
{
public:
    struct Range
    {
        float min = 0.0f;
        float max = 0.0f;
    };

    static constexpr int baseBucket = 32;
    static constexpr int levelFactor = 8;

    void build (const juce::AudioBuffer<float>& audio);

    int numLevels() const noexcept { return (int) levels.size(); }
    std::int64_t bucketSize (int level) const noexcept;

    // Exact min and max of channel `channel` over samples [start, end) of `audio` (the same buffer
    // the peaks were built from). An empty range gives {0, 0}.
    Range get (const juce::AudioBuffer<float>& audio, int channel, std::int64_t start, std::int64_t end) const;

private:
    Range query (const juce::AudioBuffer<float>& audio, int channel, int level, std::int64_t start, std::int64_t end) const;

    // levels[level][channel][bucket]
    std::vector<std::vector<std::vector<Range>>> levels;
    std::int64_t numSamples = 0;
};
} // namespace take
