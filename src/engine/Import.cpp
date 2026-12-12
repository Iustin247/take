#include "engine/Import.h"
#include "core/Project.h"
#include "engine/Analysis.h"
#include "engine/OfflineRenderer.h"
#include "engine/RegionProcessing.h"

namespace take::importing
{
namespace
{
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

    bool hasWord (const juce::String& lower, std::initializer_list<const char*> words)
    {
        for (const auto* w : words)
            if (lower.contains (w))
                return true;
        return false;
    }

    juce::String importAudio (Project& project, AssetPool& assets, const juce::File& file, Tick at, Result& result)
    {
        juce::String error;
        auto decoded = AssetPool::decodeFile ("import", file, error);
        if (decoded == nullptr || decoded->numSamples() == 0)
            return file.getFileName() + ": " + (error.isNotEmpty() ? error : juce::String ("no audio in it")) + ".";

        // A copy inside the project, so the song keeps working if the original moves.
        const auto folder = processing::audioFolder (project);
        const auto copy = folder.getNonexistentChildFile (juce::File::createLegalFileName (file.getFileNameWithoutExtension()), ".wav", false);
        if (const auto written = writeWav24 (decoded->audio, decoded->sampleRate, copy); written.failed())
            return written.getErrorMessage();

        const auto name = trackNameFor (file);
        auto asset = doc::addAsset (project, copy.getFileName(), decoded->numChannels(), decoded->sampleRate, decoded->numSamples());
        assets.add (AssetPool::fromBuffer (idOf (asset), decoded->audio, decoded->sampleRate));

        const auto tempo = project.tempo();
        auto track = doc::addTrack (project, TrackKind::Audio, familyFor (name), name);
        auto clip = doc::addClip (project, track, at, std::max<Tick> (1, tempo.secondsToTicks (decoded->lengthSeconds())), name);
        auto take = doc::addTake (project, clip, "Imported", "imported");
        take.setProperty (ids::asset, idOf (asset), project.um());
        result.tracks.add (idOf (track));
        result.regions.add (idOf (clip));

        const double bpm = analysis::tempo (decoded->audio, decoded->sampleRate);
        if (bpm > 0.0)
            return name + ": about " + juce::String (juce::roundToInt (bpm)) + " BPM (the song is " + juce::String (tempo.bpm(), 0) + " BPM).";
        return name + ": no steady tempo found.";
    }

    juce::String importMidi (Project& project, const juce::File& file, Tick at, Result& result)
    {
        juce::FileInputStream in (file);
        juce::MidiFile midi;
        if (! in.openedOk() || ! midi.readFrom (in))
            return file.getFileName() + ": not a MIDI file TAKE can read.";
        const int ppq = midi.getTimeFormat();
        if (ppq <= 0)
            return file.getFileName() + ": uses SMPTE time, which TAKE does not read.";

        const auto base = trackNameFor (file);
        double fileBpm = 0.0;
        int made = 0;
        for (int t = 0; t < midi.getNumTracks(); ++t)
        {
            const auto* seq = midi.getTrack (t);
            juce::String trackName;
            bool drums = false;
            int notes = 0;
            for (const auto* e : *seq)
            {
                const auto& m = e->message;
                if (m.isTrackNameEvent() && trackName.isEmpty())
                    trackName = m.getTextFromTextMetaEvent().trim();
                if (m.isTempoMetaEvent() && fileBpm == 0.0)
                    fileBpm = 60.0 / juce::jmax (1.0e-6, m.getTempoSecondsPerQuarterNote());
                if (m.isNoteOn())
                {
                    ++notes;
                    drums = drums || m.getChannel() == 10;
                }
            }
            if (notes == 0)
                continue;

            auto copy = *seq;
            copy.updateMatchedPairs();
            auto toTicks = [ppq] (double t) { return (Tick) std::llround (t * (double) kTicksPerQuarter / ppq); };
            Tick last = 0;
            for (const auto* e : copy)
                if (e->message.isNoteOn())
                    last = std::max (last, toTicks (e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() : e->message.getTimeStamp() + ppq / 4));

            const auto name = trackName.isNotEmpty() ? base + " " + trackName : base;
            const auto tempo = project.tempo();
            auto track = doc::addTrack (project, drums ? TrackKind::Drums : TrackKind::Midi,
                                        drums ? Family::DrumMachine : familyFor (name), name);
            const Tick length = std::max (tempo.ticksPerBar(), ((last + tempo.ticksPerBar() - 1) / tempo.ticksPerBar()) * tempo.ticksPerBar());
            auto clip = doc::addClip (project, track, at, length, name);
            auto take = doc::addTake (project, clip, "Imported", "imported");
            for (const auto* e : copy)
            {
                const auto& m = e->message;
                if (! m.isNoteOn())
                    continue;
                const Tick start = toTicks (m.getTimeStamp());
                const Tick end = e->noteOffObject != nullptr ? toTicks (e->noteOffObject->message.getTimeStamp()) : start + kTicksPerSixteenth;
                doc::addNote (project, take, m.getNoteNumber(), start, std::max<Tick> (1, end - start), m.getVelocity());
            }
            result.tracks.add (idOf (track));
            result.regions.add (idOf (clip));
            ++made;
        }
        if (made == 0)
            return base + ": no notes in it.";
        return base + ": " + juce::String (made) + (made == 1 ? " track" : " tracks")
               + (fileBpm > 0.0 ? ", written at " + juce::String (fileBpm, 0) + " BPM." : juce::String ("."));
    }
} // namespace

juce::String trackNameFor (const juce::File& file)
{
    auto name = file.getFileNameWithoutExtension().replaceCharacters ("_-.", "   ").trim();
    while (name.contains ("  "))
        name = name.replace ("  ", " ");
    if (name.isEmpty())
        return "Imported";
    return name.substring (0, 1).toUpperCase() + name.substring (1);
}

Family familyFor (const juce::String& name)
{
    const auto lower = name.toLowerCase();
    if (hasWord (lower, { "vox", "vocal", "voice", "sing", "choir", "harmony", "lead v", "bv" }))
        return Family::Vocals;
    if (hasWord (lower, { "bass", "sub", "808" }))
        return Family::Bass;
    if (hasWord (lower, { "kick", "snare", "drum", "hat", "perc", "tom", "cymbal", "ride", "crash", "clap", "loop", "beat", "overhead", "oh " }))
        return Family::Drums;
    if (hasWord (lower, { "gtr", "guitar", "strum", "acoustic", "electric" }))
        return Family::Guitar;
    return Family::Keys;
}

bool isAudioFile (const juce::File& file)
{
    return file.hasFileExtension ("wav;wave;aif;aiff;flac;mp3;ogg");
}

bool isMidiFile (const juce::File& file)
{
    return file.hasFileExtension ("mid;midi;smf");
}

juce::String wildcard()
{
    return "*.wav;*.wave;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.mid;*.midi";
}

Result importFiles (Project& project, AssetPool& assets, const juce::Array<juce::File>& files, Tick at)
{
    Result result;
    juce::StringArray lines;
    for (const auto& file : files)
    {
        if (isMidiFile (file))
            lines.add (importMidi (project, file, at, result));
        else if (isAudioFile (file))
            lines.add (importAudio (project, assets, file, at, result));
        else
            lines.add (file.getFileName() + ": TAKE imports audio (WAV, AIFF, FLAC, MP3, OGG) and MIDI files.");
    }
    result.message = lines.joinIntoString (" ");
    return result;
}
} // namespace take::importing
