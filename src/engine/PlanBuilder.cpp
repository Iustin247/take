#include "engine/PlanBuilder.h"
#include "assets/AssetPool.h"
#include "core/Comp.h"
#include "core/Hash.h"
#include "core/Pattern.h"
#include "engine/Dsp.h"
#include "engine/TrackProcessor.h"

#include <algorithm>

namespace take
{
namespace
{
    constexpr Tick drumHitTicks = kTicksPerSixteenth / 2;

    struct DefaultRow
    {
        int pitch;
        const char* name;
        const char* sound;
    };

    const DefaultRow defaultRows[] = { { 36, "Kick", "Round Kick" }, { 37, "Rim", "Wood Rim" }, { 42, "Hat", "Tight Hat" } };

    // Which pad a drum note plays: a pad with that pitch, keys from 36 up, then General MIDI.
    int rowForPitch (const TrackPlan& tp, int pitch)
    {
        for (int r = 0; r < tp.numRows; ++r)
            if (tp.rowPitch[(size_t) r] == pitch)
                return r;
        if (pitch >= 36 && pitch < 36 + tp.numRows)
            return pitch - 36;
        switch (pitch)
        {
            case 35: case 36: return 0;
            case 37: case 38: case 39: case 40: return juce::jmin (1, tp.numRows - 1);
            case 42: case 44: case 46: return juce::jmin (2, tp.numRows - 1);
            default: return -1;
        }
    }

    void addMidiRegion (const juce::ValueTree& clip, const TempoMap& tempo, double sr, TrackPlan& tp)
    {
        const Tick start = doc::getTick (clip, ids::start);
        const Tick length = doc::getTick (clip, ids::length);
        const Tick offset = doc::getTick (clip, ids::offset);
        const Tick regionEnd = start + length;
        const int transpose = (int) clip.getProperty (ids::transpose, 0);
        const double velScale = juce::jlimit (0.0, 2.0, (double) clip.getProperty (ids::velScale, 1.0));
        const auto clipId = clip.getProperty (ids::id).toString();

        // A comp plays each part's notes from its own take.
        auto parts = comp::segments (clip);
        if (parts.empty())
            parts.push_back ({ doc::activeTake (clip).getProperty (ids::id).toString(), offset, offset + length });

        for (const auto& part : parts)
        for (const auto& take : clip)
        {
        if (! take.hasType (ids::TAKE) || take.getProperty (ids::id).toString() != part.take)
            continue;
        for (const auto& note : take)
        {
            if (! note.hasType (ids::NOTE))
                continue;
            const Tick t = doc::getTick (note, ids::t);
            if (t < offset || t >= offset + length || t < part.start || t >= part.end)
                continue;

            const Tick onset = start + (t - offset);
            const Tick off = std::min (onset + std::max<Tick> (1, doc::getTick (note, ids::d, 1)), regionEnd);
            int pitch = juce::jlimit (0, 127, (int) note.getProperty (ids::p, 60) + transpose);
            int row = 0;
            if (tp.kind == TrackKind::Drums)
            {
                row = rowForPitch (tp, pitch);
                if (row < 0)
                    continue;
                pitch = tp.rowPitch[(size_t) row];
            }

            NoteEvent e;
            e.start = tempo.ticksToSamples (onset, sr);
            e.end = std::max (e.start + 1, tempo.ticksToSamples (off, sr));
            e.uid = hashString (hashString (hashSeed, clipId), note.getProperty (ids::id).toString());
            e.pitch = (float) pitch;
            e.velocity = (float) juce::jlimit (1.0, 127.0, (double) (int) note.getProperty (ids::v, 100) * velScale) / 127.0f;
            e.row = row;
            tp.notes.push_back (e);
        }
        }
    }

