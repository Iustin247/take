#include "engine/Engine.h"
#include "core/Hash.h"
#include "assets/AssetPool.h"
#include "engine/Dsp.h"

#include <cmath>

namespace take
{
Engine::Engine()
{
    prepare (48000.0, 512);
}

Engine::~Engine() = default;

void Engine::prepare (double sampleRate, int maxBlockSize)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlock = juce::jmax (16, maxBlockSize);

    nextPlan.store (nullptr);
    inUsePlan.store (nullptr);
    tryingPlan.store (nullptr);
    current = nullptr;
    plans.clear();
    registry.prepare (sr, maxBlock);

    mainBus.setSize (2, maxBlock);
    reverbBus.setSize (2, maxBlock);
    echoBus.setSize (2, maxBlock);
    mainBus.clear();
    reverbBus.clear();
    echoBus.clear();
    reverb.prepare (sr);
    echo.prepare (sr, 3.0);

    mainSmooth.setTime (0.01, sr);
    mainSmooth.current = mainGain.load();
    for (auto& v : auditionVoices)
        v.kill();
    pos = 0;
    playing = false;
    countInLeft = countInDone = 0;
    playingNow.store (false);
    countingInNow.store (false);
    positionNow.store (0);
}

void Engine::update (const juce::ValueTree& project, const AssetPool& assets, const PlanOptions& options)
{
    auto plan = buildPlan (project, assets, sr, registry, options);
    syncSettings (project);
    auto* raw = plan.get();
    plans.push_back (std::move (plan));
    nextPlan.store (raw);
    collectGarbage();
}

void Engine::syncSettings (const juce::ValueTree& project)
{
    const auto flags = mixFlagsOf (project);
    const auto audible = computeAudible (flags);

    int index = 0;
    for (const auto& track : doc::container (project, ids::TRACKS))
    {
        if (! track.hasType (ids::TRACK))
            continue;
        const bool heard = audible[(size_t) index++];
        auto processor = registry.find (track.getProperty (ids::id).toString());
        if (processor == nullptr)
            continue;

        auto& s = processor->settings;
        s.gainDb.store ((float) (double) track.getProperty (ids::gainDb, 0.0));
        s.pan.store (juce::jlimit (-1.0f, 1.0f, (float) (double) track.getProperty (ids::pan, 0.0)));
        s.audible.store (heard);
        s.eqLow.store ((float) (double) track.getProperty (ids::eqLow, 0.0));
        s.eqMid.store ((float) (double) track.getProperty (ids::eqMid, 0.0));
        s.eqHigh.store ((float) (double) track.getProperty (ids::eqHigh, 0.0));
        s.compOn.store ((bool) track.getProperty (ids::compOn, false));
        s.compThresh.store ((float) (double) track.getProperty (ids::compThresh, -18.0));
        const float delayMix = juce::jlimit (0.0f, 1.0f, (float) (double) track.getProperty (ids::delayMix, 0.0));
        if (delayMix > 0.0f)
            processor->ensureDelayMemory();
        s.delayMix.store (delayMix);
        s.delayFb.store (juce::jlimit (0.0f, 0.95f, (float) (double) track.getProperty (ids::delayFb, 0.35)));
        s.reverbSend.store (juce::jlimit (0.0f, 1.0f, (float) (double) track.getProperty (ids::reverbSend, 0.0)));
        s.echoSend.store (juce::jlimit (0.0f, 1.0f, (float) (double) track.getProperty (ids::echoSend, 0.0)));
        processor->syncPlugins (layoutOf (track));
    }

    reverbReturn.store (dsp::dbToGain ((float) (double) project.getProperty (ids::reverbReturnDb, 0.0)));
    mainGain.store (dsp::dbToGain (juce::jlimit (-120.0f, 12.0f, (float) (double) project.getProperty (ids::mainGainDb, 0.0))));
    echoReturn.store (dsp::dbToGain ((float) (double) project.getProperty (ids::echoReturnDb, 0.0)));
}

