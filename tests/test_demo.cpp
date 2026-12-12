#include <catch2/catch_test_macros.hpp>

#include "EngineTestUtil.h"
#include "TestUtil.h"
#include "core/ProjectIO.h"
#include "engine/DemoSong.h"
#include "engine/Loudness.h"
#include "engine/OfflineRenderer.h"

using namespace take;

namespace
{
juce::ValueTree trackNamed (const juce::ValueTree& project, const juce::String& name)
{
    for (const auto& t : doc::container (project, ids::TRACKS))
        if (t.getProperty (ids::name).toString() == name)
            return t;
    return {};
}

juce::ValueTree clipNamed (const juce::ValueTree& track, const juce::String& name)
{
    for (const auto& c : track.getChildWithName (ids::CLIPS))
        if (c.getProperty (ids::name).toString() == name)
            return c;
    return {};
}
} // namespace

TEST_CASE ("Low Water is the song the spec describes", "[demo]")
{
    test::TempDir temp;
    auto demo = demo::createDemo (temp.dir);
    REQUIRE (demo.error.isEmpty());
    REQUIRE (demo.project != nullptr);
    const auto& root = demo.project->state();

    CHECK (temp.dir.getChildFile ("Low Water.take").existsAsFile());
    CHECK (root.getProperty (ids::title).toString() == "Low Water");
    CHECK ((double) root.getProperty (ids::bpm) == 96.0);
    CHECK ((int) root.getProperty (ids::tsNum) == 4);
    CHECK ((int) root.getProperty (ids::keyTonic) == 2);   // D
    CHECK ((bool) root.getProperty (ids::keyMinor));
    CHECK (projectEndTick (root) == 16 * 3840);

    const auto sections = doc::container (root, ids::SECTIONS);
    REQUIRE (sections.getNumChildren() == 4);
    const char* sectionNames[] = { "Intro", "Verse", "Chorus", "Outro" };
    for (int i = 0; i < 4; ++i)
    {
        CHECK (sections.getChild (i).getProperty (ids::name).toString() == sectionNames[i]);
        CHECK (doc::getTick (sections.getChild (i), ids::start) == i * 4 * 3840);
    }

    // Tracks and the Rhythm group.
    const auto rhythm = trackNamed (root, "Rhythm");
    REQUIRE (rhythm.isValid());
    CHECK (doc::kindOf (rhythm) == TrackKind::Group);
    for (auto name : { "Drums", "Drum machine" })
        CHECK (trackNamed (root, name).getProperty (ids::group) == rhythm.getProperty (ids::id));
    for (auto name : { "Synth bass", "Felt piano", "Guitar", "Lead vocal" })
        CHECK (trackNamed (root, name).isValid());

    // A locked drum region.
    const auto drums = trackNamed (root, "Drums");
    CHECK (doc::isRegionLocked (clipNamed (drums, "Chorus drums")));
    CHECK (! doc::isRegionLocked (clipNamed (drums, "Verse drums")));

    // Three takes of the chorus vocal.
    const auto vocal = trackNamed (root, "Lead vocal");
    const auto chorusVocal = clipNamed (vocal, "Chorus vocal");
    int takes = 0;
    for (const auto& c : chorusVocal)
        takes += c.hasType (ids::TAKE) ? 1 : 0;
    CHECK (takes == 3);

    // A slightly late piano performance: every chord lands 20 to 70 ticks after the beat.
    const auto piano = trackNamed (root, "Felt piano");
    int lateNotes = 0, notes = 0;
    for (const auto& clip : piano.getChildWithName (ids::CLIPS))
        for (const auto& note : doc::activeTake (clip))
        {
            const auto t = doc::getTick (note, ids::t);
            const auto late = t - gridLineAtOrBefore (t, 960);
            ++notes;
            lateNotes += (late >= 20 && late <= 70) ? 1 : 0;
            CHECK (doc::getTick (note, ids::ot) == t);
        }
    CHECK (notes > 40);
    CHECK (lateNotes == notes);

    // Two live grid scenes.
    juce::Array<int> scenes;
    for (const auto& track : doc::container (root, ids::TRACKS))
        for (const auto& cell : track.getChildWithName (ids::CELLS))
            scenes.addIfNotAlreadyThere ((int) cell.getProperty (ids::scene));
    scenes.sort();
    CHECK (scenes == juce::Array<int> { 0, 1 });

    // Recordings exist, are marked as demo material, and the verse vocal is hot.
    AssetPool pool;
    CHECK (pool.loadProjectAssets (root, demo.project->audioFolder()).isEmpty());
    for (const auto& asset : doc::container (root, ids::ASSETS))
    {
        CHECK ((bool) asset.getProperty (ids::demo));
        CHECK (asset.getProperty (ids::name).toString().contains ("demo"));
        CHECK ((juce::int64) asset.getProperty (ids::samples) > 48000);
    }
    const auto verseTake = doc::activeTake (clipNamed (vocal, "Verse vocal"));
    const auto verseAudio = pool.get (verseTake.getProperty (ids::asset).toString());
    REQUIRE (verseAudio != nullptr);
    CHECK (verseAudio->audio.getMagnitude (0, (int) verseAudio->numSamples()) > 0.9f);

    // The whole song plays and sounds.
    RenderRequest request;
    const auto mix = renderProject (root, pool, request).audio;
    CHECK (mix.getNumSamples() >= (int) (40.0 * 48000.0));
    bool finite = true;
    for (int i = 0; i < mix.getNumSamples(); i += 7)
        finite = finite && std::isfinite (mix.getSample (0, i)) && std::isfinite (mix.getSample (1, i));
    CHECK (finite);
    for (int bar = 0; bar < 16; ++bar)
    {
        INFO ("bar " << bar + 1);
        CHECK (test::rms (mix, 0, bar * 120000, (bar + 1) * 120000) > 0.01);
    }

    // Opening the saved file gives the same project.
    auto reopened = io::loadProject (temp.dir.getChildFile ("Low Water.take"));
    REQUIRE (reopened.error.isEmpty());
    CHECK (reopened.warnings.isEmpty());
    CHECK (reopened.project->state().isEquivalentTo (root));
}

TEST_CASE ("Demo recordings are the same every time", "[demo]")
{
    juce::String error;
    const auto tree = io::projectFromJson (demo::projectJson(), error);
    REQUIRE (error.isEmpty());
    const auto tempo = TempoMap::fromProject (tree);
    for (const auto& asset : doc::container (tree, ids::ASSETS))
    {
        const auto recipe = asset.getChildWithName (ids::RECIPE);
        REQUIRE (recipe.isValid());
        const auto a = demo::renderRecipe (recipe, tempo, 48000.0);
        const auto b = demo::renderRecipe (recipe, tempo, 48000.0);
        CHECK (test::identical (a, b));
    }
}

TEST_CASE ("The demo leaves headroom: its master stays below -1 dBTP", "[demo]")
{
    // Found with the loudness sheet in stage 5: the demo peaked at +3.6 dBTP, so its bounce clipped.
    test::TempDir temp;
    auto demo = demo::createDemo (temp.dir);
    REQUIRE (demo.project != nullptr);
    AssetPool pool;
    pool.loadProjectAssets (demo.project->state(), demo.project->audioFolder());
    const auto rendered = renderProject (demo.project->state(), pool, {});
    const auto measured = loudness::measure (rendered.audio, rendered.sampleRate);
    INFO ("true peak " << measured.truePeak << " dBTP, " << measured.integrated << " LUFS");
    CHECK (measured.truePeak <= -1.0);
    CHECK (measured.integrated > -20.0);   // and is still a full-level mix
}
