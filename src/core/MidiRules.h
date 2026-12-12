#pragma once

#include "core/MusicalTime.h"

#include <juce_data_structures/juce_data_structures.h>
#include <deque>
#include <vector>

// MIDI keyboards (spec section 8): where the keys play, MIDI learn, and capture. No devices here.
namespace take
{
namespace routing
{
    // Where the keys play, in this order: the Sound designer's draft while it is open; the open Sampler's track
    // (the Inspector showing a track with a sampler); the armed track; the selected track; the selected region's
    // track. Returns "designer", a track id, or empty. Only instrument and drum machine tracks take notes.
    juce::String choose (const juce::ValueTree& project, bool designerOpen, bool inspectorShown,
                         const juce::String& selectedTrack, const juce::String& selectedRegion);
} // namespace routing

class MidiLearn
{
public:
    struct Binding
    {
        int channel = 0;          // 1..16
        int cc = 0;
        juce::String target;      // "smart:3" (Smart Controls bind by position) or a control's key ("t3.gainDb")
    };

    // CC 1 (mod wheel), 64 (sustain) and 120 and above (channel modes) are never learned.
    static bool learnable (int cc) noexcept { return cc >= 0 && cc < 120 && cc != 1 && cc != 64; }

    void start (const juce::String& target) { pending = target; }
    void cancel() { pending.clear(); }
    bool isLearning() const noexcept { return pending.isNotEmpty(); }
    const juce::String& learningTarget() const noexcept { return pending; }

    // A controller arrived. While learning, binds it (if learnable) and returns the binding. Otherwise calls
    // apply (target, 0..1) for every binding of that controller. Returns true if it bound something.
    bool controller (int channel, int cc, int value, const std::function<void (const juce::String&, float)>& apply);

    const std::vector<Binding>& bindings() const noexcept { return list; }
    void forget (const juce::String& target);

    juce::String toJson() const;
    void fromJson (const juce::String& json);   // drops anything that is not learnable or well-formed

private:
    std::vector<Binding> list;
    juce::String pending;
};

// The last two minutes played on a keyboard without recording, kept so they can become a region.
class MidiCapture
{
public:
    static constexpr double keepSeconds = 120.0;

    struct Event
    {
        double seconds = 0.0;     // wall clock
        int pitch = 60;
        int velocity = 0;         // 0: note-off
    };

    void add (double nowSeconds, int pitch, int velocity);
    void clear() { events.clear(); }
    bool isEmpty() const noexcept { return events.empty(); }

    struct Note
    {
        int pitch;
        Tick t, d;
        int velocity;
    };
    // The kept notes as they were played, the first at tick 0. Notes still held end at `nowSeconds`.
    std::vector<Note> notes (double nowSeconds, const TempoMap& tempo) const;

private:
    void prune (double nowSeconds);
    std::deque<Event> events;
};
} // namespace take
