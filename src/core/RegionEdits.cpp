#include "core/RegionEdits.h"
#include "core/Doc.h"
#include "core/Project.h"
#include "core/Quantize.h"

#include <cmath>

namespace take::edits
{
namespace
{
    Tick startOf (const juce::ValueTree& c) { return doc::getTick (c, ids::start); }
    Tick lengthOf (const juce::ValueTree& c) { return doc::getTick (c, ids::length); }
    Tick endOf (const juce::ValueTree& c) { return startOf (c) + lengthOf (c); }

    void setTick (juce::ValueTree& node, const juce::Identifier& id, Tick value, Project& project)
    {
        node.setProperty (id, (juce::int64) value, project.um());
    }

    bool isAudio (const juce::ValueTree& clip) { return doc::kindOf (doc::trackOf (clip)) == TrackKind::Audio; }

    void renewIds (Project& project, juce::ValueTree& node, std::map<juce::String, juce::String>& takeIdMap)
    {
        if (node.hasProperty (ids::id))
        {
            const auto old = node.getProperty (ids::id).toString();
            const juce::juce_wchar prefix = old.isNotEmpty() && juce::CharacterFunctions::isLetter (old[0]) ? old[0] : 'x';
            const auto fresh = project.newId (prefix);
            if (node.hasType (ids::TAKE))
                takeIdMap[old] = fresh;
            node.setProperty (ids::id, fresh, nullptr);
        }
        for (auto child : node)
            renewIds (project, child, takeIdMap);
    }

