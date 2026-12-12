#pragma once

#include "assets/AssetPool.h"
#include "core/Doc.h"
#include "core/Patch.h"
#include "core/Project.h"
#include "engine/Engine.h"

#include <functional>

namespace take::test
{
// Adds a PATCH copied from a factory sound and returns its id.
inline juce::String addFactoryPatch (Project& project, const juce::String& factoryName)
{
    const auto* sound = findFactorySound (factoryName);
    jassert (sound != nullptr);
    const auto id = project.newId ('p');
    doc::container (project.state(), ids::PATCHES).appendChild (patchToTree (*sound, id), nullptr);
    return id;
}

// Adds a custom PATCH and returns its id.
inline juce::String addPatch (Project& project, const Patch& patch)
{
    const auto id = project.newId ('p');
    doc::container (project.state(), ids::PATCHES).appendChild (patchToTree (patch, id), nullptr);
    return id;
}

// Makes a mono asset from a function of the sample index, adds it to the pool and the project.
inline juce::String addGeneratedAsset (Project& project, AssetPool& pool, std::int64_t length, double sampleRate,
                                       const std::function<float (std::int64_t)>& fn)
{
    juce::AudioBuffer<float> audio (1, (int) length);
    for (std::int64_t i = 0; i < length; ++i)
        audio.setSample (0, (int) i, fn (i));
    auto node = doc::addAsset (project, "generated.wav", 1, sampleRate, length);
    const auto id = node.getProperty (ids::id).toString();
    pool.add (AssetPool::fromBuffer (id, std::move (audio), sampleRate));
    return id;
}

// An audio region on its own track, playing an asset from its start.
inline juce::ValueTree addAudioRegion (Project& project, juce::ValueTree track, const juce::String& assetId, Tick start, Tick length)
{
    auto clip = doc::addClip (project, track, start, length);
    auto take = doc::addTake (project, clip, "Take 1", "recorded");
    take.setProperty (ids::asset, assetId, nullptr);
    return clip;
}

// Runs an engine for `samples` samples in blocks of `block`, returning what it played.
inline juce::AudioBuffer<float> runEngine (Engine& engine, std::int64_t samples, int block)
{
    juce::AudioBuffer<float> out (2, (int) samples);
    out.clear();
    for (std::int64_t done = 0; done < samples;)
    {
        const int n = (int) std::min<std::int64_t> (block, samples - done);
        float* outs[2] = { out.getWritePointer (0) + done, out.getWritePointer (1) + done };
        engine.process (outs, 2, n);
        done += n;
    }
    return out;
}

inline bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        if (std::memcmp (a.getReadPointer (ch), b.getReadPointer (ch), sizeof (float) * (size_t) a.getNumSamples()) != 0)
            return false;
    return true;
}

inline double rms (const juce::AudioBuffer<float>& audio, int channel, std::int64_t from, std::int64_t to)
{
    from = std::max<std::int64_t> (0, from);
    to = std::min<std::int64_t> (audio.getNumSamples(), to);
    if (to <= from)
        return 0.0;
    double sum = 0.0;
    const float* d = audio.getReadPointer (channel);
    for (auto i = from; i < to; ++i)
        sum += (double) d[i] * d[i];
    return std::sqrt (sum / (double) (to - from));
}
} // namespace take::test
