#include <catch2/catch_test_macros.hpp>

#include "core/Doc.h"
#include "core/Project.h"

using namespace take;

TEST_CASE ("A new project has every container and the spec's project properties", "[doc]")
{
    Project project;
    const auto& root = project.state();

    REQUIRE (root.hasType (ids::PROJECT));
    for (auto* type : { &ids::SECTIONS, &ids::TRACKS, &ids::ASSETS, &ids::PATCHES, &ids::PATTERNS, &ids::SNAPSHOTS, &ids::COMMENTS })
        CHECK (doc::container (root, *type).isValid());

    for (auto* prop : { &ids::title, &ids::bpm, &ids::tsNum, &ids::tsDen, &ids::keyTonic, &ids::keyMinor, &ids::lengthBars,
                        &ids::loopOn, &ids::loopStart, &ids::loopEnd, &ids::playhead, &ids::countIn, &ids::punchOn,
                        &ids::punchIn, &ids::punchOut, &ids::reverbReturnDb, &ids::echoReturnDb, &ids::scaleRoot, &ids::scaleType })
        CHECK (root.hasProperty (*prop));

    CHECK (root.getProperty (ids::title).toString() == "Untitled");
    CHECK ((double) root.getProperty (ids::bpm) == 120.0);
    CHECK (project.tempo().ticksPerBar() == 3840);
}

TEST_CASE ("Family colours are the spec's", "[doc]")
{
    CHECK (colourToHex (familyColour (Family::Drums)) == "D7957A");
    CHECK (colourToHex (familyColour (Family::Bass)) == "D8BE7C");
    CHECK (colourToHex (familyColour (Family::Keys)) == "A9CDAE");
    CHECK (colourToHex (familyColour (Family::Guitar)) == "BFC98F");
    CHECK (colourToHex (familyColour (Family::Vocals)) == "98BCD0");
    CHECK (colourToHex (familyColour (Family::DrumMachine)) == "C6A9C9");
    CHECK (colourToHex (familyColour (Family::Group)) == "A6AAA4");

    CHECK (colourFromHex ("#98bcd0", 0) == 0x98BCD0);
    CHECK (colourFromHex ("nonsense", 0x123456) == 0x123456);

    for (auto family : { Family::Drums, Family::Bass, Family::Keys, Family::Guitar, Family::Vocals, Family::DrumMachine, Family::Group })
        CHECK (familyFromString (toString (family)) == family);
    for (auto kind : { TrackKind::Audio, TrackKind::Midi, TrackKind::Drums, TrackKind::Group })
        CHECK (trackKindFromString (toString (kind)) == kind);
}

TEST_CASE ("Tracks, regions, takes and notes get unique ids and sensible defaults", "[doc]")
{
    Project project;
    auto bass = doc::addTrack (project, TrackKind::Midi, Family::Bass, "Synth bass");
    auto drums = doc::addTrack (project, TrackKind::Drums, Family::DrumMachine, "Drum machine");

    CHECK (bass.getProperty (ids::id).toString().startsWith ("t"));
    CHECK (bass.getProperty (ids::colour).toString() == "D8BE7C");
    CHECK (bass.getProperty (ids::kind).toString() == "midi");
    CHECK (! bass.getChildWithName (ids::ROWS).isValid());
    CHECK (drums.getChildWithName (ids::ROWS).isValid());
    CHECK (bass.getChildWithName (ids::CLIPS).isValid());
    CHECK (bass.getChildWithName (ids::INSERTS).isValid());

    auto clip = doc::addClip (project, bass, 3840, 7680, "Bassline");
    auto take1 = doc::addTake (project, clip, "Take 1", "drawn");
    auto take2 = doc::addTake (project, clip, "Take 2", "recorded", false);
    auto note = doc::addNote (project, take1, 38, 0, 480, 100);

    CHECK (doc::getTick (clip, ids::start) == 3840);
    CHECK (doc::getTick (clip, ids::length) == 7680);
    CHECK (doc::activeTake (clip) == take1);
    CHECK (doc::getTick (note, ids::ot) == 0);
    CHECK (doc::trackOf (note) == bass);
    CHECK (doc::clipOf (note) == clip);
    CHECK (doc::kindOf (drums) == TrackKind::Drums);

    juce::StringArray seen;
    for (const auto& node : { bass, drums, clip, take1, take2, note })
    {
        const auto id = node.getProperty (ids::id).toString();
        CHECK (! seen.contains (id));
        seen.add (id);
        CHECK (doc::findById (project.state(), id) == node);
    }
}