void Engine::collectGarbage()
{
    registry.collectGarbage();

    // A plan may go once it is neither the newest nor in use (nor about to be) by the audio thread.
    auto* newest = nextPlan.load();
    auto* inUse = inUsePlan.load();
    auto* trying = tryingPlan.load();
    plans.erase (std::remove_if (plans.begin(), plans.end(),
                                 [&] (const std::unique_ptr<RenderPlan>& p)
                                 { return p.get() != newest && p.get() != inUse && p.get() != trying; }),
                 plans.end());
}

// ---- transport ------------------------------------------------------------------------------------------

void Engine::play (int countInBars)
{
    pendingCountIn.store (juce::jlimit (0, 8, countInBars));
    pendingCommand.store (1);
}

void Engine::stop()
{
    pendingCommand.store (2);
}

void Engine::setPosition (std::int64_t sample)
{
    pendingSeek.store (std::max<std::int64_t> (0, sample));
}

// ---- audio thread ---------------------------------------------------------------------------------------

void Engine::switchPlanIfNew() noexcept
{
    auto* candidate = nextPlan.load();
    if (candidate == current)
        return;

    tryingPlan.store (candidate);
    if (nextPlan.load() == candidate)
    {
        current = candidate;
        inUsePlan.store (candidate);
        if (current != nullptr)
            for (const auto& tp : current->tracks)
                tp.processor->adoptPlan (tp, pos, playing);
    }
    tryingPlan.store (nullptr);
}

void Engine::releaseAllTracks() noexcept
{
    if (current != nullptr)
        for (const auto& tp : current->tracks)
            tp.processor->releaseAll();
}

void Engine::jumpAll (std::int64_t newPosition) noexcept
{
    pos = newPosition;
    if (current != nullptr)
        for (const auto& tp : current->tracks)
            tp.processor->jumpTo (tp, pos);
}

void Engine::handleCommands() noexcept
{
    const auto seek = pendingSeek.exchange (-1);
    if (seek >= 0)
    {
        if (playing)
            jumpAll (seek);
        else
        {
            pos = seek;
            releaseAllTracks();
        }
    }

    const int command = pendingCommand.exchange (0);
    if (command == 1 && ! playing && countInLeft == 0)
    {
        const int bars = pendingCountIn.exchange (0);
        if (bars > 0 && current != nullptr)
        {
            countInLeft = (std::int64_t) std::llround (bars * current->tempo.samplesPerTick (sr) * (double) current->tempo.ticksPerBar());
            countInDone = 0;
        }
        else
        {
            playing = true;
            jumpAll (pos);
        }
    }
    else if (command == 2)
    {
        playing = false;
        countInLeft = 0;
        releaseAllTracks();
    }
}

void Engine::renderTracks (int offset, std::int64_t songPos, int length, bool isPlaying) noexcept
{
    if (current == nullptr || length <= 0)
        return;
    for (const auto& tp : current->tracks)
    {
        if (isPlaying)
            tp.processor->renderPlaying (tp, songPos, offset, length);
        else
            tp.processor->renderStopped (offset, length);
    }
}

void Engine::addBeatClicks (int offset, std::int64_t from, std::int64_t to) noexcept
{
    // Beats are counted from `from`'s timeline: song samples while playing, count-in samples otherwise.
    if (current == nullptr || to <= from)
        return;
    const auto& tempo = current->tempo;
    const Tick beat = tempo.ticksPerBeat();
    Tick k = std::max<Tick> (0, (Tick) std::floor ((double) from / (tempo.samplesPerTick (sr) * (double) beat)) - 1);
    for (;; ++k)
    {
        const auto s = tempo.ticksToSamples (k * beat, sr);
        if (s >= to)
            break;
        if (s >= from && numClicks < (int) clicks.size())
            clicks[(size_t) numClicks++] = { offset + (int) (s - from), (k % tempo.meter().num) == 0 };
    }
}

