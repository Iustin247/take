#include "core/FxTable.h"
#include "core/Doc.h"
#include "core/Paths.h"
#include "core/Project.h"

#include <cmath>

namespace take
{
namespace
{
    using P = FxParam;
    const std::array<FxInfo, (size_t) Fx::count> table = { {
        { Fx::Drive, "drive", "Drive", "Colour", 3, { P { "Drive", 0.0f, 36.0f, 12.0f, false, false, "dB" }, P { "Tone", 0.0f, 1.0f, 0.5f, false, false, "%" }, P { "Mix", 0.0f, 1.0f, 1.0f, false, false, "%" } } },
        { Fx::Filter, "filter", "Filter", "Colour", 3, { P { "Type", 0.0f, 1.0f, 0.0f, false, true, "" }, P { "Cutoff", 20.0f, 20000.0f, 2000.0f, true, false, "Hz" }, P { "Resonance", 0.0f, 1.0f, 0.2f, false, false, "%" } } },
        { Fx::Lofi, "lofi", "Lo-fi", "Colour", 3, { P { "Bits", 2.0f, 16.0f, 8.0f, false, true, "" }, P { "Sample rate", 1000.0f, 48000.0f, 11025.0f, true, false, "Hz" }, P { "Mix", 0.0f, 1.0f, 1.0f, false, false, "%" } } },
        { Fx::Gate, "gate", "Noise gate", "Dynamics", 3, { P { "Threshold", -80.0f, 0.0f, -50.0f, false, false, "dB" }, P { "Release", 0.01f, 1.0f, 0.1f, true, false, "s" }, P { "Range", 0.0f, 80.0f, 40.0f, false, false, "dB" } } },
        { Fx::Limiter, "limiter", "Limiter", "Dynamics", 3, { P { "Gain", 0.0f, 24.0f, 0.0f, false, false, "dB" }, P { "Ceiling", -12.0f, 0.0f, -1.0f, false, false, "dB" }, P { "Release", 0.01f, 1.0f, 0.1f, true, false, "s" } } },
        { Fx::Compressor, "compressor", "Compressor", "Dynamics", 3, { P { "Threshold", -60.0f, 0.0f, -20.0f, false, false, "dB" }, P { "Ratio", 1.0f, 20.0f, 4.0f, true, false, ":1" }, P { "Make-up", 0.0f, 24.0f, 0.0f, false, false, "dB" } } },
        { Fx::Chorus, "chorus", "Chorus", "Movement", 3, { P { "Rate", 0.05f, 5.0f, 0.8f, true, false, "Hz" }, P { "Depth", 0.0f, 1.0f, 0.4f, false, false, "%" }, P { "Mix", 0.0f, 1.0f, 0.5f, false, false, "%" } } },
        { Fx::Tremolo, "tremolo", "Tremolo", "Movement", 3, { P { "Rate", 0.1f, 20.0f, 4.0f, true, false, "Hz" }, P { "Depth", 0.0f, 1.0f, 0.5f, false, false, "%" }, P { "Shape", 0.0f, 1.0f, 0.0f, false, false, "%" } } },
        { Fx::Phaser, "phaser", "Phaser", "Movement", 3, { P { "Rate", 0.05f, 5.0f, 0.5f, true, false, "Hz" }, P { "Depth", 0.0f, 1.0f, 0.6f, false, false, "%" }, P { "Feedback", 0.0f, 0.9f, 0.5f, false, false, "%" } } },
        { Fx::Width, "width", "Stereo width", "Space", 1, { P { "Width", 0.0f, 2.0f, 1.0f, false, false, "%" }, P {}, P {} } },
        { Fx::Reverb, "reverb", "Reverb", "Space", 3, { P { "Size", 0.0f, 1.0f, 0.5f, false, false, "%" }, P { "Damping", 0.0f, 1.0f, 0.5f, false, false, "%" }, P { "Mix", 0.0f, 1.0f, 0.3f, false, false, "%" } } },
        { Fx::Echo, "echo", "Echo", "Space", 3, { P { "Time", 0.02f, 2.0f, 0.375f, true, false, "s" }, P { "Feedback", 0.0f, 0.95f, 0.4f, false, false, "%" }, P { "Mix", 0.0f, 1.0f, 0.3f, false, false, "%" } } },
    } };

    const FxParam macroParam { "Macro", 0.0f, 100.0f, 0.0f, false, false, "" };

    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }
    const juce::Identifier& pId (int i) { return i == 0 ? ids::p0 : i == 1 ? ids::p1 : ids::p2; }

