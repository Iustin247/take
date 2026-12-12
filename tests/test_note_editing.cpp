#include <catch2/catch_test_macros.hpp>

#include "core/Doc.h"
#include "core/NoteEdits.h"
#include "core/PatternEdits.h"
#include "core/Project.h"
#include "core/RegionEdits.h"
#include "core/Scale.h"

#include <set>

using namespace take;

TEST_CASE ("Scales: membership and snap to scale", "[scale]")
{
    // D minor: D E F G A Bb C
    for (int pc : { 2, 4, 5, 7, 9, 10, 0 })
        CHECK (isInScale (60 + ((pc - 0 + 12) % 12), 2, "minor"));
    CHECK (! isInScale (61, 2, "minor"));     // C#
    CHECK (! isInScale (66, 2, "minor"));     // F#
    CHECK (isInScale (61, 2, "off"));

    CHECK (snapToScale (61, 2, "minor") == 60);   // C# -> C (ties go down)
    CHECK (snapToScale (66, 2, "minor") == 65);   // F# -> F
    CHECK (snapToScale (62, 2, "minor") == 62);
    CHECK (snapToScale (61, 0, "majorPentatonic") == 60);
    CHECK (pitchName (60) == "C4");
    CHECK (pitchName (70) == "A#4");
}

TEST_CASE ("Chords: triads and sevenths follow the scale; power chords and major without one", "[scale]")
{
    CHECK (chordPitches (60, ChordKind::Triad, 0, "off") == std::vector<int> { 60, 64, 67 });
    CHECK (chordPitches (60, ChordKind::Seventh, 0, "off") == std::vector<int> { 60, 64, 67, 71 });
    CHECK (chordPitches (60, ChordKind::Power, 0, "off") == std::vector<int> { 60, 67, 72 });
    // In D minor, a triad on D is D F A; on E it is E G Bb; a seventh on G is G Bb D F.
    CHECK (chordPitches (62, ChordKind::Triad, 2, "minor") == std::vector<int> { 62, 65, 69 });
    CHECK (chordPitches (64, ChordKind::Triad, 2, "minor") == std::vector<int> { 64, 67, 70 });
    CHECK (chordPitches (67, ChordKind::Seventh, 2, "minor") == std::vector<int> { 67, 70, 74, 77 });
    CHECK (chordPitches (60, ChordKind::Off, 0, "off") == std::vector<int> { 60 });
}

namespace
{
struct MidiSong
{
    Project project;
    juce::ValueTree track, region, take;
    juce::Array<juce::ValueTree> n;

    MidiSong()
    {
        track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Keys");
        region = edits::addEmptyRegion (project, track, 3840, 3840);
        take = doc::activeTake (region);
        n.add (doc::addNote (project, take, 60, 0, 480, 100));
        n.add (doc::addNote (project, take, 64, 0, 240, 80));
        n.add (doc::addNote (project, take, 67, 960, 240, 60));
        n.add (doc::addNote (project, take, 72, 2880, 240, 120));
        project.undo().clearUndoHistory();
    }

    juce::StringArray ids() const { return { region.getProperty (ids::id).toString() }; }
    static Tick t (const juce::ValueTree& x) { return doc::getTick (x, ids::t); }
    static Tick d (const juce::ValueTree& x) { return doc::getTick (x, ids::d); }
};
} // namespace

TEST_CASE ("Moving notes by hand moves the performed onset too", "[notes]")
{
    MidiSong s;
    s.project.beginGesture();
    notes::moveNotes (s.project, { s.n[2] }, 120, 2);
    CHECK (MidiSong::t (s.n[2]) == 1080);
    CHECK (doc::getTick (s.n[2], ids::ot) == 1080);
    CHECK ((int) s.n[2].getProperty (ids::p) == 69);

    notes::resizeNotes (s.project, { s.n[0] }, -10000);
    CHECK (MidiSong::d (s.n[0]) == notes::minNoteLength);
    notes::setVelocity (s.project, { s.n[0], s.n[1] }, 200);
    CHECK ((int) s.n[1].getProperty (ids::v) == 127);
    notes::deleteNotes (s.project, { s.n[3] });
    CHECK (s.take.getNumChildren() == 3);

    REQUIRE (s.project.undo().undo());
    CHECK (s.take.getNumChildren() == 4);
    CHECK (MidiSong::t (s.n[2]) == 960);
}

