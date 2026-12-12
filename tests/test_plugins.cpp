#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "AllocCounter.h"
#include "EngineTestUtil.h"
#include "TestUtil.h"
#include "core/Automation.h"
#include "core/FxTable.h"
#include "core/Patch.h"
#include "core/SmartControls.h"
#include "core/Paths.h"
#include "engine/FxChain.h"
#include "engine/OfflineRenderer.h"

using namespace take;
using Catch::Approx;

namespace
{
constexpr double sr = 48000.0;
juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

// An audio track playing a steady 440 Hz tone for 4 s (bar 1 to 3 at 120 BPM), no sends.
struct ToneSong
{
    Project project;
    AssetPool pool;
    juce::ValueTree track;

    ToneSong()
    {
        project.state().setProperty (ids::bpm, 120.0, nullptr);
        track = doc::addTrack (project, TrackKind::Audio, Family::Keys, "Tone");
        for (const auto* p : { "reverbSend", "echoSend", "delayMix" })
            track.setProperty (juce::Identifier (p), 0.0, nullptr);
        const auto asset = test::addGeneratedAsset (project, pool, 4 * 48000, sr,
                                                    [] (std::int64_t i) { return 0.25f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / sr); });
        test::addAudioRegion (project, track, asset, 0, 7680);
    }

    juce::AudioBuffer<float> render()
    {
        RenderRequest request;
        request.end = 7680;
        request.maxTailSeconds = 0.0;
        return renderProject (project.state(), pool, request).audio;
    }
};
} // namespace

TEST_CASE ("Plugins: one table of twelve effects drives everything", "[plugins]")
{
    CHECK ((int) Fx::count == 12);
    juce::StringArray keys;
    for (int i = 0; i < (int) Fx::count; ++i)
    {
        const auto& info = fxInfo ((Fx) i);
        INFO (info.name);
        CHECK (fxGroups().contains (info.group));
        CHECK ((info.numParams >= 1 && info.numParams <= 3));
        keys.addIfNotAlreadyThere (info.key);
        CHECK (fxInfoForKey (info.key) == &info);
        for (int p = 0; p < info.numParams; ++p)
        {
            const auto& param = info.params[(size_t) p];
            CHECK (param.defaultValue >= param.minValue);
            CHECK (param.defaultValue <= param.maxValue);
            CHECK (fxFromNormal (param, fxToNormal (param, param.defaultValue)) == Approx (param.defaultValue).epsilon (1.0e-4));
        }
    }
    CHECK (keys.size() == 12);
    CHECK (clampFxParam (Fx::Drive, 0, 1000.0f) == 36.0f);
    CHECK (clampFxParam (Fx::Lofi, 0, 7.6f) == 8.0f);
    CHECK (clampFxParam (Fx::Echo, 2, std::numeric_limits<float>::quiet_NaN()) == fxInfo (Fx::Echo).params[2].defaultValue);
}

TEST_CASE ("Plugins: macro moves, geometric for logarithmic parameters", "[plugins]")
{
    const auto& cutoff = fxInfo (Fx::Filter).params[1];
    CHECK (macroValue (cutoff, 100.0f, 10000.0f, 50.0f) == Approx (1000.0f).epsilon (1.0e-4));   // half way, geometrically
    const auto& mix = fxInfo (Fx::Drive).params[2];
    CHECK (macroValue (mix, 0.2f, 0.6f, 50.0f) == Approx (0.4f));
    CHECK (macroValue (mix, 0.2f, 0.6f, 250.0f) == Approx (0.6f));   // amounts are clamped to 0..100
}

TEST_CASE ("Plugins: racks lay out flat into engine slots, macros applied", "[plugins]")
{
    Project project;
    auto track = doc::addTrack (project, TrackKind::Audio, Family::Keys, "T");
    plugins::add (project, track, Fx::Compressor);
    auto rack = plugins::addRack (project, track, plugins::factoryRacks()[0]);   // Tape warmth: Drive, Filter; Age
    rack.setProperty (ids::p0, 50.0, nullptr);

    auto layout = layoutOf (track);
    REQUIRE (layout.slots.size() == 3);
    CHECK (layout.slots[0].fx == Fx::Compressor);
    CHECK (layout.slots[1].fx == Fx::Drive);
    CHECK (layout.slots[2].fx == Fx::Filter);
    CHECK (layout.slots[1].p[0] == Approx (10.0f));                                 // 2 -> 18 dB, linear
    CHECK (layout.slots[2].p[1] == Approx (18000.0f * std::sqrt (3500.0f / 18000.0f)).epsilon (1.0e-4));   // geometric
    CHECK (layout.isRack == std::vector<bool> { false, true });
    REQUIRE (layout.macros[1][0].size() == 2);

    // Bypassing the rack turns all its devices off.
    plugins::setBypass (project, rack, true);
    layout = layoutOf (track);
    CHECK ((layout.slots[0].on && ! layout.slots[1].on && ! layout.slots[2].on));

    // Never more than six plugins.
    for (int i = 0; i < 6; ++i)
        plugins::add (project, track, Fx::Width);
    CHECK (track.getChildWithName (ids::INSERTS).getNumChildren() == kMaxInserts);
    CHECK (layoutOf (track).insertIds.size() == (size_t) kMaxInserts);
}

