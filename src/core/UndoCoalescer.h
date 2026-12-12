#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <functional>

namespace take
{
// Decides where one undo step ends and the next begins (spec section 3 and 14).
//
//  - Every gesture begins a new step: a mouse press (a drag calls beginGesture once on mouse-down
//    and nothing while dragging, so the whole drag is one step), a menu command, a click.
//  - Streams of small edits to one control that are not one mouse gesture (held arrow keys,
//    wheel ticks on a knob) call beginControlEdit for each edit; they join into one step while
//    each comes less than a second after the previous one.
class UndoCoalescer
{
public:
    using Clock = std::function<double()>;   // milliseconds, monotonic

    static constexpr double joinWindowMs = 1000.0;

    explicit UndoCoalescer (juce::UndoManager& undoManager, Clock clock = {});

    // Always starts a new undo step.
    void beginGesture (const juce::String& name = {});

    // Starts a new undo step unless the previous edit was of the same control less than
    // joinWindowMs ago.
    void beginControlEdit (const juce::String& controlKey, const juce::String& name = {});

    // Tests replace the clock; an empty one restores the real clock.
    void setClock (Clock clock);

private:
    juce::UndoManager& um;
    Clock now;
    juce::String lastControl;
    double lastEditMs = 0.0;
    bool haveLastEdit = false;
};
} // namespace take
