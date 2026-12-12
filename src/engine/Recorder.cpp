#include "engine/Recorder.h"

namespace take
{
class Recorder::Writer : public juce::Thread
{
public:
    explicit Writer (Recorder& r) : juce::Thread ("TAKE recorder"), owner (r) {}

    void run() override
    {
        while (! threadShouldExit())
        {
            owner.drain();
            wait (15);
        }
    }

private:
    Recorder& owner;
};

Recorder::Recorder() = default;

Recorder::~Recorder()
{
    if (active.load())
        stop();
}

juce::String Recorder::start (std::vector<Target> newTargets, double sampleRate, double fifoSeconds)
{
    if (active.load())
        return "Already recording.";
    if (newTargets.empty())
        return "Arm a track first (R on its header).";

    targets = std::move (newTargets);
    rate = sampleRate;
    channelMap.clear();
    writers.clear();

    juce::WavAudioFormat wav;
    for (auto& t : targets)
    {
        t.numChannels = juce::jlimit (1, 2, t.numChannels);
        t.firstChannel = juce::jlimit (0, maxInputs - t.numChannels, t.firstChannel);
        for (int c = 0; c < t.numChannels; ++c)
            channelMap.push_back (t.firstChannel + c);

        t.file.getParentDirectory().createDirectory();
        t.file.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (t.file);
        if (! static_cast<juce::FileOutputStream*> (out.get())->openedOk())
        {
            writers.clear();
            return "Could not write " + t.file.getFileName() + ".";
        }
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions()
                                                    .withSampleRate (sampleRate)
                                                    .withNumChannels (t.numChannels)
                                                    .withBitsPerSample (24));
        if (writer == nullptr)
        {
            writers.clear();
            return "Could not write " + t.file.getFileName() + ".";
        }
        writers.push_back (std::move (writer));
    }

    const int capacity = juce::jmax (4096, (int) (fifoSeconds * sampleRate));
    fifo = std::make_unique<juce::AbstractFifo> (capacity);
    ring.setSize ((int) channelMap.size(), capacity);
    ring.clear();

    numMarkers.store (0);
    streamFrames.store (0);
    droppedFrames.store (0);
    writtenFrames.store (0);
    nextSongPos = -1;

    writerThread = std::make_unique<Writer> (*this);
    writerThread->startThread();
    active.store (true);
    return {};
}

void Recorder::capture (const float* const* inputs, int numInputs, int offset, int n, std::int64_t songPos) noexcept
{
    if (! active.load() || n <= 0)
        return;
    inCapture.store (true);
    if (! active.load())
    {
        inCapture.store (false);
        return;
    }

    const auto index = streamFrames.load();
    if (songPos != nextSongPos)
    {
        const int m = numMarkers.load();
        if (m < maxMarkers)
        {
            markers[(size_t) m] = { index, songPos };
            numMarkers.store (m + 1);
        }
    }

    const auto scope = fifo->write (n);
    const int written = scope.blockSize1 + scope.blockSize2;
    for (int c = 0; c < ring.getNumChannels(); ++c)
    {
        const int device = channelMap[(size_t) c];
        const float* in = (device < numInputs && inputs != nullptr && inputs[device] != nullptr) ? inputs[device] + offset : nullptr;
        auto* dest = ring.getWritePointer (c);
        if (in != nullptr)
        {
            if (scope.blockSize1 > 0)
                juce::FloatVectorOperations::copy (dest + scope.startIndex1, in, scope.blockSize1);
            if (scope.blockSize2 > 0)
                juce::FloatVectorOperations::copy (dest + scope.startIndex2, in + scope.blockSize1, scope.blockSize2);
        }
        else
        {
            if (scope.blockSize1 > 0)
                juce::FloatVectorOperations::clear (dest + scope.startIndex1, scope.blockSize1);
            if (scope.blockSize2 > 0)
                juce::FloatVectorOperations::clear (dest + scope.startIndex2, scope.blockSize2);
        }
    }

    streamFrames.store (index + written);
    if (written < n)
        droppedFrames.store (droppedFrames.load() + (n - written));
    // After a drop the stream jumps in song time: the next capture notes it.
    nextSongPos = written < n ? -1 : songPos + n;
    inCapture.store (false);
}

void Recorder::drain()
{
    if (fifo == nullptr)
        return;
    for (;;)
    {
        const int ready = fifo->getNumReady();
        if (ready <= 0)
            return;
        const auto scope = fifo->read (ready);
        auto writeRange = [this] (int start, int size)
        {
            if (size <= 0)
                return;
            int ringChannel = 0;
            for (size_t t = 0; t < targets.size(); ++t)
            {
                const float* chans[2] = { nullptr, nullptr };
                for (int c = 0; c < targets[t].numChannels; ++c)
                    chans[c] = ring.getReadPointer (ringChannel + c, start);
                ringChannel += targets[t].numChannels;
                writers[t]->writeFromFloatArrays (chans, targets[t].numChannels, size);
            }
            writtenFrames.store (writtenFrames.load() + size);
        };
        writeRange (scope.startIndex1, scope.blockSize1);
        writeRange (scope.startIndex2, scope.blockSize2);
    }
}

Recorder::Captured Recorder::stop()
{
    Captured result;
    if (! active.load())
        return result;

    active.store (false);
    // Let a capture that is running finish (an audio callback lasts a few milliseconds).
    for (int i = 0; i < 200 && inCapture.load(); ++i)
        juce::Thread::sleep (1);

    writerThread->stopThread (2000);
    writerThread.reset();
    drain();
    for (auto& w : writers)
        w->flush();
    writers.clear();

    result.targets = targets;
    result.frames = writtenFrames.load();
    result.dropped = droppedFrames.load();
    result.sampleRate = rate;
    for (int m = 0; m < numMarkers.load(); ++m)
        result.markers.push_back (markers[(size_t) m]);

    fifo.reset();
    ring.setSize (0, 0);
    return result;
}
} // namespace take
