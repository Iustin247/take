#include "ui/editors/Editors.h"
#include "core/NoteEdits.h"
#include "core/Quantize.h"
#include "core/Scale.h"
#include "engine/PlanBuilder.h"

namespace take::ui
{
namespace
{
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }
    Tick tOf (const juce::ValueTree& n) { return doc::getTick (n, ids::t); }
    Tick dOf (const juce::ValueTree& n) { return doc::getTick (n, ids::d); }
    int pOf (const juce::ValueTree& n) { return (int) n.getProperty (ids::p, 60); }

    juce::String gridLabel (Tick g)
    {
        switch ((int) g)
        {
            case 960: return "1/4";
            case 480: return "1/8";
            case 240: return "1/16";
            case 120: return "1/32";
            case 320: return "1/8 triplet";
            case 160: return "1/16 triplet";
            default: return juce::String (g) + " ticks";
        }
    }
} // namespace

PianoRoll::PianoRoll (Session& s, const juce::String& id)
    : session (s), regionId (id), strengthKnob (s)
{
    setTitle ("Piano roll");
    setWantsKeyboardFocus (true);
    session.addListener (this);
    region = doc::findById (session.root(), regionId);

    chordButton.setLabel ("Chord");
    chordButton.setTooltip ("Draw single notes or whole chords");
    chordButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        for (auto [name, kind] : { std::pair { "Off", ChordKind::Off }, std::pair { "Triad", ChordKind::Triad },
                                   std::pair { "7th", ChordKind::Seventh }, std::pair { "Power", ChordKind::Power } })
            m.addItem (name, true, session.chordTool() == kind, [this, k = kind] { session.setChordTool (k); });
        return m;
    };

    scaleButton.setLabel ("Scale");
    scaleButton.setTooltip ("Key and scale shading, and snap to scale");
    scaleButton.buildMenu = [this] { return scaleMenu(); };

    quantizeButton.setValue ("Quantize...");
    quantizeButton.setTooltip ("Preview quantizing against the performance, then apply it");
    quantizeButton.buildMenu = nullptr;
    quantizeButton.onClick = [this] { openQuantizePanel (! quantizeOpen); };

    gridButton.setLabel ("Grid");
    gridButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        for (Tick g : { (Tick) 960, (Tick) 480, (Tick) 240, (Tick) 120, (Tick) 320, (Tick) 160 })
            m.addItem (gridLabel (g), true, qGrid == g, [this, g] { setQuantizeGrid (g); gridButton.setValue (gridLabel (g)); });
        return m;
    };

    Binding strength;
    strength.name = "Strength";
    strength.key = regionId + ".previewStrength";
    strength.minValue = 0.0;
    strength.maxValue = 1.0;
    strength.defaultValue = 1.0;
    strength.format = formatPercent;
    strength.get = [this] { return qStrength; };
    strength.set = [this] (double v) { setQuantizeStrength (v); };
    strengthKnob.setBinding (strength);
    applyButton.onClick = [this] { applyQuantize(); };
    applyButton.setTooltip ("Quantize the notes as previewed (one undo step)");

    for (auto* c : std::initializer_list<juce::Component*> { &chordButton, &scaleButton, &quantizeButton })
        addAndMakeVisible (c);
    for (auto* c : std::initializer_list<juce::Component*> { &gridButton, &strengthKnob, &applyButton })
        addChildComponent (c);

    // Fit the region's content, and centre on its notes.
    int lo = 127, hi = 0;
    for (const auto& n : notes())
    {
        lo = juce::jmin (lo, pOf (n));
        hi = juce::jmax (hi, pOf (n));
    }
    topPitch = lo <= hi ? juce::jmin (120, (lo + hi) / 2 + 14) : 78;
    leftTick = doc::getTick (region, ids::offset);
    viewChanged();
}

PianoRoll::~PianoRoll()
{
    session.removeListener (this);
}

juce::ValueTree PianoRoll::take() const { return doc::activeTake (region); }

juce::Array<juce::ValueTree> PianoRoll::notes() const
{
    juce::Array<juce::ValueTree> list;
    for (const auto& n : take())
        if (n.hasType (ids::NOTE))
            list.add (n);
    return list;
}

juce::String PianoRoll::scaleLabel() const
{
    const auto type = session.root().getProperty (ids::scaleType).toString();
    const auto* scale = findScale (type);
    if (scale == nullptr)
        return "Off";
    return pitchClassName ((int) session.root().getProperty (ids::scaleRoot, 0)) + " " + juce::String (scale->name).toLowerCase()
         + (session.scaleSnapOn() ? ", snap" : "");
}

