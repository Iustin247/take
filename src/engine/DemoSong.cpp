#include "engine/DemoSong.h"
#include "core/Doc.h"
#include "core/Hash.h"
#include "core/Project.h"
#include "core/ProjectIO.h"
#include "engine/Dsp.h"
#include "engine/OfflineRenderer.h"

#include "TakeResources.h"

#include <cmath>

namespace take::demo
{
namespace
{
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    struct RecipeNote
    {
        int pitch;
        Tick t, d;
        float velocity;   // 0..1
    };

    std::vector<RecipeNote> notesOf (const juce::ValueTree& recipe)
    {
        std::vector<RecipeNote> notes;
        for (const auto& n : recipe)
            if (n.hasType (ids::NOTE))
                notes.push_back ({ juce::jlimit (0, 127, (int) n.getProperty (ids::p, 60)), doc::getTick (n, ids::t),
                                   std::max<Tick> (1, doc::getTick (n, ids::d, 240)),
                                   (float) juce::jlimit (1, 127, (int) n.getProperty (ids::v, 100)) / 127.0f });
        std::stable_sort (notes.begin(), notes.end(), [] (const RecipeNote& a, const RecipeNote& b) { return a.t < b.t; });
        return notes;
    }

    // ---- Kit -------------------------------------------------------------------------------------------

    void kitHit (float* out, std::int64_t length, std::int64_t at, int pitch, float vel, double sr, Rng32& rng)
    {
        const bool kick = pitch == 35 || pitch == 36;
        const bool snare = pitch == 37 || pitch == 38 || pitch == 40;
        const double seconds = kick ? 0.5 : snare ? 0.4 : (pitch == 46 ? 0.35 : 0.15);
        const auto n = (std::int64_t) (seconds * sr);

        dsp::Biquad band, high;
        band.setBandPass (sr, 1800.0, 0.9);
        high.setHighPass (sr, 7000.0, 0.7);
        double phase = 0.0;

        for (std::int64_t i = 0; i < n && at + i < length; ++i)
        {
            if (at + i < 0)
                continue;
            const double t = (double) i / sr;
            float s = 0.0f;
            if (kick)
            {
                const double f = 48.0 + 110.0 * std::exp (-t / 0.035);
                phase += f / sr;
                s = (float) (std::sin (twoPi * phase) * std::exp (-t / 0.13))
                  + rng.bipolar() * (float) std::exp (-t / 0.002) * 0.3f;
            }
            else if (snare)
            {
                const float tone = (float) (std::sin (twoPi * 185.0 * t) * std::exp (-t / 0.05) * 0.5);
                const float noise = band.process (0, rng.bipolar()) * (float) std::exp (-t / 0.09) * 2.2f;
                s = tone + noise;
            }
            else
            {
                const double decay = pitch == 46 ? 0.12 : 0.025;
                s = high.process (0, rng.bipolar()) * (float) std::exp (-t / decay) * 0.7f;
            }
            out[at + i] += s * vel;
        }
    }

    // ---- Plucked strings (Karplus-Strong) --------------------------------------------------------------

    void pluck (float* out, std::int64_t length, std::int64_t at, std::int64_t noteLength, int pitch, float vel,
                double sr, Rng32& rng)
    {
        const double f = dsp::midiToHz (pitch);
        const int period = juce::jmax (2, (int) std::lround (sr / f));
        std::vector<float> line ((size_t) period);
        float lp = 0.0f;
        const float brightness = 0.35f + 0.5f * vel;
        for (auto& x : line)
        {
            lp += brightness * (rng.bipolar() - lp);
            x = lp;
        }

        const auto total = noteLength + (std::int64_t) (0.4 * sr);
        size_t index = 0;
        for (std::int64_t i = 0; i < total && at + i < length; ++i)
        {
            const size_t nextIndex = (index + 1) % line.size();
            const float y = line[index];
            const float decay = i < noteLength ? 0.997f : 0.94f;
            line[index] = 0.5f * (y + line[nextIndex]) * decay;
            index = nextIndex;
            if (at + i >= 0)
                out[at + i] += y * vel * 0.6f;
        }
    }

    // ---- Formant voice ---------------------------------------------------------------------------------

    struct Vowel
    {
        double f1, f2, f3;
    };

    const Vowel vowels[] = { { 800, 1150, 2900 }, { 450, 1900, 2600 }, { 320, 2200, 3000 },
                             { 500, 850, 2600 }, { 350, 700, 2500 } };

