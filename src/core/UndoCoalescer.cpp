#include "core/UndoCoalescer.h"

namespace take
{
UndoCoalescer::UndoCoalescer (juce::UndoManager& undoManager, Clock clock)
    : um (undoManager)
{
    setClock (std::move (clock));
}

void UndoCoalescer::setClock (Clock clock)
{
    now = clock ? std::move (clock) : Clock ([] { return juce::Time::getMillisecondCounterHiRes(); });
    haveLastEdit = false;
}

void UndoCoalescer::beginGesture (const juce::String& name)
{
    um.beginNewTransaction (name);
    lastControl.clear();
    haveLastEdit = false;
}

void UndoCoalescer::beginControlEdit (const juce::String& controlKey, const juce::String& name)
{
    const double t = now();
    const bool joins = haveLastEdit
                    && controlKey.isNotEmpty()
                    && controlKey == lastControl
                    && (t - lastEditMs) < joinWindowMs;

    if (! joins)
        um.beginNewTransaction (name);

    lastControl = controlKey;
    lastEditMs = t;
    haveLastEdit = true;
}
} // namespace take
