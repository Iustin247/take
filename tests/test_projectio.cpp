#include <catch2/catch_test_macros.hpp>

#include "TestUtil.h"
#include "core/Doc.h"
#include "core/Project.h"
#include "core/ProjectIO.h"

#include <random>

using namespace take;

namespace
{
// A project that exercises every kind of value the writer has to get exactly right.
void fillTestSong (Project& project)
{
    auto& root = project.state();
    root.setProperty (ids::title, juce::String ("Low \"Water\" \\ ") + juce::String (juce::CharPointer_UTF8 ("\xc3\xa9t\xc3\xa9 \xf0\x9f\x8e\xb5")) + "\nline\ttab", nullptr);
    root.setProperty (ids::bpm, 96.0, nullptr);
    root.setProperty (ids::keyTonic, 2, nullptr);
    root.setProperty (ids::keyMinor, true, nullptr);
    root.setProperty (ids::reverbReturnDb, -3.1, nullptr);
    root.setProperty (ids::echoReturnDb, 1.0 / 3.0, nullptr);

    doc::addSection (project, "Intro", 0, 4 * 3840);
    doc::addSection (project, "Chorus", 8 * 3840, 12 * 3840);

    auto piano = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Felt piano");
    piano.setProperty (ids::pan, -0.25, nullptr);
    piano.setProperty (ids::gainDb, -6.02059991327962, nullptr);
    piano.setProperty (ids::reverbSend, 1.0e-7, nullptr);

    auto clip = doc::addClip (project, piano, 4 * 3840, 4 * 3840, "Verse piano");
    clip.setProperty (ids::fadeIn, 0.005, nullptr);
    clip.setProperty (ids::fadeOutCurve, "scurve", nullptr);
    auto take = doc::addTake (project, clip, "Take 1", "recorded");
    for (int i = 0; i < 16; ++i)
    {
        auto note = doc::addNote (project, take, 50 + (i % 7), i * 240 + 17, 200, 60 + i);
        note.setProperty (ids::ot, (juce::int64) (i * 240 + 23), nullptr);
    }

    auto vocal = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Lead vocal");
    auto vclip = doc::addClip (project, vocal, 8 * 3840, 4 * 3840);
    vclip.setProperty (ids::locked, true, nullptr);
    auto vtake = doc::addTake (project, vclip, "Take 1", "recorded");
    auto asset = doc::addAsset (project, "vocal take 1.wav", 1, 48000.0, (std::int64_t) 5'000'000'000);
    vtake.setProperty (ids::asset, asset.getProperty (ids::id), nullptr);
    vtake.setProperty (ids::assetOffset, 0.125, nullptr);

    juce::Array<juce::var> slices { 0, 1200, 34567.5, "x" };
    vocal.setProperty (ids::slices, slices, nullptr);
}
} // namespace

TEST_CASE ("Doubles are written so they read back exactly", "[io]")
{
    CHECK (io::formatDouble (120.0) == "120.0");
    CHECK (io::formatDouble (0.1) == "0.1");
    CHECK (io::formatDouble (-3.5) == "-3.5");
    CHECK (io::formatDouble (-0.25) == "-0.25");
    CHECK (io::formatDouble (std::numeric_limits<double>::infinity()) == "null");

    // Small numbers with many digits: JUCE's reader counts the zeros after the point, so these
    // must be written with an exponent (found by the random test below).
    for (double value : { -0.000895553250415330, 1.0 / 3.0 * 1.0e-4, 0.1234567890123456e-3, 2.0 / 3.0, 1.0e-300 })
    {
        juce::var parsed;
        REQUIRE (juce::JSON::parse ("[" + io::formatDouble (value) + "]", parsed).wasOk());
        CHECK ((double) parsed[0] == value);
    }

    std::mt19937_64 rng (1234);
    std::uniform_real_distribution<double> wide (-1.0e6, 1.0e6);
    for (int i = 0; i < 2000; ++i)
    {
        const double value = (i % 3 == 0) ? wide (rng) : wide (rng) * 1.0e-9;
        juce::var parsed;
        REQUIRE (juce::JSON::parse ("[" + io::formatDouble (value) + "]", parsed).wasOk());
        REQUIRE (parsed[0].isDouble());
        REQUIRE ((double) parsed[0] == value);
    }
}

TEST_CASE ("Save then load gives back the same project, byte for byte", "[io]")
{
    test::TempDir temp;
    Project original;
    fillTestSong (original);

    const auto file = temp.dir.getChildFile ("Song.take");
    REQUIRE (io::saveProject (original, file).wasOk());

    auto loaded = io::loadProject (file);
    REQUIRE (loaded.error.isEmpty());
    REQUIRE (loaded.project != nullptr);

    CHECK (loaded.project->state().isEquivalentTo (original.state()));
    CHECK (io::projectToJson (loaded.project->state()) == io::projectToJson (original.state()));

    // Saving the loaded project again writes the identical file.
    const auto firstBytes = file.loadFileAsString();
    const auto second = temp.dir.getChildFile ("Again.take");
    REQUIRE (io::saveProject (*loaded.project, second).wasOk());
    CHECK (second.loadFileAsString() == firstBytes);

    // Types survive: ticks stay whole numbers, dB stay doubles, flags stay flags.
    const auto& root = loaded.project->state();
    CHECK (root.getProperty (ids::bpm).isDouble());
    CHECK (root.getProperty (ids::keyMinor).isBool());
    CHECK (root.getProperty (ids::title) == original.state().getProperty (ids::title));
    const auto asset = doc::container (root, ids::ASSETS).getChild (0);
    CHECK ((juce::int64) asset.getProperty (ids::samples) == 5'000'000'000);
}

TEST_CASE ("Saving makes the '<name> Audio' folder beside the file", "[io]")
{
    test::TempDir temp;
    Project project;
    const auto file = temp.dir.getChildFile ("My Song.take");
    REQUIRE (io::saveProject (project, file).wasOk());

    const auto audio = temp.dir.getChildFile ("My Song Audio");
    CHECK (audio.isDirectory());
    CHECK (io::audioFolderFor (file) == audio);
    CHECK (project.file() == file);
    CHECK (project.audioFolder() == audio);
}

TEST_CASE ("Save As brings the project's audio along", "[io]")
{
    test::TempDir temp;
    Project project;
    project.beginGesture();
    doc::addAsset (project, "kick.wav", 1, 48000.0, 1000);

    const auto first = temp.dir.getChildFile ("a").getChildFile ("Song.take");
    REQUIRE (first.getParentDirectory().createDirectory().wasOk());
    REQUIRE (io::saveProject (project, first).wasOk());
    REQUIRE (project.audioFolder().getChildFile ("kick.wav").replaceWithText ("pretend audio"));

    const auto second = temp.dir.getChildFile ("b").getChildFile ("Copy.take");
    REQUIRE (second.getParentDirectory().createDirectory().wasOk());
    REQUIRE (io::saveProject (project, second).wasOk());

    CHECK (temp.dir.getChildFile ("b/Copy Audio/kick.wav").loadFileAsString() == "pretend audio");
    CHECK (temp.dir.getChildFile ("a/Song Audio/kick.wav").existsAsFile());   // the original stays
    CHECK (project.audioFolder() == temp.dir.getChildFile ("b/Copy Audio"));

    auto loaded = io::loadProject (second);
    REQUIRE (loaded.error.isEmpty());
    CHECK (loaded.warnings.isEmpty());
}

TEST_CASE ("Loading reports missing audio without failing", "[io]")
{
    test::TempDir temp;
    Project project;
    project.beginGesture();
    doc::addAsset (project, "gone.wav", 2, 44100.0, 10);
    const auto file = temp.dir.getChildFile ("Song.take");
    REQUIRE (io::saveProject (project, file).wasOk());

    auto loaded = io::loadProject (file);
    REQUIRE (loaded.error.isEmpty());
    REQUIRE (loaded.warnings.size() == 1);
    CHECK (loaded.warnings[0].contains ("gone.wav"));
}

TEST_CASE ("Audio file names cannot point outside the audio folder", "[io]")
{
    CHECK (io::isSafeAssetFileName ("vocal take 1.wav"));
    CHECK (! io::isSafeAssetFileName ("../escape.wav"));
    CHECK (! io::isSafeAssetFileName ("..\\escape.wav"));
    CHECK (! io::isSafeAssetFileName ("C:\\Windows\\x.wav"));
    CHECK (! io::isSafeAssetFileName ("sub/dir.wav"));
    CHECK (! io::isSafeAssetFileName (".."));
    CHECK (! io::isSafeAssetFileName (""));

    auto tree = doc::makeEmptyProject();
    juce::ValueTree asset (ids::ASSET);
    asset.setProperty (ids::id, "a1", nullptr);
    asset.setProperty (ids::file, "../../outside.wav", nullptr);
    doc::container (tree, ids::ASSETS).appendChild (asset, nullptr);

    juce::String error;
    auto loaded = io::projectFromJson (io::projectToJson (tree), error);
    REQUIRE (error.isEmpty());
    CHECK (! doc::container (loaded, ids::ASSETS).getChild (0).hasProperty (ids::file));
}

TEST_CASE ("Files that are not TAKE projects are refused with a plain reason", "[io]")
{
    juce::String error;

    CHECK (! io::projectFromJson ("not json at all {", error).isValid());
    CHECK (error.startsWith ("This is not a TAKE project"));

    CHECK (! io::projectFromJson ("{\"format\": \"other\", \"version\": 1}", error).isValid());
    CHECK (error == "This is not a TAKE project.");

    CHECK (! io::projectFromJson ("{\"format\": \"take\", \"version\": 99, \"project\": {\"type\": \"PROJECT\"}}", error).isValid());
    CHECK (error.contains ("newer version"));

    CHECK (! io::projectFromJson ("{\"format\": \"take\", \"version\": 1, \"project\": {\"type\": \"TRACK\"}}", error).isValid());
    CHECK (error.contains ("does not contain"));

    CHECK (! io::projectFromJson ("{\"format\": \"take\", \"version\": 1, \"project\": [1, 2]}", error).isValid());
    CHECK (error.isNotEmpty());

    // A minimal valid file is filled in with defaults.
    auto minimal = io::projectFromJson ("{\"format\": \"take\", \"version\": 1, \"project\": {\"type\": \"PROJECT\"}}", error);
    REQUIRE (error.isEmpty());
    CHECK (doc::container (minimal, ids::TRACKS).isValid());
    CHECK (minimal.hasProperty (ids::bpm));

    test::TempDir temp;
    auto missing = io::loadProject (temp.dir.getChildFile ("nope.take"));
    CHECK (missing.project == nullptr);
    CHECK (missing.error.contains ("no file"));
}