juce::PopupMenu PianoRoll::scaleMenu()
{
    juce::PopupMenu m;
    auto setScale = [this] (int root, const juce::String& type)
    {
        session.project().beginGesture ("Scale");
        session.root().setProperty (ids::scaleRoot, root, session.project().um());
        session.root().setProperty (ids::scaleType, type, session.project().um());
    };
    const int root = session.root().getProperty (ids::scaleRoot, 0);
    const auto type = session.root().getProperty (ids::scaleType).toString();
    m.addItem ("Off", true, findScale (type) == nullptr, [setScale, root] { setScale (root, "off"); });
    juce::PopupMenu roots;
    for (int pc = 0; pc < 12; ++pc)
        roots.addItem (pitchClassName (pc), true, pc == root, [setScale, pc, type]
                       { setScale (pc, findScale (type) != nullptr ? type : juce::String ("major")); });
    m.addSubMenu ("Key: " + pitchClassName (root), roots);
    for (const auto& s : scaleTypes())
    {
        const juce::String key (s.key);
        m.addItem (s.name, true, type == key, [setScale, root, key] { setScale (root, key); });
    }
    m.addSeparator();
    m.addItem ("Snap notes to the scale", true, session.scaleSnapOn(), [this] { session.setScaleSnap (! session.scaleSnapOn()); });
    return m;
}

// ---- geometry -------------------------------------------------------------------------------------------

juce::Rectangle<int> PianoRoll::gridArea() const
{
    return getLocalBounds().withTrimmedTop (toolbarHeight + rulerHeight).withTrimmedLeft (keyboardWidth).withTrimmedBottom (velocityHeight + 6);
}

juce::Rectangle<int> PianoRoll::velocityArea() const
{
    const auto g = gridArea();
    return { g.getX(), g.getBottom() + 6, g.getWidth(), velocityHeight - 6 };
}

int PianoRoll::xForTick (Tick t) const { return gridArea().getX() + (int) std::floor ((double) (t - leftTick) * pixelsPerTick); }
Tick PianoRoll::tickAtX (int x) const { return leftTick + (Tick) std::llround ((x - gridArea().getX()) / pixelsPerTick); }
int PianoRoll::yForPitch (int pitch) const { return gridArea().getY() + (topPitch - pitch) * rowH; }
int PianoRoll::pitchAtY (int y) const { return juce::jlimit (0, 127, topPitch - (int) std::floor ((double) (y - gridArea().getY()) / rowH)); }

juce::Rectangle<int> PianoRoll::noteBounds (const juce::ValueTree& note) const
{
    const int x1 = xForTick (tOf (note)), x2 = xForTick (tOf (note) + dOf (note));
    return { x1, yForPitch (pOf (note)) + 1, juce::jmax (3, x2 - x1 - 1), rowH - 1 };
}

Tick PianoRoll::snap (Tick t) const
{
    // The grid lines up with the song's bars, like quantize.
    const Tick contentStart = doc::getTick (region, ids::start) - doc::getTick (region, ids::offset);
    return session.snapOn() ? nearestGridLine (contentStart + t, kTicksPerSixteenth) - contentStart : t;
}

int PianoRoll::snapPitch (int pitch) const
{
    if (! session.scaleSnapOn())
        return pitch;
    return snapToScale (pitch, (int) session.root().getProperty (ids::scaleRoot, 0), session.root().getProperty (ids::scaleType).toString());
}

Tick PianoRoll::proposedOnset (const juce::ValueTree& note) const
{
    const Tick contentStart = doc::getTick (region, ids::start) - doc::getTick (region, ids::offset);
    return quantizeOnset (contentStart + doc::getTick (note, ids::ot, tOf (note)), qGrid, qStrength) - contentStart;
}

void PianoRoll::openQuantizePanel (bool open)
{
    quantizeOpen = open;
    quantizeButton.setValue (open ? "Close quantize" : "Quantize...");
    gridButton.setValue (gridLabel (qGrid));
    for (auto* c : std::initializer_list<juce::Component*> { &gridButton, &strengthKnob, &applyButton })
        c->setVisible (open);
    resized();
    repaint();
}

