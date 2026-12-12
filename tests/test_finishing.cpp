#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "EngineTestUtil.h"
#include "TestUtil.h"
#include "core/AutoSave.h"
#include "core/Comp.h"
#include "core/History.h"
#include "core/Paths.h"
#include "core/ProjectIO.h"
#include "engine/Deliverables.h"
#include "engine/Import.h"
#include "engine/Loudness.h"
#include "engine/OfflineRenderer.h"
#include "engine/PlanBuilder.h"
#include "engine/TrackProcessor.h"
#include "engine/Workflows.h"

using namespace take;
using Catch::Approx;

namespace
{
constexpr double sr = 48000.0;
constexpr double pi = juce::MathConstants<double>::pi;

juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

// A stereo 997 Hz sine; segments of (seconds, dBFS).
juce::AudioBuffer<float> toneSegments (std::initializer_list<std::pair<double, double>> parts, double rate = sr, double hz = 997.0)
{
    int total = 0;
    for (const auto& [s, db] : parts)
        total += (int) std::llround (s * rate);
    juce::AudioBuffer<float> b (2, total);
    int i = 0;
    for (const auto& [s, db] : parts)
    {
        const float amp = (float) std::pow (10.0, db / 20.0);
        const int n = (int) std::llround (s * rate);
        for (int k = 0; k < n; ++k, ++i)
        {
            const float v = amp * (float) std::sin (2.0 * pi * hz * i / rate);
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
    }
    return b;
}

std::vector<juce::ValueTree> takesOf (const juce::ValueTree& clip)
{
    std::vector<juce::ValueTree> list;
    for (const auto& c : clip)
        if (c.hasType (ids::TAKE))
            list.push_back (c);
    return list;
}

// RMS of channel 0 over a window centred on `seconds`.
double levelAt (const juce::AudioBuffer<float>& audio, double seconds, double window = 0.002)
{
    return test::rms (audio, 0, (std::int64_t) ((seconds - window / 2) * sr), (std::int64_t) ((seconds + window / 2) * sr));
}
} // namespace

// ---- Loudness against the EBU Tech 3341 test signals ------------------------------------------------

TEST_CASE ("Loudness: EBU Tech 3341 cases 1 to 5", "[loudness]")
{
    struct Case
    {
        const char* name;
        std::vector<std::pair<double, double>> parts;
        double expected;
    };
    const std::vector<Case> cases = {
        { "1: -23 dBFS for 20 s", { { 20.0, -23.0 } }, -23.0 },
        { "2: -33 dBFS for 20 s", { { 20.0, -33.0 } }, -33.0 },
        { "3: -36, -23, -36", { { 10.0, -36.0 }, { 60.0, -23.0 }, { 10.0, -36.0 } }, -23.0 },
        { "4: -72, -36, -23, -36, -72", { { 10.0, -72.0 }, { 10.0, -36.0 }, { 60.0, -23.0 }, { 10.0, -36.0 }, { 10.0, -72.0 } }, -23.0 },
        { "5: -26, -20, -26", { { 20.0, -26.0 }, { 20.1, -20.0 }, { 20.0, -26.0 } }, -23.0 },
    };
    for (const auto& c : cases)
    {
        INFO (c.name);
        juce::AudioBuffer<float> audio;
        {
            int total = 0;
            for (const auto& p : c.parts)
                total += (int) std::llround (p.first * sr);
            audio.setSize (2, total);
            int i = 0;
            for (const auto& [s, db] : c.parts)
            {
                const auto part = toneSegments ({ { s, db } });
                for (int ch = 0; ch < 2; ++ch)
                    audio.copyFrom (ch, i, part, ch, 0, part.getNumSamples());
                i += part.getNumSamples();
            }
        }
        const auto r = loudness::measure (audio, sr);
        CHECK (r.integrated == Approx (c.expected).margin (0.1));
    }
}

TEST_CASE ("Loudness: other sample rates, short-term, momentary, silence", "[loudness]")
{
    const auto at44 = loudness::measure (toneSegments ({ { 20.0, -23.0 } }, 44100.0), 44100.0);
    CHECK (at44.integrated == Approx (-23.0).margin (0.1));
    const auto at96 = loudness::measure (toneSegments ({ { 10.0, -23.0 } }, 96000.0), 96000.0);
    CHECK (at96.integrated == Approx (-23.0).margin (0.1));

    // A steady tone: short-term and momentary match the integrated level.
    const auto steady = loudness::measure (toneSegments ({ { 20.0, -23.0 } }), sr);
    CHECK (steady.maxShortTerm == Approx (-23.0).margin (0.1));
    CHECK (steady.maxMomentary == Approx (-23.0).margin (0.1));

    // A loud 2 s burst in quiet: the short-term maximum is below the burst's own level (3 s windows),
    // the momentary maximum reaches it.
    const auto burst = loudness::measure (toneSegments ({ { 10.0, -40.0 }, { 2.0, -20.0 }, { 10.0, -40.0 } }), sr);
    CHECK (burst.maxMomentary == Approx (-20.0).margin (0.2));
    CHECK (burst.maxShortTerm < -21.0);

    juce::AudioBuffer<float> quiet (2, 48000);
    quiet.clear();
    const auto none = loudness::measure (quiet, sr);
    CHECK (none.integrated == loudness::silence);
    CHECK (loudness::formatLufs (none.integrated) == "-inf");
}

TEST_CASE ("Loudness: sample peak and 4x true peak", "[loudness]")
{
    // A sine at a quarter of the sample rate, 45 degrees off: every sample is at 0.707 of the peak.
    juce::AudioBuffer<float> b (2, 48000);
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            b.setSample (ch, i, (float) std::sin (pi / 2.0 * i + pi / 4.0));
    const auto r = loudness::measure (b, sr);
    CHECK (r.samplePeak == Approx (-3.01).margin (0.02));
    CHECK (r.truePeak > -0.4);   // EBU Tech 3341 tolerance: +0.2 / -0.4 dB
    CHECK (r.truePeak < 0.2);

    // An ordinary tone: true peak and sample peak agree.
    const auto tone = loudness::measure (toneSegments ({ { 2.0, -6.0 } }), sr);
    CHECK (tone.samplePeak == Approx (-6.0).margin (0.05));
    CHECK (tone.truePeak == Approx (-6.0).margin (0.1));
}

TEST_CASE ("Loudness: the streaming preview and the report", "[loudness]")
{
    loudness::Result loud;
    loud.integrated = -9.0;
    loud.truePeak = -0.2;
    const auto services = loudness::streamingPreview (loud);
    REQUIRE (services.size() == 3);
    CHECK (services[0].change == Approx (-5.0));   // -14 LUFS: turned down 5 dB

    loudness::Result quiet;
    quiet.integrated = -20.0;
    quiet.truePeak = -3.0;
    const auto up = loudness::streamingPreview (quiet);
    CHECK (up[0].change == Approx (2.0));          // would go up 6 dB, but the peak may only rise to -1 dBTP
    CHECK (up[0].limitedByPeak);

    const auto text = loudness::report (loud, "Song");
    CHECK (text.contains ("Integrated loudness:  -9.0 LUFS"));
    CHECK (text.contains ("turned down 5.0 dB"));
    CHECK (text.contains ("above -1 dBTP"));
}

// ---- Comps --------------------------------------------------------------------------------------------

TEST_CASE ("Comps: swiping uses part of a take; neighbours join; locks hold", "[comp]")
{
    Project project;
    auto track = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Vox");
    auto clip = doc::addClip (project, track, 0, 7680);
    const auto a = idOf (doc::addTake (project, clip, "Take 1", "recorded"));
    const auto b = idOf (doc::addTake (project, clip, "Take 2", "recorded"));

    CHECK (comp::segments (clip).empty());
    project.beginGesture();
    REQUIRE (comp::useTake (project, clip, a, 1920, 3840));
    auto segs = comp::segments (clip);
    REQUIRE (segs.size() == 3);   // Take 2 (active), Take 1, Take 2
    CHECK ((segs[0].take == b && segs[0].start == 0 && segs[0].end == 1920));
    CHECK ((segs[1].take == a && segs[1].start == 1920 && segs[1].end == 3840));
    CHECK ((segs[2].take == b && segs[2].start == 3840 && segs[2].end == 7680));

    // Swiping backwards works too, and the same take next door joins up.
    project.beginGesture();
    REQUIRE (comp::useTake (project, clip, a, 5000, 3000));
    segs = comp::segments (clip);
    REQUIRE (segs.size() == 3);
    CHECK ((segs[1].take == a && segs[1].start == 1920 && segs[1].end == 5000));

    // Covering everything leaves one part; outside the region is clamped.
    project.beginGesture();
    REQUIRE (comp::useTake (project, clip, b, -100, 99999));
    CHECK (comp::segments (clip).size() == 1);

    project.undo().undo();
    CHECK (comp::segments (clip).size() == 3);

    project.beginGesture();
    REQUIRE (comp::useWholeTake (project, clip, a));
    CHECK (comp::segments (clip).empty());
    CHECK (clip.getProperty (ids::activeTake).toString() == a);

    clip.setProperty (ids::locked, true, nullptr);
    CHECK_FALSE (comp::useTake (project, clip, b, 0, 960));
    CHECK_FALSE (comp::useTake (project, clip, "nope", 0, 960));
}

TEST_CASE ("Comps play each part from its take, with 8 ms crossfades at the joins", "[comp]")
{
    Project project;
    AssetPool pool;
    project.state().setProperty (ids::bpm, 120.0, nullptr);
    auto track = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Vox");
    for (const auto* p : { "reverbSend", "echoSend", "delayMix" })
        track.setProperty (juce::Identifier (p), 0.0, nullptr);
    // Two takes of the same tone, one at half the level.
    const auto loud = test::addGeneratedAsset (project, pool, 4 * 48000, sr, [] (std::int64_t i) { return 0.5f * (float) std::sin (2.0 * pi * 500.0 * i / sr); });
    const auto soft = test::addGeneratedAsset (project, pool, 4 * 48000, sr, [] (std::int64_t i) { return 0.25f * (float) std::sin (2.0 * pi * 500.0 * i / sr); });
    auto clip = test::addAudioRegion (project, track, loud, 0, 7680);   // 4 s
    auto second = doc::addTake (project, clip, "Take 2", "recorded", false);
    second.setProperty (ids::asset, soft, nullptr);

    project.beginGesture();
    REQUIRE (comp::useTake (project, clip, idOf (second), 1920, 3840));   // 1 s to 2 s

    RenderRequest request;
    request.end = 7680;
    request.maxTailSeconds = 0.0;
    const auto out = renderProject (project.state(), pool, request).audio;
    const double a = levelAt (out, 0.5, 0.02), b = levelAt (out, 1.5, 0.02);
    CHECK (b / a == Approx (0.5).margin (0.01));
    CHECK (levelAt (out, 2.5, 0.02) / a == Approx (1.0).margin (0.01));

    // The join is a crossfade, not a step: 4 ms each side of it the level is in between.
    CHECK (levelAt (out, 0.996, 0.002) / a > 0.9);
    CHECK (levelAt (out, 1.0, 0.002) / a > 0.55);
    CHECK (levelAt (out, 1.0, 0.002) / a < 1.1);   // equal power: a small rise when the takes agree
    CHECK (levelAt (out, 1.0045, 0.001) / a == Approx (0.5).margin (0.03));
    // Same phase in both takes, so the waveform never jumps.
    float jump = 0.0f;
    for (int i = (int) (0.99 * sr); i < (int) (1.01 * sr); ++i)
        jump = std::max (jump, std::abs (out.getSample (0, i) - out.getSample (0, i - 1)));
    CHECK (jump < 0.5f * (float) (2.0 * pi * 500.0 / sr) * 1.2f);
}

TEST_CASE ("Comps of MIDI takes play each part's notes", "[comp]")
{
    Project project;
    auto track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Keys");
    auto clip = doc::addClip (project, track, 0, 3840);
    auto first = doc::addTake (project, clip, "Take 1", "recorded");
    auto second = doc::addTake (project, clip, "Take 2", "recorded");
    for (Tick t = 0; t < 3840; t += 960)
    {
        doc::addNote (project, first, 60, t, 480, 100);
        doc::addNote (project, second, 72, t, 480, 100);
    }
    project.beginGesture();
    REQUIRE (comp::useTake (project, clip, idOf (first), 0, 1920));

    ProcessorRegistry registry;
    registry.prepare (sr, 512);
    AssetPool pool;
    const auto plan = buildPlan (project.state(), pool, sr, registry);
    std::vector<float> pitches;
    for (const auto& n : plan->tracks[0].notes)
        pitches.push_back (n.pitch);
    CHECK (pitches == std::vector<float> { 60.0f, 60.0f, 72.0f, 72.0f });
}

// ---- Snapshots and comments ------------------------------------------------------------------------------

TEST_CASE ("Restoring a snapshot saves the present state first", "[history]")
{
    Project project;
    auto track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Keys");
    project.state().setProperty (ids::bpm, 100.0, nullptr);

    project.beginGesture();
    const auto snap = snapshots::take (project, "");
    CHECK (snap.getProperty (ids::name).toString() == "Snapshot 1");
    const auto before = io::projectToJson (project.state());

    project.beginGesture();
    project.state().setProperty (ids::bpm, 140.0, project.um());
    track.setProperty (ids::name, "Piano", project.um());
    doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Vox");
    const auto edited = io::projectToJson (project.state());

    project.beginGesture ("Restore");
    REQUIRE (snapshots::restore (project, idOf (snap)));
    CHECK ((double) project.state().getProperty (ids::bpm) == 100.0);
    CHECK (doc::container (project.state(), ids::TRACKS).getNumChildren() == 1);
    CHECK (doc::container (project.state(), ids::TRACKS).getChild (0).getProperty (ids::name).toString() == "Keys");

    // Two snapshots now: the one restored and "Before restoring Snapshot 1" holding the edited song.
    const auto all = doc::container (project.state(), ids::SNAPSHOTS);
    REQUIRE (all.getNumChildren() == 2);
    CHECK (all.getChild (1).getProperty (ids::name).toString() == "Before restoring Snapshot 1");
    CHECK ((double) all.getChild (1).getChildWithName (ids::PROJECT).getProperty (ids::bpm) == 140.0);

    // Restoring is one undo step.
    project.undo().undo();
    CHECK (io::projectToJson (project.state()) == edited);
    project.undo().redo();
    CHECK ((double) project.state().getProperty (ids::bpm) == 100.0);

    // Snapshots survive saving, and ids inside them never clash with new ones.
    juce::String error;
    const auto reloaded = io::projectFromJson (io::projectToJson (project.state()), error);
    CHECK (doc::container (reloaded, ids::SNAPSHOTS).getNumChildren() == 2);
    CHECK (snapshots::nextName (project.state()) == "Snapshot 3");
    CHECK_FALSE (snapshots::restore (project, "missing"));
    juce::ignoreUnused (before);
}

TEST_CASE ("Timeline comments", "[history]")
{
    Project project;
    project.beginGesture();
    const auto late = comments::add (project, 7680, "  Louder here ");
    const auto early = comments::add (project, 960, "Check the timing");
    const auto list = doc::container (project.state(), ids::COMMENTS);
    REQUIRE (list.getNumChildren() == 2);
    CHECK (list.getChild (0) == early);   // kept in time order
    CHECK (late.getProperty (ids::text).toString() == "Louder here");

    project.beginGesture();
    CHECK (comments::edit (project, idOf (late), "Much louder"));
    CHECK (late.getProperty (ids::text).toString() == "Much louder");
    project.beginGesture();
    CHECK (comments::remove (project, idOf (early)));
    CHECK (list.getNumChildren() == 1);
    project.undo().undo();
    CHECK (list.getNumChildren() == 2);
    CHECK_FALSE (comments::edit (project, "nope", "x"));
}

// ---- Workflows ---------------------------------------------------------------------------------------------

TEST_CASE ("Workflows preview a table, skip excluded rows, and apply as one undo step", "[workflows]")
{
    Project project;
    AssetPool pool;
    project.state().setProperty (ids::bpm, 120.0, nullptr);
    doc::addSection (project, "Verse", 0, 7680);
    doc::addSection (project, "Chorus", 7680, 15360);
    auto vox = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Lead vocal");
    const auto loud = test::addGeneratedAsset (project, pool, 4 * 48000, sr, [] (std::int64_t i) { return 0.99f * (float) std::sin (i * 0.05); });
    auto r1 = test::addAudioRegion (project, vox, loud, 0, 3840);
    auto r2 = test::addAudioRegion (project, vox, loud, 7680, 3840);
    auto r3 = test::addAudioRegion (project, vox, loud, 11520, 3840);
    r3.setProperty (ids::fadeIn, 0.02, nullptr);
    r3.setProperty (ids::fadeOut, 0.02, nullptr);

    SECTION ("short fades")
    {
        auto rows = workflows::propose ("shortFades", project, pool);
        REQUIRE (rows.size() == 2);   // r3 already has fades
        CHECK (rows[0].change == "Fade in 10 ms, fade out 10 ms");
        rows[1].included = false;
        const auto result = workflows::apply (project, "Add short fades", rows);
        CHECK (result.applied == 1);
        CHECK ((double) r1.getProperty (ids::fadeIn) == Approx (0.01));
        CHECK ((double) r2.getProperty (ids::fadeIn) == 0.0);
        project.undo().undo();
        CHECK ((double) r1.getProperty (ids::fadeIn) == 0.0);
    }

    SECTION ("name by section")
    {
        const auto rows = workflows::propose ("nameBySection", project, pool);
        REQUIRE (rows.size() == 3);
        CHECK (rows[1].change == "Call it \"Chorus lead vocal\"");
        workflows::apply (project, "Name", rows);
        CHECK (r1.getProperty (ids::name).toString() == "Verse lead vocal");
        CHECK (workflows::propose ("nameBySection", project, pool).empty());
    }

    SECTION ("trim loud regions; locks and stale values are rechecked")
    {
        auto rows = workflows::propose ("trimLoud", project, pool);
        REQUIRE (rows.size() == 3);
        CHECK (rows[0].change.startsWith ("Peaks at -0.1 dBFS"));
        r2.setProperty (ids::locked, true, nullptr);           // locked after the preview
        r3.setProperty (ids::gainDb, -3.0, nullptr);           // changed after the preview
        const auto result = workflows::apply (project, "Trim", rows);
        CHECK (result.applied == 1);
        CHECK (result.skipped == 2);
        CHECK ((double) r1.getProperty (ids::gainDb) == Approx (-0.9));
        CHECK (result.message.contains ("left 2 alone"));
    }

    SECTION ("Hear proposed plays a changed copy and leaves the song alone")
    {
        const auto rows = workflows::propose ("shortFades", project, pool);
        const auto before = io::projectToJson (project.state());
        const auto copy = workflows::previewTree (project, rows);
        CHECK (io::projectToJson (project.state()) == before);
        CHECK ((double) doc::findById (copy, idOf (r1)).getProperty (ids::fadeIn) == Approx (0.01));
    }
}

TEST_CASE ("Quantize MIDI workflow works from the performance and leaves patterns alone", "[workflows]")
{
    Project project;
    AssetPool pool;
    auto keys = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Keys");
    auto clip = doc::addClip (project, keys, 0, 3840);
    auto take = doc::addTake (project, clip, "Take 1", "recorded");
    doc::addNote (project, take, 60, 10, 200, 100);
    doc::addNote (project, take, 62, 480, 200, 100);
    doc::addNote (project, take, 64, 975, 200, 100);
    auto rows = workflows::propose ("quantizeMidi", project, pool);
    REQUIRE (rows.size() == 1);
    CHECK (rows[0].change == "2 of 3 notes off the 1/16 grid");

    const auto preview = workflows::previewTree (project, rows);
    CHECK (doc::getTick (doc::activeTake (doc::findById (preview, idOf (clip))).getChild (2), ids::t) == 960);
    workflows::apply (project, "Quantize", rows);
    CHECK (doc::getTick (take.getChild (0), ids::t) == 0);
    CHECK (doc::getTick (take.getChild (2), ids::t) == 960);
    CHECK (doc::getTick (take.getChild (2), ids::ot) == 975);
    CHECK (workflows::propose ("quantizeMidi", project, pool).empty());
    CHECK (workflows::all().size() == 4);
}

// ---- Auto-save ------------------------------------------------------------------------------------------------

TEST_CASE ("Auto-save never touches the user's file, and recovers", "[autosave]")
{
    test::TempDir temp;
    for (const auto& e : autosave::list())
        e.file.deleteFile();

    Project project;
    project.state().setProperty (ids::title, "My Song", nullptr);
    doc::addTrack (project, TrackKind::Midi, Family::Keys, "Keys");
    const auto file = temp.dir.getChildFile ("My Song.take");
    REQUIRE (io::saveProject (project, file).wasOk());
    const auto saved = file.loadFileAsString();

    project.state().setProperty (ids::bpm, 133.0, nullptr);
    REQUIRE (autosave::write (project, "song1").wasOk());
    CHECK (file.loadFileAsString() == saved);
    CHECK (autosave::list().front().file.getParentDirectory() == paths::autosaveDir());
    CHECK (paths::autosaveDir().isAChildOf (paths::userDir()));
    CHECK_FALSE (paths::userDir().isAChildOf (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".take")));

