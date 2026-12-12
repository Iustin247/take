#pragma once

#include "core/MusicalTime.h"

#include <juce_data_structures/juce_data_structures.h>

// Editing regions in the arrangement (spec section 6). Every function records undo through the
// project's UndoManager; the caller begins the gesture. Locked regions (or regions on locked tracks)
// are never changed. Functions return how many regions they changed, or the ids they made.
namespace take
{
class Project;

namespace edits
{
    inline constexpr Tick minRegionLength = 10;

    // Moves regions by delta ticks (never before the song start). With a target track, they also move
    // there, but only between tracks of the same kind.
    int moveRegions (Project& project, const juce::StringArray& regionIds, Tick delta, const juce::String& targetTrackId = {});

    // Moves the end (positive delta makes the region longer).
    int trimEnd (Project& project, const juce::StringArray& regionIds, Tick delta);

    // Moves the start, keeping the content where it is in the song (positive delta makes the region shorter).
    int trimStart (Project& project, const juce::StringArray& regionIds, Tick delta);

    // Splits every region that spans `at`. Returns the ids of the new right-hand parts.
    juce::StringArray splitRegions (Project& project, const juce::StringArray& regionIds, Tick at);

    // Copies the regions to just after the end of the selection, keeping their spacing. Returns the copies.
    juce::StringArray duplicateRegions (Project& project, const juce::StringArray& regionIds);

    // Copies one region `times` times back to back after itself. Returns the copies.
    juce::StringArray repeatRegion (Project& project, const juce::String& regionId, int times);

    int deleteRegions (Project& project, const juce::StringArray& regionIds);

    // mute, locked, name... (changing `locked` itself is always allowed).
    int setRegionProperty (Project& project, const juce::StringArray& regionIds, const juce::Identifier& property, const juce::var& value);

    // Audio regions: lengthen or shorten a fade in seconds (never below 0 or past the region).
    int adjustFade (Project& project, const juce::StringArray& regionIds, bool fadeIn, double deltaSeconds);

    // Region gain in dB, -60..+24.
    int adjustGain (Project& project, const juce::StringArray& regionIds, double deltaDb);

    // MIDI and drum regions: transpose in semitones, -48..+48.
    int transpose (Project& project, const juce::StringArray& regionIds, int semitones);

    // MIDI and drum regions: quantize the notes from their performed onsets, and remember the setting.
    int quantize (Project& project, const juce::StringArray& regionIds, Tick grid, double strength);

    // A new MIDI region with an empty take.
    juce::ValueTree addEmptyRegion (Project& project, juce::ValueTree track, Tick start, Tick length);

    // A deep copy of a region with fresh ids for the region, its takes and notes (references to take
    // ids inside the copy are updated). Not added to the document.
    juce::ValueTree copyWithNewIds (Project& project, const juce::ValueTree& region);

    // Regions whose ids are given, in document order, skipping unknown ids.
    juce::Array<juce::ValueTree> findRegions (const juce::ValueTree& projectRoot, const juce::StringArray& regionIds);
} // namespace edits
} // namespace take
