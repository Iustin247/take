#pragma once

#include "core/MusicalTime.h"

#include <juce_data_structures/juce_data_structures.h>

// Named snapshots inside the project, and timeline comments (spec section 7).
namespace take
{
class Project;

namespace snapshots
{
    // Saves the whole song (everything but other snapshots) under a name. Recorded for undo.
    juce::ValueTree take (Project& project, const juce::String& name);

    // Restores a snapshot. The present state is saved first as "Before restoring <name>", so nothing
    // is lost. One undo step (the caller begins the gesture). Returns false for an unknown id.
    bool restore (Project& project, const juce::String& snapshotId);

    bool remove (Project& project, const juce::String& snapshotId);

    juce::String nextName (const juce::ValueTree& root);   // "Snapshot 3"
} // namespace snapshots

namespace comments
{
    juce::ValueTree add (Project& project, Tick t, const juce::String& text);
    bool edit (Project& project, const juce::String& commentId, const juce::String& text);
    bool remove (Project& project, const juce::String& commentId);
} // namespace comments
} // namespace take
