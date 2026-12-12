#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "AllocCounter.h"
#include "EngineTestUtil.h"
#include "TestUtil.h"
#include "core/Paths.h"
#include "core/RegionEdits.h"
#include "engine/Analysis.h"
#include "engine/OfflineRenderer.h"
#include "engine/RegionProcessing.h"
#include "engine/Stretch.h"

using namespace take;
using Catch::Approx;

namespace
{
constexpr double sr = 48000.0;

juce::AudioBuffer<float> sine (double hz, double seconds, float level = 0.5f)
{
    juce::AudioBuffer<float> b (1, (int) (seconds * sr));
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample (0, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr));
    return b;
}

// Frequency from upward zero crossings in the middle of the buffer.
double frequency (const juce::AudioBuffer<float>& b)
{
    const int from = b.getNumSamples() / 4, to = b.getNumSamples() * 3 / 4;
    int first = -1, last = -1, crossings = 0;
    for (int i = from + 1; i < to; ++i)
        if (b.getSample (0, i - 1) < 0.0f && b.getSample (0, i) >= 0.0f)
        {
            if (first < 0)
                first = i;
            last = i;
            ++crossings;
        }
    return crossings > 1 ? (crossings - 1) * sr / (double) (last - first) : 0.0;
}

// Clicks every `interval` seconds, starting at `offset`.
juce::AudioBuffer<float> clicks (double interval, double seconds, double offset = 0.1)
{
    juce::AudioBuffer<float> b (1, (int) (seconds * sr));
    b.clear();
    for (double t = offset; t < seconds; t += interval)
        for (int i = 0; i < 400; ++i)
        {
            const int at = (int) (t * sr) + i;
            if (at < b.getNumSamples())
                b.setSample (0, at, (float) (std::sin (i * 0.7) * std::exp (-i / 80.0)));
        }
    return b;
}
} // namespace

TEST_CASE ("WSOLA changes the length and keeps the pitch", "[stretch]")
{
    const auto in = sine (440.0, 2.0);
    for (double ratio : { 0.5, 0.8, 1.5, 2.0 })
    {
        INFO ("ratio " << ratio);
        const auto out = stretch::timeStretch (in, ratio, sr);
        CHECK (out.getNumSamples() == (int) std::lround (in.getNumSamples() * ratio));
        CHECK (frequency (out) == Approx (440.0).epsilon (0.01));
        // No dropouts: the level in the middle stays near the input's.
        CHECK (test::rms (out, 0, out.getNumSamples() / 4, out.getNumSamples() * 3 / 4) == Approx (0.5 / std::sqrt (2.0)).epsilon (0.15));
    }
}

TEST_CASE ("Tape speed changes pitch with length; pitch shift keeps the length", "[stretch]")
{
    const auto in = sine (440.0, 1.0);
    const auto tape = stretch::resample (in, 0.5);   // twice as fast
    CHECK (tape.getNumSamples() == in.getNumSamples() / 2);
    CHECK (frequency (tape) == Approx (880.0).epsilon (0.01));

    const auto up = stretch::pitchShift (in, 12.0, sr);
    CHECK (up.getNumSamples() == in.getNumSamples());
    CHECK (frequency (up) == Approx (880.0).epsilon (0.02));
    const auto down = stretch::pitchShift (in, -7.0, sr);
    CHECK (frequency (down) == Approx (440.0 * std::exp2 (-7.0 / 12.0)).epsilon (0.02));

    const auto back = stretch::reversed (in);
    CHECK (back.getSample (0, 0) == in.getSample (0, in.getNumSamples() - 1));
}

TEST_CASE ("Transients are found where the hits are", "[analysis]")
{
    const auto audio = clicks (0.5, 4.0);
    const auto found = analysis::transients (audio, sr, 0.5);
    REQUIRE (found.size() == 8);
    for (size_t i = 0; i < found.size(); ++i)
    {
        const auto expected = (std::int64_t) ((0.1 + 0.5 * (double) i) * sr);
        CHECK (std::abs (found[i] - expected) < (std::int64_t) (0.01 * sr));
    }
    juce::AudioBuffer<float> silent (1, 48000);
    silent.clear();
    CHECK (analysis::transients (silent, sr, 1.0).empty());
}

