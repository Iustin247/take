#pragma once

#include "assets/AssetPool.h"
#include "core/EditList.h"

// Workflows (spec section 6): each proposes a table of region edits that is previewed before anything
// changes. Rows can be left out; "Hear proposed" plays a changed copy; applying is one undo step and
// rechecks locks and stale values.
namespace take
{
class Project;

namespace workflows
{
    struct Workflow
    {
        juce::String id;
        juce::String name;
        juce::String description;
    };

    // "shortFades", "nameBySection", "trimLoud", "quantizeMidi"
    const std::vector<Workflow>& all();

    struct Row
    {
        juce::String regionId;
        juce::String regionName;
        juce::String change;            // what will happen, in plain words
        std::vector<RegionEdit> edits;
        bool quantize = false;          // also quantize the notes from their performance (1/16, 100%)
        bool included = true;
    };

    std::vector<Row> propose (const juce::String& workflowId, const Project& project, const AssetPool& assets);

    struct Applied
    {
        int applied = 0;     // rows that changed
        int skipped = 0;     // rows refused (locked or changed since the preview)
        juce::String message;
    };

    // Applies the included rows as one undo step.
    Applied apply (Project& project, const juce::String& undoName, const std::vector<Row>& rows);

    // A copy of the song with the included rows applied, for "Hear proposed". The song itself is untouched.
    juce::ValueTree previewTree (const Project& project, const std::vector<Row>& rows);
} // namespace workflows
} // namespace take
