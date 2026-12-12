#include "ui/panes/TopBar.h"

namespace take::ui
{
// ---- TransportDisplay ---------------------------------------------------------------------------------

namespace
{
    int tempoWidth()
    {
        auto& theme = Theme::get();
        return juce::GlyphArrangement::getStringWidthInt (theme.mono (13.0f, true), "000.0")
             + juce::GlyphArrangement::getStringWidthInt (theme.label(), "BPM") + 20;
    }

    int meterWidth()
    {
        return juce::GlyphArrangement::getStringWidthInt (Theme::get().mono (13.0f, true), "12/8") + 14;
    }
} // namespace

TransportDisplay::TransportDisplay (Session& s)
    : session (s)
{
    session.addListener (this);
    setWantsKeyboardFocus (true);
    setTitle ("Position, tempo and meter");
    setTooltip ("Drag the tempo up or down, or double-click to type it. Click the meter to change it.");
}

TransportDisplay::~TransportDisplay()
{
    session.removeListener (this);
}

int TransportDisplay::idealWidth() const
{
    auto& theme = Theme::get();
    const int counter = juce::GlyphArrangement::getStringWidthInt (theme.mono (18.0f, true), "000.0.0") + 6;
    const int clock = showClock ? juce::GlyphArrangement::getStringWidthInt (theme.mono (12.5f), "00:00.000") + 16 : 0;
    return 12 + counter + clock + 12 + tempoWidth() + meterWidth() + 4 + 8;
}


juce::Rectangle<int> TransportDisplay::meterArea() const
{
    return getLocalBounds().reduced (8, 0).removeFromRight (meterWidth());
}

juce::Rectangle<int> TransportDisplay::tempoArea() const
{
    auto r = getLocalBounds().reduced (8, 0);
    r.removeFromRight (meterWidth() + 4);
    return r.removeFromRight (tempoWidth());
}

void TransportDisplay::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    auto& theme = Theme::get();
    auto area = getLocalBounds().toFloat();
    g.setColour (c.well);
    g.fillRoundedRectangle (area, Theme::controlRadius);

    const auto tempo = session.tempo();
    const Tick now = session.playhead();

    auto r = getLocalBounds().reduced (12, 0);
    auto meter = meterArea();
    auto tempoBox = tempoArea();
    r.setRight (tempoBox.getX() - 6);

    g.setFont (theme.mono (18.0f, true));
    g.setColour (c.accent);
    const auto barBeat = tempo.formatBarBeat (now);
    const int bbWidth = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), barBeat) + 6;
    g.drawText (barBeat, r.removeFromLeft (bbWidth), juce::Justification::centredLeft, false);

    if (showClock)
    {
        g.setFont (theme.mono (12.5f));
        g.setColour (c.dim);
        g.drawText (tempo.formatClock (now), r.withTrimmedLeft (10), juce::Justification::centredLeft, false);
    }

    // Tempo
    g.setColour (c.text.withAlpha (draggingTempo ? 0.10f : 0.05f));
    g.fillRoundedRectangle (tempoBox.toFloat().reduced (0.0f, 9.0f), 6.0f);
    auto tb = tempoBox.reduced (6, 0);
    g.setFont (theme.mono (13.0f, true));
    g.setColour (c.text);
    auto bpmText = juce::String (tempo.bpm(), tempo.bpm() == std::floor (tempo.bpm()) ? 0 : 1);
    const int bpmLabel = juce::GlyphArrangement::getStringWidthInt (theme.label(), "BPM") + 5;
    g.drawText (bpmText, tb.removeFromLeft (tb.getWidth() - bpmLabel), juce::Justification::centredRight, false);
    g.setFont (theme.label());
    g.setColour (c.dim);
    g.drawText ("BPM", tb, juce::Justification::centredRight, false);

    // Meter
    g.setColour (c.text.withAlpha (0.05f));
    g.fillRoundedRectangle (meter.toFloat().reduced (0.0f, 9.0f), 6.0f);
    g.setFont (theme.mono (13.0f, true));
    g.setColour (c.text);
    g.drawText (juce::String (tempo.meter().num) + "/" + juce::String (tempo.meter().den), meter, juce::Justification::centred, false);

    if (hasKeyboardFocus (false))
        drawFocusRing (g, area, Theme::controlRadius);
}

