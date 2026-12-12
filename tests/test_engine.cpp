#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "AllocCounter.h"
#include "EngineTestUtil.h"
#include "TestUtil.h"
#include "core/Hash.h"
#include "core/Pattern.h"
#include "engine/OfflineRenderer.h"

using namespace take;
using Catch::Approx;

namespace
{
constexpr double sr = 48000.0;

// A small song that touches most of the engine: synth tracks, a drum machine with chance and swing,
// glide and LFO, a group, sends, delay, compressor and EQ.
struct BusySong
{
    Project project;
    AssetPool pool;
    juce::ValueTree pad, lead, drums, group, audio;

    BusySong()
    {
        auto& root = project.state();
        root.setProperty (ids::bpm, 110.0, nullptr);

        group = doc::addTrack (project, TrackKind::Group, Family::Group, "Band");
        pad = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Pad");
        pad.setProperty (ids::patch, test::addFactoryPatch (project, "Warm Pad"), nullptr);
        pad.setProperty (ids::group, group.getProperty (ids::id), nullptr);
        pad.setProperty (ids::reverbSend, 0.4, nullptr);
        pad.setProperty (ids::eqHigh, -4.0, nullptr);

        lead = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Lead");
        lead.setProperty (ids::patch, test::addFactoryPatch (project, "Supersaw Lead"), nullptr);
        lead.setProperty (ids::echoSend, 0.3, nullptr);
        lead.setProperty (ids::delayMix, 0.3, nullptr);
        lead.setProperty (ids::compOn, true, nullptr);
        lead.setProperty (ids::pan, -0.4, nullptr);

        drums = doc::addTrack (project, TrackKind::Drums, Family::DrumMachine, "Drum machine");
        drums.setProperty (ids::group, group.getProperty (ids::id), nullptr);

        auto padClip = doc::addClip (project, pad, 0, 2 * 3840);
        auto padTake = doc::addTake (project, padClip, "Take 1", "drawn");
        for (int p : { 57, 60, 64 })
            doc::addNote (project, padTake, p, 0, 7000, 90);

        auto leadClip = doc::addClip (project, lead, 960, 3840);
        auto leadTake = doc::addTake (project, leadClip, "Take 1", "drawn");
        for (int i = 0; i < 8; ++i)
            doc::addNote (project, leadTake, 64 + (i * 5) % 9, i * 480, 400, 70 + i * 5);

        juce::ValueTree pattern (ids::PATTERN);
        pattern.setProperty (ids::id, project.newId ('q'), nullptr);
        pattern.setProperty (ids::s0, "9000000090000000", nullptr);
        pattern.setProperty (ids::s1, "0000900000009000", nullptr);
        pattern.setProperty (ids::s2, "5757575757575757", nullptr);
        pattern.setProperty (ids::swing, 0.3, nullptr);
        pattern.setProperty (ids::chance, juce::String::repeatedString ("9", 32) + juce::String::repeatedString ("5", 16), nullptr);
        pattern.setProperty (ids::ratchets, juce::String::repeatedString ("1", 47) + "3", nullptr);
        doc::container (root, ids::PATTERNS).appendChild (pattern, nullptr);
        auto drumClip = doc::addClip (project, drums, 0, 2 * 3840);
        drumClip.setProperty (ids::pattern, pattern.getProperty (ids::id), nullptr);

        audio = doc::addTrack (project, TrackKind::Audio, Family::Guitar, "Guitar");
        const auto assetId = test::addGeneratedAsset (project, pool, 60000, 44100.0, [] (std::int64_t i)
                                                      { return 0.3f * (float) std::sin (i * 0.05) * (float) std::exp (-i / 30000.0); });
        auto audioClip = test::addAudioRegion (project, audio, assetId, 1920, 3840);
        audioClip.setProperty (ids::fadeIn, 0.05, nullptr);
        audioClip.setProperty (ids::fadeOutCurve, "scurve", nullptr);
        audioClip.setProperty (ids::fadeOut, 0.2, nullptr);
    }
};

juce::String idOf (const juce::ValueTree& node) { return node.getProperty (ids::id).toString(); }
} // namespace

