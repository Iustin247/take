#include "core/Sounds.h"
#include "core/Hash.h"
#include "core/Paths.h"

#include <cmath>

namespace take::sounds
{
namespace
{
    float unit (Rng32& r) { return 0.5f * (r.bipolar() + 1.0f); }

    // 0..1 along a parameter's range (geometric for logarithmic ones), and back, clamped.
    float toN (int p, float v)
    {
        const auto& info = paramInfo (p);
        if (info.logarithmic && info.minValue > 0.0f)
            return std::log (juce::jlimit (info.minValue, info.maxValue, v) / info.minValue) / std::log (info.maxValue / info.minValue);
        return (juce::jlimit (info.minValue, info.maxValue, v) - info.minValue) / (info.maxValue - info.minValue);
    }

    float fromN (int p, float n)
    {
        const auto& info = paramInfo (p);
        n = juce::jlimit (0.0f, 1.0f, n);
        const float v = info.logarithmic && info.minValue > 0.0f ? info.minValue * std::pow (info.maxValue / info.minValue, n)
                                                                 : info.minValue + n * (info.maxValue - info.minValue);
        return clampParam (p, v);
    }
} // namespace

// ---- user sounds -------------------------------------------------------------------------------------------

juce::String toJson (const Patch& patch)
{
    auto* params = new juce::DynamicObject();
    for (int i = 0; i < pp::count; ++i)
        params->setProperty (paramInfo (i).key, (double) patch[i]);
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("name", patch.name);
    obj->setProperty ("params", juce::var (params));
    return juce::JSON::toString (juce::var (obj));
}

bool fromJson (const juce::String& json, Patch& out)
{
    const auto v = juce::JSON::parse (json);
    auto* obj = v.getDynamicObject();
    if (obj == nullptr)
        return false;
    auto* params = obj->getProperty ("params").getDynamicObject();
    if (params == nullptr)
        return false;
    Patch p;
    p.name = obj->getProperty ("name").toString().substring (0, 40).trim();
    if (p.name.isEmpty())
        p.name = "My sound";
    for (int i = 0; i < pp::count; ++i)
    {
        const auto value = params->getProperty (paramInfo (i).key);
        if (value.isDouble() || value.isInt() || value.isInt64())
            p[i] = clampParam (i, (float) (double) value);
    }
    out = p;
    return true;
}

std::vector<Patch> userSounds()
{
    std::vector<Patch> list;
    for (const auto& f : paths::soundsDir().findChildFiles (juce::File::findFiles, false, "*.json"))
    {
        Patch p;
        if (f.getSize() < 100000 && fromJson (f.loadFileAsString(), p))
            list.push_back (p);
    }
    std::sort (list.begin(), list.end(), [] (const Patch& a, const Patch& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    return list;
}

juce::Result saveUserSound (const Patch& patch)
{
    const auto folder = paths::soundsDir();
    if (! folder.createDirectory())
        return juce::Result::fail ("Could not make the sounds folder.");
    const auto name = patch.name.trim().isNotEmpty() ? patch.name.trim() : juce::String ("My sound");
    const auto file = folder.getChildFile (juce::File::createLegalFileName (name) + ".json");
    return file.replaceWithText (toJson (patch)) ? juce::Result::ok() : juce::Result::fail ("Could not write " + file.getFileName() + ".");
}

// ---- the Sound page ------------------------------------------------------------------------------------------

juce::String macroName (int index)
{
    static const char* names[] = { "Brightness", "Character", "Attack", "Release", "Movement", "Thickness", "Glide", "Volume" };
    return names[juce::jlimit (0, numMacros - 1, index)];
}

float macroGet (const Patch& p, int index)
{
    switch (index)
    {
        case 0: return toN (pp::cutoff, p[pp::cutoff]);
        case 1: return 0.5f * (p[pp::blend] + 0.5f * (p[pp::aTone] + p[pp::bTone]));
        case 2: return toN (pp::aAttack, p[pp::aAttack]);
        case 3: return toN (pp::aRelease, p[pp::aRelease]);
        case 4: return p[pp::lfoDepth];
        case 5: return juce::jlimit (0.0f, 1.0f, (p[pp::aUnison] - 1.0f) / 6.0f);
        case 6: return p[pp::glide] / 2.0f;
        case 7: return toN (pp::gainDb, p[pp::gainDb]);
        default: return 0.0f;
    }
}

void macroSet (Patch& p, int index, float n)
{
    n = juce::jlimit (0.0f, 1.0f, n);
    switch (index)
    {
        case 0: p[pp::cutoff] = fromN (pp::cutoff, n); break;
        case 1:   // Character: from pure layer A, rounded, to a bright mix of both layers
            p[pp::blend] = clampParam (pp::blend, n);
            p[pp::aTone] = clampParam (pp::aTone, n);
            p[pp::bTone] = clampParam (pp::bTone, n);
            break;
        case 2:
            p[pp::aAttack] = p[pp::bAttack] = fromN (pp::aAttack, n);
            break;
        case 3:
            p[pp::aRelease] = p[pp::bRelease] = fromN (pp::aRelease, n);
            break;
        case 4:
            p[pp::lfoDepth] = n;
            break;
        case 5:   // Thickness: unison voices, detune and stereo spread together
        {
            const float unison = clampParam (pp::aUnison, 1.0f + std::round (n * 6.0f));
            p[pp::aUnison] = p[pp::bUnison] = unison;
            p[pp::aDetune] = p[pp::bDetune] = clampParam (pp::aDetune, n * 30.0f);
            p[pp::aSpread] = p[pp::bSpread] = clampParam (pp::aSpread, n);
            break;
        }
        case 6: p[pp::glide] = clampParam (pp::glide, n * 2.0f); break;
        case 7: p[pp::gainDb] = fromN (pp::gainDb, n); break;
        default: break;
    }
}

// ---- Randomize --------------------------------------------------------------------------------------------

Patch randomize (std::uint32_t seed, const juce::String& name)
{
    Rng32 r (seed * 2654435761u + 1u);
    Patch p;
    p.name = name;
    const bool plucky = unit (r) < 0.5f;
    for (int layer = 0; layer < 2; ++layer)
    {
        auto at = [layer] (int aParam) { return pp::layerParam (layer, aParam); };
        p[at (pp::aWave)] = clampParam (at (pp::aWave), std::floor (unit (r) * 6.0f));
        p[at (pp::aTone)] = 0.3f + 0.7f * unit (r);
        p[at (pp::aAttack)] = fromN (pp::aAttack, plucky ? 0.05f * unit (r) : 0.15f + 0.4f * unit (r));
        p[at (pp::aDecay)] = fromN (pp::aDecay, 0.2f + 0.5f * unit (r));
        p[at (pp::aSustain)] = plucky ? 0.2f * unit (r) : 0.4f + 0.6f * unit (r);
        p[at (pp::aRelease)] = fromN (pp::aRelease, 0.2f + 0.4f * unit (r));
        p[at (pp::aNoise)] = 0.15f * unit (r) * unit (r);
        p[at (pp::aLevel)] = 0.6f + 0.4f * unit (r);
        p[at (pp::aDetune)] = 20.0f * unit (r);
        p[at (pp::aOctave)] = layer == 0 ? 0.0f : clampParam (pp::aOctave, std::round (r.bipolar()));
        p[at (pp::aUnison)] = clampParam (pp::aUnison, 1.0f + std::floor (unit (r) * 4.0f));
        p[at (pp::aSpread)] = unit (r);
    }
    p[pp::blend] = unit (r);
    p[pp::cutoff] = fromN (pp::cutoff, 0.45f + 0.5f * unit (r));
    p[pp::resonance] = 0.5f * unit (r);
    p[pp::fEnvAmount] = clampParam (pp::fEnvAmount, 3.0f * r.bipolar());
    p[pp::lfoShape] = clampParam (pp::lfoShape, std::floor (unit (r) * 4.0f));
    p[pp::lfoTarget] = clampParam (pp::lfoTarget, std::floor (unit (r) * 4.0f));
    p[pp::lfoRate] = fromN (pp::lfoRate, 0.2f + 0.5f * unit (r));
    p[pp::lfoDepth] = 0.3f * unit (r);
    p[pp::gainDb] = -9.0f;
    for (int i = 0; i < pp::count; ++i)
        p[i] = clampParam (i, p[i]);
    return p;
}

PatchParams soloLayer (const PatchParams& params, int which)
{
    auto p = params;
    if (which == 0)
    {
        p[(size_t) pp::bLevel] = 0.0f;
        p[(size_t) pp::blend] = 0.0f;   // blend 0: layer A at full weight
    }
    else if (which == 1)
    {
        p[(size_t) pp::aLevel] = 0.0f;
        p[(size_t) pp::blend] = 1.0f;   // blend 1: layer B at full weight
    }
    return p;
}
} // namespace take::sounds