void TransportDisplay::setTempo (double bpm, bool joinRapidEdits)
{
    bpm = juce::jlimit (20.0, 400.0, std::round (bpm * 10.0) / 10.0);
    auto& project = session.project();
    if (joinRapidEdits)
        project.beginControlEdit ("tempo", "Tempo");
    session.root().setProperty (ids::bpm, bpm, project.um());
}

void TransportDisplay::mouseDown (const juce::MouseEvent& e)
{
    if (meterArea().contains (e.getPosition()))
    {
        showMeterMenu();
        return;
    }
    if (tempoArea().contains (e.getPosition()))
    {
        session.project().beginGesture ("Tempo");
        dragStartBpm = session.tempo().bpm();
        draggingTempo = true;
        repaint();
    }
}

void TransportDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (! draggingTempo)
        return;
    const double bpm = std::round (dragStartBpm - e.getDistanceFromDragStartY() / 3.0);
    if (bpm != session.tempo().bpm())
        session.root().setProperty (ids::bpm, juce::jlimit (20.0, 400.0, bpm), session.project().um());
}

void TransportDisplay::mouseUp (const juce::MouseEvent&)
{
    draggingTempo = false;
    repaint();
}

void TransportDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    draggingTempo = false;
    if (! tempoArea().contains (e.getPosition()))
        return;

    tempoEditor = std::make_unique<juce::TextEditor>();
    tempoEditor->setTitle ("Tempo in BPM");
    tempoEditor->setFont (Theme::get().mono (13.0f, true));
    tempoEditor->setJustification (juce::Justification::centred);
    tempoEditor->setInputRestrictions (6, "0123456789.");
    tempoEditor->setText (juce::String (session.tempo().bpm()), false);
    tempoEditor->setBounds (tempoArea().reduced (2, 9));
    addAndMakeVisible (*tempoEditor);
    tempoEditor->selectAll();
    tempoEditor->grabKeyboardFocus();

    auto finish = [this] (bool commit)
    {
        if (tempoEditor == nullptr)
            return;
        const double value = tempoEditor->getText().getDoubleValue();
        auto* editor = tempoEditor.release();
        juce::MessageManager::callAsync ([editor] { delete editor; });
        if (commit && value > 0.0)
        {
            session.project().beginGesture ("Tempo");
            setTempo (value, false);
        }
        repaint();
    };
    tempoEditor->onReturnKey = [finish] { finish (true); };
    tempoEditor->onEscapeKey = [finish] { finish (false); };
    tempoEditor->onFocusLost = [finish] { finish (true); };
}

void TransportDisplay::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! tempoArea().contains (e.getPosition()) || wheel.deltaY == 0.0f)
        return;
    setTempo (session.tempo().bpm() + (wheel.deltaY > 0 ? 1.0 : -1.0), true);
}

bool TransportDisplay::keyPressed (const juce::KeyPress& key)
{
    // With the display focused, Up and Down change the tempo (the keyboard way to drag it).
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
    {
        setTempo (session.tempo().bpm() + (key == juce::KeyPress::upKey ? 1.0 : -1.0), true);
        return true;
    }
    return false;
}

