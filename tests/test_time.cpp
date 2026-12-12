#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "core/Doc.h"
#include "core/MusicalTime.h"

using namespace take;

TEST_CASE ("Ticks: 960 per quarter note; bars follow the meter", "[time]")
{
    STATIC_REQUIRE (kTicksPerQuarter == 960);
    STATIC_REQUIRE (kTicksPerSixteenth == 240);

    CHECK (TempoMap (120.0, { 4, 4 }).ticksPerBar() == 3840);
    CHECK (TempoMap (120.0, { 3, 4 }).ticksPerBar() == 2880);
    CHECK (TempoMap (120.0, { 6, 8 }).ticksPerBeat() == 480);
    CHECK (TempoMap (120.0, { 6, 8 }).ticksPerBar() == 2880);
    CHECK (TempoMap (120.0, { 7, 8 }).ticksPerBar() == 3360);
    CHECK (TempoMap (120.0, { 2, 2 }).ticksPerBeat() == 1920);
}

TEST_CASE ("The counter reads bar.beat.16th with a three-digit bar", "[time]")
{
    const TempoMap fourFour (96.0, { 4, 4 });
    CHECK (fourFour.formatBarBeat (0) == "001.1.1");
    CHECK (fourFour.formatBarBeat (8 * 3840) == "009.1.1");
    CHECK (fourFour.formatBarBeat (8 * 3840 + 960 + 240) == "009.2.2");
    CHECK (fourFour.formatBarBeat (8 * 3840 + 239) == "009.1.1");
    CHECK (fourFour.formatBarBeat (3840 - 1) == "001.4.4");
    CHECK (fourFour.formatBarBeat (123 * 3840) == "124.1.1");

    const TempoMap sixEight (120.0, { 6, 8 });
    CHECK (sixEight.formatBarBeat (480) == "001.2.1");
    CHECK (sixEight.formatBarBeat (720) == "001.2.2");
    CHECK (sixEight.formatBarBeat (2880) == "002.1.1");
}

TEST_CASE ("Bar.beat positions convert both ways", "[time]")
{
    const auto meter = GENERATE (Meter { 4, 4 }, Meter { 3, 4 }, Meter { 6, 8 }, Meter { 5, 4 }, Meter { 7, 8 });
    const TempoMap map (100.0, meter);

    for (Tick t = 0; t < 40 * map.ticksPerBar(); t += 37)
    {
        const auto bb = map.toBarBeat (t);
        REQUIRE (map.fromBarBeat (bb) == t);
        REQUIRE (bb.beat >= 1);
        REQUIRE (bb.beat <= meter.num);
        REQUIRE (bb.sixteenth >= 1);
        REQUIRE (bb.sixteenth <= map.sixteenthsPerBeat());
        REQUIRE (bb.ticks >= 0);
        REQUIRE (bb.ticks < kTicksPerSixteenth);
    }

    CHECK (map.barToTicks (1) == 0);
    CHECK (map.barToTicks (9) == 8 * map.ticksPerBar());
}

TEST_CASE ("Ticks and seconds", "[time]")
{
    const TempoMap map (120.0, { 4, 4 });
    CHECK (map.ticksToSeconds (960.0) == Catch::Approx (0.5));
    CHECK (map.ticksToSeconds (3840.0) == Catch::Approx (2.0));
    CHECK (map.secondsToTicks (0.5) == 960);
    CHECK (map.formatClock (960 * 2 * 61) == "1:01.000");
    CHECK (map.formatClock (480) == "0:00.250");

    const double bpm = GENERATE (96.0, 120.0, 97.3, 174.0, 60.0);
    const TempoMap m (bpm, { 4, 4 });
    for (Tick t = 0; t < 2'000'000; t += 1013)
        REQUIRE (m.secondsToTicks (m.ticksToSeconds ((double) t)) == t);
}

