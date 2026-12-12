#include "ai/Service.h"

#include <juce_events/juce_events.h>

namespace take::ai
{
BuiltInNotes::~BuiltInNotes()
{
    cancel();
}

void BuiltInNotes::start (const Plan& plan, std::uint32_t seed, int number, std::function<void (const Progress&)>,
                          std::function<void (Take, juce::String)> done)
{
    auto take = compose (plan, seed);
    take.number = number;
    // Done on the next turn of the message loop, like the engines that take longer.
    std::weak_ptr<bool> token = alive;
    juce::MessageManager::callAsync ([token, take, done]
    {
        if (! token.expired() && done)
            done (take, {});
    });
}

Service::Service()
{
    add (std::make_unique<BuiltInNotes>());
}

void Service::add (std::unique_ptr<NotesEngine> engine)
{
    const auto k = engine->key();
    engines[k] = std::move (engine);
}

NotesEngine* Service::notes (const juce::String& key) const
{
    const auto it = engines.find (key);
    return it != engines.end() ? it->second.get() : nullptr;
}

juce::StringArray Service::noteKeys() const
{
    juce::StringArray keys;
    for (const auto* k : { "model", "gemini", "builtin" })
        if (engines.count (k) > 0)
            keys.add (k);
    return keys;
}
} // namespace take::ai
