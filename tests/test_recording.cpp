#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "AllocCounter.h"
#include "EngineTestUtil.h"
#include "TestUtil.h"
#include "engine/Recording.h"

using namespace take;
using Catch::Approx;

namespace
{
constexpr double sr = 48000.0;

// A device that does nothing; the test calls the engine's callback itself, like a driver would.
class FakeDevice : public juce::AudioIODevice
{
public:
    FakeDevice() : juce::AudioIODevice ("Fake", "Fake") {}
    juce::StringArray getOutputChannelNames() override { return { "Out 1", "Out 2" }; }
    juce::StringArray getInputChannelNames() override { return { "In 1", "In 2" }; }
    juce::Array<double> getAvailableSampleRates() override { return { sr }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 256 }; }
    int getDefaultBufferSize() override { return 256; }
    juce::String open (const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start (juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return true; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 256; }
    double getCurrentSampleRate() override { return sr; }
    int getCurrentBitDepth() override { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { return 3; }
    juce::BigInteger getActiveInputChannels() const override { return 3; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};

// What the "microphone" hears at stream sample i: unique enough to find where a take starts.
float inputAt (std::int64_t i, int channel)
{
    return (float) (0.4 * std::sin ((double) i * 0.001 + channel) + 0.1 * std::sin ((double) i * 0.0173));
}

// Calls the engine's device callback for `samples` samples with the fake input; returns the input
// samples that were offered while the transport was not counting in.
void runDevice (Engine& engine, std::int64_t samples, std::int64_t& inputClock, int block = 256)
{
    juce::AudioBuffer<float> in (2, block), out (2, block);
    for (std::int64_t done = 0; done < samples; done += block)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
                in.setSample (ch, i, inputAt (inputClock + i, ch));
        inputClock += block;
        const float* ins[2] = { in.getReadPointer (0), in.getReadPointer (1) };
        float* outs[2] = { out.getWritePointer (0), out.getWritePointer (1) };
        engine.audioDeviceIOCallbackWithContext (ins, 2, outs, 2, block, {});
    }
}

struct Rig
{
    test::TempDir temp;
    Project project;
    AssetPool pool;
    Engine engine;
    FakeDevice device;
    juce::ValueTree track;
    std::int64_t clock = 0;

    Rig()
    {
        project.setAudioFolder (temp.dir.getChildFile ("Song Audio"));
        project.state().setProperty (ids::bpm, 120.0, nullptr);
        track = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Lead vocal");
        track.setProperty (ids::arm, true, nullptr);
        engine.prepare (sr, 256);
        engine.audioDeviceAboutToStart (&device);
        engine.update (project.state(), pool);
    }

    juce::String startRecording()
    {
        return engine.recorder.start (recording::targetsFor (project.state(), project.audioFolder()), sr);
    }

    recording::Made finish()
    {
        engine.stop();
        runDevice (engine, 256, clock);
        const auto captured = engine.recorder.stop();
        project.beginGesture ("Record");
        return recording::addTakes (project, pool, captured, recording::settingsOf (project.state()));
    }

    std::vector<juce::ValueTree> regions() const
    {
        std::vector<juce::ValueTree> list;
        for (const auto& c : track.getChildWithName (ids::CLIPS))
            list.push_back (c);
        return list;
    }

    // The take's audio at region content second `seconds`, compared with the input at stream sample `streamIndex`.
    float takeSample (const juce::ValueTree& take, double seconds) const
    {
        const auto asset = pool.get (take.getProperty (ids::asset).toString());
        const auto idx = (int) std::llround (((double) take.getProperty (ids::assetOffset) + seconds) * sr);
        return asset->audio.getSample (0, idx);
    }
};

std::vector<juce::ValueTree> takesOf (const juce::ValueTree& clip)
{
    std::vector<juce::ValueTree> list;
    for (const auto& c : clip)
        if (c.hasType (ids::TAKE))
            list.push_back (c);
    return list;
}
} // namespace

TEST_CASE ("Recording writes the input where it was played, through the real callback", "[recording]")
{
    Rig rig;
    REQUIRE (rig.startRecording().isEmpty());
    rig.engine.setPosition (96000);   // bar 2 at 120 BPM
    rig.engine.play();
    rig.clock = 0;
    runDevice (rig.engine, 96000, rig.clock);
    const auto made = rig.finish();

    INFO (made.message);
    const auto regions = rig.regions();
    REQUIRE (regions.size() == 1);
    CHECK (doc::getTick (regions[0], ids::start) == 3840);
    // Recording runs until the stop arrives: 2 s plus the block that stopped it, at most.
    CHECK (doc::getTick (regions[0], ids::length) >= 3840);
    CHECK (doc::getTick (regions[0], ids::length) <= 3840 + 20);
    const auto takes = takesOf (regions[0]);
    REQUIRE (takes.size() == 1);
    CHECK (takes[0].getProperty (ids::source).toString() == "recorded");
    CHECK ((double) takes[0].getProperty (ids::assetOffset) == Approx (0.0));
    // The first recorded sample is the first input sample offered while playing.
    for (double s : { 0.0, 0.5, 1.25, 1.99 })
        CHECK (rig.takeSample (takes[0], s) == Approx (inputAt ((std::int64_t) std::llround (s * sr), 0)).margin (1.0e-5));

    // The file is in the song's audio folder, and undo takes the recording back.
    CHECK (rig.project.audioFolder().getChildFile ("Lead vocal recording.wav").existsAsFile());
    rig.project.undo().undo();
    CHECK (rig.regions().empty());
}

TEST_CASE ("With Cycle on, each pass is a take of one region", "[recording]")
{
    Rig rig;
    rig.project.state().setProperty (ids::loopOn, true, nullptr);
    rig.project.state().setProperty (ids::loopStart, 0, nullptr);
    rig.project.state().setProperty (ids::loopEnd, 3840, nullptr);   // 2 s
    rig.engine.update (rig.project.state(), rig.pool);
    REQUIRE (rig.startRecording().isEmpty());
    rig.engine.setPosition (0);
    rig.engine.play();
    runDevice (rig.engine, (std::int64_t) (4.5 * sr), rig.clock);   // two passes and half of a third
    const auto made = rig.finish();

    INFO (made.message);
    const auto regions = rig.regions();
    REQUIRE (regions.size() == 1);
    CHECK (doc::getTick (regions[0], ids::start) == 0);
    CHECK (doc::getTick (regions[0], ids::length) == 3840);
    const auto takes = takesOf (regions[0]);
    REQUIRE (takes.size() == 2);   // the half pass is too short to keep
    CHECK (takes[0].getProperty (ids::label).toString() == "Take 1");
    CHECK (takes[1].getProperty (ids::label).toString() == "Take 2");
    CHECK (regions[0].getProperty (ids::activeTake) == takes[1].getProperty (ids::id));
    CHECK ((double) takes[1].getProperty (ids::assetOffset) == Approx (2.0));
    // Pass 2 starts with the input that arrived just after the loop wrapped.
    CHECK (rig.takeSample (takes[1], 0.0) == Approx (inputAt (96000, 0)).margin (1.0e-5));
    CHECK (rig.takeSample (takes[1], 1.0) == Approx (inputAt (144000, 0)).margin (1.0e-5));

    // Recording the same cycle again adds takes 3 and 4 to the same region.
    rig.clock = 0;
    REQUIRE (rig.startRecording().isEmpty());
    rig.engine.setPosition (0);
    rig.engine.play();
    runDevice (rig.engine, (std::int64_t) (4.2 * sr), rig.clock);
    rig.finish();
    REQUIRE (rig.regions().size() == 1);
    CHECK (takesOf (rig.regions()[0]).size() == 4);
}

TEST_CASE ("Autopunch keeps only the punch range", "[recording]")
{
    Rig rig;
    rig.project.state().setProperty (ids::punchOn, true, nullptr);
    rig.project.state().setProperty (ids::punchIn, 3840, nullptr);    // bar 2
    rig.project.state().setProperty (ids::punchOut, 5760, nullptr);   // bar 2, beat 3
    REQUIRE (rig.startRecording().isEmpty());
    rig.engine.setPosition (0);
    rig.engine.play();
    runDevice (rig.engine, 4 * 48000, rig.clock);
    rig.finish();

    const auto regions = rig.regions();
    REQUIRE (regions.size() == 1);
    CHECK (doc::getTick (regions[0], ids::start) == 3840);
    CHECK (doc::getTick (regions[0], ids::length) == 1920);
    const auto take = takesOf (regions[0])[0];
    CHECK ((double) take.getProperty (ids::assetOffset) == Approx (2.0));
    CHECK (rig.takeSample (take, 0.25) == Approx (inputAt (108000, 0)).margin (1.0e-5));
}

TEST_CASE ("The count-in is not recorded, and stereo inputs record two channels", "[recording]")
{
    Rig rig;
    rig.track.setProperty (ids::input, "1+2", nullptr);
    REQUIRE (rig.startRecording().isEmpty());
    rig.engine.setPosition (0);
    rig.engine.play (1);                        // one bar: 2 s at 120 BPM
    runDevice (rig.engine, 3 * 48000, rig.clock);              // 563 blocks of 256
    CHECK (rig.engine.recorder.framesCaptured() == 563 * 256 - 96000);
    rig.finish();

    const auto regions = rig.regions();
    REQUIRE (regions.size() == 1);
    CHECK (doc::getTick (regions[0], ids::start) == 0);
    const auto take = takesOf (regions[0])[0];
    const auto asset = rig.pool.get (take.getProperty (ids::asset).toString());
    REQUIRE (asset->numChannels() == 2);
    // Recording starts with the input that arrived when the count-in ended.
    CHECK (asset->audio.getSample (0, 0) == Approx (inputAt (96000, 0)).margin (1.0e-5));
    CHECK (asset->audio.getSample (1, 100) == Approx (inputAt (96100, 1)).margin (1.0e-5));
}

TEST_CASE ("Recording and monitoring do not allocate on the audio thread", "[recording]")
{
    Rig rig;
    REQUIRE (rig.startRecording().isEmpty());
    rig.engine.setMonitor (0, 0, 1, 1.0f, 0.0f);
    rig.engine.play();
    runDevice (rig.engine, 4096, rig.clock);   // let the first plan settle

    juce::AudioBuffer<float> in (2, 256), out (2, 256);
    in.clear();
    for (int i = 0; i < 256; ++i)
        in.setSample (0, i, 0.5f);
    const float* ins[2] = { in.getReadPointer (0), in.getReadPointer (1) };
    float* outs[2] = { out.getWritePointer (0), out.getWritePointer (1) };
    int allocations = 0;
    {
        test::WatchAllocations watch;
        for (int b = 0; b < 50; ++b)
            rig.engine.audioDeviceIOCallbackWithContext (ins, 2, outs, 2, 256, {});
        allocations = watch.count();
    }
    CHECK (allocations == 0);
    // The monitored input is heard.
    CHECK (out.getMagnitude (0, 0, 256) > 0.3f);
    CHECK (rig.engine.inputPeak.load() == Approx (0.5f));
    rig.finish();
}

TEST_CASE ("Input choices and latency", "[recording]")
{
    int first = -1, num = -1;
    recording::parseInput ("2", first, num);
    CHECK ((first == 1 && num == 1));
    recording::parseInput ("3+4", first, num);
    CHECK ((first == 2 && num == 2));
    recording::parseInput ("", first, num);
    CHECK ((first == 0 && num == 1));
    CHECK (recording::inputChoices (4) == juce::StringArray { "1", "2", "3", "4", "1+2", "3+4" });

    // Latency moves the take later in the file, so it lines up with what was heard.
    Rig rig;
    REQUIRE (rig.startRecording().isEmpty());
    rig.engine.setPosition (0);
    rig.engine.play();
    runDevice (rig.engine, 48000, rig.clock);
    rig.engine.stop();
    const auto captured = rig.engine.recorder.stop();
    auto settings = recording::settingsOf (rig.project.state(), 0.010);
    rig.project.beginGesture();
    recording::addTakes (rig.project, rig.pool, captured, settings);
    const auto take = takesOf (rig.regions()[0])[0];
    CHECK ((double) take.getProperty (ids::assetOffset) == Approx (0.010));
}