TEST_CASE ("A bounce is the same every time, sample for sample and byte for byte", "[engine][bounce]")
{
    BusySong song;
    RenderRequest request;
    const auto a = renderProject (song.project.state(), song.pool, request);
    const auto b = renderProject (song.project.state(), song.pool, request);
    REQUIRE (a.audio.getNumSamples() > (int) (4.0 * sr));
    CHECK (test::identical (a.audio, b.audio));
    CHECK (a.audio.getMagnitude (0, a.audio.getNumSamples()) > 0.05f);

    test::TempDir temp;
    const auto f1 = temp.dir.getChildFile ("one.wav");
    const auto f2 = temp.dir.getChildFile ("two.wav");
    REQUIRE (bounceToWav (song.project.state(), song.pool, f1).wasOk());
    REQUIRE (bounceToWav (song.project.state(), song.pool, f2).wasOk());
    CHECK (f1.getSize() > 1000);

    juce::MemoryBlock m1, m2;
    f1.loadFileAsData (m1);
    f2.loadFileAsData (m2);
    CHECK (m1 == m2);

    // 48 kHz, 24-bit, stereo.
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (new juce::FileInputStream (f1), true));
    REQUIRE (reader != nullptr);
    CHECK (reader->sampleRate == 48000.0);
    CHECK (reader->bitsPerSample == 24);
    CHECK (reader->numChannels == 2);
}

TEST_CASE ("The block size never changes the sound", "[engine][bounce]")
{
    BusySong song;
    RenderRequest request;
    request.blockSize = 512;
    const auto reference = renderProject (song.project.state(), song.pool, request).audio;

    for (int block : { 64, 100, 1000, 2048 })
    {
        INFO ("block size " << block);
        request.blockSize = block;
        const auto other = renderProject (song.project.state(), song.pool, request).audio;
        CHECK (test::identical (reference, other));
    }
}

TEST_CASE ("A loop wraps on the exact sample", "[engine][loop]")
{
    Project project;
    AssetPool pool;
    // 120 BPM: one quarter note is 24000 samples at 48 kHz.
    auto track = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Ramp");
    auto value = [] (std::int64_t i) { return (float) (i % 1000) * 0.001f + 0.0005f; };
    const auto assetId = test::addGeneratedAsset (project, pool, 200000, sr, value);
    test::addAudioRegion (project, track, assetId, 0, 4 * 3840);

    auto& root = project.state();
    root.setProperty (ids::loopOn, true, nullptr);
    root.setProperty (ids::loopStart, (juce::int64) 960, nullptr);   // sample 24000
    root.setProperty (ids::loopEnd, (juce::int64) 3840, nullptr);    // sample 96000

    Engine engine;
    engine.prepare (sr, 512);
    engine.update (root, pool);
    engine.setPosition (90000);
    engine.play();

    const auto out = test::runEngine (engine, 30000, 512);
    for (int i = 0; i < out.getNumSamples(); ++i)
    {
        const std::int64_t song = 90000 + i < 96000 ? 90000 + i : 24000 + (90000 + i - 96000);
        REQUIRE (out.getSample (0, i) == Approx (value (song)).margin (1.0e-5));
    }
    CHECK (engine.position() == 48000);

    // Odd block sizes wrap at the same sample.
    engine.setPosition (95990);
    const auto odd = test::runEngine (engine, 40, 7);
    for (int i = 0; i < 40; ++i)
    {
        const std::int64_t song = 95990 + i < 96000 ? 95990 + i : 24000 + (95990 + i - 96000);
        REQUIRE (odd.getSample (0, i) == Approx (value (song)).margin (1.0e-5));
    }
}

