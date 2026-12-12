#include <catch2/catch_test_macros.hpp>

#include "core/Doc.h"
#include "core/Project.h"

using namespace take;

namespace
{
struct UndoFixture
{
    Project project;
    juce::ValueTree track;
    double nowMs = 10'000.0;

    UndoFixture()
    {
        project.setUndoClockForTesting ([this] { return nowMs; });
        track = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Vocal");
        project.undo().clearUndoHistory();
    }

    // One wheel tick or key repeat on the pan knob.
    void nudgePan (double value, double afterMs)
    {
        nowMs += afterMs;
        project.beginControlEdit ("pan:" + track.getProperty (ids::id).toString());
        track.setProperty (ids::pan, value, project.um());
    }

    double pan() const { return (double) track.getProperty (ids::pan); }

    int undoSteps()
    {
        int steps = 0;
        while (project.undo().undo())
            ++steps;
        return steps;
    }
};
} // namespace

TEST_CASE ("Rapid edits of one control within a second join into one undo step", "[undo]")
{
    UndoFixture f;
    for (int i = 1; i <= 20; ++i)
        f.nudgePan (i * 0.01, 120.0);   // 20 key repeats, 120 ms apart: 2.4 s in all

    CHECK (f.pan() == 0.2);
    REQUIRE (f.project.undo().undo());
    CHECK (f.pan() == 0.0);
    CHECK (! f.project.undo().canUndo());
}

TEST_CASE ("A pause of more than a second starts a new undo step", "[undo]")
{
    UndoFixture f;
    f.nudgePan (0.1, 100.0);
    f.nudgePan (0.2, 100.0);
    f.nudgePan (0.3, 1001.0);   // after a pause
    f.nudgePan (0.4, 100.0);

    REQUIRE (f.project.undo().undo());
    CHECK (f.pan() == 0.2);
    REQUIRE (f.project.undo().undo());
    CHECK (f.pan() == 0.0);
}

TEST_CASE ("Edits of different controls are separate steps", "[undo]")
{
    UndoFixture f;
    f.nudgePan (0.5, 10.0);
    f.nowMs += 10.0;
    f.project.beginControlEdit ("gain:" + f.track.getProperty (ids::id).toString());
    f.track.setProperty (ids::gainDb, -3.0, f.project.um());

    CHECK (f.undoSteps() == 2);
}

TEST_CASE ("Every gesture begins a new undo step, however quick", "[undo]")
{
    UndoFixture f;

    // Two quick clicks on the mute button.
    f.project.beginGesture ("Mute");
    f.track.setProperty (ids::mute, true, f.project.um());
    f.nowMs += 50.0;
    f.project.beginGesture ("Mute");
    f.track.setProperty (ids::mute, false, f.project.um());

    REQUIRE (f.project.undo().undo());
    CHECK ((bool) f.track.getProperty (ids::mute));
    REQUIRE (f.project.undo().undo());
    CHECK (! (bool) f.track.getProperty (ids::mute));
}

TEST_CASE ("A whole drag is one undo step, even with pauses", "[undo]")
{
    UndoFixture f;
    auto clip = doc::addClip (f.project, f.track, 0, 3840);
    f.project.undo().clearUndoHistory();

    f.project.beginGesture ("Move region");   // mouse down
    for (int i = 1; i <= 30; ++i)
    {
        f.nowMs += (i == 15) ? 3000.0 : 16.0;   // the user holds still for 3 s mid-drag
        clip.setProperty (ids::start, (juce::int64) (i * 240), f.project.um());
    }

    CHECK (doc::getTick (clip, ids::start) == 30 * 240);
    REQUIRE (f.project.undo().undo());
    CHECK (doc::getTick (clip, ids::start) == 0);
    CHECK (! f.project.undo().canUndo());
}

TEST_CASE ("Edits after an undo never merge into the undone step", "[undo]")
{
    UndoFixture f;
    f.nudgePan (0.1, 10.0);
    REQUIRE (f.project.undo().undo());
    f.nudgePan (0.7, 10.0);   // same control, quickly

    CHECK (f.pan() == 0.7);
    REQUIRE (f.project.undo().undo());
    CHECK (f.pan() == 0.0);
    CHECK (! f.project.undo().canUndo());
    REQUIRE (f.project.undo().redo());
    CHECK (f.pan() == 0.7);
}
