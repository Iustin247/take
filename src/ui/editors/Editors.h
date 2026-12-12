#pragma once

#include "core/Pattern.h"
#include "ui/widgets/Bindings.h"

namespace take::ui
{
// The audio editor (spec section 6): the source waveform faint, the region's edited waveform in the
// track colour; square handles drag the fades; a line drags the gain; transients or silence are found
// and shown before splitting.
class AudioEditor : public juce::Component, private Session::Listener
{
public:
    AudioEditor (Session& session, const juce::String& regionId);
    ~AudioEditor() override;

    enum class Find { Off, Transients, Silence };
    void setFind (Find f);
    Find find() const noexcept { return finding; }
    const std::vector<Tick>& foundTransients() const noexcept { return transients; }
    const std::vector<std::pair<Tick, Tick>>& foundSilence() const noexcept { return silence; }

    juce::Rectangle<int> waveArea() const;
    juce::Rectangle<int> fadeInHandle() const;
    juce::Rectangle<int> fadeOutHandle() const;
    juce::Rectangle<int> gainHandle() const;

    // Gestures (the mouse calls these; so does the self-test).
    void pressAt (juce::Point<int> p);
    void dragTo (juce::Point<int> p);
    void release();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override { pressAt (e.getPosition()); }
    void mouseDrag (const juce::MouseEvent& e) override { dragTo (e.getPosition()); }
    void mouseUp (const juce::MouseEvent&) override { release(); }
    void mouseMove (const juce::MouseEvent&) override;

private:
    void documentChanged() override;
    void appearanceChanged() override { repaint(); }
    void refind();
    juce::PopupMenu actionsMenu();

    // seconds of the asset <-> x
    double secondsAtX (int x) const;
    int xAtSeconds (double s) const;

    Session& session;
    juce::String regionId;
    juce::ValueTree region;
    DropdownButton fadeInShape { "Fade-in shape" }, fadeOutShape { "Fade-out shape" }, findButton { "Find" },
        amount { "Amount" }, actions { "Actions" };
    Find finding = Find::Off;
    double sensitivity = 0.5;
    double thresholdDb = -45.0;
    std::vector<Tick> transients;
    std::vector<std::pair<Tick, Tick>> silence;

    enum class Drag { None, FadeIn, FadeOut, Gain } drag = Drag::None;
    juce::Point<int> pressPos;
    double dragStartValue = 0.0;
    double viewStart = 0.0, viewEnd = 1.0;   // asset seconds shown
};

// The piano roll (spec section 6).
class PianoRoll : public juce::Component, private Session::Listener
{
public:
    PianoRoll (Session& session, const juce::String& regionId);
    ~PianoRoll() override;

    static constexpr int keyboardWidth = 54;
    static constexpr int rulerHeight = 22;
    static constexpr int velocityHeight = 64;
    static constexpr int toolbarHeight = 44;

    int rowHeight() const noexcept { return rowH; }
    juce::Rectangle<int> gridArea() const;
    juce::Rectangle<int> velocityArea() const;
    int xForTick (Tick contentTick) const;          // content ticks (the take's own time)
    Tick tickAtX (int x) const;
    int yForPitch (int pitch) const;
    int pitchAtY (int y) const;
    juce::Rectangle<int> noteBounds (const juce::ValueTree& note) const;

    juce::Array<juce::ValueTree> notes() const;
    const juce::StringArray& selectedNotes() const noexcept { return selection; }
    void selectNotes (const juce::StringArray& ids) { selection = ids; repaint(); }

    // Quantize panel
    bool quantizePanelOpen() const noexcept { return quantizeOpen; }
    void openQuantizePanel (bool open);
    Tick quantizeGrid() const noexcept { return qGrid; }
    void setQuantizeGrid (Tick g) { qGrid = g; repaint(); }
    double quantizeStrength() const noexcept { return qStrength; }
    void setQuantizeStrength (double s) { qStrength = juce::jlimit (0.0, 1.0, s); repaint(); }
    Tick proposedOnset (const juce::ValueTree& note) const;
    void applyQuantize();

