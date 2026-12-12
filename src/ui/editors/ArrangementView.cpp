#include "ui/editors/ArrangementView.h"
#include "core/Automation.h"
#include "core/Fades.h"
#include "core/Hash.h"
#include "core/Pattern.h"
#include "core/RegionEdits.h"
#include "engine/Dsp.h"

namespace take::ui
{
namespace
{
    juce::String idOf (const juce::ValueTree& node) { return node.getProperty (ids::id).toString(); }
    Tick startOf (const juce::ValueTree& c) { return doc::getTick (c, ids::start); }
    Tick endOf (const juce::ValueTree& c) { return startOf (c) + doc::getTick (c, ids::length); }

    juce::String kindLabel (const juce::ValueTree& track)
    {
        switch (doc::kindOf (track))
        {
            case TrackKind::Audio: return "Audio";
            case TrackKind::Midi:  return "Instrument";
            case TrackKind::Drums: return "Drum machine";
            case TrackKind::Group: return "Group";
        }
        return {};
    }
} // namespace

// ---- TrackHeader ---------------------------------------------------------------------------------------

class TrackHeader : public juce::Component
{
public:
    TrackHeader (Session& s, juce::ValueTree t)
        : session (s), track (std::move (t))
    {
        const auto& c = Theme::get().c();
        mute = std::make_unique<LetterToggle> ("Mute", "M", c.dim);
        solo = std::make_unique<LetterToggle> ("Solo", "S", c.accent);
        arm = std::make_unique<LetterToggle> ("Arm for recording", "R", c.record);
        monitor = std::make_unique<LetterToggle> ("Input monitoring", "I", juce::Colour (0xff8fb8de));
        for (auto* b : { mute.get(), solo.get(), arm.get(), monitor.get() })
            addAndMakeVisible (b);

        mute->onClick = [this] { toggle (ids::mute, "Mute"); };
        solo->onClick = [this] { toggle (ids::solo, "Solo"); };
        arm->onClick = [this] { session.setArm (idOf (track), ! (bool) track.getProperty (ids::arm, false)); };
        monitor->onClick = [this] { session.setMonitor (idOf (track), ! (bool) track.getProperty (ids::monitor, false)); };
        mute->setTooltip ("Mute this track (M)");
        solo->setTooltip ("Solo this track (S)");
        arm->setTooltip ("Arm for recording (Ctrl+Alt+R). Opens the audio input the first time.");
        monitor->setTooltip ("Hear the input while armed (Ctrl+Alt+I)");

        if (doc::kindOf (track) == TrackKind::Group)
        {
            collapse = std::make_unique<IconButton> ("Collapse group", Icon::Expanded);
            collapse->onClick = [this]
            {
                session.project().beginGesture ("Collapse group");
                track.setProperty (ids::collapsed, ! (bool) track.getProperty (ids::collapsed, false), session.project().um());
            };
            addAndMakeVisible (*collapse);
        }

        setTitle (track.getProperty (ids::name).toString());
        refresh();
    }

    void refresh()
    {
        mute->setToggleState ((bool) track.getProperty (ids::mute, false), juce::dontSendNotification);
        solo->setToggleState ((bool) track.getProperty (ids::solo, false), juce::dontSendNotification);
        arm->setToggleState ((bool) track.getProperty (ids::arm, false), juce::dontSendNotification);
        monitor->setToggleState ((bool) track.getProperty (ids::monitor, false), juce::dontSendNotification);
        const bool audio = doc::kindOf (track) == TrackKind::Audio;
        arm->setVisible (doc::kindOf (track) != TrackKind::Group);   // instrument tracks record from keyboards
        monitor->setVisible (audio);
        if (collapse != nullptr)
        {
            const bool collapsed = track.getProperty (ids::collapsed, false);
            collapse->setIcon (collapsed ? Icon::Collapsed : Icon::Expanded);
            collapse->setTooltip (collapsed ? "Show the group's tracks" : "Hide the group's tracks");
        }
        setTitle (track.getProperty (ids::name).toString());
        repaint();
    }

    void toggle (const juce::Identifier& id, const juce::String& name)
    {
        session.project().beginGesture (name);
        track.setProperty (id, ! (bool) track.getProperty (id, false), session.project().um());
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = Theme::get().c();
        const bool selected = session.selectedTrack() == idOf (track);
        g.setColour (selected ? c.raised : c.panel);
        g.fillRect (getLocalBounds().withTrimmedBottom (1));
        g.setColour (c.canvas.withAlpha (0.6f));
        g.fillRect (getLocalBounds().removeFromBottom (1));

        const bool member = track.getProperty (ids::group).toString().isNotEmpty();
        auto r = getLocalBounds().withTrimmedBottom (1);
        if (member)
            r.removeFromLeft (14);
        g.setColour (Theme::get().trackColour (track));
        g.fillRoundedRectangle (r.removeFromLeft (4).reduced (0, 6).toFloat(), 2.0f);

        r.removeFromLeft (collapse != nullptr ? 34 : 12);
        r.removeFromRight (rightControlsWidth() + 6);
        auto top = r.withHeight (juce::jmin (r.getHeight(), 40)).withY (r.getY() + juce::jmax (0, (juce::jmin (r.getHeight(), 72) - 40) / 2));
        g.setColour (c.text);
        g.setFont (Theme::get().sans (13.0f, true));
        g.drawFittedText (track.getProperty (ids::name).toString(), top.removeFromTop (20), juce::Justification::bottomLeft, 1, 0.9f);
        g.setColour (c.dim);
        g.setFont (Theme::get().label());
        g.drawFittedText (kindLabel (track), top.removeFromTop (18), juce::Justification::centredLeft, 1, 0.9f);

        if (hasKeyboardFocus (false))
            drawFocusRing (g, getLocalBounds().toFloat().reduced (2.0f), 6.0f);
    }

    int rightControlsWidth() const { return 2 * 24 + 2 * 24 + 10; }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedBottom (1);
        const bool member = track.getProperty (ids::group).toString().isNotEmpty();
        if (member)
            r.removeFromLeft (14);
        r.removeFromLeft (4);
        if (collapse != nullptr)
            collapse->setBounds (r.removeFromLeft (30).withSizeKeepingCentre (26, 26).translated (2, 0));

        // M S R I in fixed places at the right.
        auto controls = r.removeFromRight (rightControlsWidth()).withTrimmedRight (8);
        auto line = controls.withSizeKeepingCentre (controls.getWidth(), 20).withY (r.getY() + juce::jmin (r.getHeight(), 72) / 2 - 10);
        for (auto* b : { mute.get(), solo.get(), arm.get(), monitor.get() })
        {
            b->setBounds (line.removeFromLeft (22));
            line.removeFromLeft (2);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        session.selectTrack (idOf (track));
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            m.addItem ("Rename track", [this] { renameTrack(); });
            m.addItem ("Delete track", [this]
            {
                session.project().beginGesture ("Delete track");
                track.getParent().removeChild (track, session.project().um());
            });
            m.showMenuAsync (juce::PopupMenu::Options());
        }
    }

    void mouseDoubleClick (const juce::MouseEvent&) override { renameTrack(); }

    void renameTrack()
    {
        editor = std::make_unique<juce::TextEditor>();
        editor->setFont (Theme::get().sans (13.0f, true));
        editor->setText (track.getProperty (ids::name).toString(), false);
        editor->setBounds (getLocalBounds().reduced (collapse != nullptr ? 38 : 16, 0).withTrimmedRight (rightControlsWidth() - 20).withSizeKeepingCentre (getWidth() - rightControlsWidth() - 30, 24));
        addAndMakeVisible (*editor);
        editor->selectAll();
        editor->grabKeyboardFocus();
        auto done = [this] (bool commit)
        {
            if (editor == nullptr)
                return;
            const auto text = editor->getText().trim();
            auto* e = editor.release();
            juce::MessageManager::callAsync ([e] { delete e; });
            if (commit && text.isNotEmpty() && text != track.getProperty (ids::name).toString())
            {
                session.project().beginGesture ("Rename track");
                track.setProperty (ids::name, text, session.project().um());
            }
        };
        editor->onReturnKey = [done] { done (true); };
        editor->onEscapeKey = [done] { done (false); };
        editor->onFocusLost = [done] { done (true); };
    }