    void remapTakeRefs (juce::ValueTree& node, const std::map<juce::String, juce::String>& map)
    {
        for (auto* prop : { &ids::activeTake, &ids::take })
        {
            if (node.hasProperty (*prop))
            {
                const auto it = map.find (node.getProperty (*prop).toString());
                if (it != map.end())
                    node.setProperty (*prop, it->second, nullptr);
            }
        }
        for (auto child : node)
            remapTakeRefs (child, map);
    }
} // namespace

juce::Array<juce::ValueTree> findRegions (const juce::ValueTree& root, const juce::StringArray& regionIds)
{
    juce::Array<juce::ValueTree> result;
    doc::forEach (root, ids::CLIP, [&] (const juce::ValueTree& clip)
    {
        if (regionIds.contains (clip.getProperty (ids::id).toString()))
            result.add (clip);
    });
    return result;
}

juce::ValueTree copyWithNewIds (Project& project, const juce::ValueTree& region)
{
    auto copy = region.createCopy();
    std::map<juce::String, juce::String> takeIdMap;
    renewIds (project, copy, takeIdMap);
    remapTakeRefs (copy, takeIdMap);
    return copy;
}

int moveRegions (Project& project, const juce::StringArray& regionIds, Tick delta, const juce::String& targetTrackId)
{
    auto regions = findRegions (project.state(), regionIds);

    // The whole selection moves together, so clamp the delta by its earliest region.
    Tick earliest = std::numeric_limits<Tick>::max();
    for (const auto& r : regions)
        if (! doc::isRegionLocked (r))
            earliest = std::min (earliest, startOf (r));
    if (earliest == std::numeric_limits<Tick>::max())
        return 0;
    delta = std::max (delta, -earliest);

    juce::ValueTree target;
    if (targetTrackId.isNotEmpty())
        target = doc::findById (project.state(), targetTrackId);

    int moved = 0;
    for (auto r : regions)
    {
        if (doc::isRegionLocked (r) || ! r.getParent().hasType (ids::CLIPS))
            continue;

        if (target.isValid() && target != doc::trackOf (r) && ! (bool) target.getProperty (ids::locked, false)
            && doc::kindOf (target) == doc::kindOf (doc::trackOf (r)))
        {
            auto from = r.getParent();
            from.removeChild (r, project.um());
            target.getOrCreateChildWithName (ids::CLIPS, project.um()).appendChild (r, project.um());
        }

        if (delta != 0)
            setTick (r, ids::start, startOf (r) + delta, project);
        ++moved;
    }
    return moved;
}

int trimEnd (Project& project, const juce::StringArray& regionIds, Tick delta)
{
    int changed = 0;
    for (auto r : findRegions (project.state(), regionIds))
    {
        if (doc::isRegionLocked (r))
            continue;
        const Tick length = std::max (minRegionLength, lengthOf (r) + delta);
        if (length != lengthOf (r))
        {
            setTick (r, ids::length, length, project);
            ++changed;
        }
    }
    return changed;
}

int trimStart (Project& project, const juce::StringArray& regionIds, Tick delta)
{
    int changed = 0;
    for (auto r : findRegions (project.state(), regionIds))
    {
        if (doc::isRegionLocked (r))
            continue;
        const Tick offset = doc::getTick (r, ids::offset);
        // Keep the content in place: start, length and offset move together. The content cannot start
        // before its own beginning, and the region keeps a minimum length.
        Tick d = std::max ({ delta, -offset, -startOf (r) });
        d = std::min (d, lengthOf (r) - minRegionLength);
        if (d == 0)
            continue;
        setTick (r, ids::start, startOf (r) + d, project);
        setTick (r, ids::length, lengthOf (r) - d, project);
        setTick (r, ids::offset, offset + d, project);
        ++changed;
    }
    return changed;
}

juce::StringArray splitRegions (Project& project, const juce::StringArray& regionIds, Tick at)
{
    juce::StringArray made;
    for (auto r : findRegions (project.state(), regionIds))
    {
        if (doc::isRegionLocked (r) || at <= startOf (r) + minRegionLength / 2 || at >= endOf (r) - minRegionLength / 2)
            continue;

        auto right = copyWithNewIds (project, r);
        const Tick leftLength = at - startOf (r);
        right.setProperty (ids::start, (juce::int64) at, nullptr);
        right.setProperty (ids::length, (juce::int64) (lengthOf (r) - leftLength), nullptr);
        right.setProperty (ids::offset, (juce::int64) (doc::getTick (r, ids::offset) + leftLength), nullptr);
        right.setProperty (ids::fadeIn, 0.0, nullptr);

        setTick (r, ids::length, leftLength, project);
        r.setProperty (ids::fadeOut, 0.0, project.um());

        auto parent = r.getParent();
        parent.addChild (right, parent.indexOf (r) + 1, project.um());
        made.add (right.getProperty (ids::id).toString());
    }
    return made;
}

juce::StringArray duplicateRegions (Project& project, const juce::StringArray& regionIds)
{
    auto regions = findRegions (project.state(), regionIds);
    if (regions.isEmpty())
        return {};

    Tick first = std::numeric_limits<Tick>::max(), last = 0;
    for (const auto& r : regions)
    {
        first = std::min (first, startOf (r));
        last = std::max (last, endOf (r));
    }
    const Tick delta = last - first;

    juce::StringArray made;
    for (const auto& r : regions)
    {
        if (! r.getParent().hasType (ids::CLIPS))
            continue;
        auto copy = copyWithNewIds (project, r);
        copy.setProperty (ids::start, (juce::int64) (startOf (r) + delta), nullptr);
        copy.setProperty (ids::locked, false, nullptr);
        r.getParent().appendChild (copy, project.um());
        made.add (copy.getProperty (ids::id).toString());
    }
    return made;
}

juce::StringArray repeatRegion (Project& project, const juce::String& regionId, int times)
{
    const auto regions = findRegions (project.state(), juce::StringArray (regionId));
    if (regions.isEmpty() || ! regions[0].getParent().hasType (ids::CLIPS))
        return {};
    const auto& r = regions.getReference (0);

    juce::StringArray made;
    for (int i = 1; i <= juce::jlimit (0, 256, times); ++i)
    {
        auto copy = copyWithNewIds (project, r);
        copy.setProperty (ids::start, (juce::int64) (startOf (r) + i * lengthOf (r)), nullptr);
        copy.setProperty (ids::locked, false, nullptr);
        r.getParent().appendChild (copy, project.um());
        made.add (copy.getProperty (ids::id).toString());
    }
    return made;
}

int deleteRegions (Project& project, const juce::StringArray& regionIds)
{
    int deleted = 0;
    for (auto r : findRegions (project.state(), regionIds))
    {
        if (doc::isRegionLocked (r))
            continue;
        r.getParent().removeChild (r, project.um());
        ++deleted;
    }
    return deleted;
}

int setRegionProperty (Project& project, const juce::StringArray& regionIds, const juce::Identifier& property, const juce::var& value)
{
    int changed = 0;
    for (auto r : findRegions (project.state(), regionIds))
    {
        if (property != ids::locked && doc::isRegionLocked (r))
            continue;
        if (r.getProperty (property) != value)
        {
            r.setProperty (property, value, project.um());
            ++changed;
        }
    }
    return changed;
}

int adjustFade (Project& project, const juce::StringArray& regionIds, bool fadeIn, double deltaSeconds)
{
    int changed = 0;
    const auto tempo = project.tempo();
    for (auto r : findRegions (project.state(), regionIds))
    {
        if (doc::isRegionLocked (r) || ! isAudio (r))
            continue;
        const auto& id = fadeIn ? ids::fadeIn : ids::fadeOut;
        const double length = tempo.ticksToSeconds ((double) lengthOf (r));
        const double value = juce::jlimit (0.0, length, (double) r.getProperty (id, 0.0) + deltaSeconds);
        if (value != (double) r.getProperty (id, 0.0))
        {
            r.setProperty (id, value, project.um());
            ++changed;
        }
    }
    return changed;
}

int adjustGain (Project& project, const juce::StringArray& regionIds, double deltaDb)
{
    int changed = 0;
    for (auto r : findRegions (project.state(), regionIds))
    {
        if (doc::isRegionLocked (r))
            continue;
        const double value = juce::jlimit (-60.0, 24.0, (double) r.getProperty (ids::gainDb, 0.0) + deltaDb);
        r.setProperty (ids::gainDb, std::round (value * 100.0) / 100.0, project.um());
        ++changed;
    }
    return changed;
}

int transpose (Project& project, const juce::StringArray& regionIds, int semitones)
{
    int changed = 0;
    for (auto r : findRegions (project.state(), regionIds))
    {
        if (doc::isRegionLocked (r) || isAudio (r))
            continue;
        const int value = juce::jlimit (-48, 48, (int) r.getProperty (ids::transpose, 0) + semitones);
        r.setProperty (ids::transpose, value, project.um());
        ++changed;
    }
    return changed;
}

int quantize (Project& project, const juce::StringArray& regionIds, Tick grid, double strength)
{
    int changed = 0;
    for (auto r : findRegions (project.state(), regionIds))
    {
        if (doc::isRegionLocked (r) || isAudio (r))
            continue;
        const Tick contentStart = startOf (r) - doc::getTick (r, ids::offset);
        for (auto take : r)
            if (take.hasType (ids::TAKE))
                quantizeTakeNotes (project, take, contentStart, grid, strength);
        r.setProperty (ids::qGrid, (juce::int64) grid, project.um());
        r.setProperty (ids::qStrength, strength, project.um());
        ++changed;
    }
    return changed;
}

juce::ValueTree addEmptyRegion (Project& project, juce::ValueTree track, Tick start, Tick length)
{
    auto clip = doc::addClip (project, track, start, length);
    doc::addTake (project, clip, "Take 1", "drawn");
    return clip;
}
} // namespace take::edits
