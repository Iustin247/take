#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "EngineTestUtil.h"
#include "ai/Generate.h"
#include "ai/PluginAdvisor.h"
#include "ai/Sanitize.h"
#include "ai/Words.h"
#include "core/FxTable.h"
#include "core/ProjectIO.h"
#include "engine/DemoSong.h"
#include "ui/Session.h"
#include "TestUtil.h"

using namespace take;
using namespace take::ai;
using Catch::Approx;

namespace
{
juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

std::unique_ptr<Project> demoSong()
{
    juce::String error;
    auto tree = io::projectFromJson (demo::projectJson(), error);
    REQUIRE (error.isEmpty());
    return std::make_unique<Project> (tree);
}

juce::ValueTree named (const juce::ValueTree& root, const juce::Identifier& type, const juce::String& name)
{
    juce::ValueTree found;
    doc::forEach (root, type, [&] (const juce::ValueTree& n) { if (! found.isValid() && n.getProperty (ids::name).toString() == name) found = n; });
    return found;
}
} // namespace

TEST_CASE ("Planning: an empty song gets a form, a progression in the key and the four roles", "[generate]")
{
    Project project;
    project.state().setProperty (ids::keyTonic, 2, nullptr);   // D minor
    project.state().setProperty (ids::keyMinor, true, nullptr);
    const auto plan = makePlan (project.state(), {}, WriteMode::NewVersion);
    CHECK (plan.emptySong);
    REQUIRE (plan.sections.size() == 6);
    CHECK ((plan.sections[0].name == "Intro" && plan.sections[0].numBars == 4));
    CHECK ((plan.sections[4].base == "Chorus" && plan.sections[4].firstBar == 28));
    CHECK (plan.totalBars() == 40);
    CHECK ((plan.firstBar == 0 && plan.numBars == 40));
    CHECK_FALSE (plan.chordsFromSong);
    CHECK ((plan.chords[0].root == 2 && plan.chords[0].minor));      // i
    CHECK ((plan.chords[1].root == 10 && ! plan.chords[1].minor));   // VI
    REQUIRE (plan.parts.size() == 4);
    CHECK ((plan.parts[0].role == Role::Keys && plan.parts[3].role == Role::Lead));
    CHECK (plan.parts[2].trackId.isEmpty());                           // new tracks
    CHECK (plan.describe() == "Writes keys (new track), bass (new track), drums (new track) and lead (new track) over the whole song (40 bars).");
}

TEST_CASE ("Planning: chords from the song's MIDI; audio covers its role; locked tracks are left alone", "[generate]")
{
    Project project;
    project.state().setProperty (ids::bpm, 120.0, nullptr);
    auto keys = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Piano");
    auto clip = doc::addClip (project, keys, 0, 3840 * 2);
    auto take = doc::addTake (project, clip, "Take 1", "drawn");
    for (int p : { 60, 64, 67 }) doc::addNote (project, take, p, 0, 3840, 90);          // C major
    for (int p : { 57, 60, 64 }) doc::addNote (project, take, p, 3840, 3840, 90);       // A minor
    doc::addTrack (project, TrackKind::Audio, Family::Drums, "Live drums");
    auto locked = doc::addTrack (project, TrackKind::Midi, Family::Bass, "Bass");
    locked.setProperty (ids::locked, true, nullptr);

    const auto plan = makePlan (project.state(), {}, WriteMode::NewVersion);
    CHECK (plan.chordsFromSong);
    CHECK ((plan.chords[0].root == 0 && ! plan.chords[0].minor));
    CHECK ((plan.chords[1].root == 9 && plan.chords[1].minor));
    juce::StringArray roles;
    for (const auto& p : plan.parts)
        roles.add (roleName (p.role) + (p.trackId.isEmpty() ? "+" : ""));
    CHECK (roles == juce::StringArray { "keys", "bass+", "lead+" });   // drums are audio; the locked bass track is not touched

    const auto missing = makePlan (project.state(), {}, WriteMode::MissingOnly);
    for (const auto& p : missing.parts)
        CHECK (p.trackId != idOf (keys));                                  // the piano already has notes there

    const auto part = makePlan (project.state(), {}, WriteMode::Part, Role::Pad, idOf (keys));
    REQUIRE (part.parts.size() == 1);
    CHECK (part.parts[0].role == Role::Pad);
}

