#include "ui/panes/LiveGrid.h"

namespace take::ui
{
LiveGrid::LiveGrid (Session& s)
    : session (s)
{
    setTitle ("Live grid");
    session.addListener (this);
    setTooltip ("Click a loop to start it on the next bar, again to stop it. Click a scene to start its row of loops. "
                "Right-click a scene to copy it into the song, an empty slot to put the selected region there.");
    startTimerHz (20);
}

LiveGrid::~LiveGrid()
{
    session.removeListener (this);
}

std::vector<juce::ValueTree> LiveGrid::tracks() const
{
    std::vector<juce::ValueTree> list;
    for (const auto& t : doc::container (session.root(), ids::TRACKS))
        if (t.hasType (ids::TRACK) && doc::kindOf (t) != TrackKind::Group)
            list.push_back (t);
    return list;
}

int LiveGrid::numScenes() const
{
    int highest = -1;
    for (const auto& t : tracks())
        for (const auto& c : t.getChildWithName (ids::CELLS))
            highest = std::max (highest, (int) c.getProperty (ids::scene, 0));
    return juce::jlimit (4, 16, highest + 2);
}

juce::Rectangle<int> LiveGrid::sceneBounds (int scene) const
{
    return { nameWidth + 12 + scene * cellWidth, 6, cellWidth - 6, headerHeight - 8 };
}

juce::Rectangle<int> LiveGrid::cellBounds (int row, int scene) const
{
    return { nameWidth + 12 + scene * cellWidth, headerHeight + 4 + row * rowHeight - scrollY, cellWidth - 6, rowHeight - 6 };
}

juce::String LiveGrid::cellAt (int row, int scene) const
{
    const auto list = tracks();
    if (row < 0 || row >= (int) list.size())
        return {};
    for (const auto& c : list[(size_t) row].getChildWithName (ids::CELLS))
        if (c.hasType (ids::CLIP) && (int) c.getProperty (ids::scene, 0) == scene)
            return c.getProperty (ids::id).toString();
    return {};
}

void LiveGrid::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    const auto list = tracks();
    const int scenes = numScenes();

    for (int s = 0; s < scenes; ++s)
    {
        auto r = sceneBounds (s);
        g.setColour (c.raised);
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        drawIcon (g, Icon::Play, r.removeFromLeft (26).toFloat().withSizeKeepingCentre (14.0f, 14.0f), c.dim, 1.4f);
        g.setColour (c.text);
        g.setFont (Theme::get().label());
        g.drawText ("Scene " + juce::String (s + 1), r, juce::Justification::centredLeft, false);
    }

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (0, headerHeight, getWidth(), getHeight() - headerHeight);
    for (size_t row = 0; row < list.size(); ++row)
    {
        const auto& track = list[row];
        const auto colour = Theme::get().trackColour (track);
        const int y = headerHeight + 4 + (int) row * rowHeight - scrollY;
        g.setColour (colour);
        g.fillRoundedRectangle (juce::Rectangle<float> (12.0f, (float) y + 8.0f, 4.0f, (float) rowHeight - 22.0f), 2.0f);
        g.setColour (c.text);
        g.setFont (Theme::get().sans (13.0f, true));
        g.drawFittedText (track.getProperty (ids::name).toString(), juce::Rectangle<int> (24, y, nameWidth - 20, rowHeight - 6),
                          juce::Justification::centredLeft, 1, 0.85f);

        for (int s = 0; s < scenes; ++s)
        {
            const auto r = cellBounds ((int) row, s);
            const auto id = cellAt ((int) row, s);
            if (id.isEmpty())
            {
                g.setColour (c.text.withAlpha (0.05f));
                g.fillRoundedRectangle (r.toFloat(), Theme::regionRadius);
                continue;
            }
            const auto cell = doc::findById (session.root(), id);
            const auto state = session.cellState (id);
            const bool on = state == Session::CellState::Playing || state == Session::CellState::Stopping;
            g.setColour (on ? colour : colour.withAlpha (0.55f));
            g.fillRoundedRectangle (r.toFloat(), Theme::regionRadius);
            if (on)
            {
                // How far through the loop.
                const auto progress = (float) session.cellProgress (id);
                g.setColour (c.ink.withAlpha (0.25f));
                g.fillRect (juce::Rectangle<float> ((float) r.getX(), (float) r.getBottom() - 4.0f, r.getWidth() * progress, 3.0f));
            }
            auto content = r.reduced (6, 0);
            const auto icon = content.removeFromLeft (16).toFloat().withSizeKeepingCentre (12.0f, 12.0f);
            if (state == Session::CellState::Queued || state == Session::CellState::Stopping)
            {
                // Waiting for the next bar: blinks.
                const bool lit = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
                drawIcon (g, state == Session::CellState::Queued ? Icon::Play : Icon::Stop, icon, c.ink.withAlpha (lit ? 0.9f : 0.35f), 1.4f);
            }
            else
                drawIcon (g, on ? Icon::Stop : Icon::Play, icon, c.ink.withAlpha (0.8f), 1.4f);
            g.setColour (c.ink);
            g.setFont (Theme::get().sans (11.5f, true));
            g.drawFittedText (cell.getProperty (ids::name).toString(), content.withTrimmedLeft (4), juce::Justification::centredLeft, 1, 0.85f);
        }
    }

