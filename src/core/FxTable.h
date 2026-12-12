#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <vector>

// TAKE's own plugins (spec section 9): twelve effects, up to three parameters each, from this one table,
// which drives the engine and the UI. A rack is one plugin made of up to four effects with up to three
// macro knobs; racks are laid out flat into engine slots.
//
//   TRACK > INSERTS > INSERT {id fx fxOn p0 p1 p2}                 (values in real units)
//   INSERT {fx="rack" name why p0 p1 p2} > DEVICE {fx fxOn p0 p1 p2}, MACRO {name} > MOVE {device param from to}
//   (a rack's p0..p2 are its macros, 0..100)
namespace take
{
enum class Fx
{
    Drive, Filter, Lofi,              // Colour
    Gate, Limiter, Compressor,        // Dynamics
    Chorus, Tremolo, Phaser,          // Movement
    Width, Reverb, Echo,              // Space
    count
};

struct FxParam
{
    const char* name;
    float minValue, maxValue, defaultValue;
    bool logarithmic;
    bool choice;          // whole steps (filter mode, bits)
    const char* unit;     // "dB", "Hz", "s", "%", ""
};

struct FxInfo
{
    Fx fx;
    const char* key;      // "drive"
    const char* name;     // "Drive"
    const char* group;    // "Colour"
    int numParams;
    std::array<FxParam, 3> params;
};

inline constexpr int kMaxInserts = 6;
inline constexpr int kMaxRackDevices = 4;
inline constexpr int kMaxMacros = 3;
inline constexpr int kMaxFxSlots = kMaxInserts * kMaxRackDevices;

const FxInfo& fxInfo (Fx fx);
const FxInfo* fxInfoForKey (const juce::String& key);   // nullptr if unknown
juce::StringArray fxGroups();                            // Colour, Dynamics, Movement, Space

float clampFxParam (Fx fx, int param, float value) noexcept;
// 0..1 position of a value along the knob (geometric for logarithmic parameters), and back.
float fxToNormal (const FxParam& p, float value) noexcept;
float fxFromNormal (const FxParam& p, float normal) noexcept;
juce::String formatFxValue (const FxParam& p, float value);

// A macro move: amount 0..100 takes the parameter from `from` to `to` (geometrically for logarithmic ones).
float macroValue (const FxParam& p, float from, float to, float amount) noexcept;

// ---- Engine slots ----------------------------------------------------------------------------------------
struct FxSlot
{
    Fx fx = Fx::Drive;
    bool on = true;
    std::array<float, 3> p {};
    int insert = 0;      // which INSERT it came from
};

struct MacroMove
{
    int slot = 0, param = 0;
    float from = 0.0f, to = 0.0f;
};

struct FxLayout
{
    std::vector<FxSlot> slots;                                   // in signal order, at most kMaxFxSlots
    // For each insert: the macro moves of a rack (empty for a plain effect).
    std::vector<std::array<std::vector<MacroMove>, kMaxMacros>> macros;
    std::vector<bool> isRack;                                    // per insert
    std::vector<juce::String> insertIds;

    // "drive,filter|reverb": changes only when the engine needs new effect units.
    juce::String structureKey() const;
};

// Lays a track's inserts out flat (racks expanded, their macros applied). Never trusts the document:
// unknown effects are dropped, values clamped, counts capped.
FxLayout layoutOf (const juce::ValueTree& track);

// ---- Editing (recorded for undo; the caller begins the gesture) -------------------------------------------
class Project;
namespace plugins
{
    juce::ValueTree add (Project& project, juce::ValueTree track, Fx fx);                       // invalid if 6 already
    juce::ValueTree addRack (Project& project, juce::ValueTree track, const juce::ValueTree& rackTemplate);
    void change (Project& project, juce::ValueTree insert, Fx fx);                              // new effect, defaults
    void move (Project& project, juce::ValueTree insert, int delta);
    void remove (Project& project, juce::ValueTree insert);
    void setBypass (Project& project, juce::ValueTree insert, bool bypassed);

    juce::String nameOf (const juce::ValueTree& insert);   // "Drive", or the rack's name
    // The parameter or macro n of an insert: its name, range and current value.
    int numControls (const juce::ValueTree& insert);
    FxParam controlInfo (const juce::ValueTree& insert, int n);      // a rack's macros: 0..100
    juce::String controlName (const juce::ValueTree& insert, int n); // "Drive", or the macro's name
    const juce::Identifier& controlId (int n);                       // p0, p1, p2

    // Racks: factory ones, and "My plugins" (JSON in ~/.take/plugins).
    std::vector<juce::ValueTree> factoryRacks();
    std::vector<juce::ValueTree> userRacks();
    juce::Result saveUserRack (const juce::ValueTree& rackInsert, const juce::String& name);
    juce::ValueTree rackFromJson (const juce::String& json);   // clamped; invalid if unusable
    juce::String rackToJson (const juce::ValueTree& rack);
} // namespace plugins
} // namespace take