TEST_CASE ("The built-in composer: repeatable, in range, shared blocks, no drums or lead in the intro", "[generate]")
{
    Project project;
    const auto plan = makePlan (project.state(), {}, WriteMode::NewVersion);
    const auto a = compose (plan, 7), b = compose (plan, 7), c = compose (plan, 8);
    REQUIRE (a.parts.size() == 4);
    auto flat = [] (const Take& t) { juce::String s; for (const auto& p : t.parts) for (const auto& n : p.notes) s << n.pitch << ":" << n.t << ":" << n.d << ","; return s; };
    CHECK (flat (a) == flat (b));
    CHECK (flat (a) != flat (c));
    CHECK (a.engine == "Built in (not AI)");

    const Tick bar = 3840;
    for (const auto& part : a.parts)
    {
        INFO (roleName (part.role));
        CHECK_FALSE (part.notes.empty());
        const auto [lo, hi] = sanitize::pitchRange (part.role);
        for (const auto& n : part.notes)
        {
            CHECK ((n.pitch >= lo && n.pitch <= hi));
            CHECK ((n.t >= 0 && n.t + n.d <= 40 * bar));
            if (part.role == Role::Drums || part.role == Role::Lead)
                CHECK ((n.t >= 4 * bar && n.t < 36 * bar));   // not in the intro or outro
        }
    }
    // The two choruses share their block: the same notes, 16 bars apart (the progression lines up too).
    const auto& keys = a.parts[0];
    std::vector<std::pair<int, Tick>> first, second;
    for (const auto& n : keys.notes)
    {
        if (n.t >= 12 * bar && n.t < 20 * bar) first.push_back ({ n.pitch, n.t - 12 * bar });
        if (n.t >= 28 * bar && n.t < 36 * bar) second.push_back ({ n.pitch, n.t - 28 * bar });
    }
    CHECK_FALSE (first.empty());
    CHECK (first == second);
}

TEST_CASE ("Takes never touch audio or locked parts; keeping is one undo step that saves a snapshot first", "[generate]")
{
    auto project = demoSong();
    auto& root = project->state();
    auto piano = named (root, ids::TRACK, "Felt piano");
    auto lockedRegion = named (root, ids::CLIP, "Verse piano");
    lockedRegion.setProperty (ids::locked, true, nullptr);
    auto lockedTrack = named (root, ids::TRACK, "Synth bass");
    lockedTrack.setProperty (ids::locked, true, nullptr);
    project->undo().clearUndoHistory();

    auto untouched = [&]
    {
        juce::StringArray parts;
        for (const auto& t : doc::container (root, ids::TRACKS))
            if (doc::kindOf (t) == TrackKind::Audio || (bool) t.getProperty (ids::locked, false))
                parts.add (io::treeToJson (t));
        parts.add (io::treeToJson (lockedRegion));
        return parts.joinIntoString ("\n");
    };
    const auto before = io::projectToJson (root);
    const auto fixedBefore = untouched();

    const auto plan = makePlan (root, {}, WriteMode::NewVersion);
    for (const auto& p : plan.parts)
        CHECK (p.trackId != idOf (lockedTrack));
    auto take = compose (plan, 3);

    // Listening: a changed copy; the song does not change.
    const auto copy = preview (*project, take, plan);
    CHECK (io::projectToJson (root) == before);
    CHECK_FALSE (copy.isEquivalentTo (root));

    const auto made = keep (*project, take, plan);
    CHECK_FALSE (made.isEmpty());
    CHECK (untouched() == fixedBefore);
    const auto snapshots = doc::container (root, ids::SNAPSHOTS);
    REQUIRE (snapshots.getNumChildren() == 1);
    CHECK (snapshots.getChild (0).getProperty (ids::name).toString() == "Before take 1");
    // Nothing was written over the locked region.
    const Tick ls = doc::getTick (lockedRegion, ids::start), le = ls + doc::getTick (lockedRegion, ids::length);
    for (const auto& c : piano.getChildWithName (ids::CLIPS))
        if (made.contains (idOf (c)))
            for (const auto& n : doc::activeTake (c))
            {
                const Tick t = doc::getTick (c, ids::start) + doc::getTick (n, ids::t);
                CHECK ((t + doc::getTick (n, ids::d) <= ls || t >= le));
            }

    project->undo().undo();
    CHECK (io::projectToJson (root) == before);
}

TEST_CASE ("Drum notes become step patterns; identical bars share one", "[generate]")
{
    Project project;
    auto plan = makePlan (project.state(), {}, WriteMode::Part, Role::Drums);
    plan.firstBar = 4;
    plan.numBars = 8;
    auto take = compose (plan, 1);
    project.beginGesture();
    const auto made = apply (project, take, plan);
    REQUIRE (made.size() == 1);
    const auto region = doc::findById (project.state(), made[0]);
    juce::StringArray list;
    list.addTokens (region.getProperty (ids::pattern).toString(), ",", {});
    CHECK (list.size() == 8);
    juce::StringArray distinct = list;
    distinct.removeDuplicates (false);
    CHECK (distinct.size() < 8);          // repeating bars share their pattern
    CHECK (distinct.size() >= 2);         // the fill differs
}