TEST_CASE ("Plugins: unknown effects and wild values in a file are dropped or clamped", "[plugins]")
{
    Project project;
    auto track = doc::addTrack (project, TrackKind::Audio, Family::Keys, "T");
    auto inserts = track.getOrCreateChildWithName (ids::INSERTS, nullptr);
    juce::ValueTree bad (ids::INSERT);
    bad.setProperty (ids::fx, "flamethrower", nullptr);
    inserts.appendChild (bad, nullptr);
    juce::ValueTree wild (ids::INSERT);
    wild.setProperty (ids::fx, "echo", nullptr);
    wild.setProperty (ids::p0, 99999.0, nullptr);
    wild.setProperty (ids::p1, -5.0, nullptr);
    inserts.appendChild (wild, nullptr);
    const auto layout = layoutOf (track);
    REQUIRE (layout.slots.size() == 1);
    CHECK (layout.slots[0].p[0] == 2.0f);
    CHECK (layout.slots[0].p[1] == 0.0f);

    CHECK_FALSE (plugins::rackFromJson ("{\"type\":\"INSERT\",\"fx\":\"drive\"}").isValid());   // not a rack
    CHECK_FALSE (plugins::rackFromJson ("not json").isValid());
    const auto five = plugins::rackFromJson (R"({"type":"INSERT","fx":"rack","children":[
        {"type":"DEVICE","fx":"drive"},{"type":"DEVICE","fx":"drive"},{"type":"DEVICE","fx":"drive"},
        {"type":"DEVICE","fx":"drive"},{"type":"DEVICE","fx":"drive"}]})");
    CHECK_FALSE (five.isValid());   // more than four devices
}

TEST_CASE ("Plugins: user racks are saved to My plugins and read back", "[plugins]")
{
    const auto rack = plugins::factoryRacks()[1];
    REQUIRE (plugins::saveUserRack (rack, "My radio").wasOk());
    CHECK (paths::pluginsDir().getChildFile ("My radio.json").existsAsFile());
    const auto mine = plugins::userRacks();
    REQUIRE_FALSE (mine.empty());
    const auto back = std::find_if (mine.begin(), mine.end(), [] (const juce::ValueTree& r) { return r.getProperty (ids::name).toString() == "My radio"; });
    REQUIRE (back != mine.end());
    Project project;
    auto t1 = doc::addTrack (project, TrackKind::Audio, Family::Keys, "A");
    auto t2 = doc::addTrack (project, TrackKind::Audio, Family::Keys, "B");
    plugins::addRack (project, t1, rack);
    plugins::addRack (project, t2, *back);
    CHECK (layoutOf (t1).structureKey() == layoutOf (t2).structureKey());
    paths::pluginsDir().getChildFile ("My radio.json").deleteFile();
}

TEST_CASE ("Plugins change the sound; bypassed they change nothing", "[plugins]")
{
    ToneSong song;
    const auto dry = song.render();
    auto drive = plugins::add (song.project, song.track, Fx::Drive);
    drive.setProperty (ids::p0, 30.0, nullptr);
    const auto driven = song.render();
    CHECK_FALSE (test::identical (dry, driven));
    plugins::setBypass (song.project, drive, true);
    CHECK (test::identical (dry, song.render()));

    // The same song renders the same every time, plugins included.
    plugins::setBypass (song.project, drive, false);
    plugins::add (song.project, song.track, Fx::Chorus);
    plugins::add (song.project, song.track, Fx::Reverb);
    CHECK (test::identical (song.render(), song.render()));

    // Every effect runs, and stays finite.
    for (int i = 0; i < (int) Fx::count; ++i)
    {
        ToneSong one;
        plugins::add (one.project, one.track, (Fx) i);
        const auto out = one.render();
        INFO (fxInfo ((Fx) i).name);
        bool finite = true;
        for (int s = 0; s < out.getNumSamples(); ++s)
            finite = finite && std::isfinite (out.getSample (0, s)) && std::abs (out.getSample (0, s)) < 8.0f;
        CHECK (finite);
    }
}

