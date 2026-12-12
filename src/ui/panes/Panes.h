#pragma once

#include "ui/Session.h"
#include "ui/widgets/Widgets.h"

namespace take::ui
{
// The status line under the panes: what just happened, the audio device, the snap grid.
class StatusBar : public juce::Component, private Session::Listener
{
public:
    explicit StatusBar (Session& session);
    ~StatusBar() override;
    void paint (juce::Graphics&) override;

    static juce::String gridName (Tick grid, const TempoMap& tempo);

private:
    void statusChanged() override { repaint(); }
    void viewChanged() override { repaint(); }
    void appearanceChanged() override { repaint(); }
    void documentReplaced() override { repaint(); }
    Session& session;
};

// Panes are plain rectangles; this one overlay rounds all their corners by painting the canvas
// colour over them. It sits above the panes and below the popups, and never takes the mouse.
class CornerOverlay : public juce::Component
{
public:
    CornerOverlay();
    void setPaneBounds (juce::Array<juce::Rectangle<int>> panes);
    void paint (juce::Graphics&) override;

private:
    juce::Array<juce::Rectangle<int>> paneBounds;
};

// The 8 px gap between two panes, which doubles as a resize handle (mouse or arrow keys).
class GapHandle : public juce::Component
{
public:
    GapHandle (bool betweenLeftAndRight, std::function<void()> onStart, std::function<void (int delta)> onDrag);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    bool keyPressed (const juce::KeyPress&) override;

private:
    bool horizontalDrag;
    std::function<void()> start;
    std::function<void (int)> drag;
};

// Ctrl+K: every command, the song's sections and tracks, searchable by typing.
class CommandPalette : public juce::Component, private juce::TextEditor::Listener
{
public:
    explicit CommandPalette (Session& session);

    void open();
    void close();
    bool isOpen() const { return isVisible(); }

    struct Item
    {
        juce::String text;
        juce::String detail;          // menu or shortcut
        std::function<void()> action;
    };
    const std::vector<Item>& items() const noexcept { return shown; }
    void setQuery (const juce::String& query);
    void setSearchText (const juce::String& text) { search.setText (text, false); setQuery (text); }
    int idealHeight() const;
    bool runSelected();

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    static constexpr int rowHeight = 32;
    static constexpr int maxRows = 9;

private:
    void textEditorTextChanged (juce::TextEditor&) override { setQuery (search.getText()); }
    void textEditorReturnKeyPressed (juce::TextEditor&) override { runSelected(); }
    void textEditorEscapeKeyPressed (juce::TextEditor&) override { close(); }
    int rowAt (juce::Point<int> p) const;

    Session& session;
    juce::TextEditor search;
    std::vector<Item> shown;
    int selected = 0;
    int firstShown = 0;
};
} // namespace take::ui
