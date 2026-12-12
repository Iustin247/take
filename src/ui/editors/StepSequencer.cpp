#include "ui/editors/Editors.h"
#include "core/PatternEdits.h"
#include "engine/PlanBuilder.h"

namespace take::ui
{
namespace
{
    constexpr int toolbarH = 44;
    constexpr int infoH = 24;
    constexpr int padW = 120;
    constexpr int defaultLevel = 7;

    juce::String modeName (StepSequencer::Mode m)
    {
        return m == StepSequencer::Mode::Level ? "Level" : m == StepSequencer::Mode::Chance ? "Chance" : "Ratchets";
    }
} // namespace

StepSequencer::StepSequencer (Session& s, const juce::String& id)
    : session (s), regionId (id), swing (s)
{
    setTitle ("Step sequencer");
    setWantsKeyboardFocus (true);
    session.addListener (this);
    region = doc::findById (session.root(), regionId);

    patternButton.setLabel ("Pattern");
    patternButton.setTooltip ("Which pattern this bar plays; make it unique, or start a new one");
    patternButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        const auto current = pattern();
        for (const auto& p : doc::container (session.root(), ids::PATTERNS))
        {
            const auto pid = p.getProperty (ids::id).toString();
            m.addItem (p.getProperty (ids::name).toString(), ! doc::isRegionLocked (region), p == current, [this, pid]
            {
                // This bar plays the chosen pattern.
                session.project().beginGesture ("Choose pattern");
                auto list = patterns::patternIdsOf (region);
                if (list.size() <= 1)
                    list = { pid };
                else
                    list.set (bar % list.size(), pid);
                region.setProperty (ids::pattern, list.joinIntoString (","), session.project().um());
            });
        }
        m.addSeparator();
        m.addItem ("Make unique for this region", ! doc::isRegionLocked (region), false, [this] { makeUnique (false); });
        m.addItem ("Make unique for this bar", ! doc::isRegionLocked (region), false, [this] { makeUnique (true); });
        m.addItem ("New empty pattern for this region", ! doc::isRegionLocked (region), false, [this]
        {
            session.project().beginGesture ("New pattern");
            auto p = patterns::addPattern (session.project(), "Pattern", PatternData());
            region.setProperty (ids::pattern, p.getProperty (ids::id), session.project().um());
        });
        return m;
    };

    barButton.setLabel ("Bar");
    barButton.setTooltip ("The bar of the region you are editing");
    barButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        for (int b = 0; b < barCount(); ++b)
            m.addItem (juce::String (b + 1), true, b == bar, [this, b] { setEditingBar (b); });
        return m;
    };

    modeButton.setLabel ("Edit");
    modeButton.setTooltip ("What clicking and dragging a step changes");
    modeButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        for (auto mm : { Mode::Level, Mode::Chance, Mode::Ratchets })
            m.addItem (modeName (mm), true, mode == mm, [this, mm] { setMode (mm); });
        return m;
    };

    drummerButton.setValue ("Drummer");
    drummerButton.setTooltip ("Write a groove into this pattern (rule-based, not AI)");
    drummerButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Drummer (rule-based, not AI)");
        for (const auto& style : patterns::grooveStyles())
        {
            juce::PopupMenu sub;
            sub.addItem ("Groove", [this, style] { useGroove (style, false); });
            sub.addItem ("Groove with a fill", [this, style] { useGroove (style, true); });
            m.addSubMenu (style.substring (0, 1).toUpperCase() + style.substring (1), sub, ! doc::isRegionLocked (region));
        }
        return m;
    };

    Binding swingBinding;
    swingBinding.name = "Swing";
    swingBinding.key = regionId + ".swing";
    swingBinding.minValue = 0.0;
    swingBinding.maxValue = 1.0;
    swingBinding.format = formatPercent;
    swingBinding.get = [this] { return (double) pattern().getProperty (ids::swing, 0.0); };
    swingBinding.set = [this] (double v)
    {
        auto p = pattern();
        if (p.isValid() && ! doc::isRegionLocked (region))
            p.setProperty (ids::swing, std::round (v * 100.0) / 100.0, session.project().um());
    };
    swing.setBinding (swingBinding);

    for (auto* c : std::initializer_list<juce::Component*> { &patternButton, &barButton, &modeButton, &drummerButton, &swing })
        addAndMakeVisible (c);
    refreshToolbar();
}

