#pragma once

#include "engine/Effects.h"
#include "engine/FxChain.h"
#include "engine/RenderPlan.h"
#include "engine/Synth.h"

#include <atomic>
#include <map>

namespace take
{
// Mixer settings, written by the message thread and read by the audio thread (spec section 4).
struct TrackSettings
{
    std::atomic<float> gainDb { 0.0f };
    std::atomic<float> pan { 0.0f };
    std::atomic<bool> audible { true };
    std::atomic<float> eqLow { 0.0f }, eqMid { 0.0f }, eqHigh { 0.0f };
    std::atomic<bool> compOn { false };
    std::atomic<float> compThresh { -18.0f };
    std::atomic<float> delayMix { 0.0f }, delayFb { 0.35f };
    std::atomic<float> reverbSend { 0.0f }, echoSend { 0.0f };
};

// One track's sound: its voices, effects and level. Cached by track id, so voices carry on when a new
// plan arrives. Made on the message thread; after that only the audio thread touches its state.
class TrackProcessor
{
public:
    static constexpr int maxVoices = 32;

    TrackProcessor (double sampleRate, int maxBlockSize);

    TrackSettings settings;

    ~TrackProcessor();

    // ---- message thread
    // Makes the tempo delay's memory the first time the delay is turned up.
    void ensureDelayMemory();

    // The track's plugins: a new chain when the effects change, else new parameter values.
    void syncPlugins (const FxLayout& layout);
    // Frees chains the audio thread has let go of.
    void collectGarbage();
    int numPluginSlots() const noexcept { return latestChain != nullptr ? latestChain->size() : 0; }

    // ---- audio thread
    void beginBlock (int numSamples) noexcept;

    // A new plan arrived. While playing: keep notes that still exist and span the playhead,
    // release the rest, start notes that now span the playhead.
    void adoptPlan (const TrackPlan& plan, std::int64_t position, bool playing) noexcept;

    // After a jump (seek, loop wrap, start of playback): release everything, then start the notes
    // that span the new position.
    void jumpTo (const TrackPlan& plan, std::int64_t position) noexcept;

    void releaseAll() noexcept;   // not the notes held on a keyboard

    // ---- live playing from a MIDI keyboard (audio thread) ----------------------------------------------
    static constexpr std::uint64_t liveBit = 1ull << 63;
    void liveNoteOn (int pitch, float velocity) noexcept;
    void liveNoteOff (int pitch) noexcept;
    void liveSustain (bool down) noexcept;
    void liveExpression (float bendSemitones, float modWheel) noexcept;
    void releaseLive() noexcept;
    int liveVoices() const noexcept;

    // ---- the live grid (any thread). Launching is never saved.
    // Plays plan.cells[index] from song sample `start` (the track's arrangement is silent meanwhile).
    void launchCell (int index, std::int64_t start) noexcept { cellStop.store (-1); cellIndex.store (index); cellStart.store (start); }
    // Stops at song sample `at` (audio stops right there); then the arrangement plays again.
    void stopCell (std::int64_t at) noexcept { cellStop.store (at); }
    void clearCell() noexcept { cellIndex.store (-1); cellStart.store (-1); cellStop.store (-1); }
    int launchedCell() const noexcept { return cellIndex.load(); }
    std::int64_t cellStartSample() const noexcept { return cellStart.load(); }
    std::int64_t cellStopSample() const noexcept { return cellStop.load(); }

    // Renders this track's instrument or audio for song samples [position, position + length) into
    // its buffer at offset.
    void renderPlaying (const TrackPlan& plan, std::int64_t position, int offset, int length) noexcept;

    // Transport stopped: only voices ringing out.
    void renderStopped (int offset, int length) noexcept;

    struct Outputs
    {
        float* left;
        float* right;
        float* reverbLeft;
        float* reverbRight;
        float* echoLeft;
        float* echoRight;
    };

    // Runs EQ, compressor, delay, plugins, automation, level and pan over the block and adds the result to
    // the outputs. songPosition: where the block starts, for automation.
    void finish (const TrackPlan& plan, std::int64_t songPosition, int numSamples, int delaySamples, const Outputs& out) noexcept;

    float* left() noexcept { return buffer.getWritePointer (0); }
    float* right() noexcept { return buffer.getWritePointer (1); }

    // Meters: the block peak after the fader, read by the UI.
    std::atomic<float> peakLeft { 0.0f }, peakRight { 0.0f };

    // ---- tests (not real-time)
    struct VoiceInfo
    {
        std::uint64_t uid;
        bool released;
        std::int64_t age;
    };
    std::vector<VoiceInfo> voiceSnapshot() const;

private:
    void startNote (const NoteEvent& e, std::int64_t position) noexcept;
    void renderVoices (int offset, int length) noexcept;
    void renderAudio (const TrackPlan& plan, std::int64_t position, int offset, int length) noexcept;
    void renderSegment (const TrackPlan& plan, std::int64_t position, int offset, int length) noexcept;
    std::atomic<int> cellIndex { -1 };
    std::atomic<std::int64_t> cellStart { -1 }, cellStop { -1 };
    int activeCell = -1;                    // audio thread
    std::int64_t activeStart = -1;
    Voice& freeVoice() noexcept;
    bool isSounding (std::uint64_t uid) const noexcept;
    void chase (const TrackPlan& plan, std::int64_t position) noexcept;

    double sr;
    juce::AudioBuffer<float> buffer;
    std::array<Voice, maxVoices> voices;
    std::array<PatchParams, kMaxRows> params {};
    std::array<SamplerConfig, kMaxRows> samplers {};   // copied from the plan, so voices never point into one
    TrackKind liveKind = TrackKind::Midi;
    int liveRows = 1;
    std::array<int, kMaxRows> liveRowPitch {};
    bool sustainDown = false;
    std::array<bool, 128> sustained {};
    float bend = 0.0f, mod = 0.0f;
    size_t cursor = 0;
    float lastPitch = -1.0f;

    Eq3 eq;
    Compressor comp;
    TempoDelay delay;
    std::unique_ptr<DelayMemory> delayStorage;        // owned on the message thread
    std::atomic<DelayMemory*> delayMemory { nullptr };

    // Plugins: the message thread hands over a chain through `pendingChain`; the audio thread puts the one
    // it stops using into `retired`, and the message thread frees it.
    std::atomic<FxChain*> pendingChain { nullptr };
    FxChain* activeChain = nullptr;                     // audio thread
    FxChain* latestChain = nullptr;                     // message thread: the newest one made
    juce::AbstractFifo retiredFifo { 16 };
    std::array<FxChain*, 16> retired {};
    std::array<float, kMaxFxSlots * 3> overrides {};

    dsp::Smoothed gainSmooth, panSmooth, reverbSmooth, echoSmooth;
    float panUsed = 2.0f, panL = 1.0f, panR = 1.0f;
    bool smoothersStarted = false;
};

// Processors by track id. Message thread only.
class ProcessorRegistry
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    std::shared_ptr<TrackProcessor> get (const juce::String& trackId);       // makes one if needed
    std::shared_ptr<TrackProcessor> find (const juce::String& trackId) const;
    void retainOnly (const juce::StringArray& trackIds);
    void collectGarbage();

private:
    std::map<juce::String, std::shared_ptr<TrackProcessor>> processors;
    double sr = 48000.0;
    int maxBlock = 512;
};
} // namespace take