    Session& session;
    juce::ValueTree track;
    std::unique_ptr<LetterToggle> mute, solo, arm, monitor;
    std::unique_ptr<IconButton> collapse;
    std::unique_ptr<juce::TextEditor> editor;
};

// ---- ArrangementView -----------------------------------------------------------------------------------

ArrangementView::ArrangementView (Session& s)
    : session (s)
{
    session.addListener (this);
    setTitle ("Arrangement");
    setWantsKeyboardFocus (true);

    headerColumn.setInterceptsMouseClicks (false, true);
    addAndMakeVisible (headerColumn);
    addAndMakeVisible (hScroll);
    addAndMakeVisible (vScroll);
    hScroll.addListener (this);
    vScroll.addListener (this);
    hScroll.setAutoHide (false);
    vScroll.setAutoHide (true);

    generate.onClick = [this] { session.commands().run ("create.song"); };
    addInstrument.onClick = [this] { session.commands().run ("track.newInstrument"); };
    addAudio.onClick = [this]
    {
        session.commands().run ("track.newAudio");
        session.setArm (session.selectedTrack(), true);
    };
    importFiles.onClick = [this] { session.commands().run ("file.import"); };
    generate.setTooltip ("Two takes of a whole song, written for you (Ctrl+Shift+G)");
    importFiles.setTooltip ("Audio or MIDI files as new tracks (Ctrl+I)");
    openDemo.onClick = [this] { session.commands().run ("file.demo"); };
    addInstrument.setTooltip ("A new instrument track with Felt Keys (Ctrl+Alt+M)");
    addAudio.setTooltip ("A new audio track, armed for recording (Ctrl+Alt+A)");
    openDemo.setTooltip ("Open Low Water, a short demo song");
    for (auto* b : { &generate, &addAudio, &addInstrument, &importFiles, &openDemo })
        addChildComponent (b);

    rebuildRows();
}

ArrangementView::~ArrangementView()
{
    session.removeListener (this);
}

// ---- geometry -------------------------------------------------------------------------------------------

juce::Rectangle<int> ArrangementView::sectionsArea() const
{
    return { headerWidth, 0, getWidth() - headerWidth - scrollbarSize, sectionHeight };
}

juce::Rectangle<int> ArrangementView::rulerArea() const
{
    return { headerWidth, sectionHeight, getWidth() - headerWidth - scrollbarSize, rulerHeight };
}

juce::Rectangle<int> ArrangementView::lanesArea() const
{
    const int top = sectionHeight + rulerHeight;
    return { headerWidth, top, getWidth() - headerWidth - scrollbarSize, getHeight() - top - scrollbarSize };
}

int ArrangementView::xForTick (Tick t) const
{
    return headerWidth + (int) std::floor (session.axis().tickToX (t));
}

Tick ArrangementView::tickAtX (int x) const
{
    return session.axis().xToTick ((double) (x - headerWidth));
}

juce::Rectangle<int> ArrangementView::rowBounds (const juce::String& trackId) const
{
    const auto lanes = lanesArea();
    for (const auto& row : rowList)
        if (idOf (row.track) == trackId)
            return { lanes.getX(), lanes.getY() + row.y - scrollY, lanes.getWidth(), row.height };
    return {};
}

juce::Rectangle<int> ArrangementView::regionBounds (const juce::String& regionId) const
{
    const auto clip = doc::findById (session.root(), regionId);
    if (! clip.hasType (ids::CLIP))
        return {};
    const auto row = rowBounds (idOf (doc::trackOf (clip)));
    if (row.isEmpty())
        return {};
    const int x1 = xForTick (startOf (clip)), x2 = xForTick (endOf (clip));
    const int lane = autoLaneBounds (idOf (doc::trackOf (clip))).getHeight();
    return { x1, row.getY() + 2, juce::jmax (2, x2 - x1), row.getHeight() - 5 - lane };
}

juce::Rectangle<int> ArrangementView::autoLaneBounds (const juce::String& trackId) const
{
    for (const auto& row : rowList)
        if (idOf (row.track) == trackId && row.lane > 0)
            return rowBounds (trackId).removeFromBottom (row.lane).withTrimmedBottom (1);
    return {};
}

juce::Rectangle<int> ArrangementView::autoLaneNameBounds (const juce::String& trackId) const
{
    const auto lane = autoLaneBounds (trackId);
    return lane.isEmpty() ? lane : juce::Rectangle<int> (lane.getX() + 6, lane.getY() + 5, 150, 20);
}

const ArrangementView::Row* ArrangementView::rowAt (int y) const
{
    const auto lanes = lanesArea();
    for (const auto& row : rowList)
    {
        const int top = lanes.getY() + row.y - scrollY;
        if (y >= top && y < top + row.height)
            return &row;
    }
    return nullptr;
}

juce::Array<juce::ValueTree> ArrangementView::visibleRegions (const Row& row) const
{
    juce::Array<juce::ValueTree> result;
    for (const auto& clip : row.track.getChildWithName (ids::CLIPS))
        if (clip.hasType (ids::CLIP))
            result.add (clip);
    return result;
}

ArrangementView::Hit ArrangementView::hitTest (juce::Point<int> p) const
{
    Hit hit;
    const auto* row = rowAt (p.y);
    if (row == nullptr)
        return hit;
    hit.track = row->track;

    // Later regions are drawn on top, so test them first.
    auto regions = visibleRegions (*row);
    for (int i = regions.size(); --i >= 0;)
    {
        const auto bounds = regionBounds (idOf (regions[i]));
        if (bounds.contains (p))
        {
            hit.region = regions[i];
            const int edge = bounds.getWidth() > 24 ? 7 : 3;
            hit.nearStart = p.x < bounds.getX() + edge;
            hit.nearEnd = p.x >= bounds.getRight() - edge;
            break;
        }
    }
    return hit;
}

// ---- rows and headers ----------------------------------------------------------------------------------

void ArrangementView::rebuildRows()
{
    rowList.clear();
    int y = 0;
    juce::StringArray collapsedGroups;
    for (const auto& track : doc::container (session.root(), ids::TRACKS))
    {
        if (! track.hasType (ids::TRACK))
            continue;
        const auto group = track.getProperty (ids::group).toString();
        if (doc::kindOf (track) == TrackKind::Group && (bool) track.getProperty (ids::collapsed, false))
            collapsedGroups.add (idOf (track));
        if (group.isNotEmpty() && collapsedGroups.contains (group))
            continue;

        Row row;
        row.track = track;
        row.y = y;
        row.member = group.isNotEmpty();
        row.height = doc::kindOf (track) == TrackKind::Group ? groupRowHeight
                                                              : juce::jlimit (40, 240, (int) track.getProperty (ids::height, 72));
        row.lane = (bool) track.getProperty (ids::showAuto, false) ? autoLaneHeight : 0;
        row.height += row.lane;
        rowList.push_back (row);
        y += row.height;
    }
    contentHeight = y;
    scrollY = juce::jlimit (0, juce::jmax (0, contentHeight - lanesArea().getHeight() + 40), scrollY);
    rebuildHeaders();
    showEmptyState();
    updateScrollbars();
}

void ArrangementView::rebuildHeaders()
{
    // Keep headers of tracks that still exist (so focus survives), make new ones, drop old ones.
    std::vector<std::unique_ptr<TrackHeader>> next;
    for (const auto& row : rowList)
    {
        std::unique_ptr<TrackHeader> header;
        for (auto& h : headers)
            if (h != nullptr && h->track == row.track)
                header = std::move (h);
        if (header == nullptr)
        {
            header = std::make_unique<TrackHeader> (session, row.track);
            headerColumn.addAndMakeVisible (*header);
        }
        header->refresh();
        next.push_back (std::move (header));
    }
    headers = std::move (next);
    layoutHeaders();
}

void ArrangementView::layoutHeaders()
{
    const auto lanes = lanesArea();
    headerColumn.setBounds (0, lanes.getY(), headerWidth, lanes.getHeight());
    for (size_t i = 0; i < headers.size() && i < rowList.size(); ++i)
        headers[i]->setBounds (0, rowList[i].y - scrollY, headerWidth, rowList[i].height);
}

