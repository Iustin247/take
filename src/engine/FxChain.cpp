#include "engine/FxChain.h"
#include "engine/Dsp.h"

#include <cmath>

namespace take
{
namespace
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;

    float onePoleCoef (double hz, double sr) { return (float) std::exp (-twoPi * hz / sr); }

    // ---- Colour --------------------------------------------------------------------------------------------
    class DriveUnit : public FxUnit
    {
    public:
        explicit DriveUnit (double rate) : sr (rate) {}
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            const float pre = dsp::dbToGain (p[0]);
            const float norm = 1.0f / std::tanh (std::max (1.0f, pre));   // keeps the level about the same
            const float coef = onePoleCoef (800.0 * std::pow (15.0, (double) p[1]), sr);
            const float mix = p[2];
            for (int i = 0; i < n; ++i)
            {
                float* x[2] = { l + i, r + i };
                for (int c = 0; c < 2; ++c)
                {
                    const float dry = *x[c];
                    float wet = std::tanh (dry * pre) * norm;
                    lp[c] = wet + coef * (lp[c] - wet);
                    *x[c] = dry + mix * (lp[c] - dry);
                }
            }
        }

    private:
        double sr;
        float lp[2] {};
    };

    class FilterUnit : public FxUnit
    {
    public:
        explicit FilterUnit (double rate) : sr (rate) {}
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            if (p[0] != lastMode || p[1] != lastCutoff || p[2] != lastRes)
            {
                lastMode = p[0];
                lastCutoff = p[1];
                lastRes = p[2];
                const double q = 0.5 + (double) p[2] * 7.5;
                const double fc = juce::jlimit (20.0, sr * 0.45, (double) p[1]);
                if (p[0] < 0.5f)
                    bq.setLowPass (sr, fc, q);
                else
                    bq.setHighPass (sr, fc, q);
            }
            for (int i = 0; i < n; ++i)
            {
                l[i] = bq.process (0, l[i]);
                r[i] = bq.process (1, r[i]);
            }
        }

    private:
        double sr;
        dsp::Biquad bq;
        float lastMode = -1.0f, lastCutoff = -1.0f, lastRes = -1.0f;
    };

    class LofiUnit : public FxUnit
    {
    public:
        explicit LofiUnit (double rate) : sr (rate) {}
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            const float levels = std::pow (2.0f, std::round (p[0]) - 1.0f);
            const double step = juce::jlimit (1.0, 1.0e9, sr / std::max (1.0f, p[1]));
            const float mix = p[2];
            for (int i = 0; i < n; ++i)
            {
                phase += 1.0;
                if (phase >= step)
                {
                    phase -= step;
                    held[0] = std::round (l[i] * levels) / levels;
                    held[1] = std::round (r[i] * levels) / levels;
                }
                l[i] += mix * (held[0] - l[i]);
                r[i] += mix * (held[1] - r[i]);
            }
        }

    private:
        double sr, phase = 1.0e9;
        float held[2] {};
    };

    // ---- Dynamics ------------------------------------------------------------------------------------------
    class GateUnit : public FxUnit
    {
    public:
        explicit GateUnit (double rate) : sr (rate) {}
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            const float threshold = dsp::dbToGain (p[0]);
            const float closed = dsp::dbToGain (-p[2]);
            const float rel = onePoleCoef (1.0 / std::max (0.005f, p[1]), sr);
            const float att = onePoleCoef (1000.0, sr);
            for (int i = 0; i < n; ++i)
            {
                const float level = std::max (std::abs (l[i]), std::abs (r[i]));
                env = level > env ? level : level + rel * (env - level);
                const float target = env >= threshold ? 1.0f : closed;
                gain = target + (target > gain ? att : rel) * (gain - target);
                l[i] *= gain;
                r[i] *= gain;
            }
        }

    private:
        double sr;
        float env = 0.0f, gain = 1.0f;
    };

    class LimiterUnit : public FxUnit
    {
    public:
        explicit LimiterUnit (double rate) : sr (rate) {}
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            const float in = dsp::dbToGain (p[0]);
            const float ceiling = dsp::dbToGain (p[1]);
            const float rel = onePoleCoef (1.0 / std::max (0.005f, p[2]), sr);
            for (int i = 0; i < n; ++i)
            {
                const float a = l[i] * in, b = r[i] * in;
                const float peak = std::max (std::abs (a), std::abs (b));
                const float need = peak > ceiling ? ceiling / peak : 1.0f;
                gain = need < gain ? need : need + rel * (gain - need);   // instant attack, smooth release
                l[i] = juce::jlimit (-ceiling, ceiling, a * gain);
                r[i] = juce::jlimit (-ceiling, ceiling, b * gain);
            }
        }

    private:
        double sr;
        float gain = 1.0f;
    };

    class CompressorUnit : public FxUnit
    {
    public:
        explicit CompressorUnit (double rate) : att (onePoleCoef (1.0 / 0.005, rate)), rel (onePoleCoef (1.0 / 0.12, rate)) {}
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            const float thr = p[0], ratio = std::max (1.0f, p[1]), makeup = dsp::dbToGain (p[2]);
            for (int i = 0; i < n; ++i)
            {
                const float level = dsp::gainToDb (std::max (std::abs (l[i]), std::abs (r[i])));
                const float over = std::max (0.0f, level - thr);
                const float reduce = over - over / ratio;
                env = reduce + (reduce > env ? att : rel) * (env - reduce);
                const float g = dsp::dbToGain (-env) * makeup;
                l[i] *= g;
                r[i] *= g;
            }
        }

    private:
        float att, rel, env = 0.0f;
    };

    // ---- Movement ------------------------------------------------------------------------------------------
    class ChorusUnit : public FxUnit
    {
    public:
        explicit ChorusUnit (double rate) : sr (rate), line ((size_t) (rate * 0.05) + 4, 0.0f), line2 (line.size(), 0.0f) {}
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            const double inc = (double) p[0] / sr;
            const float depth = p[1] * 0.006f * (float) sr, base = 0.012f * (float) sr, mix = p[2];
            const int size = (int) line.size();
            for (int i = 0; i < n; ++i)
            {
                line[(size_t) w] = l[i];
                line2[(size_t) w] = r[i];
                phase += inc;
                if (phase >= 1.0)
                    phase -= 1.0;
                const float dl = base + depth * std::sin (twoPi * (float) phase);
                const float dr = base + depth * std::sin (twoPi * (float) phase + 1.5708f);
                l[i] += mix * (read (line, w - dl, size) - l[i]);
                r[i] += mix * (read (line2, w - dr, size) - r[i]);
                w = (w + 1) % size;
            }
        }

    private:
        static float read (const std::vector<float>& buf, float pos, int size) noexcept
        {
            while (pos < 0.0f)
                pos += (float) size;
            const int a = (int) pos % size, b = (a + 1) % size;
            const float f = pos - std::floor (pos);
            return buf[(size_t) a] + f * (buf[(size_t) b] - buf[(size_t) a]);
        }
        double sr, phase = 0.0;
        std::vector<float> line, line2;
        int w = 0;
    };

    class TremoloUnit : public FxUnit
    {
    public:
        explicit TremoloUnit (double rate) : sr (rate) {}
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            const double inc = (double) p[0] / sr;
            for (int i = 0; i < n; ++i)
            {
                phase += inc;
                if (phase >= 1.0)
                    phase -= 1.0;
                const float s = std::sin (twoPi * (float) phase);
                const float sq = s >= 0.0f ? 1.0f : -1.0f;
                const float shape = s + p[2] * (sq - s);
                const float g = 1.0f - p[1] * 0.5f * (1.0f - shape);
                l[i] *= g;
                r[i] *= g;
            }
        }

    private:
        double sr, phase = 0.0;
    };

    class PhaserUnit : public FxUnit
    {
    public:
        explicit PhaserUnit (double rate) : sr (rate) {}
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            const double inc = (double) p[0] / sr;
            for (int i = 0; i < n; ++i)
            {
                phase += inc;
                if (phase >= 1.0)
                    phase -= 1.0;
                const float sweep = 0.5f + 0.5f * std::sin (twoPi * (float) phase) * p[1];
                const float fc = 200.0f * std::pow (8.0f, sweep);
                const float t = std::tan (juce::MathConstants<float>::pi * fc / (float) sr);
                const float a = (t - 1.0f) / (t + 1.0f);
                float* x[2] = { l + i, r + i };
                for (int c = 0; c < 2; ++c)
                {
                    float y = *x[c] + fb[c] * p[2];
                    for (auto& s : stages[c])
                    {
                        const float out = a * y + s;
                        s = y - a * out;
                        y = out;
                    }
                    fb[c] = y;
                    *x[c] = 0.5f * (*x[c] + y);
                }
            }
        }

    private:
        double sr, phase = 0.0;
        float stages[2][6] {};
        float fb[2] {};
    };

    // ---- Space ---------------------------------------------------------------------------------------------
    class WidthUnit : public FxUnit
    {
    public:
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            for (int i = 0; i < n; ++i)
            {
                const float m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]) * p[0];
                l[i] = m + s;
                r[i] = m - s;
            }
        }
    };

    class ReverbUnit : public FxUnit
    {
    public:
        explicit ReverbUnit (double rate) { reverb.setSampleRate (rate); }
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            if (p[0] != size || p[1] != damp || p[2] != mix)
            {
                size = p[0];
                damp = p[1];
                mix = p[2];
                juce::Reverb::Parameters rp;
                rp.roomSize = size;
                rp.damping = damp;
                rp.wetLevel = mix;
                rp.dryLevel = 1.0f - mix;
                rp.width = 1.0f;
                reverb.setParameters (rp);
            }
            reverb.processStereo (l, r, n);
        }

    private:
        juce::Reverb reverb;
        float size = -1.0f, damp = -1.0f, mix = -1.0f;
    };

    class EchoUnit : public FxUnit
    {
    public:
        explicit EchoUnit (double rate) : sr (rate), bufL ((size_t) (rate * 2.05) + 4, 0.0f), bufR (bufL.size(), 0.0f) {}
        void process (float* l, float* r, int n, const float* p) noexcept override
        {
            const int size = (int) bufL.size();
            const int d = juce::jlimit (1, size - 2, (int) ((double) p[0] * sr));
            for (int i = 0; i < n; ++i)
            {
                const int rd = (w - d + size) % size;
                const float el = bufL[(size_t) rd], er = bufR[(size_t) rd];
                bufL[(size_t) w] = l[i] + el * p[1];
                bufR[(size_t) w] = r[i] + er * p[1];
                l[i] += el * p[2];
                r[i] += er * p[2];
                w = (w + 1) % size;
            }
        }

    private:
        double sr;
        std::vector<float> bufL, bufR;
        int w = 0;
    };
} // namespace