void PianoRoll::applyQuantize()
{
    if (doc::isRegionLocked (region))
    {
        session.setStatus ("The region is locked.");
        return;
    }
    session.project().beginGesture ("Quantize");
    int moved = 0;
    for (auto n : notes())
    {
        if (! selection.isEmpty() && ! selection.contains (idOf (n)))
            continue;
        if (! n.hasProperty (ids::ot))
            n.setProperty (ids::ot, (juce::int64) tOf (n), session.project().um());
        const Tick target = proposedOnset (n);
        if (target != tOf (n))
        {
            n.setProperty (ids::t, (juce::int64) target, session.project().um());
            ++moved;
        }
    }
    session.setStatus ("Quantized " + juce::String (moved) + " notes to " + gridLabel (qGrid) + " at "
                       + juce::String (juce::roundToInt (qStrength * 100)) + "%, from the performance.");
    openQuantizePanel (false);
}

// ---- listener -------------------------------------------------------------------------------------------

void PianoRoll::documentChanged()
{
    region = doc::findById (session.root(), regionId);
    // Drop selected notes that no longer exist.
    juce::StringArray still;
    for (const auto& n : notes())
        if (selection.contains (idOf (n)))
            still.add (idOf (n));
    selection = still;
    scaleButton.setValue (scaleLabel());
    repaint();
}

void PianoRoll::viewChanged()
{
    chordButton.setValue (session.chordTool() == ChordKind::Off ? "Off" : session.chordTool() == ChordKind::Triad ? "Triad"
                          : session.chordTool() == ChordKind::Seventh ? "7th" : "Power");
    scaleButton.setValue (scaleLabel());
    repaint();
}

void PianoRoll::resized()
{
    auto bar = getLocalBounds().removeFromTop (toolbarHeight).reduced (12, 6);
    chordButton.setBounds (bar.removeFromLeft (130));
    bar.removeFromLeft (8);
    scaleButton.setBounds (bar.removeFromLeft (juce::jmax (190, scaleButton.idealWidth())));
    bar.removeFromLeft (8);
    quantizeButton.setBounds (bar.removeFromLeft (140));
    bar.removeFromLeft (8);
    if (quantizeOpen)
    {
        gridButton.setBounds (bar.removeFromLeft (120));
        bar.removeFromLeft (6);
        strengthKnob.setBounds (bar.removeFromLeft (64).withY (bar.getY() - 6).withHeight (bar.getHeight() + 12));
        bar.removeFromLeft (6);
        applyButton.setBounds (bar.removeFromLeft (80));
    }

    // Fit the region's content to the width, and its notes' pitch range to the height.
    const double content = (double) juce::jmax<Tick> (kTicksPerQuarter, doc::getTick (region, ids::length));
    pixelsPerTick = juce::jmax (0.005, (gridArea().getWidth() - 20) / content);
    int lo = 127, hi = 0;
    for (const auto& n : notes())
    {
        lo = juce::jmin (lo, pOf (n));
        hi = juce::jmax (hi, pOf (n));
    }
    if (lo > hi)
    {
        lo = 60;
        hi = 72;
    }
    const int span = juce::jmax (12, hi - lo + 4);
    rowH = juce::jlimit (7, 16, gridArea().getHeight() / span);
    const int visibleRows = gridArea().getHeight() / rowH;
    topPitch = juce::jlimit (visibleRows, 127, (lo + hi) / 2 + visibleRows / 2);
}

// ---- painting -------------------------------------------------------------------------------------------