void ArrangementView::showEmptyState()
{
    const bool empty = rowList.empty();
    const std::initializer_list<SoftButton*> buttons { &generate, &addAudio, &addInstrument, &importFiles };
    for (auto* b : buttons)
        b->setVisible (empty);
    openDemo.setVisible (empty);
    if (! empty)
        return;
    const auto lanes = lanesArea();
    int w = 0;
    for (auto* b : buttons)
        w += b->idealWidth() + 10;
    auto r = juce::Rectangle<int> (w - 10, 36).withCentre (lanes.getCentre().translated (0, 14));
    for (auto* b : buttons)
    {
        b->setBounds (r.removeFromLeft (b->idealWidth()));
        r.removeFromLeft (10);
    }
    openDemo.setBounds (juce::Rectangle<int> (openDemo.idealWidth(), 32).withCentre (lanes.getCentre().translated (0, 62)));
}

void ArrangementView::updateScrollbars()
{
    const auto lanes = lanesArea();
    const auto tempo = session.tempo();
    const Tick songEnd = std::max<Tick> (projectEndTick (session.root()), tempo.ticksPerBar() * 8);
    const double visibleTicks = lanes.getWidth() / session.axis().pixelsPerTick();
    hScroll.setRangeLimits (0.0, (double) songEnd + visibleTicks * 0.75, juce::dontSendNotification);
    hScroll.setCurrentRange ((double) session.axis().leftTick(), visibleTicks, juce::dontSendNotification);
    vScroll.setRangeLimits (0.0, (double) juce::jmax (contentHeight + 40, lanes.getHeight()), juce::dontSendNotification);
    vScroll.setCurrentRange ((double) scrollY, (double) lanes.getHeight(), juce::dontSendNotification);
}

void ArrangementView::scrollBarMoved (juce::ScrollBar* bar, double newRangeStart)
{
    if (bar == &hScroll)
    {
        auto axis = session.axis();
        axis.setLeftTick ((Tick) newRangeStart);
        session.setAxis (axis);
    }
    else
    {
        scrollY = (int) newRangeStart;
        layoutHeaders();
        repaint();
    }
}

// ---- Session listener ----------------------------------------------------------------------------------

void ArrangementView::documentChanged()
{
    rebuildRows();
    repaint();
}

void ArrangementView::documentReplaced()
{
    finishRename (false);
    headers.clear();
    scrollY = 0;
    rebuildRows();
    zoomToFit();
    repaint();
}

void ArrangementView::viewChanged()
{
    updateScrollbars();
    repaint();
}

void ArrangementView::appearanceChanged()
{
    for (auto& h : headers)
        h->repaint();
    repaint();
}

void ArrangementView::transportMoved()
{
    // Follow the playhead while playing.
    if (session.isPlaying())
    {
        const int x = xForTick (session.playhead());
        const auto lanes = lanesArea();
        if (x > lanes.getRight() - 30 || x < lanes.getX())
        {
            auto axis = session.axis();
            axis.setLeftTick (session.playhead() - (Tick) (lanes.getWidth() * 0.1 / axis.pixelsPerTick()));
            session.setAxis (axis);
        }
    }
    repaint (juce::Rectangle<int> (headerWidth, 0, getWidth() - headerWidth, getHeight()));
}

// ---- zoom and scroll -----------------------------------------------------------------------------------

void ArrangementView::zoomBy (double factor, int aroundX)
{
    auto axis = session.axis();
    axis.zoomAround ((double) (aroundX - headerWidth), factor);
    if (axis.leftTick() < 0)
        axis.setLeftTick (0);
    session.setAxis (axis);
}

void ArrangementView::zoomToFit()
{
    const auto tempo = session.tempo();
    const Tick end = std::max<Tick> (projectEndTick (session.root()), tempo.ticksPerBar() * 8);
    const int width = juce::jmax (200, lanesArea().getWidth() - 40);
    TimeAxis axis (width / ((double) end / kTicksPerQuarter), 0);
    session.setAxis (axis);
}

void ArrangementView::scrollToShow (Tick t)
{
    const auto lanes = lanesArea();
    const int x = xForTick (t);
    if (x < lanes.getX() || x > lanes.getRight() - 20)
    {
        auto axis = session.axis();
        axis.setLeftTick (std::max<Tick> (0, t - (Tick) (lanes.getWidth() * 0.2 / axis.pixelsPerTick())));
        session.setAxis (axis);
    }
}

// ---- layout --------------------------------------------------------------------------------------------

void ArrangementView::resized()
{
    const auto lanes = lanesArea();
    hScroll.setBounds (lanes.getX(), lanes.getBottom(), lanes.getWidth(), scrollbarSize);
    vScroll.setBounds (lanes.getRight(), lanes.getY(), scrollbarSize, lanes.getHeight());
    layoutHeaders();
    showEmptyState();
    updateScrollbars();
    if (renameEditor != nullptr)
        finishRename (true);
}

// ---- painting ------------------------------------------------------------------------------------------

void ArrangementView::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    g.fillAll (c.arrangement);

    // Header column and the corner above it.
    g.setColour (c.panel);
    g.fillRect (0, 0, headerWidth, getHeight());
    g.setColour (c.dim);
    g.setFont (Theme::get().label());
    g.drawText ("Tracks", juce::Rectangle<int> (16, sectionHeight, headerWidth - 32, rulerHeight), juce::Justification::centredLeft, false);
    g.setColour (c.canvas.withAlpha (0.6f));
    g.fillRect (headerWidth - 1, 0, 1, getHeight());
    g.fillRect (0, sectionHeight + rulerHeight - 1, getWidth(), 1);

    paintSections (g);
    paintRuler (g);
    paintLanes (g);

    if (rowList.empty())
    {
        g.setColour (c.text);
        g.setFont (Theme::get().sans (17.0f, true));
        g.drawText ("Start a song", lanesArea().withSizeKeepingCentre (400, 30).translated (0, -30), juce::Justification::centred, false);
    }

    if (hasKeyboardFocus (false))
        drawFocusRing (g, lanesArea().toFloat().reduced (1.0f), 4.0f);
}

void ArrangementView::paintSections (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    const auto area = sectionsArea();
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (area);

    for (const auto& section : doc::container (session.root(), ids::SECTIONS))
    {
        const int x1 = xForTick (startOf (section));
        const int x2 = xForTick (doc::getTick (section, ids::end));
        auto r = juce::Rectangle<int> (x1, area.getY() + 3, juce::jmax (2, x2 - x1 - 2), area.getHeight() - 5);
        g.setColour (c.raised);
        g.fillRoundedRectangle (r.toFloat(), 5.0f);
        g.setColour (c.text);
        g.setFont (Theme::get().sans (11.5f, true));
        g.drawFittedText (section.getProperty (ids::name).toString(), r.reduced (7, 0), juce::Justification::centredLeft, 1, 0.9f);
    }
}

