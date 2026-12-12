#include "engine/Synth.h"
#include "assets/AssetPool.h"
#include "engine/Dsp.h"

#include <cmath>

namespace take
{
// ---- Envelope ---------------------------------------------------------------------------------------

void Envelope::start (float attack, float decay, float sustainLevel, float releaseTime, double sampleRate) noexcept
{
    // Exponential segments reach 1% of the way in the given time.
    attackStep = (float) (1.0 / juce::jmax (1.0, attack * sampleRate));
    decayCoef = (float) std::exp (-4.6 / juce::jmax (1.0, decay * sampleRate));
    releaseCoef = (float) std::exp (-4.6 / juce::jmax (1.0, releaseTime * sampleRate));
    sustain = juce::jlimit (0.0f, 1.0f, sustainLevel);
    level = 0.0f;
    stage = Attack;
}

float Envelope::next() noexcept
{
    switch (stage)
    {
        case Off:
            return 0.0f;

        case Attack:
            level += attackStep;
            if (level >= 1.0f)
            {
                level = 1.0f;
                stage = Decay;
            }
            return level;

        case Decay:
            level = sustain + (level - sustain) * decayCoef;
            if (level - sustain < 1.0e-4f)
            {
                level = sustain;
                stage = sustain > 0.0f ? Sustain : Off;
            }
            return level;

        case Sustain:
            return level;

        case Release:
            level *= releaseCoef;
            if (level < 1.0e-4f)
            {
                level = 0.0f;
                stage = Off;
            }
            return level;
    }
    return 0.0f;
}

// ---- Voice ------------------------------------------------------------------------------------------

void Voice::start (const Start& s, double sampleRate) noexcept
{
    if (s.sampler != nullptr && s.sampler->asset != nullptr)
    {
        sr = sampleRate;
        startSample (s);
        return;
    }
    smp = nullptr;
    liveBend = liveMod = 0.0f;
    jassert (s.params != nullptr);
    p = s.params;
    const auto& P = *p;
    sr = sampleRate;
    active = true;
    released = false;
    noteUid = s.uid;
    noteRow = s.row;
    noteEnd = s.endSample;
    ageSamples = 0;
    velocity = juce::jlimit (0.0f, 1.0f, s.velocity);
    rng = Rng32 ((std::uint32_t) (mix64 (s.uid) | 1u));

    const int hit = (int) P[pp::hitPitch];
    oneShot = hit >= 0;
    targetPitch = oneShot ? (float) hit : s.pitch;
    currentPitch = (s.glideFrom >= 0.0f && P[pp::glide] > 0.0f && ! oneShot) ? s.glideFrom : targetPitch;
    glideCoef = P[pp::glide] > 0.0f
                    ? (float) std::exp (-(double) controlInterval * 4.6 / juce::jmax (1.0, P[pp::glide] * sr))
                    : 0.0f;

    const float blend = P[pp::blend];
    const float weights[2] = { juce::jmin (1.0f, 2.0f * (1.0f - blend)), juce::jmin (1.0f, 2.0f * blend) };

    for (int li = 0; li < 2; ++li)
    {
        auto& L = layers[li];
        auto at = [&] (int aParam) { return P[pp::layerParam (li, aParam)]; };

        L.gain = weights[li] * at (pp::aLevel);
        L.on = L.gain > 0.0f;
        L.wave = (Wave) (int) at (pp::aWave);
        L.unison = juce::jlimit (1, maxUnison, (int) at (pp::aUnison));
        L.unisonNorm = 1.0f / std::sqrt ((float) L.unison);
        L.noise = at (pp::aNoise);
        L.tone = at (pp::aTone);
        L.toneL = L.toneR = 0.0f;
        L.drop = at (pp::aDrop);
        L.dropLevel = 1.0f;
        L.dropCoef = (float) std::exp (-(double) controlInterval * 4.6 / juce::jmax (1.0, at (pp::aDropTime) * sr));
        L.octaveSemis = 12.0f * at (pp::aOctave) + (li == 1 ? P[pp::bTune] : 0.0f);

        const float detune = at (pp::aDetune);
        const float spread = at (pp::aSpread);
        for (int u = 0; u < L.unison; ++u)
        {
            const float position = L.unison > 1 ? (2.0f * (float) u / (float) (L.unison - 1) - 1.0f) : 0.0f;
            L.detuneRatio[u] = std::exp2 (detune * position / 1200.0);
            L.phase[u] = u == 0 ? 0.0 : std::fmod (u * 0.6180339887, 1.0);
            dsp::panGains (spread * position, L.panL[u], L.panR[u]);
        }

        const float sustain = oneShot ? 0.0f : at (pp::aSustain);
        L.env.start (at (pp::aAttack), at (pp::aDecay), sustain, at (pp::aRelease), sr);
        if (! L.on)
            L.env.stage = Envelope::Off;
    }

    filterEnv.start (P[pp::fAttack], P[pp::fDecay], P[pp::fSustain], P[pp::fRelease], sr);
    filterMode = (FilterMode) (int) P[pp::filterMode];
    for (auto& ch : svfState)
        ch[0] = ch[1] = 0.0f;

    lfoPhase = 0.0;
    lfoRandom = rng.bipolar();

    if (! layers[0].on && ! layers[1].on)
        active = false;
}

void Voice::release() noexcept
{
    if (! active || oneShot)
        return;
    if (smp != nullptr)
    {
        released = sampleReleasing = true;
        return;
    }
    released = true;
    layers[0].env.release();
    layers[1].env.release();
    filterEnv.release();
}

float Voice::loudness() const noexcept
{
    if (smp != nullptr)
        return sampleEnv * sampleGain;
    return juce::jmax (layers[0].on ? layers[0].env.level * layers[0].gain : 0.0f,
                       layers[1].on ? layers[1].env.level * layers[1].gain : 0.0f);
}

void Voice::updateControl() noexcept
{
    const auto& P = *p;
    const double age = (double) ageSamples / sr;

    if (glideCoef > 0.0f)
        currentPitch = targetPitch + (currentPitch - targetPitch) * glideCoef;

    // LFO
    lfoPhase += (double) P[pp::lfoRate] * controlInterval / sr;
    if (lfoPhase >= 1.0)
    {
        lfoPhase -= std::floor (lfoPhase);
        lfoRandom = rng.bipolar();
    }

    float shape = 0.0f;
    switch ((LfoShape) (int) P[pp::lfoShape])
    {
        case LfoShape::Sine:     shape = dsp::SineTable::get() (lfoPhase); break;
        case LfoShape::Triangle: shape = (float) (1.0 - 4.0 * std::abs (lfoPhase - 0.5)); break;
        case LfoShape::Square:   shape = lfoPhase < 0.5 ? 1.0f : -1.0f; break;
        case LfoShape::Random:   shape = lfoRandom; break;
    }
    const float fade = P[pp::lfoFade] > 0.0f ? (float) juce::jmin (1.0, age / P[pp::lfoFade]) : 1.0f;
    const float depth = P[pp::lfoDepth] * fade;
    const auto target = (LfoTarget) (int) P[pp::lfoTarget];

    const float pitchMod = target == LfoTarget::Pitch ? shape * depth * 2.0f : 0.0f;

    for (auto& L : layers)
    {
        if (! L.on)
            continue;
        // The mod wheel adds a 5.5 Hz vibrato of up to half a semitone.
        const float vibrato = liveMod > 0.0f ? liveMod * 0.5f * dsp::SineTable::get() (age * 5.5) : 0.0f;
        const float semis = currentPitch + L.octaveSemis + L.drop * L.dropLevel + pitchMod + liveBend + vibrato;
        L.dropLevel *= L.dropCoef;
        const double f0 = dsp::midiToHz (semis);
        for (int u = 0; u < L.unison; ++u)
            L.inc[u] = juce::jmin (0.49, f0 * L.detuneRatio[u] / sr);

        L.toneOn = L.tone < 0.999f;
        if (L.toneOn)
        {
            const double fc = juce::jmin (0.45 * sr, f0 * (1.0 + 255.0 * L.tone * L.tone));
            L.toneCoef = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * fc / sr));
        }
    }

    // Filter
    const double octaves = P[pp::fEnvAmount] * filterEnv.level + P[pp::fVelAmount] * velocity
                         + (target == LfoTarget::Filter ? shape * depth * 3.0 : 0.0);
    const double fc = juce::jlimit (20.0, 0.45 * sr, (double) P[pp::cutoff] * std::exp2 (octaves));
    g = std::tan (juce::MathConstants<double>::pi * fc / sr);
    k = 2.0 - 1.96 * P[pp::resonance];
    a1 = 1.0 / (1.0 + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;

    // Level and pan
    const float velGain = (1.0f - P[pp::velSens]) + P[pp::velSens] * velocity;
    const float ampMod = target == LfoTarget::Volume ? 1.0f - depth * 0.5f * (1.0f - shape) : 1.0f;
    const float gain = velGain * ampMod * dsp::dbToGain (P[pp::gainDb]);
    float pl = 1.0f, pr = 1.0f;
    if (target == LfoTarget::Pan)
        dsp::panGains (shape * depth, pl, pr);
    outL = gain * pl;
    outR = gain * pr;
}