TEST_CASE ("Plugins: changing a value swaps no chain and allocates nothing on the audio thread", "[plugins]")
{
    ToneSong song;
    auto filter = plugins::add (song.project, song.track, Fx::Filter);
    Engine engine;
    engine.prepare (sr, 512);
    engine.update (song.project.state(), song.pool);
    engine.play();
    test::runEngine (engine, 4096, 512);
    auto processor = engine.processorOf (idOf (song.track));
    REQUIRE (processor->numPluginSlots() == 1);

    filter.setProperty (ids::p1, 300.0, nullptr);
    engine.syncSettings (song.project.state());
    int allocations = 0;
    {
        juce::AudioBuffer<float> out (2, 512);
        test::WatchAllocations watch;
        for (int i = 0; i < 20; ++i)
            engine.process (out.getArrayOfWritePointers(), 2, 512);
        allocations = watch.count();
    }
    CHECK (allocations == 0);

    // A different effect is a new chain, made here and handed over.
    plugins::change (song.project, filter, Fx::Width);
    engine.syncSettings (song.project.state());
    test::runEngine (engine, 1024, 512);
    engine.collectGarbage();
    CHECK (processor->numPluginSlots() == 1);
}

TEST_CASE ("Automation: volume, a plugin parameter and a rack macro follow their lanes", "[automation]")
{
    auto addLane = [] (juce::ValueTree track, const juce::String& param, std::initializer_list<std::pair<Tick, double>> points)
    {
        auto lane = juce::ValueTree (ids::LANE);
        lane.setProperty (ids::param, param, nullptr);
        for (const auto& [t, v] : points)
        {
            juce::ValueTree p (ids::POINT);
            p.setProperty (ids::t, (juce::int64) t, nullptr);
            p.setProperty (ids::v, v, nullptr);
            lane.appendChild (p, nullptr);
        }
        track.getOrCreateChildWithName (ids::AUTOMATION, nullptr).appendChild (lane, nullptr);
    };

    SECTION ("volume falls from 0 dB to -20 dB over the first second")
    {
        ToneSong song;
        addLane (song.track, "volume", { { 0, 0.0 }, { 1920, -20.0 } });
        const auto out = song.render();
        const double start = test::rms (out, 0, 0, 4800), late = test::rms (out, 0, 2 * 48000, 3 * 48000);
        CHECK (20.0 * std::log10 (late / start) == Approx (-20.0).margin (1.0));
    }

    SECTION ("a plugin parameter: the drive mix goes from 0 (clean) to 1")
    {
        ToneSong clean;
        const auto dry = clean.render();
        ToneSong song;
        auto drive = plugins::add (song.project, song.track, Fx::Drive);
        drive.setProperty (ids::p0, 36.0, nullptr);
        addLane (song.track, "fx:" + idOf (drive) + ":2", { { 0, 0.0 }, { 3840, 0.0 }, { 3841, 1.0 } });
        const auto out = song.render();
        // Clean in the first second (the plugin's mix is 0), distorted after bar 2.
        double diffEarly = 0.0, diffLate = 0.0;
        for (int i = 4800; i < 48000; ++i)
            diffEarly = std::max (diffEarly, (double) std::abs (out.getSample (0, i) - dry.getSample (0, i)));
        for (int i = 2 * 48000 + 4800; i < 3 * 48000; ++i)
            diffLate = std::max (diffLate, (double) std::abs (out.getSample (0, i) - dry.getSample (0, i)));
        CHECK (diffEarly < 1.0e-4);
        CHECK (diffLate > 0.05);
    }

    SECTION ("automating a rack macro drives everything it moves")
    {
        ToneSong song;
        auto rack = plugins::addRack (song.project, song.track, plugins::factoryRacks()[1]);   // Lo-fi radio
        addLane (song.track, "fx:" + idOf (rack) + ":0", { { 0, 0.0 } });
        const auto low = song.render();
        song.track.getChildWithName (ids::AUTOMATION).getChild (0).getChild (0).setProperty (ids::v, 100.0, nullptr);
        const auto high = song.render();
        CHECK_FALSE (test::identical (low, high));
        // The same as setting the macro itself to 100 without automation.
        song.track.getChildWithName (ids::AUTOMATION).removeAllChildren (nullptr);
        rack.setProperty (ids::p0, 100.0, nullptr);
        CHECK (test::rms (song.render(), 0, 0, 4 * 48000) == Approx (test::rms (high, 0, 0, 4 * 48000)).epsilon (0.02));
    }
}