void ArrangementView::paintRuler (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    const auto area = rulerArea();
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (area);

    const auto tempo = session.tempo();
    const Tick bar = tempo.ticksPerBar();
    const Tick first = std::max<Tick> (0, gridLineAtOrBefore (tickAtX (area.getX()), bar));
    const Tick last = tickAtX (area.getRight());
    const double barWidth = session.axis().ticksToWidth (bar);
    const int labelEvery = barWidth >= 34 ? 1 : barWidth >= 17 ? 2 : barWidth >= 8 ? 4 : barWidth >= 4 ? 8 : 16;

    // Cycle band
    const Tick ls = doc::getTick (session.root(), ids::loopStart), le = doc::getTick (session.root(), ids::loopEnd);
    if (le > ls)
    {
        const bool on = session.root().getProperty (ids::loopOn, false);
        auto band = juce::Rectangle<int> (xForTick (ls), area.getY() + 2, xForTick (le) - xForTick (ls), cycleBandHeight);
        g.setColour (on ? c.accent : c.text.withAlpha (0.16f));
        g.fillRoundedRectangle (band.toFloat(), 3.0f);
    }

    // Punch range: a red line under the cycle band.
    if ((bool) session.root().getProperty (ids::punchOn, false))
    {
        const Tick pi = doc::getTick (session.root(), ids::punchIn), po = doc::getTick (session.root(), ids::punchOut);
        if (po > pi)
        {
            g.setColour (c.record);
            g.fillRoundedRectangle (juce::Rectangle<int> (xForTick (pi), area.getY() + cycleBandHeight + 3, xForTick (po) - xForTick (pi), 3).toFloat(), 1.5f);
        }
    }

    g.setFont (Theme::get().mono (11.0f));
    for (Tick t = first; t <= last; t += bar)
    {
        const int x = xForTick (t);
        const int barNumber = (int) (t / bar) + 1;
        const bool labelled = (barNumber - 1) % labelEvery == 0;
        g.setColour (c.dim.withAlpha (labelled ? 0.7f : 0.3f));
        g.fillRect (x, area.getBottom() - (labelled ? 12 : 6), 1, labelled ? 12 : 6);
        if (labelled)
        {
            g.setColour (c.dim);
            g.drawText (juce::String (barNumber), x + 4, area.getY() + cycleBandHeight + 3, 40, area.getHeight() - cycleBandHeight - 4,
                        juce::Justification::centredLeft, false);
        }
    }

    // Comments: small speech marks at the bottom of the ruler.
    for (const auto& comment : doc::container (session.root(), ids::COMMENTS))
    {
        const auto r = commentBounds (idOf (comment)).toFloat();
        if (r.getRight() < (float) area.getX() || r.getX() > (float) area.getRight())
            continue;
        juce::Path bubble;
        bubble.addRoundedRectangle (r.withTrimmedBottom (3.0f), 2.5f);
        bubble.addTriangle (r.getX() + 2.0f, r.getBottom() - 4.0f, r.getX() + 7.0f, r.getBottom() - 4.0f, r.getX() + 2.0f, r.getBottom());
        g.setColour (c.text.withAlpha (0.85f));
        g.fillPath (bubble);
        g.setColour (c.arrangement);
        for (int line = 0; line < 2; ++line)
            g.fillRect (r.getX() + 3.0f, r.getY() + 3.0f + (float) line * 3.0f, r.getWidth() - 6.0f - (float) line * 3.0f, 1.2f);
    }

    // Playhead marker
    const int px = xForTick (session.playhead());
    juce::Path tri;
    tri.addTriangle ((float) px - 5.0f, (float) area.getBottom() - 9.0f, (float) px + 5.0f, (float) area.getBottom() - 9.0f,
                     (float) px, (float) area.getBottom());
    g.setColour (c.accent);
    g.fillPath (tri);
}

void ArrangementView::paintLanes (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    const auto lanes = lanesArea();
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (lanes);

    // Row backgrounds
    for (const auto& row : rowList)
    {
        const int top = lanes.getY() + row.y - scrollY;
        if (top > lanes.getBottom() || top + row.height < lanes.getY())
            continue;
        if (doc::kindOf (row.track) == TrackKind::Group)
        {
            g.setColour (c.text.withAlpha (0.025f));
            g.fillRect (lanes.getX(), top, lanes.getWidth(), row.height);
        }
        if (session.selectedTrack() == idOf (row.track))
        {
            g.setColour (c.text.withAlpha (0.03f));
            g.fillRect (lanes.getX(), top, lanes.getWidth(), row.height);
        }
        g.setColour (c.canvas.withAlpha (0.5f));
        g.fillRect (lanes.getX(), top + row.height - 1, lanes.getWidth(), 1);
    }

    // Grid: bars strong, the snap grid light.
    const auto tempo = session.tempo();
    const Tick bar = tempo.ticksPerBar();
    const Tick grid = session.grid();
    const Tick first = std::max<Tick> (0, gridLineAtOrBefore (tickAtX (lanes.getX()), grid));
    const Tick last = tickAtX (lanes.getRight());
    const int gridBottom = juce::jmin (lanes.getBottom(), lanes.getY() + contentHeight - scrollY);
    for (Tick t = first; t <= last; t += grid)
    {
        g.setColour (t % bar == 0 ? c.gridStrong : c.grid);
        g.fillRect (xForTick (t), lanes.getY(), 1, gridBottom - lanes.getY());
    }

    // Cycle range shading
    if ((bool) session.root().getProperty (ids::loopOn, false))
    {
        const int x1 = xForTick (doc::getTick (session.root(), ids::loopStart));
        const int x2 = xForTick (doc::getTick (session.root(), ids::loopEnd));
        g.setColour (c.accent.withAlpha (0.04f));
        g.fillRect (x1, lanes.getY(), x2 - x1, gridBottom - lanes.getY());
    }

    // Regions
    for (const auto& row : rowList)
    {
        const int top = lanes.getY() + row.y - scrollY;
        if (top > lanes.getBottom() || top + row.height < lanes.getY())
            continue;
        for (const auto& clip : visibleRegions (row))
        {
            const auto r = regionBounds (idOf (clip));
            if (r.getRight() < lanes.getX() || r.getX() > lanes.getRight())
                continue;
            paintRegion (g, clip, row.track, r);
        }
    }

    // A generated take, drawn as notes over the song (the two takes popup is comparing it).
    if (const auto* take = session.shownTake(); take != nullptr && session.shownPlan() != nullptr)
    {
        const auto& plan = *session.shownPlan();
        const Tick takeBar = session.tempo().ticksPerBar();
        const int x1 = xForTick ((Tick) plan.firstBar * takeBar), x2 = xForTick ((Tick) (plan.firstBar + plan.numBars) * takeBar);
        for (const auto& part : take->parts)
        {
            const auto row = rowBounds (part.trackId);
            if (row.isEmpty())
                continue;
            const auto area = juce::Rectangle<int> (x1, row.getY() + 2, x2 - x1, row.getHeight() - 5);
            g.setColour (c.arrangement.withAlpha (0.82f));
            g.fillRoundedRectangle (area.toFloat(), Theme::regionRadius);
            g.setColour (c.accent.withAlpha (0.6f));
            g.drawRoundedRectangle (area.toFloat().reduced (0.5f), Theme::regionRadius, 1.0f);
            int lo = 127, hi = 0;
            for (const auto& n : part.notes)
            {
                lo = std::min (lo, n.pitch);
                hi = std::max (hi, n.pitch);
            }
            const float rowH = juce::jmin (4.0f, (float) (area.getHeight() - 8) / (float) juce::jmax (1, hi - lo + 1));
            g.setColour (c.accent);
            for (const auto& n : part.notes)
            {
                const int nx = xForTick (n.t), nw = juce::jmax (2, xForTick (n.t + n.d) - nx - 1);
                const float y = (float) area.getBottom() - 4.0f - (float) (n.pitch - lo + 1) * rowH;
                g.fillRect ((float) nx, y, (float) nw, juce::jmax (1.5f, rowH - 0.5f));
            }
        }
    }

    // Automation lanes
    for (const auto& row : rowList)
        if (row.lane > 0)
            paintAutoLane (g, row);

    // Recording: red over the armed audio tracks, from where recording started to the playhead.
    if (session.isRecording())
    {
        const int x1 = xForTick (session.recordStart()), x2 = xForTick (session.playhead());
        for (const auto& row : rowList)
        {
            if (doc::kindOf (row.track) != TrackKind::Audio || ! (bool) row.track.getProperty (ids::arm, false) || x2 <= x1)
                continue;
            const auto r = juce::Rectangle<int> (x1, lanes.getY() + row.y - scrollY + 2, x2 - x1, row.height - 5);
            g.setColour (c.record.withAlpha (0.35f));
            g.fillRoundedRectangle (r.toFloat(), Theme::regionRadius);
            g.setColour (c.record);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), Theme::regionRadius, 1.0f);
            g.setColour (c.text);
            g.setFont (Theme::get().sans (11.5f, true));
            g.drawText ("Recording", r.reduced (6, 2).removeFromTop (14), juce::Justification::centredLeft, true);
        }
    }

    // Marquee
    if (drag == Drag::Marquee && ! marquee.isEmpty())
    {
        g.setColour (c.text.withAlpha (0.06f));
        g.fillRect (marquee);
        g.setColour (c.text.withAlpha (0.35f));
        g.drawRect (marquee, 1);
    }

    // Playhead
    const int px = xForTick (session.playhead());
    g.setColour (c.accent);
    g.fillRect (px, lanes.getY(), 1, lanes.getHeight());
}