StepSequencer::~StepSequencer()
{
    session.removeListener (this);
}

int StepSequencer::barCount() const
{
    const Tick barTicks = session.tempo().ticksPerBar();
    const Tick contentEnd = doc::getTick (region, ids::offset) + doc::getTick (region, ids::length);
    return (int) juce::jlimit<Tick> (1, 64, (contentEnd + barTicks - 1) / barTicks);
}

void StepSequencer::setEditingBar (int b)
{
    bar = juce::jlimit (0, barCount() - 1, b);
    refreshToolbar();
    repaint();
}

juce::ValueTree StepSequencer::pattern() const
{
    return patterns::patternAtBar (session.root(), region, bar);
}

void StepSequencer::refreshToolbar()
{
    const auto p = pattern();
    patternButton.setValue (p.isValid() ? p.getProperty (ids::name).toString() : juce::String ("None"));
    barButton.setValue (juce::String (bar + 1) + " of " + juce::String (barCount()));
    modeButton.setValue (modeName (mode));
    swing.repaint();
    resized();
}

void StepSequencer::documentChanged()
{
    region = doc::findById (session.root(), regionId);
    if (! region.isValid())
        return;
    bar = juce::jlimit (0, barCount() - 1, bar);
    refreshToolbar();
    repaint();
}

void StepSequencer::write (const PatternData& data, const juce::String& undoName, bool joinRapid)
{
    auto p = pattern();
    if (! p.isValid() || doc::isRegionLocked (region))
    {
        session.setStatus (doc::isRegionLocked (region) ? "The region is locked." : "This region has no pattern.");
        return;
    }
    if (joinRapid)
        session.project().beginControlEdit (regionId + ".steps", undoName);
    patterns::write (session.project(), p, data);
}

void StepSequencer::useGroove (const juce::String& style, bool fill)
{
    session.project().beginGesture ("Drummer");
    auto data = patterns::groove (style, fill);
    write (data, "Drummer");
    if (auto p = pattern(); p.isValid())
        p.setProperty (ids::name, style.substring (0, 1).toUpperCase() + style.substring (1) + (fill ? " fill" : ""), session.project().um());
    session.setStatus ("The Drummer wrote a " + style + " groove" + (fill ? " with a fill" : "") + ". It is rule-based, not AI.");
}

void StepSequencer::makeUnique (bool oneBar)
{
    session.project().beginGesture ("Make unique");
    const auto made = patterns::makeUnique (session.project(), region, oneBar ? bar : -1);
    session.setStatus (made.isValid() ? (oneBar ? "Bar " + juce::String (bar + 1) + " now has its own pattern." : "This region now has its own pattern.")
                                      : juce::String ("The region is locked."));
}

void StepSequencer::auditionRow (int row)
{
    const auto track = doc::trackOf (region);
    const auto rows = track.getChildWithName (ids::ROWS);
    const auto node = rows.getChild (row);
    const char* fallback[] = { "Round Kick", "Wood Rim", "Tight Hat" };
    const auto sound = soundForPatchId (session.root(), node.getProperty (ids::patch).toString(), fallback[juce::jlimit (0, 2, row)]);
    session.engine().audition (sound, (float) (int) node.getProperty (ids::pitch, 36 + row), 0.9f, 0.3);
}

// ---- geometry -------------------------------------------------------------------------------------------

juce::Rectangle<int> StepSequencer::padBounds (int row) const
{
    auto area = getLocalBounds().withTrimmedTop (toolbarH + infoH).reduced (12, 8);
    const int rowH = juce::jmin (64, area.getHeight() / kPatternRows);
    return { area.getX(), area.getY() + row * rowH, padW, rowH - 6 };
}

juce::Rectangle<int> StepSequencer::cellBounds (int row, int step) const
{
    const auto pad = padBounds (row);
    const int left = pad.getRight() + 10;
    const int width = getWidth() - 12 - left;
    const int cellW = width / kPatternSteps;
    return { left + step * cellW + (step / 4) * 0, pad.getY(), cellW - 4, pad.getHeight() };
}

