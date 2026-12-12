#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "core/Doc.h"
#include "core/Fades.h"
#include "core/Project.h"
#include "core/Quantize.h"

using namespace take;
using Catch::Approx;

TEST_CASE ("Fade shapes are x, sin(pi*x/2) and x*x*(3-2x)", "[fades]")
{
    const double pi = juce::MathConstants<double>::pi;
    for (double x = 0.0; x <= 1.0; x += 1.0 / 64.0)
    {
        REQUIRE (fadeInShape (x, FadeCurve::Linear) == Approx (x));
        REQUIRE (fadeInShape (x, FadeCurve::Sine) == Approx (std::sin (pi * x / 2.0)));
        REQUIRE (fadeInShape (x, FadeCurve::SCurve) == Approx (x * x * (3.0 - 2.0 * x)));
    }

    for (auto curve : { FadeCurve::Linear, FadeCurve::Sine, FadeCurve::SCurve })
    {
        CHECK (fadeInShape (0.0, curve) == 0.0);
        CHECK (fadeInShape (1.0, curve) == Approx (1.0));
        CHECK (fadeInShape (-0.5, curve) == 0.0);   // clamped
        CHECK (fadeInShape (1.5, curve) == Approx (1.0));

        // A fade-out is the fade-in reversed.
        for (double x = 0.0; x <= 1.0; x += 0.1)
            CHECK (fadeOutShape (x, curve) == Approx (fadeInShape (1.0 - x, curve)));

        // Fades only ever rise.
        double last = -1.0;
        for (double x = 0.0; x <= 1.0; x += 0.01)
        {
            const double g = fadeInShape (x, curve);
            CHECK (g >= last);
            last = g;
        }

        CHECK (fadeCurveFromString (toString (curve)) == curve);
    }

    CHECK (fadeInShape (0.5, FadeCurve::SCurve) == Approx (0.5));
    CHECK (fadeInShape (0.25, FadeCurve::SCurve) + fadeInShape (0.75, FadeCurve::SCurve) == Approx (1.0));
    CHECK (fadeCurveFromString ("unknown") == FadeCurve::Linear);
}

TEST_CASE ("Region fade gain: fades at the ends, full in the middle, overlaps multiply", "[fades]")
{
    // A 2 s region with a 0.5 s linear fade-in and a 0.5 s sine fade-out.
    auto gain = [] (double t) { return regionFadeGain (t, 2.0, 0.5, FadeCurve::Linear, 0.5, FadeCurve::Sine); };

    CHECK (gain (0.0) == 0.0);
    CHECK (gain (0.25) == Approx (0.5));
    CHECK (gain (1.0) == Approx (1.0));
    CHECK (gain (1.75) == Approx (fadeOutShape (0.5, FadeCurve::Sine)));
    CHECK (gain (2.0) == Approx (0.0).margin (1e-12));
    CHECK (gain (-0.1) == 0.0);
    CHECK (gain (2.1) == 0.0);

    // No fades: unity everywhere inside.
    CHECK (regionFadeGain (0.0, 1.0, 0.0, FadeCurve::Linear, 0.0, FadeCurve::Linear) == 1.0);

    // Fades longer than the region overlap and multiply.
    const double t = 0.3;
    CHECK (regionFadeGain (t, 1.0, 5.0, FadeCurve::Linear, 5.0, FadeCurve::Linear)
           == Approx (fadeInShape (t, FadeCurve::Linear) * fadeOutShape (t, FadeCurve::Linear)));
}

TEST_CASE ("Quantize is original + strength * (nearest grid - original)", "[quantize]")
{
    CHECK (quantizeOnset (1000, 240, 1.0) == 960);
    CHECK (quantizeOnset (1000, 240, 0.0) == 1000);
    CHECK (quantizeOnset (1000, 240, 0.5) == 980);
    CHECK (quantizeOnset (1100, 240, 0.5) == 1150);   // nearest is 1200
    CHECK (quantizeOnset (120, 240, 1.0) == 240);     // halfway goes to the later line
    CHECK (quantizeOnset (1000, 0, 1.0) == 1000);     // no grid, no change
    CHECK (quantizeOnset (1000, 240, 7.0) == 960);    // strength is clamped
    CHECK (quantizeOnset (1000, 240, std::numeric_limits<double>::quiet_NaN()) == 1000);
}

TEST_CASE ("Quantizing again starts from the performed onset and never tightens further", "[quantize]")
{
    Project project;
    auto track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Felt piano");
    auto clip = doc::addClip (project, track, 0, 3840);
    auto take = doc::addTake (project, clip, "Take 1", "recorded");

    // A slightly late performance: every note 40 ticks after the 16th.
    std::vector<juce::ValueTree> notes;
    for (int i = 0; i < 8; ++i)
        notes.push_back (doc::addNote (project, take, 60, i * 240 + 40, 200, 100));

    project.beginGesture ("Quantize");
    quantizeTakeNotes (project, take, 0, 240, 0.5);
    for (int i = 0; i < 8; ++i)
    {
        CHECK (doc::getTick (notes[(size_t) i], ids::t) == i * 240 + 20);
        CHECK (doc::getTick (notes[(size_t) i], ids::ot) == i * 240 + 40);   // the performance is kept
    }

    // The same 50% again gives the same result, not 25% late.
    project.beginGesture ("Quantize");
    CHECK (quantizeTakeNotes (project, take, 0, 240, 0.5) == 0);
    for (int i = 0; i < 8; ++i)
        CHECK (doc::getTick (notes[(size_t) i], ids::t) == i * 240 + 20);

    // Back to 0% restores the performance exactly.
    project.beginGesture ("Quantize");
    quantizeTakeNotes (project, take, 0, 240, 0.0);
    for (int i = 0; i < 8; ++i)
        CHECK (doc::getTick (notes[(size_t) i], ids::t) == i * 240 + 40);

    // Each quantize was its own undo step.
    REQUIRE (project.undo().undo());
    CHECK (doc::getTick (notes[1], ids::t) == 240 + 20);
}

TEST_CASE ("Quantize lines up with the song's grid, not the region's start", "[quantize]")
{
    Project project;
    auto track = doc::addTrack (project, TrackKind::Midi, Family::Bass, "Bass");
    auto clip = doc::addClip (project, track, 100, 3840);   // a region that starts off the grid
    auto take = doc::addTake (project, clip, "Take 1", "recorded");
    auto onBeat = doc::addNote (project, take, 40, 860, 200, 100);    // song position 960: on the beat
    auto late = doc::addNote (project, take, 40, 900, 200, 100);      // song position 1000

    project.beginGesture();
    quantizeTakeNotes (project, take, 100, 240, 1.0);
    CHECK (doc::getTick (onBeat, ids::t) == 860);
    CHECK (doc::getTick (late, ids::t) == 860);
}

TEST_CASE ("Notes without a performed onset get one before quantizing", "[quantize]")
{
    Project project;
    auto track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Keys");
    auto clip = doc::addClip (project, track, 0, 3840);
    auto take = doc::addTake (project, clip, "Take 1", "drawn");
    auto note = doc::addNote (project, take, 60, 250, 200, 100);
    note.removeProperty (ids::ot, nullptr);

    project.beginGesture();
    quantizeTakeNotes (project, take, 0, 240, 1.0);
    CHECK (doc::getTick (note, ids::ot) == 250);
    CHECK (doc::getTick (note, ids::t) == 240);
}
