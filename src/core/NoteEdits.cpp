#include "core/NoteEdits.h"
#include "core/Doc.h"
#include "core/Hash.h"
#include "core/Project.h"
#include "core/RegionEdits.h"

#include <cmath>

namespace take::notes
{
namespace
{
    void setTick (juce::ValueTree& n, const juce::Identifier& id, Tick v, Project& p) { n.setProperty (id, (juce::int64) v, p.um()); }

    // Unlocked MIDI and drum regions among the ids.
    juce::Array<juce::ValueTree> midiRegions (Project& project, const juce::StringArray& regionIds)
    {
        juce::Array<juce::ValueTree> result;
        for (const auto& r : edits::findRegions (project.state(), regionIds))
            if (! doc::isRegionLocked (r) && doc::kindOf (doc::trackOf (r)) != TrackKind::Audio
                && r.getProperty (ids::pattern).toString().isEmpty())
                result.add (r);
        return result;
    }

    juce::Array<juce::ValueTree> notesOf (const juce::ValueTree& take)
    {
        juce::Array<juce::ValueTree> result;
        for (const auto& n : take)
            if (n.hasType (ids::NOTE))
                result.add (n);
        return result;
    }

    bool unlocked (const juce::ValueTree& note) { return ! doc::isRegionLocked (doc::clipOf (note)); }
} // namespace

void moveNotes (Project& project, const juce::Array<juce::ValueTree>& notes, Tick dt, int dp)
{
    for (auto n : notes)
    {
        if (! unlocked (n))
            continue;
        if (dt != 0)
        {
            const Tick t = std::max<Tick> (0, doc::getTick (n, ids::t) + dt);
            setTick (n, ids::t, t, project);
            setTick (n, ids::ot, t, project);
        }
        if (dp != 0)
            n.setProperty (ids::p, juce::jlimit (0, 127, (int) n.getProperty (ids::p) + dp), project.um());
    }
}

void resizeNotes (Project& project, const juce::Array<juce::ValueTree>& notes, Tick dd)
{
    for (auto n : notes)
        if (unlocked (n))
            setTick (n, ids::d, std::max (minNoteLength, doc::getTick (n, ids::d) + dd), project);
}

void setVelocity (Project& project, const juce::Array<juce::ValueTree>& notes, int velocity)
{
    for (auto n : notes)
        if (unlocked (n))
            n.setProperty (ids::v, juce::jlimit (1, 127, velocity), project.um());
}

void deleteNotes (Project& project, const juce::Array<juce::ValueTree>& notes)
{
    for (auto n : notes)
        if (unlocked (n) && n.getParent().isValid())
            n.getParent().removeChild (n, project.um());
}

int scaleVelocity (Project& project, const juce::StringArray& regionIds, double factor)
{
    const auto regions = midiRegions (project, regionIds);
    for (const auto& r : regions)
        for (auto n : notesOf (doc::activeTake (r)))
            n.setProperty (ids::v, juce::jlimit (1, 127, (int) std::lround ((int) n.getProperty (ids::v) * factor)), project.um());
    return regions.size();
}

int changeSpeed (Project& project, const juce::StringArray& regionIds, double factor)
{
    if (factor <= 0.0)
        return 0;
    auto scale = [factor] (Tick t) { return (Tick) std::llround ((double) t / factor); };
    const auto regions = midiRegions (project, regionIds);
    for (auto r : regions)
    {
        for (auto take : r)
        {
            if (! take.hasType (ids::TAKE))
                continue;
            for (auto n : notesOf (take))
            {
                setTick (n, ids::t, scale (doc::getTick (n, ids::t)), project);
                setTick (n, ids::ot, scale (doc::getTick (n, ids::ot, doc::getTick (n, ids::t))), project);
                setTick (n, ids::d, std::max (minNoteLength, scale (doc::getTick (n, ids::d))), project);
            }
        }
        setTick (r, ids::length, std::max (edits::minRegionLength, scale (doc::getTick (r, ids::length))), project);
        setTick (r, ids::offset, scale (doc::getTick (r, ids::offset)), project);
    }
    return regions.size();
}

int humanize (Project& project, const juce::StringArray& regionIds, Tick maxTiming, int maxVelocity, std::uint64_t seed)
{
    const auto regions = midiRegions (project, regionIds);
    for (const auto& r : regions)
    {
        for (auto n : notesOf (doc::activeTake (r)))
        {
            // The same note always moves the same way for the same seed.
            const auto h = hashString (hashMix (hashSeed, seed), n.getProperty (ids::id).toString());
            const double a = unitFromHash (h) * 2.0 - 1.0;
            const double b = unitFromHash (h ^ 0x9e3779b97f4a7c15ull) * 2.0 - 1.0;
            const Tick t = std::max<Tick> (0, doc::getTick (n, ids::t) + (Tick) std::llround (a * (double) maxTiming));
            setTick (n, ids::t, t, project);
            setTick (n, ids::ot, t, project);
            n.setProperty (ids::v, juce::jlimit (1, 127, (int) n.getProperty (ids::v) + (int) std::lround (b * maxVelocity)), project.um());
        }
    }
    return regions.size();
}

int legato (Project& project, const juce::StringArray& regionIds)
{
    const auto regions = midiRegions (project, regionIds);
    for (const auto& r : regions)
    {
        auto list = notesOf (doc::activeTake (r));
        std::sort (list.begin(), list.end(), [] (const juce::ValueTree& a, const juce::ValueTree& b)
                   { return doc::getTick (a, ids::t) < doc::getTick (b, ids::t); });
        const Tick contentEnd = doc::getTick (r, ids::offset) + doc::getTick (r, ids::length);
        for (int i = 0; i < list.size(); ++i)
        {
            const Tick t = doc::getTick (list[i], ids::t);
            Tick next = contentEnd;
            for (int j = i + 1; j < list.size(); ++j)
            {
                const Tick u = doc::getTick (list[j], ids::t);
                if (u > t)
                {
                    next = u;
                    break;
                }
            }
            auto n = list[i];
            setTick (n, ids::d, std::max (minNoteLength, next - t), project);
        }
    }
    return regions.size();
}

int reverse (Project& project, const juce::StringArray& regionIds)
{
    const auto regions = midiRegions (project, regionIds);
    for (const auto& r : regions)
    {
        const Tick a = doc::getTick (r, ids::offset);
        const Tick b = a + doc::getTick (r, ids::length);
        for (auto n : notesOf (doc::activeTake (r)))
        {
            const Tick t = doc::getTick (n, ids::t), d = doc::getTick (n, ids::d);
            if (t < a || t >= b)
                continue;
            const Tick mirrored = std::max (a, a + b - (t + d));
            setTick (n, ids::t, mirrored, project);
            setTick (n, ids::ot, mirrored, project);
        }
    }
    return regions.size();
}
} // namespace take::notes
