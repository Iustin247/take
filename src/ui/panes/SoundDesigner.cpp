#include "ui/panes/SoundDesigner.h"
#include "engine/Synth.h"

namespace take::ui
{
namespace
{
    constexpr int listWidth = 176, sideWidth = 210, tabsHeight = 34, keyboardHeight = 62, numWhiteKeys = 22, firstKey = 48;
    constexpr int whiteSteps[] = { 0, 2, 4, 5, 7, 9, 11 };

    int whiteKeyNote (int index) { return firstKey + 12 * (index / 7) + whiteSteps[index % 7]; }

    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

    juce::String formatParam (int p, double v)
    {
        const auto& info = paramInfo (p);
        const juce::String unit (info.unit);
        if (unit == "s") return v < 1.0 ? juce::String (juce::roundToInt (v * 1000.0)) + " ms" : juce::String (v, 2) + " s";
        if (unit == "Hz") return v >= 1000.0 ? juce::String (v / 1000.0, 1) + " kHz" : juce::String (v, v < 10.0 ? 2 : 0) + " Hz";
        if (unit == "dB") return juce::String (v, 1) + " dB";
        if (unit == "st") return (v > 0 ? "+" : "") + juce::String (v, 1) + " st";
        if (unit == "ct") return juce::String (juce::roundToInt (v)) + " ct";
        if (unit == "oct") return (v > 0 ? "+" : "") + juce::String (v, 1) + " oct";
        if (info.kind != ParamInfo::Kind::Continuous) return juce::String (juce::roundToInt (v));
        return juce::String (juce::roundToInt (v * 100.0)) + "%";
    }

    juce::String shortLabel (int p)
    {
        auto label = juce::String (paramInfo (p).label);
        if (label.startsWith ("A ") || label.startsWith ("B "))
            label = label.substring (2);
        return label.substring (0, 1).toUpperCase() + label.substring (1);
    }
} // namespace

// ---- an ADSR graph that can be dragged ------------------------------------------------------------------------
class SoundDesigner::EnvelopeGraph : public juce::Component
{
public:
    EnvelopeGraph (SoundDesigner& o, juce::String t, int attackParam) : owner (o), title (std::move (t)), a (attackParam) {}

    void paint (juce::Graphics& g) override
    {
        const auto& c = Theme::get().c();
        g.setColour (c.well);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
        const auto pts = points();
        juce::Path path;
        path.startNewSubPath (pts[0]);
        for (int i = 1; i < 5; ++i)
            path.lineTo (pts[(size_t) i]);
        g.setColour (c.accent);
        g.strokePath (path, juce::PathStrokeType (1.8f));
        for (int i = 1; i < 4; ++i)
            g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (pts[(size_t) i]));
        g.setColour (c.dim);
        g.setFont (Theme::get().label());
        g.drawText (title, getLocalBounds().reduced (8, 4), juce::Justification::topLeft, false);
        const auto& p = owner.current;
        g.drawText ("A " + formatParam (a, p[a]) + "  D " + formatParam (a + 1, p[a + 1]) + "  S " + formatParam (a + 2, p[a + 2])
                        + "  R " + formatParam (a + 3, p[a + 3]),
                    getLocalBounds().reduced (8, 4), juce::Justification::bottomLeft, false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto pts = points();
        dragging = -1;
        for (int i = 1; i < 4; ++i)
            if (pts[(size_t) i].getDistanceFrom (e.position) < 12.0f)
                dragging = i;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging < 0)
            return;
        const auto area = inner();
        const float seg = area.getWidth() / 4.0f;
        auto& p = owner.current;
        auto setTime = [&] (int param, float x0)
        {
            const float n = juce::jlimit (0.0f, 1.0f, (e.position.x - x0) / seg);
            const auto& info = paramInfo (param);
            p[param] = clampParam (param, info.minValue * std::pow (info.maxValue / info.minValue, n));
        };
        const auto pts = points();
        if (dragging == 1)
            setTime (a, area.getX());
        else if (dragging == 2)
        {
            setTime (a + 1, pts[1].x);
            p[a + 2] = clampParam (a + 2, 1.0f - (e.position.y - area.getY()) / area.getHeight());
        }
        else if (dragging == 3)
            setTime (a + 3, area.getX() + 3.0f * seg);
        owner.changed();
    }

private:
    juce::Rectangle<float> inner() const { return getLocalBounds().toFloat().reduced (10.0f, 20.0f); }

