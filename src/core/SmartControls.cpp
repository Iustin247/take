#include "core/SmartControls.h"
#include "core/Doc.h"
#include "core/Patch.h"
#include "core/Project.h"

namespace take::smart
{
namespace
{
    using P = FxParam;
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

    const P volume { "Volume", -60.0f, 12.0f, 0.0f, false, false, "dB" };
    const P space { "Space", 0.0f, 1.0f, 0.0f, false, false, "%" };
    const P echo { "Echo", 0.0f, 1.0f, 0.0f, false, false, "%" };
    const P drive { "Drive", 0.0f, 36.0f, 0.0f, false, false, "dB" };
    const P width { "Width", 0.0f, 2.0f, 1.0f, false, false, "%" };

    enum class What { Cutoff, Attack, Release, Movement, Drive, Width, Tone, SamplerAttack, SamplerRelease, Low, High, Compress, Space, Echo, Volume };

    What whatOf (Kind kind, int i)
    {
        static const What instrument[] = { What::Cutoff, What::Attack, What::Release, What::Movement, What::Drive, What::Space, What::Echo, What::Volume };
        static const What sampler[] = { What::Tone, What::SamplerAttack, What::SamplerRelease, What::Drive, What::Width, What::Space, What::Echo, What::Volume };
        static const What audio[] = { What::Low, What::High, What::Compress, What::Drive, What::Width, What::Space, What::Echo, What::Volume };
        i = juce::jlimit (0, numKnobs - 1, i);
        return kind == Kind::Instrument ? instrument[i] : kind == Kind::Sampler ? sampler[i] : audio[i];
    }

    P rangeOf (What w)
    {
        switch (w)
        {
            case What::Cutoff: return { "Brightness", 200.0f, 20000.0f, 18000.0f, true, false, "Hz" };
            case What::Attack: return { "Attack", 0.001f, 4.0f, 0.005f, true, false, "s" };
            case What::Release: return { "Release", 0.005f, 8.0f, 0.25f, true, false, "s" };
            case What::Movement: return { "Movement", 0.0f, 1.0f, 0.0f, false, false, "%" };
            case What::Drive: return drive;
            case What::Width: return width;
            case What::Tone: return { "Tone", 200.0f, 20000.0f, 20000.0f, true, false, "Hz" };
            case What::SamplerAttack: return { "Attack", 0.0f, 2000.0f, 2.0f, false, false, "ms" };
            case What::SamplerRelease: return { "Release", 5.0f, 5000.0f, 200.0f, true, false, "ms" };
            case What::Low: return { "Low", -12.0f, 12.0f, 0.0f, false, false, "dB" };
            case What::High: return { "High", -12.0f, 12.0f, 0.0f, false, false, "dB" };
            case What::Compress: return { "Compress", 0.0f, 1.0f, 0.0f, false, false, "%" };
            case What::Space: return space;
            case What::Echo: return echo;
            case What::Volume: return volume;
        }
        return volume;
    }

    // The first plain plugin of this effect on the track.
    juce::ValueTree findInsert (const juce::ValueTree& track, Fx fx)
    {
        for (const auto& insert : track.getChildWithName (ids::INSERTS))
            if (insert.getProperty (ids::fx).toString() == fxInfo (fx).key)
                return insert;
        return {};
    }

    juce::ValueTree ensureInsert (Project& project, juce::ValueTree track, Fx fx, int param, float rest)
    {
        auto insert = findInsert (track, fx);
        if (! insert.isValid())
        {
            insert = plugins::add (project, track, fx);
            if (insert.isValid())
                insert.setProperty (plugins::controlId (param), rest, project.um());
        }
        return insert;
    }

    juce::ValueTree patchOf (const juce::ValueTree& root, const juce::ValueTree& track)
    {
        const auto node = doc::findById (root, track.getProperty (ids::patch).toString());
        return node.hasType (ids::PATCH) ? node : juce::ValueTree();
    }

