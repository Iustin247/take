#include <catch2/catch_test_macros.hpp>

#include "core/Doc.h"
#include "core/EditList.h"
#include "core/Project.h"

using namespace take;

namespace
{
struct ThreeRegions
{
    Project project;
    juce::ValueTree track, a, b, c;

    ThreeRegions()
    {
        track = doc::addTrack (project, TrackKind::Audio, Family::Guitar, "Guitar");
        a = doc::addClip (project, track, 0, 3840, "A");
        b = doc::addClip (project, track, 3840, 3840, "B");
        c = doc::addClip (project, track, 7680, 3840, "C");
        project.undo().clearUndoHistory();
    }

    juce::String id (const juce::ValueTree& clip) const { return clip.getProperty (ids::id).toString(); }
};
} // namespace

TEST_CASE ("An edit list applies as one undo step", "[edits]")
{
    ThreeRegions s;
    const auto before = s.project.state().createCopy();

    const auto report = applyEdits (s.project, {
        { s.id (s.a), ids::fadeIn, 0.0, 0.01 },
        { s.id (s.b), ids::fadeIn, 0.0, 0.01 },
        { s.id (s.c), ids::name, "C", "Chorus guitar" },
    }, "Add short fades");

    CHECK (report.applied == 3);
    CHECK ((double) s.a.getProperty (ids::fadeIn) == 0.01);
    CHECK (s.c.getProperty (ids::name).toString() == "Chorus guitar");

    REQUIRE (s.project.undo().undo());
    CHECK (s.project.state().isEquivalentTo (before));
    CHECK (! s.project.undo().canUndo());
}

TEST_CASE ("Applying rechecks locks and stale values", "[edits]")
{
    ThreeRegions s;
    s.b.setProperty (ids::locked, true, nullptr);
    s.c.setProperty (ids::gainDb, -4.0, nullptr);   // changed since the edit was planned

    const auto report = applyEdits (s.project, {
        { s.id (s.a), ids::gainDb, 0.0, -2.0 },
        { s.id (s.b), ids::gainDb, 0.0, -2.0 },
        { s.id (s.c), ids::gainDb, 0.0, -2.0 },
        { "c999", ids::gainDb, 0.0, -2.0 },
    });

    REQUIRE (report.status.size() == 4);
    CHECK (report.status[0] == EditStatus::Applied);
    CHECK (report.status[1] == EditStatus::Locked);
    CHECK (report.status[2] == EditStatus::Stale);
    CHECK (report.status[3] == EditStatus::Missing);
    CHECK (report.applied == 1);
    CHECK (report.locked == 1);
    CHECK (report.stale == 1);
    CHECK (report.missing == 1);

    CHECK ((double) s.a.getProperty (ids::gainDb) == -2.0);
    CHECK ((double) s.b.getProperty (ids::gainDb) == 0.0);
    CHECK ((double) s.c.getProperty (ids::gainDb) == -4.0);

    // Undo takes back only what was applied.
    REQUIRE (s.project.undo().undo());
    CHECK ((double) s.a.getProperty (ids::gainDb) == 0.0);
    CHECK ((double) s.c.getProperty (ids::gainDb) == -4.0);
}

TEST_CASE ("A locked track protects its regions; unlocking is still allowed", "[edits]")
{
    ThreeRegions s;
    s.track.setProperty (ids::locked, true, nullptr);

    auto report = applyEdits (s.project, { { s.id (s.a), ids::start, (juce::int64) 0, (juce::int64) 960 } });
    CHECK (report.status[0] == EditStatus::Locked);
    CHECK (doc::getTick (s.a, ids::start) == 0);

    s.track.setProperty (ids::locked, false, nullptr);
    s.a.setProperty (ids::locked, true, nullptr);
    report = applyEdits (s.project, { { s.id (s.a), ids::locked, true, false } });
    CHECK (report.status[0] == EditStatus::Applied);
    CHECK (! (bool) s.a.getProperty (ids::locked));
}

TEST_CASE ("Edit lists only touch regions", "[edits]")
{
    ThreeRegions s;
    const auto trackId = s.track.getProperty (ids::id).toString();
    const auto report = applyEdits (s.project, { { trackId, ids::name, "Guitar", "Renamed" } });
    CHECK (report.status[0] == EditStatus::Missing);
    CHECK (s.track.getProperty (ids::name).toString() == "Guitar");
}