    const auto entries = autosave::list();
    REQUIRE (entries.size() == 1);
    CHECK (entries[0].title == "My Song");
    CHECK (entries[0].original == file);
    juce::String error;
    auto recovered = autosave::recover (entries[0], error);
    REQUIRE (recovered != nullptr);
    CHECK ((double) recovered->state().getProperty (ids::bpm) == 133.0);
    CHECK (recovered->file() == juce::File());   // Save asks where; the original stays as it was

    // Only the newest 20 are kept.
    for (int i = 0; i < 25; ++i)
        REQUIRE (autosave::write (project, "many" + juce::String (i)).wasOk());
    CHECK ((int) autosave::list().size() == autosave::keep);
    for (const auto& e : autosave::list())
        e.file.deleteFile();
}

// ---- Deliverables, bounce, MIDI export, import ------------------------------------------------------------------

namespace
{
struct Song
{
    Project project;
    AssetPool pool;
    juce::ValueTree vox, keys, drums, group;

    Song()
    {
        project.state().setProperty (ids::title, "Test Song", nullptr);
        project.state().setProperty (ids::bpm, 120.0, nullptr);
        doc::addSection (project, "Verse", 0, 3840);
        doc::addSection (project, "Chorus", 3840, 7680);
        group = doc::addTrack (project, TrackKind::Group, Family::Group, "Band");
        keys = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Keys");
        keys.setProperty (ids::group, idOf (group), nullptr);
        drums = doc::addTrack (project, TrackKind::Drums, Family::DrumMachine, "Beat");
        vox = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Vox");
        const auto tone = test::addGeneratedAsset (project, pool, 4 * 48000, sr, [] (std::int64_t i) { return 0.3f * (float) std::sin (i * 0.03); });
        test::addAudioRegion (project, vox, tone, 0, 7680);
        auto clip = doc::addClip (project, keys, 0, 7680);
        auto take = doc::addTake (project, clip, "Take 1", "drawn");
        for (Tick t = 0; t < 7680; t += 960)
            doc::addNote (project, take, 60, t, 480, 100);
        auto beat = doc::addClip (project, drums, 0, 3840);
        auto beatTake = doc::addTake (project, beat, "Take 1", "drawn");
        doc::addNote (project, beatTake, 36, 0, 120, 110);
        doc::addNote (project, beatTake, 42, 480, 120, 90);
    }
};
} // namespace

