#pragma once

#include "core/MusicalTime.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>

// The demo song "Low Water" (spec section 13). Its recordings are rendered by the app from recipes
// (a synthesized kit, plucked strings, a formant voice) and labelled as demo material.
namespace take
{
class Project;

namespace demo
{
    // The demo project's JSON, built into the app (resources/demo/low_water.json, from tools/make_demo.py).
    juce::String projectJson();

    // Renders one RECIPE (mono, at sampleRate). The result depends only on the recipe.
    juce::AudioBuffer<float> renderRecipe (const juce::ValueTree& recipe, const TempoMap& tempo, double sampleRate);

    struct Result
    {
        std::unique_ptr<Project> project;
        juce::String error;
    };

    // Writes "Low Water.take" and its "Low Water Audio" folder into `folder` and returns the project.
    Result createDemo (const juce::File& folder);
} // namespace demo
} // namespace take