void PianoRoll::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    g.fillAll (c.panel);
    if (! region.isValid())
        return;

    const auto grid = gridArea();
    const auto colour = Theme::get().trackColour (doc::trackOf (region));
    const int scaleRoot = session.root().getProperty (ids::scaleRoot, 0);
    const auto scaleType = session.root().getProperty (ids::scaleType).toString();
    const bool scaleOn = findScale (scaleType) != nullptr;

    // Keyboard and pitch rows
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (grid.withX (0).withWidth (grid.getRight()));
        for (int pitch = topPitch; pitch >= 0 && yForPitch (pitch) < grid.getBottom(); --pitch)
        {
            const int y = yForPitch (pitch);
            const bool black = juce::MidiMessage::isMidiNoteBlack (pitch);
            const bool inScale = isInScale (pitch, scaleRoot, scaleType);
            const bool root = scaleOn && ((pitch - scaleRoot) % 12 + 12) % 12 == 0;
            g.setColour (! inScale ? c.canvas.withAlpha (0.55f) : black ? c.well.withAlpha (0.55f) : c.arrangement);
            g.fillRect (grid.getX(), y, grid.getWidth(), rowH);
            if (root)
            {
                g.setColour (c.accent.withAlpha (0.06f));
                g.fillRect (grid.getX(), y, grid.getWidth(), rowH);
            }
            g.setColour (c.canvas.withAlpha (0.5f));
            g.fillRect (grid.getX(), y + rowH - 1, grid.getWidth(), 1);

            // The key
            g.setColour (black ? c.well : c.raised.brighter (0.05f));
            g.fillRect (0, y, keyboardWidth - 2, rowH - 1);
            if (pitch % 12 == 0 || root)
            {
                g.setColour (root ? c.accent : c.dim);
                g.setFont (Theme::get().mono (9.5f));
                g.drawText (pitchName (pitch), 4, y, keyboardWidth - 8, rowH, juce::Justification::centredLeft, false);
            }
        }
    }

    // Time grid, the region's window, notes
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (grid.getUnion (velocityArea()).withTrimmedTop (-rulerHeight));

    const auto tempo = session.tempo();
    const Tick contentStart = doc::getTick (region, ids::start) - doc::getTick (region, ids::offset);
    const Tick a = doc::getTick (region, ids::offset), b = a + doc::getTick (region, ids::length);
    const Tick first = gridLineAtOrBefore (tickAtX (grid.getX()) + contentStart, kTicksPerSixteenth) - contentStart;
    for (Tick t = first; xForTick (t) < grid.getRight(); t += kTicksPerSixteenth)
    {
        const Tick song = t + contentStart;
        const bool barLine = song % tempo.ticksPerBar() == 0;
        const bool beat = song % tempo.ticksPerBeat() == 0;
        g.setColour (barLine ? c.gridStrong : beat ? c.grid.withMultipliedAlpha (1.6f) : c.grid);
        g.fillRect (xForTick (t), grid.getY(), 1, grid.getHeight());
        if (barLine)
        {
            g.setColour (c.dim);
            g.setFont (Theme::get().mono (10.5f));
            g.drawText (juce::String (song / tempo.ticksPerBar() + 1), xForTick (t) + 4, grid.getY() - rulerHeight, 40, rulerHeight,
                        juce::Justification::centredLeft, false);
        }
    }
    // Outside the region is darker.
    g.setColour (c.canvas.withAlpha (0.45f));
    g.fillRect (juce::Rectangle<int>::leftTopRightBottom (grid.getX(), grid.getY(), xForTick (a), grid.getBottom()));
    g.fillRect (juce::Rectangle<int>::leftTopRightBottom (xForTick (b), grid.getY(), grid.getRight(), grid.getBottom()));

    const auto list = notes();
    for (const auto& n : list)
    {
        const auto r = noteBounds (n);
        const bool selected = selection.contains (idOf (n));
        const float vel = (float) (int) n.getProperty (ids::v, 100) / 127.0f;
        g.setColour (colour.withAlpha (0.45f + 0.55f * vel));
        g.fillRoundedRectangle (r.toFloat(), 2.5f);
        if (selected)
        {
            g.setColour (c.selection);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 2.5f, 1.5f);
        }

        // Quantize preview: where the note would go.
        if (quantizeOpen && (selection.isEmpty() || selected))
        {
            const Tick target = proposedOnset (n);
            if (target != tOf (n))
            {
                auto ghost = r.withX (xForTick (target));
                g.setColour (c.accent);
                g.drawRoundedRectangle (ghost.toFloat().reduced (0.5f), 2.5f, 1.2f);
            }
        }
    }

    // Velocity lane
    const auto lane = velocityArea();
    g.setColour (c.well);
    g.fillRect (lane);
    for (const auto& n : list)
    {
        const float vel = (float) (int) n.getProperty (ids::v, 100) / 127.0f;
        const int x = xForTick (tOf (n));
        const int h = juce::roundToInt (vel * (lane.getHeight() - 4));
        g.setColour (selection.contains (idOf (n)) ? c.accent : colour.withAlpha (0.85f));
        g.fillRect (x, lane.getBottom() - h, 3, h);
    }
    g.setColour (c.dim);
    g.setFont (Theme::get().label());
    g.drawText ("Velocity", 4, lane.getY(), keyboardWidth - 6, 18, juce::Justification::centredLeft, false);

    // Marquee and playhead
    if (drag == Drag::Marquee && ! marquee.isEmpty())
    {
        g.setColour (c.text.withAlpha (0.08f));
        g.fillRect (marquee);
        g.setColour (c.text.withAlpha (0.4f));
        g.drawRect (marquee);
    }
    const Tick play = session.playhead() - contentStart;
    if (play >= a && play <= b)
    {
        g.setColour (c.accent);
        g.fillRect (xForTick (play), grid.getY() - rulerHeight, 1, grid.getHeight() + rulerHeight);
    }
}

