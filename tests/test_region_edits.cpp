#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "core/Doc.h"
#include "core/Project.h"
#include "core/RegionEdits.h"

using namespace take;

namespace
{
struct Song
{
    Project project;
    juce::ValueTree keys, bass, vocal;
    juce::ValueTree a, b, v;

    Song()
    {
        keys = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Keys");
        bass = doc::addTrack (project, TrackKind::Midi, Family::Bass, "Bass");
        vocal = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Vocal");
        a = edits::addEmptyRegion (project, keys, 0, 3840);
        auto take = doc::activeTake (a);
        doc::addNote (project, take, 60, 100, 200, 90);
        doc::addNote (project, take, 64, 2000, 200, 90);
        b = edits::addEmptyRegion (project, keys, 7680, 3840);
        v = doc::addClip (project, vocal, 3840, 3840, "Vocal");
        doc::addTake (project, v, "Take 1", "recorded");
        project.undo().clearUndoHistory();
    }

    static juce::String id (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }
    static Tick start (const juce::ValueTree& n) { return doc::getTick (n, ids::start); }
    static Tick length (const juce::ValueTree& n) { return doc::getTick (n, ids::length); }
};
} // namespace

TEST_CASE ("Moving regions keeps them together and never before the start", "[edits]")
{
    Song s;
    s.project.beginGesture();
    CHECK (edits::moveRegions (s.project, { Song::id (s.a), Song::id (s.b) }, 960) == 2);
    CHECK (Song::start (s.a) == 960);
    CHECK (Song::start (s.b) == 7680 + 960);

    s.project.beginGesture();
    edits::moveRegions (s.project, { Song::id (s.a), Song::id (s.b) }, -100000);
    CHECK (Song::start (s.a) == 0);
    CHECK (Song::start (s.b) == 7680);   // moved by the same amount as a

    // Between tracks of the same kind only.
    s.project.beginGesture();
    edits::moveRegions (s.project, { Song::id (s.a) }, 0, Song::id (s.bass));
    CHECK (doc::trackOf (s.a) == s.bass);
    s.project.beginGesture();
    edits::moveRegions (s.project, { Song::id (s.a) }, 0, Song::id (s.vocal));
    CHECK (doc::trackOf (s.a) == s.bass);

    // Each was one undo step.
    REQUIRE (s.project.undo().undo());
    REQUIRE (s.project.undo().undo());
    CHECK (doc::trackOf (s.a) == s.keys);
}

TEST_CASE ("Locked regions and regions on locked tracks are never edited", "[edits]")
{
    Song s;
    s.a.setProperty (ids::locked, true, nullptr);
    s.vocal.setProperty (ids::locked, true, nullptr);
    const juce::StringArray all { Song::id (s.a), Song::id (s.b), Song::id (s.v) };
    const auto before = s.project.state().createCopy();

    s.project.beginGesture();
    CHECK (edits::moveRegions (s.project, all, 960) == 1);
    CHECK (edits::deleteRegions (s.project, { Song::id (s.a), Song::id (s.v) }) == 0);
    CHECK (edits::splitRegions (s.project, { Song::id (s.a) }, 1920).isEmpty());
    CHECK (edits::trimEnd (s.project, { Song::id (s.a) }, 960) == 0);
    CHECK (edits::adjustGain (s.project, { Song::id (s.v) }, 3.0) == 0);
    CHECK (Song::start (s.a) == 0);

    // Unlocking is allowed.
    CHECK (edits::setRegionProperty (s.project, { Song::id (s.a) }, ids::locked, false) == 1);
    REQUIRE (s.project.undo().undo());
    CHECK (s.project.state().isEquivalentTo (before));
}

TEST_CASE ("Trimming the start keeps the content in place", "[edits]")
{
    Song s;
    s.project.beginGesture();
    CHECK (edits::trimStart (s.project, { Song::id (s.a) }, 480) == 1);
    CHECK (Song::start (s.a) == 480);
    CHECK (Song::length (s.a) == 3840 - 480);
    CHECK (doc::getTick (s.a, ids::offset) == 480);

    // It cannot reach before the content's beginning, nor shrink below the minimum.
    edits::trimStart (s.project, { Song::id (s.a) }, -100000);
    CHECK (Song::start (s.a) == 0);
    CHECK (doc::getTick (s.a, ids::offset) == 0);
    edits::trimStart (s.project, { Song::id (s.a) }, 100000);
    CHECK (Song::length (s.a) == edits::minRegionLength);

    edits::trimEnd (s.project, { Song::id (s.b) }, -100000);
    CHECK (Song::length (s.b) == edits::minRegionLength);
}