    float readFloat (const juce::ValueTree& n, const juce::Identifier& id, float fallback)
    {
        const auto& v = n.getProperty (id);
        const double d = v.isVoid() ? fallback : (double) v;
        return std::isfinite (d) ? (float) d : fallback;
    }

    bool isRackNode (const juce::ValueTree& insert) { return insert.getProperty (ids::fx).toString() == "rack"; }

    void setDefaults (juce::ValueTree node, Fx fx, juce::UndoManager* um)
    {
        const auto& info = fxInfo (fx);
        node.setProperty (ids::fx, juce::String (info.key), um);
        for (int i = 0; i < 3; ++i)
        {
            if (i < info.numParams)
                node.setProperty (pId (i), info.params[(size_t) i].defaultValue, um);
            else
                node.removeProperty (pId (i), um);
        }
    }

    juce::var toVar (const juce::ValueTree& n)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("type", n.getType().toString());
        for (int i = 0; i < n.getNumProperties(); ++i)
            if (n.getPropertyName (i) != ids::id)
                obj->setProperty (n.getPropertyName (i), n.getProperty (n.getPropertyName (i)));
        juce::Array<juce::var> children;
        for (const auto& c : n)
            children.add (toVar (c));
        if (! children.isEmpty())
            obj->setProperty ("children", children);
        return juce::var (obj);
    }

    juce::ValueTree fromVar (const juce::var& v, int depth)
    {
        auto* obj = v.getDynamicObject();
        if (obj == nullptr || depth > 3)
            return {};
        const auto type = obj->getProperty ("type").toString();
        if (type != "INSERT" && type != "DEVICE" && type != "MACRO" && type != "MOVE")
            return {};
        juce::ValueTree n { juce::Identifier (type) };
        for (const auto& prop : obj->getProperties())
            if (prop.name != juce::Identifier ("type") && prop.name != juce::Identifier ("children") && ! prop.value.isObject() && ! prop.value.isArray())
                n.setProperty (prop.name, prop.value, nullptr);
        if (auto* kids = obj->getProperty ("children").getArray())
            for (const auto& k : *kids)
                if (auto child = fromVar (k, depth + 1); child.isValid())
                    n.appendChild (child, nullptr);
        return n;
    }

    juce::ValueTree makeRack (const juce::String& name, const juce::String& why,
                              std::initializer_list<std::pair<Fx, std::array<float, 3>>> devices,
                              std::initializer_list<std::pair<const char*, std::initializer_list<std::array<float, 4>>>> macros)
    {
        juce::ValueTree rack (ids::INSERT);
        rack.setProperty (ids::fx, "rack", nullptr);
        rack.setProperty (ids::fxOn, true, nullptr);
        rack.setProperty (ids::name, name, nullptr);
        rack.setProperty (ids::why, why, nullptr);
        for (const auto& [fx, p] : devices)
        {
            juce::ValueTree d (ids::DEVICE);
            setDefaults (d, fx, nullptr);
            d.setProperty (ids::fxOn, true, nullptr);
            for (int i = 0; i < fxInfo (fx).numParams; ++i)
                d.setProperty (pId (i), p[(size_t) i], nullptr);
            rack.appendChild (d, nullptr);
        }
        int m = 0;
        for (const auto& [macroName, moves] : macros)
        {
            juce::ValueTree macro (ids::MACRO);
            macro.setProperty (ids::name, juce::String (macroName), nullptr);
            for (const auto& mv : moves)
            {
                juce::ValueTree move (ids::MOVE);
                move.setProperty (ids::device, (int) mv[0], nullptr);
                move.setProperty (ids::param, (int) mv[1], nullptr);
                move.setProperty (ids::from, mv[2], nullptr);
                move.setProperty (ids::to, mv[3], nullptr);
                macro.appendChild (move, nullptr);
            }
            rack.appendChild (macro, nullptr);
            rack.setProperty (pId (m++), 0.0f, nullptr);
        }
        return rack;
    }
} // namespace

const FxInfo& fxInfo (Fx fx)
{
    return table[(size_t) juce::jlimit (0, (int) Fx::count - 1, (int) fx)];
}

const FxInfo* fxInfoForKey (const juce::String& key)
{
    for (const auto& info : table)
        if (key == info.key)
            return &info;
    return nullptr;
}

juce::StringArray fxGroups() { return { "Colour", "Dynamics", "Movement", "Space" }; }