// ---- gestures -------------------------------------------------------------------------------------------

void PianoRoll::audition (int pitch, int velocity)
{
    session.engine().audition (soundForTrack (session.root(), doc::trackOf (region)), (float) pitch, (float) velocity / 127.0f, 0.35);
}

void PianoRoll::addNotesAt (juce::Point<int> p)
{
    if (doc::isRegionLocked (region))
    {
        session.setStatus ("The region is locked.");
        return;
    }
    const Tick t = std::max<Tick> (0, session.snapOn() ? gridLineAtOrBefore (tickAtX (p.x) + doc::getTick (region, ids::start) - doc::getTick (region, ids::offset), kTicksPerSixteenth)
                                                            - (doc::getTick (region, ids::start) - doc::getTick (region, ids::offset))
                                                      : tickAtX (p.x));
    const int pitch = snapPitch (pitchAtY (p.y));
    session.project().beginGesture (session.chordTool() == ChordKind::Off ? "Add note" : "Add chord");
    juce::StringArray made;
    for (int note : chordPitches (pitch, session.chordTool(), session.root().getProperty (ids::scaleRoot, 0),
                                  session.root().getProperty (ids::scaleType).toString()))
        made.add (idOf (doc::addNote (session.project(), take(), note, t, kTicksPerQuarter / 2, 96)));
    selection = made;
    anchorNote = made[0];
    anchorStart = t;
    anchorLength = kTicksPerQuarter / 2;
    appliedDd = 0;
    drag = Drag::Draw;
    audition (pitch, 96);
}

void PianoRoll::pressAt (juce::Point<int> p, juce::ModifierKeys mods, int clicks)
{
    grabKeyboardFocus();
    pressPos = p;
    dragged = false;
    drag = Drag::None;
    if (! region.isValid())
        return;

    if (velocityArea().contains (p))
    {
        // The note whose bar is nearest.
        juce::ValueTree best;
        int bestDistance = 8;
        for (const auto& n : notes())
        {
            const int d = std::abs (xForTick (tOf (n)) - p.x);
            if (d <= bestDistance)
            {
                best = n;
                bestDistance = d;
            }
        }
        if (best.isValid())
        {
            if (! selection.contains (idOf (best)))
                selection = { idOf (best) };
            session.project().beginGesture ("Velocity");
            drag = Drag::Velocity;
            dragTo (p, mods);
        }
        return;
    }

    if (! gridArea().contains (p))
        return;

    // Topmost note under the mouse.
    juce::ValueTree hit;
    for (const auto& n : notes())
        if (noteBounds (n).contains (p))
            hit = n;

    if (hit.isValid())
    {
        const auto id = idOf (hit);
        if (mods.isShiftDown())
        {
            if (selection.contains (id))
                selection.removeString (id);
            else
                selection.add (id);
            repaint();
            return;
        }
        if (! selection.contains (id))
            selection = { id };
        audition (pOf (hit), (int) hit.getProperty (ids::v, 100));
        anchorNote = id;
        anchorStart = tOf (hit);
        anchorLength = dOf (hit);
        appliedDt = 0;
        appliedDp = 0;
        appliedDd = 0;
        const auto r = noteBounds (hit);
        drag = p.x >= r.getRight() - 5 ? Drag::Resize : Drag::Move;
        session.project().beginGesture (drag == Drag::Resize ? "Resize notes" : "Move notes");
        repaint();
        return;
    }

    if (session.tool() == Tool::Pencil || clicks >= 2)
    {
        addNotesAt (p);
        return;
    }

    if (! mods.isShiftDown())
        selection.clear();
    drag = Drag::Marquee;
    marquee = {};
    repaint();
}