    if (list.empty())
    {
        g.setColour (c.dim);
        g.setFont (Theme::get().control());
        g.drawText ("Add a track to use the live grid.", getLocalBounds(), juce::Justification::centred, false);
    }
}

void LiveGrid::mouseDown (const juce::MouseEvent& e)
{
    const int scenes = numScenes();
    for (int s = 0; s < scenes; ++s)
        if (sceneBounds (s).contains (e.getPosition()))
        {
            if (e.mods.isPopupMenu())
            {
                juce::PopupMenu m;
                m.addItem ("Copy this scene into the song at the playhead", [this, s] { session.copySceneToSong (s); });
                m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (sceneBounds (s))));
            }
            else
                session.launchScene (s);
            return;
        }

    const auto list = tracks();
    for (size_t row = 0; row < list.size(); ++row)
        for (int s = 0; s < scenes; ++s)
        {
            if (! cellBounds ((int) row, s).contains (e.getPosition()))
                continue;
            const auto id = cellAt ((int) row, s);
            if (id.isNotEmpty() && ! e.mods.isPopupMenu())
                session.toggleCell (id);
            else if (id.isNotEmpty())
            {
                juce::PopupMenu m;
                m.addItem ("Remove this loop", [this, id]
                {
                    auto cell = doc::findById (session.root(), id);
                    session.project().beginGesture ("Remove loop");
                    cell.getParent().removeChild (cell, session.project().um());
                });
                m.showMenuAsync ({});
            }
            else
            {
                // An empty slot: put the selected region of this track here.
                juce::PopupMenu m;
                const auto& sel = session.selectedRegions();
                const auto region = sel.isEmpty() ? juce::ValueTree() : doc::findById (session.root(), sel[0]);
                const bool fits = region.isValid() && doc::trackOf (region) == list[row];
                m.addItem (fits ? "Put \"" + region.getProperty (ids::name).toString() + "\" here" : juce::String ("Select a region of this track first"), fits, false,
                           [this, regionId = sel[0], s]
                {
                    const auto cellId = session.addToGrid (regionId);
                    if (auto cell = doc::findById (session.root(), cellId); cell.isValid())
                        cell.setProperty (ids::scene, s, session.project().um());
                });
                m.showMenuAsync ({});
            }
            return;
        }
}

void LiveGrid::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const int content = (int) tracks().size() * rowHeight;
    scrollY = juce::jlimit (0, juce::jmax (0, content - (getHeight() - headerHeight)), scrollY - (int) (w.deltaY * 120.0f));
    repaint();
}
} // namespace take::ui