void ArrangementView::paintRegion (juce::Graphics& g, const juce::ValueTree& clip, const juce::ValueTree& track, juce::Rectangle<int> r)
{
    const auto& c = Theme::get().c();
    const bool selected = session.isRegionSelected (idOf (clip));
    const bool muted = clip.getProperty (ids::mute, false);
    const bool locked = doc::isRegionLocked (clip);

    auto colour = Theme::get().trackColour (track);
    if (muted)
        colour = colour.withSaturation (colour.getSaturation() * 0.3f).withAlpha (0.38f);
    else if (selected)
        colour = colour.brighter (0.12f);
    const auto ink = c.ink.withAlpha (muted ? 0.55f : 1.0f);

    const auto bounds = r.toFloat();
    g.setColour (colour);
    g.fillRoundedRectangle (bounds, Theme::regionRadius);

    // Name strip
    auto strip = r.removeFromTop (juce::jmin (17, r.getHeight()));
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (strip.withTrimmedRight (2));
        auto text = strip.reduced (6, 0);
        int numTakes = 0;
        for (const auto& child : clip)
            numTakes += child.hasType (ids::TAKE) ? 1 : 0;
        if (numTakes > 1 && strip.getWidth() > 90)
        {
            const auto badge = takeBadgeBounds (idOf (clip));
            g.setColour (ink.withAlpha (0.16f));
            g.fillRoundedRectangle (badge.toFloat().reduced (0.0f, 2.0f), 4.0f);
            g.setColour (ink);
            g.setFont (Theme::get().mono (10.5f));
            const bool comped = clip.getChildWithName (ids::COMP).getNumChildren() > 0;
            g.drawText (juce::String (numTakes) + (comped ? " comp" : " takes"), badge, juce::Justification::centred, false);
            text.setRight (badge.getX() - 4);
        }
        if (locked)
        {
            drawIcon (g, Icon::Lock, text.removeFromRight (14).toFloat().withSizeKeepingCentre (15.0f, 15.0f), ink.withAlpha (0.8f), 1.6f);
            text.removeFromRight (3);
        }
        g.setColour (ink);
        g.setFont (Theme::get().sans (11.5f, true));
        g.drawText (clip.getProperty (ids::name).toString(), text, juce::Justification::centredLeft, true);
    }

    // Content
    auto content = r.reduced (2, 2);
    if (content.getHeight() > 6)
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (content);
        const auto kind = doc::kindOf (track);
        if (kind == TrackKind::Audio)
            paintAudio (g, clip, content, ink);
        else if (kind == TrackKind::Drums && clip.getProperty (ids::pattern).toString().isNotEmpty())
            paintPattern (g, clip, content, ink);
        else
            paintNotes (g, clip, content, ink);
    }

    if (selected)
    {
        g.setColour (c.selection);
        g.drawRoundedRectangle (bounds.reduced (0.75f), Theme::regionRadius, 1.5f);
    }
}

void ArrangementView::paintAudio (juce::Graphics& g, const juce::ValueTree& clip, juce::Rectangle<int> r, juce::Colour ink)
{
    const auto take = doc::activeTake (clip);
    const auto asset = session.assets().get (take.getProperty (ids::asset).toString());
    if (asset == nullptr)
    {
        g.setColour (ink.withAlpha (0.6f));
        g.setFont (Theme::get().label());
        g.drawText ("Audio missing", r, juce::Justification::centred, false);
        return;
    }

    // The same numbers the engine plays: source position, region gain and fades.
    const auto tempo = session.tempo();
    const Tick start = startOf (clip);
    const double startSeconds = tempo.ticksToSeconds ((double) start);
    const double lengthSeconds = tempo.ticksToSeconds ((double) doc::getTick (clip, ids::length));
    const double sourceZero = (double) take.getProperty (ids::assetOffset, 0.0)
                            + tempo.ticksToSeconds ((double) doc::getTick (clip, ids::offset));
    const float gain = dsp::dbToGain ((float) (double) clip.getProperty (ids::gainDb, 0.0));
    const double fadeIn = clip.getProperty (ids::fadeIn, 0.0), fadeOut = clip.getProperty (ids::fadeOut, 0.0);
    const auto inCurve = fadeCurveFromString (clip.getProperty (ids::fadeInCurve).toString());
    const auto outCurve = fadeCurveFromString (clip.getProperty (ids::fadeOutCurve).toString());

    const float mid = (float) r.getCentreY();
    const float half = (float) r.getHeight() * 0.5f;
    const auto clipBounds = g.getClipBounds().getIntersection (r);
    g.setColour (ink.withAlpha (ink.getFloatAlpha() * 0.62f));

    for (int x = clipBounds.getX(); x < clipBounds.getRight(); ++x)
    {
        const double t0 = tempo.ticksToSeconds ((double) session.axis().xToTick ((double) (x - headerWidth))) - startSeconds;
        const double t1 = tempo.ticksToSeconds ((double) session.axis().xToTick ((double) (x + 1 - headerWidth))) - startSeconds;
        if (t1 <= 0.0 || t0 >= lengthSeconds)
            continue;
        const auto s0 = (std::int64_t) std::floor ((sourceZero + t0) * asset->sampleRate);
        const auto s1 = std::max (s0 + 1, (std::int64_t) std::ceil ((sourceZero + t1) * asset->sampleRate));
        auto range = asset->peakRange (0, s0, s1);
        if (asset->numChannels() > 1)
        {
            const auto other = asset->peakRange (1, s0, s1);
            range.min = std::min (range.min, other.min);
            range.max = std::max (range.max, other.max);
        }
        const float level = gain * (float) regionFadeGain (juce::jlimit (0.0, lengthSeconds, (t0 + t1) * 0.5), lengthSeconds,
                                                           fadeIn, inCurve, fadeOut, outCurve);
        const float top = mid - juce::jlimit (-1.0f, 1.0f, range.max * level) * half;
        const float bottom = mid - juce::jlimit (-1.0f, 1.0f, range.min * level) * half;
        g.fillRect ((float) x, top, 1.0f, juce::jmax (1.0f, bottom - top));
    }
}

void ArrangementView::paintNotes (juce::Graphics& g, const juce::ValueTree& clip, juce::Rectangle<int> r, juce::Colour ink)
{
    const auto take = doc::activeTake (clip);
    const Tick start = startOf (clip), offset = doc::getTick (clip, ids::offset), length = doc::getTick (clip, ids::length);

    int lo = 127, hi = 0;
    for (const auto& n : take)
    {
        const int p = n.getProperty (ids::p, 60);
        lo = std::min (lo, p);
        hi = std::max (hi, p);
    }
    if (lo > hi)
        return;
    if (hi - lo < 12)
    {
        const int centre = (lo + hi) / 2;
        lo = centre - 6;
        hi = centre + 6;
    }
    const float rowH = juce::jmax (1.5f, juce::jmin (5.0f, (float) r.getHeight() / (float) (hi - lo + 1)));
    const float span = (float) r.getHeight() - rowH;

    g.setColour (ink.withAlpha (ink.getFloatAlpha() * 0.72f));
    for (const auto& n : take)
    {
        const Tick t = doc::getTick (n, ids::t);
        if (t < offset || t >= offset + length)
            continue;
        const Tick songT = start + (t - offset);
        const Tick songEnd = std::min (songT + doc::getTick (n, ids::d, 1), start + length);
        const int p = n.getProperty (ids::p, 60);
        const float x1 = (float) xForTick (songT), x2 = (float) xForTick (songEnd);
        const float y = (float) r.getY() + span * (1.0f - (float) (p - lo) / (float) juce::jmax (1, hi - lo));
        g.fillRoundedRectangle (x1, y, juce::jmax (2.0f, x2 - x1 - 1.0f), rowH, juce::jmin (1.5f, rowH * 0.5f));
    }
}

