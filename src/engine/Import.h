#pragma once

#include "assets/AssetPool.h"
#include "core/Doc.h"

// Import (spec section 7): each file becomes a new track that takes its name and family from the file
// name. Audio is copied into the project's audio folder; its tempo is detected and reported. Standard
// MIDI files become instrument tracks (channel 10 becomes a drum machine track).
namespace take
{
class Project;

namespace importing
{
    // "kick_loop-01.wav" -> "Kick loop 01"
    juce::String trackNameFor (const juce::File& file);
    Family familyFor (const juce::String& name);

    bool isAudioFile (const juce::File& file);
    bool isMidiFile (const juce::File& file);
    juce::String wildcard();   // for the file chooser

    struct Result
    {
        juce::StringArray tracks;     // new track ids
        juce::StringArray regions;
        juce::String message;
    };

    // Recorded for undo; the caller begins the gesture. New regions start at `at`.
    Result importFiles (Project& project, AssetPool& assets, const juce::Array<juce::File>& files, Tick at);
} // namespace importing
} // namespace take
