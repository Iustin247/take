#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "AllocCounter.h"
#include "EngineTestUtil.h"
#include "core/MidiRules.h"
#include "engine/MidiDevices.h"
#include "ui/Session.h"

using namespace take;
using Catch::Approx;

namespace
{
constexpr double sr = 48000.0;
juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

// A device that does nothing: the test calls the engine's callback, like a driver would.
class FakeDevice : public juce::AudioIODevice
{
public:
    FakeDevice() : juce::AudioIODevice ("Fake", "Fake") {}
    juce::StringArray getOutputChannelNames() override { return { "1", "2" }; }
    juce::StringArray getInputChannelNames() override { return {}; }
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
    juce::BigInteger getActiveInputChannels() const override { return 0; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};

struct Rig
{
    Project project;
    AssetPool pool;
    Engine engine;
    FakeDevice device;
    juce::ValueTree keys, other;

    Rig()
    {
        keys = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Keys");
        other = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Other");
        engine.prepare (sr, 256);
        engine.audioDeviceAboutToStart (&device);
        engine.update (project.state(), pool);
        engine.setLiveTrack (idOf (keys));
    }

    juce::AudioBuffer<float> blocks (int count)
    {
        juce::AudioBuffer<float> out (2, 256 * count);
        for (int b = 0; b < count; ++b)
        {
            float* outs[2] = { out.getWritePointer (0) + b * 256, out.getWritePointer (1) + b * 256 };
            engine.audioDeviceIOCallbackWithContext (nullptr, 0, outs, 2, 256, {});
        }
        return out;
    }

    int held (const juce::ValueTree& track) { return engine.processorOf (idOf (track))->liveVoices(); }
};

double frequency (const juce::AudioBuffer<float>& b, int from, int to)
{
    int first = -1, last = -1, crossings = 0;
    for (int i = from + 1; i < to; ++i)
        if (b.getSample (0, i - 1) < 0.0f && b.getSample (0, i) >= 0.0f)
        {
            if (first < 0)
                first = i;
            last = i;
            ++crossings;
        }
    return crossings > 1 ? (crossings - 1) * sr / (double) (last - first) : 0.0;
}
} // namespace

TEST_CASE ("Live MIDI: a note pressed late in one block and released early in the next plays once", "[midi]")
{
    Rig rig;
    rig.blocks (2);
    rig.engine.liveMidi.push (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100));
    const auto first = rig.blocks (1);
    CHECK (rig.held (rig.keys) == 1);
    CHECK (first.getMagnitude (0, 0, 256) > 0.0f);
    rig.engine.liveMidi.push (juce::MidiMessage::noteOff (1, 60));
    rig.blocks (1);
    CHECK (rig.held (rig.keys) == 0);
    // The block's events were spent: nothing plays the note again.
    rig.blocks (40);
    CHECK (rig.held (rig.keys) == 0);
    CHECK (rig.engine.liveNotesPlayed.load() == 1);
}

TEST_CASE ("Live MIDI: a note-on with velocity 0 is a note-off", "[midi]")
{
    Rig rig;
    rig.engine.liveMidi.push (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90));
    rig.blocks (1);
    CHECK (rig.held (rig.keys) == 1);
    rig.engine.liveMidi.push (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 0));
    rig.blocks (1);
    CHECK (rig.held (rig.keys) == 0);
}

TEST_CASE ("Live MIDI: held notes are released when the keys go elsewhere", "[midi]")
{
    Rig rig;
    rig.engine.liveMidi.push (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100));
    rig.engine.liveMidi.push (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100));
    rig.blocks (1);
    CHECK (rig.held (rig.keys) == 2);
    rig.engine.setLiveTrack (idOf (rig.other));
    rig.blocks (1);
    CHECK (rig.held (rig.keys) == 0);
    rig.engine.liveMidi.push (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100));
    rig.blocks (1);
    CHECK (rig.held (rig.other) == 1);
    CHECK (rig.held (rig.keys) == 0);
}

TEST_CASE ("Live MIDI: held notes ring through a loop wrap; the sustain pedal holds released keys", "[midi]")
{
    Rig rig;
    rig.project.state().setProperty (ids::loopOn, true, nullptr);
    rig.project.state().setProperty (ids::loopStart, 0, nullptr);
    rig.project.state().setProperty (ids::loopEnd, 480, nullptr);   // a short cycle: wraps every 0.25 s at 120 BPM
    rig.engine.update (rig.project.state(), rig.pool);
    rig.engine.play();
    rig.engine.liveMidi.push (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100));
    rig.blocks (200);                                    // a second: several wraps
    CHECK (rig.held (rig.keys) == 1);

    rig.engine.liveMidi.push (juce::MidiMessage::controllerEvent (1, 64, 127));
    rig.engine.liveMidi.push (juce::MidiMessage::noteOff (1, 60));
    rig.blocks (4);
    CHECK (rig.held (rig.keys) == 1);                    // held by the pedal
    rig.engine.liveMidi.push (juce::MidiMessage::controllerEvent (1, 64, 0));
    rig.blocks (1);
    CHECK (rig.held (rig.keys) == 0);
}