TEST_CASE ("Describing a sound: 18 instruments, 28 groups, very, slightly and not", "[words]")
{
    CHECK (words::instruments().size() == 18);
    CHECK (words::adjectiveGroups().size() == 28);
    const auto start = *findFactorySound ("Felt Keys");

    const auto r = words::describe ("a warm, very bright pad", start);
    CHECK (r.changed);
    CHECK (r.understood.contains ("pad"));
    CHECK (r.understood.contains ("very bright"));
    const auto& pad = *findFactorySound ("Warm Pad");
    CHECK (r.idea1[pp::cutoff] > pad[pp::cutoff]);          // very bright beats warm
    CHECK (r.idea1.p != r.idea2.p);

    const auto notBright = words::describe ("not bright", start);
    CHECK (notBright.idea1[pp::cutoff] < start[pp::cutoff]);
    const auto slightly = words::describe ("slightly dark", start), very = words::describe ("very dark", start);
    CHECK (very.idea1[pp::cutoff] < slightly.idea1[pp::cutoff]);
    const auto darker = words::describe ("darker, more attack", start);
    CHECK (darker.idea1[pp::cutoff] < start[pp::cutoff]);
    CHECK (darker.idea1[pp::aAttack] <= start[pp::aAttack]);

    const auto none = words::describe ("xyzzy plugh", start);
    CHECK_FALSE (none.changed);
    CHECK (none.message.startsWith ("TAKE did not recognise"));
    CHECK (none.idea1.p == start.p);
    CHECK (words::describe ("warm frobnicated bass", start).unknown == juce::StringArray { "frobnicated" });
}

TEST_CASE ("Plugin ideas: measured per track, with a reason; a prompt builds a rack on the tempo", "[advisor]")
{
    Project project;
    AssetPool pool;
    project.state().setProperty (ids::bpm, 100.0, nullptr);
    auto spiky = doc::addTrack (project, TrackKind::Audio, Family::Keys, "Spiky");
    const auto clicks = test::addGeneratedAsset (project, pool, 4 * 48000, 48000.0, [] (std::int64_t i)
        { return (i % 12000) < 600 ? 0.9f * (float) std::sin (i * 0.3) * (float) std::exp (-(i % 12000) / 150.0) : 0.0f; });
    test::addAudioRegion (project, spiky, clicks, 0, 3840);
    auto vox = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Vox");
    const auto tone = test::addGeneratedAsset (project, pool, 4 * 48000, 48000.0, [] (std::int64_t i) { return 0.3f * (float) std::sin (i * 0.04); });
    test::addAudioRegion (project, vox, tone, 0, 3840);
    vox.setProperty (ids::reverbSend, 0.0, nullptr);

    const auto m = advisor::measure (project.state(), pool, idOf (spiky));
    CHECK (m.crestDb() > 15.0f);
    const auto ideas = advisor::suggest (project.state(), pool);
    REQUIRE (ideas.size() == 2);
    CHECK (ideas[0].name == "Compressor");
    CHECK (ideas[0].reason.contains ("above its average"));
    CHECK (ideas[1].name == "Echo");
    CHECK ((float) ideas[1].insert.getProperty (ids::p0) == Approx (0.45f));   // a dotted eighth at 100 BPM

    juce::StringArray understood;
    const auto idea = advisor::fromPrompt ("warm spacey echo, very wide", project.state(), idOf (vox), understood);
    REQUIRE (idea.insert.isValid());
    CHECK (understood == juce::StringArray { "warm", "wide", "echo", "spacious" });
    const auto layout = [&]
    {
        Project p2;
        auto t = doc::addTrack (p2, TrackKind::Audio, Family::Vocals, "V");
        plugins::addRack (p2, t, idea.insert);
        return layoutOf (t);
    }();
    REQUIRE (layout.slots.size() == 4);
    CHECK (layout.slots[2].fx == Fx::Echo);
    CHECK (layout.slots[2].p[0] == Approx (0.45f));
    understood.clear();
    CHECK_FALSE (advisor::fromPrompt ("blorp", project.state(), idOf (vox), understood).insert.isValid());
}