void StepSequencer::resized()
{
    auto r = getLocalBounds().removeFromTop (toolbarH).reduced (12, 6);
    patternButton.setBounds (r.removeFromLeft (juce::jmax (200, patternButton.idealWidth())));
    r.removeFromLeft (8);
    if (barCount() > 1)
    {
        barButton.setVisible (true);
        barButton.setBounds (r.removeFromLeft (120));
        r.removeFromLeft (8);
    }
    else
        barButton.setVisible (false);
    modeButton.setBounds (r.removeFromLeft (140));
    r.removeFromLeft (8);
    drummerButton.setBounds (r.removeFromLeft (120));
    r.removeFromLeft (8);
    swing.setBounds (r.removeFromLeft (64).withY (r.getY() - 4).withHeight (r.getHeight() + 10));
}

// ---- painting -------------------------------------------------------------------------------------------

void StepSequencer::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    g.fillAll (c.panel);
    if (! region.isValid())
        return;

    const auto p = pattern();
    const auto data = p.isValid() ? patternFromTree (p) : PatternData();
    const auto colour = Theme::get().trackColour (doc::trackOf (region));

    // Shared patterns are clearly labelled.
    {
        const int users = p.isValid() ? patterns::usersOf (session.root(), p.getProperty (ids::id).toString()) : 0;
        auto info = getLocalBounds().withTrimmedTop (toolbarH).removeFromTop (infoH).reduced (14, 0);
        g.setFont (Theme::get().label());
        g.setColour (users > 1 ? c.accent : c.dim);
        g.drawText (users > 1 ? "Shared: " + juce::String (users) + " regions play this pattern. Changes here change all of them."
                              : juce::String ("Only this region plays this pattern."),
                    info, juce::Justification::centredLeft, true);
    }

    const auto rows = doc::trackOf (region).getChildWithName (ids::ROWS);
    const char* fallbackNames[] = { "Kick", "Rim", "Hat" };

    // Which step is playing (when the playhead is inside this bar of the region).
    int playingStep = -1;
    {
        const auto tempo = session.tempo();
        const Tick contentStart = doc::getTick (region, ids::start) - doc::getTick (region, ids::offset);
        const Tick play = session.playhead() - contentStart;
        const Tick barStart = (Tick) bar * tempo.ticksPerBar();
        if (session.isPlaying() && play >= barStart && play < barStart + tempo.ticksPerBar()
            && session.playhead() >= doc::getTick (region, ids::start)
            && session.playhead() < doc::getTick (region, ids::start) + doc::getTick (region, ids::length))
            playingStep = (int) ((play - barStart) / kTicksPerSixteenth);
    }

    for (int row = 0; row < kPatternRows; ++row)
    {
        const auto pad = padBounds (row);
        g.setColour (c.raised);
        g.fillRoundedRectangle (pad.toFloat(), 8.0f);
        g.setColour (c.text);
        g.setFont (Theme::get().sans (12.5f, true));
        const auto rowNode = rows.getChild (row);
        g.drawText (rowNode.isValid() ? rowNode.getProperty (ids::name).toString() : juce::String (fallbackNames[row]),
                    pad.reduced (10, 0), juce::Justification::centredLeft, true);

        for (int step = 0; step < kPatternSteps; ++step)
        {
            const auto cell = cellBounds (row, step).toFloat();
            const bool beatStart = step % 4 == 0;
            g.setColour (beatStart ? c.raised.withAlpha (0.9f) : c.raised.withAlpha (0.55f));
            if (step == playingStep)
                g.setColour (c.accent.withAlpha (0.35f));
            g.fillRoundedRectangle (cell, 6.0f);

            const int level = data.level[(size_t) row][(size_t) step];
            if (level > 0)
            {
                const float chance = (data.chance[(size_t) row][(size_t) step] + 1) / 10.0f;
                const float h = cell.getHeight() * (0.25f + 0.75f * level / 9.0f);
                g.setColour (colour.withAlpha (0.35f + 0.65f * chance));
                g.fillRoundedRectangle (cell.withTop (cell.getBottom() - h), 6.0f);

                const int ratchets = data.ratchet[(size_t) row][(size_t) step];
                g.setColour (c.ink.withAlpha (0.75f));
                for (int k = 1; k < ratchets; ++k)
                    g.fillRect (cell.getX() + cell.getWidth() * k / ratchets, cell.getBottom() - h + 3.0f, 1.5f, h - 6.0f);

                if (mode == Mode::Chance && chance < 1.0f)
                {
                    g.setFont (Theme::get().mono (10.0f));
                    g.drawText (juce::String (juce::roundToInt (chance * 100)) + "%", cell.toNearestInt(), juce::Justification::centred, false);
                }
            }
            if (hasKeyboardFocus (false) && row == cursorRow && step == cursorStep)
                drawFocusRing (g, cell.expanded (1.5f), 6.0f);
        }
    }
}

