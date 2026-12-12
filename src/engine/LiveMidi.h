#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>

// Live MIDI from keyboards (spec section 8). MIDI threads (one per device) push; the audio thread pops
// everything at the start of each block into a buffer it clears every block. Producers share a spin lock;
// the audio thread never takes it.
namespace take
{
struct LiveEvent
{
    std::uint8_t data[3] {};
    int size = 0;
};

class LiveMidiQueue
{
public:
    static constexpr int capacity = 2048;

    // Any thread. Only notes, controllers and pitch bend are kept. Returns false if the queue is full.
    bool push (const juce::MidiMessage& message) noexcept;

    // Audio thread: moves up to `max` events into `out`, oldest first. Returns how many.
    int pop (LiveEvent* out, int max) noexcept;

private:
    juce::AbstractFifo fifo { capacity };
    std::array<LiveEvent, capacity> events {};
    juce::SpinLock producers;
};
} // namespace take