TEST_CASE ("Count-in clicks without moving the transport", "[engine][transport]")
{
    Project project;   // 120 BPM, 4/4: a bar is 96000 samples
    AssetPool pool;
    Engine engine;
    engine.prepare (sr, 512);
    engine.update (project.state(), pool);
    engine.play (1);

    const auto clicks = test::runEngine (engine, 96000, 512);
    CHECK (engine.position() == 0);
    CHECK (! engine.isCountingIn());
    CHECK (engine.isPlaying());

    for (int beat = 0; beat < 4; ++beat)
    {
        INFO ("beat " << beat);
        CHECK (test::rms (clicks, 0, beat * 24000, beat * 24000 + 400) > 0.05);
        CHECK (test::rms (clicks, 0, beat * 24000 + 12000, beat * 24000 + 13000) < 1.0e-4);
    }
    // The first beat of the bar is accented.
    CHECK (test::rms (clicks, 0, 0, 400) > test::rms (clicks, 0, 24000, 24400));

    test::runEngine (engine, 4800, 512);
    CHECK (engine.position() == 4800);
}

TEST_CASE ("A new plan while playing keeps, releases and starts the right notes", "[engine][plan]")
{
    Project project;
    AssetPool pool;
    auto track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Pad");
    track.setProperty (ids::patch, test::addFactoryPatch (project, "Warm Pad"), nullptr);
    auto clip = doc::addClip (project, track, 0, 4 * 3840);
    auto take = doc::addTake (project, clip, "Take 1", "drawn");
    auto kept = doc::addNote (project, take, 60, 0, 4 * 3840, 90);
    auto removed = doc::addNote (project, take, 64, 0, 4 * 3840, 90);

    auto uidOf = [&] (const juce::ValueTree& note)
    { return hashString (hashString (hashSeed, idOf (clip)), idOf (note)); };

    Engine engine;
    engine.prepare (sr, 512);
    engine.update (project.state(), pool);
    engine.play();
    test::runEngine (engine, 48000, 512);

    auto voices = engine.voicesOf (idOf (track));
    REQUIRE (voices.size() == 2);

    // Edit: change the kept note's velocity, delete the other, add one that spans the playhead.
    kept.setProperty (ids::v, 50, nullptr);
    take.removeChild (removed, nullptr);
    auto added = doc::addNote (project, take, 67, 960, 3 * 3840, 90);
    engine.update (project.state(), pool);
    test::runEngine (engine, 512, 512);

    voices = engine.voicesOf (idOf (track));
    auto find = [&] (std::uint64_t uid) -> const TrackProcessor::VoiceInfo*
    {
        for (const auto& v : voices)
            if (v.uid == uid)
                return &v;
        return nullptr;
    };

    const auto* k = find (uidOf (kept));
    REQUIRE (k != nullptr);
    CHECK (! k->released);
    CHECK (k->age >= 48000);   // the same voice carried on

    const auto* r = find (uidOf (removed));
    REQUIRE (r != nullptr);
    CHECK (r->released);

    const auto* a = find (uidOf (added));
    REQUIRE (a != nullptr);
    CHECK (! a->released);
    CHECK (a->age <= 512);

    // Old plans are freed once the audio thread has moved on.
    engine.collectGarbage();
    CHECK (engine.livePlanCount() == 1);
}

TEST_CASE ("Solo keeps a track's group audible; a soloed group keeps its members", "[engine][mix]")
{
    auto flags = [] (std::initializer_list<MixFlags> list) { return std::vector<MixFlags> (list); };
    const MixFlags G { "g", "", true, false, false }, X { "x", "g", false, false, false },
                   Y { "y", "g", false, false, false }, Z { "z", "", false, false, false };

    auto with = [] (MixFlags f, bool mute, bool solo) { f.mute = mute; f.solo = solo; return f; };

    CHECK (computeAudible (flags ({ G, X, Y, Z })) == std::vector<bool> { true, true, true, true });
    CHECK (computeAudible (flags ({ G, X, with (Y, true, false), Z })) == std::vector<bool> { true, true, false, true });
    CHECK (computeAudible (flags ({ G, with (X, false, true), Y, Z })) == std::vector<bool> { true, true, false, false });
    CHECK (computeAudible (flags ({ with (G, false, true), X, Y, Z })) == std::vector<bool> { true, true, true, false });
    CHECK (computeAudible (flags ({ with (G, true, false), X, Y, Z })) == std::vector<bool> { false, false, false, true });
    CHECK (computeAudible (flags ({ G, X, Y, with (Z, true, true) })) == std::vector<bool> { false, false, false, false });

    // In the engine: soloing a track sounds exactly like muting everything else.
    BusySong soloed;
    soloed.lead.setProperty (ids::solo, true, nullptr);
    BusySong muted;
    for (auto* t : { &muted.pad, &muted.drums, &muted.audio })
        t->setProperty (ids::mute, true, nullptr);

    RenderRequest request;
    request.maxTailSeconds = 0.0;
    const auto a = renderProject (soloed.project.state(), soloed.pool, request).audio;
    const auto b = renderProject (muted.project.state(), muted.pool, request).audio;
    CHECK (test::identical (a, b));
    CHECK (a.getMagnitude (0, a.getNumSamples()) > 0.01f);
}