TEST_CASE ("Silence is found between sounds", "[analysis]")
{
    juce::AudioBuffer<float> audio (1, (int) (3.0 * sr));
    audio.clear();
    const auto tone = sine (220.0, 0.5);
    audio.copyFrom (0, 0, tone, 0, 0, tone.getNumSamples());                 // 0 .. 0.5 s
    audio.copyFrom (0, (int) (2.0 * sr), tone, 0, 0, tone.getNumSamples());  // 2.0 .. 2.5 s
    const auto silent = analysis::silences (audio, sr, -50.0, 0.3);
    REQUIRE (silent.size() == 2);
    CHECK (silent[0].start == Approx (0.5 * sr).margin (0.011 * sr));
    CHECK (silent[0].end == Approx (2.0 * sr).margin (0.011 * sr));
    CHECK (silent[1].start == Approx (2.5 * sr).margin (0.011 * sr));
    CHECK (analysis::silences (audio, sr, -50.0, 2.0).empty());
}

TEST_CASE ("Tempo detection finds the pulse of a click track", "[analysis]")
{
    for (double bpm : { 90.0, 120.0, 140.0 })
    {
        INFO (bpm << " BPM");
        const auto audio = clicks (60.0 / bpm, 12.0);
        CHECK (analysis::tempo (audio, sr) == Approx (bpm).margin (1.5));
    }
    CHECK (analysis::tempo (sine (440.0, 4.0), sr) == 0.0);
}

namespace
{
struct AudioSong
{
    Project project;
    AssetPool pool;
    juce::ValueTree track, region;
    juce::String originalTake;
    test::TempDir temp;

    AudioSong()
    {
        project.setAudioFolder (temp.dir.getChildFile ("Song Audio"));
        track = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Vocal");
        const auto asset = test::addGeneratedAsset (project, pool, (std::int64_t) (4.0 * sr), sr, [] (std::int64_t i)
        {
            const double t = (double) i / sr;
            return (t >= 1.0 && t < 1.5) || (t >= 3.0 && t < 3.5) ? 0.4f * (float) std::sin (i * 0.06) : 0.0f;
        });
        region = test::addAudioRegion (project, track, asset, 0, 2 * 3840);   // 4 s at 120 BPM
        originalTake = doc::activeTake (region).getProperty (ids::id).toString();
        project.undo().clearUndoHistory();
    }
};
} // namespace

TEST_CASE ("Processing audio makes a new take and keeps the original", "[processing]")
{
    AudioSong s;
    s.project.beginGesture ("Speed");
    const auto result = processing::changeSpeed (s.project, s.pool, s.region, 2.0, true);
    REQUIRE (result.ok);
    CHECK (doc::getTick (s.region, ids::length) == 3840);   // half as long
    const auto active = doc::activeTake (s.region);
    CHECK (active.getProperty (ids::id).toString() != s.originalTake);
    CHECK (active.getProperty (ids::source).toString() == "processed");
    CHECK (doc::findById (s.project.state(), s.originalTake).isValid());
    CHECK (s.pool.get (active.getProperty (ids::asset).toString()) != nullptr);
    CHECK (s.temp.dir.getChildFile ("Song Audio").getNumberOfChildFiles (juce::File::findFiles) == 1);

    // The new take plays: rendering the song gives sound where the second tone moved to (1.5 s).
    RenderRequest request;
    request.maxTailSeconds = 0.0;
    const auto out = renderProject (s.project.state(), s.pool, request).audio;
    CHECK (test::rms (out, 0, (int) (1.55 * sr), (int) (1.7 * sr)) > 0.05);

    REQUIRE (s.project.undo().undo());
    CHECK (doc::activeTake (s.region).getProperty (ids::id).toString() == s.originalTake);
    CHECK (doc::getTick (s.region, ids::length) == 2 * 3840);
}