TEST_CASE ("A region is locked when it or its track is locked", "[doc]")
{
    Project project;
    auto track = doc::addTrack (project, TrackKind::Audio, Family::Drums, "Drums");
    auto clip = doc::addClip (project, track, 0, 3840);

    CHECK (! doc::isRegionLocked (clip));
    clip.setProperty (ids::locked, true, nullptr);
    CHECK (doc::isRegionLocked (clip));
    clip.setProperty (ids::locked, false, nullptr);
    track.setProperty (ids::locked, true, nullptr);
    CHECK (doc::isRegionLocked (clip));
}

TEST_CASE ("findById and forEach skip snapshots", "[doc]")
{
    Project project;
    auto track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Piano");
    const auto id = track.getProperty (ids::id).toString();

    // A snapshot holds an old copy of the tracks, ids included.
    juce::ValueTree snapshot (ids::SNAPSHOT);
    snapshot.appendChild (doc::container (project.state(), ids::TRACKS).createCopy(), nullptr);
    doc::container (project.state(), ids::SNAPSHOTS).appendChild (snapshot, nullptr);

    CHECK (doc::findById (project.state(), id) == track);

    int tracks = 0;
    doc::forEach (project.state(), ids::TRACK, [&] (const juce::ValueTree&) { ++tracks; });
    CHECK (tracks == 1);
}

TEST_CASE ("A loaded project continues numbering after its largest id", "[doc]")
{
    auto tree = doc::makeEmptyProject();
    juce::ValueTree track (ids::TRACK);
    track.setProperty (ids::id, "t41", nullptr);
    doc::container (tree, ids::TRACKS).appendChild (track, nullptr);

    Project project (tree);
    CHECK (project.newId ('c') == "c42");
    CHECK (project.newId ('n') == "n43");
}

TEST_CASE ("Sections stay sorted by start", "[doc]")
{
    Project project;
    doc::addSection (project, "Chorus", 8 * 3840, 12 * 3840);
    doc::addSection (project, "Intro", 0, 4 * 3840);
    doc::addSection (project, "Verse", 4 * 3840, 8 * 3840);

    const auto sections = doc::container (project.state(), ids::SECTIONS);
    REQUIRE (sections.getNumChildren() == 3);
    CHECK (sections.getChild (0).getProperty (ids::name).toString() == "Intro");
    CHECK (sections.getChild (1).getProperty (ids::name).toString() == "Verse");
    CHECK (sections.getChild (2).getProperty (ids::name).toString() == "Chorus");
}

TEST_CASE ("normalise fills in what older files lack and leaves a complete project alone", "[doc]")
{
    auto complete = doc::makeEmptyProject();
    CHECK (doc::normalise (complete) == 0);

    juce::ValueTree bare (ids::PROJECT);
    bare.setProperty (ids::title, "Old song", nullptr);
    CHECK (doc::normalise (bare) > 0);
    CHECK (bare.getProperty (ids::title).toString() == "Old song");
    CHECK (bare.hasProperty (ids::bpm));
    CHECK (doc::container (bare, ids::TRACKS).isValid());
}

TEST_CASE ("Every add is undoable", "[doc][undo]")
{
    Project project;
    const auto before = project.state().createCopy();

    project.beginGesture();
    auto track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Piano");
    auto clip = doc::addClip (project, track, 0, 3840);
    auto take = doc::addTake (project, clip, "Take 1", "drawn");
    doc::addNote (project, take, 60, 0, 240, 90);

    CHECK (! project.state().isEquivalentTo (before));
    REQUIRE (project.undo().undo());
    CHECK (project.state().isEquivalentTo (before));
}
