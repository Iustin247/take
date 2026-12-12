#pragma once

#include "core/Automation.h"
#include "core/FxTable.h"
#include "ui/Session.h"

// The plugin menus (spec section 9), shared by the Inspector and the Mixer: add, change, bypass, reorder,
// automate, save to My plugins, remove.
namespace take::ui::pluginmenus
{
inline void fillEffects (juce::PopupMenu& m, std::function<void (Fx)> pick)
{
    for (const auto& group : fxGroups())
    {
        juce::PopupMenu sub;
        for (int i = 0; i < (int) Fx::count; ++i)
            if (group == fxInfo ((Fx) i).group)
                sub.addItem (fxInfo ((Fx) i).name, [pick, i] { pick ((Fx) i); });
        m.addSubMenu (group, sub);
    }
}

inline juce::PopupMenu addMenu (Session& session, juce::ValueTree track)
{
    juce::PopupMenu m;
    const bool full = track.getChildWithName (ids::INSERTS).getNumChildren() >= kMaxInserts;
    if (full)
    {
        m.addItem ("Six plugins is the most a track can have", false, false, [] {});
        return m;
    }
    fillEffects (m, [&session, track] (Fx fx) mutable
    {
        session.project().beginGesture ("Add plugin");
        plugins::add (session.project(), track, fx);
        session.setStatus ("Added " + juce::String (fxInfo (fx).name) + " to " + track.getProperty (ids::name).toString() + ".");
    });
    juce::PopupMenu racks, mine;
    for (const auto& rack : plugins::factoryRacks())
        racks.addItem (rack.getProperty (ids::name).toString(), [&session, track, rack] () mutable
        {
            session.project().beginGesture ("Add plugin");
            plugins::addRack (session.project(), track, rack);
            session.setStatus (rack.getProperty (ids::why).toString());
        });
    for (const auto& rack : plugins::userRacks())
        mine.addItem (rack.getProperty (ids::name).toString(), [&session, track, rack] () mutable
        {
            session.project().beginGesture ("Add plugin");
            plugins::addRack (session.project(), track, rack);
        });
    m.addSeparator();
    m.addSubMenu ("Racks", racks);
    m.addSubMenu ("My plugins", mine, mine.getNumItems() > 0);
    return m;
}

inline juce::PopupMenu insertMenu (Session& session, juce::ValueTree insert)
{
    juce::PopupMenu m;
    auto track = doc::trackOf (insert);
    const bool rack = insert.getProperty (ids::fx).toString() == "rack";
    const bool on = insert.getProperty (ids::fxOn, true);

    juce::PopupMenu change;
    fillEffects (change, [&session, insert] (Fx fx) mutable
    {
        session.project().beginGesture ("Change plugin");
        plugins::change (session.project(), insert, fx);
    });
    m.addSubMenu ("Change to", change);
    m.addItem ("Bypass", true, ! on, [&session, insert, on] () mutable
    {
        session.project().beginGesture (on ? "Bypass plugin" : "Turn plugin on");
        plugins::setBypass (session.project(), insert, on);
    });
    const int index = insert.getParent().indexOf (insert);
    m.addItem ("Move earlier", index > 0, false, [&session, insert] () mutable
    {
        session.project().beginGesture ("Move plugin");
        plugins::move (session.project(), insert, -1);
    });
    m.addItem ("Move later", index < insert.getParent().getNumChildren() - 1, false, [&session, insert] () mutable
    {
        session.project().beginGesture ("Move plugin");
        plugins::move (session.project(), insert, 1);
    });

    juce::PopupMenu automate;
    for (int n = 0; n < plugins::numControls (insert); ++n)
    {
        const auto param = "fx:" + insert.getProperty (ids::id).toString() + ":" + juce::String (n);
        automate.addItem (plugins::controlName (insert, n), [&session, track, param] () mutable
        {
            session.project().beginGesture ("Show automation");
            automation::show (session.project(), track, param);
        });
    }
    m.addSubMenu ("Automate", automate, automate.getNumItems() > 0);
    if (rack)
        m.addItem ("Save to My plugins", [&session, insert]
        {
            const auto r = plugins::saveUserRack (insert, plugins::nameOf (insert));
            session.setStatus (r.wasOk() ? "Saved \"" + plugins::nameOf (insert) + "\" to My plugins." : r.getErrorMessage());
        });
    m.addSeparator();
    m.addItem ("Remove", [&session, insert] () mutable
    {
        session.project().beginGesture ("Remove plugin");
        plugins::remove (session.project(), insert);
    });
    return m;
}
} // namespace take::ui::pluginmenus
