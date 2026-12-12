#include "engine/Effects.h"

#include <cmath>

namespace take
{
// ---- Eq3 ----------------------------------------------------------------------------------------------

void Eq3::setGains (float lowDb, float midDb, float highDb) noexcept
{
    lowDb = juce::jlimit (-24.0f, 24.0f, lowDb);
    midDb = juce::jlimit (-24.0f, 24.0f, midDb);
    highDb = juce::jlimit (-24.0f, 24.0f, highDb);
    if (! dirty && lowDb == low && midDb == mid && highDb == high)
        return;

    const bool wasFlat = flat;
    low = lowDb;
    mid = midDb;
    high = highDb;
    flat = low == 0.0f && mid == 0.0f && high == 0.0f;
    bands[0].setLowShelf (sr, 120.0, low);
    bands[1].setPeak (sr, 1000.0, mid, 0.7);
    bands[2].setHighShelf (sr, 8000.0, high);
    if (wasFlat && ! flat)
        for (auto& b : bands)
            b.reset();
    dirty = false;
}

void Eq3::process (float* left, float* right, int n) noexcept
{
    if (flat)
        return;
    for (int i = 0; i < n; ++i)
    {
        float l = left[i], r = right[i];
        for (auto& b : bands)
        {
            l = b.process (0, l);
            r = b.process (1, r);
        }
        left[i] = l;
        right[i] = r;
    }
}

// ---- Compressor ---------------------------------------------------------------------------------------

void Compressor::prepare (double sampleRate) noexcept
{
    attackCoef = (float) std::exp (-1.0 / (0.005 * sampleRate));
    releaseCoef = (float) std::exp (-1.0 / (0.120 * sampleRate));
    envelope = 0.0f;
}

void Compressor::process (float* left, float* right, int n, float thresholdDb) noexcept
{
    thresholdDb = juce::jlimit (-60.0f, 0.0f, thresholdDb);
    const float makeup = -thresholdDb * (1.0f - 1.0f / ratio) * 0.5f;
    float maxReduction = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const float level = juce::jmax (std::abs (left[i]), std::abs (right[i]));
        const float coef = level > envelope ? attackCoef : releaseCoef;
        envelope = level + (envelope - level) * coef;

        const float db = dsp::gainToDb (envelope);
        const float reduction = db > thresholdDb ? (thresholdDb + (db - thresholdDb) / ratio) - db : 0.0f;
        maxReduction = juce::jmin (maxReduction, reduction);
        const float gain = dsp::dbToGain (reduction + makeup);
        left[i] *= gain;
        right[i] *= gain;
    }
    reductionDb = maxReduction;
}

// ---- TempoDelay ---------------------------------------------------------------------------------------

void TempoDelay::process (DelayMemory& memory, float* left, float* right, int n, int delaySamples, float mix, float feedback) noexcept
{
    const int size = memory.size();
    delaySamples = juce::jlimit (1, size - 1, delaySamples);
    feedback = juce::jlimit (0.0f, 0.95f, feedback);
    float* bl = memory.left.data();
    float* br = memory.right.data();

    for (int i = 0; i < n; ++i)
    {
        int readIndex = writeIndex - delaySamples;
        if (readIndex < 0)
            readIndex += size;
        const float dl = bl[readIndex], dr = br[readIndex];
        bl[writeIndex] = left[i] + dl * feedback;
        br[writeIndex] = right[i] + dr * feedback;
        left[i] += dl * mix;
        right[i] += dr * mix;
        if (++writeIndex >= size)
            writeIndex = 0;
    }
}

// ---- EchoBus ------------------------------------------------------------------------------------------

void EchoBus::prepare (double sampleRate, double maxSeconds)
{
    memory = std::make_unique<DelayMemory> ((int) std::ceil (sampleRate * maxSeconds) + 1);
    writeIndex = 0;
    dampL = dampR = 0.0f;
    dampCoef = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 6000.0 / sampleRate));
}

void EchoBus::process (float* left, float* right, int n, int delaySamples) noexcept
{
    if (memory == nullptr)
        return;
    const int size = memory->size();
    delaySamples = juce::jlimit (1, size - 1, delaySamples);
    float* bl = memory->left.data();
    float* br = memory->right.data();

    for (int i = 0; i < n; ++i)
    {
        int readIndex = writeIndex - delaySamples;
        if (readIndex < 0)
            readIndex += size;
        const float dl = bl[readIndex], dr = br[readIndex];
        dampL += dampCoef * (dl - dampL);
        dampR += dampCoef * (dr - dampR);

        // Ping-pong: the input enters on the left, each repeat crosses to the other side.
        const float in = 0.5f * (left[i] + right[i]);
        bl[writeIndex] = in + dampR * feedback;
        br[writeIndex] = dampL * feedback;
        left[i] = dl;
        right[i] = dr;
        if (++writeIndex >= size)
            writeIndex = 0;
    }
}

// ---- ReverbBus ----------------------------------------------------------------------------------------

void ReverbBus::prepare (double sampleRate)
{
    reverb.setSampleRate (sampleRate);
    juce::Reverb::Parameters params;
    params.roomSize = 0.72f;
    params.damping = 0.45f;
    params.wetLevel = 1.0f;
    params.dryLevel = 0.0f;
    params.width = 1.0f;
    params.freezeMode = 0.0f;
    reverb.setParameters (params);
    reverb.reset();
}

// ---- Click --------------------------------------------------------------------------------------------

void Click::trigger (bool accent, double sampleRate) noexcept
{
    phase = 0.0;
    inc = (accent ? 1568.0 : 1046.5) / sampleRate;
    level = accent ? 0.5f : 0.35f;
    decay = (float) std::exp (-1.0 / (0.012 * sampleRate));
}

void Click::render (float* left, float* right, int n) noexcept
{
    if (level < 1.0e-4f)
        return;
    const auto& sine = dsp::SineTable::get();
    for (int i = 0; i < n; ++i)
    {
        const float s = sine (phase) * level;
        phase += inc;
        level *= decay;
        left[i] += s;
        right[i] += s;
    }
}
} // namespace take
