#include "core/Automation.h"
#include "core/Doc.h"
#include "core/Project.h"

namespace take::automation
{
namespace
{
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

    juce::ValueTree insertFor (const juce::ValueTree& track, const juce::String& param, int& n)
    {
        const auto insertId = param.fromFirstOccurrenceOf (":", false, false).upToFirstOccurrenceOf (":", false, false);
        n = param.fromLastOccurrenceOf (":", false, false).getIntValue();
        for (const auto& insert : track.getChildWithName (ids::INSERTS))
            if (idOf (insert) == insertId)
                return insert;
        return {};
    }
} // namespace

std::vector<Target> targets (const juce::ValueTree& track)
{
    std::vector<Target> list = {
        { "volume", "Volume", { "Volume", -60.0f, 12.0f, 0.0f, false, false, "dB" } },
        { "pan", "Pan", { "Pan", -1.0f, 1.0f, 0.0f, false, false, "pan" } },
        { "reverbSend", "Reverb send", { "Reverb", 0.0f, 1.0f, 0.0f, false, false, "%" } },
        { "echoSend", "Echo send", { "Echo", 0.0f, 1.0f, 0.0f, false, false, "%" } },
    };
    for (const auto& insert : track.getChildWithName (ids::INSERTS))
        for (int n = 0; n < plugins::numControls (insert); ++n)
            list.push_back ({ "fx:" + idOf (insert) + ":" + juce::String (n),
                              plugins::nameOf (insert) + ": " + plugins::controlName (insert, n), plugins::controlInfo (insert, n) });
    return list;
}

Target targetFor (const juce::ValueTree& track, const juce::String& param)
{
    for (const auto& t : targets (track))
        if (t.param == param)
            return t;
    return {};
}

double currentValue (const juce::ValueTree& track, const juce::String& param)
{
    if (param == "volume") return juce::jlimit (-60.0, 12.0, (double) track.getProperty (ids::gainDb, 0.0));
    if (param == "pan") return track.getProperty (ids::pan, 0.0);
    if (param == "reverbSend") return track.getProperty (ids::reverbSend, 0.0);
    if (param == "echoSend") return track.getProperty (ids::echoSend, 0.0);
    int n = 0;
    const auto insert = insertFor (track, param, n);
    if (! insert.isValid())
        return 0.0;
    return insert.getProperty (plugins::controlId (juce::jlimit (0, 2, n)), plugins::controlInfo (insert, n).defaultValue);
}

juce::String format (const Target& target, double v)
{
    if (juce::String (target.range.unit) == "pan")
        return std::abs (v) < 0.01 ? juce::String ("Centre") : juce::String (juce::roundToInt (std::abs (v) * 100)) + (v < 0 ? " L" : " R");
    if (target.param == "volume" && v <= -59.95)
        return "-inf dB";
    return formatFxValue (target.range, (float) v);
}

juce::ValueTree lane (const juce::ValueTree& track, const juce::String& param)
{
    for (const auto& l : track.getChildWithName (ids::AUTOMATION))
        if (l.hasType (ids::LANE) && l.getProperty (ids::param).toString() == param)
            return l;
    return {};
}

juce::ValueTree addPoint (Project& project, juce::ValueTree track, const juce::String& param, Tick t, double value)
{
    auto l = lane (track, param);
    if (! l.isValid())
    {
        l = juce::ValueTree (ids::LANE);
        l.setProperty (ids::param, param, nullptr);
        track.getOrCreateChildWithName (ids::AUTOMATION, project.um()).appendChild (l, project.um());
    }
    const auto range = targetFor (track, param).range;
    juce::ValueTree point (ids::POINT);
    point.setProperty (ids::t, (juce::int64) std::max<Tick> (0, t), nullptr);
    point.setProperty (ids::v, juce::jlimit ((double) range.minValue, (double) range.maxValue, value), nullptr);
    int index = 0;
    while (index < l.getNumChildren() && doc::getTick (l.getChild (index), ids::t) <= t)
        ++index;
    l.addChild (point, index, project.um());
    return point;
}

void movePoint (Project& project, juce::ValueTree point, Tick t, double value)
{
    auto l = point.getParent();
    const auto range = targetFor (doc::trackOf (l), l.getProperty (ids::param).toString()).range;
    point.setProperty (ids::t, (juce::int64) std::max<Tick> (0, t), project.um());
    point.setProperty (ids::v, juce::jlimit ((double) range.minValue, (double) range.maxValue, value), project.um());
    // Keep the points in time order.
    int from = l.indexOf (point), to = from;
    while (to > 0 && doc::getTick (l.getChild (to - 1), ids::t) > t)
        --to;
    while (to < l.getNumChildren() - 1 && doc::getTick (l.getChild (to + 1), ids::t) < t)
        ++to;
    if (to != from)
        l.moveChild (from, to, project.um());
}

void removePoint (Project& project, juce::ValueTree point)
{
    auto l = point.getParent();
    l.removeChild (point, project.um());
    if (l.getNumChildren() == 0)
        l.getParent().removeChild (l, project.um());
}

void show (Project& project, juce::ValueTree track, const juce::String& param)
{
    track.setProperty (ids::showAuto, true, project.um());
    track.setProperty (ids::autoParam, param, project.um());
}

double valueAt (const juce::ValueTree& track, const juce::String& param, Tick t)
{
    const auto l = lane (track, param);
    if (! l.isValid() || l.getNumChildren() == 0)
        return currentValue (track, param);
    juce::ValueTree before, after;
    for (const auto& p : l)
    {
        if (doc::getTick (p, ids::t) <= t)
            before = p;
        else if (! after.isValid())
            after = p;
    }
    if (! before.isValid())
        return after.getProperty (ids::v);
    if (! after.isValid())
        return before.getProperty (ids::v);
    const double t0 = (double) doc::getTick (before, ids::t), t1 = (double) doc::getTick (after, ids::t);
    const double f = t1 > t0 ? ((double) t - t0) / (t1 - t0) : 0.0;
    return (double) before.getProperty (ids::v) + f * ((double) after.getProperty (ids::v) - (double) before.getProperty (ids::v));
}
} // namespace take::automation
