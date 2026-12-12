#include "engine/Workflows.h"
#include "core/Doc.h"
#include "core/Project.h"
#include "core/Quantize.h"
#include "core/RegionEdits.h"
#include "engine/Analysis.h"
#include "engine/Dsp.h"
#include "engine/RegionProcessing.h"

namespace take::workflows
{
namespace
{
    constexpr double shortFade = 0.01;
    constexpr double fadeMinimum = 0.005;
    constexpr double ceilingDb = -1.0;

    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

    void forEachRegion (const juce::ValueTree& root, const std::function<void (const juce::ValueTree& clip, const juce::ValueTree& track)>& fn)
    {
        for (const auto& track : doc::container (root, ids::TRACKS))
            for (const auto& clip : track.getChildWithName (ids::CLIPS))
                if (clip.hasType (ids::CLIP))
                    fn (clip, track);
    }

    Row rowFor (const juce::ValueTree& clip)
    {
        Row row;
        row.regionId = idOf (clip);
        row.regionName = clip.getProperty (ids::name).toString();
        return row;
    }

    void quantizeTreeNotes (juce::ValueTree clip)
    {
        const Tick contentStart = doc::getTick (clip, ids::start) - doc::getTick (clip, ids::offset);
        for (auto note : doc::activeTake (clip))
            if (note.hasType (ids::NOTE))
                note.setProperty (ids::t, (juce::int64) (quantizeOnset (contentStart + doc::getTick (note, ids::ot, doc::getTick (note, ids::t)),
                                                                       kTicksPerSixteenth, 1.0) - contentStart), nullptr);
    }
} // namespace

const std::vector<Workflow>& all()
{
    static const std::vector<Workflow> list = {
        { "shortFades", "Add short fades", "Gives audio regions 10 ms fades where they have none, so their edges do not click." },
        { "nameBySection", "Name regions by section", "Names each region after the section it starts in and its track, like \"Chorus lead vocal\"." },
        { "trimLoud", "Trim loud regions", "Lowers the gain of audio regions that peak above -1 dBFS, so they peak at -1 dBFS." },
        { "quantizeMidi", "Quantize MIDI", "Quantizes instrument regions to 1/16 from the performance. Drum patterns are left alone." },
    };
    return list;
}

std::vector<Row> propose (const juce::String& id, const Project& project, const AssetPool& assets)
{
    std::vector<Row> rows;
    const auto& root = project.state();
    const auto tempo = project.tempo();

    if (id == "shortFades")
    {
        forEachRegion (root, [&] (const juce::ValueTree& clip, const juce::ValueTree& track)
        {
            if (doc::kindOf (track) != TrackKind::Audio)
                return;
            const double in = clip.getProperty (ids::fadeIn, 0.0), out = clip.getProperty (ids::fadeOut, 0.0);
            auto row = rowFor (clip);
            juce::StringArray what;
            if (in < fadeMinimum)
            {
                row.edits.push_back ({ row.regionId, ids::fadeIn, clip.getProperty (ids::fadeIn), shortFade });
                what.add ("fade in 10 ms");
            }
            if (out < fadeMinimum)
            {
                row.edits.push_back ({ row.regionId, ids::fadeOut, clip.getProperty (ids::fadeOut), shortFade });
                what.add ("fade out 10 ms");
            }
            if (row.edits.empty())
                return;
            row.change = what.joinIntoString (", ").substring (0, 1).toUpperCase() + what.joinIntoString (", ").substring (1);
            rows.push_back (row);
        });
    }
    else if (id == "nameBySection")
    {
        forEachRegion (root, [&] (const juce::ValueTree& clip, const juce::ValueTree& track)
        {
            const Tick start = doc::getTick (clip, ids::start);
            for (const auto& section : doc::container (root, ids::SECTIONS))
            {
                if (start < doc::getTick (section, ids::start) || start >= doc::getTick (section, ids::end))
                    continue;
                const auto name = section.getProperty (ids::name).toString() + " " + track.getProperty (ids::name).toString().toLowerCase();
                if (name == clip.getProperty (ids::name).toString())
                    return;
                auto row = rowFor (clip);
                row.edits.push_back ({ row.regionId, ids::name, clip.getProperty (ids::name), name });
                row.change = "Call it \"" + name + "\"";
                rows.push_back (row);
                return;
            }
        });
    }
    else if (id == "trimLoud")
    {
        forEachRegion (root, [&] (const juce::ValueTree& clip, const juce::ValueTree& track)
        {
            if (doc::kindOf (track) != TrackKind::Audio)
                return;
            double sr = 48000.0;
            const float peak = analysis::peak (processing::regionAudio (project, assets, clip, sr));
            if (peak <= 0.0f)
                return;
            const double gain = clip.getProperty (ids::gainDb, 0.0);
            const double peakDb = dsp::gainToDb (peak) + gain;
            if (peakDb <= ceilingDb)
                return;
            const double newGain = std::round ((gain - (peakDb - ceilingDb)) * 10.0) / 10.0;
            auto row = rowFor (clip);
            row.edits.push_back ({ row.regionId, ids::gainDb, clip.getProperty (ids::gainDb), newGain });
            row.change = "Peaks at " + juce::String (peakDb, 1) + " dBFS; gain " + juce::String (gain, 1) + " -> " + juce::String (newGain, 1) + " dB";
            rows.push_back (row);
        });
    }
    else if (id == "quantizeMidi")
    {
        forEachRegion (root, [&] (const juce::ValueTree& clip, const juce::ValueTree& track)
        {
            const auto kind = doc::kindOf (track);
            if ((kind != TrackKind::Midi && kind != TrackKind::Drums) || clip.getProperty (ids::pattern).toString().isNotEmpty())
                return;
            const Tick contentStart = doc::getTick (clip, ids::start) - doc::getTick (clip, ids::offset);
            int off = 0, total = 0;
            for (const auto& note : doc::activeTake (clip))
            {
                if (! note.hasType (ids::NOTE))
                    continue;
                ++total;
                const Tick song = contentStart + doc::getTick (note, ids::t);
                if (nearestGridLine (song, kTicksPerSixteenth) != song)
                    ++off;
            }
            if (off == 0)
                return;
            auto row = rowFor (clip);
            row.edits.push_back ({ row.regionId, ids::qGrid, clip.getProperty (ids::qGrid), (juce::int64) kTicksPerSixteenth });
            row.edits.push_back ({ row.regionId, ids::qStrength, clip.getProperty (ids::qStrength), 1.0 });
            row.quantize = true;
            row.change = juce::String (off) + " of " + juce::String (total) + " notes off the 1/16 grid";
            rows.push_back (row);
        });
    }
    juce::ignoreUnused (tempo);
    return rows;
}

Applied apply (Project& project, const juce::String& undoName, const std::vector<Row>& rows)
{
    Applied result;
    project.beginGesture (undoName);
    for (const auto& row : rows)
    {
        if (! row.included)
            continue;
        // Each row goes in as a whole or not at all: check it first.
        const auto clip = doc::findById (project.state(), row.regionId);
        bool ok = clip.hasType (ids::CLIP) && ! doc::isRegionLocked (clip);
        for (const auto& e : row.edits)
            ok = ok && clip.getProperty (e.property) == e.expected;
        if (! ok)
        {
            ++result.skipped;
            continue;
        }
        auto target = clip;
        for (const auto& e : row.edits)
            target.setProperty (e.property, e.value, project.um());
        if (row.quantize)
            edits::quantize (project, { row.regionId }, kTicksPerSixteenth, 1.0);
        ++result.applied;
    }
    result.message = "Changed " + juce::String (result.applied) + (result.applied == 1 ? " region" : " regions")
                   + (result.skipped > 0 ? "; left " + juce::String (result.skipped) + " alone (locked or changed since the preview)." : juce::String ("."));
    return result;
}

juce::ValueTree previewTree (const Project& project, const std::vector<Row>& rows)
{
    auto copy = project.state().createCopy();
    for (const auto& row : rows)
    {
        if (! row.included)
            continue;
        auto clip = doc::findById (copy, row.regionId);
        if (! clip.hasType (ids::CLIP) || doc::isRegionLocked (clip))
            continue;
        for (const auto& e : row.edits)
            clip.setProperty (e.property, e.value, nullptr);
        if (row.quantize)
            quantizeTreeNotes (clip);
    }
    return copy;
}
} // namespace take::workflows