    float timeN (int param) const
    {
        const auto& info = paramInfo (param);
        return std::log (owner.current[param] / info.minValue) / std::log (info.maxValue / info.minValue);
    }

    std::array<juce::Point<float>, 5> points() const
    {
        const auto area = inner();
        const float seg = area.getWidth() / 4.0f;
        const float sustainY = area.getBottom() - owner.current[a + 2] * area.getHeight();
        const float ax = area.getX() + timeN (a) * seg;
        const float dx = ax + timeN (a + 1) * seg;
        const float sx = area.getX() + 3.0f * seg;
        const float rx = sx + timeN (a + 3) * seg;
        return { juce::Point<float> (area.getX(), area.getBottom()), { ax, area.getY() }, { dx, sustainY }, { rx, area.getBottom() },
                 { area.getRight(), area.getBottom() } };
    }

    SoundDesigner& owner;
    juce::String title;
    int a;
    int dragging = -1;
};

// ---- the designer ------------------------------------------------------------------------------------------------

SoundDesigner::SoundDesigner (Session& s)
    : session (s)
{
    setTitle ("Sound designer");
    setWantsKeyboardFocus (true);
    session.addListener (this);

    nameEditor.setFont (Theme::get().control());
    nameEditor.setJustification (juce::Justification::centredLeft);
    nameEditor.setIndents (8, 0);
    nameEditor.setTooltip ("The sound's name");
    nameEditor.onTextChange = [this] { current.name = nameEditor.getText().trim().substring (0, 40); };
    addAndMakeVisible (nameEditor);

    destinationButton.setLabel ("For");
    destinationButton.setTooltip ("Which track or drum pad \"Use\" gives this sound");
    destinationButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        for (const auto& track : doc::container (session.root(), ids::TRACKS))
        {
            const auto kind = doc::kindOf (track);
            if (kind == TrackKind::Midi)
                m.addItem (track.getProperty (ids::name).toString(), true, destId == idOf (track), [this, id = idOf (track)] { setDestination (id); });
            else if (kind == TrackKind::Drums)
            {
                juce::PopupMenu pads;
                for (const auto& row : track.getChildWithName (ids::ROWS))
                    pads.addItem (row.getProperty (ids::name).toString(), true, destId == idOf (row), [this, id = idOf (row)] { setDestination (id); });
                m.addSubMenu (track.getProperty (ids::name).toString(), pads, pads.getNumItems() > 0);
            }
        }
        return m;
    };
    addAndMakeVisible (destinationButton);

    soundMenu.setValue ("Sound");
    soundMenu.setTooltip ("Save, Randomize, Start over, Revert");
    soundMenu.buildMenu = [this]
    {
        juce::PopupMenu m;
        m.addItem ("Save to My sounds", [this] { session.setStatus (save().wasOk() ? "Saved \"" + current.name + "\" to My sounds." : juce::String ("Could not save the sound.")); });
        m.addItem ("Randomize", [this] { randomize(); });
        m.addItem ("Start over", [this] { startOver(); });
        m.addItem ("Revert", [this] { revert(); });
        return m;
    };
    addAndMakeVisible (soundMenu);

    useButton.setTooltip ("Give the track or pad this sound (one undo step)");
    useButton.onClick = [this] { use(); };
    addAndMakeVisible (useButton);

    selectionChanged();
    renderScope();
    startTimerHz (10);
}

SoundDesigner::~SoundDesigner()
{
    session.setDesignerDraft (nullptr);
    session.removeListener (this);
}

