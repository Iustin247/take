#include "ui/panes/Mixer.h"
#include "ui/panes/PluginMenus.h"

namespace take::ui
{
class Mixer::Strip : public juce::Component
{
public:
    enum class Kind { Track, Reverb, Echo, Main };

    Strip (Session& s, Kind k, juce::ValueTree t)
        : session (s), kind (k), track (std::move (t)), pan (s), fader (s)
    {
        auto& root = session.root();
        if (kind == Kind::Track)
        {
            setTitle (track.getProperty (ids::name).toString() + " strip");
            pan.setBinding (propertyBinding (session, track, ids::pan, "Pan", -1.0, 1.0, 0.0, formatPan, false, true));
            fader.setBinding (gainBinding (session, track, ids::gainDb, "Volume"));
            mute = std::make_unique<LetterToggle> ("Mute", "M", Theme::get().c().dim);
            solo = std::make_unique<LetterToggle> ("Solo", "S", Theme::get().c().accent);
            mute->onClick = [this] { toggle (ids::mute, "Mute"); };
            solo->onClick = [this] { toggle (ids::solo, "Solo"); };
            mute->setTooltip ("Mute (M)");
            solo->setTooltip ("Solo (S)");
            addAndMakeVisible (*mute);
            addAndMakeVisible (*solo);
            addAndMakeVisible (pan);

            if (doc::kindOf (track) != TrackKind::Group)
            {
                output = std::make_unique<DropdownButton> ("Output");
                output->setCompact (true);
                output->buildMenu = [this] { return outputMenu(); };
                output->setTooltip ("Where this track goes: Main, or a group");
                addAndMakeVisible (*output);
            }
        }
        else if (kind == Kind::Reverb)
        {
            setTitle ("Reverb return");
            fader.setBinding (gainBinding (session, root, ids::reverbReturnDb, "Bus 1 Reverb"));
        }
        else if (kind == Kind::Echo)
        {
            setTitle ("Echo return");
            fader.setBinding (gainBinding (session, root, ids::echoReturnDb, "Bus 2 Echo"));
        }
        else
        {
            setTitle ("Main");
            fader.setBinding (gainBinding (session, root, ids::mainGainDb, "Main"));
        }
        addAndMakeVisible (fader);
        addAndMakeVisible (meter);
        refresh();
    }

    juce::String name() const
    {
        switch (kind)
        {
            case Kind::Track: return track.getProperty (ids::name).toString();
            case Kind::Reverb: return "Reverb";
            case Kind::Echo: return "Echo";
            case Kind::Main: return "Main";
        }
        return {};
    }

    void toggle (const juce::Identifier& id, const juce::String& undoName)
    {
        session.project().beginGesture (undoName);
        track.setProperty (id, ! (bool) track.getProperty (id, false), session.project().um());
    }

    juce::PopupMenu outputMenu()
    {
        juce::PopupMenu m;
        const auto current = track.getProperty (ids::group).toString();
        auto setGroup = [this] (const juce::String& id)
        {
            session.project().beginGesture ("Output");
            track.setProperty (ids::group, id, session.project().um());
        };
        m.addItem ("Main", true, current.isEmpty(), [setGroup] { setGroup ({}); });
        for (const auto& t : doc::container (session.root(), ids::TRACKS))
            if (doc::kindOf (t) == TrackKind::Group)
            {
                const auto id = t.getProperty (ids::id).toString();
                m.addItem (t.getProperty (ids::name).toString(), true, current == id, [setGroup, id] { setGroup (id); });
            }
        return m;
    }

    void refresh()
    {
        if (mute != nullptr)
        {
            mute->setToggleState ((bool) track.getProperty (ids::mute, false), juce::dontSendNotification);
            solo->setToggleState ((bool) track.getProperty (ids::solo, false), juce::dontSendNotification);
        }
        if (output != nullptr)
        {
            const auto group = doc::findById (session.root(), track.getProperty (ids::group).toString());
            output->setValue (group.isValid() ? group.getProperty (ids::name).toString() : juce::String ("Main"));
        }
        repaint();
        pan.repaint();
        fader.repaint();
    }

