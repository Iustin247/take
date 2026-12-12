#include "ui/Commands.h"

namespace take::ui
{
void CommandRegistry::add (Command command)
{
    jassert (find (command.id) == nullptr);
    commands.push_back (std::move (command));
}

const Command* CommandRegistry::find (const juce::String& id) const
{
    for (const auto& c : commands)
        if (c.id == id)
            return &c;
    return nullptr;
}

bool CommandRegistry::isEnabled (const juce::String& id) const
{
    const auto* c = find (id);
    return c != nullptr && (! c->enabled || c->enabled());
}

bool CommandRegistry::isTicked (const juce::String& id) const
{
    const auto* c = find (id);
    return c != nullptr && c->ticked && c->ticked();
}

juce::String CommandRegistry::nameOf (const juce::String& id) const
{
    const auto* c = find (id);
    if (c == nullptr)
        return {};
    return c->dynamicName ? c->dynamicName() : c->name;
}

bool CommandRegistry::run (const juce::String& id)
{
    const auto* c = find (id);
    if (c == nullptr || ! isEnabled (id) || ! c->run)
        return false;
    const auto copy = c->run;   // the command may change the registry's owner
    copy();
    if (onCommandRun)
        onCommandRun (id);
    return true;
}

bool CommandRegistry::keyPressed (const juce::KeyPress& pressed)
{
    for (const auto& c : commands)
        for (const auto& k : c.keys)
            if (k == pressed)
                return run (c.id) || true;
    return false;
}

juce::String CommandRegistry::describe (const juce::KeyPress& k)
{
    juce::StringArray parts;
    const auto m = k.getModifiers();
    if (m.isCtrlDown()) parts.add ("Ctrl");
    if (m.isAltDown()) parts.add ("Alt");
    if (m.isShiftDown()) parts.add ("Shift");

    const int code = k.getKeyCode();
    juce::String name;
    if (code == juce::KeyPress::spaceKey) name = "Space";
    else if (code == juce::KeyPress::homeKey) name = "Home";
    else if (code == juce::KeyPress::deleteKey) name = "Delete";
    else if (code == juce::KeyPress::backspaceKey) name = "Backspace";
    else if (code == juce::KeyPress::escapeKey) name = "Esc";
    else if (code == juce::KeyPress::returnKey) name = "Enter";
    else if (code == juce::KeyPress::leftKey) name = "Left";
    else if (code == juce::KeyPress::rightKey) name = "Right";
    else if (code == juce::KeyPress::upKey) name = "Up";
    else if (code == juce::KeyPress::downKey) name = "Down";
    else if (code >= juce::KeyPress::F1Key && code <= juce::KeyPress::F12Key) name = "F" + juce::String (code - juce::KeyPress::F1Key + 1);
    else if (code == ',') name = "comma";
    else if (code == '=' || code == '+') name = "plus";
    else if (code == '-') name = "minus";
    else name = juce::String::charToString ((juce::juce_wchar) code).toUpperCase();

    parts.add (name);
    return parts.joinIntoString ("+");
}

juce::String CommandRegistry::shortcutText (const juce::String& id) const
{
    const auto* c = find (id);
    if (c == nullptr || c->keys.isEmpty())
        return {};
    return describe (c->keys.getFirst());
}

juce::String CommandRegistry::tooltip (const juce::String& id) const
{
    const auto shortcut = shortcutText (id);
    return nameOf (id) + (shortcut.isNotEmpty() ? " (" + shortcut + ")" : juce::String());
}

juce::StringArray CommandRegistry::menuOrder()
{
    return { "File", "Edit", "Region", "Track", "Transport", "Create", "Workflows", "View", "Help" };
}

juce::PopupMenu CommandRegistry::menu (const juce::String& menuName) const
{
    juce::PopupMenu m;
    juce::String lastGroup;
    for (const auto& c : commands)
    {
        if (c.menu != menuName)
            continue;
        const auto& group = c.group;
        if (lastGroup.isNotEmpty() && group != lastGroup)
            m.addSeparator();
        lastGroup = group;

        juce::PopupMenu::Item item (c.dynamicName ? c.dynamicName() : c.name);
        item.isEnabled = ! c.enabled || c.enabled();
        item.isTicked = c.ticked && c.ticked();
        item.shortcutKeyDescription = shortcutText (c.id);
        const auto id = c.id;
        auto* self = const_cast<CommandRegistry*> (this);
        item.action = [self, id] { self->run (id); };
        m.addItem (std::move (item));
    }
    return m;
}

std::vector<const Command*> CommandRegistry::search (const juce::String& query) const
{
    juce::StringArray words;
    words.addTokens (query.toLowerCase(), " ", "");
    words.removeEmptyStrings();

    std::vector<std::pair<int, const Command*>> scored;
    for (const auto& c : commands)
    {
        const auto name = (c.dynamicName ? c.dynamicName() : c.name).toLowerCase();
        const auto haystack = name + " " + c.menu.toLowerCase();
        bool all = true;
        for (const auto& w : words)
            all = all && haystack.contains (w);
        if (! all)
            continue;
        // With no query the registry's order (menu order) stays; otherwise names that start with the
        // first word come first, then shorter names.
        int score = 0;
        if (! words.isEmpty())
            score = (name.startsWith (words[0]) ? -1000 : 0) + name.length();
        scored.push_back ({ score, &c });
    }
    std::stable_sort (scored.begin(), scored.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

    std::vector<const Command*> result;
    for (const auto& s : scored)
        result.push_back (s.second);
    return result;
}
} // namespace take::ui
