#pragma once

#include "ui/Session.h"
#include "ui/widgets/Widgets.h"

namespace take::ui
{
// The bar, beat, time, tempo and meter in the middle of the top bar. Tempo can be dragged or typed;
// the meter is chosen from a menu.
class TransportDisplay : public juce::Component, public juce::SettableTooltipClient, private Session::Listener
{
public:
    explicit TransportDisplay (Session& session);
    ~TransportDisplay() override;

    void setShowClock (bool show) { showClock = show; repaint(); }
    int idealWidth() const;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    // Areas, for tests and hit-testing.
    juce::Rectangle<int> tempoArea() const;
    juce::Rectangle<int> meterArea() const;

    void setTempo (double bpm, bool joinRapidEdits);

private:
    void transportMoved() override { repaint(); }
    void documentChanged() override { repaint(); }
    void documentReplaced() override { repaint(); }
    void appearanceChanged() override { repaint(); }
    void showMeterMenu();

    Session& session;
    bool showClock = true;
    double dragStartBpm = 120.0;
    bool draggingTempo = false;
    std::unique_ptr<juce::TextEditor> tempoEditor;
};

class TopBar : public juce::Component, private Session::Listener
{
public:
    explicit TopBar (Session& session);
    ~TopBar() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Below about 1180 px the display drops the clock.
    static constexpr int compactBelow = 1180;

    // Builds the take menu (File, Edit, Region, Track, Transport, Workflows, View, Help).
    juce::PopupMenu takeMenu() const;
    juce::PopupMenu viewMenu() const;

    TransportDisplay& display() noexcept { return transport; }
    juce::Button& playButton() noexcept { return play; }
    juce::Button& recordButton() noexcept { return record; }

private:
    void refresh();
    void documentChanged() override { refresh(); }
    void documentReplaced() override { refresh(); }
    void selectionChanged() override { refresh(); }
    void viewChanged() override { refresh(); }
    void transportMoved() override { refresh(); }
    void appearanceChanged() override;

    Session& session;
    DropdownButton menuButton { "take menu" };
    IconButton returnButton { "Return to start", Icon::Return };
    IconButton play { "Play", Icon::Play, IconButton::Style::Accent };
    IconButton record { "Record", Icon::Record };
    IconButton cycle { "Cycle", Icon::Cycle };
    TransportDisplay transport;
    IconButton metronome { "Metronome", Icon::Metronome };
    DropdownButton toolButton { "Tool" };
    IconButton undoButton { "Undo", Icon::Undo };
    IconButton redoButton { "Redo", Icon::Redo };
    DropdownButton createButton { "Create" };
    DropdownButton viewButton { "View" };
    IconButton searchButton { "Search", Icon::Search };
    juce::Rectangle<int> titleArea;
};
} // namespace take::ui