void SoundDesigner::selectionChanged()
{
    // Follow the selected track when it can take a sound.
    const auto track = doc::findById (session.root(), session.selectedTrack());
    juce::String id;
    if (doc::kindOf (track) == TrackKind::Midi && track.isValid())
        id = idOf (track);
    else if (doc::kindOf (track) == TrackKind::Drums && track.isValid())
        id = idOf (track.getChildWithName (ids::ROWS).getChild (0));
    if (id.isEmpty() && destId.isEmpty())
        for (const auto& t : doc::container (session.root(), ids::TRACKS))
            if (id.isEmpty() && doc::kindOf (t) == TrackKind::Midi)
                id = idOf (t);
    if (id.isNotEmpty() && id != destId)
        setDestination (id);
    else if (destId.isEmpty())
        load (*findFactorySound ("Felt Keys"));
}

void SoundDesigner::documentReplaced()
{
    destId.clear();
    selectionChanged();
}

void SoundDesigner::setDestination (const juce::String& id)
{
    destId = id;
    const auto node = doc::findById (session.root(), id);
    const auto patch = doc::findById (session.root(), node.getProperty (ids::patch).toString());
    if (patch.hasType (ids::PATCH))
        load (patchFromTree (patch));
    else
        load (*findFactorySound (node.hasType (ids::ROW) ? "Round Kick" : doc::familyOf (node) == Family::Bass ? "Round Bass" : "Felt Keys"));
    destinationButton.setValue (node.getProperty (ids::name).toString());
}

void SoundDesigner::load (const Patch& patch)
{
    current = original = patch;
    nameEditor.setText (patch.name, false);
    buildPage();
    changed();
}

void SoundDesigner::changed()
{
    scopeDirty = true;
    session.setDesignerDraft (&current.p);   // a keyboard plays the draft
    for (auto& c : pageControls)
        c->repaint();
    repaint (sideArea());
}

void SoundDesigner::setPage (int p)
{
    pageIndex = juce::jlimit (0, pages().size() - 1, p);
    buildPage();
    repaint();
}

void SoundDesigner::setMacro (int index, float normal)
{
    sounds::macroSet (current, index, normal);
    changed();
}

void SoundDesigner::randomize()
{
    const auto seed = randomSeed++;
    auto p = sounds::randomize (seed, "Random " + juce::String (seed));
    current = p;
    nameEditor.setText (p.name, false);
    changed();
    session.setStatus ("Random sound " + juce::String (seed) + ": the same number always gives the same sound.");
}

void SoundDesigner::startOver()
{
    Patch fresh;
    fresh.name = "New sound";
    current = fresh;
    nameEditor.setText (fresh.name, false);
    changed();
}

void SoundDesigner::revert()
{
    current = original;
    nameEditor.setText (current.name, false);
    changed();
}

juce::Result SoundDesigner::save()
{
    return sounds::saveUserSound (current);
}

bool SoundDesigner::use()
{
    auto node = doc::findById (session.root(), destId);
    if (! node.hasType (ids::TRACK) && ! node.hasType (ids::ROW))
    {
        session.setStatus ("Choose a track or pad for the sound first.");
        return false;
    }
    auto& project = session.project();
    project.beginGesture ("Use sound");
    auto patch = patchToTree (current, project.newId ('p'));
    doc::container (session.root(), ids::PATCHES).appendChild (patch, project.um());
    node.setProperty (ids::patch, idOf (patch), project.um());
    original = current;
    session.setStatus (node.getProperty (ids::name).toString() + " now plays \"" + current.name + "\".");
    return true;
}

void SoundDesigner::play (int note)
{
    session.engine().audition (current.p, (float) note, 0.8f, 0.9);
}

void SoundDesigner::timerCallback()
{
    if (scopeDirty)
    {
        renderScope();
        repaint (scopeArea());
    }
}

void SoundDesigner::renderScope()
{
    scopeDirty = false;
    constexpr int skip = 4800, length = 1200;
    for (int which = 0; which < 3; ++which)
    {
        const auto params = sounds::soloLayer (current.p, which);
        Voice voice;
        Voice::Start start;
        start.params = &params;
        start.pitch = 57.0f;
        start.velocity = 0.8f;
        start.uid = 1;
        start.endSample = std::numeric_limits<std::int64_t>::max();
        voice.start (start, 48000.0);
        juce::AudioBuffer<float> buf (2, skip + length);
        buf.clear();
        voice.render (buf.getWritePointer (0), buf.getWritePointer (1), skip + length);
        auto& trace = traces[(size_t) which];
        trace.assign (buf.getReadPointer (0) + skip, buf.getReadPointer (0) + skip + length);
    }
}

