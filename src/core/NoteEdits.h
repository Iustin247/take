#pragma once

#include "core/MusicalTime.h"

#include <juce_data_structures/juce_data_structures.h>

// Editing notes (piano roll) and the MIDI region operations of the region menu (spec section 6).
// Everything records undo; the caller begins the gesture. Locked regions are left alone.
namespace take
{
class Project;

namespace notes
{
    inline constexpr Tick minNoteLength = 10;

    // Moving a note by hand also moves its performed onset: the new place is what was meant.
    void moveNotes (Project& project, const juce::Array<juce::ValueTree>& notes, Tick deltaTicks, int deltaPitch);
    void resizeNotes (Project& project, const juce::Array<juce::ValueTree>& notes, Tick deltaLength);
    void setVelocity (Project& project, const juce::Array<juce::ValueTree>& notes, int velocity);
    void deleteNotes (Project& project, const juce::Array<juce::ValueTree>& notes);

    // Region operations. Each returns how many regions changed.
    int scaleVelocity (Project& project, const juce::StringArray& regionIds, double factor);
    int changeSpeed (Project& project, const juce::StringArray& regionIds, double factor);   // 2 = double speed
    int humanize (Project& project, const juce::StringArray& regionIds, Tick maxTiming, int maxVelocity, std::uint64_t seed);
    int legato (Project& project, const juce::StringArray& regionIds);
    int reverse (Project& project, const juce::StringArray& regionIds);
} // namespace notes
} // namespace take