void Engine::processBlock (float* left, float* right, int n) noexcept
{
    switchPlanIfNew();
    handleCommands();
    handleLiveMidi();

    for (auto* bus : { &mainBus, &reverbBus, &echoBus })
        bus->clear (0, n);
    numClicks = 0;

    if (current == nullptr)
    {
        juce::FloatVectorOperations::clear (left, n);
        juce::FloatVectorOperations::clear (right, n);
        renderAuditions (left, right, n);
        return;
    }

    for (const auto& tp : current->tracks)
        tp.processor->beginBlock (n);

    const std::int64_t blockStart = pos;   // automation is read here
    int done = 0;

    // Count-in: clicks, the transport stays where it is.
    if (countInLeft > 0)
    {
        const int m = (int) std::min<std::int64_t> (countInLeft, n);
        addBeatClicks (0, countInDone, countInDone + m);
        renderTracks (0, pos, m, false);
        countInLeft -= m;
        countInDone += m;
        done = m;
        if (countInLeft == 0)
        {
            playing = true;
            jumpAll (pos);
        }
    }

    while (done < n)
    {
        if (! playing)
        {
            renderTracks (done, pos, n - done, false);
            break;
        }

        auto length = (std::int64_t) (n - done);
        bool wrap = false;
        if (current->loopOn && pos < current->loopEnd && pos + length >= current->loopEnd)
        {
            length = current->loopEnd - pos;
            wrap = true;
        }

        if (length > 0)
        {
            if (liveInputs != nullptr)
                recorder.capture (liveInputs, liveNumInputs, liveOffset + done, (int) length, pos);
            renderTracks (done, pos, (int) length, true);
            if (metronomeOn.load())
                addBeatClicks (done, pos, pos + length);
            done += (int) length;
            pos += length;
        }

        if (wrap)
            jumpAll (current->loopStart);
    }

    // Mix: members into groups, groups and ungrouped tracks into main, sends into the buses.
    const int delaySamples = (int) std::llround (current->tempo.ticksToSamplesExact ((double) kTicksPerQuarter / 2.0, sr));
    for (size_t i = 0; i < current->tracks.size(); ++i)
    {
        const auto& tp = current->tracks[i];
        TrackProcessor::Outputs out { mainBus.getWritePointer (0), mainBus.getWritePointer (1),
                                      reverbBus.getWritePointer (0), reverbBus.getWritePointer (1),
                                      echoBus.getWritePointer (0), echoBus.getWritePointer (1) };
        if (tp.output >= 0)
        {
            auto* group = current->tracks[(size_t) tp.output].processor.get();
            out.left = group->left();
            out.right = group->right();
        }
        tp.processor->finish (tp, blockStart, n, delaySamples, out);
    }

    reverb.process (reverbBus.getWritePointer (0), reverbBus.getWritePointer (1), n);
    const int echoDelay = (int) std::llround (current->tempo.ticksToSamplesExact (kTicksPerQuarter * 0.75, sr));
    echo.process (echoBus.getWritePointer (0), echoBus.getWritePointer (1), n, echoDelay);
    mainBus.addFrom (0, 0, reverbBus, 0, 0, n, reverbReturn.load());
    mainBus.addFrom (1, 0, reverbBus, 1, 0, n, reverbReturn.load());
    mainBus.addFrom (0, 0, echoBus, 0, 0, n, echoReturn.load());
    mainBus.addFrom (1, 0, echoBus, 1, 0, n, echoReturn.load());

    mixMonitors (n);

    // Auditions, then the Main level and meters.
    renderAuditions (mainBus.getWritePointer (0), mainBus.getWritePointer (1), n);
    reverbPeak.store (juce::jmax (reverbBus.getMagnitude (0, 0, n), reverbBus.getMagnitude (1, 0, n)) * reverbReturn.load());
    echoPeak.store (juce::jmax (echoBus.getMagnitude (0, 0, n), echoBus.getMagnitude (1, 0, n)) * echoReturn.load());
    {
        float* l = mainBus.getWritePointer (0);
        float* r = mainBus.getWritePointer (1);
        const float target = mainGain.load();
        float pl = 0.0f, pr = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float g = mainSmooth.next (target);
            l[i] *= g;
            r[i] *= g;
            pl = juce::jmax (pl, std::abs (l[i]));
            pr = juce::jmax (pr, std::abs (r[i]));
        }
        mainPeakLeft.store (pl);
        mainPeakRight.store (pr);
    }

    // Clicks go straight to the output.
    int clickFrom = 0;
    for (int c = 0; c <= numClicks; ++c)
    {
        const int clickTo = c < numClicks ? clicks[(size_t) c].offset : n;
        click.render (mainBus.getWritePointer (0) + clickFrom, mainBus.getWritePointer (1) + clickFrom, clickTo - clickFrom);
        if (c < numClicks)
            click.trigger (clicks[(size_t) c].accent, sr);
        clickFrom = clickTo;
    }

    juce::FloatVectorOperations::copy (left, mainBus.getReadPointer (0), n);
    juce::FloatVectorOperations::copy (right, mainBus.getReadPointer (1), n);
}