// ---- gestures -------------------------------------------------------------------------------------------

void StepSequencer::pressAt (juce::Point<int> p, juce::ModifierKeys mods)
{
    grabKeyboardFocus();
    pressPos = p;
    dragged = false;
    dragRow = dragStep = -1;

    for (int row = 0; row < kPatternRows; ++row)
    {
        if (padBounds (row).contains (p))
        {
            auditionRow (row);
            return;
        }
        for (int step = 0; step < kPatternSteps; ++step)
        {
            if (! cellBounds (row, step).contains (p))
                continue;
            dragRow = row;
            dragStep = step;
            cursorRow = row;
            cursorStep = step;
            auto data = patternFromTree (pattern());
            auto& level = data.level[(size_t) row][(size_t) step];
            auto& chance = data.chance[(size_t) row][(size_t) step];
            auto& ratchet = data.ratchet[(size_t) row][(size_t) step];
            session.project().beginGesture ("Edit step");
            if (mode == Mode::Level)
            {
                dragStartValue = level;
                if (! mods.isPopupMenu())
                {
                    level = (std::uint8_t) (level > 0 ? 0 : defaultLevel);
                    write (data, "Edit step");
                    if (level > 0)
                        auditionRow (row);
                }
            }
            else if (mode == Mode::Chance)
            {
                dragStartValue = chance;
                chance = (std::uint8_t) (chance >= 9 ? 4 : chance >= 4 ? 1 : 9);
                write (data, "Step chance");
            }
            else
            {
                dragStartValue = ratchet;
                ratchet = (std::uint8_t) (ratchet % 4 + 1);
                write (data, "Ratchets");
            }
            return;
        }
    }
}

void StepSequencer::dragTo (juce::Point<int> p)
{
    if (dragRow < 0 || mode == Mode::Ratchets)
        return;
    if (! dragged && std::abs (p.y - pressPos.y) < 4)
        return;
    dragged = true;
    // Dragging up or down sets the level (or the chance) directly.
    const auto cell = cellBounds (dragRow, dragStep);
    const int value = juce::jlimit (mode == Mode::Level ? 1 : 0, 9, juce::roundToInt ((double) (cell.getBottom() - p.y) / cell.getHeight() * 9.0));
    auto data = patternFromTree (pattern());
    if (mode == Mode::Level)
        data.level[(size_t) dragRow][(size_t) dragStep] = (std::uint8_t) value;
    else
        data.chance[(size_t) dragRow][(size_t) dragStep] = (std::uint8_t) value;
    write (data, "Edit step");
}

void StepSequencer::release()
{
    dragRow = dragStep = -1;
}

bool StepSequencer::keyPressed (const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        cursorStep = juce::jlimit (0, kPatternSteps - 1, cursorStep + (code == juce::KeyPress::leftKey ? -1 : 1));
        repaint();
        return true;
    }
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
    {
        cursorRow = juce::jlimit (0, kPatternRows - 1, cursorRow + (code == juce::KeyPress::upKey ? -1 : 1));
        repaint();
        return true;
    }
    if (code == juce::KeyPress::returnKey)
    {
        pressAt (cellBounds (cursorRow, cursorStep).getCentre(), {});
        release();
        return true;
    }
    if (code == '+' || code == '=' || code == '-')
    {
        auto data = patternFromTree (pattern());
        auto& v = mode == Mode::Level ? data.level[(size_t) cursorRow][(size_t) cursorStep]
                : mode == Mode::Chance ? data.chance[(size_t) cursorRow][(size_t) cursorStep]
                                       : data.ratchet[(size_t) cursorRow][(size_t) cursorStep];
        const int lo = mode == Mode::Ratchets ? 1 : 0, hi = mode == Mode::Ratchets ? 4 : 9;
        v = (std::uint8_t) juce::jlimit (lo, hi, (int) v + (code == '-' ? -1 : 1));
        write (data, "Edit step", true);
        return true;
    }
    return false;
}
} // namespace take::ui