    float patchValue (const juce::ValueTree& root, const juce::ValueTree& track, int param)
    {
        if (const auto node = patchOf (root, track); node.isValid())
            return patchFromTree (node)[param];
        const auto* fallback = findFactorySound (doc::familyOf (track) == Family::Bass ? "Round Bass" : "Felt Keys");
        return fallback != nullptr ? (*fallback)[param] : defaultPatchParams()[(size_t) param];
    }
} // namespace

Kind kindOf (const juce::ValueTree& track)
{
    const auto kind = doc::kindOf (track);
    if (track.getChildWithName (ids::SAMPLER).isValid())
        return Kind::Sampler;
    return kind == TrackKind::Midi ? Kind::Instrument : Kind::Audio;
}

Knob knob (Kind kind, int index)
{
    const auto range = rangeOf (whatOf (kind, index));
    return { range.name, range };
}

juce::ValueTree ownSound (Project& project, juce::ValueTree track)
{
    auto& root = project.state();
    auto node = patchOf (root, track);
    if (! node.isValid())
    {
        const auto* factory = findFactorySound (doc::familyOf (track) == Family::Bass ? "Round Bass" : "Felt Keys");
        node = patchToTree (factory != nullptr ? *factory : Patch(), project.newId ('p'));
        doc::container (root, ids::PATCHES).appendChild (node, project.um());
        track.setProperty (ids::patch, idOf (node), project.um());
        return node;
    }
    // Shared with another track or a drum pad? Copy it first.
    const auto id = idOf (node);
    int users = 0;
    doc::forEach (root, ids::TRACK, [&] (const juce::ValueTree& t) { users += t.getProperty (ids::patch).toString() == id ? 1 : 0; });
    doc::forEach (root, ids::ROW, [&] (const juce::ValueTree& r) { users += r.getProperty (ids::patch).toString() == id ? 1 : 0; });
    if (users > 1)
    {
        node = patchToTree (patchFromTree (node), project.newId ('p'));
        doc::container (root, ids::PATCHES).appendChild (node, project.um());
        track.setProperty (ids::patch, idOf (node), project.um());
    }
    return node;
}

double get (const juce::ValueTree& root, const juce::ValueTree& track, int index)
{
    const auto w = whatOf (kindOf (track), index);
    const auto sampler = track.getChildWithName (ids::SAMPLER);
    switch (w)
    {
        case What::Cutoff: return patchValue (root, track, pp::cutoff);
        case What::Attack: return patchValue (root, track, pp::aAttack);
        case What::Release: return patchValue (root, track, pp::aRelease);
        case What::Movement: return patchValue (root, track, pp::lfoDepth);
        case What::Drive: { const auto i = findInsert (track, Fx::Drive); return i.isValid() ? (double) i.getProperty (ids::p0, 0.0) : 0.0; }
        case What::Width: { const auto i = findInsert (track, Fx::Width); return i.isValid() ? (double) i.getProperty (ids::p0, 1.0) : 1.0; }
        case What::Tone: { const auto i = findInsert (track, Fx::Filter); return i.isValid() ? (double) i.getProperty (ids::p1, 20000.0) : 20000.0; }
        case What::SamplerAttack: return sampler.getProperty (ids::attackMs, 2.0);
        case What::SamplerRelease: return sampler.getProperty (ids::releaseMs, 200.0);
        case What::Low: return track.getProperty (ids::eqLow, 0.0);
        case What::High: return track.getProperty (ids::eqHigh, 0.0);
        case What::Compress: return (bool) track.getProperty (ids::compOn, false) ? juce::jlimit (0.0, 1.0, -(double) track.getProperty (ids::compThresh, 0.0) / 40.0) : 0.0;
        case What::Space: return track.getProperty (ids::reverbSend, 0.0);
        case What::Echo: return track.getProperty (ids::echoSend, 0.0);
        case What::Volume: return juce::jmax (-60.0, (double) track.getProperty (ids::gainDb, 0.0));
    }
    return 0.0;
}

void set (Project& project, juce::ValueTree track, int index, double value)
{
    const auto w = whatOf (kindOf (track), index);
    const auto range = rangeOf (w);
    const auto v = (float) juce::jlimit ((double) range.minValue, (double) range.maxValue, value);
    auto* um = project.um();
    auto setPatch = [&] (std::initializer_list<int> params)
    {
        auto node = ownSound (project, track);
        for (int p : params)
            node.setProperty (juce::Identifier (paramInfo (p).key), clampParam (p, v), um);
    };
    switch (w)
    {
        case What::Cutoff: setPatch ({ pp::cutoff }); break;
        case What::Attack: setPatch ({ pp::aAttack, pp::bAttack }); break;
        case What::Release: setPatch ({ pp::aRelease, pp::bRelease }); break;
        case What::Movement: setPatch ({ pp::lfoDepth }); break;
        case What::Drive:
            if (auto i = ensureInsert (project, track, Fx::Drive, 0, 0.0f); i.isValid())
                i.setProperty (ids::p0, v, um);
            break;
        case What::Width:
            if (auto i = ensureInsert (project, track, Fx::Width, 0, 1.0f); i.isValid())
                i.setProperty (ids::p0, v, um);
            break;
        case What::Tone:
            if (auto i = ensureInsert (project, track, Fx::Filter, 1, 20000.0f); i.isValid())
            {
                i.setProperty (ids::p0, 0.0, um);
                i.setProperty (ids::p1, v, um);
            }
            break;
        case What::SamplerAttack: track.getOrCreateChildWithName (ids::SAMPLER, um).setProperty (ids::attackMs, v, um); break;
        case What::SamplerRelease: track.getOrCreateChildWithName (ids::SAMPLER, um).setProperty (ids::releaseMs, v, um); break;
        case What::Low: track.setProperty (ids::eqLow, v, um); break;
        case What::High: track.setProperty (ids::eqHigh, v, um); break;
        case What::Compress:
            track.setProperty (ids::compOn, v > 0.001f, um);
            track.setProperty (ids::compThresh, -40.0f * v, um);
            break;
        case What::Space: track.setProperty (ids::reverbSend, v, um); break;
        case What::Echo: track.setProperty (ids::echoSend, v, um); break;
        case What::Volume: track.setProperty (ids::gainDb, v <= -59.95f ? -120.0f : v, um); break;
    }
}

juce::String automationParam (Project& project, juce::ValueTree track, int index)
{
    switch (whatOf (kindOf (track), index))
    {
        case What::Volume: return "volume";
        case What::Space: return "reverbSend";
        case What::Echo: return "echoSend";
        case What::Drive: { const auto i = ensureInsert (project, track, Fx::Drive, 0, 0.0f); return i.isValid() ? "fx:" + idOf (i) + ":0" : juce::String(); }
        case What::Width: { const auto i = ensureInsert (project, track, Fx::Width, 0, 1.0f); return i.isValid() ? "fx:" + idOf (i) + ":0" : juce::String(); }
        case What::Tone: { const auto i = ensureInsert (project, track, Fx::Filter, 1, 20000.0f); return i.isValid() ? "fx:" + idOf (i) + ":1" : juce::String(); }
        default: return {};   // sound and EQ settings are not automated (spec section 7)
    }
}

juce::String format (const Knob& k, double v)
{
    if (juce::String (k.range.unit) == "ms")
        return juce::String (juce::roundToInt (v)) + " ms";
    if (k.name == "Volume" && v <= -59.95)
        return "-inf dB";
    return formatFxValue (k.range, (float) v);
}
} // namespace take::smart