TEST_CASE ("Model answers are never trusted: clamped, dropped and capped", "[sanitize]")
{
    Project project;
    const auto plan = makePlan (project.state(), { Where::Kind::Bars, {}, 4, 4 }, WriteMode::NewVersion);   // bars 5-8
    juce::String json = R"({"parts":[
        {"role":"bass","notes":[[40,0,1,100],[90,1,1,100],[10,2,1,100],[40,-1,1,90],[40,99,1,90],["x",1,1,1],{"pitch":45,"start":3,"length":999,"velocity":500}]},
        {"role":"vocals","notes":[[60,0,1,100]]},
        {"role":"drums","notes":[[36,0,0.25,100],[60,1,0.25,100]]},
        {"role":"bass","notes":[[40,0,1,100]]}
    ],"extra":"ignored"})";
    juce::StringArray notes;
    const auto take = sanitize::take (juce::JSON::parse (json), plan, 1, "Test", notes);
    REQUIRE (take.parts.size() == 2);   // the vocals part and the second bass part are dropped
    const auto& bass = take.parts[0];
    REQUIRE (bass.notes.size() == 4);
    CHECK (bass.notes[1].pitch == 54);                  // 90 folded down into range
    CHECK (bass.notes[2].pitch == 34);                  // 10 folded up
    CHECK (bass.notes[0].t == 4 * 3840);                // beats from the plan's first bar
    CHECK (bass.notes[3].velocity == 127);
    CHECK (bass.notes[3].t + bass.notes[3].d == 8 * 3840);   // cut at the range's end
    CHECK (take.parts[1].notes.size() == 1);            // a drum note outside the kit is dropped, not moved
    CHECK (notes.size() >= 2);

    juce::String many = R"({"parts":[{"role":"keys","notes":[)";
    for (int i = 0; i < 5000; ++i)
        many << "[60," << (i % 16) / 4.0 << ",0.25,90]" << (i < 4999 ? "," : "");
    many << "]}]}";
    CHECK (sanitize::take (juce::JSON::parse (many), plan, 1, "Test", notes).parts[0].notes.size() == (size_t) sanitize::maxNotesPerPart);
    CHECK (sanitize::take (juce::JSON::parse ("[1,2,3]"), plan, 1, "Test", notes).parts.empty());

    const auto start = *findFactorySound ("Felt Keys");
    const auto p = sanitize::patch (juce::JSON::parse (R"({"name":"Loud","params":{"gainDb":999,"cutoff":"bright","nope":1,"aUnison":3.7}})"), start, notes);
    CHECK (p[pp::gainDb] == 12.0f);
    CHECK (p[pp::cutoff] == start[pp::cutoff]);
    CHECK (p[pp::aUnison] == 4.0f);
    CHECK (p.name == "Loud");

    const auto rack = sanitize::rack (juce::JSON::parse (R"({"name":"X","devices":[{"fx":"flanger"},{"fx":"echo","params":[50,2,-1]},
        {"fx":"drive"},{"fx":"width"},{"fx":"reverb"},{"fx":"chorus"}],
        "macros":[{"name":"A","moves":[{"device":0,"param":0,"from":0.1,"to":99},{"device":9,"param":0,"from":0,"to":1}]},{},{},{}]})"), notes);
    REQUIRE (rack.isValid());
    Project p3;
    auto t = doc::addTrack (p3, TrackKind::Audio, Family::Keys, "T");
    plugins::addRack (p3, t, rack);
    const auto layout = layoutOf (t);
    CHECK (layout.slots.size() == 4);
    CHECK (layout.slots[0].fx == Fx::Echo);
    CHECK ((double) rack.getChild (0).getProperty (ids::p0) == 2.0);   // time 50 s clamped to 2 s
    CHECK (layout.macros[0][0].size() == 1);
    CHECK (plugins::numControls (rack) == 3);
    CHECK_FALSE (sanitize::rack (juce::JSON::parse (R"({"devices":[{"fx":"laser"}]})"), notes).isValid());
}

TEST_CASE ("Generating on the opened demo song, as the app does", "[generate][session]")
{
    test::TempDir temp;
    ui::Session::Options o;
    o.openAudioDevice = false;
    o.openMidi = false;
    o.usePrefs = false;
    ui::Session session (o);
    REQUIRE (session.openDemo (temp.dir).wasOk());
    const auto plan = makePlan (session.root(), {}, WriteMode::NewVersion);
    INFO (plan.describe());
    CHECK_FALSE (plan.parts.empty());
    CHECK ((int) plan.chords.size() >= plan.firstBar + plan.numBars);
    const auto take = compose (plan, 1);
    const auto copy = preview (session.project(), take, plan);
    session.hearCopy (copy, 0);
    session.pumpAudio (4096);
    session.stopHearing();
    CHECK_FALSE (take.parts.empty());
}