void PianoRoll::dragTo (juce::Point<int> p, juce::ModifierKeys)
{
    if (drag == Drag::None)
        return;
    if (! dragged && p.getDistanceFrom (pressPos) < 3 && drag != Drag::Velocity)
        return;
    dragged = true;
    auto& project = session.project();

    juce::Array<juce::ValueTree> chosen;
    for (const auto& n : notes())
        if (selection.contains (idOf (n)))
            chosen.add (n);

    switch (drag)
    {
        case Drag::Move:
        {
            const Tick raw = tickAtX (p.x) - tickAtX (pressPos.x);
            const Tick dt = snap (anchorStart + raw) - anchorStart;
            int dp = pitchAtY (p.y) - pitchAtY (pressPos.y);
            const auto anchor = doc::findById (session.root(), anchorNote);
            const int originalPitch = pOf (anchor) - appliedDp;
            dp = snapPitch (originalPitch + dp) - originalPitch;
            if (dt != appliedDt || dp != appliedDp)
            {
                notes::moveNotes (project, chosen, dt - appliedDt, dp - appliedDp);
                appliedDt = dt;
                appliedDp = dp;
                if (dp != 0)
                    audition (originalPitch + dp, 96);
            }
            break;
        }
        case Drag::Resize:
        case Drag::Draw:
        {
            const Tick raw = tickAtX (p.x) - tickAtX (pressPos.x);
            const Tick end = snap (anchorStart + anchorLength + raw);
            const Tick dd = std::max (notes::minNoteLength, end - anchorStart) - anchorLength;
            if (dd != appliedDd)
            {
                notes::resizeNotes (project, chosen, dd - appliedDd);
                appliedDd = dd;
            }
            break;
        }
        case Drag::Marquee:
        {
            marquee = juce::Rectangle<int> (pressPos, p).getIntersection (gridArea());
            juce::StringArray inside;
            for (const auto& n : notes())
                if (noteBounds (n).intersects (marquee))
                    inside.add (idOf (n));
            selection = inside;
            repaint();
            break;
        }
        case Drag::Velocity:
        {
            const auto lane = velocityArea();
            const int v = juce::jlimit (1, 127, juce::roundToInt ((double) (lane.getBottom() - p.y) / (lane.getHeight() - 4) * 127.0));
            notes::setVelocity (project, chosen, v);
            break;
        }
        case Drag::None:
            break;
    }
}

void PianoRoll::release (juce::Point<int>)
{
    drag = Drag::None;
    marquee = {};
    repaint();
}

void PianoRoll::mouseMove (const juce::MouseEvent& e)
{
    for (const auto& n : notes())
    {
        const auto r = noteBounds (n);
        if (r.contains (e.getPosition()))
        {
            setMouseCursor (e.x >= r.getRight() - 5 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
            return;
        }
    }
    setMouseCursor (session.tool() == Tool::Pencil ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
}

void PianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCtrlDown())
    {
        const Tick under = tickAtX (e.x);
        pixelsPerTick = juce::jlimit (0.005, 2.0, pixelsPerTick * (wheel.deltaY > 0 ? 1.25 : 0.8));
        leftTick = under - (Tick) ((e.x - gridArea().getX()) / pixelsPerTick);
    }
    else if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
        leftTick -= (Tick) ((std::abs (wheel.deltaX) > 0 ? wheel.deltaX : wheel.deltaY) * 300.0 / pixelsPerTick);
    else
        topPitch = juce::jlimit (20, 127, topPitch + (wheel.deltaY > 0 ? 3 : -3));
    repaint();
}

bool PianoRoll::keyPressed (const juce::KeyPress& key)
{
    juce::Array<juce::ValueTree> chosen;
    for (const auto& n : notes())
        if (selection.contains (idOf (n)))
            chosen.add (n);
    auto& project = session.project();
    const int code = key.getKeyCode();
    const auto mods = key.getModifiers();

    if (code == 'A' && mods.isCtrlDown())
    {
        selection.clear();
        for (const auto& n : notes())
            selection.add (idOf (n));
        repaint();
        return true;
    }
    if (chosen.isEmpty())
        return false;

    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
    {
        project.beginGesture ("Delete notes");
        notes::deleteNotes (project, chosen);
        selection.clear();
        return true;
    }
    if (code == juce::KeyPress::escapeKey)
    {
        selection.clear();
        repaint();
        return true;
    }
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        project.beginControlEdit (regionId + ".nudgeNotes", "Move notes");
        notes::moveNotes (project, chosen, (code == juce::KeyPress::leftKey ? -1 : 1) * (mods.isAltDown() ? 10 : kTicksPerSixteenth), 0);
        return true;
    }
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
    {
        project.beginControlEdit (regionId + ".transposeNotes", "Move notes");
        notes::moveNotes (project, chosen, 0, (code == juce::KeyPress::upKey ? 1 : -1) * (mods.isShiftDown() ? 12 : 1));
        audition (pOf (chosen[0]), 96);
        return true;
    }
    return false;
}
} // namespace take::ui
