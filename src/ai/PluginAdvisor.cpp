#include "ai/PluginAdvisor.h"
#include "core/Doc.h"
#include "core/FxTable.h"
#include "engine/Dsp.h"
#include "engine/OfflineRenderer.h"
#include "engine/PlanBuilder.h"

#include <cmath>

namespace take::ai::advisor
{
namespace
{
    juce::ValueTree plain (Fx fx, std::initializer_list<float> values)
    {
        juce::ValueTree insert (ids::INSERT);
        insert.setProperty (ids::fx, juce::String (fxInfo (fx).key), nullptr);
        insert.setProperty (ids::fxOn, true, nullptr);
        int i = 0;
        for (float v : values)
        {
            insert.setProperty (plugins::controlId (i), clampFxParam (fx, i, v), nullptr);
            ++i;
        }
        return insert;
    }

    juce::String db (float v) { return juce::String (juce::roundToInt (v)) + " dB"; }
} // namespace

Measure measure (const juce::ValueTree& project, const AssetPool& assets, const juce::String& trackId)
{
    Measure m;
    auto copy = project.createCopy();
    for (auto t : doc::container (copy, ids::TRACKS))
    {
        t.setProperty (ids::solo, t.getProperty (ids::id).toString() == trackId, nullptr);
        t.setProperty (ids::reverbSend, 0.0, nullptr);   // measure the track itself, not the buses
        t.setProperty (ids::echoSend, 0.0, nullptr);
    }
    const auto tempo = TempoMap::fromProject (project);
    RenderRequest request;
    request.end = std::min (projectEndTick (project), tempo.secondsToTicks (60.0));
    request.maxTailSeconds = 0.0;
    if (request.end <= 0)
        return m;
    const auto out = renderProject (copy, assets, request);
    const auto& a = out.audio;
    const int window = (int) (0.05 * out.sampleRate);
    std::vector<float> levels, all;
    double sumSquares = 0.0;
    std::int64_t counted = 0;
    float peak = 0.0f;
    for (int start = 0; start + window <= a.getNumSamples(); start += window)
    {
        double s = 0.0;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            for (int i = start; i < start + window; ++i)
            {
                const float x = a.getSample (ch, i);
                s += (double) x * x;
                peak = std::max (peak, std::abs (x));
            }
        const double ms = s / (double) (window * a.getNumChannels());
        const float level = ms > 0.0 ? 10.0f * (float) std::log10 (ms) : -120.0f;
        all.push_back (level);
        if (level > -90.0f)   // the sounding parts only
        {
            levels.push_back (level);
            sumSquares += s;
            counted += window * a.getNumChannels();
        }
    }
    m.peakDb = dsp::gainToDb (peak);
    if (counted > 0)
        m.averageDb = 10.0f * (float) std::log10 (sumSquares / (double) counted);
    // The noise floor: the quietest tenth between the first and last sounds, gaps included (true silence is -120).
    const auto first = std::find_if (all.begin(), all.end(), [] (float l) { return l > -90.0f; });
    const auto last = std::find_if (all.rbegin(), all.rend(), [] (float l) { return l > -90.0f; }).base();
    if (first < last)
    {
        std::vector<float> span (first, last);
        std::sort (span.begin(), span.end());
        m.noiseFloorDb = span[span.size() / 10];
    }

    const auto track = doc::findById (project, trackId);
    m.dry = (double) track.getProperty (ids::reverbSend, 0.0) < 0.05;
    m.hasCompressor = (bool) track.getProperty (ids::compOn, false);
    for (const auto& insert : track.getChildWithName (ids::INSERTS))
    {
        const auto fx = insert.getProperty (ids::fx).toString();
        m.dry = m.dry && fx != "reverb" && fx != "rack";
        m.hasCompressor = m.hasCompressor || fx == "compressor" || fx == "limiter";
        m.hasGate = m.hasGate || fx == "gate";
    }
    return m;
}

std::vector<Idea> suggest (const juce::ValueTree& project, const AssetPool& assets)
{
    std::vector<Idea> ideas;
    const auto tempo = TempoMap::fromProject (project);
    for (const auto& track : doc::container (project, ids::TRACKS))
    {
        const auto kind = doc::kindOf (track);
        if (kind == TrackKind::Group || track.getChildWithName (ids::INSERTS).getNumChildren() >= kMaxInserts)
            continue;
        const auto id = track.getProperty (ids::id).toString();
        const auto m = measure (project, assets, id);
        if (m.peakDb <= -90.0f)
            continue;   // silent: nothing to judge
        Idea idea;
        idea.trackId = id;
        idea.trackName = track.getProperty (ids::name).toString();
        const auto family = doc::familyOf (track);
        const bool drums = family == Family::Drums || family == Family::DrumMachine;

        if (kind == TrackKind::Audio && ! m.hasGate && m.noiseFloorDb > -62.0f && m.crestDb() > 12.0f)
        {
            idea.insert = plain (Fx::Gate, { m.noiseFloorDb + 6.0f, 0.12f, 30.0f });
            idea.name = "Noise gate";
            idea.reason = "Between its notes it never gets quieter than " + db (m.noiseFloorDb) + ". A gate just above that quietens the gaps.";
        }
        else if (! m.hasCompressor && m.crestDb() > (drums ? 22.0f : 15.0f))
        {
            const float threshold = juce::jlimit (-50.0f, -6.0f, m.averageDb + 4.0f);
            idea.insert = plain (Fx::Compressor, { threshold, drums ? 4.0f : 3.0f, juce::jlimit (0.0f, 9.0f, m.crestDb() / 4.0f) });
            idea.name = "Compressor";
            idea.reason = "Its peaks are " + db (m.crestDb()) + " above its average, so it jumps in and out. A compressor at " + db (threshold)
                        + " evens it out.";
        }
        else if (m.dry && ! drums && family != Family::Bass)
        {
            if (family == Family::Vocals)
            {
                // A dotted eighth, from the song's tempo.
                const float time = (float) (60.0 / tempo.bpm() * 0.75);
                idea.insert = plain (Fx::Echo, { time, 0.35f, 0.18f });
                idea.name = "Echo";
                idea.reason = "It has no reverb or echo at all. A quiet echo on the dotted eighth (" + juce::String (juce::roundToInt (time * 1000.0f))
                            + " ms at " + juce::String (tempo.bpm(), 0) + " BPM) gives it room without blurring the words.";
            }
            else
            {
                idea.insert = plain (Fx::Reverb, { 0.45f, 0.5f, 0.18f });
                idea.name = "Reverb";
                idea.reason = "It is completely dry next to the rest. A small reverb puts it in the same room.";
            }
        }
        if (idea.insert.isValid())
            ideas.push_back (idea);
    }
    return ideas;
}

Idea fromPrompt (const juce::String& prompt, const juce::ValueTree& project, const juce::String& trackId, juce::StringArray& understood)
{
    Idea idea;
    idea.trackId = trackId;
    idea.trackName = doc::findById (project, trackId).getProperty (ids::name).toString();
    const double bpm = TempoMap::fromProject (project).bpm();
    juce::StringArray words;
    words.addTokens (prompt.toLowerCase().replaceCharacters (",.;:!?-", "       "), " ", "");
    words.removeEmptyStrings();

    struct Device { Fx fx; std::array<float, 3> p; int mixParam; float mixOff; };
    std::vector<Device> devices;
    auto has = [&] (std::initializer_list<const char*> list, const juce::String& say)
    {
        for (const auto* w : list)
            if (words.contains (w))
            {
                understood.addIfNotAlreadyThere (say);
                return true;
            }
        return false;
    };
    auto addDevice = [&] (Device d)
    {
        if (devices.size() < (size_t) kMaxRackDevices
            && std::none_of (devices.begin(), devices.end(), [&] (const Device& x) { return x.fx == d.fx; }))
            devices.push_back (d);
    };

    if (has ({ "warm", "tape", "analog", "analogue", "saturated" }, "warm")) addDevice ({ Fx::Drive, { 8.0f, 0.35f, 1.0f }, 0, 0.0f });
    if (has ({ "distorted", "dirty", "crunchy", "fuzz", "drive", "overdrive", "gritty" }, "distorted")) addDevice ({ Fx::Drive, { 24.0f, 0.55f, 1.0f }, 0, 0.0f });
    if (has ({ "radio", "telephone", "phone", "megaphone" }, "radio"))
    {
        addDevice ({ Fx::Filter, { 1.0f, 600.0f, 0.3f }, -1, 0.0f });
        addDevice ({ Fx::Lofi, { 10.0f, 12000.0f, 1.0f }, 2, 0.0f });
    }
    if (has ({ "dark", "muffled", "underwater", "warmer" }, "dark")) addDevice ({ Fx::Filter, { 0.0f, 2200.0f, 0.15f }, -1, 0.0f });
    if (has ({ "lofi", "lo", "bitcrushed", "crushed", "retro", "8bit" }, "lo-fi")) addDevice ({ Fx::Lofi, { 9.0f, 14000.0f, 0.8f }, 2, 0.0f });
    if (has ({ "punchy", "tight", "compressed", "squashed", "glued" }, "punchy")) addDevice ({ Fx::Compressor, { -24.0f, 4.0f, 4.0f }, -1, 0.0f });
    if (has ({ "loud", "louder", "limit", "limited", "maximised", "maximized" }, "loud")) addDevice ({ Fx::Limiter, { 6.0f, -1.0f, 0.1f }, -1, 0.0f });
    if (has ({ "gate", "gated", "clean", "noisy" }, "gated")) addDevice ({ Fx::Gate, { -45.0f, 0.1f, 40.0f }, -1, 0.0f });
    if (has ({ "chorus", "shimmer", "lush", "detuned" }, "chorus")) addDevice ({ Fx::Chorus, { 0.6f, 0.45f, 0.4f }, 2, 0.0f });
    if (has ({ "wobbly", "wobble", "tremolo", "pulsing", "pulse" }, "tremolo"))
        addDevice ({ Fx::Tremolo, { (float) (bpm / 60.0 * 2.0), 0.6f, 0.2f }, 1, 0.0f });   // eighth notes, from the tempo
    if (has ({ "phaser", "swirl", "swirly", "jet" }, "phaser")) addDevice ({ Fx::Phaser, { 0.4f, 0.7f, 0.5f }, 1, 0.0f });
    if (has ({ "wide", "wider", "stereo", "huge" }, "wide")) addDevice ({ Fx::Width, { 1.6f, 0.0f, 0.0f }, -1, 0.0f });
    if (has ({ "echo", "delay", "dub", "slapback" }, "echo"))
        addDevice ({ Fx::Echo, { (float) (60.0 / bpm * (words.contains ("slapback") ? 0.25 : 0.75)), 0.45f, 0.3f }, 2, 0.0f });
    if (has ({ "space", "spacey", "spacious", "big", "hall", "reverb", "ambient", "room", "cathedral" }, "spacious"))
        addDevice ({ Fx::Reverb, { words.contains ("room") ? 0.35f : 0.8f, 0.4f, 0.35f }, 2, 0.0f });

    if (devices.empty())
        return idea;

    juce::ValueTree rack (ids::INSERT);
    rack.setProperty (ids::fx, "rack", nullptr);
    rack.setProperty (ids::fxOn, true, nullptr);
    auto name = understood.joinIntoString (" ");
    name = name.substring (0, 1).toUpperCase() + name.substring (1, 30);
    rack.setProperty (ids::name, name, nullptr);
    rack.setProperty (ids::why, "Built from: " + understood.joinIntoString (", ") + ".", nullptr);
    juce::ValueTree macro (ids::MACRO);
    macro.setProperty (ids::name, "Amount", nullptr);
    for (size_t i = 0; i < devices.size(); ++i)
    {
        const auto& d = devices[i];
        juce::ValueTree device (ids::DEVICE);
        device.setProperty (ids::fx, juce::String (fxInfo (d.fx).key), nullptr);
        device.setProperty (ids::fxOn, true, nullptr);
        for (int k = 0; k < fxInfo (d.fx).numParams; ++k)
            device.setProperty (plugins::controlId (k), clampFxParam (d.fx, k, d.p[(size_t) k]), nullptr);
        rack.appendChild (device, nullptr);
        if (d.mixParam >= 0)
        {
            // Amount: from none of the effect to all of it.
            juce::ValueTree move (ids::MOVE);
            move.setProperty (ids::device, (int) i, nullptr);
            move.setProperty (ids::param, d.mixParam, nullptr);
            move.setProperty (ids::from, d.mixOff, nullptr);
            move.setProperty (ids::to, d.p[(size_t) d.mixParam], nullptr);
            macro.appendChild (move, nullptr);
        }
    }
    rack.appendChild (macro, nullptr);
    rack.setProperty (ids::p0, 100.0, nullptr);
    idea.insert = rack;
    idea.name = name;
    idea.reason = "A rack of " + juce::String ((int) devices.size()) + (devices.size() == 1 ? " effect" : " effects") + " from your words; Amount sets how much of it you hear.";
    return idea;
}
} // namespace take::ai::advisor
