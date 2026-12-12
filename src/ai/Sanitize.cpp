#include "ai/Sanitize.h"
#include "core/FxTable.h"
#include "core/Ids.h"

#include <cmath>

namespace take::ai::sanitize
{
namespace
{
    bool number (const juce::var& v, double& out)
    {
        if (! (v.isInt() || v.isInt64() || v.isDouble()))
            return false;
        out = (double) v;
        return std::isfinite (out);
    }

    juce::String text (const juce::var& v, int maxLength)
    {
        return v.isString() ? v.toString().substring (0, maxLength).trim() : juce::String();
    }
} // namespace

std::pair<int, int> pitchRange (Role role)
{
    switch (role)
    {
        case Role::Bass: return { 28, 60 };
        case Role::Keys: return { 36, 96 };
        case Role::Pad: return { 36, 84 };
        case Role::Lead: return { 48, 100 };
        case Role::Drums: return { 35, 51 };
    }
    return { 0, 127 };
}

Take take (const juce::var& answer, const Plan& plan, int number_, const juce::String& engine, juce::StringArray& notes)
{
    Take result;
    result.number = number_;
    result.engine = engine;
    const TempoMap tempo (plan.bpm, { plan.beatsPerBar, 4 });
    const Tick from = (Tick) plan.firstBar * tempo.ticksPerBar(), to = (Tick) (plan.firstBar + plan.numBars) * tempo.ticksPerBar();
    const Tick beat = tempo.ticksPerBeat();

    auto* parts = answer.getProperty ("parts", {}).getArray();
    if (parts == nullptr)
    {
        notes.add ("The answer had no parts.");
        return result;
    }
    for (const auto& item : *parts)
    {
        const auto roleText = text (item.getProperty ("role", {}), 20).toLowerCase();
        const auto* planned = [&] () -> const Part*
        {
            for (const auto& p : plan.parts)
                if (roleName (p.role) == roleText)
                    return &p;
            return nullptr;
        }();
        if (planned == nullptr)
        {
            notes.add ("Ignored a part that was not asked for (\"" + roleText.substring (0, 12) + "\").");
            continue;
        }
        if (std::any_of (result.parts.begin(), result.parts.end(), [&] (const GeneratedPart& g) { return g.role == planned->role; }))
            continue;   // the first answer for a part wins
        GeneratedPart part;
        part.role = planned->role;
        part.trackId = planned->trackId;
        part.trackName = planned->trackName;
        const auto [lo, hi] = pitchRange (part.role);
        int dropped = 0;
        if (auto* list = item.getProperty ("notes", {}).getArray())
            for (const auto& n : *list)
            {
                if ((int) part.notes.size() >= maxNotesPerPart)
                {
                    ++dropped;
                    continue;
                }
                double pitch = 0, start = 0, length = 0, velocity = 100;
                const bool asArray = n.isArray() && n.size() >= 3;
                const bool ok = asArray ? (number (n[0], pitch) && number (n[1], start) && number (n[2], length) && (n.size() < 4 || number (n[3], velocity)))
                                        : (number (n.getProperty ("pitch", {}), pitch) && number (n.getProperty ("start", {}), start)
                                           && number (n.getProperty ("length", {}), length)
                                           && (! n.hasProperty ("velocity") || number (n.getProperty ("velocity", {}), velocity)));
                const Tick t = from + (Tick) std::llround (start * (double) beat);
                if (! ok || t < from || t >= to || start > 1.0e6)
                {
                    ++dropped;
                    continue;
                }
                int p = (int) std::lround (pitch);
                if (part.role != Role::Drums)
                    while (p < lo) p += 12;   // keep the note, in range
                if (part.role != Role::Drums)
                    while (p > hi) p -= 12;
                if (p < lo || p > hi)
                {
                    ++dropped;
                    continue;
                }
                const Tick d = juce::jlimit<Tick> (kTicksPerSixteenth / 2, to - t, (Tick) std::llround (juce::jlimit (0.0, 1.0e6, length) * (double) beat));
                part.notes.push_back ({ p, t, d, juce::jlimit (1, 127, (int) std::lround (velocity)) });
            }
        if (dropped > 0)
            notes.add ("Dropped " + juce::String (dropped) + " " + roleName (part.role) + " notes that were out of range or malformed.");
        result.parts.push_back (std::move (part));
    }
    return result;
}

Patch patch (const juce::var& answer, const Patch& start, juce::StringArray& notes)
{
    Patch p = start;
    const auto& params = answer.getProperty ("params", {}).isObject() ? answer.getProperty ("params", {}) : answer;
    if (auto* obj = params.getDynamicObject())
    {
        int unknown = 0;
        for (const auto& prop : obj->getProperties())
        {
            const int index = paramIndexForKey (prop.name.toString());
            double v = 0;
            if (index < 0)
            {
                unknown += prop.name.toString() != "name" ? 1 : 0;
                continue;
            }
            if (number (prop.value, v))
                p[index] = clampParam (index, (float) v);
        }
        if (unknown > 0)
            notes.add ("Ignored " + juce::String (unknown) + " settings TAKE's synth does not have.");
    }
    if (const auto name = text (answer.getProperty ("name", {}), 40); name.isNotEmpty())
        p.name = name;
    return p;
}

juce::ValueTree rack (const juce::var& answer, juce::StringArray& notes)
{
    juce::ValueTree r (ids::INSERT);
    r.setProperty (ids::fx, "rack", nullptr);
    r.setProperty (ids::fxOn, true, nullptr);
    r.setProperty (ids::name, text (answer.getProperty ("name", {}), 40).isNotEmpty() ? text (answer.getProperty ("name", {}), 40) : juce::String ("Rack"), nullptr);
    r.setProperty (ids::why, text (answer.getProperty ("why", {}), 300), nullptr);

    std::vector<Fx> kept;
    if (auto* devices = answer.getProperty ("devices", {}).getArray())
        for (const auto& d : *devices)
        {
            const auto* info = fxInfoForKey (text (d.getProperty ("fx", {}), 20).toLowerCase());
            if (info == nullptr)
            {
                notes.add ("Dropped an effect TAKE does not have (\"" + text (d.getProperty ("fx", {}), 20) + "\").");
                continue;
            }
            if (kept.size() >= (size_t) kMaxRackDevices)
            {
                notes.add ("Kept the first four effects.");
                break;
            }
            juce::ValueTree device (ids::DEVICE);
            device.setProperty (ids::fx, juce::String (info->key), nullptr);
            device.setProperty (ids::fxOn, true, nullptr);
            const auto* values = d.getProperty ("params", {}).getArray();
            for (int k = 0; k < info->numParams; ++k)
            {
                double v = info->params[(size_t) k].defaultValue;
                if (values != nullptr && k < values->size())
                    number ((*values)[k], v);
                device.setProperty (plugins::controlId (k), clampFxParam (info->fx, k, (float) v), nullptr);
            }
            r.appendChild (device, nullptr);
            kept.push_back (info->fx);
        }
    if (kept.empty())
        return {};

    int m = 0;
    if (auto* macros = answer.getProperty ("macros", {}).getArray())
        for (const auto& item : *macros)
        {
            if (m >= kMaxMacros)
                break;
            juce::ValueTree macro (ids::MACRO);
            macro.setProperty (ids::name, text (item.getProperty ("name", {}), 24).isNotEmpty() ? text (item.getProperty ("name", {}), 24) : "Macro " + juce::String (m + 1), nullptr);
            if (auto* moves = item.getProperty ("moves", {}).getArray())
                for (const auto& mv : *moves)
                {
                    double device = -1, param = -1, from = 0, to = 0;
                    if (! (number (mv.getProperty ("device", {}), device) && number (mv.getProperty ("param", {}), param)
                           && number (mv.getProperty ("from", {}), from) && number (mv.getProperty ("to", {}), to)))
                        continue;
                    const int di = (int) device, pi = (int) param;
                    if (di < 0 || di >= (int) kept.size() || pi < 0 || pi >= fxInfo (kept[(size_t) di]).numParams || macro.getNumChildren() >= 8)
                        continue;
                    juce::ValueTree move (ids::MOVE);
                    move.setProperty (ids::device, di, nullptr);
                    move.setProperty (ids::param, pi, nullptr);
                    move.setProperty (ids::from, clampFxParam (kept[(size_t) di], pi, (float) from), nullptr);
                    move.setProperty (ids::to, clampFxParam (kept[(size_t) di], pi, (float) to), nullptr);
                    macro.appendChild (move, nullptr);
                }
            r.appendChild (macro, nullptr);
            r.setProperty (plugins::controlId (m), 50.0, nullptr);
            ++m;
        }
    return r;
}
} // namespace take::ai::sanitize