TEST_CASE ("Deliverables: which tracks each one hears", "[deliverables]")
{
    Song song;
    song.vox.setProperty (ids::solo, true, nullptr);   // solos are cleared for deliverables
    const auto inst = deliverables::instrumentalOf (song.project.state());
    const auto heardInst = computeAudible (mixFlagsOf (inst));
    CHECK (heardInst == std::vector<bool> { true, true, true, false });
    const auto acap = deliverables::acappellaOf (song.project.state());
    CHECK (computeAudible (mixFlagsOf (acap)) == std::vector<bool> { false, false, false, true });

    const auto stems = deliverables::stemsOf (song.project.state());
    REQUIRE (stems.size() == 3);   // Band (with Keys), Beat, Vox
    CHECK (stems[0].first == "Band");
    CHECK (computeAudible (mixFlagsOf (stems[0].second)) == std::vector<bool> { true, true, false, false });
    CHECK (deliverables::snippetStart (song.project.state()) == 3840);
    CHECK (deliverables::fileNameFor (song.project.state(), "stem - Vox") == "Test Song - stem - Vox.wav");
}

TEST_CASE ("Deliverables: every file is written, the same every time", "[deliverables]")
{
    Song song;
    test::TempDir temp;
    deliverables::Options options;
    options.instrumental = options.acappella = options.stems = options.snippet = true;
    options.snippetSeconds = 15;
    int calls = 0;
    const auto out = deliverables::exportAll (song.project.state(), song.pool, temp.dir.getChildFile ("Out"), options,
                                              [&] (double, const juce::String&) { ++calls; return true; });
    INFO (out.message);
    REQUIRE (out.ok);
    CHECK (out.files.size() == 8);   // master, instrumental, a cappella, 3 stems, snippet, report
    CHECK (calls > 0);
    const auto folder = temp.dir.getChildFile ("Out");
    for (const auto* name : { "Test Song - master.wav", "Test Song - instrumental.wav", "Test Song - a cappella.wav",
                              "Test Song - stem - Band.wav", "Test Song - stem - Beat.wav", "Test Song - stem - Vox.wav",
                              "Test Song - snippet 15 s.wav", "Test Song - loudness.txt" })
        CHECK (folder.getChildFile (name).existsAsFile());
    CHECK (folder.getChildFile ("Test Song - loudness.txt").loadFileAsString().contains ("Integrated loudness"));
    CHECK (out.loudness.integrated > -40.0);

    // The snippet is exactly 15 s from the chorus, fading out.
    juce::String error;
    const auto snippet = AssetPool::decodeFile ("s", folder.getChildFile ("Test Song - snippet 15 s.wav"), error);
    REQUIRE (snippet != nullptr);
    CHECK (snippet->numSamples() == 15 * 48000);
    CHECK (snippet->audio.getMagnitude (0, (int) snippet->numSamples() - 100, 100) < 0.01f);

    // The a cappella is the vocal alone: the same as the vocal stem.
    const auto a = AssetPool::decodeFile ("a", folder.getChildFile ("Test Song - a cappella.wav"), error);
    const auto v = AssetPool::decodeFile ("v", folder.getChildFile ("Test Song - stem - Vox.wav"), error);
    CHECK (test::identical (a->audio, v->audio));

    // Again: the same bytes.
    const auto again = deliverables::exportAll (song.project.state(), song.pool, temp.dir.getChildFile ("Again"), options);
    REQUIRE (again.ok);
    juce::MemoryBlock m1, m2;
    folder.getChildFile ("Test Song - master.wav").loadFileAsData (m1);
    temp.dir.getChildFile ("Again").getChildFile ("Test Song - master.wav").loadFileAsData (m2);
    CHECK (m1 == m2);

    // Stopping part way.
    const auto stopped = deliverables::exportAll (song.project.state(), song.pool, temp.dir.getChildFile ("Stopped"), options,
                                                  [] (double p, const juce::String&) { return p < 0.3; });
    CHECK (stopped.cancelled);
}

