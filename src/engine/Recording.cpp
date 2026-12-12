#include "engine/Recording.h"
#include "core/Doc.h"
#include "core/Project.h"

namespace take::recording
{
namespace
{
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

    int countTakes (const juce::ValueTree& clip)
    {
        int n = 0;
        for (const auto& c : clip)
            n += c.hasType (ids::TAKE) ? 1 : 0;
        return n;
    }

    juce::ValueTree regionAt (const juce::ValueTree& track, Tick start, Tick length)
    {
        for (const auto& clip : track.getChildWithName (ids::CLIPS))
            if (clip.hasType (ids::CLIP) && doc::getTick (clip, ids::start) == start && doc::getTick (clip, ids::length) == length
                && doc::getTick (clip, ids::offset) == 0 && ! doc::isRegionLocked (clip))
                return clip;
        return {};
    }

    struct Pass
    {
        std::int64_t index = 0, songSample = 0, length = 0;
    };
} // namespace

Settings settingsOf (const juce::ValueTree& project, double latencySeconds)
{
    Settings s;
    s.loopStart = doc::getTick (project, ids::loopStart);
    s.loopEnd = doc::getTick (project, ids::loopEnd);
    s.cycle = (bool) project.getProperty (ids::loopOn, false) && s.loopEnd > s.loopStart;
    s.punchIn = doc::getTick (project, ids::punchIn);
    s.punchOut = doc::getTick (project, ids::punchOut);
    s.punch = (bool) project.getProperty (ids::punchOn, false) && s.punchOut > s.punchIn;
    s.latencySeconds = latencySeconds;
    return s;
}

void parseInput (const juce::String& input, int& firstChannel, int& numChannels)
{
    const auto text = input.trim();
    const int first = juce::jmax (1, text.upToFirstOccurrenceOf ("+", false, false).getIntValue());
    firstChannel = juce::jmin (first - 1, Recorder::maxInputs - 1);
    numChannels = text.containsChar ('+') && firstChannel + 1 < Recorder::maxInputs ? 2 : 1;
}

juce::StringArray inputChoices (int numDeviceInputs)
{
    juce::StringArray list;
    const int n = juce::jlimit (1, Recorder::maxInputs, numDeviceInputs);
    for (int c = 1; c <= n; ++c)
        list.add (juce::String (c));
    for (int c = 1; c + 1 <= n; c += 2)
        list.add (juce::String (c) + "+" + juce::String (c + 1));
    return list;
}

std::vector<Recorder::Target> targetsFor (const juce::ValueTree& project, const juce::File& folder)
{
    std::vector<Recorder::Target> list;
    for (const auto& track : doc::container (project, ids::TRACKS))
    {
        if (! track.hasType (ids::TRACK) || doc::kindOf (track) != TrackKind::Audio || ! (bool) track.getProperty (ids::arm, false))
            continue;
        Recorder::Target t;
        t.trackId = idOf (track);
        parseInput (track.getProperty (ids::input).toString(), t.firstChannel, t.numChannels);
        auto base = juce::File::createLegalFileName (track.getProperty (ids::name).toString() + " recording").trim();
        // Two armed tracks may share a name: keep their files apart.
        juce::File file = folder.getNonexistentChildFile (base, ".wav", false);
        for (const auto& other : list)
            if (other.file == file)
                file = folder.getNonexistentChildFile (base + " " + t.trackId, ".wav", false);
        t.file = file;
        list.push_back (t);
    }
    return list;
}

Made addTakes (Project& project, AssetPool& assets, const Recorder::Captured& captured, const Settings& settings)
{
    Made made;
    const double sr = captured.sampleRate;
    const auto tempo = project.tempo();
    const auto latency = (std::int64_t) std::llround (settings.latencySeconds * sr);

    // Passes: stretches between jumps in song position.
    std::vector<Pass> passes;
    for (size_t m = 0; m < captured.markers.size(); ++m)
    {
        const auto end = m + 1 < captured.markers.size() ? captured.markers[m + 1].index : captured.frames;
        const auto len = std::min (end, captured.frames) - captured.markers[m].index;
        if (len > 0)
            passes.push_back ({ captured.markers[m].index, captured.markers[m].songSample, len });
    }

    int takesMade = 0;
    juce::StringArray trackNames;
    for (const auto& target : captured.targets)
    {
        auto track = doc::findById (project.state(), target.trackId);
        if (! track.hasType (ids::TRACK) || captured.frames <= 0 || ! target.file.existsAsFile())
            continue;

        auto assetNode = doc::addAsset (project, target.file.getFileName(), target.numChannels, sr, captured.frames);
        juce::String error;
        if (auto decoded = AssetPool::decodeFile (idOf (assetNode), target.file, error))
            assets.add (decoded);

        auto addTakeTo = [&] (juce::ValueTree clip, Tick regionStart, const Pass& pass)
        {
            const auto regionSample = tempo.ticksToSamples (regionStart, sr);
            const double offsetSeconds = (double) (pass.index + (regionSample - pass.songSample) + latency) / sr;
            auto take = doc::addTake (project, clip, "Take " + juce::String (countTakes (clip) + 1), "recorded");
            take.setProperty (ids::asset, idOf (assetNode), project.um());
            take.setProperty (ids::assetOffset, offsetSeconds, project.um());
            made.takes.add (idOf (take));
            made.regions.addIfNotAlreadyThere (idOf (clip));
            ++takesMade;
        };

        if (settings.cycle)
        {
            Tick a = settings.loopStart, b = settings.loopEnd;
            if (settings.punch)
            {
                a = std::max (a, settings.punchIn);
                b = std::min (b, settings.punchOut);
            }
            if (b <= a)
                continue;
            const auto ra = tempo.ticksToSamples (a, sr), rb = tempo.ticksToSamples (b, sr);
            const auto minimum = std::min<std::int64_t> ((std::int64_t) sr, (rb - ra) / 2);

            juce::ValueTree clip;
            for (const auto& pass : passes)
            {
                const auto overlap = std::min (rb, pass.songSample + pass.length) - std::max (ra, pass.songSample);
                if (overlap < minimum)
                    continue;
                if (! clip.isValid())
                {
                    clip = regionAt (track, a, b - a);
                    if (! clip.isValid())
                        clip = doc::addClip (project, track, a, b - a);
                }
                addTakeTo (clip, a, pass);
            }
        }
        else
        {
            for (const auto& pass : passes)
            {
                Tick a = tempo.samplesToTicks (pass.songSample, sr);
                Tick b = tempo.samplesToTicks (pass.songSample + pass.length, sr);
                if (settings.punch)
                {
                    a = std::max (a, settings.punchIn);
                    b = std::min (b, settings.punchOut);
                }
                if (b - a < kTicksPerSixteenth)
                    continue;
                addTakeTo (doc::addClip (project, track, a, b - a), a, pass);
            }
        }
        trackNames.addIfNotAlreadyThere (track.getProperty (ids::name).toString());
    }

    if (takesMade == 0)
        made.message = "Nothing was recorded" + juce::String (settings.punch ? " inside the punch range." : ".");
    else
        made.message = "Recorded " + juce::String (takesMade) + (takesMade == 1 ? " take" : " takes") + " on " + trackNames.joinIntoString (", ") + ".";
    if (captured.dropped > 0)
        made.message << " " << juce::String (1000.0 * (double) captured.dropped / sr, 0) << " ms were lost because the disk was too slow.";
    return made;
}
} // namespace take::recording
