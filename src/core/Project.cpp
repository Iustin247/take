#include "core/Project.h"
#include "core/Doc.h"
#include "core/Ids.h"

namespace take
{
Project::Project()
    : root (doc::makeEmptyProject())
{
}

Project::Project (juce::ValueTree loadedRoot)
    : root (std::move (loadedRoot))
{
    jassert (root.hasType (ids::PROJECT));
    scanIds (root);
}

juce::String Project::newId (juce::juce_wchar prefix)
{
    return juce::String::charToString (prefix) + juce::String (nextIdNumber++);
}

void Project::setUndoClockForTesting (UndoCoalescer::Clock clock)
{
    coalescer.setClock (std::move (clock));
}

void Project::scanIds (const juce::ValueTree& node)
{
    // Ids look like a letter followed by a number. Continue after the largest number in use.
    const auto id = node.getProperty (ids::id).toString();
    if (id.length() > 1 && juce::CharacterFunctions::isLetter (id[0]) && id.substring (1).containsOnly ("0123456789"))
        nextIdNumber = std::max (nextIdNumber, id.substring (1).getLargeIntValue() + 1);

    for (const auto& child : node)
        scanIds (child);
}
} // namespace take
