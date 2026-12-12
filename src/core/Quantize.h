#pragma once

#include "core/MusicalTime.h"

namespace take
{
class Project;

// original + strength * (nearest grid - original), always computed from the performed onset so
// quantizing again never tightens further (spec sections 3, 6 and 14). Strength is 0..1.
Tick quantizeOnset (Tick performed, Tick grid, double strength, Tick gridOrigin = 0) noexcept;

// Quantizes every NOTE of a TAKE from its performed onset (NOTE.ot), writing NOTE.t.
// contentStart is the song position of the take's tick 0 (region start - region offset), so the
// grid lines up with the song's bars. Recorded for undo; the caller begins the gesture.
// Returns the number of notes that moved.
int quantizeTakeNotes (Project& project, juce::ValueTree take, Tick contentStart, Tick grid, double strength);
} // namespace take
