#include "engine/TrackProcessor.h"
#include "assets/AssetPool.h"

#include <algorithm>

namespace take
{
// ---- Plan helpers ---------------------------------------------------------------------------------------

const NoteEvent* TrackPlan::findNote (std::uint64_t uid) const noexcept
{
    const auto it = std::lower_bound (notesByUid.begin(), notesByUid.end(), uid,
                                      [this] (std::uint32_t index, std::uint64_t u) { return notes[index].uid < u; });
    if (it != notesByUid.end() && notes[*it].uid == uid)
        return &notes[*it];
    return nullptr;
}

std::vector<bool> computeAudible (const std::vector<MixFlags>& tracks)
{
    auto find = [&] (const juce::String& id) -> const MixFlags*
    {
        for (const auto& t : tracks)
            if (t.id == id)
                return &t;
        return nullptr;
    };

    bool anySolo = false;
    for (const auto& t : tracks)
        anySolo = anySolo || t.solo;

    std::vector<bool> audible;
    audible.reserve (tracks.size());
    for (const auto& t : tracks)
    {
        const auto* group = t.group.isNotEmpty() ? find (t.group) : nullptr;
        if (group != nullptr && ! group->isGroup)
            group = nullptr;

        const bool muted = t.mute || (group != nullptr && group->mute);
        bool soloed = t.solo || (group != nullptr && group->solo);
        if (t.isGroup && ! soloed)
            for (const auto& other : tracks)
                if (other.group == t.id && other.solo)
                    soloed = true;

        audible.push_back (! muted && (! anySolo || soloed));
    }
    return audible;
}

// ---- TrackProcessor -------------------------------------------------------------------------------------

TrackProcessor::TrackProcessor (double sampleRate, int maxBlockSize)
    : sr (sampleRate), buffer (2, juce::jmax (1, maxBlockSize))
{
    buffer.clear();
    eq.prepare (sr);
    comp.prepare (sr);
    for (auto& v : params)
        v = defaultPatchParams();
    for (auto* s : { &gainSmooth, &panSmooth, &reverbSmooth, &echoSmooth })
        s->setTime (0.01, sr);
    gainSmooth.current = 1.0f;
}

void TrackProcessor::ensureDelayMemory()
{
    if (delayStorage == nullptr)
    {
        delayStorage = std::make_unique<DelayMemory> ((int) (sr * 2.0) + 1);
        delayMemory.store (delayStorage.get());
    }
}

TrackProcessor::~TrackProcessor()
{
    delete pendingChain.exchange (nullptr);
    collectGarbage();
    delete activeChain;
}

void TrackProcessor::syncPlugins (const FxLayout& layout)
{
    if (latestChain != nullptr && latestChain->key() == layout.structureKey())
    {
        latestChain->setParams (layout);
        return;
    }
    if (latestChain == nullptr && layout.slots.empty())
        return;
    auto* chain = new FxChain (layout, sr);
    latestChain = chain;
    delete pendingChain.exchange (chain);   // a chain the audio thread never took can go at once
}

void TrackProcessor::collectGarbage()
{
    const auto scope = retiredFifo.read (retiredFifo.getNumReady());
    for (int i = 0; i < scope.blockSize1; ++i)
        delete retired[(size_t) (scope.startIndex1 + i)];
    for (int i = 0; i < scope.blockSize2; ++i)
        delete retired[(size_t) (scope.startIndex2 + i)];
}

void TrackProcessor::beginBlock (int numSamples) noexcept
{
    // A new plugin chain, if one is waiting and the old one can be handed back.
    if (retiredFifo.getFreeSpace() > 0)
        if (auto* next = pendingChain.exchange (nullptr))
        {
            if (activeChain != nullptr)
            {
                const auto scope = retiredFifo.write (1);
                retired[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = activeChain;
            }
            activeChain = next;
        }

    buffer.clear (0, numSamples);
}

bool TrackProcessor::isSounding (std::uint64_t uid) const noexcept
{
    for (const auto& v : voices)
        if (v.isActive() && ! v.isReleased() && v.uid() == uid)
            return true;
    return false;
}

Voice& TrackProcessor::freeVoice() noexcept
{
    for (auto& v : voices)
        if (! v.isActive())
            return v;

    // Steal the quietest released voice, else the oldest.
    Voice* best = nullptr;
    for (auto& v : voices)
        if (v.isReleased() && (best == nullptr || v.loudness() < best->loudness()))
            best = &v;
    if (best != nullptr)
        return *best;

    best = &voices[0];
    for (auto& v : voices)
        if (v.age() > best->age())
            best = &v;
    return *best;
}

void TrackProcessor::startNote (const NoteEvent& e, std::int64_t position) noexcept
{
    juce::ignoreUnused (position);
    Voice::Start s;
    s.params = &params[(size_t) juce::jlimit (0, kMaxRows - 1, e.row)];
    s.pitch = e.pitch;
    s.velocity = e.velocity;
    s.uid = e.uid;
    s.row = e.row;
    s.glideFrom = lastPitch;
    s.endSample = e.end;
    const auto row = (size_t) juce::jlimit (0, kMaxRows - 1, e.row);
    s.sampler = samplers[row].asset != nullptr ? &samplers[row] : nullptr;
    freeVoice().start (s, sr);
    lastPitch = e.pitch;
}

void TrackProcessor::chase (const TrackPlan& plan, std::int64_t position) noexcept
{
    const auto& notes = plan.notes;
    cursor = (size_t) (std::lower_bound (notes.begin(), notes.end(), position,
                                         [] (const NoteEvent& e, std::int64_t p) { return e.start < p; })
                       - notes.begin());

    // Notes that started before the playhead and are still going.
    const auto earliest = position - plan.longestNote;
    for (size_t i = cursor; i-- > 0;)
    {
        const auto& e = notes[i];
        if (e.start < earliest)
            break;
        if (e.end > position && ! isSounding (e.uid))
            startNote (e, position);
    }
}

void TrackProcessor::adoptPlan (const TrackPlan& plan, std::int64_t position, bool playing) noexcept
{
    params = plan.params;
    // A voice playing a sample the new plan no longer holds must stop: that audio may be freed.
    for (auto& v : voices)
        if (v.isActive() && v.playsSample() && samplers[(size_t) juce::jlimit (0, kMaxRows - 1, v.row())].asset != plan.samplers[(size_t) juce::jlimit (0, kMaxRows - 1, v.row())].asset)
            v.kill();
    samplers = plan.samplers;
    liveKind = plan.kind;
    liveRows = plan.numRows;
    liveRowPitch = plan.rowPitch;

    if (! playing)
        return;

    for (auto& v : voices)
    {
        if (! v.isActive() || v.isReleased() || v.isOneShot())
            continue;
        const auto* e = plan.findNote (v.uid());
        if (e == nullptr || e->start > position || e->end <= position)
            v.release();
        else
            v.setEndSample (e->end);
    }

    chase (plan, position);
}

void TrackProcessor::jumpTo (const TrackPlan& plan, std::int64_t position) noexcept
{
    if (activeCell >= 0)
        return;   // a live grid loop keeps its own time
    releaseAll();
    chase (plan, position);
}

void TrackProcessor::releaseAll() noexcept
{
    for (auto& v : voices)
        if ((v.uid() & liveBit) == 0)
            v.release();
}

void TrackProcessor::liveNoteOn (int pitch, float velocity) noexcept
{
    pitch = juce::jlimit (0, 127, pitch);
    int row = 0;
    float playPitch = (float) pitch;
    if (liveKind == TrackKind::Drums)
    {
        row = drumRowForPitch (liveRowPitch, liveRows, pitch);
        if (row < 0)
            return;
        playPitch = (float) liveRowPitch[(size_t) row];
    }
    else if (liveKind != TrackKind::Midi)
        return;
    const auto uid = liveBit | (std::uint64_t) pitch;
    for (auto& v : voices)
        if (v.isActive() && v.uid() == uid)
            v.release();
    sustained[(size_t) pitch] = false;
    Voice::Start s;
    s.params = &params[(size_t) row];
    s.pitch = playPitch;
    s.velocity = velocity;
    s.uid = uid;
    s.row = row;
    s.glideFrom = lastPitch;
    s.endSample = std::numeric_limits<std::int64_t>::max();
    s.sampler = samplers[(size_t) row].asset != nullptr ? &samplers[(size_t) row] : nullptr;
    auto& voice = freeVoice();
    voice.start (s, sr);
    voice.setLive (bend, mod);
    lastPitch = playPitch;
}

void TrackProcessor::liveNoteOff (int pitch) noexcept
{
    pitch = juce::jlimit (0, 127, pitch);
    if (sustainDown)
    {
        sustained[(size_t) pitch] = true;
        return;
    }
    for (auto& v : voices)
        if (v.isActive() && v.uid() == (liveBit | (std::uint64_t) pitch))
            v.release();
}

void TrackProcessor::liveSustain (bool down) noexcept
{
    sustainDown = down;
    if (down)
        return;
    for (int p = 0; p < 128; ++p)
        if (sustained[(size_t) p])
        {
            sustained[(size_t) p] = false;
            liveNoteOff (p);
        }
}

void TrackProcessor::liveExpression (float bendSemitones, float modWheel) noexcept
{
    bend = bendSemitones;
    mod = modWheel;
    for (auto& v : voices)
        if (v.isActive() && (v.uid() & liveBit) != 0)
            v.setLive (bend, mod);
}

void TrackProcessor::releaseLive() noexcept
{
    sustainDown = false;
    sustained.fill (false);
    for (auto& v : voices)
        if (v.isActive() && (v.uid() & liveBit) != 0)
            v.release();
}

int TrackProcessor::liveVoices() const noexcept
{
    int n = 0;
    for (const auto& v : voices)
        n += v.isActive() && ! v.isReleased() && (v.uid() & liveBit) != 0 ? 1 : 0;
    return n;
}

void TrackProcessor::renderVoices (int offset, int length) noexcept
{
    if (length <= 0)
        return;
    float* l = buffer.getWritePointer (0) + offset;
    float* r = buffer.getWritePointer (1) + offset;
    for (auto& v : voices)
        if (v.isActive())
            v.render (l, r, length);
}

void TrackProcessor::renderStopped (int offset, int length) noexcept
{
    renderVoices (offset, length);
}

void TrackProcessor::renderPlaying (const TrackPlan& plan, std::int64_t position, int offset, int length) noexcept
{
    const std::int64_t end = position + length;
    std::int64_t now = position;
    while (now < end)
    {
        const int index = cellIndex.load();
        const auto start = cellStart.load(), stop = cellStop.load();
        const bool valid = index >= 0 && index < (int) plan.cells.size() && start >= 0;
        const bool wantCell = valid && now >= start && (stop < 0 || now < stop);

        if (wantCell != (activeCell >= 0) || (wantCell && (index != activeCell || start != activeStart)))
        {
            releaseAll();
            if (wantCell)
            {
                activeCell = index;
                activeStart = start;
                const auto len = plan.cellLength[(size_t) index];
                chase (plan.cells[(size_t) index], (now - start) % len);
            }
            else
            {
                if (activeCell >= 0 && stop >= 0 && now >= stop)
                    clearCell();   // stopped: the grid shows it
                activeCell = -1;
                chase (plan, now);
            }
        }

        std::int64_t next = end;
        if (valid && start > now)
            next = std::min (next, start);
        if (wantCell && stop >= 0)
            next = std::min (next, stop);

        if (wantCell)
        {
            const auto& cell = plan.cells[(size_t) index];
            const auto len = plan.cellLength[(size_t) index];
            const auto loopPos = (now - start) % len;
            next = std::min (next, now + (len - loopPos));
            renderSegment (cell, loopPos, offset + (int) (now - position), (int) (next - now));
            if (loopPos + (next - now) >= len)
            {
                releaseAll();
                chase (cell, 0);   // the loop starts again
            }
        }
        else
            renderSegment (plan, now, offset + (int) (now - position), (int) (next - now));
        now = next;
    }
}

void TrackProcessor::renderSegment (const TrackPlan& plan, std::int64_t position, int offset, int length) noexcept
{
    if (plan.kind == TrackKind::Audio)
    {
        renderAudio (plan, position, offset, length);
        return;
    }
    if (plan.kind == TrackKind::Group)
        return;

    const auto& notes = plan.notes;
    const std::int64_t end = position + length;
    std::int64_t now = position;

    while (now < end)
    {
        for (auto& v : voices)
            if (v.isActive() && ! v.isReleased() && ! v.isOneShot() && v.endSample() <= now)
                v.release();

        while (cursor < notes.size() && notes[cursor].start <= now)
            startNote (notes[cursor++], now);

        std::int64_t next = end;
        if (cursor < notes.size())
            next = std::min (next, notes[cursor].start);
        for (const auto& v : voices)
            if (v.isActive() && ! v.isReleased() && ! v.isOneShot())
                next = std::min (next, std::max (v.endSample(), now + 1));

        renderVoices (offset + (int) (now - position), (int) (next - now));
        now = next;
    }
}

void TrackProcessor::renderAudio (const TrackPlan& plan, std::int64_t position, int offset, int length) noexcept
{
    float* l = buffer.getWritePointer (0) + offset;
    float* r = buffer.getWritePointer (1) + offset;
    const std::int64_t end = position + length;

    for (const auto& region : plan.audio)
    {
        if (region.end <= position || region.start >= end || region.asset == nullptr)
            continue;

        const auto from = std::max (position, region.start);
        const auto to = std::min (end, region.end);
        const auto* asset = region.asset;
        const bool stereo = asset->numChannels() > 1;

        for (auto s = from; s < to; ++s)
        {
            const auto rel = s - region.start;
            const double src = region.sourceStart + (double) rel * region.ratio;
            const float g = region.gain
                          * (float) regionFadeGain ((double) rel / sr, region.lengthSeconds,
                                                    region.fadeIn, region.fadeInCurve, region.fadeOut, region.fadeOutCurve);
            const auto i = (int) (s - position);
            const float a = asset->sampleAt (0, src) * g;
            l[i] += a;
            r[i] += stereo ? asset->sampleAt (1, src) * g : a;
        }
    }
}

void TrackProcessor::finish (const TrackPlan& plan, std::int64_t songPosition, int n, int delaySamples, const Outputs& out) noexcept
{
    float* l = buffer.getWritePointer (0);
    float* r = buffer.getWritePointer (1);

    eq.setGains (settings.eqLow.load(), settings.eqMid.load(), settings.eqHigh.load());
    eq.process (l, r, n);

    if (settings.compOn.load())
        comp.process (l, r, n, settings.compThresh.load());

    const float mix = settings.delayMix.load();
    if (auto* memory = delayMemory.load(); memory != nullptr && mix > 0.0f)
        delay.process (*memory, l, r, n, delaySamples, mix, settings.delayFb.load());

    // Automation: a lane with points overrides its setting (read at the start of the block).
    float gainDb = settings.gainDb.load(), panValue = settings.pan.load();
    float revValue = settings.reverbSend.load(), echoValue = settings.echoSend.load();
    std::fill (overrides.begin(), overrides.end(), std::numeric_limits<float>::quiet_NaN());
    for (const auto& lane : plan.lanes)
    {
        if (lane.points.empty())
            continue;
        const float v = lane.valueAt (songPosition);
        switch (lane.target)
        {
            case AutoLanePlan::Target::Volume: gainDb = v; break;
            case AutoLanePlan::Target::Pan: panValue = v; break;
            case AutoLanePlan::Target::ReverbSend: revValue = v; break;
            case AutoLanePlan::Target::EchoSend: echoValue = v; break;
            case AutoLanePlan::Target::FxParam:
                if (lane.slot < kMaxFxSlots)
                    overrides[(size_t) (lane.slot * 3 + lane.param)] = v;
                break;
            case AutoLanePlan::Target::Macro:
                // A macro drives everything it moves.
                if (lane.insert < (int) plan.macros.size())
                    for (const auto& mv : plan.macros[(size_t) lane.insert][(size_t) lane.macro])
                        if (mv.slot < (int) plan.slotFx.size())
                            overrides[(size_t) (mv.slot * 3 + mv.param)] = macroValue (fxInfo (plan.slotFx[(size_t) mv.slot]).params[(size_t) mv.param], mv.from, mv.to, v);
                break;
        }
    }

    if (activeChain != nullptr)
        activeChain->process (l, r, n, overrides.data());

    const float gainTarget = settings.audible.load() ? dsp::dbToGain (juce::jlimit (-120.0f, 12.0f, gainDb)) : 0.0f;
    const float panTarget = juce::jlimit (-1.0f, 1.0f, panValue);
    const float revTarget = juce::jlimit (0.0f, 1.0f, revValue);
    const float echoTarget = juce::jlimit (0.0f, 1.0f, echoValue);

    if (! smoothersStarted)
    {
        gainSmooth.current = gainTarget;
        panSmooth.current = panTarget;
        reverbSmooth.current = revTarget;
        echoSmooth.current = echoTarget;
        smoothersStarted = true;
    }

    float peakL = 0.0f, peakR = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float g = gainSmooth.next (gainTarget);
        const float p = panSmooth.next (panTarget);
        if (std::abs (p - panUsed) > 1.0e-5f)
        {
            dsp::panGains (p, panL, panR);
            panUsed = p;
        }
        const float lo = l[i] * g * panL;
        const float ro = r[i] * g * panR;
        out.left[i] += lo;
        out.right[i] += ro;

        const float rs = reverbSmooth.next (revTarget);
        const float es = echoSmooth.next (echoTarget);
        out.reverbLeft[i] += lo * rs;
        out.reverbRight[i] += ro * rs;
        out.echoLeft[i] += lo * es;
        out.echoRight[i] += ro * es;

        peakL = std::max (peakL, std::abs (lo));
        peakR = std::max (peakR, std::abs (ro));
    }
    peakLeft.store (peakL);
    peakRight.store (peakR);
}

std::vector<TrackProcessor::VoiceInfo> TrackProcessor::voiceSnapshot() const
{
    std::vector<VoiceInfo> result;
    for (const auto& v : voices)
        if (v.isActive())
            result.push_back ({ v.uid(), v.isReleased(), v.age() });
    return result;
}

// ---- ProcessorRegistry ----------------------------------------------------------------------------------

void ProcessorRegistry::prepare (double sampleRate, int maxBlockSize)
{
    if (sampleRate != sr || maxBlockSize != maxBlock)
        processors.clear();
    sr = sampleRate;
    maxBlock = maxBlockSize;
}

std::shared_ptr<TrackProcessor> ProcessorRegistry::get (const juce::String& trackId)
{
    auto& slot = processors[trackId];
    if (slot == nullptr)
        slot = std::make_shared<TrackProcessor> (sr, maxBlock);
    return slot;
}

std::shared_ptr<TrackProcessor> ProcessorRegistry::find (const juce::String& trackId) const
{
    const auto it = processors.find (trackId);
    return it != processors.end() ? it->second : nullptr;
}

void ProcessorRegistry::collectGarbage()
{
    for (auto& [id, p] : processors)
        p->collectGarbage();
}

void ProcessorRegistry::retainOnly (const juce::StringArray& trackIds)
{
    for (auto it = processors.begin(); it != processors.end();)
    {
        if (trackIds.contains (it->first))
            ++it;
        else
            it = processors.erase (it);
    }
}
} // namespace take