TEST_CASE ("Cycle bounce is exactly the cycle range", "[deliverables]")
{
    Song song;
    test::TempDir temp;
    const auto file = temp.dir.getChildFile ("cycle.wav");
    song.project.state().setProperty (ids::loopEnd, 0, nullptr);
    CHECK (deliverables::bounceCycle (song.project.state(), song.pool, file).failed());   // no range yet
    song.project.state().setProperty (ids::loopStart, 1920, nullptr);
    song.project.state().setProperty (ids::loopEnd, 5760, nullptr);
    REQUIRE (deliverables::bounceCycle (song.project.state(), song.pool, file).wasOk());
    juce::String error;
    const auto audio = AssetPool::decodeFile ("c", file, error);
    REQUIRE (audio != nullptr);
    CHECK (audio->numSamples() == 2 * 48000);
}

TEST_CASE ("MIDI export writes the notes as heard; import reads them back", "[deliverables][import]")
{
    Song song;
    test::TempDir temp;
    song.keys.getChildWithName (ids::CLIPS).getChild (0).setProperty (ids::transpose, 2, nullptr);
    const auto file = temp.dir.getChildFile ("song.mid");
    REQUIRE (deliverables::exportMidi (song.project.state(), file).wasOk());

    juce::FileInputStream in (file);
    juce::MidiFile midi;
    REQUIRE (midi.readFrom (in));
    CHECK (midi.getTimeFormat() == 960);
    REQUIRE (midi.getNumTracks() == 3);   // tempo track, Keys, Beat
    int keysNotes = 0, drumNotes = 0;
    for (const auto* e : *midi.getTrack (1))
        if (e->message.isNoteOn())
        {
            ++keysNotes;
            CHECK (e->message.getNoteNumber() == 62);
            CHECK (std::fmod (e->message.getTimeStamp(), 960.0) == 0.0);
        }
    for (const auto* e : *midi.getTrack (2))
        if (e->message.isNoteOn())
        {
            ++drumNotes;
            CHECK (e->message.getChannel() == 10);
        }
    CHECK (keysNotes == 8);
    CHECK (drumNotes == 2);

    // Import it into an empty song.
    Project fresh;
    AssetPool pool;
    fresh.beginGesture();
    const auto result = importing::importFiles (fresh, pool, { file }, 0);
    INFO (result.message);
    REQUIRE (result.tracks.size() == 2);
    const auto first = doc::findById (fresh.state(), result.tracks[0]);
    CHECK (first.getProperty (ids::name).toString() == "Song Keys");
    CHECK (doc::kindOf (doc::findById (fresh.state(), result.tracks[1])) == TrackKind::Drums);
    CHECK (result.message.contains ("120 BPM"));
    const auto clip = first.getChildWithName (ids::CLIPS).getChild (0);
    CHECK (doc::getTick (clip, ids::length) == 7680);
    CHECK (doc::activeTake (clip).getNumChildren() == 8);
    fresh.undo().undo();
    CHECK (doc::container (fresh.state(), ids::TRACKS).getNumChildren() == 0);
}

