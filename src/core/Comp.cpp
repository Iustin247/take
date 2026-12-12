#include "core/Comp.h"
#include "core/Doc.h"
#include "core/Project.h"

namespace take::comp
{
std::vector<Segment> segments (const juce::ValueTree& clip)
{
    std::vector<Segment> list;
    for (const auto& seg : clip.getChildWithName (ids::COMP))
        if (seg.hasType (ids::SEG))
            list.push_back ({ seg.getProperty (ids::take).toString(), doc::getTick (seg, ids::start), doc::getTick (seg, ids::end) });
    std::sort (list.begin(), list.end(), [] (const Segment& a, const Segment& b) { return a.start < b.start; });
    return list;
}

namespace
{
    void writeSegments (Project& project, juce::ValueTree clip, const std::vector<Segment>& list)
    {
        auto compNode = clip.getChildWithName (ids::COMP);
        if (! compNode.isValid())
        {
            compNode = juce::ValueTree (ids::COMP);
            clip.appendChild (compNode, project.um());
        }
        compNode.removeAllChildren (project.um());
        for (const auto& s : list)
        {
            juce::ValueTree seg (ids::SEG);
            seg.setProperty (ids::take, s.take, nullptr);
            seg.setProperty (ids::start, (juce::int64) s.start, nullptr);
            seg.setProperty (ids::end, (juce::int64) s.end, nullptr);
            compNode.appendChild (seg, project.um());
        }
    }
} // namespace

bool useTake (Project& project, juce::ValueTree clip, const juce::String& takeId, Tick a, Tick b)
{
    if (doc::isRegionLocked (clip) || ! doc::findById (project.state(), takeId).hasType (ids::TAKE))
        return false;

    const Tick windowStart = doc::getTick (clip, ids::offset);
    const Tick windowEnd = windowStart + doc::getTick (clip, ids::length);
    const Tick lo = std::min (a, b), hi = std::max (a, b);
    a = juce::jlimit (windowStart, windowEnd, lo);
    b = juce::jlimit (windowStart, windowEnd, hi);
    if (b <= a)
        return false;

    auto list = segments (clip);
    if (list.empty())
        list.push_back ({ doc::activeTake (clip).getProperty (ids::id).toString(), windowStart, windowEnd });

    // Cut [a, b) out of every segment, then put the new one in.
    std::vector<Segment> next;
    for (const auto& s : list)
    {
        if (s.end <= a || s.start >= b)
        {
            next.push_back (s);
            continue;
        }
        if (s.start < a)
            next.push_back ({ s.take, s.start, a });
        if (s.end > b)
            next.push_back ({ s.take, b, s.end });
    }
    next.push_back ({ takeId, a, b });
    std::sort (next.begin(), next.end(), [] (const Segment& x, const Segment& y) { return x.start < y.start; });

    // Join neighbours that use the same take.
    std::vector<Segment> joined;
    for (const auto& s : next)
    {
        if (! joined.empty() && joined.back().take == s.take && joined.back().end == s.start)
            joined.back().end = s.end;
        else
            joined.push_back (s);
    }

    writeSegments (project, clip, joined);
    return true;
}

bool useWholeTake (Project& project, juce::ValueTree clip, const juce::String& takeId)
{
    if (doc::isRegionLocked (clip))
        return false;
    auto compNode = clip.getChildWithName (ids::COMP);
    if (compNode.isValid())
        clip.removeChild (compNode, project.um());
    clip.setProperty (ids::activeTake, takeId, project.um());
    return true;
}
} // namespace take::comp
