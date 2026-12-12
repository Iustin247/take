#pragma once

#include "core/Doc.h"
#include "core/Fades.h"
#include "core/FxTable.h"
#include "core/MusicalTime.h"
#include "core/Patch.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

// The RenderPlan (spec section 4): an immutable picture of what to play, built from the document on
// the message thread and handed to the audio thread through an atomic pointer. Times are samples at
// the plan's sample rate.
namespace take
{
class TrackProcessor;
struct AudioAsset;

inline constexpr int kMaxRows = 8;

// A sampler on an instrument track or a drum pad (spec section 5). Times are asset samples.
struct SamplerConfig
{
    static constexpr int maxSlices = 128;
    const AudioAsset* asset = nullptr;     // nullptr: no sampler, the synth plays
    bool slice = false;                    // Slice: one key per slice from firstKey; else Classic around rootKey
    bool oneShot = false;                  // plays to the end, whatever the note length
    int rootKey = 60, firstKey = 36;
    double from = 0.0, to = 0.0;
    int numSlices = 0;
    std::array<double, maxSlices> slices {};   // slice starts, ascending
    float attack = 0.002f, release = 0.05f;   // seconds
};

struct NoteEvent
{
    std::int64_t start = 0;
    std::int64_t end = 0;
    std::uint64_t uid = 0;     // the same note keeps the same uid across plans
    float pitch = 60.0f;
    float velocity = 1.0f;     // 0..1
    int row = 0;               // drum pad
};

struct AudioRegionPlan
{
    std::int64_t start = 0;            // song samples
    std::int64_t end = 0;
    const AudioAsset* asset = nullptr; // kept alive by RenderPlan::assets
    double sourceStart = 0.0;          // asset sample at the region's start
    double ratio = 1.0;                // asset samples per output sample
    float gain = 1.0f;
    double fadeIn = 0.0, fadeOut = 0.0;   // seconds
    FadeCurve fadeInCurve = FadeCurve::Linear, fadeOutCurve = FadeCurve::Linear;
    double lengthSeconds = 0.0;
};

// An automation lane (spec section 7), in song samples. Values are in the parameter's own units.
struct AutoLanePlan
{
    enum class Target { Volume, Pan, ReverbSend, EchoSend, FxParam, Macro };
    Target target = Target::Volume;
    int slot = 0, param = 0;      // FxParam
    int insert = 0, macro = 0;    // Macro (moves come from TrackPlan::macros)
    std::vector<std::pair<std::int64_t, float>> points;   // sorted by time

    float valueAt (std::int64_t sample) const noexcept;
};

// Which drum pad a note plays: a pad with that pitch, keys from 36 up, then General MIDI drums. -1: none.
inline int drumRowForPitch (const std::array<int, kMaxRows>& rowPitch, int numRows, int pitch) noexcept
{
    for (int r = 0; r < numRows; ++r)
        if (rowPitch[(size_t) r] == pitch)
            return r;
    if (pitch >= 36 && pitch < 36 + numRows)
        return pitch - 36;
    switch (pitch)
    {
        case 35: case 36: return 0;
        case 37: case 38: case 39: case 40: return numRows > 1 ? 1 : 0;
        case 42: case 44: case 46: return numRows > 2 ? 2 : numRows - 1;
        default: return -1;
    }
}

struct TrackPlan
{
    juce::String id;
    std::uint64_t idHash = 0;                     // for the audio thread to find the live MIDI target                              // message thread only
    std::shared_ptr<TrackProcessor> processor;    // the audio thread uses processor.get()
    TrackKind kind = TrackKind::Audio;
    int output = -1;                              // index of the group track this one feeds, -1 = main

    std::vector<NoteEvent> notes;                 // sorted by start
    std::vector<std::uint32_t> notesByUid;        // indexes into notes, sorted by uid
    std::int64_t longestNote = 0;

    std::vector<AudioRegionPlan> audio;           // sorted by start

    std::vector<AutoLanePlan> lanes;
    std::vector<std::array<std::vector<MacroMove>, kMaxMacros>> macros;   // per insert, from the plugin layout
    std::vector<Fx> slotFx;                       // the effect of each plugin slot

    // Live grid loops (spec section 6), each a small plan of its own starting at 0, in CELLS order.
    std::vector<TrackPlan> cells;
    std::vector<std::int64_t> cellLength;         // samples
    std::vector<int> cellScene;

    int numRows = 1;
    std::array<PatchParams, kMaxRows> params {};
    std::array<int, kMaxRows> rowPitch {};
    std::array<SamplerConfig, kMaxRows> samplers {};   // row 0 for an instrument track

    // The note event with this uid, or nullptr.
    const NoteEvent* findNote (std::uint64_t uid) const noexcept;
};

struct RenderPlan
{
    double sampleRate = 48000.0;
    TempoMap tempo;
    bool loopOn = false;
    std::int64_t loopStart = 0, loopEnd = 0;
    std::int64_t songEnd = 0;
    std::vector<TrackPlan> tracks;   // group tracks come after their members
    std::vector<std::shared_ptr<const AudioAsset>> assets;
};

// ---- Mute and solo (spec section 4) ---------------------------------------------------------------

struct MixFlags
{
    juce::String id;
    juce::String group;   // id of this track's group, or empty
    bool isGroup = false;
    bool mute = false;
    bool solo = false;
};

// Which tracks are heard. With any solo on, a track is heard if it is soloed, its group is soloed,
// or (for a group) one of its members is soloed. A muted track, or a track in a muted group, is
// never heard.
std::vector<bool> computeAudible (const std::vector<MixFlags>& tracks);
} // namespace take
