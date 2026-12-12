#include "ui/panes/Panes.h"
#include "core/History.h"

namespace take::ui
{
// ---- StatusBar ------------------------------------------------------------------------------------------

StatusBar::StatusBar (Session& s)
    : session (s)
{
    session.addListener (this);
    setTitle ("Status");
}

StatusBar::~StatusBar()
{
    session.removeListener (this);
}

juce::String StatusBar::gridName (Tick grid, const TempoMap& tempo)
{
    if (grid == kTicksPerSixteenth) return "1/16";
    if (grid == kTicksPerSixteenth * 2) return "1/8";
    if (grid == kTicksPerQuarter) return "1/4";
    if (grid == tempo.ticksPerBeat()) return "Beat";
    if (grid == tempo.ticksPerBar()) return "Bar";
    if (grid % tempo.ticksPerBar() == 0) return juce::String (grid / tempo.ticksPerBar()) + " bars";
    return juce::String (grid) + " ticks";
}

void StatusBar::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    auto r = getLocalBounds().reduced (6, 0);
    g.setFont (Theme::get().label());

    // Right side: snap and the audio device.
    juce::StringArray right;
    right.add ("Snap: " + (session.snapOn() ? gridName (session.grid(), session.tempo()) : juce::String ("off")));
    if (session.hasAudioDevice())
    {
        const auto rate = session.engine().sampleRate();
        right.add (session.deviceName() + ", " + juce::String (rate / 1000.0, 1) + " kHz");
    }
    else
        right.add ("No audio output");
    // The keyboard: its name, where it plays, an activity dot.
    if (session.keyboardName().isNotEmpty())
        right.insert (0, session.keyboardName() + " plays " + session.liveTargetName());
    const auto rightText = right.joinIntoString ("    ");
    const int w = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), rightText) + 4;
    g.setColour (c.dim);
    g.drawText (rightText, r.removeFromRight (juce::jmin (w, r.getWidth() / 2)), juce::Justification::centredRight, true);
    if (session.keyboardName().isNotEmpty())
    {
        auto dot = r.removeFromRight (16).toFloat().withSizeKeepingCentre (7.0f, 7.0f);
        g.setColour (session.midiActive() ? c.accent : c.dim.withAlpha (0.35f));
        g.fillEllipse (dot);
    }

    g.setColour (c.text.withAlpha (0.8f));
    g.drawFittedText (session.status(), r.withTrimmedRight (16), juce::Justification::centredLeft, 1, 0.9f);
}

// ---- CornerOverlay --------------------------------------------------------------------------------------

CornerOverlay::CornerOverlay()
{
    setInterceptsMouseClicks (false, false);
    setAccessible (false);
}

void CornerOverlay::setPaneBounds (juce::Array<juce::Rectangle<int>> panes)
{
    paneBounds = std::move (panes);
    repaint();
}

void CornerOverlay::paint (juce::Graphics& g)
{
    g.setColour (Theme::get().c().canvas);
    const float radius = Theme::paneRadius;
    for (const auto& pane : paneBounds)
    {
        const auto r = pane.toFloat();
        juce::Path corners;
        corners.addRectangle (r);
        juce::Path rounded;
        rounded.addRoundedRectangle (r, radius);
        corners.setUsingNonZeroWinding (false);
        corners.addPath (rounded);
        g.fillPath (corners);
    }
}

// ---- GapHandle ------------------------------------------------------------------------------------------

