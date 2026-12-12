#pragma once

#include "engine/Effects.h"
#include "engine/PlanBuilder.h"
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

    bool isPlaying() const noexcept { return playingNow.load(); }
    bool isCountingIn() const noexcept { return countingInNow.load(); }
    std::int64_t position() const noexcept { return positionNow.load(); }

    // ---- audio thread --------------------------------------------------------------------------------
    // Renders numSamples into the outputs (first two channels get left and right; others are cleared).
    void process (float* const* outputs, int numOutputs, int numSamples) noexcept;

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