TEST_CASE ("Ticks and samples: every tick lands on one sample and comes back", "[time]")
{
    // 96 BPM at 48 kHz: one tick is 31.25 samples; one bar is 2.5 s.
    const TempoMap demo (96.0, { 4, 4 });
    CHECK (demo.ticksToSamples (3840, 48000.0) == 120000);
    CHECK (demo.samplesPerTick (48000.0) == Catch::Approx (31.25));

    const TempoMap fast (120.0, { 4, 4 });
    CHECK (fast.ticksToSamples (960, 48000.0) == 24000);
    CHECK (fast.ticksToSamples (960, 44100.0) == 22050);

    const double rate = GENERATE (44100.0, 48000.0, 96000.0);
    const double bpm = GENERATE (60.0, 96.0, 120.0, 133.7, 240.0);
    const TempoMap m (bpm, { 4, 4 });
    for (Tick t = 0; t < 500'000; t += 97)
        REQUIRE (m.samplesToTicks (m.ticksToSamples (t, rate), rate) == t);
}

TEST_CASE ("Bad tempo or meter falls back to 120 BPM in 4/4", "[time]")
{
    CHECK (TempoMap (0.0, { 4, 4 }).bpm() == 120.0);
    CHECK (TempoMap (std::numeric_limits<double>::quiet_NaN(), { 4, 4 }).bpm() == 120.0);
    CHECK (TempoMap (120.0, { 4, 5 }).meter() == Meter { 4, 4 });
    CHECK (TempoMap (120.0, { 0, 4 }).meter() == Meter { 4, 4 });

    auto project = doc::makeEmptyProject();
    project.setProperty (ids::bpm, 96.0, nullptr);
    project.setProperty (ids::tsNum, 6, nullptr);
    project.setProperty (ids::tsDen, 8, nullptr);
    const auto map = TempoMap::fromProject (project);
    CHECK (map.bpm() == 96.0);
    CHECK (map.meter() == Meter { 6, 8 });
}

TEST_CASE ("Grid lines: nearest, ties go later, negative ticks work", "[time]")
{
    CHECK (nearestGridLine (100, 240) == 0);
    CHECK (nearestGridLine (119, 240) == 0);
    CHECK (nearestGridLine (120, 240) == 240);
    CHECK (nearestGridLine (1000, 240) == 960);
    CHECK (nearestGridLine (-100, 240) == 0);
    CHECK (nearestGridLine (-130, 240) == -240);
    CHECK (nearestGridLine (500, 240, 10) == 490);
    CHECK (nearestGridLine (777, 0) == 777);

    CHECK (gridLineAtOrBefore (239, 240) == 0);
    CHECK (gridLineAtOrBefore (240, 240) == 240);
    CHECK (gridLineAtOrBefore (-1, 240) == -240);
    CHECK (floorDiv (-1, 240) == -1);
    CHECK (floorDiv (-240, 240) == -1);
    CHECK (floorDiv (-241, 240) == -2);
}

TEST_CASE ("TimeAxis converts ticks and pixels", "[time]")
{
    TimeAxis axis (48.0, 0);
    CHECK (axis.tickToX (960) == Catch::Approx (48.0));
    CHECK (axis.xToTick (48.0) == 960);
    CHECK (axis.ticksToWidth (3840) == Catch::Approx (192.0));
    CHECK (axis.widthToTicks (192.0) == 3840);

    axis.setLeftTick (3840);
    CHECK (axis.tickToX (3840) == Catch::Approx (0.0));
    CHECK (axis.tickToX (0) == Catch::Approx (-192.0));
    CHECK (axis.xToTick (-192.0) == 0);

    // Zooming keeps the tick under the mouse in place.
    const double x = 300.0;
    const Tick before = axis.xToTick (x);
    axis.zoomAround (x, 2.5);
    CHECK (axis.pixelsPerQuarter() == Catch::Approx (120.0));
    CHECK (std::abs (axis.xToTick (x) - before) <= 1);

    // Zoom is limited.
    axis.setPixelsPerQuarter (1.0e9);
    CHECK (axis.pixelsPerQuarter() == TimeAxis::maxPixelsPerQuarter);
    axis.setPixelsPerQuarter (0.0);
    CHECK (axis.pixelsPerQuarter() == TimeAxis::minPixelsPerQuarter);
}

TEST_CASE ("TimeAxis picks the finest readable grid", "[time]")
{
    const TempoMap map (120.0, { 4, 4 });
    CHECK (TimeAxis (200.0, 0).gridForSpacing (map, 40.0) == kTicksPerSixteenth);   // 50 px per 16th
    CHECK (TimeAxis (100.0, 0).gridForSpacing (map, 40.0) == 480);                  // 25 px per 16th, 50 per 8th
    CHECK (TimeAxis (48.0, 0).gridForSpacing (map, 40.0) == 960);
    CHECK (TimeAxis (12.0, 0).gridForSpacing (map, 40.0) == 3840);
    CHECK (TimeAxis (4.0, 0).gridForSpacing (map, 40.0) == 3840 * 4);
}
