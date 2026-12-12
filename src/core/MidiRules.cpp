#include "core/MidiRules.h"
#include "core/Doc.h"

namespace take
{
namespace routing
{
    juce::String choose (const juce::ValueTree& project, bool designerOpen, bool inspectorShown,
                         const juce::String& selectedTrack, const juce::String& selectedRegion)
    {
        if (designerOpen)
            return "designer";
        auto playable = [] (const juce::ValueTree& t)
        {
            const auto k = doc::kindOf (t);
            return t.hasType (ids::TRACK) && (k == TrackKind::Midi || k == TrackKind::Drums);
        };
        const auto selected = doc::findById (project, selectedTrack);
        if (inspectorShown && playable (selected) && selected.getChildWithName (ids::SAMPLER).isValid())
            return selectedTrack;
        for (const auto& t : doc::container (project, ids::TRACKS))
            if (playable (t) && (bool) t.getProperty (ids::arm, false))
                return t.getProperty (ids::id).toString();
        if (playable (selected))
            return selectedTrack;
        const auto regionTrack = doc::trackOf (doc::findById (project, selectedRegion));
        if (playable (regionTrack))
            return regionTrack.getProperty (ids::id).toString();
        return {};
    }
} // namespace routing

bool MidiLearn::controller (int channel, int cc, int value, const std::function<void (const juce::String&, float)>& apply)
{
    if (pending.isNotEmpty())
    {
        if (! learnable (cc))
            return false;
        // One controller drives one thing, and one thing listens to one controller.
        list.erase (std::remove_if (list.begin(), list.end(), [&] (const Binding& b)
                    { return (b.channel == channel && b.cc == cc) || b.target == pending; }), list.end());
        list.push_back ({ channel, cc, pending });
        pending.clear();
        return true;
    }
    for (const auto& b : list)
        if (b.cc == cc && b.channel == channel && apply)
            apply (b.target, juce::jlimit (0, 127, value) / 127.0f);
    return false;
}

void MidiLearn::forget (const juce::String& target)
{
    list.erase (std::remove_if (list.begin(), list.end(), [&] (const Binding& b) { return b.target == target; }), list.end());
}

juce::String MidiLearn::toJson() const
{
    juce::Array<juce::var> items;
    for (const auto& b : list)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("channel", b.channel);
        o->setProperty ("cc", b.cc);
        o->setProperty ("target", b.target);
        items.add (juce::var (o));
    }
    return juce::JSON::toString (items);
}

void MidiLearn::fromJson (const juce::String& json)
{
    list.clear();
    const auto parsed = juce::JSON::parse (json);   // keep it alive while reading it
    if (auto* items = parsed.getArray())
        for (const auto& item : *items)
        {
            const int cc = item.getProperty ("cc", -1);
            const int channel = item.getProperty ("channel", 0);
            const auto target = item.getProperty ("target", {}).toString().substring (0, 80);
            if (learnable (cc) && channel >= 1 && channel <= 16 && target.isNotEmpty() && list.size() < 256)
                list.push_back ({ channel, cc, target });
        }
}

void MidiCapture::prune (double now)
{
    while (! events.empty() && events.front().seconds < now - keepSeconds)
        events.pop_front();
}

void MidiCapture::add (double now, int pitch, int velocity)
{
    events.push_back ({ now, juce::jlimit (0, 127, pitch), juce::jlimit (0, 127, velocity) });
    prune (now);
    while (events.size() > 50000)
        events.pop_front();
}

std::vector<MidiCapture::Note> MidiCapture::notes (double now, const TempoMap& tempo) const
{
    std::vector<Note> result;
    const double from = now - keepSeconds;
    std::vector<int> open (128, -1);   // index into result of the note held on each key
    double first = -1.0;
    for (const auto& e : events)
    {
        if (e.seconds < from)
            continue;
        if (first < 0.0 && e.velocity > 0)
            first = e.seconds;
        if (first < 0.0)
            continue;   // a note-off for a key pressed before the window
        const Tick t = tempo.secondsToTicks (e.seconds - first);
        auto& slot = open[(size_t) e.pitch];
        if (slot >= 0)
        {
            result[(size_t) slot].d = std::max<Tick> (1, t - result[(size_t) slot].t);
            slot = -1;
        }
        if (e.velocity > 0)
        {
            slot = (int) result.size();
            result.push_back ({ e.pitch, t, 0, e.velocity });
        }
    }
    for (auto& n : result)
        if (n.d == 0)
            n.d = std::max<Tick> (1, tempo.secondsToTicks (now - first) - n.t);
    return result;
}
} // namespace take