float clampFxParam (Fx fx, int param, float value) noexcept
{
    const auto& info = fxInfo (fx);
    if (param < 0 || param >= info.numParams)
        return 0.0f;
    const auto& p = info.params[(size_t) param];
    if (! std::isfinite (value))
        return p.defaultValue;
    value = juce::jlimit (p.minValue, p.maxValue, value);
    return p.choice ? std::round (value) : value;
}

float fxToNormal (const FxParam& p, float v) noexcept
{
    v = juce::jlimit (p.minValue, p.maxValue, v);
    if (p.logarithmic && p.minValue > 0.0f)
        return std::log (v / p.minValue) / std::log (p.maxValue / p.minValue);
    return p.maxValue > p.minValue ? (v - p.minValue) / (p.maxValue - p.minValue) : 0.0f;
}

float fxFromNormal (const FxParam& p, float n) noexcept
{
    n = juce::jlimit (0.0f, 1.0f, n);
    float v = p.logarithmic && p.minValue > 0.0f ? p.minValue * std::pow (p.maxValue / p.minValue, n)
                                                 : p.minValue + n * (p.maxValue - p.minValue);
    return p.choice ? std::round (v) : v;
}

juce::String formatFxValue (const FxParam& p, float v)
{
    const juce::String unit (p.unit);
    if (juce::String (p.name) == "Type")
        return v < 0.5f ? "Low-pass" : "High-pass";
    if (unit == "%")
        return juce::String (juce::roundToInt (v * 100.0f)) + "%";
    if (unit == "Hz")
        return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz" : juce::String (v, v < 10.0f ? 2 : 0) + " Hz";
    if (unit == "s")
        return v < 1.0f ? juce::String (juce::roundToInt (v * 1000.0f)) + " ms" : juce::String (v, 2) + " s";
    if (unit == "dB")
        return juce::String (v, 1) + " dB";
    if (unit == ":1")
        return juce::String (v, 1) + ":1";
    return p.choice ? juce::String (juce::roundToInt (v)) : juce::String (v, 1);
}

float macroValue (const FxParam& p, float from, float to, float amount) noexcept
{
    const float t = juce::jlimit (0.0f, 100.0f, amount) / 100.0f;
    float v;
    if (p.logarithmic && from > 0.0f && to > 0.0f)
        v = from * std::pow (to / from, t);
    else
        v = from + (to - from) * t;
    v = juce::jlimit (p.minValue, p.maxValue, v);
    return p.choice ? std::round (v) : v;
}

juce::String FxLayout::structureKey() const
{
    juce::String key;
    for (const auto& s : slots)
        key << fxInfo (s.fx).key << ",";
    return key;
}

FxLayout layoutOf (const juce::ValueTree& track)
{
    FxLayout layout;
    int inserts = 0;
    for (const auto& insert : track.getChildWithName (ids::INSERTS))
    {
        if (! insert.hasType (ids::INSERT) || inserts >= kMaxInserts)
            continue;
        const bool on = insert.getProperty (ids::fxOn, true);
        std::array<std::vector<MacroMove>, kMaxMacros> macros;

        if (isRackNode (insert))
        {
            std::vector<int> deviceSlot;   // device index -> slot, -1 if dropped
            int devices = 0;
            for (const auto& d : insert)
            {
                if (! d.hasType (ids::DEVICE))
                    continue;
                const auto* info = fxInfoForKey (d.getProperty (ids::fx).toString());
                if (info == nullptr || devices >= kMaxRackDevices)
                {
                    deviceSlot.push_back (-1);
                    continue;
                }
                ++devices;
                FxSlot s;
                s.fx = info->fx;
                s.on = on && (bool) d.getProperty (ids::fxOn, true);
                s.insert = inserts;
                for (int i = 0; i < info->numParams; ++i)
                    s.p[(size_t) i] = clampFxParam (info->fx, i, readFloat (d, pId (i), info->params[(size_t) i].defaultValue));
                deviceSlot.push_back ((int) layout.slots.size());
                layout.slots.push_back (s);
            }
            int m = 0;
            for (const auto& macro : insert)
            {
                if (! macro.hasType (ids::MACRO) || m >= kMaxMacros)
                    continue;
                const float amount = juce::jlimit (0.0f, 100.0f, readFloat (insert, pId (m), 0.0f));
                for (const auto& move : macro)
                {
                    if (! move.hasType (ids::MOVE))
                        continue;
                    const int device = (int) move.getProperty (ids::device, -1);
                    const int param = (int) move.getProperty (ids::param, -1);
                    if (device < 0 || device >= (int) deviceSlot.size() || deviceSlot[(size_t) device] < 0)
                        continue;
                    const int slot = deviceSlot[(size_t) device];
                    auto& s = layout.slots[(size_t) slot];
                    if (param < 0 || param >= fxInfo (s.fx).numParams)
                        continue;
                    const auto& info = fxInfo (s.fx).params[(size_t) param];
                    MacroMove mv { slot, param, clampFxParam (s.fx, param, readFloat (move, ids::from, info.minValue)),
                                   clampFxParam (s.fx, param, readFloat (move, ids::to, info.maxValue)) };
                    s.p[(size_t) param] = macroValue (info, mv.from, mv.to, amount);
                    macros[(size_t) m].push_back (mv);
                }
                ++m;
            }
        }
        else
        {
            const auto* info = fxInfoForKey (insert.getProperty (ids::fx).toString());
            if (info == nullptr)
                continue;
            FxSlot s;
            s.fx = info->fx;
            s.on = on;
            s.insert = inserts;
            for (int i = 0; i < info->numParams; ++i)
                s.p[(size_t) i] = clampFxParam (info->fx, i, readFloat (insert, pId (i), info->params[(size_t) i].defaultValue));
            layout.slots.push_back (s);
        }
        layout.macros.push_back (macros);
        layout.isRack.push_back (isRackNode (insert));
        layout.insertIds.push_back (idOf (insert));
        ++inserts;
    }
    return layout;
}

