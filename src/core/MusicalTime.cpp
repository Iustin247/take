#include "core/MusicalTime.h"
#include "core/Ids.h"

#include <cmath>

namespace take
{
namespace
{
    bool isValidDenominator (int den) noexcept
    {
        return den == 1 || den == 2 || den == 4 || den == 8 || den == 16 || den == 32;
    }
} // namespace

TempoMap::TempoMap (double bpm, Meter meter)
{
    tempo = (std::isfinite (bpm) && bpm >= 20.0 && bpm <= 400.0) ? bpm : 120.0;
    sig = (meter.num >= 1 && meter.num <= 32 && isValidDenominator (meter.den)) ? meter : Meter {};
}

TempoMap TempoMap::fromProject (const juce::ValueTree& project)
{
    return TempoMap ((double) project.getProperty (ids::bpm, 120.0),
                     Meter { (int) project.getProperty (ids::tsNum, 4), (int) project.getProperty (ids::tsDen, 4) });
}

Tick TempoMap::secondsToTicks (double seconds) const noexcept
{
    return (Tick) std::llround (secondsToTicksExact (seconds));
}

std::int64_t TempoMap::ticksToSamples (Tick ticks, double sampleRate) const noexcept
{
    return (std::int64_t) std::llround ((double) ticks * samplesPerTick (sampleRate));
}

Tick TempoMap::samplesToTicks (std::int64_t samples, double sampleRate) const noexcept
{
    return (Tick) std::llround (samplesToTicksExact ((double) samples, sampleRate));
}

BarBeat TempoMap::toBarBeat (Tick ticks) const noexcept
{
    const Tick bar = floorDiv (ticks, ticksPerBar());
    const Tick inBar = ticks - bar * ticksPerBar();
    const Tick beat = inBar / ticksPerBeat();
    const Tick inBeat = inBar - beat * ticksPerBeat();
    const Tick sixteenth = inBeat / kTicksPerSixteenth;

    BarBeat result;
    result.bar = (int) bar + 1;
    result.beat = (int) beat + 1;
    result.sixteenth = (int) sixteenth + 1;
    result.ticks = inBeat - sixteenth * kTicksPerSixteenth;
    return result;
}

Tick TempoMap::fromBarBeat (const BarBeat& position) const noexcept
{
    return (Tick) (position.bar - 1) * ticksPerBar()
         + (Tick) (position.beat - 1) * ticksPerBeat()
         + (Tick) (position.sixteenth - 1) * kTicksPerSixteenth
         + position.ticks;
}

juce::String TempoMap::formatBarBeat (Tick ticks) const
{
    const auto bb = toBarBeat (ticks);
    juce::String bar = juce::String (std::abs (bb.bar)).paddedLeft ('0', 3);
    if (bb.bar < 0)
        bar = "-" + bar;
    return bar + "." + juce::String (bb.beat) + "." + juce::String (bb.sixteenth);
}

juce::String TempoMap::formatClock (Tick ticks) const
{
    const double seconds = ticksToSeconds ((double) ticks);
    const auto totalMs = (std::int64_t) std::llround (std::abs (seconds) * 1000.0);
    const auto minutes = totalMs / 60000;
    const auto secs = (totalMs / 1000) % 60;
    const auto ms = totalMs % 1000;
    return juce::String (seconds < 0 && totalMs > 0 ? "-" : "")
         + juce::String (minutes) + ":" + juce::String (secs).paddedLeft ('0', 2)
         + "." + juce::String (ms).paddedLeft ('0', 3);
}

// -------------------------------------------------------------------------------------------------

TimeAxis::TimeAxis (double pixelsPerQuarter, Tick leftTick)
    : left (leftTick)
{
    setPixelsPerQuarter (pixelsPerQuarter);
}

Tick TimeAxis::xToTick (double x) const noexcept
{
    return left + (Tick) std::llround (x / pixelsPerTick());
}

Tick TimeAxis::widthToTicks (double width) const noexcept
{
    return (Tick) std::llround (width / pixelsPerTick());
}

void TimeAxis::setPixelsPerQuarter (double newPpq) noexcept
{
    ppq = juce::jlimit (minPixelsPerQuarter, maxPixelsPerQuarter, std::isfinite (newPpq) ? newPpq : 48.0);
}

void TimeAxis::zoomAround (double x, double factor) noexcept
{
    const double tickUnderX = (double) left + x / pixelsPerTick();
    setPixelsPerQuarter (ppq * factor);
    left = (Tick) std::llround (tickUnderX - x / pixelsPerTick());
}

Tick TimeAxis::gridForSpacing (const TempoMap& tempo, double minPixels) const noexcept
{
    const Tick candidates[] = { kTicksPerSixteenth, kTicksPerSixteenth * 2, tempo.ticksPerBeat() };
    for (auto grid : candidates)
        if (ticksToWidth (grid) >= minPixels)
            return grid;

    Tick grid = tempo.ticksPerBar();
    while (ticksToWidth (grid) < minPixels && grid < tempo.ticksPerBar() * 1024)
        grid *= 2;
    return grid;
}
} // namespace take
