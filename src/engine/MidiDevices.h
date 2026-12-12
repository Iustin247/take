#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <functional>
#include <map>

// MIDI keyboards (spec section 8): every input is opened at start, and one plugged in later is noticed by the
// next poll (the session polls every second). Messages go straight to the engine's live queue, and to the
// message thread for the status line, MIDI learn and capture.
namespace take
{
class Engine;

class MidiDevices : private juce::MidiInputCallback
{
public:
    static constexpr int pollMilliseconds = 1000;

    using Lister = std::function<juce::Array<juce::MidiDeviceInfo>()>;
    // Opens a device and starts it; may return nullptr (tests). The callback is this object.
    using Opener = std::function<std::unique_ptr<juce::MidiInput> (const juce::MidiDeviceInfo&, juce::MidiInputCallback*)>;

    explicit MidiDevices (Engine& engine, Lister lister = {}, Opener opener = {});
    ~MidiDevices() override;

    // Opens inputs that appeared and forgets ones that went. Returns the names of new ones. Message thread.
    juce::StringArray poll();
    juce::StringArray names() const;

    struct Incoming
    {
        juce::MidiMessage message;
        juce::String device;
    };
    // Messages since the last call, oldest first. Message thread.
    std::vector<Incoming> drain();

    // The same path a device takes (tests and the self-test use it).
    void inject (const juce::MidiMessage& message, const juce::String& device = "Test keyboard");

private:
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;

    Engine& engine;
    Lister lister;
    Opener opener;
    struct Open
    {
        juce::String name;
        std::unique_ptr<juce::MidiInput> input;
    };
    std::map<juce::String, Open> open;   // by identifier
    juce::CriticalSection incomingLock;
    std::vector<Incoming> incoming;
};
} // namespace take