    void sing (float* out, std::int64_t length, std::int64_t at, std::int64_t noteLength, int pitch, float previousPitch,
               float vel, const Vowel& vowel, double sr, Rng32& rng, double vibratoPhase)
    {
        const auto release = (std::int64_t) (0.12 * sr);
        const auto total = noteLength + release;

        dsp::Biquad formants[3];
        formants[0].setBandPass (sr, vowel.f1, vowel.f1 / 80.0);
        formants[1].setBandPass (sr, vowel.f2, vowel.f2 / 100.0);
        formants[2].setBandPass (sr, vowel.f3, vowel.f3 / 140.0);
        const float formantGain[3] = { 1.0f, 0.55f, 0.28f };

        double phase = 0.0;
        float soft = 0.0f;
        const float softCoef = (float) (1.0 - std::exp (-twoPi * 3200.0 / sr));
        for (std::int64_t i = 0; i < total && at + i < length; ++i)
        {
            const double t = (double) i / sr;
            double note = pitch;
            if (previousPitch > 0.0f)
                note += (previousPitch - pitch) * std::exp (-t / 0.04);
            const double vibratoDepth = 0.3 * juce::jlimit (0.0, 1.0, (t - 0.18) / 0.25);
            note += vibratoDepth * std::sin (twoPi * 5.3 * t + vibratoPhase);

            const double f0 = dsp::midiToHz (note);
            const double dt = f0 / sr;
            const float saw = (float) (2.0 * phase - 1.0) - dsp::polyBlep (phase, dt);
            phase += dt;
            if (phase >= 1.0)
                phase -= 1.0;
            soft += softCoef * (saw - soft);
            const float source = soft + rng.bipolar() * 0.03f;

            float voiced = 0.0f;
            for (int k = 0; k < 3; ++k)
                voiced += formants[k].process (0, source) * formantGain[k];

            float env = (float) juce::jmin (1.0, t / 0.05);
            if (i >= noteLength)
                env *= (float) std::exp (-(double) (i - noteLength) / (0.03 * sr));

            if (at + i >= 0)
                out[at + i] += voiced * env * vel;
        }
    }

    void normalise (juce::AudioBuffer<float>& audio, float peakDb)
    {
        const float peak = audio.getMagnitude (0, audio.getNumSamples());
        if (peak > 0.0f)
            audio.applyGain (dsp::dbToGain (peakDb) / peak);
    }
} // namespace

juce::String projectJson()
{
    return juce::String::fromUTF8 (TakeRes::low_water_json, TakeRes::low_water_jsonSize);
}

juce::AudioBuffer<float> renderRecipe (const juce::ValueTree& recipe, const TempoMap& tempo, double sr)
{
    const int bars = juce::jlimit (1, 64, (int) recipe.getProperty (ids::lengthBars, 4));
    const auto length = tempo.ticksToSamples ((Tick) bars * tempo.ticksPerBar(), sr);
    juce::AudioBuffer<float> audio (1, (int) length);
    audio.clear();
    float* out = audio.getWritePointer (0);

    const auto kind = recipe.getProperty (ids::kind).toString();
    const auto seed = (std::uint64_t) (juce::int64) recipe.getProperty (ids::seed, 1);
    const auto notes = notesOf (recipe);

    float previousPitch = -1.0f;
    Tick previousEnd = -1000000;
    for (size_t i = 0; i < notes.size(); ++i)
    {
        const auto& n = notes[i];
        Rng32 rng ((std::uint32_t) (mix64 (hashMix (seed, i)) | 1u));
        const auto at = tempo.ticksToSamples (n.t, sr);
        const auto noteLength = tempo.ticksToSamples (n.t + n.d, sr) - at;

        if (kind == "kit")
            kitHit (out, length, at, n.pitch, n.velocity, sr, rng);
        else if (kind == "pluck")
            pluck (out, length, at, noteLength, n.pitch, n.velocity, sr, rng);
        else if (kind == "voice")
        {
            const bool legato = n.t - previousEnd < kTicksPerQuarter / 4;
            const auto& vowel = vowels[(size_t) ((seed + i) % std::size (vowels))];
            sing (out, length, at, noteLength, n.pitch, legato ? previousPitch : -1.0f, n.velocity, vowel, sr, rng,
                  unitFromHash (hashMix (seed, i * 7 + 1)) * twoPi);
            previousPitch = (float) n.pitch;
            previousEnd = n.t + n.d;
        }
    }

    normalise (audio, (float) juce::jlimit (-24.0, 0.0, (double) recipe.getProperty (ids::peakDb, -6.0)));
    return audio;
}

Result createDemo (const juce::File& folder)
{
    Result result;

    juce::String error;
    auto tree = io::projectFromJson (projectJson(), error);
    if (error.isNotEmpty())
    {
        result.error = "The demo song could not be read: " + error;
        return result;
    }

    if (const auto made = folder.createDirectory(); made.failed())
    {
        result.error = "Could not make " + folder.getFullPathName() + ": " + made.getErrorMessage();
        return result;
    }

    const auto file = folder.getChildFile ("Low Water.take");
    const auto audioFolder = io::audioFolderFor (file);
    if (const auto made = audioFolder.createDirectory(); made.failed())
    {
        result.error = "Could not make " + audioFolder.getFullPathName() + ": " + made.getErrorMessage();
        return result;
    }

    constexpr double sr = 48000.0;
    const auto tempo = TempoMap::fromProject (tree);
    for (auto asset : doc::container (tree, ids::ASSETS))
    {
        const auto recipe = asset.getChildWithName (ids::RECIPE);
        const auto name = asset.getProperty (ids::file).toString();
        if (! recipe.isValid() || ! io::isSafeAssetFileName (name))
            continue;

        const auto audio = renderRecipe (recipe, tempo, sr);
        if (const auto written = writeWav24 (audio, sr, audioFolder.getChildFile (name)); written.failed())
        {
            result.error = written.getErrorMessage();
            return result;
        }
        asset.setProperty (ids::channels, 1, nullptr);
        asset.setProperty (ids::sampleRate, sr, nullptr);
        asset.setProperty (ids::samples, (juce::int64) audio.getNumSamples(), nullptr);
    }

    auto project = std::make_unique<Project> (tree);
    if (const auto saved = io::saveProject (*project, file); saved.failed())
    {
        result.error = saved.getErrorMessage();
        return result;
    }

    result.project = std::move (project);
    return result;
}
} // namespace take::demo