// ---- pages -----------------------------------------------------------------------------------------------------------

void SoundDesigner::buildPage()
{
    pageControls.clear();
    auto knobFor = [this] (Binding b)
    {
        auto k = std::make_unique<Knob> (session);
        k->setBinding (std::move (b));
        addAndMakeVisible (*k);
        pageControls.push_back (std::move (k));
    };
    auto param = [this, knobFor] (int p, const juce::String& name = {})
    {
        const auto& info = paramInfo (p);
        Binding b;
        b.name = name.isNotEmpty() ? name : shortLabel (p);
        b.key = "designer." + juce::String (info.key);
        b.minValue = info.minValue;
        b.maxValue = info.maxValue;
        b.defaultValue = info.defaultValue;
        b.logarithmic = info.logarithmic;
        b.bipolar = info.minValue < 0.0f && info.maxValue > 0.0f;
        b.get = [this, p] { return (double) current[p]; };
        b.set = [this, p] (double v) { current[p] = clampParam (p, (float) v); changed(); };
        b.format = [p] (double v) { return formatParam (p, v); };
        knobFor (b);
    };
    auto choice = [this] (int p, juce::StringArray names, const juce::String& label)
    {
        auto d = std::make_unique<DropdownButton> (label);
        d->setLabel (label);
        auto* raw = d.get();
        auto refresh = [this, p, names, raw] { raw->setValue (names[juce::jlimit (0, names.size() - 1, (int) current[p])]); };
        refresh();
        d->buildMenu = [this, p, names, refresh]
        {
            juce::PopupMenu m;
            for (int i = 0; i < names.size(); ++i)
                m.addItem (names[i], true, (int) current[p] == i, [this, p, i, refresh] { current[p] = clampParam (p, (float) i); refresh(); changed(); });
            return m;
        };
        addAndMakeVisible (*d);
        pageControls.push_back (std::move (d));
    };
    const juce::StringArray waves { "Sine", "Triangle", "Saw", "Square", "Noise", "Felt" };

    switch (pageIndex)
    {
        case 0:
            for (int i = 0; i < sounds::numMacros; ++i)
            {
                Binding b;
                b.name = sounds::macroName (i);
                b.key = "designer.macro" + juce::String (i);
                b.maxValue = 1.0;
                b.defaultValue = sounds::macroGet (Patch(), i);
                b.get = [this, i] { return (double) sounds::macroGet (current, i); };
                b.set = [this, i] (double v) { sounds::macroSet (current, i, (float) v); changed(); };
                b.format = formatPercent;
                knobFor (b);
            }
            break;
        case 1:
            for (int layer = 0; layer < 2; ++layer)
            {
                auto at = [layer] (int aParam) { return pp::layerParam (layer, aParam); };
                choice (at (pp::aWave), waves, layer == 0 ? "A" : "B");
                for (int p : { pp::aTone, pp::aLevel, pp::aOctave, pp::aDetune, pp::aUnison, pp::aSpread, pp::aNoise, pp::aDrop, pp::aDropTime })
                    param (at (p));
                param (layer == 0 ? pp::blend : pp::bTune);
            }
            break;
        case 2:
            choice (pp::filterMode, { "Low-pass", "High-pass", "Band-pass" }, "Filter");
            for (int p : { pp::cutoff, pp::resonance, pp::fEnvAmount, pp::fVelAmount })
                param (p);
            {
                auto graph = std::make_unique<EnvelopeGraph> (*this, "Filter envelope", pp::fAttack);
                addAndMakeVisible (*graph);
                pageControls.push_back (std::move (graph));
            }
            break;
        case 3:
            for (int layer = 0; layer < 2; ++layer)
            {
                auto graph = std::make_unique<EnvelopeGraph> (*this, layer == 0 ? "Layer A" : "Layer B", pp::layerParam (layer, pp::aAttack));
                addAndMakeVisible (*graph);
                pageControls.push_back (std::move (graph));
            }
            param (pp::velSens);
            break;
        default:
            choice (pp::lfoShape, { "Sine", "Triangle", "Square", "Random" }, "LFO");
            choice (pp::lfoTarget, { "Pitch", "Filter", "Volume", "Pan" }, "To");
            for (int p : { pp::lfoRate, pp::lfoDepth, pp::lfoFade, pp::glide, pp::hitPitch, pp::gainDb })
                param (p);
            break;
    }
    resized();
}

