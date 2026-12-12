#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <vector>

namespace take
{
class Project;

// One planned change to a region (spec section 3): which region, which property, the value it was
// planned against, and the new value. Workflows and generators build these, show them in a
// preview, and apply them only when the user says so.
struct RegionEdit
{
    juce::String regionId;
    juce::Identifier property;
    juce::var expected;
    juce::var value;
};

enum class EditStatus
{
    Applied,
    Locked,    // the region or its track is locked
    Stale,     // the property no longer holds the expected value
    Missing    // no region with that id
};

struct EditReport
{
    std::vector<EditStatus> status;   // one per edit, in order
    int applied = 0;
    int locked = 0;
    int stale = 0;
    int missing = 0;
};

// Applies the edits as one undo step. Each edit is checked again first, so an edit is refused if
// its region (or the region's track) is locked, or if the property has changed since the edit was
// planned. Changing `locked` itself is always allowed.
EditReport applyEdits (Project& project, const std::vector<RegionEdit>& edits, const juce::String& undoName = {});
} // namespace take
