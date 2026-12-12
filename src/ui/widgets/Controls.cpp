#include "ui/widgets/Controls.h"
#include "engine/Dsp.h"

namespace take::ui
{
juce::String formatDb (double db)
{
    if (db <= -59.95)
        return "-inf";
    return (db > 0.05 ? "+" : "") + juce::String (db, 1) + " dB";
}

juce::String formatPan (double pan)
{
    const int amount = juce::roundToInt (std::abs (pan) * 100.0);
    if (amount == 0)
        return "C";
    return (pan < 0 ? "L " : "R ") + juce::String (amount);
}

juce::String formatPercent (double v)
{
    return juce::String (juce::roundToInt (v * 100.0)) + "%";
}

// ---- Binding --------------------------------------------------------------------------------------------

double Binding::toNormal (double v) const
{
    if (maxValue <= minValue)
        return 0.0;
    if (logarithmic && minValue > 0.0)
        return juce::jlimit (0.0, 1.0, std::log (v / minValue) / std::log (maxValue / minValue));
    return juce::jlimit (0.0, 1.0, (v - minValue) / (maxValue - minValue));
}

double Binding::fromNormal (double n) const
{
    n = juce::jlimit (0.0, 1.0, n);
    if (logarithmic && minValue > 0.0)
        return minValue * std::pow (maxValue / minValue, n);
    return minValue + n * (maxValue - minValue);
}

// ---- ValueControl ---------------------------------------------------------------------------------------

ValueControl::ValueControl (Session& s)
    : session (s)
{
    setWantsKeyboardFocus (true);
}

ValueControl::~ValueControl()
{
    session.unregisterControl (this);
}

void ValueControl::setBinding (Binding b)
{
    bind = std::move (b);
    // A learned MIDI controller can move it.
    session.registerControl (bind.learnKey.isNotEmpty() ? bind.learnKey : bind.key, this,
                             [this] (double n) { setFromNormal (n); });
    setTitle (bind.name);
    setTooltip (bind.name + ". Drag, scroll or use the arrow keys; double-click to reset.");
    repaint();
}

void ValueControl::setFromNormal (double n)
{
    if (bind.set)
        bind.set (bind.fromNormal (n));
    repaint();
}

void ValueControl::nudge (double delta)
{
    session.project().beginControlEdit (bind.key, bind.name);
    setFromNormal (normal() + delta);
}

void ValueControl::reset()
{
    session.project().beginGesture ("Reset " + bind.name);
    if (bind.set)
        bind.set (bind.defaultValue);
    repaint();
}

double ValueControl::dragSensitivity (const juce::MouseEvent& e) const
{
    return e.mods.isShiftDown() ? 1.0 / 2000.0 : 1.0 / 200.0;
}

void ValueControl::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        if (bind.extraMenu)
            bind.extraMenu (m);
        const auto learnTarget = bind.learnKey.isNotEmpty() ? bind.learnKey : bind.key;
        m.addItem ("MIDI learn", [this, learnTarget] { session.startLearn (learnTarget, bind.name); });
        bool bound = false;
        for (const auto& b : session.midiLearn().bindings())
            bound = bound || b.target == learnTarget;
        if (bound)
            m.addItem ("Forget its MIDI controller", [this, learnTarget] { session.midiLearn().forget (learnTarget); });
        m.addItem ("Reset to " + bind.text (bind.defaultValue), [this] { reset(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
        return;
    }
    session.project().beginGesture (bind.name);
    dragStartNormal = normal();
    dragging = true;
    repaint();
}

void ValueControl::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;
    setFromNormal (dragStartNormal - e.getDistanceFromDragStartY() * dragSensitivity (e));
}

void ValueControl::mouseUp (const juce::MouseEvent&)
{
    dragging = false;
    repaint();
}

void ValueControl::mouseDoubleClick (const juce::MouseEvent&)
{
    reset();
}

void ValueControl::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const float delta = std::abs (wheel.deltaY) > 0.0f ? wheel.deltaY : wheel.deltaX;
    if (delta != 0.0f)
        nudge ((delta > 0 ? 1.0 : -1.0) * (e.mods.isShiftDown() ? 0.002 : 0.02));
}

bool ValueControl::keyPressed (const juce::KeyPress& key)
{
    const double step = key.getModifiers().isShiftDown() ? 0.1 : 0.01;
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey)
    {
        nudge (step);
        return true;
    }
    if (code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey)
    {
        nudge (-step);
        return true;
    }
    if (code == juce::KeyPress::homeKey || code == juce::KeyPress::deleteKey)
    {
        reset();
        return true;
    }
    return false;
}

// ---- Knob -----------------------------------------------------------------------------------------------

