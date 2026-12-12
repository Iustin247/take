#pragma once

#include "engine/Effects.h"
#include "engine/LiveMidi.h"
#include "engine/PlanBuilder.h"
#include "engine/Recorder.h"
#include "engine/TrackProcessor.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <atomic>
#include <memory>
#include <vector>

namespace take
{
class AssetPool;

// The audio engine (spec section 4). The message thread builds plans and sets atomics; the audio
// thread renders. Live playback and the offline renderer run the same process().
class Engine : public juce::AudioIODeviceCallback
{
public:
    Engine();
    ~Engine() override;

    // ---- message thread ------------------------------------------------------------------------------
    // Allocates everything for this sample rate and block size. Call with the audio stopped.
    void prepare (double sampleRate, int maxBlockSize);
    double sampleRate() const noexcept { return sr; }
    int maxBlockSize() const noexcept { return maxBlock; }

    // Rebuilds the plan from the document and hands it to the audio thread; also syncs settings.
    void update (const juce::ValueTree& project, const AssetPool& assets, const PlanOptions& options = {});

    // Copies mixer settings (gain, pan, mute, solo, EQ, sends...) into the atomics. No new plan.
    void syncSettings (const juce::ValueTree& project);

    // Frees plans the audio thread has finished with. Called from update() and from a UI timer.
    void collectGarbage();

    // ---- transport (any thread) ----------------------------------------------------------------------
    void play (int countInBars = 0);
    void stop();
    void setPosition (std::int64_t sample);
    void setMetronome (bool on) noexcept { metronomeOn.store (on); }

    // Plays one note with a sound, outside the song (clicking a note, a pad, a key). Any thread.
    // Returns false if too many auditions are waiting.
    bool audition (const PatchParams& sound, float pitch, float velocity, double seconds);

    // ---- live MIDI (spec section 8) ------------------------------------------------------------------
    // Keyboards push here (any thread); the audio thread plays it at the start of the next block.
    LiveMidiQueue liveMidi;
    // Where the keys play: a track (by id), or the sound designer's draft. Message thread.
    void setLiveTrack (const juce::String& trackId);
    void setLiveDesigner (const PatchParams& draft);
    void setLiveNone();
    std::atomic<int> liveNotesPlayed { 0 };     // note-ons so far (the activity dot)
    int designerVoicesHeld() const noexcept { return designerHeld.load(); }

    // ---- recording and monitoring --------------------------------------------------------------------
    // Input is recorded while the transport plays (not during the count-in). See Recorder.
    Recorder recorder;

    // Monitoring: up to 4 armed tracks with I on hear their input (first channel, 1 or 2 channels).
    static constexpr int maxMonitors = 4;
    void setMonitor (int slot, int firstChannel, int numChannels, float gain, float pan) noexcept;
    void clearMonitors() noexcept;
    // Input level of the loudest monitored or recorded channel, for the record meter.
    std::atomic<float> inputPeak { 0.0f };

    // ---- meters (read by the UI) -----------------------------------------------------------------------
    std::atomic<float> mainPeakLeft { 0.0f }, mainPeakRight { 0.0f }, reverbPeak { 0.0f }, echoPeak { 0.0f };

    bool isPlaying() const noexcept { return playingNow.load(); }
    bool isCountingIn() const noexcept { return countingInNow.load(); }
    std::int64_t position() const noexcept { return positionNow.load(); }

    // ---- audio thread --------------------------------------------------------------------------------
    // Renders numSamples into the outputs (first two channels get left and right; others are cleared).
    void process (float* const* outputs, int numOutputs, int numSamples) noexcept;

    // The device callback's work, without the sample-rate check (also used by tests and the self-test).
    void processWithInputs (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int numSamples) noexcept;

    void audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs, float* const* outputs,
                                           int numOutputs, int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;
    // Only records the device's rate. If it differs from the prepared rate the engine plays silence until the
    // message thread detaches it, calls prepare() and update(), and attaches it again (see Session).
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override {}
    double deviceSampleRate() const noexcept { return deviceRate.load(); }