TEST_CASE ("Double and half speed scale notes and the region", "[notes]")
{
    MidiSong s;
    s.project.beginGesture();
    notes::changeSpeed (s.project, s.ids(), 2.0);
    CHECK (doc::getTick (s.region, ids::length) == 1920);
    CHECK (MidiSong::t (s.n[2]) == 480);
    CHECK (MidiSong::d (s.n[0]) == 240);
    notes::changeSpeed (s.project, s.ids(), 0.5);
    CHECK (doc::getTick (s.region, ids::length) == 3840);
    CHECK (MidiSong::t (s.n[3]) == 2880);
}

TEST_CASE ("Legato reaches the next onset; chords stay together", "[notes]")
{
    MidiSong s;
    s.project.beginGesture();
    notes::legato (s.project, s.ids());
    CHECK (MidiSong::d (s.n[0]) == 960);
    CHECK (MidiSong::d (s.n[1]) == 960);   // the other note of the chord on beat 1
    CHECK (MidiSong::d (s.n[2]) == 1920);
    CHECK (MidiSong::d (s.n[3]) == 960);   // the last note reaches the region's end
}

TEST_CASE ("Reverse mirrors notes inside the region", "[notes]")
{
    MidiSong s;
    s.project.beginGesture();
    notes::reverse (s.project, s.ids());
    CHECK (MidiSong::t (s.n[0]) == 3840 - 480);
    CHECK (MidiSong::t (s.n[3]) == 3840 - 2880 - 240);
    notes::reverse (s.project, s.ids());
    CHECK (MidiSong::t (s.n[0]) == 0);
    CHECK (MidiSong::t (s.n[3]) == 2880);
}

TEST_CASE ("Humanize is small, deterministic, and moves the performed onset", "[notes]")
{
    MidiSong a, b;
    a.project.beginGesture();
    b.project.beginGesture();
    notes::humanize (a.project, a.ids(), 20, 10, 7);
    notes::humanize (b.project, b.ids(), 20, 10, 7);
    for (int i = 0; i < 4; ++i)
    {
        CHECK (MidiSong::t (a.n[i]) == MidiSong::t (b.n[i]));
        CHECK (std::abs (MidiSong::t (a.n[i]) - MidiSong::t (MidiSong().n[i])) <= 20);
        CHECK (doc::getTick (a.n[i], ids::ot) == MidiSong::t (a.n[i]));
    }
    notes::scaleVelocity (a.project, a.ids(), 0.5);
    CHECK ((int) a.n[3].getProperty (ids::v) <= 66);
}

TEST_CASE ("Patterns: shared patterns are counted; make unique for a region or one bar", "[pattern]")
{
    Project project;
    auto drums = doc::addTrack (project, TrackKind::Drums, Family::DrumMachine, "Drums");
    auto pattern = patterns::addPattern (project, "Beat", patterns::groove ("rock", false));
    const auto pid = pattern.getProperty (ids::id).toString();
    auto a = doc::addClip (project, drums, 0, 4 * 3840, "A");
    auto b = doc::addClip (project, drums, 4 * 3840, 4 * 3840, "B");
    a.setProperty (ids::pattern, pid, nullptr);
    b.setProperty (ids::pattern, pid, nullptr);
    CHECK (patterns::usersOf (project.state(), pid) == 2);

    project.beginGesture();
    auto unique = patterns::makeUnique (project, a);
    REQUIRE (unique.isValid());
    CHECK (patterns::usersOf (project.state(), pid) == 1);
    CHECK (a.getProperty (ids::pattern).toString() == unique.getProperty (ids::id).toString());
    CHECK (patternFromTree (unique).level == patternFromTree (pattern).level);

    // One bar of B: the list is spelled out bar by bar and only bar 3 changes.
    auto bar = patterns::makeUnique (project, b, 3);
    const auto list = patterns::patternIdsOf (b);
    REQUIRE (list.size() == 4);
    CHECK (list[0] == pid);
    CHECK (list[2] == pid);
    CHECK (list[3] == bar.getProperty (ids::id).toString());

    REQUIRE (project.undo().undo());
    CHECK (patterns::usersOf (project.state(), pid) == 2);
}

TEST_CASE ("The Drummer's grooves are different and a fill adds ratchets", "[pattern]")
{
    std::set<std::string> seen;
    for (const auto& style : patterns::grooveStyles())
    {
        const auto g = patterns::groove (style, false);
        juce::ValueTree node (ids::PATTERN);
        writePatternToTree (g, node, nullptr);
        seen.insert ((node.getProperty (ids::s0).toString() + node.getProperty (ids::s1).toString()
                      + node.getProperty (ids::s2).toString()).toStdString());
        CHECK (g.level[0][0] > 0);   // every groove starts with a kick
    }
    CHECK (seen.size() == patterns::grooveStyles().size());

    const auto fill = patterns::groove ("pop", true);
    CHECK (fill.ratchet[1][15] == 2);
}
