#pragma once

#include "core/Sounds.h"
#include "ui/widgets/Bindings.h"

namespace take::ui
{
// The Sound designer (spec section 5): a list (Factory, My sounds), pages Sound, Oscillators, Filter,
// Envelopes and LFO; the name, destination and a "Use" button; an oscilloscope of A, B and the mix; a
// 22-white-key keyboard (mouse or A to K). Everything edits a draft until Use or Save. (The prompt row
// arrives with generating, stage 8.)
class SoundDesigner : public juce::Component, private Session::Listener, private juce::Timer
{
public:
    explicit SoundDesigner (Session& session);
    ~SoundDesigner() override;

    static juce::StringArray pages() { return { "Sound", "Oscillators", "Filter", "Envelopes", "LFO" }; }

    // ---- actions (the UI calls these, and so does the self-test)
    const Patch& draft() const noexcept { return current; }
    void load (const Patch& patch);
    void setPage (int page);
    int page() const noexcept { return pageIndex; }
    void setMacro (int index, float normal);
    void randomize();
    void startOver();
    void revert();
    juce::Result save();
    bool use();                         // writes the draft to the destination (one undo step)
    void play (int midiNote);           // audition the draft
    juce::String destination() const { return destId; }
    void setDestination (const juce::String& trackOrRowId);

    // The oscilloscope's traces: A, B and the mix, one cycle-ish each (for tests and drawing).
    const std::array<std::vector<float>, 3>& scope() const noexcept { return traces; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    class EnvelopeGraph;
    void changed();
    void buildPage();
    void timerCallback() override;
    void renderScope();
    void selectionChanged() override;
    void documentReplaced() override;
    void appearanceChanged() override { repaint(); }

    juce::Rectangle<int> listArea() const;
    juce::Rectangle<int> tabsArea() const;
    juce::Rectangle<int> pageArea() const;
    juce::Rectangle<int> sideArea() const;
    juce::Rectangle<int> keyboardArea() const;
    juce::Rectangle<int> scopeArea() const;
    struct ListEntry
    {
        juce::String header;      // non-empty for a heading
        Patch patch;
    };
    std::vector<ListEntry> listEntries() const;
    int keyAt (juce::Point<int> p) const;   // MIDI note, or -1

    Session& session;
    Patch current, original;
    int pageIndex = 0;
    std::uint32_t randomSeed = 1;
    juce::String destId;
    bool scopeDirty = true;
    std::array<std::vector<float>, 3> traces;
    int listScroll = 0;

    std::vector<std::unique_ptr<juce::Component>> pageControls;
    juce::TextEditor nameEditor;
    DropdownButton destinationButton { "Destination" }, soundMenu { "Sound" };
    SoftButton useButton { "Use", true };
    int pressedKey = -1;
};
} // namespace take::ui
