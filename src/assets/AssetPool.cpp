#include "assets/AssetPool.h"
#include "core/Doc.h"
#include "core/ProjectIO.h"

#include <cmath>

namespace take
{
float AudioAsset::sampleAt (int channel, double position) const noexcept
{
    const auto n = audio.getNumSamples();
    if (channel < 0 || channel >= audio.getNumChannels() || ! (position > -1.0) || position >= (double) n)
        return 0.0f;

    const double floorPos = std::floor (position);
    const auto i = (std::int64_t) floorPos;
    const float frac = (float) (position - floorPos);
    const float* d = audio.getReadPointer (channel);

    auto at = [d, n] (std::int64_t k) noexcept { return (k >= 0 && k < n) ? d[k] : 0.0f; };

    const float y1 = at (i);
    if (frac == 0.0f)
        return y1;

    const float y0 = at (i - 1), y2 = at (i + 1), y3 = at (i + 2);
    // Catmull-Rom
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * frac + c2) * frac + c1) * frac + y1;
}

std::shared_ptr<AudioAsset> AssetPool::fromBuffer (const juce::String& id, juce::AudioBuffer<float> audio, double sampleRate)
{
    auto asset = std::make_shared<AudioAsset>();
    asset->id = id;
    asset->audio = std::move (audio);
    asset->sampleRate = sampleRate;
    asset->peaks.build (asset->audio);
    return asset;
}

std::shared_ptr<AudioAsset> AssetPool::decodeFile (const juce::String& id, const juce::File& file, juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
    {
        error = "Could not read " + file.getFileName() + " as audio.";
        return {};
    }

    constexpr juce::int64 maxSamples = (juce::int64) 48000 * 60 * 60;   // an hour at 48 kHz
    if (reader->lengthInSamples <= 0 || reader->lengthInSamples > maxSamples || reader->numChannels < 1 || reader->numChannels > 8)
    {
        error = file.getFileName() + " is empty or too long.";
        return {};
    }

    const int channels = juce::jmin (2, (int) reader->numChannels);
    juce::AudioBuffer<float> audio (channels, (int) reader->lengthInSamples);
    if (! reader->read (&audio, 0, (int) reader->lengthInSamples, 0, true, channels > 1))
    {
        error = "Could not read all of " + file.getFileName() + ".";
        return {};
    }

    return fromBuffer (id, std::move (audio), reader->sampleRate);
}

void AssetPool::add (std::shared_ptr<const AudioAsset> asset)
{
    if (asset != nullptr)
        assets[asset->id] = std::move (asset);
}

std::shared_ptr<const AudioAsset> AssetPool::get (const juce::String& id) const
{
    const auto it = assets.find (id);
    return it != assets.end() ? it->second : nullptr;
}

juce::StringArray AssetPool::loadProjectAssets (const juce::ValueTree& project, const juce::File& audioFolder)
{
    juce::StringArray problems;
    for (const auto& node : doc::container (project, ids::ASSETS))
    {
        const auto id = node.getProperty (ids::id).toString();
        if (id.isEmpty() || contains (id))
            continue;

        const auto name = node.getProperty (ids::file).toString();
        if (! io::isSafeAssetFileName (name))
        {
            problems.add ("An audio file has an unusable name.");
            continue;
        }

        juce::String error;
        if (auto asset = decodeFile (id, audioFolder.getChildFile (name), error))
            add (asset);
        else
            problems.add (error);
    }
    return problems;
}
} // namespace take
