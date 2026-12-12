#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "EngineTestUtil.h"
#include "engine/OfflineRenderer.h"
#include "engine/RegionProcessing.h"

using namespace take;
using Catch::Approx;

namespace
{
constexpr double sr = 48000.0;
constexpr double pi = juce::MathConstants<double>::pi;
juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

juce::AudioBuffer<float> render (const Project& project, const AssetPool& pool, Tick end)
{
    RenderRequest request;
    request.end = end;
    request.maxTailSeconds = 0.0;
    return renderProject (project.state(), pool, request).audio;
}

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

void quiet (juce::ValueTree track)
{
    for (const auto* p : { "reverbSend", "echoSend", "delayMix" })
        track.setProperty (juce::Identifier (p), 0.0, nullptr);
}
} // namespace

TEST_CASE ("Sampler: slicing a region to a sampler track sounds the same as the original", "[sampler]")
{
    for (bool transients : { false, true })
    {
        INFO ((transients ? "at transients" : "even slices"));
        Project project;
        AssetPool pool;
        project.state().setProperty (ids::bpm, 120.0, nullptr);
        auto track = doc::addTrack (project, TrackKind::Audio, Family::Drums, "Loop");
        quiet (track);
        // A drum-like loop: a decaying hit every quarter note over a quiet tone.
        const auto asset = test::addGeneratedAsset (project, pool, 5 * 48000, sr, [] (std::int64_t i)
        {
            const auto inBeat = i % 24000;
            return (float) (0.05 * std::sin (2.0 * pi * 220.0 * i / sr) + 0.6 * std::sin (inBeat * 0.3) * std::exp (-inBeat / 1500.0));
        });
        auto clip = test::addAudioRegion (project, track, asset, 1920, 7680);   // 4 s from beat 3
        clip.setProperty (ids::gainDb, -2.0, nullptr);
        const auto before = render (project, pool, 1920 + 7680);

        project.beginGesture();
        const auto r = processing::sliceToSampler (project, pool, clip, transients, 8);
        REQUIRE (r.ok);
        CHECK ((bool) clip.getProperty (ids::mute));
        const auto sampler = doc::findById (project.state(), r.made[0]).getChildWithName (ids::SAMPLER);
        REQUIRE (sampler.isValid());
        juce::StringArray slices;
        slices.addTokens (sampler.getProperty (ids::slices).toString(), ",", {});
        CHECK (slices.size() == 8);   // 8 hits, or 8 even parts

        const auto after = render (project, pool, 1920 + 7680);
        REQUIRE (after.getNumSamples() == before.getNumSamples());
        float worst = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < before.getNumSamples(); ++i)
                worst = std::max (worst, std::abs (after.getSample (ch, i) - before.getSample (ch, i)));
        CHECK (worst < 1.0e-4f);

        project.undo().undo();
        CHECK (doc::container (project.state(), ids::TRACKS).getNumChildren() == 1);
        CHECK_FALSE ((bool) clip.getProperty (ids::mute));
    }
}

TEST_CASE ("Sampler: Classic repitches around the root key", "[sampler]")
{
    Project project;
    AssetPool pool;
    project.state().setProperty (ids::bpm, 120.0, nullptr);
    auto track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Sampled");
    quiet (track);
    const auto asset = test::addGeneratedAsset (project, pool, 2 * 48000, sr, [] (std::int64_t i) { return 0.4f * (float) std::sin (2.0 * pi * 440.0 * i / sr); });
    juce::ValueTree sampler (ids::SAMPLER);
    sampler.setProperty (ids::smode, "classic", nullptr);
    sampler.setProperty (ids::asset, asset, nullptr);
    sampler.setProperty (ids::rootKey, 69, nullptr);
    track.appendChild (sampler, nullptr);
    auto clip = doc::addClip (project, track, 0, 3840);
    auto take = doc::addTake (project, clip, "Take 1", "drawn");
    doc::addNote (project, take, 69, 0, 960, 127);      // 0 - 0.5 s: as recorded
    doc::addNote (project, take, 81, 1920, 960, 127);   // 1 - 1.5 s: an octave up
    const auto out = render (project, pool, 3840);
    CHECK (frequency (out, 4800, 20000) == Approx (440.0).epsilon (0.01));
    CHECK (frequency (out, 48000 + 4800, 48000 + 20000) == Approx (880.0).epsilon (0.01));
    CHECK (test::rms (out, 0, 30000, 46000) < 1.0e-3);   // the note ended (release 50 ms)
}

TEST_CASE ("Sampler: keys outside the slices are silent; wild settings are clamped", "[sampler]")
{
    Project project;
    AssetPool pool;
    auto track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "S");
    quiet (track);
    const auto asset = test::addGeneratedAsset (project, pool, 48000, sr, [] (std::int64_t) { return 0.5f; });
    juce::ValueTree sampler (ids::SAMPLER);
    sampler.setProperty (ids::smode, "slice", nullptr);
    sampler.setProperty (ids::asset, asset, nullptr);
    sampler.setProperty (ids::slices, "0.0,0.25,nonsense,-4,99,0.5", nullptr);   // 3 usable starts
    sampler.setProperty (ids::attackMs, 1.0e9, nullptr);
    track.appendChild (sampler, nullptr);
    auto clip = doc::addClip (project, track, 0, 1920);
    auto take = doc::addTake (project, clip, "Take 1", "drawn");
    doc::addNote (project, take, 36 + 5, 0, 960, 127);   // no slice 5
    CHECK (test::rms (render (project, pool, 1920), 0, 0, 48000) == 0.0);

    ProcessorRegistry registry;
    registry.prepare (sr, 512);
    const auto plan = buildPlan (project.state(), pool, sr, registry);
    const auto& c = plan->tracks[0].samplers[0];
    CHECK (c.numSlices == 3);
    CHECK (c.attack == 5.0f);
    CHECK (c.slices[2] == Approx (24000.0));
}

TEST_CASE ("Sampler: a drum pad can play a recording", "[sampler]")
{
    Project project;
    AssetPool pool;
    auto drums = doc::addTrack (project, TrackKind::Drums, Family::DrumMachine, "Pads");
    quiet (drums);
    auto rows = drums.getOrCreateChildWithName (ids::ROWS, nullptr);
    juce::ValueTree row (ids::ROW);
    row.setProperty (ids::name, "Snap", nullptr);
    row.setProperty (ids::pitch, 38, nullptr);
    rows.appendChild (row, nullptr);
    const auto asset = test::addGeneratedAsset (project, pool, 4800, sr, [] (std::int64_t i) { return 0.7f * (float) std::sin (i * 0.2) * (float) std::exp (-i / 800.0); });
    juce::ValueTree sampler (ids::SAMPLER);
    sampler.setProperty (ids::asset, asset, nullptr);
    sampler.setProperty (ids::oneShot, true, nullptr);
    sampler.setProperty (ids::attackMs, 0.0, nullptr);
    row.appendChild (sampler, nullptr);
    auto clip = doc::addClip (project, drums, 0, 1920);
    auto take = doc::addTake (project, clip, "Take 1", "drawn");
    doc::addNote (project, take, 38, 0, 10, 127);   // a very short note: one-shot plays it all anyway
    const auto out = render (project, pool, 1920);
    const auto& recorded = pool.get (asset)->audio;
    // Pad sample i comes out at sample i (centre pan gives unity gain on each side).
    CHECK (out.getSample (0, 1000) == Approx (recorded.getSample (0, 1000)).margin (1.0e-4));
    CHECK (out.getSample (0, 4000) == Approx (recorded.getSample (0, 4000)).margin (1.0e-4));
}
