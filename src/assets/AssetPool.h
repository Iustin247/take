#pragma once

#include "assets/Peaks.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <map>
#include <memory>

namespace take
{
// One decoded piece of audio, shared read-only between the message thread (drawing) and the audio
// thread (playback). It never changes after it is made; processing audio makes a new asset.
struct AudioAsset
{
    juce::String id;
    juce::AudioBuffer<float> audio;
    double sampleRate = 48000.0;
    Peaks peaks;

    int numChannels() const noexcept { return audio.getNumChannels(); }
    std::int64_t numSamples() const noexcept { return audio.getNumSamples(); }
    double lengthSeconds() const noexcept { return sampleRate > 0.0 ? (double) numSamples() / sampleRate : 0.0; }

    // The sample at a fractional position (cubic interpolation, exact at whole positions).
    // Outside the audio it is silence. Playback, bounce and auditioning all read through this.
    float sampleAt (int channel, double position) const noexcept;

    Peaks::Range peakRange (int channel, std::int64_t start, std::int64_t end) const { return peaks.get (audio, channel, start, end); }
};

class AssetPool
{
public:
    // Makes an asset from audio in memory (builds its peaks).
    static std::shared_ptr<AudioAsset> fromBuffer (const juce::String& id, juce::AudioBuffer<float> audio, double sampleRate);

    // Decodes WAV, AIFF, FLAC, Ogg Vorbis or MP3.
    static std::shared_ptr<AudioAsset> decodeFile (const juce::String& id, const juce::File& file, juce::String& error);

    void add (std::shared_ptr<const AudioAsset> asset);
    std::shared_ptr<const AudioAsset> get (const juce::String& id) const;
    bool contains (const juce::String& id) const { return assets.count (id) > 0; }
    void clear() { assets.clear(); }
    size_t size() const noexcept { return assets.size(); }

    // Decodes every ASSET of a project from its audio folder that is not loaded yet. Returns the
    // problems, in plain words.
    juce::StringArray loadProjectAssets (const juce::ValueTree& project, const juce::File& audioFolder);

private:
    std::map<juce::String, std::shared_ptr<const AudioAsset>> assets;
};
} // namespace take