GapHandle::GapHandle (bool betweenLeftAndRight, std::function<void()> onStart, std::function<void (int)> onDrag)
    : horizontalDrag (betweenLeftAndRight), start (std::move (onStart)), drag (std::move (onDrag))
{
    setTitle (betweenLeftAndRight ? "Resize the side pane" : "Resize the lower pane");
    setWantsKeyboardFocus (true);
    setMouseCursor (betweenLeftAndRight ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
}

void GapHandle::paint (juce::Graphics& g)
{
    if (isMouseOverOrDragging() || hasKeyboardFocus (false))
    {
        g.setColour (Theme::get().c().accent.withAlpha (hasKeyboardFocus (false) ? 0.7f : 0.35f));
        auto r = getLocalBounds().toFloat();
        g.fillRoundedRectangle (horizontalDrag ? r.withSizeKeepingCentre (2.0f, r.getHeight() - 24.0f)
                                               : r.withSizeKeepingCentre (r.getWidth() - 24.0f, 2.0f), 1.0f);
    }
}

void GapHandle::mouseDown (const juce::MouseEvent&)
{
    if (start)
        start();
}

void GapHandle::mouseDrag (const juce::MouseEvent& e)
{
    if (drag)
        drag (horizontalDrag ? e.getDistanceFromDragStartX() : e.getDistanceFromDragStartY());
}

bool GapHandle::keyPressed (const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    int delta = 0;
    if (horizontalDrag && (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey))
        delta = code == juce::KeyPress::leftKey ? -16 : 16;
    if (! horizontalDrag && (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey))
        delta = code == juce::KeyPress::upKey ? -16 : 16;
    if (delta == 0)
        return false;
    if (start)
        start();
    if (drag)
        drag (delta);
    return true;
}

// ---- CommandPalette -------------------------------------------------------------------------------------

CommandPalette::CommandPalette (Session& s)
    : session (s)
{
    setTitle ("Search");
    search.setTitle ("Search commands, sections and tracks");
    search.setTextToShowWhenEmpty ("Search commands, sections and tracks", Theme::get().c().dim);
    search.setFont (Theme::get().sans (14.0f));
    search.addListener (this);
    search.setEscapeAndReturnKeysConsumed (true);
    addAndMakeVisible (search);
    setWantsKeyboardFocus (false);
}

void CommandPalette::open()
{
    search.setFont (Theme::get().sans (14.0f));
    search.setTextToShowWhenEmpty ("Search commands, sections and tracks", Theme::get().c().dim);
    search.clear();
    setQuery ({});
    setVisible (true);
    toFront (true);
    search.grabKeyboardFocus();
}

void CommandPalette::close()
{
    setVisible (false);
    if (auto* parent = getParentComponent())
        parent->grabKeyboardFocus();
}

void CommandPalette::setQuery (const juce::String& query)
{
    shown.clear();
    auto& commands = session.commands();
    for (const auto* c : commands.search (query))
    {
        if (! commands.isEnabled (c->id) || c->id == "edit.search")
            continue;
        const auto id = c->id;
        const auto shortcut = commands.shortcutText (id);
        shown.push_back ({ commands.nameOf (id), shortcut.isNotEmpty() ? shortcut : c->menu,
                           [&commands, id] { commands.run (id); } });
    }

    juce::StringArray words;
    words.addTokens (query.toLowerCase(), " ", "");
    words.removeEmptyStrings();
    auto matches = [&words] (const juce::String& text)
    {
        for (const auto& w : words)
            if (! text.toLowerCase().contains (w))
                return false;
        return true;
    };

    for (const auto& section : doc::container (session.root(), ids::SECTIONS))
    {
        const auto text = "Go to " + section.getProperty (ids::name).toString();
        if (matches (text + " section"))
        {
            const auto start = doc::getTick (section, ids::start);
            shown.push_back ({ text, "Section", [this, start] { session.setPlayhead (start); } });
        }
    }
    for (const auto& track : doc::container (session.root(), ids::TRACKS))
    {
        const auto text = "Select " + track.getProperty (ids::name).toString();
        if (matches (text + " track"))
        {
            const auto id = track.getProperty (ids::id).toString();
            shown.push_back ({ text, "Track", [this, id] { session.selectTrack (id); } });
        }
    }
    const auto tempo = session.tempo();
    for (const auto& comment : doc::container (session.root(), ids::COMMENTS))
    {
        const auto t = doc::getTick (comment, ids::t);
        const auto text = comment.getProperty (ids::text).toString();
        if (matches (text + " comment"))
            shown.push_back ({ text, "Comment at " + tempo.formatBarBeat (t), [this, t] { session.setPlayhead (t); } });
    }
    for (const auto& snapshot : doc::container (session.root(), ids::SNAPSHOTS))
    {
        const auto name = snapshot.getProperty (ids::name).toString();
        const auto text = "Restore " + name;
        if (matches (text + " snapshot"))
        {
            const auto id = snapshot.getProperty (ids::id).toString();
            shown.push_back ({ text, "Snapshot", [this, id, name]
            {
                session.project().beginGesture ("Restore snapshot");
                if (snapshots::restore (session.project(), id))
                    session.setStatus ("Restored " + name + ". The song before it is kept as \"Before restoring " + name + "\".");
            } });
        }
    }
    selected = 0;
    firstShown = 0;
    setSize (getWidth(), idealHeight());
    repaint();
}

int CommandPalette::idealHeight() const
{
    return 64 + rowHeight * juce::jlimit (1, maxRows, (int) shown.size()) + 6;
}

bool CommandPalette::runSelected()
{
    if (! juce::isPositiveAndBelow (selected, (int) shown.size()))
        return false;
    const auto action = shown[(size_t) selected].action;
    close();
    if (action)
        action();
    return true;
}

void CommandPalette::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    auto area = getLocalBounds().toFloat();

    // Soft shadow under the card.
    for (int i = 6; i > 0; --i)
    {
        g.setColour (juce::Colours::black.withAlpha (0.05f));
        g.fillRoundedRectangle (area.reduced ((float) (6 - i)).translated (0.0f, (float) i * 0.6f), Theme::paneRadius);
    }
    auto card = area.reduced (6.0f);
    g.setColour (c.raised);
    g.fillRoundedRectangle (card, Theme::paneRadius);

    auto list = getLocalBounds().reduced (12).withTrimmedTop (50);
    for (int i = firstShown; i < (int) shown.size() && i < firstShown + maxRows; ++i)
    {
        auto row = list.removeFromTop (rowHeight);
        if (i == selected)
        {
            g.setColour (c.text.withAlpha (0.09f));
            g.fillRoundedRectangle (row.toFloat(), 7.0f);
        }
        auto text = row.reduced (12, 0);
        g.setColour (c.dim);
        g.setFont (Theme::get().mono (11.5f));
        g.drawText (shown[(size_t) i].detail, text, juce::Justification::centredRight, false);
        g.setColour (c.text);
        g.setFont (Theme::get().control());
        g.drawText (shown[(size_t) i].text, text.withTrimmedRight (120), juce::Justification::centredLeft, true);
    }
    if (shown.empty())
    {
        g.setColour (c.dim);
        g.setFont (Theme::get().control());
        g.drawText ("Nothing matches.", list.removeFromTop (rowHeight), juce::Justification::centred, false);
    }
}