// ---- layout and drawing ----------------------------------------------------------------------------------------------

juce::Rectangle<int> SoundDesigner::listArea() const { return getLocalBounds().withTrimmedBottom (keyboardHeight + 8).removeFromLeft (listWidth).reduced (10, 8); }
juce::Rectangle<int> SoundDesigner::sideArea() const { return getLocalBounds().withTrimmedBottom (keyboardHeight + 8).removeFromRight (sideWidth).reduced (10, 8); }
juce::Rectangle<int> SoundDesigner::keyboardArea() const { return getLocalBounds().removeFromBottom (keyboardHeight + 8).reduced (10, 0).withTrimmedBottom (8); }
juce::Rectangle<int> SoundDesigner::tabsArea() const
{
    return getLocalBounds().withTrimmedLeft (listWidth).withTrimmedRight (sideWidth).removeFromTop (tabsHeight + 8).reduced (4, 0).withTrimmedTop (8);
}
juce::Rectangle<int> SoundDesigner::pageArea() const
{
    return getLocalBounds().withTrimmedLeft (listWidth).withTrimmedRight (sideWidth).withTrimmedTop (tabsHeight + 12).withTrimmedBottom (keyboardHeight + 12).reduced (4, 0);
}
juce::Rectangle<int> SoundDesigner::scopeArea() const
{
    auto side = sideArea();
    side.removeFromTop (3 * 36);
    return side.withTrimmedBottom (36 + 6);
}

void SoundDesigner::resized()
{
    auto side = sideArea();
    nameEditor.setBounds (side.removeFromTop (30));
    side.removeFromTop (6);
    destinationButton.setBounds (side.removeFromTop (30));
    side.removeFromTop (6);
    soundMenu.setBounds (side.removeFromTop (30));
    useButton.setBounds (side.removeFromBottom (32));

    // Page controls: knobs in rows; graphs share the space left of the knobs.
    auto area = pageArea();
    std::vector<juce::Component*> knobs, graphs;
    for (auto& c : pageControls)
        (dynamic_cast<EnvelopeGraph*> (c.get()) != nullptr ? graphs : knobs).push_back (c.get());
    if (! graphs.empty())
    {
        auto graphArea = knobs.size() <= 6 && pageIndex != 3 ? area.removeFromRight (area.getWidth() / 2) : area.removeFromTop (area.getHeight() - 84);
        const int gw = graphArea.getWidth() / (int) graphs.size();
        for (auto* g : graphs)
            g->setBounds (graphArea.removeFromLeft (gw).reduced (4));
    }
    if (knobs.empty())
        return;
    // Knobs take one cell, dropdowns two; the Oscillators page puts each layer on its own row.
    auto cellsOf = [] (juce::Component* c) { return dynamic_cast<DropdownButton*> (c) != nullptr ? 2 : 1; };
    int totalCells = 0;
    for (auto* k : knobs)
        totalCells += cellsOf (k);
    const int perRow = pageIndex == 1 ? (totalCells + 1) / 2 : juce::jmax (1, juce::jmin (totalCells, area.getWidth() / 64));
    const int rowsNeeded = (totalCells + perRow - 1) / perRow;
    const int kw = juce::jmin (78, area.getWidth() / perRow);
    const int kh = juce::jmin (84, area.getHeight() / juce::jmax (1, rowsNeeded));
    int cell = 0;
    for (auto* k : knobs)
    {
        const int cells = cellsOf (k);
        if (cell % perRow + cells > perRow)
            cell += perRow - cell % perRow;
        const int row = cell / perRow, col = cell % perRow;
        auto r = juce::Rectangle<int> (area.getX() + col * kw, area.getY() + row * kh, kw * cells, kh);
        if (cells == 2)
            k->setBounds (r.reduced (3, (kh - 30) / 2));
        else
            k->setBounds (r.reduced (3, 0));
        cell += cells;
    }
}