TEST_CASE ("Normalize sets the region gain so the peak is -1 dBFS", "[processing]")
{
    AudioSong s;
    s.project.beginGesture();
    REQUIRE (processing::normalize (s.project, s.pool, s.region).ok);
    const double gain = s.region.getProperty (ids::gainDb);
    CHECK (gain == Approx (-1.0 - 20.0 * std::log10 (0.4)).margin (0.05));
}

TEST_CASE ("Remove silence keeps only the sounding parts", "[processing]")
{
    AudioSong s;
    s.project.beginGesture();
    const auto result = processing::removeSilence (s.project, s.pool, s.region, -50.0, 0.2);
    REQUIRE (result.ok);
    REQUIRE (result.made.size() == 2);
    const auto tempo = s.project.tempo();
    const auto first = doc::findById (s.project.state(), result.made[0]);
    CHECK (tempo.ticksToSeconds ((double) doc::getTick (first, ids::start)) == Approx (1.0).margin (0.02));
    CHECK (tempo.ticksToSeconds ((double) doc::getTick (first, ids::length)) == Approx (0.5).margin (0.03));
}

TEST_CASE ("Split at transients cuts where the sounds start", "[processing]")
{
    AudioSong s;
    s.project.beginGesture();
    const auto result = processing::splitAtTransients (s.project, s.pool, s.region, 0.5);
    REQUIRE (result.ok);
    CHECK (result.made.size() == 3);
}

TEST_CASE ("Bouncing a MIDI region makes an audio track that sounds the same", "[processing]")
{
    Project project;
    AssetPool pool;
    test::TempDir temp;
    project.setAudioFolder (temp.dir);
    auto keys = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Keys");
    keys.setProperty (ids::patch, test::addFactoryPatch (project, "Glass Pluck"), nullptr);
    auto region = edits::addEmptyRegion (project, keys, 0, 3840);
    doc::addNote (project, doc::activeTake (region), 64, 0, 960, 100);

    project.beginGesture();
    const auto result = processing::bounceRegion (project, pool, region);
    REQUIRE (result.ok);
    auto track = doc::findById (project.state(), result.made[0]);
    CHECK (doc::kindOf (track) == TrackKind::Audio);

    // Mute the original: the bounce alone matches the region alone.
    keys.setProperty (ids::mute, true, nullptr);
    RenderRequest request;
    request.maxTailSeconds = 0.0;
    const auto bounced = renderProject (project.state(), pool, request).audio;
    keys.setProperty (ids::mute, false, nullptr);
    track.setProperty (ids::mute, true, nullptr);
    const auto original = renderProject (project.state(), pool, request).audio;
    REQUIRE (bounced.getNumSamples() == original.getNumSamples());
    double diff = 0.0;
    for (int i = 0; i < original.getNumSamples(); ++i)
        diff = std::max (diff, (double) std::abs (original.getSample (0, i) - bounced.getSample (0, i)));
    CHECK (diff < 1.0e-4);   // 24-bit WAV in between
}

TEST_CASE ("Auditioning plays a sound without the song, and never allocates on the audio thread", "[engine][realtime]")
{
    Engine engine;
    engine.prepare (sr, 512);
    Project project;
    AssetPool pool;
    engine.update (project.state(), pool);
    REQUIRE (engine.audition (findFactorySound ("Glass Pluck")->p, 64.0f, 0.9f, 0.3));

    juce::AudioBuffer<float> out (2, 512);
    float* outs[2] = { out.getWritePointer (0), out.getWritePointer (1) };
    double energy = 0.0;
    {
        test::WatchAllocations watch;
        for (int i = 0; i < 40; ++i)
        {
            engine.process (outs, 2, 512);
            energy += out.getMagnitude (0, 0, 512);
        }
        CHECK (watch.count() == 0);
    }
    CHECK (energy > 0.5);
    CHECK (engine.mainPeakLeft.load() >= 0.0f);
}