    // ---- tests ---------------------------------------------------------------------------------------
    std::vector<TrackProcessor::VoiceInfo> voicesOf (const juce::String& trackId) const;
    std::shared_ptr<TrackProcessor> processorOf (const juce::String& trackId) const { return registry.find (trackId); }
    size_t livePlanCount() const noexcept { return plans.size(); }

private:
    void processBlock (float* left, float* right, int n) noexcept;
    void switchPlanIfNew() noexcept;
    void handleCommands() noexcept;
    void renderTracks (int offset, std::int64_t songPos, int length, bool playing) noexcept;
    void addBeatClicks (int offset, std::int64_t fromSample, std::int64_t toSample) noexcept;
    void jumpAll (std::int64_t newPosition) noexcept;
    void releaseAllTracks() noexcept;

    double sr = 48000.0;
    int maxBlock = 512;

    ProcessorRegistry registry;
    std::vector<std::unique_ptr<RenderPlan>> plans;     // message thread owns every plan
    std::atomic<RenderPlan*> nextPlan { nullptr };      // the newest plan
    std::atomic<RenderPlan*> inUsePlan { nullptr };     // the plan the audio thread is using
    std::atomic<RenderPlan*> tryingPlan { nullptr };    // the plan the audio thread is about to use
    RenderPlan* current = nullptr;                      // audio thread

    // transport requests
    std::atomic<std::int64_t> pendingSeek { -1 };
    std::atomic<int> pendingCommand { 0 };              // 1 play, 2 stop
    std::atomic<int> pendingCountIn { 0 };
    std::atomic<bool> metronomeOn { false };
    std::atomic<float> reverbReturn { 1.0f }, echoReturn { 1.0f };
    std::atomic<double> deviceRate { 0.0 };
    std::atomic<float> mainGain { 1.0f };
    dsp::Smoothed mainSmooth;

    // Live MIDI on the audio thread: the block's events (cleared every block), the target, the designer's voices.
    void handleLiveMidi() noexcept;
    void liveToDesigner (const LiveEvent& e) noexcept;
    void renderDesigner (float* left, float* right, int n) noexcept;
    std::array<LiveEvent, 1024> liveBlock {};
    int liveCount = 0;
    std::atomic<std::uint64_t> liveTarget { 0 };          // a track's idHash, 0 for none
    std::atomic<bool> liveDesigner { false };
    std::array<PatchParams, 2> designerDraft {};
    std::atomic<int> designerDraftIndex { 0 };
    TrackProcessor* liveProcessor = nullptr;                 // audio thread
    bool designerNow = false;
    static constexpr int designerSlots = 8;
    std::array<Voice, designerSlots> designerVoices {};
    std::array<PatchParams, designerSlots> designerParams {};
    bool designerSustain = false;
    std::array<bool, 128> designerSustained {};
    float liveBend = 0.0f, liveMod = 0.0f;
    std::atomic<int> designerHeld { 0 };

    // Auditions: a lock-free queue from any thread, played by their own voices.
    struct AuditionRequest
    {
        PatchParams params {};
        float pitch = 60.0f, velocity = 1.0f;
        std::int64_t length = 0;
    };
    static constexpr int auditionSlots = 8;
    juce::AbstractFifo auditionFifo { 16 };
    std::array<AuditionRequest, 16> auditionQueue {};
    std::array<Voice, auditionSlots> auditionVoices {};
    std::array<PatchParams, auditionSlots> auditionParams {};
    std::array<std::int64_t, auditionSlots> auditionLeft {};
    void renderAuditions (float* left, float* right, int n) noexcept;

    struct Monitor
    {
        std::atomic<int> first { -1 }, num { 0 };
        std::atomic<float> gain { 1.0f }, pan { 0.0f };
    };
    std::array<Monitor, maxMonitors> monitors;
    const float* const* liveInputs = nullptr;   // audio thread: this callback's inputs
    int liveNumInputs = 0, liveOffset = 0;
    void mixMonitors (int n) noexcept;

    // published state
    std::atomic<bool> playingNow { false }, countingInNow { false };
    std::atomic<std::int64_t> positionNow { 0 };

    // audio thread state
    std::int64_t pos = 0;
    bool playing = false;
    std::int64_t countInLeft = 0, countInDone = 0;
    juce::AudioBuffer<float> mainBus, reverbBus, echoBus;
    ReverbBus reverb;
    EchoBus echo;
    Click click;

    struct ClickEvent
    {
        int offset;
        bool accent;
    };
    std::array<ClickEvent, 32> clicks {};
    int numClicks = 0;
};
} // namespace take