TEST_CASE ("Smart Controls: a shared sound is copied before a knob changes it", "[smart]")
{
    Project project;
    auto a = doc::addTrack (project, TrackKind::Midi, Family::Keys, "A");
    auto b = doc::addTrack (project, TrackKind::Midi, Family::Keys, "B");
    const auto shared = test::addFactoryPatch (project, "Warm Pad");
    a.setProperty (ids::patch, shared, nullptr);
    b.setProperty (ids::patch, shared, nullptr);
    const auto before = project.state().createCopy();

    CHECK (smart::kindOf (a) == smart::Kind::Instrument);
    CHECK (smart::knob (smart::Kind::Instrument, 0).name == "Brightness");
    project.beginGesture ("Brightness");
    smart::set (project, a, 0, 1500.0);
    CHECK (a.getProperty (ids::patch).toString() != shared);                       // A has its own copy now
    CHECK (b.getProperty (ids::patch).toString() == shared);                       // B still sounds the same
    CHECK (smart::get (project.state(), a, 0) == Approx (1500.0));
    CHECK (smart::get (project.state(), b, 0) == Approx (patchFromTree (doc::findById (project.state(), shared))[pp::cutoff]));
    // Turning it again edits A's own copy; nothing else is copied.
    const auto own = a.getProperty (ids::patch).toString();
    smart::set (project, a, 1, 0.5);   // Attack: both layers
    CHECK (a.getProperty (ids::patch).toString() == own);
    const auto patch = patchFromTree (doc::findById (project.state(), own));
    CHECK ((patch[pp::aAttack] == Approx (0.5f) && patch[pp::bAttack] == Approx (0.5f)));
    project.undo().undo();
    CHECK (project.state().isEquivalentTo (before));
}

TEST_CASE ("Smart Controls: audio knobs, and plugins added on first use", "[smart]")
{
    Project project;
    auto vox = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Vox");
    CHECK (smart::kindOf (vox) == smart::Kind::Audio);
    juce::StringArray names;
    for (int i = 0; i < smart::numKnobs; ++i)
        names.add (smart::knob (smart::Kind::Audio, i).name);
    CHECK (names == juce::StringArray { "Low", "High", "Compress", "Drive", "Width", "Space", "Echo", "Volume" });

    CHECK (smart::get (project.state(), vox, 3) == 0.0);                  // Drive rests at 0 with no plugin
    CHECK (vox.getChildWithName (ids::INSERTS).getNumChildren() == 0);
    smart::set (project, vox, 3, 12.0);
    CHECK (layoutOf (vox).slots.size() == 1);
    CHECK (layoutOf (vox).slots[0].fx == Fx::Drive);
    CHECK (smart::get (project.state(), vox, 3) == Approx (12.0));
    smart::set (project, vox, 3, 20.0);
    CHECK (layoutOf (vox).slots.size() == 1);                              // the same plugin, not another

    smart::set (project, vox, 2, 0.5);                                     // Compress
    CHECK ((bool) vox.getProperty (ids::compOn));
    CHECK ((double) vox.getProperty (ids::compThresh) == Approx (-20.0));
    smart::set (project, vox, 2, 0.0);
    CHECK_FALSE ((bool) vox.getProperty (ids::compOn));

    // Automating Width adds the Width plugin and points at its parameter.
    const auto param = smart::automationParam (project, vox, 4);
    CHECK (param.startsWith ("fx:"));
    CHECK (automation::targetFor (vox, param).name == "Stereo width: Width");
    CHECK (smart::automationParam (project, vox, 0).isEmpty());            // EQ is not automated

    vox.appendChild (juce::ValueTree (ids::SAMPLER), nullptr);
    CHECK (smart::kindOf (vox) == smart::Kind::Sampler);
    CHECK (smart::knob (smart::Kind::Sampler, 0).name == "Tone");
}

TEST_CASE ("Automation edits: points stay in time order; values in between are linear", "[automation]")
{
    Project project;
    auto t = doc::addTrack (project, TrackKind::Audio, Family::Keys, "T");
    t.setProperty (ids::gainDb, -6.0, nullptr);
    CHECK (automation::valueAt (t, "volume", 100) == Approx (-6.0));    // no lane: the setting
    project.beginGesture();
    auto late = automation::addPoint (project, t, "volume", 3840, -20.0);
    auto early = automation::addPoint (project, t, "volume", 0, 0.0);
    automation::addPoint (project, t, "volume", 1920, 99.0);            // clamped to +12 dB
    const auto lane = automation::lane (t, "volume");
    REQUIRE (lane.getNumChildren() == 3);
    CHECK (lane.getChild (0) == early);
    CHECK ((double) lane.getChild (1).getProperty (ids::v) == 12.0);
    CHECK (automation::valueAt (t, "volume", 960) == Approx (6.0));

    automation::movePoint (project, late, 100, -10.0);                  // now second
    CHECK (lane.indexOf (late) == 1);
    automation::removePoint (project, lane.getChild (2));
    automation::removePoint (project, early);
    automation::removePoint (project, late);
    CHECK_FALSE (automation::lane (t, "volume").isValid());             // the empty lane goes too

    plugins::add (project, t, Fx::Echo);
    const auto targets = automation::targets (t);
    CHECK (targets.size() == 4 + 3);
    CHECK (targets[4].name == "Echo: Time");
}
