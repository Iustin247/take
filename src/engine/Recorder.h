#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

// Recording (spec section 4): the audio thread copies input into a lock-free FIFO; a writer thread
// writes it to WAV files. The audio thread also notes where the song position jumps (a loop wraps),
// so each pass can become a take afterwards.
namespace take
{
class Recorder
{
public:
    static constexpr int maxInputs = 8;

    struct Target
    {
        juce::String trackId;
        int firstChannel = 0;      // device input channel, 0-based
        int numChannels = 1;       // 1 or 2
        juce::File file;
    };

    // Where stream sample `index` (counted from the first recorded sample) was in the song.
    struct Marker
    {
        std::int64_t index = 0;
        std::int64_t songSample = 0;
    };

    struct Captured
    {
        std::vector<Target> targets;
        std::vector<Marker> markers;
        std::int64_t frames = 0;      // samples written to each file
        std::int64_t dropped = 0;     // samples lost because the writer fell behind
        double sampleRate = 48000.0;
        juce::String error;
    };

    Recorder();
    ~Recorder();

    // ---- message thread ------------------------------------------------------------------------------
    // Opens the files, allocates the FIFO (fifoSeconds long) and starts the writer thread.
    // Capturing starts with the next played block. Returns an error message, or empty.
    juce::String start (std::vector<Target> targets, double sampleRate, double fifoSeconds = 10.0);

    // Stops capturing, writes what is left, closes the files.
    Captured stop();

    bool isActive() const noexcept { return active.load(); }
    std::int64_t framesCaptured() const noexcept { return streamFrames.load(); }

    // ---- audio thread --------------------------------------------------------------------------------
    // Called for every played stretch of samples: inputs[ch][offset .. offset + n) at song sample songPos.
    void capture (const float* const* inputs, int numInputs, int offset, int n, std::int64_t songPos) noexcept;

private:
    class Writer;
    void drain();

    std::vector<Target> targets;
    std::vector<int> channelMap;                 // FIFO channel -> device input channel
    std::vector<std::unique_ptr<juce::AudioFormatWriter>> writers;
    std::unique_ptr<juce::AbstractFifo> fifo;
    juce::AudioBuffer<float> ring;
    std::unique_ptr<Writer> writerThread;
    double rate = 48000.0;

    std::atomic<bool> active { false };
    std::atomic<bool> inCapture { false };
    std::atomic<std::int64_t> streamFrames { 0 }, droppedFrames { 0 }, writtenFrames { 0 };

    static constexpr int maxMarkers = 4096;
    std::array<Marker, maxMarkers> markers {};
    std::atomic<int> numMarkers { 0 };
    std::int64_t nextSongPos = -1;               // audio thread: where the stream continues without a jump
};
} // namespace take