    void addPatternRegion (const juce::ValueTree& project, const juce::ValueTree& clip, const TempoMap& tempo, double sr, TrackPlan& tp)
    {
        const Tick start = doc::getTick (clip, ids::start);
        const Tick length = doc::getTick (clip, ids::length);
        const Tick offset = doc::getTick (clip, ids::offset);
        const auto clipId = clip.getProperty (ids::id).toString();
        const Tick bar = tempo.ticksPerBar();
        const int stepsPerBar = (int) (bar / kTicksPerSixteenth);

        juce::StringArray patternIds;
        patternIds.addTokens (clip.getProperty (ids::pattern).toString(), ",", {});
        patternIds.trim();
        patternIds.removeEmptyStrings();
        if (patternIds.isEmpty())
            return;

        std::vector<PatternData> patterns;
        for (const auto& id : patternIds)
        {
            const auto node = doc::findById (project, id);
            patterns.push_back (node.hasType (ids::PATTERN) ? patternFromTree (node) : PatternData());
        }

        const Tick contentZero = start - offset;   // song position of the content's first bar
        std::vector<StepHit> hits;
        for (Tick k = offset / bar; k * bar < offset + length; ++k)
        {
            hits.clear();
            const auto seed = hashMix (hashString (hashSeed, clipId), (std::uint64_t) k);
            expandPatternBar (patterns[(size_t) (k % (Tick) patterns.size())], contentZero + k * bar, stepsPerBar, seed, hits);

            for (const auto& h : hits)
            {
                if (h.t < start || h.t >= start + length || h.row >= tp.numRows)
                    continue;
                NoteEvent e;
                e.start = tempo.ticksToSamples (h.t, sr);
                e.end = std::max (e.start + 1, tempo.ticksToSamples (std::min (h.t + drumHitTicks, start + length), sr));
                e.uid = hashMix (hashMix (seed, (std::uint64_t) h.row), (std::uint64_t) h.t);
                e.pitch = (float) tp.rowPitch[(size_t) h.row];
                e.velocity = (float) h.velocity / 127.0f;
                e.row = h.row;
                tp.notes.push_back (e);
            }
        }
    }