std::vector<SoundDesigner::ListEntry> SoundDesigner::listEntries() const
{
    std::vector<ListEntry> list;
    list.push_back ({ "Factory", {} });
    for (const auto& p : factorySounds())
        list.push_back ({ {}, p });
    list.push_back ({ "My sounds", {} });
    for (const auto& p : sounds::userSounds())
        list.push_back ({ {}, p });
    return list;
}

void SoundDesigner::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();

    // The list
    {
        const auto area = listArea();
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (area);
        int y = area.getY() - listScroll;
        for (const auto& e : listEntries())
        {
            const auto r = juce::Rectangle<int> (area.getX(), y, area.getWidth(), e.header.isNotEmpty() ? 24 : 22);
            if (e.header.isNotEmpty())
            {
                g.setColour (c.dim);
                g.setFont (Theme::get().label());
                g.drawText (e.header, r.withTrimmedTop (6), juce::Justification::bottomLeft, false);
            }
            else
            {
                if (e.patch.name == current.name)
                {
                    g.setColour (c.raised);
                    g.fillRoundedRectangle (r.toFloat(), 5.0f);
                }
                g.setColour (c.text);
                g.setFont (Theme::get().control());
                g.drawText (e.patch.name, r.reduced (8, 0), juce::Justification::centredLeft, true);
            }
            y += r.getHeight();
        }
    }

    // Page tabs
    {
        auto tabs = tabsArea();
        const auto names = pages();
        const int w = juce::jmin (110, tabs.getWidth() / names.size());
        g.setColour (c.well);
        g.fillRoundedRectangle (tabs.withWidth (w * names.size()).toFloat(), Theme::controlRadius);
        for (int i = 0; i < names.size(); ++i)
        {
            auto r = tabs.removeFromLeft (w);
            if (i == pageIndex)
            {
                g.setColour (c.raised);
                g.fillRoundedRectangle (r.toFloat().reduced (2.0f), Theme::controlRadius - 2.0f);
            }
            g.setColour (i == pageIndex ? c.text : c.dim);
            g.setFont (Theme::get().sans (12.5f, i == pageIndex));
            g.drawText (names[i], r, juce::Justification::centred, false);
        }
    }

    // Oscilloscope: A, B and the mix
    {
        const auto area = scopeArea().toFloat();
        g.setColour (c.well);
        g.fillRoundedRectangle (area, 6.0f);
        const juce::Colour colours[] = { juce::Colour (0xff98bcd0), juce::Colour (0xffc6a9c9), c.accent };
        const char* labels[] = { "A", "B", "Mix" };
        const float laneH = area.getHeight() / 3.0f;
        for (int w = 0; w < 3; ++w)
        {
            const auto& t = traces[(size_t) w];
            if (t.empty())
                continue;
            float peak = 1.0e-6f;
            for (float v : t)
                peak = std::max (peak, std::abs (v));
            const float mid = area.getY() + laneH * ((float) w + 0.5f);
            juce::Path path;
            for (size_t i = 0; i < t.size(); i += 2)
            {
                const float x = area.getX() + 4.0f + (area.getWidth() - 8.0f) * (float) i / (float) t.size();
                const float y = mid - t[i] / peak * laneH * 0.42f;
                if (i == 0)
                    path.startNewSubPath (x, y);
                else
                    path.lineTo (x, y);
            }
            g.setColour (colours[w]);
            g.strokePath (path, juce::PathStrokeType (1.2f));
            g.setFont (Theme::get().label());
            g.drawText (labels[w], juce::Rectangle<float> (area.getX() + 6.0f, mid - laneH / 2.0f, 40.0f, 16.0f), juce::Justification::topLeft, false);
        }
    }

    // Keyboard: 22 white keys and the black keys between them
    {
        const auto area = keyboardArea();
        const float kw = (float) area.getWidth() / (float) numWhiteKeys;
        for (int i = 0; i < numWhiteKeys; ++i)
        {
            const auto r = juce::Rectangle<float> (area.getX() + i * kw, (float) area.getY(), kw - 2.0f, (float) area.getHeight());
            g.setColour (whiteKeyNote (i) == pressedKey ? c.accent : juce::Colour (0xffe9e7e1));
            g.fillRoundedRectangle (r, 4.0f);
            if (whiteKeyNote (i) % 12 == 0)
            {
                g.setColour (juce::Colours::black.withAlpha (0.45f));
                g.setFont (Theme::get().label());
                g.drawText ("C" + juce::String (whiteKeyNote (i) / 12 - 1), r.withTrimmedBottom (3.0f), juce::Justification::centredBottom, false);
            }
        }
        for (int i = 0; i < numWhiteKeys - 1; ++i)
        {
            const int step = i % 7;
            if (step == 2 || step == 6)
                continue;
            const auto r = juce::Rectangle<float> (area.getX() + (i + 1) * kw - kw * 0.3f, (float) area.getY(), kw * 0.6f - 2.0f, area.getHeight() * 0.6f);
            g.setColour (whiteKeyNote (i) + 1 == pressedKey ? c.accent : juce::Colour (0xff22232a));
            g.fillRoundedRectangle (r, 3.0f);
        }
    }

    if (hasKeyboardFocus (true))
        drawFocusRing (g, getLocalBounds().toFloat().reduced (2.0f), Theme::paneRadius);
}

