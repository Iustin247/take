#pragma once

#include "core/Ids.h"
#include "core/MusicalTime.h"

#include <cstdint>
#include <functional>

namespace take
{
class Project;

enum class TrackKind
{
    Audio,
    Midi,
    Drums,   // drum machine: pads played by step patterns
    Group
};

enum class Family
{
    Drums,
    Bass,
    Keys,
    Guitar,
    Vocals,
    DrumMachine,
    Group
};

juce::String toString (TrackKind kind);
TrackKind trackKindFromString (const juce::String& text);   // unknown text -> Audio
juce::String toString (Family family);
Family familyFromString (const juce::String& text);         // unknown text -> Keys

// Family colours (spec section 3) as 0xRRGGBB. Dark ink must stay readable on all of them.
std::uint32_t familyColour (Family family) noexcept;
juce::String colourToHex (std::uint32_t rgb);                // "D7957A"
std::uint32_t colourFromHex (const juce::String& hex, std::uint32_t fallback) noexcept;

namespace doc
{
    // ---- Reading -----------------------------------------------------------------------------------
    inline Tick getTick (const juce::ValueTree& node, const juce::Identifier& property, Tick fallback = 0)
    {
        const auto& v = node.getProperty (property);
        return v.isVoid() ? fallback : (Tick) (juce::int64) v;
    }

    // The PROJECT's container of the given type (SECTIONS, TRACKS, ASSETS, ...).
    juce::ValueTree container (const juce::ValueTree& project, const juce::Identifier& type);

    // Finds a node by id anywhere in the project except inside SNAPSHOTS (which hold old copies).
    juce::ValueTree findById (const juce::ValueTree& project, const juce::String& id);

    // The TRACK / CLIP that contains a node (the node itself if it is one).
    juce::ValueTree trackOf (const juce::ValueTree& node);
    juce::ValueTree clipOf (const juce::ValueTree& node);

    TrackKind kindOf (const juce::ValueTree& track);
    Family familyOf (const juce::ValueTree& track);

    // A region is locked when it is locked itself or its track is.
    bool isRegionLocked (const juce::ValueTree& clip);

    // The TAKE a region plays: the one named by activeTake, else the first.
    juce::ValueTree activeTake (const juce::ValueTree& clip);

    // Calls fn for every node of the given type, skipping SNAPSHOTS.
    void forEach (const juce::ValueTree& project, const juce::Identifier& type,
                  const std::function<void (const juce::ValueTree&)>& fn);

    // ---- Whole trees (no undo) ----------------------------------------------------------------------
    juce::ValueTree makeEmptyProject (const juce::String& title = "Untitled");

    // Adds containers and project properties that are missing (for files from older versions).
    // Returns the number of things added.
    int normalise (juce::ValueTree& project);

    // ---- Edits (recorded for undo; the caller begins the gesture) ------------------------------------
    juce::ValueTree addTrack (Project& project, TrackKind kind, Family family, const juce::String& name, int index = -1);
    juce::ValueTree addSection (Project& project, const juce::String& name, Tick start, Tick end);
    juce::ValueTree addClip (Project& project, juce::ValueTree track, Tick start, Tick length, const juce::String& name = {});
    juce::ValueTree addTake (Project& project, juce::ValueTree clip, const juce::String& label,
                             const juce::String& source, bool makeActive = true);
    // Notes keep their performed onset in `ot`; a new note's performed onset is where it is drawn.
    juce::ValueTree addNote (Project& project, juce::ValueTree take, int pitch, Tick t, Tick d, int velocity);
    juce::ValueTree addAsset (Project& project, const juce::String& fileName, int channels, double sampleRate,
                              std::int64_t lengthInSamples);
} // namespace doc
} // namespace take