    // One audio region, or each part of its comp (spec section 6: joins crossfade over 8 ms).
    void addAudioRegion (const juce::ValueTree& clip, const AssetPool& assets, const TempoMap& tempo, double sr,
                         TrackPlan& tp, RenderPlan& plan)
    {
        const Tick start = doc::getTick (clip, ids::start);
        const Tick length = doc::getTick (clip, ids::length);
        const Tick offset = doc::getTick (clip, ids::offset);
        const std::int64_t regionStart = tempo.ticksToSamples (start, sr);
        const std::int64_t regionEnd = tempo.ticksToSamples (start + length, sr);
        if (regionEnd <= regionStart)
            return;

        auto parts = comp::segments (clip);
        if (parts.empty())
            parts.push_back ({ doc::activeTake (clip).getProperty (ids::id).toString(), offset, offset + length });

        const auto half = (std::int64_t) std::llround (comp::joinSeconds * 0.5 * sr);
        const float gain = dsp::dbToGain ((float) (double) clip.getProperty (ids::gainDb, 0.0));
        const double fadeIn = juce::jmax (0.0, (double) clip.getProperty (ids::fadeIn, 0.0));
        const double fadeOut = juce::jmax (0.0, (double) clip.getProperty (ids::fadeOut, 0.0));
        const auto inCurve = fadeCurveFromString (clip.getProperty (ids::fadeInCurve).toString());
        const auto outCurve = fadeCurveFromString (clip.getProperty (ids::fadeOutCurve).toString());

        for (const auto& part : parts)
        {
            const Tick a = std::max (part.start, offset), b = std::min (part.end, offset + length);
            if (b <= a)
                continue;
            juce::ValueTree take;
            for (const auto& child : clip)
                if (child.hasType (ids::TAKE) && child.getProperty (ids::id).toString() == part.take)
                    take = child;
            const auto asset = assets.get (take.getProperty (ids::asset).toString());
            if (asset == nullptr || asset->numSamples() == 0)
                continue;

            const bool first = a <= offset, last = b >= offset + length;
            AudioRegionPlan r;
            r.start = first ? regionStart : tempo.ticksToSamples (start + (a - offset), sr) - half;
            r.end = last ? regionEnd : tempo.ticksToSamples (start + (b - offset), sr) + half;
            r.asset = asset.get();
            // Song sample r.start plays content position (r.start - content zero).
            const double contentSeconds = (double) (r.start - regionStart) / sr + tempo.ticksToSeconds ((double) offset);
            r.sourceStart = ((double) take.getProperty (ids::assetOffset, 0.0) + contentSeconds) * asset->sampleRate;
            r.ratio = asset->sampleRate / sr;
            r.gain = gain;
            r.fadeIn = first ? fadeIn : comp::joinSeconds;
            r.fadeInCurve = first ? inCurve : FadeCurve::Sine;
            r.fadeOut = last ? fadeOut : comp::joinSeconds;
            r.fadeOutCurve = last ? outCurve : FadeCurve::Sine;
            r.lengthSeconds = (double) (r.end - r.start) / sr;
            tp.audio.push_back (r);
            plan.assets.push_back (asset);
        }
    }
    // Overlapping audio regions crossfade: equal power over the overlap.
    void crossfadeOverlaps (std::vector<AudioRegionPlan>& regions, double sr)
    {
        for (size_t i = 0; i + 1 < regions.size(); ++i)
        {
            auto& a = regions[i];
            auto& b = regions[i + 1];
            if (b.start >= a.end)
                continue;
            const double overlap = (double) (std::min (a.end, b.end) - b.start) / sr;
            if (overlap > a.fadeOut)
            {
                a.fadeOut = overlap;
                a.fadeOutCurve = FadeCurve::Sine;
            }
            if (overlap > b.fadeIn)
            {
                b.fadeIn = overlap;
                b.fadeInCurve = FadeCurve::Sine;
            }
        }
    }
} // namespace

float AutoLanePlan::valueAt (std::int64_t sample) const noexcept
{
    if (points.empty())
        return 0.0f;
    if (sample <= points.front().first)
        return points.front().second;
    if (sample >= points.back().first)
        return points.back().second;
    auto it = std::upper_bound (points.begin(), points.end(), sample,
                                [] (std::int64_t s, const std::pair<std::int64_t, float>& p) { return s < p.first; });
    const auto& b = *it;
    const auto& a = *(it - 1);
    const double f = (double) (sample - a.first) / (double) std::max<std::int64_t> (1, b.first - a.first);
    return a.second + (float) f * (b.second - a.second);
}

namespace
{
    // Automation lanes: "volume" (dB), "pan", "reverbSend", "echoSend", or "fx:<insert id>:<n>" (a plugin's
    // parameter n in its own units, or a rack's macro n, 0..100).
    void addLanes (const juce::ValueTree& track, const TempoMap& tempo, double sr, TrackPlan& tp)
    {
        const auto layout = layoutOf (track);
        tp.macros = layout.macros;
        for (const auto& s : layout.slots)
            tp.slotFx.push_back (s.fx);

        for (const auto& lane : track.getChildWithName (ids::AUTOMATION))
        {
            if (! lane.hasType (ids::LANE))
                continue;
            const auto param = lane.getProperty (ids::param).toString();
            AutoLanePlan plan;
            float lo = 0.0f, hi = 1.0f;
            Fx fx = Fx::Drive;
            if (param == "volume") { plan.target = AutoLanePlan::Target::Volume; lo = -60.0f; hi = 12.0f; }
            else if (param == "pan") { plan.target = AutoLanePlan::Target::Pan; lo = -1.0f; }
            else if (param == "reverbSend") plan.target = AutoLanePlan::Target::ReverbSend;
            else if (param == "echoSend") plan.target = AutoLanePlan::Target::EchoSend;
            else if (param.startsWith ("fx:"))
            {
                const auto insertId = param.fromFirstOccurrenceOf (":", false, false).upToFirstOccurrenceOf (":", false, false);
                const int n = param.fromLastOccurrenceOf (":", false, false).getIntValue();
                const auto it = std::find (layout.insertIds.begin(), layout.insertIds.end(), insertId);
                if (it == layout.insertIds.end() || n < 0 || n > 2)
                    continue;
                const int insert = (int) (it - layout.insertIds.begin());
                if (layout.isRack[(size_t) insert])
                {
                    plan.target = AutoLanePlan::Target::Macro;
                    plan.insert = insert;
                    plan.macro = n;
                    hi = 100.0f;
                }
                else
                {
                    int slot = -1;
                    for (size_t s = 0; s < layout.slots.size() && slot < 0; ++s)
                        if (layout.slots[s].insert == insert)
                            slot = (int) s;
                    if (slot < 0 || n >= fxInfo (layout.slots[(size_t) slot].fx).numParams)
                        continue;
                    plan.target = AutoLanePlan::Target::FxParam;
                    plan.slot = slot;
                    plan.param = n;
                    fx = layout.slots[(size_t) slot].fx;
                }
            }
            else
                continue;

            for (const auto& point : lane)
            {
                if (! point.hasType (ids::POINT) || plan.points.size() >= 10000)
                    continue;
                const double v = point.getProperty (ids::v, 0.0);
                if (! std::isfinite (v))
                    continue;
                float value = plan.target == AutoLanePlan::Target::FxParam ? clampFxParam (fx, plan.param, (float) v)
                                                                           : juce::jlimit (lo, hi, (float) v);
                plan.points.push_back ({ tempo.ticksToSamples (std::max<Tick> (0, doc::getTick (point, ids::t)), sr), value });
            }
            std::stable_sort (plan.points.begin(), plan.points.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
            if (! plan.points.empty())
                tp.lanes.push_back (std::move (plan));
        }
    }
} // namespace

namespace
{
    // SAMPLER {smode asset rootKey firstKey sampleFrom sampleTo slices attackMs releaseMs oneShot}: times in
    // seconds of the asset. Never trusted: clamped, sorted, capped.
    void readSampler (const juce::ValueTree& node, const AssetPool& assets, RenderPlan& plan, SamplerConfig& c, int restingKey)
    {
        if (! node.hasType (ids::SAMPLER))
            return;
        const auto asset = assets.get (node.getProperty (ids::asset).toString());
        if (asset == nullptr || asset->numSamples() == 0)
            return;
        plan.assets.push_back (asset);
        c.asset = asset.get();
        c.slice = node.getProperty (ids::smode).toString() == "slice";
        c.oneShot = node.getProperty (ids::oneShot, false);
        c.rootKey = juce::jlimit (0, 127, (int) node.getProperty (ids::rootKey, restingKey));
        c.firstKey = juce::jlimit (0, 127, (int) node.getProperty (ids::firstKey, 36));
        const double rate = asset->sampleRate, length = (double) asset->numSamples();
        auto toSamples = [rate, length] (const juce::var& v, double fallback)
        {
            const double s = v.isVoid() ? fallback : (double) v * rate;
            return std::isfinite (s) ? juce::jlimit (0.0, length, s) : fallback;
        };
        c.from = toSamples (node.getProperty (ids::sampleFrom), 0.0);
        c.to = toSamples (node.getProperty (ids::sampleTo), length);
        if (c.to <= c.from)
            c.to = length;
        juce::StringArray tokens;
        tokens.addTokens (node.getProperty (ids::slices).toString(), ",", {});
        std::vector<double> starts;
        for (const auto& tok : tokens)
            if (tok.trim().isNotEmpty())
                if (const double s = toSamples (tok.getDoubleValue(), -1.0); s >= c.from && s < c.to)
                    starts.push_back (s);
        std::sort (starts.begin(), starts.end());
        starts.erase (std::unique (starts.begin(), starts.end()), starts.end());
        c.numSlices = (int) std::min (starts.size(), (size_t) SamplerConfig::maxSlices);
        for (int i = 0; i < c.numSlices; ++i)
            c.slices[(size_t) i] = starts[(size_t) i];
        c.attack = (float) juce::jlimit (0.0, 5.0, (double) node.getProperty (ids::attackMs, 2.0) / 1000.0);
        c.release = (float) juce::jlimit (0.0, 5.0, (double) node.getProperty (ids::releaseMs, 50.0) / 1000.0);
    }
} // namespace

PatchParams soundForPatchId (const juce::ValueTree& project, const juce::String& patchId, const juce::String& fallbackFactory)
{
    if (patchId.isNotEmpty())
    {
        const auto node = doc::findById (project, patchId);
        if (node.hasType (ids::PATCH))
            return patchFromTree (node).p;
    }
    if (const auto* factory = findFactorySound (fallbackFactory))
        return factory->p;
    return defaultPatchParams();
}

PatchParams soundForTrack (const juce::ValueTree& project, const juce::ValueTree& track)
{
    const auto family = doc::familyOf (track);
    const char* fallback = family == Family::Bass ? "Round Bass" : "Felt Keys";
    return soundForPatchId (project, track.getProperty (ids::patch).toString(), fallback);
}

Tick projectEndTick (const juce::ValueTree& project)
{
    Tick end = 0;
    for (const auto& track : doc::container (project, ids::TRACKS))
        for (const auto& clip : track.getChildWithName (ids::CLIPS))
            end = std::max (end, doc::getTick (clip, ids::start) + doc::getTick (clip, ids::length));
    return end;
}

std::vector<MixFlags> mixFlagsOf (const juce::ValueTree& project)
{
    std::vector<MixFlags> flags;
    for (const auto& track : doc::container (project, ids::TRACKS))
    {
        if (! track.hasType (ids::TRACK))
            continue;
        MixFlags f;
        f.id = track.getProperty (ids::id).toString();
        f.group = track.getProperty (ids::group).toString();
        f.isGroup = doc::kindOf (track) == TrackKind::Group;
        f.mute = (bool) track.getProperty (ids::mute, false);
        f.solo = (bool) track.getProperty (ids::solo, false);
        flags.push_back (f);
    }
    return flags;
}

std::unique_ptr<RenderPlan> buildPlan (const juce::ValueTree& project, const AssetPool& assets, double sr,
                                       ProcessorRegistry& registry, const PlanOptions& options)
{
    auto plan = std::make_unique<RenderPlan>();
    plan->sampleRate = sr;
    plan->tempo = TempoMap::fromProject (project);
    const auto& tempo = plan->tempo;

    const Tick loopStart = doc::getTick (project, ids::loopStart);
    const Tick loopEnd = doc::getTick (project, ids::loopEnd);
    plan->loopOn = ! options.ignoreLoop && (bool) project.getProperty (ids::loopOn, false) && loopEnd > loopStart;
    plan->loopStart = tempo.ticksToSamples (loopStart, sr);
    plan->loopEnd = tempo.ticksToSamples (loopEnd, sr);
    plan->songEnd = tempo.ticksToSamples (projectEndTick (project), sr);

    // Members first, then groups, so a group's input is complete before it runs.
    std::vector<juce::ValueTree> order;
    for (const auto& track : doc::container (project, ids::TRACKS))
        if (track.hasType (ids::TRACK) && doc::kindOf (track) != TrackKind::Group)
            order.push_back (track);
    const auto firstGroup = order.size();
    for (const auto& track : doc::container (project, ids::TRACKS))
        if (track.hasType (ids::TRACK) && doc::kindOf (track) == TrackKind::Group)
            order.push_back (track);

    juce::StringArray trackIds;
    for (const auto& track : order)
        trackIds.add (track.getProperty (ids::id).toString());

    plan->tracks.resize (order.size());
    for (size_t i = 0; i < order.size(); ++i)
    {
        const auto& track = order[i];
        auto& tp = plan->tracks[i];
        tp.id = trackIds[(int) i];
        tp.idHash = hashString (hashSeed, tp.id);
        tp.processor = registry.get (tp.id);
        tp.kind = doc::kindOf (track);

        const auto groupId = track.getProperty (ids::group).toString();
        const int groupIndex = groupId.isNotEmpty() ? trackIds.indexOf (groupId) : -1;
        tp.output = (i < firstGroup && groupIndex >= (int) firstGroup) ? groupIndex : -1;

        // Sounds
        if (tp.kind == TrackKind::Drums)
        {
            const auto rows = track.getChildWithName (ids::ROWS);
            tp.numRows = 0;
            for (const auto& row : rows)
            {
                if (! row.hasType (ids::ROW) || tp.numRows >= kMaxRows)
                    continue;
                const auto r = (size_t) tp.numRows++;
                tp.rowPitch[r] = juce::jlimit (0, 127, (int) row.getProperty (ids::pitch, 36 + (int) r));
                tp.params[r] = soundForPatchId (project, row.getProperty (ids::patch).toString(),
                                                r < 3 ? defaultRows[r].sound : "Round Kick");
            }
            if (tp.numRows == 0)
            {
                tp.numRows = 3;
                for (size_t r = 0; r < 3; ++r)
                {
                    tp.rowPitch[r] = defaultRows[r].pitch;
                    tp.params[r] = findFactorySound (defaultRows[r].sound)->p;
                }
            }
        }
        else
        {
            tp.numRows = 1;
            tp.params[0] = soundForTrack (project, track);
            tp.rowPitch[0] = 60;
        }

        addLanes (track, tempo, sr, tp);

        // Samplers: the track's own (instrument tracks), or one per drum pad.
        if (tp.kind == TrackKind::Midi)
            readSampler (track.getChildWithName (ids::SAMPLER), assets, *plan, tp.samplers[0], 60);
        else if (tp.kind == TrackKind::Drums)
        {
            int r = 0;
            for (const auto& row : track.getChildWithName (ids::ROWS))
                if (row.hasType (ids::ROW) && r < tp.numRows)
                {
                    readSampler (row.getChildWithName (ids::SAMPLER), assets, *plan, tp.samplers[(size_t) r], tp.rowPitch[(size_t) r]);
                    ++r;
                }
        }

        // Regions
        auto addRegion = [&] (const juce::ValueTree& clip, TrackPlan& target)
        {
            if (! clip.hasType (ids::CLIP) || (bool) clip.getProperty (ids::mute, false))
                return;
            if (target.kind == TrackKind::Audio)
                addAudioRegion (clip, assets, tempo, sr, target, *plan);
            else if (target.kind == TrackKind::Drums && clip.getProperty (ids::pattern).toString().isNotEmpty())
                addPatternRegion (project, clip, tempo, sr, target);
            else if (target.kind != TrackKind::Group)
                addMidiRegion (clip, tempo, sr, target);
        };
        auto finish = [sr] (TrackPlan& target)
        {
            std::stable_sort (target.notes.begin(), target.notes.end(),
                              [] (const NoteEvent& a, const NoteEvent& b) { return a.start < b.start; });
            target.notesByUid.resize (target.notes.size());
            for (size_t n = 0; n < target.notes.size(); ++n)
            {
                target.notesByUid[n] = (std::uint32_t) n;
                target.longestNote = std::max (target.longestNote, target.notes[n].end - target.notes[n].start);
            }
            std::sort (target.notesByUid.begin(), target.notesByUid.end(),
                       [&target] (std::uint32_t a, std::uint32_t b) { return target.notes[a].uid < target.notes[b].uid; });
            std::stable_sort (target.audio.begin(), target.audio.end(),
                              [] (const AudioRegionPlan& a, const AudioRegionPlan& b) { return a.start < b.start; });
            crossfadeOverlaps (target.audio, sr);
        };

        for (const auto& clip : track.getChildWithName (ids::CLIPS))
            addRegion (clip, tp);
        finish (tp);

        // Live grid loops: the same sounds, the content starting at 0.
        for (const auto& cell : track.getChildWithName (ids::CELLS))
        {
            if (! cell.hasType (ids::CLIP) || tp.kind == TrackKind::Group || tp.cells.size() >= 64)
                continue;
            TrackPlan cp;
            cp.kind = tp.kind;
            cp.numRows = tp.numRows;
            cp.params = tp.params;
            cp.rowPitch = tp.rowPitch;
            cp.samplers = tp.samplers;
            auto atZero = cell.createCopy();
            atZero.setProperty (ids::start, 0, nullptr);
            atZero.setProperty (ids::mute, false, nullptr);
            addRegion (atZero, cp);
            finish (cp);
            tp.cellLength.push_back (std::max<std::int64_t> (1, tempo.ticksToSamples (std::max<Tick> (kTicksPerSixteenth, doc::getTick (cell, ids::length)), sr)));
            tp.cellScene.push_back (juce::jlimit (0, 63, (int) cell.getProperty (ids::scene, 0)));
            tp.cells.push_back (std::move (cp));
        }
    }

    registry.retainOnly (trackIds);
    return plan;
}
} // namespace take
