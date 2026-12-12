#include "engine/MidiDevices.h"
#include "engine/Engine.h"

namespace take
{
MidiDevices::MidiDevices (Engine& e, Lister l, Opener o)
    : engine (e), lister (std::move (l)), opener (std::move (o))
{
    if (! lister)
        lister = [] { return juce::MidiInput::getAvailableDevices(); };
    if (! opener)
        opener = [] (const juce::MidiDeviceInfo& info, juce::MidiInputCallback* callback)
        {
            auto input = juce::MidiInput::openDevice (info.identifier, callback);
            if (input != nullptr)
                input->start();
            return input;
        };
}

MidiDevices::~MidiDevices()
{
    for (auto& [id, o] : open)
        if (o.input != nullptr)
            o.input->stop();
    open.clear();
}

juce::StringArray MidiDevices::poll()
{
    juce::StringArray added;
    const auto available = lister();
    // Gone: unplugged.
    for (auto it = open.begin(); it != open.end();)
    {
        const bool present = std::any_of (available.begin(), available.end(), [&] (const juce::MidiDeviceInfo& d) { return d.identifier == it->first; });
        if (present)
            ++it;
        else
        {
            if (it->second.input != nullptr)
                it->second.input->stop();
            it = open.erase (it);
        }
    }
    // New: plugged in (or there at start).
    for (const auto& d : available)
        if (open.count (d.identifier) == 0)
        {
            open[d.identifier] = { d.name, opener (d, this) };
            added.add (d.name);
        }
    return added;
}

juce::StringArray MidiDevices::names() const
{
    juce::StringArray list;
    for (const auto& [id, o] : open)
        list.add (o.name);
    return list;
}

std::vector<MidiDevices::Incoming> MidiDevices::drain()
{
    std::vector<Incoming> out;
    const juce::ScopedLock sl (incomingLock);
    out.swap (incoming);
    return out;
}

void MidiDevices::inject (const juce::MidiMessage& message, const juce::String& device)
{
    engine.liveMidi.push (message);
    const juce::ScopedLock sl (incomingLock);
    if (incoming.size() < 4096)
        incoming.push_back ({ message, device });
}

void MidiDevices::handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message)
{
    inject (message, source != nullptr ? source->getName() : juce::String());
}
} // namespace take