    // The effects this track uses, for the inserts line.
    juce::StringArray effects() const
    {
        juce::StringArray list;
        if (kind != Kind::Track)
            return list;
        if ((double) track.getProperty (ids::eqLow, 0.0) != 0.0 || (double) track.getProperty (ids::eqMid, 0.0) != 0.0
            || (double) track.getProperty (ids::eqHigh, 0.0) != 0.0)
            list.add ("EQ");
        if ((bool) track.getProperty (ids::compOn, false))
            list.add ("Comp");
        if ((double) track.getProperty (ids::delayMix, 0.0) > 0.0)
            list.add ("Delay");
        for (const auto& insert : track.getChildWithName (ids::INSERTS))
            list.add (plugins::nameOf (insert).upToFirstOccurrenceOf (" ", false, false) + ((bool) insert.getProperty (ids::fxOn, true) ? "" : "*"));
        return list;
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = Theme::get().c();
        const bool selected = kind == Kind::Track && session.selectedTrack() == track.getProperty (ids::id).toString();
        g.setColour (selected ? c.raised : c.panel.brighter (0.03f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f, 0.0f), 8.0f);

        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (28);
        if (kind == Kind::Track)
        {
            g.setColour (Theme::get().trackColour (track));
            g.fillRoundedRectangle (top.removeFromLeft (4).toFloat().reduced (0.0f, 3.0f), 2.0f);
            top.removeFromLeft (5);
        }
        g.setColour (c.text);
        g.setFont (Theme::get().sans (11.5f, true));
        g.drawFittedText (name(), top, juce::Justification::centredLeft, 2, 0.85f);

        // The effects line
        g.setFont (Theme::get().mono (10.0f));
        const auto list = effects();
        g.setColour (list.isEmpty() ? c.dim.withAlpha (0.6f) : c.text.withAlpha (0.85f));
        g.drawFittedText (list.isEmpty() ? juce::String (kind == Kind::Track ? "+ plugin" : "") : list.joinIntoString (" "),
                          effectsArea, juce::Justification::centred, 1, 0.8f);

        // The level as a number under the fader
        g.setColour (c.dim);
        g.setFont (Theme::get().mono (10.5f));
        g.drawText (formatDb (fader.value()), valueArea, juce::Justification::centred, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        r.removeFromTop (32);
        if (output != nullptr)
            output->setBounds (r.removeFromTop (26));
        else
            r.removeFromTop (26);
        r.removeFromTop (4);
        if (kind == Kind::Track)
            pan.setBounds (r.removeFromTop (58).withSizeKeepingCentre (54, 58));
        else
            r.removeFromTop (58);
        effectsArea = r.removeFromTop (18);
        r.removeFromTop (4);

        auto bottom = r.removeFromBottom (24);
        if (mute != nullptr)
        {
            auto buttons = bottom.withSizeKeepingCentre (48, 20);
            mute->setBounds (buttons.removeFromLeft (22));
            buttons.removeFromLeft (4);
            solo->setBounds (buttons.removeFromLeft (22));
        }
        valueArea = r.removeFromBottom (18);
        auto faderArea = r;
        const int meterW = 12;
        auto pair = faderArea.withSizeKeepingCentre (juce::jmin (faderArea.getWidth(), 34 + 6 + meterW), faderArea.getHeight());
        fader.setBounds (pair.removeFromLeft (34));
        pair.removeFromLeft (6);
        meter.setBounds (pair.removeFromLeft (meterW));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (kind != Kind::Track)
            return;
        session.selectTrack (track.getProperty (ids::id).toString());
        // The inserts line opens the plugins.
        if (effectsArea.contains (e.getPosition()))
        {
            juce::PopupMenu m;
            for (const auto& insert : track.getChildWithName (ids::INSERTS))
                m.addSubMenu (plugins::nameOf (insert), pluginmenus::insertMenu (session, insert));
            if (m.getNumItems() > 0)
                m.addSeparator();
            m.addSubMenu ("Add plugin", pluginmenus::addMenu (session, track));
            m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (effectsArea)));
        }
    }

    Session& session;
    Kind kind;
    juce::ValueTree track;
    Knob pan;
    Fader fader;
    Meter meter;
    std::unique_ptr<LetterToggle> mute, solo;
    std::unique_ptr<DropdownButton> output;
    juce::Rectangle<int> effectsArea, valueArea;
};

