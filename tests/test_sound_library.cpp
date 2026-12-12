#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "core/Paths.h"
#include "core/Sounds.h"

using namespace take;
using Catch::Approx;

TEST_CASE ("Sounds: Randomize is repeatable from its seed and stays playable", "[sounds]")
{
    const auto a = sounds::randomize (7), b = sounds::randomize (7), c = sounds::randomize (8);
    CHECK (a.p == b.p);
    CHECK (a.p != c.p);
    for (std::uint32_t seed = 1; seed < 200; ++seed)
    {
        const auto p = sounds::randomize (seed);
        for (int i = 0; i < pp::count; ++i)
            CHECK (p[i] == clampParam (i, p[i]));                       // inside every range
        CHECK (p[pp::aLevel] + p[pp::bLevel] > 0.5f);                    // something sounds
        CHECK (p[pp::cutoff] > 200.0f);                                  // not filtered to nothing
    }
}

TEST_CASE ("Sounds: the eight Sound-page knobs set and read back", "[sounds]")
{
    Patch p;
    for (int i = 0; i < sounds::numMacros; ++i)
    {
        INFO (sounds::macroName (i));
        for (float n : { 0.0f, 0.3f, 1.0f })
        {
            sounds::macroSet (p, i, n);
            const float tolerance = i == 5 ? 1.0f / 12.0f : 0.02f;       // Thickness moves in whole unison voices
            CHECK (sounds::macroGet (p, i) == Approx (n).margin (tolerance));
        }
    }
    CHECK (sounds::macroName (5) == "Thickness");
    sounds::macroSet (p, 2, 1.0f);
    CHECK (p[pp::aAttack] == p[pp::bAttack]);                            // Attack moves both layers
}

TEST_CASE ("Sounds: user sounds are saved as JSON and read back clamped", "[sounds]")
{
    auto p = sounds::randomize (3, "Night Bells");
    REQUIRE (sounds::saveUserSound (p).wasOk());
    const auto file = paths::soundsDir().getChildFile ("Night Bells.json");
    REQUIRE (file.existsAsFile());
    const auto list = sounds::userSounds();
    const auto it = std::find_if (list.begin(), list.end(), [] (const Patch& s) { return s.name == "Night Bells"; });
    REQUIRE (it != list.end());
    CHECK (it->p == p.p);

    Patch wild;
    CHECK (sounds::fromJson (R"({"name":"Loud","params":{"gainDb":999,"cutoff":-5,"aWave":"saw"}})", wild));
    CHECK (wild[pp::gainDb] == 12.0f);
    CHECK (wild[pp::cutoff] == 20.0f);
    CHECK (wild[pp::aWave] == defaultPatchParams()[pp::aWave]);         // not a number: the default
    CHECK_FALSE (sounds::fromJson ("[1,2]", wild));
    file.deleteFile();
}

TEST_CASE ("Sounds: the oscilloscope's layer views", "[sounds]")
{
    const auto& p = findFactorySound ("Warm Pad")->p;
    const auto a = sounds::soloLayer (p, 0), b = sounds::soloLayer (p, 1);
    CHECK ((a[pp::bLevel] == 0.0f && a[pp::blend] == 0.0f));
    CHECK ((b[pp::aLevel] == 0.0f && b[pp::blend] == 1.0f));
    CHECK (sounds::soloLayer (p, 2) == p);
}