void Knob::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    auto area = getLocalBounds().toFloat();
    const float labelH = 16.0f;
    auto dial = area.withTrimmedBottom (labelH);
    const float size = juce::jmin (dial.getWidth(), dial.getHeight());
    const auto centre = dial.getCentre();
    const float arcR = size * 0.44f;
    const float domeR = size * 0.31f;
    const float thickness = juce::jmax (3.0f, size * 0.08f);
    const float start = -juce::MathConstants<float>::pi * 0.75f, end = juce::MathConstants<float>::pi * 0.75f;
    const float n = (float) normal();
    const float angle = start + n * (end - start);

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, start, end, true);
    g.setColour (c.well);
    g.strokePath (track, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float from = bind.bipolar ? 0.0f : start;
    if (std::abs (angle - from) > 0.01f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (isEnabled() ? c.accent : c.dim);
        g.strokePath (value, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // The dome: lighter at the top, with a dot pointer.
    const auto domeBox = juce::Rectangle<float> (domeR * 2.0f, domeR * 2.0f).withCentre (centre);
    g.setGradientFill (juce::ColourGradient (c.raised.brighter (0.18f), centre.x, domeBox.getY(),
                                             c.raised.darker (0.15f), centre.x, domeBox.getBottom(), false));
    g.fillEllipse (domeBox);
    const auto dot = centre.getPointOnCircumference (domeR * 0.62f, angle);
    g.setColour (c.text);
    g.fillEllipse (juce::Rectangle<float> (domeR * 0.28f, domeR * 0.28f).withCentre (dot));

    if (hasKeyboardFocus (false))
    {
        g.setColour (c.focus);
        g.drawEllipse (domeBox.expanded (2.0f), 1.5f);
    }

    const bool showValue = hovering || dragging || hasKeyboardFocus (false);
    g.setColour (showValue ? c.text : c.dim);
    g.setFont (showValue ? Theme::get().mono (11.0f) : Theme::get().label());
    g.drawFittedText (showValue ? bind.text (value()) : bind.name, area.removeFromBottom (labelH).toNearestInt(),
                      juce::Justification::centred, 1, 0.8f);
}

// ---- Fader ----------------------------------------------------------------------------------------------

juce::Rectangle<float> Fader::trackArea() const
{
    return getLocalBounds().toFloat().reduced (0.0f, 10.0f);
}

double Fader::dragSensitivity (const juce::MouseEvent& e) const
{
    const double travel = juce::jmax (40.0, (double) trackArea().getHeight());
    return e.mods.isShiftDown() ? 0.1 / travel : 1.0 / travel;
}

void Fader::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    const auto track = trackArea();
    const float x = track.getCentreX();
    const auto groove = juce::Rectangle<float> (6.0f, track.getHeight()).withCentre ({ x, track.getCentreY() });
    g.setColour (c.well);
    g.fillRoundedRectangle (groove, 3.0f);

    const float n = (float) normal();
    const float y = track.getBottom() - n * track.getHeight();
    g.setColour (c.text.withAlpha (0.28f));
    g.fillRoundedRectangle (groove.withTop (y), 3.0f);

    // Unity mark (0 dB) when the range has one.
    if (bind.minValue < 0.0 && bind.maxValue > 0.0)
    {
        const float unity = track.getBottom() - (float) bind.toNormal (0.0) * track.getHeight();
        g.setColour (c.dim.withAlpha (0.6f));
        g.fillRect (groove.getX() - 6.0f, unity, groove.getWidth() + 12.0f, 1.0f);
    }

    const auto cap = juce::Rectangle<float> (juce::jmin (30.0f, (float) getWidth() - 4.0f), 14.0f).withCentre ({ x, y });
    g.setColour (dragging ? c.raised.brighter (0.25f) : hovering ? c.raised.brighter (0.15f) : c.raised.brighter (0.08f));
    g.fillRoundedRectangle (cap, 7.0f);
    g.setColour (c.text.withAlpha (0.7f));
    g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 12.0f, 1.5f));

    if (hasKeyboardFocus (false))
        drawFocusRing (g, cap.expanded (2.0f), 8.0f);
}

// ---- Meter ----------------------------------------------------------------------------------------------

Meter::Meter()
{
    setTitle ("Level meter");
    setInterceptsMouseClicks (true, false);
}

void Meter::push (float peakLeft, float peakRight)
{
    const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    const double dt = lastPush > 0.0 ? juce::jlimit (0.0, 0.5, now - lastPush) : 0.0;
    lastPush = now;
    const float peaks[2] = { peakLeft, peakRight };
    for (int ch = 0; ch < 2; ++ch)
    {
        const float db = dsp::gainToDb (peaks[ch]);
        // The bar falls 26 dB a second; the hold stays 1.5 s, then falls.
        level[ch] = juce::jmax (db, level[ch] - (float) (26.0 * dt));
        if (db >= hold[ch])
        {
            hold[ch] = db;
            holdTime[ch] = now;
        }
        else if (now - holdTime[ch] > 1.5)
            hold[ch] = juce::jmax (db, hold[ch] - (float) (20.0 * dt));
        if (peaks[ch] > 1.0f)
            clipped = true;
    }
    repaint();
}

void Meter::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    auto area = getLocalBounds().toFloat();
    g.setColour (c.well);
    g.fillRoundedRectangle (area, 3.0f);
    auto inner = area.reduced (2.0f, 2.0f);
    const float barW = (inner.getWidth() - 2.0f) / 2.0f;

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto bar = juce::Rectangle<float> (inner.getX() + (float) ch * (barW + 2.0f), inner.getY(), barW, inner.getHeight());
        const float top = bar.getBottom() - toNormal (level[ch]) * bar.getHeight();
        const float warn = bar.getBottom() - toNormal (-6.0f) * bar.getHeight();
        const float red = bar.getBottom() - toNormal (0.0f) * bar.getHeight();
        if (top < bar.getBottom())
        {
            g.setColour (c.text.withAlpha (0.55f));
            g.fillRect (bar.withTop (juce::jmax (top, warn)));
            if (top < warn)
            {
                g.setColour (c.accent);
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (bar.getX(), juce::jmax (top, red), bar.getRight(), warn));
            }
            if (top < red)
            {
                g.setColour (c.record);
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (bar.getX(), top, bar.getRight(), red));
            }
        }
        if (hold[ch] > -60.0f)
        {
            const float y = bar.getBottom() - toNormal (hold[ch]) * bar.getHeight();
            g.setColour (hold[ch] > 0.0f ? c.record : c.text);
            g.fillRect (bar.getX(), y, bar.getWidth(), 1.5f);
        }
    }

    if (clipped)
    {
        g.setColour (c.record);
        g.fillRoundedRectangle (area.removeFromTop (4.0f), 2.0f);
    }
}
} // namespace take::ui