// ---- Mixer ----------------------------------------------------------------------------------------------

Mixer::Mixer (Session& s)
    : session (s)
{
    setTitle ("Mixer");
    session.addListener (this);
    viewport.setViewedComponent (&stripHolder, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);
    rebuild();
    startTimerHz (30);
}

Mixer::~Mixer()
{
    session.removeListener (this);
}

Mixer::Strip* Mixer::stripFor (const juce::String& trackId)
{
    for (auto& s : strips)
        if (s->track.getProperty (ids::id).toString() == trackId)
            return s.get();
    return nullptr;
}

juce::Rectangle<int> Mixer::mainStripBounds() const
{
    return main->getBoundsInParent();
}

void Mixer::nudgeMainFader (double normalDelta)
{
    main->fader.nudge (normalDelta);
}

Fader& Mixer::faderOf (Strip& strip)
{
    return strip.fader;
}

void Mixer::rebuild()
{
    strips.clear();
    shownIds.clear();
    for (const auto& t : doc::container (session.root(), ids::TRACKS))
    {
        if (! t.hasType (ids::TRACK))
            continue;
        auto strip = std::make_unique<Strip> (session, Strip::Kind::Track, t);
        stripHolder.addAndMakeVisible (*strip);
        shownIds.add (t.getProperty (ids::id).toString());
        strips.push_back (std::move (strip));
    }
    // The returns and Main follow the song too.
    reverb = std::make_unique<Strip> (session, Strip::Kind::Reverb, juce::ValueTree());
    echo = std::make_unique<Strip> (session, Strip::Kind::Echo, juce::ValueTree());
    main = std::make_unique<Strip> (session, Strip::Kind::Main, juce::ValueTree());
    for (auto* strip : { reverb.get(), echo.get(), main.get() })
        addAndMakeVisible (strip);
    resized();
}

void Mixer::documentChanged()
{
    juce::StringArray now;
    for (const auto& t : doc::container (session.root(), ids::TRACKS))
        if (t.hasType (ids::TRACK))
            now.add (t.getProperty (ids::id).toString());
    if (now != shownIds)
    {
        rebuild();
        return;
    }
    for (auto& s : strips)
        s->refresh();
    for (auto* s : { reverb.get(), echo.get(), main.get() })
        s->refresh();
}

void Mixer::paint (juce::Graphics& g)
{
    g.fillAll (Theme::get().c().panel);
}

void Mixer::resized()
{
    auto r = getLocalBounds().reduced (6, 6);
    const int fixed = 3;
    const int count = (int) strips.size();

    // Strips narrow first; only when they cannot narrow further does the track part scroll.
    const int available = r.getWidth() - 12;
    width = juce::jlimit (narrowestStrip, widestStrip, available / juce::jmax (1, count + fixed));

    auto right = r.removeFromRight (width * fixed + 12);
    right.removeFromLeft (12);
    main->setBounds (right.removeFromRight (width));
    echo->setBounds (right.removeFromRight (width));
    reverb->setBounds (right.removeFromRight (width));

    viewport.setBounds (r);
    const int scrollbar = count * width > r.getWidth() ? 8 : 0;
    stripHolder.setSize (juce::jmax (r.getWidth(), count * width), r.getHeight() - scrollbar);
    for (int i = 0; i < count; ++i)
        strips[(size_t) i]->setBounds (i * width, 0, width, stripHolder.getHeight());
}

void Mixer::timerCallback()
{
    auto& engine = session.engine();
    for (auto& s : strips)
    {
        if (auto p = engine.processorOf (s->track.getProperty (ids::id).toString()))
            s->meter.push (p->peakLeft.load(), p->peakRight.load());
        else
            s->meter.push (0.0f, 0.0f);
    }
    reverb->meter.push (engine.reverbPeak.load(), engine.reverbPeak.load());
    echo->meter.push (engine.echoPeak.load(), engine.echoPeak.load());
    main->meter.push (engine.mainPeakLeft.load(), engine.mainPeakRight.load());
}
} // namespace take::ui