TEST_CASE ("A muted group silences its members", "[engine][mix]")
{
    BusySong song;
    song.group.setProperty (ids::mute, true, nullptr);
    song.lead.setProperty (ids::mute, true, nullptr);
    song.audio.setProperty (ids::mute, true, nullptr);
    RenderRequest request;
    request.maxTailSeconds = 0.0;
    const auto out = renderProject (song.project.state(), song.pool, request).audio;
    CHECK (out.getMagnitude (0, out.getNumSamples()) == 0.0f);
}

TEST_CASE ("Fades are heard exactly as they are drawn", "[engine][fades]")
{
    Project project;
    AssetPool pool;
    auto track = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Steady");
    const auto assetId = test::addGeneratedAsset (project, pool, 200000, sr, [] (std::int64_t) { return 0.5f; });
    auto clip = test::addAudioRegion (project, track, assetId, 0, 3840);   // 2 s at 120 BPM
    clip.setProperty (ids::fadeIn, 0.25, nullptr);
    clip.setProperty (ids::fadeOut, 0.5, nullptr);
    clip.setProperty (ids::fadeOutCurve, "sine", nullptr);

    RenderRequest request;
    request.maxTailSeconds = 0.0;
    const auto out = renderProject (project.state(), pool, request).audio;
    REQUIRE (out.getNumSamples() == 96000);
    for (int i = 0; i < 96000; i += 101)
    {
        const double expected = 0.5 * regionFadeGain (i / sr, 2.0, 0.25, FadeCurve::Linear, 0.5, FadeCurve::Sine);
        REQUIRE (out.getSample (0, i) == Approx (expected).margin (1.0e-5));
        REQUIRE (out.getSample (1, i) == Approx (expected).margin (1.0e-5));
    }
}

TEST_CASE ("Overlapping audio regions crossfade with equal power", "[engine][fades]")
{
    Project project;
    AssetPool pool;
    auto track = doc::addTrack (project, TrackKind::Audio, Family::Guitar, "Guitar");
    const auto assetId = test::addGeneratedAsset (project, pool, 300000, sr, [] (std::int64_t) { return 0.5f; });
    test::addAudioRegion (project, track, assetId, 0, 3840);         // 0 .. 2 s
    test::addAudioRegion (project, track, assetId, 3840 - 480, 3840);  // starts 0.25 s before the first ends

    RenderRequest request;
    request.maxTailSeconds = 0.0;
    const auto out = renderProject (project.state(), pool, request).audio;
    // In the middle of the overlap each region is at sin(pi/4): power stays the same.
    const int middle = 96000 - 6000;
    CHECK (out.getSample (0, middle) == Approx (0.5 * 2.0 * std::sin (juce::MathConstants<double>::pi / 4.0)).margin (1.0e-4));
    CHECK (out.getSample (0, 40000) == Approx (0.5).margin (1.0e-5));
    CHECK (out.getSample (0, 120000) == Approx (0.5).margin (1.0e-5));
}

