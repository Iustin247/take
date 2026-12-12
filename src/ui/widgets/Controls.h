#pragma once

#include "ui/Session.h"
#include "ui/widgets/Widgets.h"

#include <functional>

// Knobs, faders and meters (spec section 11). A control edits one value through a Binding; a drag is
// one undo step, and wheel ticks or held keys join into one while they keep coming.
namespace take::ui
{
struct Binding
{
    juce::String name;          // "Volume"
    juce::String key;           // which control, for joining rapid edits: "t3.gainDb"
    double minValue = 0.0, maxValue = 1.0, defaultValue = 0.0;
    bool logarithmic = false;
    bool bipolar = false;       // the arc starts at the centre (pan)
    std::function<double()> get;
    std::function<void (double)> set;          // writes the document through the undo manager
    std::function<juce::String (double)> format;
    std::function<void (juce::PopupMenu&)> extraMenu;   // more right-click items (automate)
    juce::String learnKey;                               // what MIDI learn binds (empty: `key`)

    double toNormal (double v) const;
    double fromNormal (double n) const;
    juce::String text (double v) const { return format ? format (v) : juce::String (v, 2); }
};

// Shared behaviour of knobs and faders: dragging, wheel, keys, double-click to reset, right-click menu.
class ValueControl : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ValueControl (Session& session);
    ~ValueControl() override;

    void setBinding (Binding b);
    const Binding& binding() const noexcept { return bind; }
    double value() const { return bind.get ? bind.get() : bind.defaultValue; }
    double normal() const { return bind.toNormal (value()); }

    // Steps of the keyboard, the wheel and dragging: changes by a fraction of the range.
    void nudge (double normalDelta);
    void reset();
    void setFromNormal (double n);

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseEnter (const juce::MouseEvent&) override { hovering = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hovering = false; repaint(); }
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }

protected:
    virtual double dragSensitivity (const juce::MouseEvent&) const;
    Session& session;
    Binding bind;
    bool hovering = false, dragging = false;
    double dragStartNormal = 0.0;
};

class Knob : public ValueControl
{
public:
    explicit Knob (Session& s) : ValueControl (s) {}
    void paint (juce::Graphics&) override;
};

// A vertical fader with a rounded cap.
class Fader : public ValueControl
{
public:
    explicit Fader (Session& s) : ValueControl (s) {}
    void paint (juce::Graphics&) override;
    juce::Rectangle<float> trackArea() const;

protected:
    double dragSensitivity (const juce::MouseEvent&) const override;
};

// A dBFS meter, -60 to +6, with a peak hold that drops after 1.5 s. Feed it block peaks.
class Meter : public juce::Component
{
public:
    Meter();
    void push (float peakLeft, float peakRight);   // linear peaks since the last call
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { clipped = false; repaint(); }

    static float toNormal (float db) noexcept { return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f); }

private:
    float level[2] { -100.0f, -100.0f };
    float hold[2] { -100.0f, -100.0f };
    double holdTime[2] { 0.0, 0.0 };
    bool clipped = false;
    double lastPush = 0.0;
};

// Formats
juce::String formatDb (double db);        // "-3.0 dB", "-inf"
juce::String formatPan (double pan);      // "C", "L 30", "R 15"
juce::String formatPercent (double v);    // "35%"
} // namespace take::ui