void Engine::process (float* const* outputs, int numOutputs, int numSamples) noexcept
{
    float* left = numOutputs > 0 ? outputs[0] : nullptr;
    float* right = numOutputs > 1 ? outputs[1] : nullptr;

    int done = 0;
    while (done < numSamples)
    {
        const int n = juce::jmin (maxBlock, numSamples - done);
        liveOffset = done;
        if (left != nullptr && right != nullptr)
            processBlock (left + done, right + done, n);
        else if (left != nullptr)
        {
            processBlock (left + done, left + done, n);   // mono out: right overwrites left with its own copy
        }
        done += n;
    }

    for (int ch = 2; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputs[ch], numSamples);

    playingNow.store (playing);
    countingInNow.store (countInLeft > 0);
    positionNow.store (pos);
}

void Engine::audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs, float* const* outputs,
                                               int numOutputs, int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    if (deviceRate.load() != sr)
    {
        for (int ch = 0; ch < numOutputs; ++ch)
            if (outputs[ch] != nullptr)
                juce::FloatVectorOperations::clear (outputs[ch], numSamples);
        return;
    }
    processWithInputs (inputs, numInputs, outputs, numOutputs, numSamples);
}

void Engine::processWithInputs (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int numSamples) noexcept
{
    liveInputs = inputs;
    liveNumInputs = numInputs;
    process (outputs, numOutputs, numSamples);
    liveInputs = nullptr;
    liveNumInputs = 0;
}

void Engine::setMonitor (int slot, int firstChannel, int numChannels, float gain, float pan) noexcept
{
    if (slot < 0 || slot >= maxMonitors)
        return;
    auto& m = monitors[(size_t) slot];
    m.gain.store (gain);
    m.pan.store (pan);
    m.num.store (juce::jlimit (1, 2, numChannels));
    m.first.store (firstChannel);
}

void Engine::clearMonitors() noexcept
{
    for (auto& m : monitors)
        m.first.store (-1);
}

void Engine::mixMonitors (int n) noexcept
{
    if (liveInputs == nullptr)
        return;
    float peak = 0.0f;
    for (auto& m : monitors)
    {
        const int first = m.first.load();
        if (first < 0)
            continue;
        const int num = m.num.load();
        float gl = 1.0f, gr = 1.0f;
        dsp::panGains (m.pan.load(), gl, gr);
        const float g = m.gain.load();
        for (int c = 0; c < num; ++c)
        {
            const int ch = first + c;
            if (ch >= liveNumInputs || liveInputs[ch] == nullptr)
                continue;
            const float* in = liveInputs[ch] + liveOffset;
            peak = juce::jmax (peak, juce::FloatVectorOperations::findMaximum (in, n), -juce::FloatVectorOperations::findMinimum (in, n));
            // Mono input goes to both sides; stereo keeps its sides.
            if (num == 1 || c == 0)
                mainBus.addFrom (0, 0, in, n, g * gl);
            if (num == 1 || c == 1)
                mainBus.addFrom (1, 0, in, n, g * gr);
        }
    }
    inputPeak.store (peak);
}