void CommandPalette::resized()
{
    search.setBounds (getLocalBounds().reduced (14).removeFromTop (40));
}

int CommandPalette::rowAt (juce::Point<int> p) const
{
    const auto list = getLocalBounds().reduced (12).withTrimmedTop (50);
    if (! list.contains (p))
        return -1;
    const int index = firstShown + (p.y - list.getY()) / rowHeight;
    return index < (int) shown.size() ? index : -1;
}

bool CommandPalette::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
    {
        const int count = (int) shown.size();
        if (count > 0)
        {
            selected = juce::jlimit (0, count - 1, selected + (key == juce::KeyPress::downKey ? 1 : -1));
            if (selected < firstShown)
                firstShown = selected;
            if (selected >= firstShown + maxRows)
                firstShown = selected - maxRows + 1;
            repaint();
        }
        return true;
    }
    if (key == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    return false;
}

void CommandPalette::mouseDown (const juce::MouseEvent& e)
{
    const int row = rowAt (e.getPosition());
    if (row >= 0)
    {
        selected = row;
        runSelected();
    }
}

void CommandPalette::mouseMove (const juce::MouseEvent& e)
{
    const int row = rowAt (e.getPosition());
    if (row >= 0 && row != selected)
    {
        selected = row;
        repaint();
    }
}
} // namespace take::ui