void ArrangementView::paintPattern (juce::Graphics& g, const juce::ValueTree& clip, juce::Rectangle<int> r, juce::Colour ink)
{
    const auto tempo = session.tempo();
    const Tick bar = tempo.ticksPerBar();
    const Tick start = startOf (clip), offset = doc::getTick (clip, ids::offset), length = doc::getTick (clip, ids::length);
    juce::StringArray patternIds;
    patternIds.addTokens (clip.getProperty (ids::pattern).toString(), ",", {});
    patternIds.trim();
    patternIds.removeEmptyStrings();
    if (patternIds.isEmpty())
        return;

    // The same expansion the engine plays, with the same seeds, so chance steps look as they sound.
    const auto clipId = idOf (clip);
    const float laneH = (float) r.getHeight() / 3.0f;
    std::vector<StepHit> hits;
    for (Tick k = offset / bar; k * bar < offset + length; ++k)
    {
        const auto node = doc::findById (session.root(), patternIds[(int) (k % patternIds.size())]);
        const auto data = node.hasType (ids::PATTERN) ? patternFromTree (node) : PatternData();
        hits.clear();
        const auto seed = hashMix (hashString (hashSeed, clipId), (std::uint64_t) k);
        expandPatternBar (data, start - offset + k * bar, (int) (bar / kTicksPerSixteenth), seed, hits);
        for (const auto& h : hits)
        {
            if (h.t < start || h.t >= start + length)
                continue;
            const float x = (float) xForTick (h.t);
            const float y = (float) r.getY() + laneH * (float) (2 - juce::jlimit (0, 2, h.row));
            g.setColour (ink.withAlpha (ink.getFloatAlpha() * (0.3f + 0.6f * (float) h.velocity / 127.0f)));
            g.fillRoundedRectangle (x, y + laneH * 0.2f, juce::jmax (2.0f, (float) session.axis().ticksToWidth (kTicksPerSixteenth) * 0.6f),
                                    juce::jmax (2.0f, laneH * 0.6f), 1.5f);
        }
    }
}

juce::Rectangle<int> ArrangementView::commentBounds (const juce::String& commentId) const
{
    const auto comment = doc::findById (session.root(), commentId);
    if (! comment.hasType (ids::COMMENT))
        return {};
    const auto area = rulerArea();
    return { xForTick (doc::getTick (comment, ids::t)) - 1, area.getBottom() - 15, 13, 13 };
}

juce::Rectangle<int> ArrangementView::takeBadgeBounds (const juce::String& regionId) const
{
    const auto r = regionBounds (regionId);
    if (r.isEmpty() || r.getWidth() <= 90)
        return {};
    return { r.getRight() - 6 - 58, r.getY(), 58, juce::jmin (17, r.getHeight()) };
}

juce::String ArrangementView::getTooltip()
{
    const auto p = getMouseXYRelative();
    for (const auto& comment : doc::container (session.root(), ids::COMMENTS))
        if (commentBounds (idOf (comment)).expanded (2).contains (p))
            return comment.getProperty (ids::text).toString() + " (click to edit)";
    for (const auto& row : rowList)
        for (const auto& clip : visibleRegions (row))
            if (takeBadgeBounds (idOf (clip)).contains (p))
                return "Open the take folder: swipe across a take to use that part";
    return {};
}

// ---- automation lanes -------------------------------------------------------------------------------------

double ArrangementView::laneValueAtY (const juce::ValueTree& track, int y) const
{
    const auto lane = autoLaneBounds (idOf (track)).reduced (0, 6);
    const auto target = automation::targetFor (track, track.getProperty (ids::autoParam, "volume").toString());
    const float normal = 1.0f - (float) (y - lane.getY()) / (float) juce::jmax (1, lane.getHeight());
    return fxFromNormal (target.range, normal);
}

void ArrangementView::paintAutoLane (juce::Graphics& g, const Row& row)
{
    const auto& c = Theme::get().c();
    const auto id = idOf (row.track);
    const auto area = autoLaneBounds (id);
    const auto param = row.track.getProperty (ids::autoParam, "volume").toString();
    const auto target = automation::targetFor (row.track, param);
    g.setColour (c.canvas.withAlpha (0.35f));
    g.fillRect (area);

    const auto inner = area.reduced (0, 6);
    auto yFor = [&] (double v) { return (float) inner.getBottom() - fxToNormal (target.range, (float) v) * (float) inner.getHeight(); };
    const auto lane = automation::lane (row.track, param);
    const auto colour = Theme::get().trackColour (row.track);
    if (! lane.isValid() || lane.getNumChildren() == 0)
    {
        // No points yet: the setting, dashed.
        const float y = yFor (automation::currentValue (row.track, param));
        const float dashes[] = { 4.0f, 4.0f };
        g.setColour (colour.withAlpha (0.5f));
        g.drawDashedLine (juce::Line<float> ((float) area.getX(), y, (float) area.getRight(), y), dashes, 2, 1.2f);
    }
    else
    {
        juce::Path path;
        const auto first = lane.getChild (0);
        path.startNewSubPath ((float) area.getX(), yFor (first.getProperty (ids::v)));
        for (const auto& p : lane)
            path.lineTo ((float) xForTick (doc::getTick (p, ids::t)), yFor (p.getProperty (ids::v)));
        path.lineTo ((float) area.getRight(), yFor (lane.getChild (lane.getNumChildren() - 1).getProperty (ids::v)));
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (1.6f));
        for (const auto& p : lane)
        {
            const float x = (float) xForTick (doc::getTick (p, ids::t)), y = yFor (p.getProperty (ids::v));
            g.setColour (p == autoPoint ? c.selection : colour);
            g.fillEllipse (x - 3.5f, y - 3.5f, 7.0f, 7.0f);
        }
    }

    // The lane's name: click to choose what it shows.
    auto chip = autoLaneNameBounds (id);
    g.setColour (c.raised.withAlpha (0.92f));
    g.fillRoundedRectangle (chip.toFloat(), 5.0f);
    g.setColour (c.text);
    g.setFont (Theme::get().label());
    g.drawFittedText (target.name.isNotEmpty() ? target.name : juce::String ("Volume"), chip.reduced (7, 0).withTrimmedRight (14),
                      juce::Justification::centredLeft, 1, 0.85f);
    drawIcon (g, Icon::ChevronDown, chip.removeFromRight (18).toFloat().withSizeKeepingCentre (14.0f, 14.0f), c.dim, 1.5f);
}

bool ArrangementView::pressAutoLane (juce::Point<int> p, juce::ModifierKeys mods, int clicks)
{
    for (const auto& row : rowList)
    {
        if (row.lane == 0 || ! autoLaneBounds (idOf (row.track)).contains (p))
            continue;
        auto track = row.track;
        auto& project = session.project();
        session.selectTrack (idOf (track));

        if (autoLaneNameBounds (idOf (track)).contains (p))
        {
            juce::PopupMenu m;
            const auto shown = track.getProperty (ids::autoParam, "volume").toString();
            for (const auto& t : automation::targets (track))
            {
                const bool has = automation::lane (track, t.param).isValid();
                m.addItem (t.name + (has ? "  (automated)" : ""), true, t.param == shown, [this, track, param = t.param] () mutable
                {
                    session.project().beginGesture ("Show automation");
                    automation::show (session.project(), track, param);
                });
            }
            m.addSeparator();
            m.addItem ("Hide the lane", [this, track] () mutable
            {
                session.project().beginGesture ("Hide automation");
                track.setProperty (ids::showAuto, false, session.project().um());
            });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (autoLaneNameBounds (idOf (track)))));
            return true;
        }

        const auto param = track.getProperty (ids::autoParam, "volume").toString();
        juce::ValueTree near;
        for (const auto& point : automation::lane (track, param))
        {
            const auto inner = autoLaneBounds (idOf (track)).reduced (0, 6);
            const auto target = automation::targetFor (track, param);
            const float y = (float) inner.getBottom() - fxToNormal (target.range, (float) (double) point.getProperty (ids::v)) * (float) inner.getHeight();
            if (juce::Point<float> ((float) xForTick (doc::getTick (point, ids::t)), y).getDistanceFrom (p.toFloat()) <= 7.0f)
                near = point;
        }

        project.beginGesture ("Automation");
        if (near.isValid() && (clicks >= 2 || mods.isAltDown() || mods.isPopupMenu()))
        {
            automation::removePoint (project, near);
            return true;
        }
        autoPoint = near.isValid() ? near
                                   : automation::addPoint (project, track, param, session.snapped (std::max<Tick> (0, tickAtX (p.x))),
                                                           laneValueAtY (track, p.y));
        drag = Drag::AutoPoint;
        repaint();
        return true;
    }
    return false;
}