void Engine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    deviceRate.store (device != nullptr ? device->getCurrentSampleRate() : 0.0);
}

bool Engine::audition (const PatchParams& sound, float pitch, float velocity, double seconds)
{
    const auto scope = auditionFifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 < 1)
        return false;
    auto& slot = auditionQueue[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
    slot.params = sound;
    slot.pitch = pitch;
    slot.velocity = velocity;
    slot.length = (std::int64_t) (juce::jlimit (0.01, 10.0, seconds) * sr);
    return true;
}

// ---- live MIDI --------------------------------------------------------------------------------------------

void Engine::setLiveTrack (const juce::String& trackId)
{
    liveDesigner.store (false);
    liveTarget.store (trackId.isEmpty() ? 0 : hashString (hashSeed, trackId));
}

void Engine::setLiveDesigner (const PatchParams& draft)
{
    const int next = 1 - designerDraftIndex.load();
    designerDraft[(size_t) next] = draft;
    designerDraftIndex.store (next);
    liveTarget.store (0);
    liveDesigner.store (true);
}

void Engine::setLiveNone()
{
    liveDesigner.store (false);
    liveTarget.store (0);
}

void Engine::handleLiveMidi() noexcept
{
    // The block's events: everything waiting, then the buffer is spent (nothing carries over).
    liveCount = liveMidi.pop (liveBlock.data(), (int) liveBlock.size());

    // The target, found in this plan (a processor not in it may be gone).
    TrackProcessor* target = nullptr;
    bool stillThere = false;
    const auto hash = liveTarget.load();
    const bool toDesigner = liveDesigner.load();
    if (current != nullptr)
        for (const auto& tp : current->tracks)
        {
            if (hash != 0 && tp.idHash == hash)
                target = tp.processor.get();
            stillThere = stillThere || tp.processor.get() == liveProcessor;
        }
    if (! stillThere)
        liveProcessor = nullptr;

    // A new target: the notes held on the old one are released.
    if (target != liveProcessor || toDesigner != designerNow)
    {
        if (liveProcessor != nullptr)
            liveProcessor->releaseLive();
        if (designerNow)
        {
            for (auto& v : designerVoices)
                v.release();
            designerSustain = false;
            designerSustained.fill (false);
        }
        liveProcessor = target;
        designerNow = toDesigner;
        if (liveProcessor != nullptr)
            liveProcessor->liveExpression (liveBend, liveMod);
    }

    for (int i = 0; i < liveCount; ++i)
    {
        const auto& e = liveBlock[(size_t) i];
        const int status = e.data[0] & 0xf0;
        const bool on = status == 0x90 && e.data[2] > 0;
        const bool off = status == 0x80 || (status == 0x90 && e.data[2] == 0);   // velocity 0 is a note-off
        if (on)
            liveNotesPlayed.fetch_add (1);
        if (status == 0xe0)
            liveBend = (float) (((e.data[2] << 7) | e.data[1]) - 8192) / 8192.0f * 2.0f;   // two semitones
        else if (status == 0xb0 && e.data[1] == 1)
            liveMod = e.data[2] / 127.0f;

        if (designerNow)
            liveToDesigner (e);
        else if (liveProcessor != nullptr)
        {
            if (on)
                liveProcessor->liveNoteOn (e.data[1], e.data[2] / 127.0f);
            else if (off)
                liveProcessor->liveNoteOff (e.data[1]);
            else if (status == 0xb0 && e.data[1] == 64)
                liveProcessor->liveSustain (e.data[2] >= 64);
            else if (status == 0xb0 && e.data[1] == 123)
                liveProcessor->releaseLive();   // all notes off
        }
    }
    if (liveCount > 0 && liveProcessor != nullptr)
        liveProcessor->liveExpression (liveBend, liveMod);
    if (liveCount > 0)
        for (auto& v : designerVoices)
            if (v.isActive())
                v.setLive (liveBend, liveMod);
}