namespace plugins
{
    juce::ValueTree add (Project& project, juce::ValueTree track, Fx fx)
    {
        auto inserts = track.getOrCreateChildWithName (ids::INSERTS, project.um());
        if (inserts.getNumChildren() >= kMaxInserts)
            return {};
        juce::ValueTree insert (ids::INSERT);
        insert.setProperty (ids::id, project.newId ('f'), nullptr);
        insert.setProperty (ids::fxOn, true, nullptr);
        setDefaults (insert, fx, nullptr);
        inserts.appendChild (insert, project.um());
        return insert;
    }

    juce::ValueTree addRack (Project& project, juce::ValueTree track, const juce::ValueTree& rackTemplate)
    {
        auto inserts = track.getOrCreateChildWithName (ids::INSERTS, project.um());
        if (inserts.getNumChildren() >= kMaxInserts || ! rackTemplate.hasType (ids::INSERT))
            return {};
        auto rack = rackTemplate.createCopy();
        rack.setProperty (ids::id, project.newId ('f'), nullptr);
        inserts.appendChild (rack, project.um());
        return rack;
    }

    void change (Project& project, juce::ValueTree insert, Fx fx)
    {
        insert.removeAllChildren (project.um());
        insert.removeProperty (ids::name, project.um());
        insert.removeProperty (ids::why, project.um());
        setDefaults (insert, fx, project.um());
    }

    void move (Project& project, juce::ValueTree insert, int delta)
    {
        auto parent = insert.getParent();
        const int from = parent.indexOf (insert);
        const int to = juce::jlimit (0, parent.getNumChildren() - 1, from + delta);
        if (to != from)
            parent.moveChild (from, to, project.um());
    }

    void remove (Project& project, juce::ValueTree insert)
    {
        insert.getParent().removeChild (insert, project.um());
    }

    void setBypass (Project& project, juce::ValueTree insert, bool bypassed)
    {
        insert.setProperty (ids::fxOn, ! bypassed, project.um());
    }

    juce::String nameOf (const juce::ValueTree& insert)
    {
        if (isRackNode (insert))
        {
            const auto n = insert.getProperty (ids::name).toString();
            return n.isNotEmpty() ? n : juce::String ("Rack");
        }
        const auto* info = fxInfoForKey (insert.getProperty (ids::fx).toString());
        return info != nullptr ? juce::String (info->name) : juce::String ("Unknown");
    }

    int numControls (const juce::ValueTree& insert)
    {
        if (isRackNode (insert))
        {
            int m = 0;
            for (const auto& c : insert)
                m += c.hasType (ids::MACRO) ? 1 : 0;
            return juce::jmin (m, kMaxMacros);
        }
        const auto* info = fxInfoForKey (insert.getProperty (ids::fx).toString());
        return info != nullptr ? info->numParams : 0;
    }

    FxParam controlInfo (const juce::ValueTree& insert, int n)
    {
        if (isRackNode (insert))
            return macroParam;
        const auto* info = fxInfoForKey (insert.getProperty (ids::fx).toString());
        return info != nullptr && n < info->numParams ? info->params[(size_t) n] : macroParam;
    }

    const juce::Identifier& controlId (int n) { return pId (n); }

