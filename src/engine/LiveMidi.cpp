#include "engine/LiveMidi.h"

namespace take
{
bool LiveMidiQueue::push (const juce::MidiMessage& m) noexcept
{
    if (! (m.isNoteOnOrOff() || m.isController() || m.isPitchWheel()) || m.getRawDataSize() > 3)
        return false;
    const juce::SpinLock::ScopedLockType lock (producers);
    const auto scope = fifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 < 1)
        return false;
    auto& e = events[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
    e.size = m.getRawDataSize();
    for (int i = 0; i < e.size; ++i)
        e.data[i] = m.getRawData()[i];
    return true;
}

int LiveMidiQueue::pop (LiveEvent* out, int max) noexcept
{
    const auto scope = fifo.read (juce::jmin (max, fifo.getNumReady()));
    int n = 0;
    for (int i = 0; i < scope.blockSize1; ++i)
        out[n++] = events[(size_t) (scope.startIndex1 + i)];
    for (int i = 0; i < scope.blockSize2; ++i)
        out[n++] = events[(size_t) (scope.startIndex2 + i)];
    return n;
}
} // namespace take