TEST_CASE ("Live MIDI: pitch bend is two semitones; the Sound designer's draft plays", "[midi]")
{
    Rig rig;
    auto sine = findFactorySound ("Sub Bass")->p;
    sine[(size_t) pp::aWave] = 0.0f;   // sine
    sine[(size_t) pp::blend] = 0.0f;
    sine[(size_t) pp::lfoDepth] = 0.0f;
    sine[(size_t) pp::aUnison] = 1.0f;
    sine[(size_t) pp::cutoff] = 20000.0f;
    rig.engine.setLiveDesigner (sine);
    rig.engine.liveMidi.push (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 110));   // A3, 220 Hz
    const auto plain = rig.blocks (60);
    CHECK (rig.engine.designerVoicesHeld() == 1);
    CHECK (frequency (plain, 4000, 15000) == Approx (220.0).epsilon (0.01));
    rig.engine.liveMidi.push (juce::MidiMessage::pitchWheel (1, 16383));
    rig.blocks (2);
    const auto bent = rig.blocks (60);
    CHECK (frequency (bent, 4000, 15000) == Approx (220.0 * std::pow (2.0, 2.0 / 12.0)).epsilon (0.01));
}

TEST_CASE ("Live MIDI: drum machines answer to pads, keys from 36 up and General MIDI drums", "[midi]")
{
    Rig rig;
    auto drums = doc::addTrack (rig.project, TrackKind::Drums, Family::DrumMachine, "Pads");
    rig.engine.update (rig.project.state(), rig.pool);
    rig.engine.setLiveTrack (idOf (drums));
    for (int note : { 36, 38, 42, 50 })
        rig.engine.liveMidi.push (juce::MidiMessage::noteOn (10, note, (juce::uint8) 100));
    rig.blocks (1);
    CHECK (rig.engine.processorOf (idOf (drums))->liveVoices() == 3);   // kick, rim (GM snare), hat; 50 is no pad
}

TEST_CASE ("Live MIDI allocates nothing on the audio thread", "[midi][realtime]")
{
    Rig rig;
    rig.blocks (4);
    int allocations = 0;
    {
        test::WatchAllocations watch;
        for (int i = 0; i < 20; ++i)
        {
            rig.engine.liveMidi.push (juce::MidiMessage::noteOn (1, 48 + i, (juce::uint8) 100));
            rig.engine.liveMidi.push (juce::MidiMessage::pitchWheel (1, 9000 + i));
            juce::AudioBuffer<float> out;   // no: allocations are counted on this thread only around the callback
            juce::ignoreUnused (out);
        }
        allocations = watch.count();
    }
    // The pushes themselves (MIDI threads) may not allocate either; now the callback:
    juce::AudioBuffer<float> out (2, 256);
    float* outs[2] = { out.getWritePointer (0), out.getWritePointer (1) };
    {
        test::WatchAllocations watch;
        for (int b = 0; b < 10; ++b)
            rig.engine.audioDeviceIOCallbackWithContext (nullptr, 0, outs, 2, 256, {});
        allocations += watch.count();
    }
    CHECK (allocations == 0);
    CHECK (rig.held (rig.keys) == 20);
}

TEST_CASE ("Routing: designer, open sampler, armed, selected track, selected region's track", "[midi]")
{
    Project project;
    auto audio = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Vox");
    auto a = doc::addTrack (project, TrackKind::Midi, Family::Keys, "A");
    auto b = doc::addTrack (project, TrackKind::Midi, Family::Keys, "B");
    auto c = doc::addTrack (project, TrackKind::Drums, Family::DrumMachine, "C");
    auto region = doc::addClip (project, c, 0, 960);
    const auto& root = project.state();

    CHECK (routing::choose (root, true, true, idOf (a), {}) == "designer");
    CHECK (routing::choose (root, false, false, idOf (a), {}) == idOf (a));
    b.setProperty (ids::arm, true, nullptr);
    CHECK (routing::choose (root, false, false, idOf (a), {}) == idOf (b));            // armed beats selected
    a.appendChild (juce::ValueTree (ids::SAMPLER), nullptr);
    CHECK (routing::choose (root, false, true, idOf (a), {}) == idOf (a));             // the open sampler beats armed
    CHECK (routing::choose (root, false, false, idOf (a), {}) == idOf (b));            // ... only while it is open
    b.setProperty (ids::arm, false, nullptr);
    CHECK (routing::choose (root, false, false, idOf (audio), idOf (region)) == idOf (c));   // audio tracks take no notes
    CHECK (routing::choose (root, false, false, {}, {}).isEmpty());
}

