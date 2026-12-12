#include "engine/OfflineRenderer.h"
#include "assets/AssetPool.h"
#include "engine/Engine.h"

namespace take
{
RenderResult renderProject (const juce::ValueTree& project, const AssetPool& assets, const RenderRequest& request)
{
    RenderResult result;
    result.sampleRate = request.sampleRate;

    Engine engine;
    engine.prepare (request.sampleRate, juce::jmax (16, request.blockSize));
    PlanOptions options;
    options.ignoreLoop = true;
    engine.update (project, assets, options);

    const auto tempo = TempoMap::fromProject (project);
    const Tick endTick = request.end >= 0 ? request.end : projectEndTick (project);
    const auto startSample = tempo.ticksToSamples (std::max<Tick> (0, request.start), request.sampleRate);
    const auto endSample = std::max (startSample, tempo.ticksToSamples (endTick, request.sampleRate));
    const auto tailMax = (std::int64_t) (request.maxTailSeconds * request.sampleRate);
    const auto bodyLength = endSample - startSample;

    // Room for the body and the longest tail; trimmed at the end.
    juce::AudioBuffer<float> audio (2, (int) (bodyLength + tailMax));
    audio.clear();

    engine.setPosition (startSample);
    engine.play();

    const int block = juce::jmax (16, request.blockSize);
    std::int64_t written = 0;

    // The body: the transport runs.
    while (written < bodyLength)
    {
        const int n = (int) std::min<std::int64_t> (block, bodyLength - written);
        float* outs[2] = { audio.getWritePointer (0) + written, audio.getWritePointer (1) + written };
        engine.process (outs, 2, n);
        written += n;

        if (request.progress && ! request.progress ((double) written / (double) juce::jmax<std::int64_t> (1, bodyLength)))
        {
            result.cancelled = true;
            audio.setSize (2, (int) written, true);
            result.audio = std::move (audio);
            return result;
        }
    }

    // The tail: the transport stops (notes release) and we keep rendering until it is quiet. Quiet is
    // judged in fixed chunks, so the length never depends on the block size.
    engine.stop();
    constexpr int chunk = 1024;
    std::int64_t tail = 0;
    int quietBlocks = 0;
    while (tail < tailMax && quietBlocks < 4)
    {
        const int n = (int) std::min<std::int64_t> (chunk, tailMax - tail);
        float* outs[2] = { audio.getWritePointer (0) + written, audio.getWritePointer (1) + written };
        engine.process (outs, 2, n);
        const float peak = juce::jmax (audio.getMagnitude (0, (int) written, n), audio.getMagnitude (1, (int) written, n));
        quietBlocks = peak < 1.0e-5f ? quietBlocks + 1 : 0;
        written += n;
        tail += n;
    }

    audio.setSize (2, (int) written, true);
    result.audio = std::move (audio);
    return result;
}

juce::Result writeWav24 (const juce::AudioBuffer<float>& audio, double sampleRate, const juce::File& file)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk())
        return juce::Result::fail ("Could not write " + file.getFullPathName() + ".");

    juce::WavAudioFormat wav;
    const auto options = juce::AudioFormatWriterOptions()
                             .withSampleRate (sampleRate)
                             .withNumChannels (audio.getNumChannels())
                             .withBitsPerSample (24);
    auto writer = wav.createWriterFor (stream, options);
    if (writer == nullptr)
        return juce::Result::fail ("Could not make a WAV writer for " + file.getFileName() + ".");

    if (! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
        return juce::Result::fail ("Could not write all of " + file.getFileName() + ".");

    writer.reset();   // flushes and finishes the header
    return juce::Result::ok();
}

juce::Result bounceToWav (const juce::ValueTree& project, const AssetPool& assets, const juce::File& file, RenderRequest request)
{
    request.sampleRate = 48000.0;
    const auto result = renderProject (project, assets, request);
    if (result.cancelled)
        return juce::Result::fail ("The bounce was stopped.");
    return writeWav24 (result.audio, result.sampleRate, file);
}
} // namespace take