float Voice::oscillator (Layer& L, int u) noexcept
{
    const double ph = L.phase[u];
    const double dt = L.inc[u];
    double next = ph + dt;
    if (next >= 1.0)
        next -= 1.0;
    L.phase[u] = next;

    switch (L.wave)
    {
        case Wave::Sine:
            return dsp::SineTable::get() (ph);
        case Wave::Triangle:
            return (float) (1.0 - 4.0 * std::abs (ph - 0.5));
        case Wave::Saw:
            return (float) (2.0 * ph - 1.0) - dsp::polyBlep (ph, dt);
        case Wave::Square:
        {
            double shifted = ph + 0.5;
            if (shifted >= 1.0)
                shifted -= 1.0;
            return (ph < 0.5 ? 1.0f : -1.0f) + dsp::polyBlep (ph, dt) - dsp::polyBlep (shifted, dt);
        }
        case Wave::Felt:
        {
            const auto& s = dsp::SineTable::get();
            return (s (ph) + 0.3f * s (2.0 * ph) + 0.1f * s (3.0 * ph)) * (1.0f / 1.3f);
        }
        case Wave::Noise:
            return rng.bipolar();
    }
    return 0.0f;
}

void Voice::startSample (const Start& s) noexcept
{
    smp = s.sampler;
    const auto& c = *smp;
    noteUid = s.uid;
    noteRow = s.row;
    noteEnd = s.endSample;
    ageSamples = 0;
    released = sampleReleasing = false;
    oneShot = c.oneShot;
    velocity = juce::jlimit (0.0f, 1.0f, s.velocity);
    targetPitch = currentPitch = s.pitch;
    sampleGain = velocity;
    const double assetRate = c.asset->sampleRate;
    if (c.slice)
    {
        const int index = (int) std::lround (s.pitch) - c.firstKey;
        if (index < 0 || index >= c.numSlices)
        {
            active = false;
            return;
        }
        samplePos = c.slices[(size_t) index];
        sampleEnd = index + 1 < c.numSlices ? c.slices[(size_t) index + 1] : c.to;
        sampleInc = assetRate / sr;
    }
    else
    {
        samplePos = c.from;
        sampleEnd = c.to;
        sampleInc = std::exp2 ((s.pitch - (float) c.rootKey) / 12.0) * assetRate / sr;
    }
    sampleBaseInc = sampleInc;
    liveBend = liveMod = 0.0f;
    sampleEnd = std::min (sampleEnd, (double) c.asset->numSamples());
    attackStep = c.attack > 0.0f ? (float) (1.0 / (c.attack * sr)) : 1.0f;
    releaseStep = c.release > 0.0f ? (float) (1.0 / (c.release * sr)) : 1.0f;
    sampleEnv = c.attack > 0.0f ? 0.0f : 1.0f;
    active = samplePos < sampleEnd;
}