TEST_CASE ("Importing audio names the track from the file and reports the tempo", "[import]")
{
    test::TempDir temp;
    // Clicks every half second: 120 BPM.
    juce::AudioBuffer<float> clicks (1, 8 * 48000);
    clicks.clear();
    for (double t = 0.1; t < 8.0; t += 0.5)
        for (int i = 0; i < 400; ++i)
            clicks.setSample (0, (int) (t * sr) + i, (float) (std::sin (i * 0.7) * std::exp (-i / 80.0)));
    const auto source = temp.dir.getChildFile ("kick_loop-01.wav");
    REQUIRE (writeWav24 (clicks, sr, source).wasOk());

    Project project;
    project.state().setProperty (ids::bpm, 120.0, nullptr);
    project.setAudioFolder (temp.dir.getChildFile ("Song Audio"));
    AssetPool pool;
    project.beginGesture();
    const auto result = importing::importFiles (project, pool, { source, temp.dir.getChildFile ("notes.txt") }, 3840);
    INFO (result.message);
    REQUIRE (result.tracks.size() == 1);
    const auto track = doc::findById (project.state(), result.tracks[0]);
    CHECK (track.getProperty (ids::name).toString() == "Kick loop 01");
    CHECK (doc::familyOf (track) == Family::Drums);
    CHECK (result.message.contains ("about 120 BPM"));
    CHECK (result.message.contains ("notes.txt: TAKE imports audio"));
    const auto clip = track.getChildWithName (ids::CLIPS).getChild (0);
    CHECK (doc::getTick (clip, ids::start) == 3840);
    CHECK (doc::getTick (clip, ids::length) == 8 * 1920);
    CHECK (project.audioFolder().getChildFile ("kick_loop-01.wav").existsAsFile());
    CHECK (pool.contains (doc::activeTake (clip).getProperty (ids::asset).toString()));

    CHECK (importing::familyFor ("Lead Vox") == Family::Vocals);
    CHECK (importing::familyFor ("Sub bass") == Family::Bass);
    CHECK (importing::familyFor ("Acoustic gtr") == Family::Guitar);
    CHECK (importing::familyFor ("Rhodes") == Family::Keys);
}
