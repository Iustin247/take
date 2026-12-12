#pragma once

#include "core/MusicalTime.h"
#include "core/UndoCoalescer.h"

namespace take
{
// The open song: a juce::ValueTree with its juce::UndoManager. Owned and edited on the message
// thread only. Every edit goes through undo() so it can be taken back.
class Project
{
public:
    // A new, empty project.
    Project();

    // Takes over a tree that was loaded from disk (and normalised by ProjectIO).
    explicit Project (juce::ValueTree loadedRoot);

    Project (const Project&) = delete;
    Project& operator= (const Project&) = delete;

    juce::ValueTree& state() noexcept { return root; }
    const juce::ValueTree& state() const noexcept { return root; }

    juce::UndoManager& undo() noexcept { return undoManager; }
    juce::UndoManager* um() noexcept { return &undoManager; }

    TempoMap tempo() const { return TempoMap::fromProject (root); }

    // A new id, unique in this project (snapshots included), e.g. "c42" for a region.
    juce::String newId (juce::juce_wchar prefix);

    // See UndoCoalescer.
    void beginGesture (const juce::String& name = {}) { coalescer.beginGesture (name); }
    void beginControlEdit (const juce::String& controlKey, const juce::String& name = {}) { coalescer.beginControlEdit (controlKey, name); }

    // The .take file; empty until the project is first saved.
    const juce::File& file() const noexcept { return projectFile; }
    void setFile (const juce::File& f) { projectFile = f; }

    // The folder holding this project's audio right now. For a saved project it is the
    // "<name> Audio" folder beside the file.
    const juce::File& audioFolder() const noexcept { return audioDir; }
    void setAudioFolder (const juce::File& f) { audioDir = f; }

    // For tests: replaces the clock used to join rapid edits.
    void setUndoClockForTesting (UndoCoalescer::Clock clock);

private:
    void scanIds (const juce::ValueTree& node);

    juce::ValueTree root;
    juce::UndoManager undoManager { 2000000, 200 };
    UndoCoalescer coalescer { undoManager };
    std::int64_t nextIdNumber = 1;
    juce::File projectFile;
    juce::File audioDir;
};
} // namespace take