TEST_CASE ("Splitting makes two regions that together play the same notes", "[edits]")
{
    Song s;
    s.a.setProperty (ids::fadeIn, 0.1, nullptr);
    s.a.setProperty (ids::fadeOut, 0.2, nullptr);
    s.project.beginGesture();
    const auto made = edits::splitRegions (s.project, { Song::id (s.a) }, 1920);
    REQUIRE (made.size() == 1);
    const auto right = doc::findById (s.project.state(), made[0]);

    CHECK (Song::length (s.a) == 1920);
    CHECK (Song::start (right) == 1920);
    CHECK (Song::length (right) == 1920);
    CHECK (doc::getTick (right, ids::offset) == 1920);
    CHECK ((double) s.a.getProperty (ids::fadeOut) == 0.0);    // the cut has no fades
    CHECK ((double) right.getProperty (ids::fadeIn) == 0.0);
    CHECK ((double) right.getProperty (ids::fadeOut) == 0.2);

    // The right part has its own take and notes with fresh ids, and points at its own take.
    const auto rightTake = doc::activeTake (right);
    CHECK (rightTake.isValid());
    CHECK (rightTake != doc::activeTake (s.a));
    CHECK (rightTake.getProperty (ids::id) != doc::activeTake (s.a).getProperty (ids::id));
    CHECK (right.getProperty (ids::activeTake) == rightTake.getProperty (ids::id));
    CHECK (rightTake.getNumChildren() == 2);
    CHECK (rightTake.getChild (0).getProperty (ids::id) != doc::activeTake (s.a).getChild (0).getProperty (ids::id));

    // Splitting outside the region does nothing.
    CHECK (edits::splitRegions (s.project, { Song::id (s.b) }, 100).isEmpty());
}

TEST_CASE ("Duplicate places copies after the selection; repeat places them back to back", "[edits]")
{
    Song s;
    s.project.beginGesture();
    const auto copies = edits::duplicateRegions (s.project, { Song::id (s.a), Song::id (s.b) });
    REQUIRE (copies.size() == 2);
    // The selection spans 0 .. 11520, so copies start 11520 later.
    CHECK (Song::start (doc::findById (s.project.state(), copies[0])) == 11520);
    CHECK (Song::start (doc::findById (s.project.state(), copies[1])) == 7680 + 11520);

    s.project.beginGesture();
    const auto repeats = edits::repeatRegion (s.project, Song::id (s.v), 3);
    REQUIRE (repeats.size() == 3);
    for (int i = 0; i < 3; ++i)
        CHECK (Song::start (doc::findById (s.project.state(), repeats[i])) == 3840 + (i + 1) * 3840);

    REQUIRE (s.project.undo().undo());
    REQUIRE (s.project.undo().undo());
    CHECK (doc::container (s.project.state(), ids::TRACKS).getChild (0).getChildWithName (ids::CLIPS).getNumChildren() == 2);
}

TEST_CASE ("Region adjustments fit the region's kind", "[edits]")
{
    Song s;
    const juce::StringArray both { Song::id (s.a), Song::id (s.v) };
    s.project.beginGesture();
    CHECK (edits::adjustFade (s.project, both, true, 0.25) == 1);          // audio only
    CHECK ((double) s.v.getProperty (ids::fadeIn) == Catch::Approx (0.25));
    CHECK (edits::adjustFade (s.project, both, false, 100.0) == 1);        // never past the region
    CHECK ((double) s.v.getProperty (ids::fadeOut) == Catch::Approx (2.0));
    CHECK (edits::transpose (s.project, both, 2) == 1);                    // MIDI only
    CHECK ((int) s.a.getProperty (ids::transpose) == 2);
    CHECK (edits::adjustGain (s.project, both, -1.5) == 2);
    CHECK ((double) s.v.getProperty (ids::gainDb) == -1.5);

    // Quantize from the performed onsets.
    CHECK (edits::quantize (s.project, both, 240, 1.0) == 1);
    const auto take = doc::activeTake (s.a);
    CHECK (doc::getTick (take.getChild (0), ids::t) == 0);
    CHECK (doc::getTick (take.getChild (1), ids::t) == 1920);
    CHECK (doc::getTick (take.getChild (1), ids::ot) == 2000);
}
