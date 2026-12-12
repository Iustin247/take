#include "engine/Deliverables.h"
#include "assets/AssetPool.h"
#include "core/Doc.h"
#include "engine/OfflineRenderer.h"
#include "engine/PlanBuilder.h"
#include "engine/TrackProcessor.h"

namespace take::deliverables
{
namespace
{
    void clearSolos (juce::ValueTree& copy)
    {
        for (auto track : doc::container (copy, ids::TRACKS))
            track.setProperty (ids::solo, false, nullptr);
    }

    bool isVocal (const juce::ValueTree& track)
    {
        return doc::familyOf (track) == Family::Vocals && doc::kindOf (track) != TrackKind::Group;
    }

    void applyFadeOut (juce::AudioBuffer<float>& audio, double sr, double seconds)
    {
        const int n = audio.getNumSamples();
        const int len = std::min (n, (int) (seconds * sr));
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            audio.applyGainRamp (ch, n - len, len, 1.0f, 0.0f);
        const int in = std::min (n, (int) (0.01 * sr));
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            audio.applyGainRamp (ch, 0, in, 0.0f, 1.0f);
    }
} // namespace

juce::String fileNameFor (const juce::ValueTree& project, const juce::String& what, const juce::String& extension)
{
    auto title = project.getProperty (ids::title).toString().trim();
    if (title.isEmpty())
        title = "Untitled";
    return juce::File::createLegalFileName (title + " - " + what) + extension;
}

juce::ValueTree instrumentalOf (const juce::ValueTree& project)
{
    auto copy = project.createCopy();
    clearSolos (copy);
    for (auto track : doc::container (copy, ids::TRACKS))
        if (isVocal (track))
            track.setProperty (ids::mute, true, nullptr);
    return copy;
}

juce::ValueTree acappellaOf (const juce::ValueTree& project)
{
    auto copy = project.createCopy();
    clearSolos (copy);
    for (auto track : doc::container (copy, ids::TRACKS))
        if (isVocal (track))
            track.setProperty (ids::solo, true, nullptr);
    return copy;
}

std::vector<std::pair<juce::String, juce::ValueTree>> stemsOf (const juce::ValueTree& project)
{
    std::vector<std::pair<juce::String, juce::ValueTree>> list;
    for (const auto& track : doc::container (project, ids::TRACKS))
    {
        if (! track.hasType (ids::TRACK) || track.getProperty (ids::group).toString().isNotEmpty() || (bool) track.getProperty (ids::mute, false))
            continue;
        auto copy = project.createCopy();
        clearSolos (copy);
        doc::findById (copy, track.getProperty (ids::id).toString()).setProperty (ids::solo, true, nullptr);
        list.emplace_back (track.getProperty (ids::name).toString(), copy);
    }
    return list;
}

Tick snippetStart (const juce::ValueTree& project)
{
    const auto sections = doc::container (project, ids::SECTIONS);
    for (const auto& s : sections)
        if (s.getProperty (ids::name).toString().containsIgnoreCase ("chorus"))
            return doc::getTick (s, ids::start);
    if (sections.getNumChildren() > 1)
        return doc::getTick (sections.getChild (1), ids::start);
    return 0;
}

Output exportAll (const juce::ValueTree& project, const AssetPool& assets, const juce::File& folder,
                  const Options& options, const Progress& progress)
{
    Output out;
    if (! folder.createDirectory())
    {
        out.message = "Could not make the folder " + folder.getFullPathName() + ".";
        return out;
    }

    struct Job
    {
        juce::String what;
        juce::ValueTree song;
        Tick start = 0, end = -1;
        bool snippet = false;
        bool measure = false;
        bool write = true;
    };
    std::vector<Job> jobs;
    if (options.master || options.report)
        jobs.push_back ({ "master", project, 0, -1, false, true, options.master });
    if (options.instrumental)
        jobs.push_back ({ "instrumental", instrumentalOf (project) });
    if (options.acappella)
        jobs.push_back ({ "a cappella", acappellaOf (project) });
    if (options.stems)
        for (auto& [name, song] : stemsOf (project))
            jobs.push_back ({ "stem - " + name, song });
    if (options.snippet)
    {
        const int seconds = options.snippetSeconds <= 15 ? 15 : options.snippetSeconds >= 60 ? 60 : 30;
        const auto tempo = TempoMap::fromProject (project);
        const Tick start = snippetStart (project);
        jobs.push_back ({ "snippet " + juce::String (seconds) + " s", project, start, start + tempo.secondsToTicks (seconds), true });
    }

    for (size_t j = 0; j < jobs.size(); ++j)
    {
        const auto& job = jobs[j];
        RenderRequest request;
        request.start = job.start;
        request.end = job.end;
        if (job.snippet)
            request.maxTailSeconds = 0.0;
        request.progress = [&] (double p)
        {
            return ! progress || progress (((double) j + p) / (double) jobs.size(), job.what);
        };
        auto rendered = renderProject (job.song, assets, request);
        if (rendered.cancelled)
        {
            out.cancelled = true;
            out.message = "Stopped. " + juce::String (out.files.size()) + " files were written.";
            return out;
        }
        if (job.snippet)
            applyFadeOut (rendered.audio, rendered.sampleRate, 1.0);
        if (job.measure)
            out.loudness = loudness::measure (rendered.audio, rendered.sampleRate);
        if (! job.write)
            continue;
        const auto file = folder.getChildFile (fileNameFor (project, job.what));
        if (const auto r = writeWav24 (rendered.audio, rendered.sampleRate, file); r.failed())
        {
            out.message = r.getErrorMessage();
            return out;
        }
        out.files.add (file);
    }

    if (options.report)
    {
        const auto file = folder.getChildFile (fileNameFor (project, "loudness", ".txt"));
        if (! file.replaceWithText (loudness::report (out.loudness, project.getProperty (ids::title).toString())))
        {
            out.message = "Could not write " + file.getFileName() + ".";
            return out;
        }
        out.files.add (file);
    }

    out.ok = true;
    out.message = "Wrote " + juce::String (out.files.size()) + (out.files.size() == 1 ? " file" : " files") + " to " + folder.getFileName() + ".";
    if (progress)
        progress (1.0, "done");
    return out;
}

juce::Result bounceCycle (const juce::ValueTree& project, const AssetPool& assets, const juce::File& file)
{
    const Tick a = doc::getTick (project, ids::loopStart), b = doc::getTick (project, ids::loopEnd);
    if (b <= a)
        return juce::Result::fail ("Set a cycle range first (drag in the bar ruler, or C).");
    RenderRequest request;
    request.start = a;
    request.end = b;
    request.maxTailSeconds = 0.0;
    return bounceToWav (project, assets, file, request);
}

juce::Result exportMidi (const juce::ValueTree& project, const juce::File& file)
{
    // A plan at one sample per tick gives every note in ticks, exactly as it plays.
    const auto tempo = TempoMap::fromProject (project);
    const double tickRate = 1.0 / tempo.samplesPerTick (1.0);
    ProcessorRegistry registry;
    registry.prepare (tickRate, 64);
    AssetPool none;
    PlanOptions options;
    options.ignoreLoop = true;
    const auto plan = buildPlan (project, none, tickRate, registry, options);
    const auto audible = computeAudible (mixFlagsOf (project));

    juce::MidiFile midi;
    midi.setTicksPerQuarterNote ((int) kTicksPerQuarter);

    juce::MidiMessageSequence conductor;
    auto title = juce::MidiMessage::textMetaEvent (3, project.getProperty (ids::title).toString());
    conductor.addEvent (title, 0);
    conductor.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::llround (60000000.0 / tempo.bpm())), 0);
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (tempo.meter().num, tempo.meter().den), 0);
    midi.addTrack (conductor);

    // Document order, so the file reads like the arrangement.
    std::vector<juce::ValueTree> tracks;
    for (const auto& t : doc::container (project, ids::TRACKS))
        if (t.hasType (ids::TRACK))
            tracks.push_back (t);

    int channel = 1, written = 0;
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const auto& track = tracks[i];
        const auto kind = doc::kindOf (track);
        if ((kind != TrackKind::Midi && kind != TrackKind::Drums) || ! audible[i])
            continue;
        const auto id = track.getProperty (ids::id).toString();
        const TrackPlan* tp = nullptr;
        for (const auto& p : plan->tracks)
            if (p.id == id)
                tp = &p;
        if (tp == nullptr || tp->notes.empty())
            continue;

        const int ch = kind == TrackKind::Drums ? 10 : channel;
        if (kind != TrackKind::Drums && ++channel == 10)
            ++channel;
        channel = juce::jmin (channel, 16);

        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, track.getProperty (ids::name).toString()), 0);
        for (const auto& n : tp->notes)
        {
            const auto velocity = (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (n.velocity * 127.0f));
            const int pitch = juce::jlimit (0, 127, juce::roundToInt (n.pitch));
            seq.addEvent (juce::MidiMessage::noteOn (ch, pitch, velocity), (double) n.start);
            seq.addEvent (juce::MidiMessage::noteOff (ch, pitch), (double) n.end);
        }
        seq.updateMatchedPairs();
        seq.sort();
        midi.addTrack (seq);
        ++written;
    }

    if (written == 0)
        return juce::Result::fail ("There are no instrument or drum machine notes to export.");

    file.deleteFile();
    juce::FileOutputStream stream (file);
    if (! stream.openedOk() || ! midi.writeTo (stream, 1))
        return juce::Result::fail ("Could not write " + file.getFileName() + ".");
    return juce::Result::ok();
}
} // namespace take::deliverables
