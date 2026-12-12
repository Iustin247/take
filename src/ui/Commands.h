#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>

// One registry of commands feeds the menus, the shortcuts, the tooltips, the command palette and the
// self-test (spec section 12).
namespace take::ui
{
struct Command
{
    juce::String id;                      // "transport.play"
    juce::String name;                    // "Play"
    juce::String menu;                    // "Transport", "File", ... (which submenu of the take menu)
    juce::String group;                   // menus put a separator between groups
    juce::Array<juce::KeyPress> keys;     // the first one is shown
    std::function<void()> run;
    std::function<bool()> enabled;        // empty: always
    std::function<bool()> ticked;         // empty: not a toggle
    std::function<juce::String()> dynamicName;   // e.g. "Play" / "Stop"
    bool opensWindow = false;             // asks the user something (file chooser, dialog) or quits
    bool repeatable = false;              // held keys repeat it (nudge, gain)
};

class CommandRegistry
{
public:
    void add (Command command);
    const Command* find (const juce::String& id) const;
    Command* edit (const juce::String& id) { return const_cast<Command*> (find (id)); }
    const std::vector<Command>& all() const noexcept { return commands; }

    bool isEnabled (const juce::String& id) const;
    bool isTicked (const juce::String& id) const;
    juce::String nameOf (const juce::String& id) const;

    // Runs a command if it exists and is enabled. Returns whether it ran.
    bool run (const juce::String& id);

    // Runs the command bound to this key, if any. Returns whether a command took the key.
    bool keyPressed (const juce::KeyPress& key);

    // "Ctrl+Shift+Z"
    juce::String shortcutText (const juce::String& id) const;
    static juce::String describe (const juce::KeyPress& key);

    // "Undo (Ctrl+Z)"
    juce::String tooltip (const juce::String& id) const;

    // The commands of one menu, in the order they were added; separators go between groups.
    juce::PopupMenu menu (const juce::String& menuName) const;

    // Commands whose name contains every word of the query, best matches first.
    std::vector<const Command*> search (const juce::String& query) const;

    // The menus in the order of the take menu.
    static juce::StringArray menuOrder();

    // Called after any command runs (the UI refreshes).
    std::function<void (const juce::String& id)> onCommandRun;

private:
    std::vector<Command> commands;
};

// Shortcut helpers
inline juce::KeyPress key (int code, juce::ModifierKeys mods = {}) { return juce::KeyPress (code, mods, 0); }
inline juce::ModifierKeys ctrl() { return juce::ModifierKeys::ctrlModifier; }
inline juce::ModifierKeys shift() { return juce::ModifierKeys::shiftModifier; }
inline juce::ModifierKeys alt() { return juce::ModifierKeys::altModifier; }
inline juce::ModifierKeys ctrlShift() { return juce::ModifierKeys (juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier); }
inline juce::ModifierKeys ctrlAlt() { return juce::ModifierKeys (juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier); }
} // namespace take::ui