void TransportDisplay::showMeterMenu()
{
    juce::PopupMenu menu;
    const auto current = session.tempo().meter();
    const std::pair<int, int> meters[] = { { 4, 4 }, { 3, 4 }, { 2, 4 }, { 6, 8 }, { 5, 4 }, { 7, 8 }, { 12, 8 } };
    for (const auto& m : meters)
    {
        const int num = m.first, den = m.second;
        menu.addItem (juce::String (num) + "/" + juce::String (den), true, current.num == num && current.den == den,
                      [this, num, den]
                      {
                          session.project().beginGesture ("Meter");
                          session.root().setProperty (ids::tsNum, num, session.project().um());
                          session.root().setProperty (ids::tsDen, den, session.project().um());
                      });
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

// ---- TopBar -------------------------------------------------------------------------------------------

TopBar::TopBar (Session& s)
    : session (s), transport (s)
{
    session.addListener (this);
    auto& commands = session.commands();

    menuButton.setValue ("take");
    menuButton.setTooltip ("The take menu: File, Edit, Region, Track, Transport, Workflows, View and Help");
    menuButton.buildMenu = [this] { return takeMenu(); };

    auto bind = [&commands] (juce::Button& b, const juce::String& id)
    {
        b.onClick = [&commands, id] { commands.run (id); };
    };
    bind (returnButton, "transport.return");
    bind (play, "transport.play");
    bind (record, "transport.record");
    bind (cycle, "transport.cycle");
    bind (metronome, "transport.metronome");
    bind (undoButton, "edit.undo");
    bind (redoButton, "edit.redo");
    bind (searchButton, "edit.search");

    cycle.setOnColour (Theme::get().c().accent);
    metronome.setOnColour (Theme::get().c().accent);
    record.setOnColour (Theme::get().c().record);

    toolButton.setLabel ("Tool");
    toolButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        for (auto [tool, id] : { std::pair { Tool::Pointer, "edit.toolPointer" }, std::pair { Tool::Split, "edit.toolSplit" },
                                 std::pair { Tool::Pencil, "edit.toolPencil" } })
        {
            juce::PopupMenu::Item item (Session::toolName (tool));
            item.isTicked = session.tool() == tool;
            item.shortcutKeyDescription = session.commands().shortcutText (id);
            const juce::String commandId (id);
            item.action = [this, commandId] { session.commands().run (commandId); };
            m.addItem (item);
        }
        return m;
    };

    createButton.setValue ("Create");
    createButton.setTooltip ("Generate: two takes of the song or a part, describe a sound, plugin ideas");
    createButton.buildMenu = [this] { return session.commands().menu ("Create"); };
    viewButton.setValue ("View");
    viewButton.buildMenu = [this] { return viewMenu(); };

    // Right-click the metronome for the count-in (used when recording).
    metronome.onRightClick = [this]
    {
        juce::PopupMenu m;
        const int current = (int) session.root().getProperty (ids::countIn, 0);
        m.addSectionHeader ("Count-in before recording");
        for (int bars : { 0, 1, 2 })
            m.addItem (bars == 0 ? juce::String ("Off") : juce::String (bars) + (bars == 1 ? " bar" : " bars"), true, current == bars,
                       [this, bars]
                       {
                           session.project().beginGesture ("Count-in");
                           session.root().setProperty (ids::countIn, bars, session.project().um());
                       });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&metronome));
    };

    for (auto* b : std::initializer_list<juce::Component*> { &menuButton, &returnButton, &play, &record, &cycle, &transport, &metronome,
                                                              &toolButton, &undoButton, &redoButton, &createButton, &viewButton, &searchButton })
        addAndMakeVisible (b);

    for (auto* b : { &menuButton, &toolButton, &createButton, &viewButton })
        b->setOnTopBar (true);
    for (auto* b : { &returnButton, &record, &cycle, &metronome, &undoButton, &redoButton, &searchButton })
        b->setOnTopBar (true);

    refresh();
}

TopBar::~TopBar()
{
    session.removeListener (this);
}

juce::PopupMenu TopBar::takeMenu() const
{
    juce::PopupMenu menu;
    for (const auto& name : CommandRegistry::menuOrder())
    {
        auto sub = session.commands().menu (name);
        if (sub.getNumItems() > 0)
            menu.addSubMenu (name, sub);
    }
    return menu;
}

juce::PopupMenu TopBar::viewMenu() const
{
    auto m = session.commands().menu ("View");
    // The user's own workspaces.
    juce::PopupMenu mine;
    for (const auto& w : session.userWorkspaces())
        mine.addItem (w.name, true, session.workspaceName() == w.name, [s = &session, w] { s->applyWorkspace (w); });
    if (mine.getNumItems() > 0)
        m.addSubMenu ("Your workspaces", mine);
    return m;
}