TEST_CASE ("MIDI learn: never CC 1, 64 or 120 and above; one controller, one control", "[midi]")
{
    MidiLearn learn;
    juce::String applied;
    float value = -1.0f;
    auto apply = [&] (const juce::String& t, float v) { applied = t; value = v; };

    learn.start ("smart:0");
    for (int cc : { 1, 64, 120, 121, 123, 127 })
        CHECK_FALSE (learn.controller (1, cc, 50, apply));
    CHECK (learn.isLearning());
    CHECK (learn.controller (1, 21, 50, apply));
    CHECK_FALSE (learn.isLearning());
    learn.controller (1, 21, 127, apply);
    CHECK (applied == "smart:0");
    CHECK (value == 1.0f);

    learn.start ("t3.gainDb");
    learn.controller (1, 21, 0, apply);                  // the same controller moves to the new control
    REQUIRE (learn.bindings().size() == 1);
    CHECK (learn.bindings()[0].target == "t3.gainDb");
    applied.clear();
    learn.controller (2, 21, 64, apply);                 // another channel: not bound
    CHECK (applied.isEmpty());

    MidiLearn back;
    back.fromJson (learn.toJson());
    CHECK (back.bindings().size() == 1);
    back.fromJson (R"([{"channel":1,"cc":64,"target":"x"},{"channel":99,"cc":5,"target":"y"},{"channel":1,"cc":7,"target":"ok"}])");
    REQUIRE (back.bindings().size() == 1);
    CHECK (back.bindings()[0].target == "ok");
}

TEST_CASE ("Capture keeps the last two minutes played", "[midi]")
{
    MidiCapture capture;
    const TempoMap tempo (120.0, { 4, 4 });
    capture.add (0.0, 40, 100);      // too old by the time we capture
    capture.add (0.5, 40, 0);
    capture.add (100.0, 60, 90);
    capture.add (100.5, 60, 0);
    capture.add (101.0, 64, 80);     // still held
    const auto notes = capture.notes (130.5, tempo);
    REQUIRE (notes.size() == 2);
    CHECK ((notes[0].pitch == 60 && notes[0].t == 0 && notes[0].d == 960 && notes[0].velocity == 90));
    CHECK ((notes[1].pitch == 64 && notes[1].t == 1920));
    CHECK (notes[1].d == tempo.secondsToTicks (29.5));   // held until now
}

TEST_CASE ("Keyboards: every input is opened, and one plugged in later is found by the next poll", "[midi]")
{
    Engine engine;
    juce::Array<juce::MidiDeviceInfo> plugged;
    juce::StringArray opened;
    MidiDevices devices (engine, [&] { return plugged; },
                         [&] (const juce::MidiDeviceInfo& d, juce::MidiInputCallback*) { opened.add (d.name); return std::unique_ptr<juce::MidiInput>(); });
    CHECK (MidiDevices::pollMilliseconds <= 1000);   // "within about a second"
    CHECK (devices.poll().isEmpty());
    plugged.add ({ "Keys 49", "usb-1" });
    CHECK (devices.poll() == juce::StringArray { "Keys 49" });
    CHECK (opened == juce::StringArray { "Keys 49" });
    CHECK (devices.poll().isEmpty());                 // opened once
    plugged.clear();
    devices.poll();
    CHECK (devices.names().isEmpty());                // unplugged

    devices.inject (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 1));
    const auto got = devices.drain();
    REQUIRE (got.size() == 1);
    CHECK (got[0].device == "Test keyboard");
    CHECK (devices.drain().empty());
}

TEST_CASE ("Recording an armed instrument track keeps what was played", "[midi][session]")
{
    ui::Session::Options o;
    o.openAudioDevice = false;
    o.openMidi = false;
    o.usePrefs = false;
    ui::Session session (o);
    session.project().state().setProperty (ids::bpm, 120.0, nullptr);
    auto keys = doc::addTrack (session.project(), TrackKind::Midi, Family::Keys, "Keys");
    session.flushPlan();
    session.setArm (idOf (keys), true);
    session.flushPlan();
    CHECK (session.liveTarget() == idOf (keys));

    session.toggleRecord();
    REQUIRE (session.isRecording());
    session.midiDevices().inject (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100));
    session.pumpAudio (24000);                           // half a second
    session.midiDevices().inject (juce::MidiMessage::noteOff (1, 60));
    session.pumpAudio (24000);
    session.toggleRecord();
    CHECK_FALSE (session.isRecording());

    const auto region = keys.getChildWithName (ids::CLIPS).getChild (0);
    REQUIRE (region.isValid());
    const auto take = doc::activeTake (region);
    REQUIRE (take.getNumChildren() == 1);
    CHECK ((int) take.getChild (0).getProperty (ids::p) == 60);
    CHECK (doc::getTick (take.getChild (0), ids::d) == Approx (960).margin (60));   // half a second at 120 BPM
}
