#pragma once

#include <juce_data_structures/juce_data_structures.h>

// The one place that knows the document's node types and property names (spec section 3).
// Everything else refers to them through take::ids.
namespace take::ids
{
#define TAKE_ID(name) inline const juce::Identifier name { #name };

// ---- Node types ------------------------------------------------------------------------------------
TAKE_ID (PROJECT)
TAKE_ID (SECTIONS)
TAKE_ID (SECTION)
TAKE_ID (TRACKS)
TAKE_ID (TRACK)
TAKE_ID (ROWS)          // drum machine pads
TAKE_ID (ROW)
TAKE_ID (CLIPS)         // regions in the arrangement
TAKE_ID (CLIP)          // a region (also a live grid loop when inside CELLS)
TAKE_ID (TAKE)
TAKE_ID (NOTE)
TAKE_ID (COMP)
TAKE_ID (SEG)
TAKE_ID (CELLS)         // live grid loops
TAKE_ID (AUTOMATION)
TAKE_ID (LANE)
TAKE_ID (POINT)
TAKE_ID (INSERTS)       // plugins
TAKE_ID (INSERT)
TAKE_ID (DEVICE)        // an effect inside a rack
TAKE_ID (MACRO)
TAKE_ID (MOVE)
TAKE_ID (SAMPLER)
TAKE_ID (ASSETS)
TAKE_ID (ASSET)
TAKE_ID (PATCHES)       // the exact sound versions this project uses
TAKE_ID (PATCH)
TAKE_ID (PATTERNS)
TAKE_ID (PATTERN)
TAKE_ID (SNAPSHOTS)
TAKE_ID (SNAPSHOT)
TAKE_ID (COMMENTS)
TAKE_ID (COMMENT)
TAKE_ID (RECIPE)        // inside an ASSET: how the app renders demo material

// ---- Shared ----------------------------------------------------------------------------------------
TAKE_ID (id)
TAKE_ID (name)
TAKE_ID (start)
TAKE_ID (end)
TAKE_ID (length)
TAKE_ID (locked)
TAKE_ID (mute)
TAKE_ID (gainDb)
TAKE_ID (patch)

// ---- PROJECT ---------------------------------------------------------------------------------------
TAKE_ID (title)
TAKE_ID (bpm)
TAKE_ID (tsNum)
TAKE_ID (tsDen)
TAKE_ID (keyTonic)       // pitch class 0..11 (0 = C)
TAKE_ID (keyMinor)
TAKE_ID (lengthBars)
TAKE_ID (loopOn)
TAKE_ID (loopStart)      // ticks
TAKE_ID (loopEnd)        // ticks
TAKE_ID (playhead)       // ticks
TAKE_ID (countIn)        // bars of count-in before recording (0 = off)
TAKE_ID (punchOn)
TAKE_ID (punchIn)        // ticks
TAKE_ID (punchOut)       // ticks
TAKE_ID (reverbReturnDb)
TAKE_ID (echoReturnDb)
TAKE_ID (mainGainDb)     // the Main fader (not in the spec's list; added for the mixer)
TAKE_ID (scaleRoot)      // pitch class used by scale shading and snap
TAKE_ID (scaleType)      // "off", "major", "minor", ...

// ---- TRACK -----------------------------------------------------------------------------------------
TAKE_ID (family)         // see Family in Doc.h
TAKE_ID (colour)         // "RRGGBB"
TAKE_ID (kind)           // "audio" | "midi" | "drums" | "group"
TAKE_ID (group)          // id of the group track this track belongs to, or empty
TAKE_ID (collapsed)
TAKE_ID (input)
TAKE_ID (monitor)
TAKE_ID (arm)
TAKE_ID (pan)            // -1..1
TAKE_ID (solo)
TAKE_ID (height)         // pixels
TAKE_ID (showAuto)
TAKE_ID (autoParam)
TAKE_ID (eqLow)          // dB
TAKE_ID (eqMid)
TAKE_ID (eqHigh)
TAKE_ID (compOn)
TAKE_ID (compThresh)     // dB
TAKE_ID (delayMix)       // 0..1
TAKE_ID (delayFb)        // 0..1
TAKE_ID (reverbSend)     // 0..1
TAKE_ID (echoSend)       // 0..1

// ---- ROW (drum pad) --------------------------------------------------------------------------------
TAKE_ID (pitch)

// ---- CLIP (region) ---------------------------------------------------------------------------------
TAKE_ID (offset)         // ticks into the content where the region starts
TAKE_ID (activeTake)     // id of the TAKE that plays
TAKE_ID (fadeIn)         // seconds (fades belong to the recording)
TAKE_ID (fadeOut)        // seconds
TAKE_ID (fadeInCurve)    // "linear" | "sine" | "scurve"
TAKE_ID (fadeOutCurve)
TAKE_ID (transpose)      // semitones
TAKE_ID (velScale)       // 0..2
TAKE_ID (qGrid)          // ticks, 0 = off
TAKE_ID (qStrength)      // 0..1
TAKE_ID (pattern)        // id of a PATTERN (step regions)
TAKE_ID (scene)          // live grid scene index (CELLS only)

// ---- TAKE ------------------------------------------------------------------------------------------
TAKE_ID (label)
TAKE_ID (source)         // "recorded", "imported", "processed", "generated", "drawn", "demo"
TAKE_ID (asset)          // id of an ASSET (audio takes)
TAKE_ID (assetOffset)    // seconds into the asset where this take begins

// ---- NOTE ------------------------------------------------------------------------------------------
TAKE_ID (p)              // MIDI pitch
TAKE_ID (t)              // onset, ticks from the take's start (also POINT time)
TAKE_ID (d)              // duration, ticks
TAKE_ID (v)              // velocity 1..127 (also POINT value)
TAKE_ID (ot)             // performed onset, ticks; quantize always starts from here

// ---- SEG (comp segment) ----------------------------------------------------------------------------
TAKE_ID (take)           // id of the TAKE used for this part

// ---- LANE ------------------------------------------------------------------------------------------
TAKE_ID (param)

// ---- INSERT / DEVICE / MACRO / MOVE ----------------------------------------------------------------
TAKE_ID (fx)
TAKE_ID (fxOn)
TAKE_ID (p0)
TAKE_ID (p1)
TAKE_ID (p2)
TAKE_ID (why)
TAKE_ID (device)
TAKE_ID (from)
TAKE_ID (to)

// ---- SAMPLER ---------------------------------------------------------------------------------------
TAKE_ID (smode)          // "classic" | "slice"
TAKE_ID (rootKey)
TAKE_ID (firstKey)
TAKE_ID (sampleFrom)
TAKE_ID (sampleTo)
TAKE_ID (slices)
TAKE_ID (attackMs)
TAKE_ID (releaseMs)
TAKE_ID (oneShot)

// ---- ASSET -----------------------------------------------------------------------------------------
TAKE_ID (file)           // file name inside the project's "<name> Audio" folder
TAKE_ID (channels)
TAKE_ID (sampleRate)
TAKE_ID (samples)        // length in samples
TAKE_ID (demo)           // true for demo material rendered by the app

// ---- RECIPE (demo recordings) ----------------------------------------------------------------------
// RECIPE {kind ("kit" | "pluck" | "voice") seed peakDb lengthBars} > NOTE {p t d v}
TAKE_ID (seed)
TAKE_ID (peakDb)

// ---- PATTERN ---------------------------------------------------------------------------------------
TAKE_ID (s0)
TAKE_ID (s1)
TAKE_ID (s2)
TAKE_ID (swing)
TAKE_ID (chance)
TAKE_ID (ratchets)

// ---- SNAPSHOT / COMMENT ----------------------------------------------------------------------------
TAKE_ID (time)           // wall-clock milliseconds since 1970
TAKE_ID (text)

#undef TAKE_ID
} // namespace take::ids