void TopBar::refresh()
{
    auto& commands = session.commands();
    const bool playing = session.isPlaying();
    play.setIcon (playing ? Icon::Stop : Icon::Play);
    play.setTooltip (commands.tooltip ("transport.play"));
    returnButton.setTooltip (commands.tooltip ("transport.return"));
    record.setToggleState (session.isRecording(), juce::dontSendNotification);
    record.setTooltip (session.isRecording() ? "Stop recording (R)" : "Record on the armed tracks (R). Right-click the metronome for a count-in.");
    cycle.setToggleState ((bool) session.root().getProperty (ids::loopOn, false), juce::dontSendNotification);
    cycle.setTooltip (commands.tooltip ("transport.cycle"));
    metronome.setToggleState (session.metronomeOn(), juce::dontSendNotification);
    metronome.setTooltip (commands.tooltip ("transport.metronome") + ". Right-click for the count-in.");
    toolButton.setValue (Session::toolName (session.tool()));
    toolButton.setTooltip ("Tool: Pointer (Ctrl+1), Split (Ctrl+2), Pencil (Ctrl+3)");
    undoButton.setEnabled (session.project().undo().canUndo());
    redoButton.setEnabled (session.project().undo().canRedo());
    undoButton.setTooltip (commands.tooltip ("edit.undo"));
    redoButton.setTooltip (commands.tooltip ("edit.redo"));
    viewButton.setTooltip ("Theme, text size and zoom");
    searchButton.setTooltip (commands.tooltip ("edit.search"));
    repaint (titleArea);
}

void TopBar::appearanceChanged()
{
    record.setOnColour (Theme::get().c().record);
    cycle.setOnColour (Theme::get().c().accent);
    metronome.setOnColour (Theme::get().c().accent);
    resized();
    repaint();
}

void TopBar::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    g.fillAll (c.topBar);

    g.setFont (Theme::get().sans (13.0f, true));
    g.setColour (c.topBarInk);
    auto title = session.title();
    g.drawFittedText (title, titleArea, juce::Justification::centredLeft, 1, 0.85f);
    if (session.isDirty())
    {
        const int w = juce::jmin (titleArea.getWidth(), juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), title));
        g.setColour (c.accent);
        g.fillEllipse ((float) (titleArea.getX() + w + 7), (float) titleArea.getCentreY() - 3.0f, 6.0f, 6.0f);
    }
}

void TopBar::resized()
{
    auto r = getLocalBounds().reduced (12, 10);
    const int h = r.getHeight();
    const int gap = 6;

    // Left: the take menu and the song's name.
    menuButton.setBounds (r.removeFromLeft (84));
    r.removeFromLeft (10);

    // Right: tool, undo, redo, view, search.
    auto right = r;
    searchButton.setBounds (right.removeFromRight (h));
    right.removeFromRight (gap);
    viewButton.setBounds (right.removeFromRight (82));
    right.removeFromRight (gap);
    createButton.setBounds (right.removeFromRight (94));
    right.removeFromRight (gap);
    redoButton.setBounds (right.removeFromRight (h));
    right.removeFromRight (2);
    undoButton.setBounds (right.removeFromRight (h));
    right.removeFromRight (gap);
    toolButton.setBounds (right.removeFromRight (juce::jmax (124, toolButton.idealWidth())));
    const int rightStart = toolButton.getX() - 12;

    // Middle: return, play, cycle, display, metronome. Centred, unless that would collide.
    transport.setShowClock (getWidth() >= compactBelow);
    const int clusterWidth = h + gap + h + gap + h + gap + h + gap + transport.idealWidth() + gap + h;
    const int titleMin = 90;
    int x = (getWidth() - clusterWidth) / 2;
    x = juce::jmin (x, rightStart - clusterWidth);
    x = juce::jmax (x, r.getX() + titleMin);

    auto middle = juce::Rectangle<int> (x, r.getY(), clusterWidth, h);
    returnButton.setBounds (middle.removeFromLeft (h));
    middle.removeFromLeft (gap);
    play.setBounds (middle.removeFromLeft (h).expanded (2));
    middle.removeFromLeft (gap);
    record.setBounds (middle.removeFromLeft (h));
    middle.removeFromLeft (gap);
    cycle.setBounds (middle.removeFromLeft (h));
    middle.removeFromLeft (gap);
    transport.setBounds (middle.removeFromLeft (transport.idealWidth()));
    middle.removeFromLeft (gap);
    metronome.setBounds (middle.removeFromLeft (h));

    titleArea = juce::Rectangle<int> (r.getX(), r.getY(), juce::jmax (0, x - r.getX() - 16), h);
}
} // namespace take::ui