void Engine::liveToDesigner (const LiveEvent& e) noexcept
{
    const int status = e.data[0] & 0xf0;
    const int pitch = e.data[1] & 0x7f;
    const auto uid = 0xde51900000000000ull | (std::uint64_t) pitch;
    if (status == 0x90 && e.data[2] > 0)
    {
        int slot = 0;
        for (int i = 0; i < designerSlots; ++i)
        {
            if (! designerVoices[(size_t) i].isActive() || designerVoices[(size_t) i].uid() == uid)
            {
                slot = i;
                break;
            }
            if (designerVoices[(size_t) i].age() > designerVoices[(size_t) slot].age())
                slot = i;
        }
        designerParams[(size_t) slot] = designerDraft[(size_t) designerDraftIndex.load()];
        Voice::Start s;
        s.params = &designerParams[(size_t) slot];
        s.pitch = (float) pitch;
        s.velocity = e.data[2] / 127.0f;
        s.uid = uid;
        s.endSample = std::numeric_limits<std::int64_t>::max();
        designerVoices[(size_t) slot].start (s, sr);
        designerVoices[(size_t) slot].setLive (liveBend, liveMod);
        designerSustained[(size_t) pitch] = false;
    }
    else if (status == 0x80 || status == 0x90)
    {
        if (designerSustain)
            designerSustained[(size_t) pitch] = true;
        else
            for (auto& v : designerVoices)
                if (v.isActive() && v.uid() == uid)
                    v.release();
    }
    else if (status == 0xb0 && e.data[1] == 64)
    {
        designerSustain = e.data[2] >= 64;
        if (! designerSustain)
            for (int p = 0; p < 128; ++p)
                if (designerSustained[(size_t) p])
                {
                    designerSustained[(size_t) p] = false;
                    for (auto& v : designerVoices)
                        if (v.isActive() && v.uid() == (0xde51900000000000ull | (std::uint64_t) p))
                            v.release();
                }
    }
}

void Engine::renderDesigner (float* left, float* right, int n) noexcept
{
    int held = 0;
    for (auto& v : designerVoices)
        if (v.isActive())
        {
            v.render (left, right, n);
            held += v.isReleased() ? 0 : 1;
        }
    designerHeld.store (held);
}

void Engine::renderAuditions (float* left, float* right, int n) noexcept
{
    renderDesigner (left, right, n);

    // Take new requests.
    {
        const auto scope = auditionFifo.read (auditionFifo.getNumReady());
        auto start = [this] (int index)
        {
            const auto& request = auditionQueue[(size_t) index];
            int slot = 0;
            for (int i = 0; i < auditionSlots; ++i)
            {
                if (! auditionVoices[(size_t) i].isActive())
                {
                    slot = i;
                    break;
                }
                if (auditionVoices[(size_t) i].age() > auditionVoices[(size_t) slot].age())
                    slot = i;
            }
            auditionParams[(size_t) slot] = request.params;
            Voice::Start s;
            s.params = &auditionParams[(size_t) slot];
            s.pitch = request.pitch;
            s.velocity = request.velocity;
            s.uid = 0xa0d1710000000000ull + (std::uint64_t) index;
            auditionVoices[(size_t) slot].start (s, sr);
            auditionLeft[(size_t) slot] = request.length;
        };
        for (int i = 0; i < scope.blockSize1; ++i)
            start (scope.startIndex1 + i);
        for (int i = 0; i < scope.blockSize2; ++i)
            start (scope.startIndex2 + i);
    }

    for (int i = 0; i < auditionSlots; ++i)
    {
        auto& v = auditionVoices[(size_t) i];
        if (! v.isActive())
            continue;
        v.render (left, right, n);
        auditionLeft[(size_t) i] -= n;
        if (auditionLeft[(size_t) i] <= 0)
            v.release();
    }
}

std::vector<TrackProcessor::VoiceInfo> Engine::voicesOf (const juce::String& trackId) const
{
    if (auto p = registry.find (trackId))
        return p->voiceSnapshot();
    return {};
}
} // namespace take
