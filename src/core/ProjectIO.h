#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <memory>

namespace take
{
class Project;

// .take files are JSON, with the project's audio in a "<name> Audio" folder beside them
// (spec section 3).
//
//   { "format": "take", "version": 1,
//     "project": { "type": "PROJECT", "props": { ... }, "children": [ ... ] } }
//
// Writing is deterministic: the same tree always gives the same bytes.
namespace io
{
    inline constexpr int formatVersion = 1;

    // ---- JSON <-> ValueTree ---------------------------------------------------------------------------
    juce::String treeToJson (const juce::ValueTree& tree);                 // one node and its children
    juce::String projectToJson (const juce::ValueTree& project);           // the whole file
    juce::ValueTree projectFromJson (const juce::String& text, juce::String& error);

    // A double written so that reading it back gives exactly the same value ("0.1", "120.0").
    juce::String formatDouble (double value);

    // ---- Files ----------------------------------------------------------------------------------------
    // "<folder>/Song.take" -> "<folder>/Song Audio"
    juce::File audioFolderFor (const juce::File& projectFile);

    // Audio file names stored in a project must be plain names inside the audio folder.
    bool isSafeAssetFileName (const juce::String& name);

    // Writes the project (atomically, through a temporary file), makes its audio folder, and copies
    // the project's audio there when saving to a new place. On success the project's file and audio
    // folder point at the new location.
    juce::Result saveProject (Project& project, const juce::File& file);

    struct LoadResult
    {
        std::unique_ptr<Project> project;
        juce::String error;           // empty on success
        juce::StringArray warnings;   // e.g. audio files that are missing
    };

    LoadResult loadProject (const juce::File& file);
} // namespace io
} // namespace take