int SoundDesigner::keyAt (juce::Point<int> p) const
{
    const auto area = keyboardArea();
    if (! area.contains (p))
        return -1;
    const float kw = (float) area.getWidth() / (float) numWhiteKeys;
    const int i = juce::jlimit (0, numWhiteKeys - 1, (int) ((float) (p.x - area.getX()) / kw));
    // Black keys sit in the top 60%, astride the line between two white keys.
    if (p.y < area.getY() + area.getHeight() * 0.6f)
    {
        const float within = (float) (p.x - area.getX()) - (float) i * kw;
        if (within > kw * 0.7f && i % 7 != 2 && i % 7 != 6 && i < numWhiteKeys - 1)
            return whiteKeyNote (i) + 1;
        if (within < kw * 0.3f && i > 0 && (i - 1) % 7 != 2 && (i - 1) % 7 != 6)
            return whiteKeyNote (i - 1) + 1;
    }
    return whiteKeyNote (i);
}

void SoundDesigner::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (const int key = keyAt (e.getPosition()); key >= 0)
    {
        pressedKey = key;
        play (key);
        repaint (keyboardArea());
        juce::Timer::callAfterDelay (250, [safe = juce::Component::SafePointer<SoundDesigner> (this)]
        {
            if (safe != nullptr)
            {
                safe->pressedKey = -1;
                safe->repaint (safe->keyboardArea());
            }
        });
        return;
    }
    auto tabs = tabsArea();
    if (tabs.contains (e.getPosition()))
    {
        const int w = juce::jmin (110, tabs.getWidth() / pages().size());
        setPage ((e.x - tabs.getX()) / w);
        return;
    }
    if (listArea().contains (e.getPosition()))
    {
        int y = listArea().getY() - listScroll;
        for (const auto& entry : listEntries())
        {
            const int h = entry.header.isNotEmpty() ? 24 : 22;
            if (entry.header.isEmpty() && e.y >= y && e.y < y + h)
            {
                load (entry.patch);
                play (60);
                return;
            }
            y += h;
        }
    }
}

void SoundDesigner::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! listArea().contains (e.getPosition()))
        return;
    int total = 0;
    for (const auto& entry : listEntries())
        total += entry.header.isNotEmpty() ? 24 : 22;
    listScroll = juce::jlimit (0, juce::jmax (0, total - listArea().getHeight()), listScroll - (int) (w.deltaY * 160.0f));
    repaint (listArea());
}

bool SoundDesigner::keyPressed (const juce::KeyPress& key)
{
    // A to K play C4 to C5.
    const juce::String keys ("asdfghjk");
    const int i = keys.indexOfChar (juce::CharacterFunctions::toLowerCase (key.getTextCharacter()));
    if (i >= 0 && ! key.getModifiers().isAnyModifierKeyDown())
    {
        play (whiteKeyNote (7 + i));
        return true;
    }
    return false;
}
} // namespace take::ui