void Voice::renderSample (float* left, float* right, int n) noexcept
{
    const auto& asset = *smp->asset;
    const int channels = asset.numChannels();
    if (! smp->slice)
        sampleInc = sampleBaseInc * (liveBend != 0.0f ? std::exp2 (liveBend / 12.0) : 1.0);
    for (int i = 0; i < n && active; ++i)
    {
        if (sampleReleasing)
            sampleEnv -= releaseStep;
        else if (sampleEnv < 1.0f)
            sampleEnv = std::min (1.0f, sampleEnv + attackStep);
        if (sampleEnv <= 0.0f || samplePos >= sampleEnd)
        {
            active = false;
            break;
        }
        const float amp = sampleEnv * sampleGain;
        const float l = asset.sampleAt (0, samplePos);
        const float r = channels > 1 ? asset.sampleAt (1, samplePos) : l;
        left[i] += l * amp;
        right[i] += r * amp;
        samplePos += sampleInc;
        ++ageSamples;
    }
}

void Voice::render (float* left, float* right, int n) noexcept
{
    if (smp != nullptr)
    {
        renderSample (left, right, n);
        return;
    }
    for (int i = 0; i < n && active; ++i)
    {
        if (ageSamples % controlInterval == 0)
            updateControl();

        float l = 0.0f, r = 0.0f;
        for (auto& L : layers)
        {
            if (! L.on)
                continue;
            const float e = L.env.next();
            if (L.env.isOff())
            {
                L.on = false;
                continue;
            }

            float sl = 0.0f, sr2 = 0.0f;
            if (L.wave == Wave::Noise)
            {
                sl = sr2 = rng.bipolar();
            }
            else
            {
                for (int u = 0; u < L.unison; ++u)
                {
                    const float v = oscillator (L, u);
                    sl += v * L.panL[u];
                    sr2 += v * L.panR[u];
                }
                sl *= L.unisonNorm;
                sr2 *= L.unisonNorm;
            }

            if (L.noise > 0.0f)
            {
                const float nz = rng.bipolar();
                sl = sl * (1.0f - L.noise) + nz * L.noise;
                sr2 = sr2 * (1.0f - L.noise) + nz * L.noise;
            }

            if (L.toneOn)
            {
                L.toneL += L.toneCoef * (sl - L.toneL);
                L.toneR += L.toneCoef * (sr2 - L.toneR);
                sl = L.toneL;
                sr2 = L.toneR;
            }

            const float gain = e * L.gain;
            l += sl * gain;
            r += sr2 * gain;
        }

        filterEnv.next();

        // Topology-preserving state variable filter, per channel.
        float in[2] = { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& s = svfState[ch];
            const double v3 = in[ch] - s[1];
            const double v1 = a1 * s[0] + a2 * v3;
            const double v2 = s[1] + a2 * s[0] + a3 * v3;
            s[0] = (float) (2.0 * v1 - s[0]);
            s[1] = (float) (2.0 * v2 - s[1]);
            switch (filterMode)
            {
                case FilterMode::LowPass:  in[ch] = (float) v2; break;
                case FilterMode::HighPass: in[ch] = (float) (in[ch] - k * v1 - v2); break;
                case FilterMode::BandPass: in[ch] = (float) (k * v1); break;
            }
        }

        left[i] += in[0] * outL;
        right[i] += in[1] * outR;
        ++ageSamples;

        if (! layers[0].on && ! layers[1].on)
            active = false;
    }
}
} // namespace take