TEST_CASE ("The audio thread never allocates, even across new plans, seeks and loops", "[engine][realtime]")
{
    BusySong song;
    song.project.state().setProperty (ids::loopOn, true, nullptr);
    song.project.state().setProperty (ids::loopStart, (juce::int64) 0, nullptr);
    song.project.state().setProperty (ids::loopEnd, (juce::int64) 3840, nullptr);

    Engine engine;
    engine.prepare (sr, 512);
    engine.update (song.project.state(), song.pool);
    engine.setMetronome (true);
    engine.play();

    juce::AudioBuffer<float> out (2, 512);
    float* outs[2] = { out.getWritePointer (0), out.getWritePointer (1) };

    for (int round = 0; round < 4; ++round)
    {
        // Message thread work (allowed to allocate).
        song.pad.setProperty (ids::gainDb, -3.0 * round, nullptr);
        engine.update (song.project.state(), song.pool);
        if (round == 2)
            engine.setPosition (12345);
        if (round == 3)
            engine.stop();

        test::WatchAllocations watch;
        for (int block = 0; block < 300; ++block)
            engine.process (outs, 2, 512);
        CHECK (watch.count() == 0);
    }
}

TEST_CASE ("Peaks match the rendered audio exactly", "[engine][peaks]")
{
    BusySong song;
    RenderRequest request;
    auto rendered = renderProject (song.project.state(), song.pool, request).audio;
    auto asset = AssetPool::fromBuffer ("mix", std::move (rendered), sr);

    juce::Random random (7);
    for (int i = 0; i < 300; ++i)
    {
        const int channel = random.nextInt (2);
        const auto start = (std::int64_t) random.nextInt ((int) asset->numSamples());
        const auto end = std::min<std::int64_t> (asset->numSamples(), start + 1 + random.nextInt (200000));
        const auto r = asset->peakRange (channel, start, end);

        float lo = asset->audio.getSample (channel, (int) start), hi = lo;
        for (auto s = start; s < end; ++s)
        {
            lo = std::min (lo, asset->audio.getSample (channel, (int) s));
            hi = std::max (hi, asset->audio.getSample (channel, (int) s));
        }
        REQUIRE (r.min == lo);
        REQUIRE (r.max == hi);
    }

    const auto whole = asset->peakRange (0, 0, asset->numSamples());
    CHECK (whole.max == asset->audio.findMinMax (0, 0, (int) asset->numSamples()).getEnd());
    CHECK (asset->peakRange (0, 10, 10).max == 0.0f);   // empty range

    // Reads between samples interpolate; reads on a sample are exact.
    CHECK (asset->sampleAt (0, 1000.0) == asset->audio.getSample (0, 1000));
    CHECK (asset->sampleAt (0, -5.0) == 0.0f);
    CHECK (asset->sampleAt (0, (double) asset->numSamples() + 3.0) == 0.0f);
}

TEST_CASE ("Plans give drum patterns and notes the right pads and times", "[engine][plan]")
{
    Project project;
    AssetPool pool;
    auto drums = doc::addTrack (project, TrackKind::Drums, Family::DrumMachine, "Drum machine");
    auto clip = doc::addClip (project, drums, 3840, 3840);
    auto take = doc::addTake (project, clip, "Take 1", "drawn");
    doc::addNote (project, take, 40, 0, 120, 100);     // General MIDI snare -> pad 2 (rim)
    doc::addNote (project, take, 42, 480, 120, 100);   // the hat pad's own note -> pad 3
    doc::addNote (project, take, 81, 960, 120, 100);   // nothing plays this

    ProcessorRegistry registry;
    registry.prepare (sr, 512);
    const auto plan = buildPlan (project.state(), pool, sr, registry);
    REQUIRE (plan->tracks.size() == 1);
    const auto& tp = plan->tracks[0];
    REQUIRE (tp.numRows == 3);
    REQUIRE (tp.notes.size() == 2);
    CHECK (tp.notes[0].row == 1);
    CHECK (tp.notes[0].start == 96000);
    CHECK (tp.notes[1].row == 2);
    CHECK (tp.notes[1].start == 96000 + 12000);
    CHECK (tp.findNote (tp.notes[1].uid) == &tp.notes[1]);
}
