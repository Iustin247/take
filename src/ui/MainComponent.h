#pragma once

#include "ui/Session.h"
#include "ui/editors/ArrangementView.h"
#include "ui/panes/Inspector.h"
#include "ui/panes/Library.h"
#include "ui/panes/LowerPane.h"
#include "ui/panes/Panes.h"
#include "ui/panes/Popups.h"
#include "ui/panes/Sheets.h"
#include "ui/panes/TopBar.h"

namespace take::ui
{
// Everything inside the window: the top bar, the panes on the canvas, the status line, the corner
// overlay, and the command palette above them.
class MainComponent : public juce::Component, private Session::Listener
{
public:
    explicit MainComponent (Session& session);
    ~MainComponent() override;

    static constexpr int minWidth = 1024;
    static constexpr int minHeight = 640;

    Session& getSession() noexcept { return session; }
    TopBar& topBar() noexcept { return top; }
    ArrangementView& arrangement() noexcept { return arrange; }
    CommandPalette& palette() noexcept { return commandPalette; }
    StatusBar& statusBar() noexcept { return status; }
    Inspector& inspectorPane() noexcept { return inspector; }
    LowerPaneView& lowerPane() noexcept { return lower; }

    // The sheet over the window (workflows, snapshots, loudness, deliverables, recover), if one is open.
    Sheet* sheet() const noexcept { return openSheet.get(); }
    void showSheet (std::unique_ptr<Sheet> sheet);
    void closeSheet();
    // The floating generating popup (one at a time), or nullptr.
    FloatingPanel* popup() const noexcept { return openPopup.get(); }
    void showPopup (std::unique_ptr<FloatingPanel> panel);
    void closePopup();
    void addComment();
    void editComment (const juce::String& commentId);

    // The region menu for the selection, showing only what fits it (right-click, the more button, Shift+F10).
    juce::PopupMenu regionMenu();

    // The panes that can be shown on their own (screenshot mode, View menu).
    static juce::StringArray paneNames() { return { "arrangement", "inspector", "lower", "library" }; }
    LibraryPane& libraryPane() noexcept { return library; }
    juce::Component* paneNamed (const juce::String& name);

    // Asks before throwing away unsaved edits; calls `then` unless the user cancels.
    void confirmDiscard (std::function<void()> then);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void registerCommands();
    void appearanceChanged() override;
    void documentReplaced() override;
    void viewChanged() override { resized(); }
    void registerRegionCommands();
    void askTempo();

    struct Kinds
    {
        bool audio = false, midi = false, pattern = false;
    };
    Kinds selectionKinds() const;
    juce::Array<juce::ValueTree> selectedOf (bool audio, bool midi, bool pattern) const;
    void reportResults (const juce::StringArray& messages);

    void chooseOpen();
    void chooseSaveAs (std::function<void()> after);
    void chooseBounce (bool cycleOnly);
    void chooseImport();
    void chooseMidiExport();
    void togglePunch();
    void showDevices();
    void showAbout();

    juce::ValueTree addTrackOfKind (TrackKind kind);
    juce::StringArray selection() const { return session.selectedRegions(); }
    bool hasSelection() const { return ! session.selectedRegions().isEmpty(); }
    void regionCommand (const juce::String& undoName, bool repeatable, const std::function<int (Project&, const juce::StringArray&)>& fn,
                        const juce::String& commandId);

    Session& session;
    TakeLookAndFeel lookAndFeel;
    TopBar top;
    Inspector inspector;
    ArrangementView arrange;
    LowerPaneView lower;
    LibraryPane library;
    GapHandle sideGap, lowerGap;
    int dragStartWidth = 0, dragStartHeight = 0;
    std::uint64_t humanizeSeed = 1;
    StatusBar status;
    CornerOverlay corners;
    CommandPalette commandPalette;
    juce::TooltipWindow tooltips { this, 600 };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Component::SafePointer<juce::DialogWindow> devicesWindow;
    std::unique_ptr<Sheet> openSheet;
    std::unique_ptr<FloatingPanel> openPopup;
    juce::DropShadower popupShadow { juce::DropShadow (juce::Colours::black.withAlpha (0.45f), 18, { 0, 6 }) };
};
} // namespace take::ui
