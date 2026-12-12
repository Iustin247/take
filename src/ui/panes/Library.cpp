#include "ui/panes/Library.h"
#include "core/FxTable.h"
#include "core/Sounds.h"

namespace take::ui
{
namespace
{
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }
}

LibraryPane::LibraryPane (Session& s)
    : session (s)
{
    setTitle ("Library");
    session.addListener (this);
    search.setTextToShowWhenEmpty ("Search sounds and plugins", Theme::get().c().dim);
    search.setFont (Theme::get().control());
    search.setJustification (juce::Justification::centredLeft);
    search.setIndents (10, 0);
    search.addListener (this);
    addAndMakeVisible (search);
    setQuery ({});
}

LibraryPane::~LibraryPane()
{
    session.removeListener (this);
}

void LibraryPane::setQuery (const juce::String& q)
{
    shown.clear();
    juce::StringArray words;
    words.addTokens (q.toLowerCase(), " ", "");
    words.removeEmptyStrings();
    auto matches = [&words] (const juce::String& text)
    {
        for (const auto& w : words)
            if (! text.toLowerCase().contains (w))
                return false;
        return true;
    };

    auto giveSound = [this] (Patch patch)
    {
        return [this, patch]
        {
            auto track = doc::findById (session.root(), session.selectedTrack());
            juce::ValueTree target;
            if (doc::kindOf (track) == TrackKind::Midi && track.isValid())
                target = track;
            else if (doc::kindOf (track) == TrackKind::Drums && track.isValid())
                target = track.getChildWithName (ids::ROWS).getChild (0);
            if (! target.isValid())
            {
                session.setStatus ("Select an instrument or drum machine track first.");
                return;
            }
            auto& project = session.project();
            project.beginGesture ("Choose sound");
            auto node = patchToTree (patch, project.newId ('p'));
            doc::container (session.root(), ids::PATCHES).appendChild (node, project.um());
            target.setProperty (ids::patch, idOf (node), project.um());
            session.engine().audition (patch.p, 60.0f, 0.8f, 0.8);
            session.setStatus (target.getProperty (ids::name).toString() + " now plays \"" + patch.name + "\".");
        };
    };
    auto addRack = [this] (juce::ValueTree rack)
    {
        return [this, rack]
        {
            auto track = doc::findById (session.root(), session.selectedTrack());
            if (! track.hasType (ids::TRACK))
            {
                session.setStatus ("Select a track first.");
                return;
            }
            session.project().beginGesture ("Add plugin");
            if (plugins::addRack (session.project(), track, rack).isValid())
                session.setStatus ("Added " + rack.getProperty (ids::name).toString() + " to " + track.getProperty (ids::name).toString() + ".");
            else
                session.setStatus ("Six plugins is the most a track can have.");
        };
    };

    auto section = [&] (const juce::String& header, const std::vector<Item>& entries)
    {
        std::vector<Item> kept;
        for (const auto& e : entries)
            if (matches (e.name + " " + header))
                kept.push_back (e);
        if (kept.empty())
            return;
        shown.push_back ({ header, {}, {}, {} });
        shown.insert (shown.end(), kept.begin(), kept.end());
    };

    std::vector<Item> factory, mine, racks, myRacks;
    for (const auto& p : factorySounds())
        factory.push_back ({ {}, p.name, "Sound", giveSound (p) });
    for (const auto& p : sounds::userSounds())
        mine.push_back ({ {}, p.name, "My sound", giveSound (p) });
    for (const auto& r : plugins::factoryRacks())
        racks.push_back ({ {}, r.getProperty (ids::name).toString(), r.getProperty (ids::why).toString(), addRack (r) });
    for (const auto& r : plugins::userRacks())
        myRacks.push_back ({ {}, r.getProperty (ids::name).toString(), "My plugin", addRack (r) });
    section ("Factory sounds", factory);
    section ("My sounds", mine);
    section ("Racks", racks);
    section ("My plugins", myRacks);
    scroll = 0;
    repaint();
}

bool LibraryPane::applyItem (const juce::String& name)
{
    for (const auto& item : shown)
        if (item.header.isEmpty() && item.name == name)
        {
            item.apply();
            return true;
        }
    return false;
}

juce::Rectangle<int> LibraryPane::listArea() const
{
    return getLocalBounds().reduced (10, 0).withTrimmedTop (82).withTrimmedBottom (8);
}

int LibraryPane::rowAt (juce::Point<int> p) const
{
    const auto area = listArea();
    if (! area.contains (p))
        return -1;
    int y = area.getY() - scroll;
    for (size_t i = 0; i < shown.size(); ++i)
    {
        const int h = shown[i].header.isNotEmpty() ? headerHeight : rowHeight;
        if (p.y >= y && p.y < y + h)
            return shown[i].header.isNotEmpty() ? -1 : (int) i;
        y += h;
    }
    return -1;
}

void LibraryPane::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    g.fillAll (c.panel);
    g.setColour (c.text);
    g.setFont (Theme::get().sans (13.0f, true));
    g.drawText ("Library", getLocalBounds().reduced (16, 0).removeFromTop (40), juce::Justification::centredLeft, false);

    const auto area = listArea();
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (area);
    int y = area.getY() - scroll;
    for (size_t i = 0; i < shown.size(); ++i)
    {
        const auto& item = shown[i];
        const int h = item.header.isNotEmpty() ? headerHeight : rowHeight;
        const auto r = juce::Rectangle<int> (area.getX(), y, area.getWidth(), h);
        if (item.header.isNotEmpty())
        {
            g.setColour (c.dim);
            g.setFont (Theme::get().label());
            g.drawText (item.header, r.withTrimmedLeft (6), juce::Justification::bottomLeft, false);
        }
        else
        {
            if ((int) i == hover)
            {
                g.setColour (c.raised);
                g.fillRoundedRectangle (r.toFloat(), 5.0f);
            }
            g.setColour (c.text);
            g.setFont (Theme::get().control());
            g.drawText (item.name, r.reduced (8, 0), juce::Justification::centredLeft, true);
        }
        y += h;
    }
    if (shown.empty())
    {
        g.setColour (c.dim);
        g.setFont (Theme::get().control());
        g.drawText ("Nothing matches.", area.withHeight (40), juce::Justification::centred, false);
    }
}

void LibraryPane::resized()
{
    search.setBounds (getLocalBounds().reduced (10, 0).withTrimmedTop (40).removeFromTop (32));
}

void LibraryPane::mouseDown (const juce::MouseEvent& e)
{
    if (const int i = rowAt (e.getPosition()); i >= 0 && shown[(size_t) i].apply)
        shown[(size_t) i].apply();
}

void LibraryPane::mouseMove (const juce::MouseEvent& e)
{
    const int i = rowAt (e.getPosition());
    if (i != hover)
    {
        hover = i;
        if (i >= 0)
            setTooltip (shown[(size_t) i].detail.isNotEmpty() ? shown[(size_t) i].detail : shown[(size_t) i].name);
        repaint();
    }
}

void LibraryPane::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    int total = 0;
    for (const auto& item : shown)
        total += item.header.isNotEmpty() ? headerHeight : rowHeight;
    scroll = juce::jlimit (0, juce::jmax (0, total - listArea().getHeight()), scroll - (int) (w.deltaY * 160.0f));
    repaint();
}
} // namespace take::ui