// ---- gestures ------------------------------------------------------------------------------------------

void ArrangementView::pressAt (juce::Point<int> p, juce::ModifierKeys mods, int clicks)
{
    finishRename (true);
    pressPos = p;
    dragged = false;
    drag = Drag::None;
    auto& project = session.project();
    const auto tempo = session.tempo();

    if (sectionsArea().contains (p))
    {
        // Click a section: select its regions and move the playhead to its start.
        const Tick t = tickAtX (p.x);
        for (const auto& section : doc::container (session.root(), ids::SECTIONS))
        {
            const Tick s = startOf (section), e = doc::getTick (section, ids::end);
            if (t >= s && t < e)
            {
                juce::StringArray inside;
                doc::forEach (session.root(), ids::CLIP, [&] (const juce::ValueTree& clip)
                {
                    if (clip.getParent().hasType (ids::CLIPS) && startOf (clip) < e && endOf (clip) > s)
                        inside.add (idOf (clip));
                });
                session.selectRegions (inside);
                session.setPlayhead (s);
            }
        }
        return;
    }

    if (rulerArea().contains (p))
    {
        for (const auto& comment : doc::container (session.root(), ids::COMMENTS))
            if (commentBounds (idOf (comment)).expanded (2).contains (p))
            {
                session.setPlayhead (doc::getTick (comment, ids::t));
                if (onCommentClicked)
                    onCommentClicked (idOf (comment));
                return;
            }
        const Tick ls = doc::getTick (session.root(), ids::loopStart), le = doc::getTick (session.root(), ids::loopEnd);
        if (p.y < rulerArea().getY() + cycleBandHeight + 3)
        {
            project.beginGesture ("Cycle");
            cycleOriginalStart = ls;
            cycleOriginalEnd = le;
            const int x1 = xForTick (ls), x2 = xForTick (le);
            if (le > ls && std::abs (p.x - x1) <= 5)
                drag = Drag::CycleStart;
            else if (le > ls && std::abs (p.x - x2) <= 5)
                drag = Drag::CycleEnd;
            else if (le > ls && p.x > x1 && p.x < x2)
                drag = Drag::CycleMove;
            else
                drag = Drag::CycleNew;
            return;
        }
        drag = Drag::Scrub;
        session.setPlayhead (session.snapped (std::max<Tick> (0, tickAtX (p.x))));
        return;
    }

    if (! lanesArea().contains (p))
        return;

    if (pressAutoLane (p, mods, clicks))
        return;

    // The takes badge opens the take folder.
    for (const auto& row : rowList)
        for (const auto& clip : visibleRegions (row))
            if (! mods.isPopupMenu() && takeBadgeBounds (idOf (clip)).contains (p))
            {
                int numTakes = 0;
                for (const auto& child : clip)
                    numTakes += child.hasType (ids::TAKE) ? 1 : 0;
                if (numTakes > 1)
                {
                    session.selectRegions ({ idOf (clip) });
                    session.setLowerPane (LowerPane::Takes);
                    return;
                }
            }
    grabKeyboardFocus();
    const auto hit = hitTest (p);

    if (mods.isPopupMenu())
    {
        if (hit.region.isValid() && ! session.isRegionSelected (idOf (hit.region)))
            session.selectRegions ({ idOf (hit.region) });
        showContextMenu (p);
        return;
    }

    if (hit.track.isValid())
        session.selectTrack (idOf (hit.track));

    const auto tool = session.tool();
    if (hit.region.isValid())
    {
        const auto id = idOf (hit.region);
        if (tool == Tool::Split)
        {
            project.beginGesture ("Split");
            const auto made = edits::splitRegions (project, { id }, session.snapped (tickAtX (p.x)));
            if (! made.isEmpty())
                session.selectRegions (made);
            return;
        }

        if (clicks >= 2)
        {
            // Double-click opens the region in the editor (F2 renames).
            session.selectRegions ({ id });
            session.setLowerPane (LowerPane::Editor);
            return;
        }

        if (mods.isShiftDown())
        {
            auto selection = session.selectedRegions();
            if (selection.contains (id))
                selection.removeString (id);
            else
                selection.add (id);
            session.selectRegions (selection);
            return;
        }
        if (! session.isRegionSelected (id))
            session.selectRegions ({ id });

        project.beginGesture (hit.nearStart ? "Trim region" : hit.nearEnd ? "Trim region" : "Move region");

        if (mods.isAltDown() && ! hit.nearStart && ! hit.nearEnd)
        {
            // Alt-drag copies: make the copies in place and drag them.
            juce::StringArray copies;
            for (const auto& region : edits::findRegions (session.root(), session.selectedRegions()))
            {
                if (! region.getParent().hasType (ids::CLIPS))
                    continue;
                auto copy = edits::copyWithNewIds (project, region);
                copy.setProperty (ids::locked, false, nullptr);
                region.getParent().appendChild (copy, project.um());
                copies.add (idOf (copy));
                if (idOf (region) == id)
                    anchorId = idOf (copy);
            }
            session.selectRegions (copies);
        }
        else
            anchorId = id;

        const auto anchor = doc::findById (session.root(), anchorId);
        anchorOriginalStart = startOf (anchor);
        anchorOriginalEnd = endOf (anchor);
        appliedDelta = 0;
        drag = hit.nearStart ? Drag::TrimStart : hit.nearEnd ? Drag::TrimEnd : Drag::Move;
        return;
    }

    // Empty lane.
    if (tool == Tool::Pencil && hit.track.isValid())
    {
        const auto kind = doc::kindOf (hit.track);
        if (kind == TrackKind::Midi || kind == TrackKind::Drums)
        {
            project.beginGesture ("Draw region");
            const Tick barStart = std::max<Tick> (0, gridLineAtOrBefore (tickAtX (p.x), tempo.ticksPerBar()));
            auto clip = edits::addEmptyRegion (project, hit.track, barStart, tempo.ticksPerBar());
            session.selectRegions ({ idOf (clip) });
        }
        else
            session.setStatus ("The pencil draws regions on instrument and drum machine tracks.");
        return;
    }

    drag = Drag::Marquee;
    marquee = {};
    marqueeBase = mods.isShiftDown() ? session.selectedRegions() : juce::StringArray();
    if (! mods.isShiftDown())
        session.clearSelection();
}