std::unique_ptr<FxUnit> makeFxUnit (Fx fx, double sr)
{
    switch (fx)
    {
        case Fx::Drive: return std::make_unique<DriveUnit> (sr);
        case Fx::Filter: return std::make_unique<FilterUnit> (sr);
        case Fx::Lofi: return std::make_unique<LofiUnit> (sr);
        case Fx::Gate: return std::make_unique<GateUnit> (sr);
        case Fx::Limiter: return std::make_unique<LimiterUnit> (sr);
        case Fx::Compressor: return std::make_unique<CompressorUnit> (sr);
        case Fx::Chorus: return std::make_unique<ChorusUnit> (sr);
        case Fx::Tremolo: return std::make_unique<TremoloUnit> (sr);
        case Fx::Phaser: return std::make_unique<PhaserUnit> (sr);
        case Fx::Width: return std::make_unique<WidthUnit>();
        case Fx::Reverb: return std::make_unique<ReverbUnit> (sr);
        case Fx::Echo: return std::make_unique<EchoUnit> (sr);
        case Fx::count: break;
    }
    return std::make_unique<WidthUnit>();
}

FxChain::FxChain (const FxLayout& layout, double sr)
    : structure (layout.structureKey())
{
    for (size_t i = 0; i < layout.slots.size() && i < (size_t) kMaxFxSlots; ++i)
    {
        units.push_back (makeFxUnit (layout.slots[i].fx, sr));
        slots[i].fx = layout.slots[i].fx;
    }
    setParams (layout);
}

void FxChain::setParams (const FxLayout& layout) noexcept
{
    for (size_t i = 0; i < layout.slots.size() && i < units.size(); ++i)
    {
        slots[i].on.store (layout.slots[i].on);
        for (size_t k = 0; k < 3; ++k)
            slots[i].p[k].store (layout.slots[i].p[k]);
    }
}

void FxChain::process (float* left, float* right, int n, const float* overrides) noexcept
{
    for (size_t i = 0; i < units.size(); ++i)
    {
        if (! slots[i].on.load())
            continue;
        float p[3];
        for (size_t k = 0; k < 3; ++k)
        {
            const float o = overrides != nullptr ? overrides[i * 3 + k] : std::numeric_limits<float>::quiet_NaN();
            p[k] = std::isnan (o) ? slots[i].p[k].load() : clampFxParam (slots[i].fx, (int) k, o);
        }
        units[i]->process (left, right, n, p);
    }
}
} // namespace take
