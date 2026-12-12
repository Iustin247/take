#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "EngineTestUtil.h"

using namespace take;

TEST_CASE ("Live grid: a loop starts on the next bar and its audio stops right where the loop stops", "[livegrid]")
{
    constexpr double sr = 48000.0;
    Project project;
    AssetPool pool;
    project.state().setProperty (ids::bpm, 120.0, nullptr);   // a bar is 2 s, 96000 samples
    auto track = doc::addTrack (project, TrackKind::Audio, Family::Keys, "Loops");
    for (const auto* p : { "reverbSend", "echoSend", "delayMix" })
        track.setProperty (juce::Identifier (p), 0.0, nullptr);

    // The arrangement plays a low hum; the grid loop a louder, higher tone, half a bar long.
    const auto hum = test::addGeneratedAsset (project, pool, 20 * 48000, sr, [] (std::int64_t i) { return 0.1f * (float) std::sin (i * 0.01); });
    const auto tone = test::addGeneratedAsset (project, pool, 48000, sr, [] (std::int64_t i) { return 0.5f * (float) std::sin (i * 0.1); });
    test::addAudioRegion (project, track, hum, 0, 8 * 3840);
    auto cells = track.getOrCreateChildWithName (ids::CELLS, nullptr);
    auto cell = doc::addClip (project, track, 0, 1920, "Tone loop");
    cell.getParent().removeChild (cell, nullptr);
    cell.setProperty (ids::scene, 0, nullptr);
    cells.appendChild (cell, nullptr);
    doc::addTake (project, cell, "Take 1", "recorded").setProperty (ids::asset, tone, nullptr);

    Engine engine;
    engine.prepare (sr, 512);
    engine.update (project.state(), pool);
    engine.play();
    auto processor = engine.processorOf (track.getProperty (ids::id).toString());
    REQUIRE (processor != nullptr);

    auto block = test::runEngine (engine, 30720, 512);                 // 0.64 s of the arrangement
    CHECK (block.getMagnitude (0, 20000, 10000) < 0.15f);
    processor->launchCell (0, 96000);                                    // the next bar
    auto upToBar = test::runEngine (engine, 96000 - 30720, 512);
    CHECK (upToBar.getMagnitude (0, 0, upToBar.getNumSamples()) < 0.15f);   // still the hum before the bar

    auto loop = test::runEngine (engine, 96000, 512);                    // bar 2: the loop, twice
    CHECK (loop.getMagnitude (0, 0, 2000) > 0.4f);                       // the tone right at the bar
    CHECK (loop.getMagnitude (0, 48000, 2000) > 0.4f);                   // and again after it looped
    // While the loop plays the arrangement is silent: the output is exactly the tone.
    const auto& toneAudio = pool.get (tone)->audio;
    CHECK (loop.getSample (0, 1000) == Catch::Approx (toneAudio.getSample (0, 1000)).margin (1.0e-4));
    CHECK (loop.getSample (0, 48000 + 1000) == Catch::Approx (toneAudio.getSample (0, 1000)).margin (1.0e-4));

    processor->stopCell (96000 * 2 + 24000);                             // mid-loop
    auto stopping = test::runEngine (engine, 96000, 512);                // bar 3
    CHECK (stopping.getMagnitude (0, 20000, 3990) > 0.4f);               // up to the stop: the tone
    CHECK (stopping.getMagnitude (0, 24000, 4000) < 0.15f);              // from the stop on: trimmed, the hum is back
    CHECK (processor->launchedCell() == -1);
}
