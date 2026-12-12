#include "core/Quantize.h"
#include "core/Doc.h"
#include "core/Project.h"

#include <cmath>

namespace take
{
Tick quantizeOnset (Tick performed, Tick grid, double strength, Tick gridOrigin) noexcept
{
    if (grid <= 0 || ! std::isfinite (strength))
        return performed;

    strength = std::clamp (strength, 0.0, 1.0);
    const Tick nearest = nearestGridLine (performed, grid, gridOrigin);
    return performed + (Tick) std::llround (strength * (double) (nearest - performed));
}

int quantizeTakeNotes (Project& project, juce::ValueTree take, Tick contentStart, Tick grid, double strength)
{
    int moved = 0;
    for (auto note : take)
    {
        if (! note.hasType (ids::NOTE))
            continue;

        const Tick current = doc::getTick (note, ids::t);
        const Tick performed = doc::getTick (note, ids::ot, current);
        const Tick target = quantizeOnset (contentStart + performed, grid, strength) - contentStart;

        if (! note.hasProperty (ids::ot))
            note.setProperty (ids::ot, (juce::int64) performed, project.um());

        if (target != current)
        {
            note.setProperty (ids::t, (juce::int64) target, project.um());
            ++moved;
        }
    }
    return moved;
}
} // namespace take
