#pragma once

#include "ui/widgets/Controls.h"

namespace take::ui
{
// A binding to one property of a document node. The control begins the undo gesture; this writes.
inline Binding propertyBinding (Session& session, juce::ValueTree node, const juce::Identifier& property, const juce::String& name,
                                double minValue, double maxValue, double defaultValue,
                                std::function<juce::String (double)> format = {}, bool logarithmic = false, bool bipolar = false)
{
    Binding b;
    b.name = name;
    b.key = node.getProperty (ids::id).toString() + "." + property.toString();
    b.minValue = minValue;
    b.maxValue = maxValue;
    b.defaultValue = defaultValue;
    b.logarithmic = logarithmic;
    b.bipolar = bipolar;
    b.format = std::move (format);
    b.get = [node, property, defaultValue] { return (double) node.getProperty (property, defaultValue); };
    auto* project = &session.project();
    b.set = [node, property, project, minValue, maxValue] (double v) mutable
    {
        node.setProperty (property, juce::jlimit (minValue, maxValue, std::round (v * 1000.0) / 1000.0), project->um());
    };
    return b;
}

inline Binding gainBinding (Session& session, juce::ValueTree node, const juce::Identifier& property, const juce::String& name)
{
    auto b = propertyBinding (session, node, property, name, -60.0, 12.0, 0.0, formatDb);
    // The bottom of the fader is silence.
    auto set = b.set;
    b.set = [set, node, property, &session] (double v) mutable
    {
        if (v <= -59.95)
            node.setProperty (property, -120.0, session.project().um());
        else
            set (std::round (v * 10.0) / 10.0);
    };
    b.get = [node, property] { return juce::jmax (-60.0, (double) node.getProperty (property, 0.0)); };
    return b;
}
} // namespace take::ui
