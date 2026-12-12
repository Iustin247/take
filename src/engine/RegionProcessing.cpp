#include "engine/RegionProcessing.h"
#include "engine/RenderPlan.h"
#include "core/Doc.h"
#include "core/Paths.h"
#include "core/Project.h"
#include "core/ProjectIO.h"
#include "core/RegionEdits.h"
#include "engine/Analysis.h"
#include "engine/Dsp.h"
#include "engine/OfflineRenderer.h"
#include "engine/Stretch.h"

namespace take::processing
{
namespace
{
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

    Result fail (const juce::String& message)
    {
        Result r;
        r.message = message;
        return r;
    }

    bool isAudioRegion (const juce::ValueTree& clip) { return doc::kindOf (doc::trackOf (clip)) == TrackKind::Audio; }

    // Writes audio as a new asset of the project and returns its node.
    juce::ValueTree addAudioAsset (Project& project, AssetPool& assets, const juce::AudioBuffer<float>& audio, double sr,
                                   const juce::String& baseName, juce::String& error)
    {
        const auto folder = audioFolder (project);
        auto safe = juce::File::createLegalFileName (baseName).trim();
        if (safe.isEmpty())
            safe = "Audio";
        const auto file = folder.getNonexistentChildFile (safe, ".wav", false);
        if (const auto written = writeWav24 (audio, sr, file); written.failed())
        {
            error = written.getErrorMessage();
            return {};
        }
        auto asset = doc::addAsset (project, file.getFileName(), audio.getNumChannels(), sr, audio.getNumSamples());
        juce::AudioBuffer<float> copy (audio);
        assets.add (AssetPool::fromBuffer (idOf (asset), std::move (copy), sr));
        return asset;
    }
} // namespace

juce::File audioFolder (Project& project)
{
    auto folder = project.audioFolder();
    if (folder == juce::File())
    {
        folder = paths::unsavedAudioDir().getChildFile (juce::Uuid().toDashedString());
        project.setAudioFolder (folder);
    }
    folder.createDirectory();
    return folder;
}

juce::AudioBuffer<float> regionAudio (const Project& project, const AssetPool& assets, const juce::ValueTree& clip, double& sr)
{
    const auto take = doc::activeTake (clip);
    const auto asset = assets.get (take.getProperty (ids::asset).toString());
    if (asset == nullptr)
        return {};

    const auto tempo = project.tempo();
    sr = asset->sampleRate;
    const double start = (double) take.getProperty (ids::assetOffset, 0.0) + tempo.ticksToSeconds ((double) doc::getTick (clip, ids::offset));
    const double length = tempo.ticksToSeconds ((double) doc::getTick (clip, ids::length));
    const auto first = (std::int64_t) std::llround (start * sr);
    const int count = juce::jmax (1, (int) std::llround (length * sr));

    juce::AudioBuffer<float> out (asset->numChannels(), count);
    for (int ch = 0; ch < asset->numChannels(); ++ch)
        for (int i = 0; i < count; ++i)
            out.setSample (ch, i, asset->sampleAt (ch, (double) (first + i)));
    return out;
}

Result processRegion (Project& project, AssetPool& assets, juce::ValueTree clip, const juce::String& label,
                      const AudioFn& fn, double lengthRatio)
{
    if (! clip.hasType (ids::CLIP) || ! isAudioRegion (clip))
        return fail ("This works on audio regions.");
    if (doc::isRegionLocked (clip))
        return fail ("The region is locked.");

    double sr = 48000.0;
    const auto source = regionAudio (project, assets, clip, sr);
    if (source.getNumSamples() <= 1)
        return fail ("The region's audio is missing.");

    const auto processed = fn (source, sr);
    juce::String error;
    const auto asset = addAudioAsset (project, assets, processed, sr, clip.getProperty (ids::name).toString() + " " + label, error);
    if (! asset.isValid())
        return fail (error);

    // The new take starts at the region's start: cancel the region's own offset.
    const auto tempo = project.tempo();
    auto take = doc::addTake (project, clip, label, "processed");
    take.setProperty (ids::asset, idOf (asset), project.um());
    take.setProperty (ids::assetOffset, -tempo.ticksToSeconds ((double) doc::getTick (clip, ids::offset)), project.um());

    if (std::abs (lengthRatio - 1.0) > 1.0e-9)
        clip.setProperty (ids::length, (juce::int64) std::max<Tick> (edits::minRegionLength,
                                                                     (Tick) std::llround ((double) doc::getTick (clip, ids::length) * lengthRatio)),
                          project.um());

    Result r;
    r.ok = true;
    r.message = "Made a new take, \"" + label + "\". The original take is kept.";
    r.made.add (idOf (take));
    return r;
}

Result reverse (Project& p, AssetPool& a, juce::ValueTree clip)
{
    return processRegion (p, a, clip, "reversed", [] (const juce::AudioBuffer<float>& in, double) { return stretch::reversed (in); });
}

Result changeSpeed (Project& p, AssetPool& a, juce::ValueTree clip, double speed, bool keepPitch)
{
    speed = juce::jlimit (0.25, 4.0, speed);
    const double ratio = 1.0 / speed;
    const auto label = juce::String (juce::roundToInt (speed * 100)) + "% speed" + (keepPitch ? "" : ", tape");
    return processRegion (p, a, clip, label, [ratio, keepPitch] (const juce::AudioBuffer<float>& in, double sr)
    {
        return keepPitch ? stretch::timeStretch (in, ratio, sr) : stretch::resample (in, ratio);
    }, ratio);
}

Result pitchShift (Project& p, AssetPool& a, juce::ValueTree clip, double semitones)
{
    const auto label = (semitones > 0 ? "+" : "") + juce::String (semitones, semitones == std::floor (semitones) ? 0 : 1) + " semitones";
    return processRegion (p, a, clip, label, [semitones] (const juce::AudioBuffer<float>& in, double sr)
    {
        return stretch::pitchShift (in, semitones, sr);
    });
}

Result matchTempo (Project& p, AssetPool& a, juce::ValueTree clip, double fromBpm, double toBpm)
{
    if (fromBpm <= 0.0 || toBpm <= 0.0)
        return fail ("The region's tempo is not known.");
    const double ratio = fromBpm / toBpm;
    return processRegion (p, a, clip, "at " + juce::String (toBpm, 1) + " BPM", [ratio] (const juce::AudioBuffer<float>& in, double sr)
    {
        return stretch::timeStretch (in, ratio, sr);
    }, ratio);
}

Result normalize (Project& project, AssetPool& assets, juce::ValueTree clip)
{
    if (! isAudioRegion (clip) || doc::isRegionLocked (clip))
        return fail ("Normalize works on unlocked audio regions.");
    double sr = 48000.0;
    const float peak = analysis::peak (regionAudio (project, assets, clip, sr));
    if (peak <= 0.0f)
        return fail ("The region is silent.");
    const double gain = std::round ((-1.0 - dsp::gainToDb (peak)) * 100.0) / 100.0;
    clip.setProperty (ids::gainDb, juce::jlimit (-60.0, 24.0, gain), project.um());
    Result r;
    r.ok = true;
    r.message = "Region gain set to " + juce::String (gain, 1) + " dB, so its peak is -1 dBFS.";
    return r;
}

double detectTempo (const Project& project, const AssetPool& assets, const juce::ValueTree& clip)
{
    double sr = 48000.0;
    const auto audio = regionAudio (project, assets, clip, sr);
    return audio.getNumSamples() > 0 ? analysis::tempo (audio, sr) : 0.0;
}

std::vector<Tick> transientTicks (const Project& project, const AssetPool& assets, const juce::ValueTree& clip, double sensitivity)
{
    double sr = 48000.0;
    const auto audio = regionAudio (project, assets, clip, sr);
    const auto tempo = project.tempo();
    const Tick start = doc::getTick (clip, ids::start);
    const double startSeconds = tempo.ticksToSeconds ((double) start);
    std::vector<Tick> ticks;
    for (auto s : analysis::transients (audio, sr, sensitivity))
        ticks.push_back (tempo.secondsToTicks (startSeconds + (double) s / sr));
    return ticks;
}

std::vector<std::pair<Tick, Tick>> silentTicks (const Project& project, const AssetPool& assets, const juce::ValueTree& clip,
                                                double thresholdDb, double minSeconds)
{
    double sr = 48000.0;
    const auto audio = regionAudio (project, assets, clip, sr);
    const auto tempo = project.tempo();
    const double startSeconds = tempo.ticksToSeconds ((double) doc::getTick (clip, ids::start));
    std::vector<std::pair<Tick, Tick>> result;
    for (const auto& r : analysis::silences (audio, sr, thresholdDb, minSeconds))
        result.push_back ({ tempo.secondsToTicks (startSeconds + (double) r.start / sr),
                            tempo.secondsToTicks (startSeconds + (double) r.end / sr) });
    return result;
}

Result splitAtTransients (Project& project, AssetPool& assets, juce::ValueTree clip, double sensitivity)
{
    if (doc::isRegionLocked (clip))
        return fail ("The region is locked.");
    const auto ticks = transientTicks (project, assets, clip, sensitivity);
    Result r;
    juce::StringArray pieces { idOf (clip) };
    for (auto t : ticks)
    {
        // Split whichever piece contains t.
        for (const auto& id : pieces)
        {
            const auto piece = doc::findById (project.state(), id);
            if (t > doc::getTick (piece, ids::start) && t < doc::getTick (piece, ids::start) + doc::getTick (piece, ids::length))
            {
                pieces.addArray (edits::splitRegions (project, { id }, t));
                break;
            }
        }
    }
    r.ok = pieces.size() > 1;
    r.made = pieces;
    r.message = r.ok ? "Split into " + juce::String (pieces.size()) + " regions at the transients." : "No transients were found to split at.";
    return r;
}

Result removeSilence (Project& project, AssetPool& assets, juce::ValueTree clip, double thresholdDb, double minSeconds)
{
    if (doc::isRegionLocked (clip))
        return fail ("The region is locked.");
    const auto silent = silentTicks (project, assets, clip, thresholdDb, minSeconds);
    if (silent.empty())
        return fail ("No silence was found.");

    juce::StringArray pieces { idOf (clip) };
    auto splitAt = [&] (Tick t)
    {
        for (const auto& id : pieces)
        {
            const auto piece = doc::findById (project.state(), id);
            if (t > doc::getTick (piece, ids::start) + edits::minRegionLength
                && t < doc::getTick (piece, ids::start) + doc::getTick (piece, ids::length) - edits::minRegionLength)
            {
                pieces.addArray (edits::splitRegions (project, { id }, t));
                return;
            }
        }
    };
    for (const auto& [a, b] : silent)
    {
        splitAt (a);
        splitAt (b);
    }

    // Delete the pieces that lie inside silence.
    int removed = 0;
    juce::StringArray kept;
    for (const auto& id : pieces)
    {
        const auto piece = doc::findById (project.state(), id);
        const Tick s = doc::getTick (piece, ids::start), e = s + doc::getTick (piece, ids::length);
        bool inside = false;
        for (const auto& [a, b] : silent)
            inside = inside || (s >= a - edits::minRegionLength && e <= b + edits::minRegionLength);
        if (inside)
        {
            edits::deleteRegions (project, { id });
            ++removed;
        }
        else
            kept.add (id);
    }

    Result r;
    r.ok = removed > 0;
    r.made = kept;
    r.message = r.ok ? "Removed " + juce::String (removed) + " silent part" + (removed == 1 ? "." : "s.") : "No silence was long enough to remove.";
    return r;
}

Result sliceToSampler (Project& project, AssetPool& assets, juce::ValueTree clip, bool atTransients, int evenSlices)
{
    if (! clip.hasType (ids::CLIP) || ! isAudioRegion (clip))
        return fail ("This works on audio regions.");
    if (doc::isRegionLocked (clip))
        return fail ("The region is locked.");
    const auto take = doc::activeTake (clip);
    const auto assetId = take.getProperty (ids::asset).toString();
    if (assets.get (assetId) == nullptr)
        return fail ("The region's audio is missing.");

    const auto tempo = project.tempo();
    const Tick start = doc::getTick (clip, ids::start), length = doc::getTick (clip, ids::length), offset = doc::getTick (clip, ids::offset);
    const double assetStart = (double) take.getProperty (ids::assetOffset, 0.0) + tempo.ticksToSeconds ((double) offset);

    // Slice points in ticks from the region's start; the first is always 0.
    std::vector<Tick> points { 0 };
    if (atTransients)
    {
        for (auto t : transientTicks (project, assets, clip, 0.5))
            if (t - start > kTicksPerSixteenth / 4 && t - start < length)
                points.push_back (t - start);
    }
    else
    {
        const int n = juce::jlimit (2, 64, evenSlices);
        for (int k = 1; k < n; ++k)
            points.push_back (length * k / n);
    }
    std::sort (points.begin(), points.end());
    points.erase (std::unique (points.begin(), points.end()), points.end());
    if (points.size() > (size_t) SamplerConfig::maxSlices)
        points.resize ((size_t) SamplerConfig::maxSlices);
    if (points.size() < 2 && atTransients)
        return fail ("TAKE found no transients to slice at. Try even slices.");

    // The new track, after the source, with the same mixer settings (and the region's gain).
    auto source = doc::trackOf (clip);
    const int index = doc::container (project.state(), ids::TRACKS).indexOf (source) + 1;
    auto track = doc::addTrack (project, TrackKind::Midi, doc::familyOf (source), clip.getProperty (ids::name).toString() + " slices", index);
    for (const auto* id : { &ids::pan, &ids::group, &ids::eqLow, &ids::eqMid, &ids::eqHigh, &ids::compOn, &ids::compThresh,
                            &ids::delayMix, &ids::delayFb, &ids::reverbSend, &ids::echoSend })
        track.setProperty (*id, source.getProperty (*id), project.um());
    track.setProperty (ids::gainDb, (double) source.getProperty (ids::gainDb, 0.0) + (double) clip.getProperty (ids::gainDb, 0.0), project.um());

    juce::StringArray starts;
    for (auto t : points)
        starts.add (juce::String (assetStart + tempo.ticksToSeconds ((double) t), 9));
    juce::ValueTree sampler (ids::SAMPLER);
    sampler.setProperty (ids::smode, "slice", nullptr);
    sampler.setProperty (ids::asset, assetId, nullptr);
    sampler.setProperty (ids::firstKey, 36, nullptr);
    sampler.setProperty (ids::sampleFrom, assetStart, nullptr);
    sampler.setProperty (ids::sampleTo, assetStart + tempo.ticksToSeconds ((double) length), nullptr);
    sampler.setProperty (ids::slices, starts.joinIntoString (","), nullptr);
    sampler.setProperty (ids::attackMs, 0.0, nullptr);
    sampler.setProperty (ids::releaseMs, 0.0, nullptr);
    sampler.setProperty (ids::oneShot, false, nullptr);
    track.appendChild (sampler, project.um());

    // A MIDI region that plays the slices in order, exactly where they were.
    auto region = doc::addClip (project, track, start, length, clip.getProperty (ids::name).toString() + " slices");
    auto notes = doc::addTake (project, region, "Slices", "processed");
    for (size_t k = 0; k < points.size(); ++k)
    {
        const Tick end = k + 1 < points.size() ? points[k + 1] : length;
        doc::addNote (project, notes, 36 + (int) k, points[k], end - points[k], 127);
    }

    clip.setProperty (ids::mute, true, project.um());
    Result r;
    r.ok = true;
    r.message = "Sliced \"" + clip.getProperty (ids::name).toString() + "\" into " + juce::String ((int) points.size())
              + " slices on a new sampler track; the original region is muted.";
    r.made.add (idOf (track));
    r.made.add (idOf (region));
    return r;
}

Result bounceRegion (Project& project, AssetPool& assets, juce::ValueTree clip)
{
    if (! clip.hasType (ids::CLIP) || isAudioRegion (clip))
        return fail ("Bounce works on instrument and drum machine regions.");

    // Render a copy of the song where only this region of this track plays.
    auto copy = project.state().createCopy();
    const auto trackId = idOf (doc::trackOf (clip));
    const auto clipId = idOf (clip);
    for (auto track : doc::container (copy, ids::TRACKS))
    {
        const bool mine = idOf (track) == trackId;
        track.setProperty (ids::solo, mine, nullptr);
        track.setProperty (ids::mute, false, nullptr);
        for (auto c : track.getChildWithName (ids::CLIPS))
            c.setProperty (ids::mute, ! (mine && idOf (c) == clipId), nullptr);
    }

    RenderRequest request;
    request.start = doc::getTick (clip, ids::start);
    request.end = request.start + doc::getTick (clip, ids::length);
    request.maxTailSeconds = 0.0;
    const auto rendered = renderProject (copy, assets, request);

    juce::String error;
    const auto name = clip.getProperty (ids::name).toString();
    const auto asset = addAudioAsset (project, assets, rendered.audio, rendered.sampleRate, name + " bounced", error);
    if (! asset.isValid())
        return fail (error);

    const auto sourceTrack = doc::trackOf (clip);
    const int index = doc::container (project.state(), ids::TRACKS).indexOf (sourceTrack) + 1;
    auto track = doc::addTrack (project, TrackKind::Audio, doc::familyOf (sourceTrack) == Family::DrumMachine ? Family::Drums : doc::familyOf (sourceTrack),
                                sourceTrack.getProperty (ids::name).toString() + " (bounced)", index);
    track.setProperty (ids::group, sourceTrack.getProperty (ids::group), project.um());
    auto region = doc::addClip (project, track, doc::getTick (clip, ids::start), doc::getTick (clip, ids::length), name + " (bounced)");
    auto take = doc::addTake (project, region, "Bounce", "processed");
    take.setProperty (ids::asset, idOf (asset), project.um());

    Result r;
    r.ok = true;
    r.made.add (idOf (track));
    r.made.add (idOf (region));
    r.message = "Bounced \"" + name + "\" to a new audio track.";
    return r;
}
} // namespace take::processing