void ArrangementView::dragTo (juce::Point<int> p, juce::ModifierKeys mods)
{
    juce::ignoreUnused (mods);
    if (! dragged && p.getDistanceFrom (pressPos) < 3)
        return;
    dragged = true;
    auto& project = session.project();
    const Tick rawDelta = tickAtX (p.x) - tickAtX (pressPos.x);

    switch (drag)
    {
        case Drag::AutoPoint:
        {
            if (autoPoint.isValid())
                automation::movePoint (project, autoPoint, session.snapped (std::max<Tick> (0, tickAtX (p.x))),
                                       laneValueAtY (doc::trackOf (autoPoint), p.y));
            repaint();
            return;
        }
        case Drag::Move:
        {
            const Tick wanted = session.snapped (anchorOriginalStart + rawDelta) - anchorOriginalStart;
            if (wanted != appliedDelta)
                edits::moveRegions (project, session.selectedRegions(), wanted - appliedDelta);
            appliedDelta = startOf (doc::findById (session.root(), anchorId)) - anchorOriginalStart;

            // Into another track of the same kind.
            if (const auto* row = rowAt (p.y))
            {
                const auto anchor = doc::findById (session.root(), anchorId);
                if (row->track != doc::trackOf (anchor) && doc::kindOf (row->track) == doc::kindOf (doc::trackOf (anchor)))
                    edits::moveRegions (project, session.selectedRegions(), 0, idOf (row->track));
            }
            break;
        }

        case Drag::TrimStart:
        {
            const Tick wanted = juce::jmin (session.snapped (anchorOriginalStart + rawDelta), anchorOriginalEnd - edits::minRegionLength) - anchorOriginalStart;
            if (wanted != appliedDelta)
                edits::trimStart (project, session.selectedRegions(), wanted - appliedDelta);
            appliedDelta = startOf (doc::findById (session.root(), anchorId)) - anchorOriginalStart;
            break;
        }

        case Drag::TrimEnd:
        {
            const Tick wanted = session.snapped (anchorOriginalEnd + rawDelta) - anchorOriginalEnd;
            if (wanted != appliedDelta)
                edits::trimEnd (project, session.selectedRegions(), wanted - appliedDelta);
            appliedDelta = endOf (doc::findById (session.root(), anchorId)) - anchorOriginalEnd;
            break;
        }

        case Drag::Marquee:
        {
            marquee = juce::Rectangle<int> (pressPos, p).getIntersection (lanesArea());
            auto selection = marqueeBase;
            for (const auto& row : rowList)
                for (const auto& clip : visibleRegions (row))
                    if (regionBounds (idOf (clip)).intersects (marquee))
                        selection.addIfNotAlreadyThere (idOf (clip));
            session.selectRegions (selection);
            repaint();
            break;
        }

        case Drag::Scrub:
            session.setPlayhead (session.snapped (std::max<Tick> (0, tickAtX (p.x))));
            break;

        case Drag::CycleNew:
        {
            const Tick a = session.snapped (std::max<Tick> (0, tickAtX (pressPos.x)));
            const Tick b = session.snapped (std::max<Tick> (0, tickAtX (p.x)));
            if (a != b)
                session.setCycle (std::min (a, b), std::max (a, b));
            break;
        }

        case Drag::CycleMove:
        {
            const Tick newStart = std::max<Tick> (0, session.snapped (cycleOriginalStart + rawDelta));
            session.setCycle (newStart, newStart + (cycleOriginalEnd - cycleOriginalStart));
            break;
        }

        case Drag::CycleStart:
            session.setCycle (std::max<Tick> (0, session.snapped (cycleOriginalStart + rawDelta)), cycleOriginalEnd);
            break;

        case Drag::CycleEnd:
            session.setCycle (cycleOriginalStart, session.snapped (cycleOriginalEnd + rawDelta));
            break;

        case Drag::None:
            break;
    }
}

void ArrangementView::release (juce::Point<int> p, juce::ModifierKeys mods)
{
    juce::ignoreUnused (p);
    // A click (no drag) on a region in a multi-selection selects just that region.
    if (! dragged && drag == Drag::Move && ! mods.isShiftDown() && ! mods.isAltDown())
    {
        const auto hit = hitTest (pressPos);
        if (hit.region.isValid())
            session.selectRegions ({ idOf (hit.region) });
    }
    if (drag == Drag::CycleNew && ! dragged)
        session.toggleCycle();
    autoPoint = {};
    drag = Drag::None;
    marquee = {};
    repaint();
}

void ArrangementView::mouseDown (const juce::MouseEvent& e) { pressAt (e.getPosition(), e.mods, e.getNumberOfClicks()); }
void ArrangementView::mouseDrag (const juce::MouseEvent& e) { dragTo (e.getPosition(), e.mods); }
void ArrangementView::mouseUp (const juce::MouseEvent& e) { release (e.getPosition(), e.mods); }

void ArrangementView::mouseMove (const juce::MouseEvent& e)
{
    auto shape = juce::MouseCursor::NormalCursor;
    if (lanesArea().contains (e.getPosition()))
    {
        const auto hit = hitTest (e.getPosition());
        if (session.tool() == Tool::Split && hit.region.isValid())
            shape = juce::MouseCursor::IBeamCursor;
        else if (session.tool() == Tool::Pencil)
            shape = juce::MouseCursor::CrosshairCursor;
        else if (hit.nearStart || hit.nearEnd)
            shape = juce::MouseCursor::LeftRightResizeCursor;
    }
    setMouseCursor (shape);
}

void ArrangementView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCtrlDown())
    {
        zoomBy (wheel.deltaY > 0 ? 1.25 : 0.8, e.getPosition().x);
        return;
    }
    const bool horizontal = e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY);
    if (horizontal)
    {
        const float delta = std::abs (wheel.deltaX) > 0.0f ? wheel.deltaX : wheel.deltaY;
        auto axis = session.axis();
        axis.setLeftTick (std::max<Tick> (0, axis.leftTick() - (Tick) (delta * 400.0 / axis.pixelsPerTick())));
        session.setAxis (axis);
    }
    else
    {
        scrollY = juce::jlimit (0, juce::jmax (0, contentHeight + 40 - lanesArea().getHeight()), scrollY - (int) (wheel.deltaY * 300.0f));
        layoutHeaders();
        updateScrollbars();
        repaint();
    }
}

void ArrangementView::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    zoomBy (scaleFactor, e.getPosition().x);
}

// ---- context menu and rename ---------------------------------------------------------------------------

juce::PopupMenu ArrangementView::regionMenu()
{
    if (regionMenuProvider)
        return regionMenuProvider();
    auto& commands = session.commands();
    juce::PopupMenu m;
    auto add = [&] (const juce::String& id)
    {
        juce::PopupMenu::Item item (commands.nameOf (id));
        item.isEnabled = commands.isEnabled (id);
        item.isTicked = commands.isTicked (id);
        item.shortcutKeyDescription = commands.shortcutText (id);
        item.action = [&commands, id] { commands.run (id); };
        m.addItem (item);
    };

    for (const auto* id : { "region.rename", "region.mute", "region.lock" })
        add (id);
    m.addSeparator();
    for (const auto* id : { "edit.duplicate", "region.repeat", "edit.split" })
        add (id);

    // MIDI regions can be quantized; audio regions have fades and gain on the keyboard.
    bool midi = false;
    for (const auto& r : edits::findRegions (session.root(), session.selectedRegions()))
        midi = midi || doc::kindOf (doc::trackOf (r)) != TrackKind::Audio;
    if (midi)
        add ("region.quantize");
    m.addSeparator();
    add ("edit.delete");
    return m;
}

void ArrangementView::showContextMenu (juce::Point<int> p)
{
    juce::PopupMenu m;
    if (! session.selectedRegions().isEmpty())
        m = regionMenu();
    else
    {
        auto& commands = session.commands();
        for (const auto* id : { "track.newInstrument", "track.newDrums", "track.newAudio" })
        {
            const juce::String commandId (id);
            m.addItem (commands.nameOf (commandId), [&commands, commandId] { commands.run (commandId); });
        }
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (p, p.translated (1, 1)))));
}

void ArrangementView::startRename (const juce::String& regionId)
{
    finishRename (true);
    const auto clip = doc::findById (session.root(), regionId);
    if (! clip.hasType (ids::CLIP))
        return;
    scrollToShow (startOf (clip));
    auto r = regionBounds (regionId);
    if (r.isEmpty())
        return;

    renamingId = regionId;
    renameEditor = std::make_unique<juce::TextEditor>();
    renameEditor->setTitle ("Region name");
    renameEditor->setFont (Theme::get().sans (12.0f, true));
    renameEditor->setText (clip.getProperty (ids::name).toString(), false);
    renameEditor->setBounds (r.withHeight (24).withWidth (juce::jmax (160, r.getWidth())).getIntersection (lanesArea()));
    addAndMakeVisible (*renameEditor);
    renameEditor->selectAll();
    renameEditor->grabKeyboardFocus();
    renameEditor->onReturnKey = [this] { finishRename (true); };
    renameEditor->onEscapeKey = [this] { finishRename (false); };
    renameEditor->onFocusLost = [this] { finishRename (true); };
}

void ArrangementView::finishRename (bool commit)
{
    if (renameEditor == nullptr)
        return;
    const auto text = renameEditor->getText().trim();
    auto* editor = renameEditor.release();
    juce::MessageManager::callAsync ([editor] { delete editor; });
    editor->setVisible (false);

    if (commit && text.isNotEmpty())
    {
        auto clip = doc::findById (session.root(), renamingId);
        if (clip.isValid() && clip.getProperty (ids::name).toString() != text)
        {
            session.project().beginGesture ("Rename region");
            edits::setRegionProperty (session.project(), { renamingId }, ids::name, text);
        }
    }
    renamingId.clear();
    grabKeyboardFocus();
}
} // namespace take::ui