    juce::String controlName (const juce::ValueTree& insert, int n)
    {
        if (isRackNode (insert))
        {
            int m = 0;
            for (const auto& c : insert)
                if (c.hasType (ids::MACRO) && m++ == n)
                    return c.getProperty (ids::name).toString();
            return "Macro " + juce::String (n + 1);
        }
        return controlInfo (insert, n).name;
    }

    std::vector<juce::ValueTree> factoryRacks()
    {
        return {
            makeRack ("Tape warmth", "Soft drive and a gentle top-end roll-off, more of both as Age goes up.",
                      { { Fx::Drive, { 4.0f, 0.4f, 1.0f } }, { Fx::Filter, { 0.0f, 16000.0f, 0.1f } } },
                      { { "Age", { { 0, 0, 2.0f, 18.0f }, { 1, 1, 18000.0f, 3500.0f } } } }),
            makeRack ("Lo-fi radio", "A narrow, crunchy band: Crunch lowers the bits and rate, Narrow closes the band.",
                      { { Fx::Lofi, { 12.0f, 22050.0f, 1.0f } }, { Fx::Filter, { 1.0f, 300.0f, 0.3f } }, { Fx::Width, { 0.4f, 0.0f, 0.0f } } },
                      { { "Crunch", { { 0, 0, 14.0f, 5.0f }, { 0, 1, 32000.0f, 6000.0f } } },
                        { "Narrow", { { 1, 1, 80.0f, 900.0f }, { 2, 0, 1.0f, 0.1f } } } }),
            makeRack ("Wide space", "Chorus, width and a long reverb; Space sets how far away it sounds.",
                      { { Fx::Chorus, { 0.4f, 0.3f, 0.3f } }, { Fx::Width, { 1.3f, 0.0f, 0.0f } }, { Fx::Reverb, { 0.7f, 0.4f, 0.2f } } },
                      { { "Space", { { 2, 2, 0.1f, 0.6f }, { 2, 0, 0.4f, 0.95f } } },
                        { "Shimmer", { { 0, 1, 0.1f, 0.8f }, { 0, 2, 0.1f, 0.6f } } } }),
        };
    }

    juce::String rackToJson (const juce::ValueTree& rack)
    {
        return juce::JSON::toString (toVar (rack));
    }

    juce::ValueTree rackFromJson (const juce::String& json)
    {
        auto rack = fromVar (juce::JSON::parse (json), 0);
        if (! rack.hasType (ids::INSERT) || ! isRackNode (rack))
            return {};
        rack.removeProperty (ids::id, nullptr);
        // Keep only what layoutOf can use; it clamps the rest.
        int devices = 0, macros = 0;
        for (int i = rack.getNumChildren(); --i >= 0;)
        {
            const auto c = rack.getChild (i);
            if (c.hasType (ids::DEVICE) && fxInfoForKey (c.getProperty (ids::fx).toString()) != nullptr)
                ++devices;
            else if (c.hasType (ids::MACRO))
                ++macros;
            else
                rack.removeChild (i, nullptr);
        }
        if (devices == 0 || devices > kMaxRackDevices || macros > kMaxMacros)
            return {};
        rack.setProperty (ids::name, rack.getProperty (ids::name).toString().substring (0, 40), nullptr);
        return rack;
    }

    std::vector<juce::ValueTree> userRacks()
    {
        std::vector<juce::ValueTree> list;
        for (const auto& f : paths::pluginsDir().findChildFiles (juce::File::findFiles, false, "*.json"))
            if (f.getSize() < 200000)
                if (auto rack = rackFromJson (f.loadFileAsString()); rack.isValid())
                    list.push_back (rack);
        std::sort (list.begin(), list.end(), [] (const juce::ValueTree& a, const juce::ValueTree& b)
        { return a.getProperty (ids::name).toString().compareIgnoreCase (b.getProperty (ids::name).toString()) < 0; });
        return list;
    }

    juce::Result saveUserRack (const juce::ValueTree& rackInsert, const juce::String& name)
    {
        auto rack = rackInsert.createCopy();
        rack.setProperty (ids::name, name.trim().isNotEmpty() ? name.trim() : nameOf (rackInsert), nullptr);
        const auto folder = paths::pluginsDir();
        if (! folder.createDirectory())
            return juce::Result::fail ("Could not make the My plugins folder.");
        const auto file = folder.getChildFile (juce::File::createLegalFileName (rack.getProperty (ids::name).toString()) + ".json");
        return file.replaceWithText (rackToJson (rack)) ? juce::Result::ok() : juce::Result::fail ("Could not write " + file.getFileName() + ".");
    }
} // namespace plugins
} // namespace take
