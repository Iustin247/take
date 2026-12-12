#pragma once

#include "core/MusicalTime.h"

#include <juce_data_structures/juce_data_structures.h>
#include <vector>

// Generating notes (spec section 10): planning a song, the built-in composer (labelled "not AI"), and applying
// a take, to a copy for listening or to the song when it is kept. Generation writes notes only; it never
// touches audio, locked tracks or locked regions.
namespace take
{
class Project;

namespace ai
{
    enum class Role { Keys, Pad, Bass, Drums, Lead };
    juce::String roleName (Role role);                    // "keys"
    juce::String roleTitle (Role role);                   // "Keys"

    enum class WriteMode
    {
        NewVersion,     // every target part, replacing what is there in the range
        MissingOnly,    // only parts that are missing or empty in the range
        Part            // one part type, on a new track beside the selected track (an audio track, say)
    };

    struct Where
    {
        enum class Kind { Song, Section, Bars, Cycle } kind = Kind::Song;
        juce::String section;        // Kind::Section: its id
        int firstBar = 0, numBars = 0;   // Kind::Bars, 0-based
    };

    struct Section
    {
        juce::String name, base;     // "Chorus 2", "Chorus"
        int firstBar = 0, numBars = 0;
    };

    struct Chord
    {
        int root = 0;                // pitch class
        bool minor = false;
    };

    struct Part
    {
        Role role = Role::Keys;
        juce::String trackId;        // empty: a new track is made when the take is kept
        juce::String trackName;
    };

    // Music already in the song, for an engine that listens to it (beats from the plan's first bar).
    struct ContextNote
    {
        Role role = Role::Keys;
        int pitch = 60;
        double startBeats = 0.0, lengthBeats = 0.25;
    };

    struct Plan
    {
        double bpm = 120.0;
        int beatsPerBar = 4;
        int keyRoot = 0;
        bool minor = false;
        int firstBar = 0, numBars = 0;           // what gets written
        std::vector<Section> sections;           // the whole song's sections (an empty song gets a form)
        std::vector<Chord> chords;               // one per bar of the song
        bool chordsFromSong = false;             // detected from existing MIDI, else a progression in the key
        std::vector<Part> parts;                 // in writing order: keys, pad, bass, drums, lead
        WriteMode mode = WriteMode::NewVersion;
        juce::String besideTrack;                // WriteMode::Part
        juce::String prompt;
        bool emptySong = false;
        std::vector<ContextNote> context;        // up to 8 bars before the range, and inside it

        int totalBars() const;
        const Section* sectionAt (int bar) const;
        juce::String describe() const;           // "Writes keys, bass and drums over the whole song (40 bars)."
    };

    // Targets are the unlocked instrument and drum tracks plus missing roles (keys, bass, drums, lead), unless an
    // audio track already has that role. An empty song gets Intro 4, Verse 8, Chorus 8, Verse 8, Chorus 8, Outro 4.
    Plan makePlan (const juce::ValueTree& project, const Where& where, WriteMode mode, Role partRole = Role::Bass,
                   const juce::String& besideTrack = {}, const juce::String& prompt = {});

    // One chord per bar from existing MIDI; with too little to go on, a progression in the key.
    std::vector<Chord> detectChords (const juce::ValueTree& project, int numBars, int keyRoot, bool minor, bool& fromSong);

    struct Note
    {
        int pitch = 60;
        Tick t = 0, d = kTicksPerSixteenth;    // song ticks
        int velocity = 100;
    };

    struct GeneratedPart
    {
        Role role = Role::Keys;
        juce::String trackId, trackName;
        std::vector<Note> notes;
    };

    struct Take
    {
        std::vector<GeneratedPart> parts;
        juce::String engine;                     // "Built in (not AI)", "Music model", "Gemini"
        int number = 1;
    };

    // The built-in composer: rules, not AI. The same plan and seed always give the same take.
    // Sections with the same base name share a block of up to 4 bars; intro and outro leave out drums and lead.
    Take compose (const Plan& plan, std::uint32_t seed);

    // Writes a take into the song (recorded for undo; the caller begins the gesture). Makes the new tracks it
    // needs. Returns the ids of the regions it wrote.
    juce::StringArray apply (Project& project, const Take& take, const Plan& plan);

    // A changed copy of the song with the take in it, for listening. The song itself does not change.
    juce::ValueTree preview (const Project& project, const Take& take, const Plan& plan);

    // "Keep this take": one undo step that first saves a snapshot of before.
    juce::StringArray keep (Project& project, const Take& take, const Plan& plan);
} // namespace ai
} // namespace take
