#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <cstdint>

// Musical time (spec section 3). TempoMap converts ticks, seconds and samples; TimeAxis converts
// ticks and pixels. Nothing else in TAKE converts time.
namespace take
{
using Tick = std::int64_t;

inline constexpr Tick kTicksPerQuarter = 960;
inline constexpr Tick kTicksPerSixteenth = kTicksPerQuarter / 4;

// floor(a / b) for b > 0, also for negative a.
constexpr Tick floorDiv (Tick a, Tick b) noexcept
{
    const Tick q = a / b;
    return (a % b != 0 && a < 0) ? q - 1 : q;
}

// Grid lines sit at origin + k * grid. Returns the nearest one (ties go to the later line).
constexpr Tick nearestGridLine (Tick t, Tick grid, Tick origin = 0) noexcept
{
    if (grid <= 0)
        return t;
    return origin + floorDiv (t - origin + grid / 2, grid) * grid;
}

// The grid line at or before t.
constexpr Tick gridLineAtOrBefore (Tick t, Tick grid, Tick origin = 0) noexcept
{
    if (grid <= 0)
        return t;
    return origin + floorDiv (t - origin, grid) * grid;
}

struct Meter
{
    int num = 4;   // beats per bar
    int den = 4;   // note value of one beat: 1, 2, 4, 8, 16 or 32

    bool operator== (const Meter&) const = default;
};

// A position as the counter shows it: bar.beat.16th, all counted from 1, plus leftover ticks.
struct BarBeat
{
    int bar = 1;
    int beat = 1;
    int sixteenth = 1;
    Tick ticks = 0;

    bool operator== (const BarBeat&) const = default;
};

class TempoMap
{
public:
    TempoMap() = default;
    TempoMap (double bpm, Meter meter);

    // Reads bpm, tsNum and tsDen from a PROJECT node; out-of-range values fall back to 120 and 4/4.
    static TempoMap fromProject (const juce::ValueTree& project);

    double bpm() const noexcept { return tempo; }
    Meter meter() const noexcept { return sig; }

    Tick ticksPerBeat() const noexcept { return kTicksPerQuarter * 4 / sig.den; }
    Tick ticksPerBar() const noexcept { return ticksPerBeat() * sig.num; }
    int sixteenthsPerBeat() const noexcept { return (int) (ticksPerBeat() / kTicksPerSixteenth); }

    // ---- seconds
    double ticksToSeconds (double ticks) const noexcept { return ticks * secondsPerTick(); }
    double secondsToTicksExact (double seconds) const noexcept { return seconds / secondsPerTick(); }
    Tick secondsToTicks (double seconds) const noexcept;     // nearest tick

    // ---- samples. A tick position always maps to the same sample: round(ticks * samplesPerTick).
    double samplesPerTick (double sampleRate) const noexcept { return secondsPerTick() * sampleRate; }
    std::int64_t ticksToSamples (Tick ticks, double sampleRate) const noexcept;
    double ticksToSamplesExact (double ticks, double sampleRate) const noexcept { return ticks * samplesPerTick (sampleRate); }
    Tick samplesToTicks (std::int64_t samples, double sampleRate) const noexcept;  // nearest tick
    double samplesToTicksExact (double samples, double sampleRate) const noexcept { return samples / samplesPerTick (sampleRate); }

    // ---- bars and beats
    Tick barToTicks (int bar) const noexcept { return (Tick) (bar - 1) * ticksPerBar(); }  // bar counted from 1
    BarBeat toBarBeat (Tick ticks) const noexcept;
    Tick fromBarBeat (const BarBeat& position) const noexcept;

    // "009.1.1"
    juce::String formatBarBeat (Tick ticks) const;
    // "0:12.345" (minutes:seconds.milliseconds)
    juce::String formatClock (Tick ticks) const;

private:
    double secondsPerTick() const noexcept { return 60.0 / (tempo * (double) kTicksPerQuarter); }

    double tempo = 120.0;
    Meter sig;
};

// Ticks <-> pixels for one view. x is measured from the view's left edge.
class TimeAxis
{
public:
    TimeAxis() = default;
    TimeAxis (double pixelsPerQuarter, Tick leftTick);

    double pixelsPerQuarter() const noexcept { return ppq; }
    double pixelsPerTick() const noexcept { return ppq / (double) kTicksPerQuarter; }
    Tick leftTick() const noexcept { return left; }

    double tickToX (Tick t) const noexcept { return (double) (t - left) * pixelsPerTick(); }
    double tickToXExact (double t) const noexcept { return (t - (double) left) * pixelsPerTick(); }
    Tick xToTick (double x) const noexcept;
    double ticksToWidth (Tick ticks) const noexcept { return (double) ticks * pixelsPerTick(); }
    Tick widthToTicks (double width) const noexcept;

    void setLeftTick (Tick t) noexcept { left = t; }
    void setPixelsPerQuarter (double newPpq) noexcept;
    // Zooms by factor while keeping the tick under x where it is.
    void zoomAround (double x, double factor) noexcept;

    // The finest musical grid whose lines are at least minPixels apart:
    // 16th, 8th, beat, bar, 2 bars, 4 bars, ...
    Tick gridForSpacing (const TempoMap& tempo, double minPixels) const noexcept;

    static constexpr double minPixelsPerQuarter = 2.0;
    static constexpr double maxPixelsPerQuarter = 2000.0;

private:
    double ppq = 48.0;
    Tick left = 0;
};
} // namespace take
