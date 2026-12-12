#include "ui/panes/SmartControls.h"
#include "core/Automation.h"

namespace take::ui
{
SmartControlsView::SmartControlsView (Session& s)
    : session (s)
{
    setTitle ("Smart Controls");
    session.addListener (this);
    rebuild();
}

SmartControlsView::~SmartControlsView()
{
    session.removeListener (this);
}

void SmartControlsView::documentChanged()
{
    // A new kind of track (a sampler added, say) needs new knobs; values just repaint.
    if (track.isValid() && (! track.getParent().isValid() || smart::kindOf (track) != kind))
        rebuild();
    else
        for (auto& k : knobs)
            k->repaint();
}

void SmartControlsView::rebuild()
{
    knobs.clear();
    track = doc::findById (session.root(), session.selectedTrack());
    if (! track.hasType (ids::TRACK))
    {
        track = {};
        repaint();
        return;
    }
    kind = smart::kindOf (track);
    const auto trackId = track.getProperty (ids::id).toString();
    for (int i = 0; i < smart::numKnobs; ++i)
    {
        const auto info = smart::knob (kind, i);
        Binding b;
        b.name = info.name;
        b.key = trackId + ".smart" + juce::String (i);
        b.minValue = info.range.minValue;
        b.maxValue = info.range.maxValue;
        b.defaultValue = info.range.defaultValue;
        b.logarithmic = info.range.logarithmic;
        b.bipolar = info.range.minValue < 0.0f && info.range.maxValue > 0.0f && info.name != "Volume";
        auto t = track;
        auto* project = &session.project();
        b.get = [this, t, i] { return smart::get (session.root(), t, i); };
        b.set = [project, t, i] (double v) mutable { smart::set (*project, t, i, v); };
        b.format = [info] (double v) { return smart::format (info, v); };
        b.extraMenu = [this, t, i] (juce::PopupMenu& m) mutable
        {
            m.addItem ("Automate", true, false, [this, t, i] () mutable
            {
                session.project().beginGesture ("Automate");
                const auto param = smart::automationParam (session.project(), t, i);
                if (param.isEmpty())
                {
                    session.setStatus ("Sound and EQ settings are not automated; volume, sends and plugins are.");
                    return;
                }
                automation::show (session.project(), t, param);
                session.setStatus ("Showing the " + automation::targetFor (t, param).name + " lane under " + t.getProperty (ids::name).toString() + ".");
            });
            m.addItem ("MIDI learn (with a MIDI keyboard, coming in stage 7)", false, false, [] {});
        };
        auto knob = std::make_unique<Knob> (session);
        knob->setBinding (b);
        knob->setTooltip (info.name + ": drag, scroll or use the arrow keys. Right-click to automate or reset.");
        addAndMakeVisible (*knob);
        knobs.push_back (std::move (knob));
    }
    resized();
    repaint();
}

void SmartControlsView::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    if (! track.isValid())
    {
        g.setColour (c.dim);
        g.setFont (Theme::get().control());
        g.drawText ("Select a track to see its Smart Controls.", getLocalBounds(), juce::Justification::centred, false);
        return;
    }
    auto top = getLocalBounds().reduced (16, 0).removeFromTop (34);
    g.setColour (Theme::get().trackColour (track));
    g.fillRoundedRectangle (top.removeFromLeft (4).reduced (0, 9).toFloat(), 2.0f);
    top.removeFromLeft (8);
    g.setColour (c.text);
    g.setFont (Theme::get().sans (13.0f, true));
    g.drawText (track.getProperty (ids::name).toString(), top.removeFromLeft (220), juce::Justification::centredLeft, true);
    g.setColour (c.dim);
    g.setFont (Theme::get().label());
    g.drawText (kind == smart::Kind::Instrument ? "Instrument" : kind == smart::Kind::Sampler ? "Sampler" : "Audio, drums and groups",
                top, juce::Justification::centredLeft, true);
}

void SmartControlsView::resized()
{
    if (knobs.empty())
        return;
    auto r = getLocalBounds().reduced (16, 8).withTrimmedTop (30);
    const int w = juce::jmin (110, r.getWidth() / (int) knobs.size());
    const int h = juce::jmin (r.getHeight(), 104);
    auto row = r.withTrimmedTop (8).removeFromTop (h).withSizeKeepingCentre (w * (int) knobs.size(), h);
    for (auto& k : knobs)
        k->setBounds (row.removeFromLeft (w).reduced (6, 0));
}
} // namespace take::ui