    // Gestures
    void pressAt (juce::Point<int> p, juce::ModifierKeys mods, int clicks = 1);
    void dragTo (juce::Point<int> p, juce::ModifierKeys mods);
    void release (juce::Point<int> p);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override { pressAt (e.getPosition(), e.mods, e.getNumberOfClicks()); }
    void mouseDrag (const juce::MouseEvent& e) override { dragTo (e.getPosition(), e.mods); }
    void mouseUp (const juce::MouseEvent& e) override { release (e.getPosition()); }
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void documentChanged() override;
    void viewChanged() override;
    void appearanceChanged() override { repaint(); }
    void transportMoved() override { repaint(); }
    void addNotesAt (juce::Point<int> p);
    void audition (int pitch, int velocity);
    Tick snap (Tick t) const;
    int snapPitch (int pitch) const;
    juce::ValueTree take() const;
    juce::PopupMenu scaleMenu();
    juce::String scaleLabel() const;

    Session& session;
    juce::String regionId;
    juce::ValueTree region;
    juce::StringArray selection;
    double pixelsPerTick = 0.1;
    Tick leftTick = 0;
    int rowH = 12;
    int topPitch = 84;   // highest visible pitch

    DropdownButton chordButton { "Chord" }, scaleButton { "Scale" }, quantizeButton { "Quantize" }, gridButton { "Grid" };
    Knob strengthKnob;
    SoftButton applyButton { "Apply", true };

    bool quantizeOpen = false;
    Tick qGrid = kTicksPerSixteenth;
    double qStrength = 1.0;

    enum class Drag { None, Move, Resize, Marquee, Velocity, Draw } drag = Drag::None;
    juce::Point<int> pressPos;
    juce::String anchorNote;
    Tick anchorStart = 0, appliedDt = 0;
    int appliedDp = 0;
    Tick appliedDd = 0, anchorLength = 0;
    juce::Rectangle<int> marquee;
    bool dragged = false;
};

// The step sequencer for drum machine regions (spec section 6).
class StepSequencer : public juce::Component, private Session::Listener
{
public:
    StepSequencer (Session& session, const juce::String& regionId);
    ~StepSequencer() override;

    enum class Mode { Level, Chance, Ratchets };
    void setMode (Mode m) { mode = m; refreshToolbar(); repaint(); }
    Mode getMode() const noexcept { return mode; }
    int editingBar() const noexcept { return bar; }
    void setEditingBar (int b);

    juce::ValueTree pattern() const;
    juce::Rectangle<int> cellBounds (int row, int step) const;
    juce::Rectangle<int> padBounds (int row) const;

    // Gestures
    void pressAt (juce::Point<int> p, juce::ModifierKeys mods);
    void dragTo (juce::Point<int> p);
    void release();

    void useGroove (const juce::String& style, bool fill);
    void makeUnique (bool oneBar);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override { pressAt (e.getPosition(), e.mods); }
    void mouseDrag (const juce::MouseEvent& e) override { dragTo (e.getPosition()); }
    void mouseUp (const juce::MouseEvent&) override { release(); }
    bool keyPressed (const juce::KeyPress&) override;

private:
    void documentChanged() override;
    void appearanceChanged() override { repaint(); }
    void transportMoved() override { repaint(); }
    void refreshToolbar();
    void write (const PatternData& data, const juce::String& undoName, bool joinRapid = false);
    void auditionRow (int row);
    int barCount() const;

    Session& session;
    juce::String regionId;
    juce::ValueTree region;
    Mode mode = Mode::Level;
    int bar = 0;
    int cursorRow = 0, cursorStep = 0;

    DropdownButton patternButton { "Pattern" }, barButton { "Bar" }, modeButton { "Edit" }, drummerButton { "Drummer" };
    Knob swing;

    int dragRow = -1, dragStep = -1;
    juce::Point<int> pressPos;
    int dragStartValue = 0;
    bool dragged = false;
};
} // namespace take::ui
