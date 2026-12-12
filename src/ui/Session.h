#pragma once

#include "assets/AssetPool.h"
#include "ai/Service.h"
#include "core/AutoSave.h"
#include "core/MidiRules.h"
#include "engine/MidiDevices.h"
#include "core/Project.h"
#include "engine/Engine.h"
#include "ui/Commands.h"
#include "core/Scale.h"
#include "ui/Theme.h"

#include <juce_audio_devices/juce_audio_devices.h>

namespace take::ui
{
enum class Tool { Pointer, Split, Pencil };
enum class LowerPane { None, Editor, Mixer, Takes, Smart, Grid, Sound };

// Everything one open song needs: the project, its audio, the engine and audio device, and the
// view state shared by the panes (selection, tool, zoom). Message thread only.
class Session : private juce::ValueTree::Listener,
                private juce::AsyncUpdater,
                private juce::Timer,
                private juce::ChangeListener
{
public:
    struct Options
    {
        bool openAudioDevice = true;   // the self-test and screenshot mode run without one
        bool usePrefs = true;
        bool openMidi = true;          // the self-test injects MIDI instead
    };

    explicit Session (Options options);
    ~Session() override;

    Project& project() noexcept { return *proj; }
    juce::ValueTree& root() noexcept { return proj->state(); }
    AssetPool& assets() noexcept { return pool; }
    Engine& engine() noexcept { return audioEngine; }
    CommandRegistry& commands() noexcept { return registry; }
    TempoMap tempo() const { return proj->tempo(); }

    // ---- the document --------------------------------------------------------------------------------
    void newProject();
    juce::Result open (const juce::File& file);
    juce::Result save();                       // needs a file
    juce::Result saveAs (const juce::File& file);
    juce::Result openDemo (const juce::File& folder);
    static juce::File defaultDemoFolder();
    bool hasFile() const { return proj->file() != juce::File(); }
    bool isDirty() const noexcept { return dirty; }
    juce::String title() const;

    // Renders the song (or the cycle) to a 48 kHz 24-bit WAV, on this thread.
    juce::Result bounceTo (const juce::File& file, bool cycleOnly);

    // ---- selection and tools -----------------------------------------------------------------------
    const juce::StringArray& selectedRegions() const noexcept { return regionSelection; }
    juce::String selectedTrack() const { return trackSelection; }
    void selectRegions (const juce::StringArray& ids);
    void selectTrack (const juce::String& id);
    void clearSelection();
    bool isRegionSelected (const juce::String& id) const { return regionSelection.contains (id); }

    Tool tool() const noexcept { return currentTool; }
    void setTool (Tool t);
    static juce::String toolName (Tool t);

    bool snapOn() const noexcept { return snap; }
    void setSnap (bool on);

    // The arrangement's zoom and scroll.
    TimeAxis& axis() noexcept { return timeAxis; }
    void setAxis (const TimeAxis& a);
    Tick grid() const;                       // the snap grid at the current zoom
    Tick snapped (Tick t) const;             // to the grid when snap is on

    // ---- panes --------------------------------------------------------------------------------------
    bool inspectorShown() const noexcept { return inspector; }
    void showInspector (bool show);
    bool inspectorOnRight() const noexcept { return inspectorRight; }
    void setInspectorOnRight (bool right);
    bool libraryShown() const noexcept { return library; }
    void showLibrary (bool show);
    LowerPane lowerPane() const noexcept { return lower; }
    void setLowerPane (LowerPane pane);
    static juce::String lowerPaneName (LowerPane pane);
    int inspectorWidth() const noexcept { return inspectorW; }
    int lowerHeight() const noexcept { return lowerH; }
    void setPaneSizes (int inspectorWidth, int lowerHeight);

    // Workspaces (spec section 11): Arrange, Record, Edit, Mix, Produce (Alt+1 to 5), plus the user's own,
    // kept in ~/.take/ui.json.
    struct Workspace
    {
        juce::String name;
        bool inspector = false, inspectorRight = false, library = false;
        LowerPane lower = LowerPane::None;
        int inspectorWidth = 268, lowerHeight = 330;
    };
    static std::vector<Workspace> builtInWorkspaces();
    const std::vector<Workspace>& userWorkspaces() const noexcept { return ownWorkspaces; }
    void applyWorkspace (const Workspace& w);
    Workspace currentLayout (const juce::String& name) const;
    void saveWorkspace (const juce::String& name);     // replaces one of the same name
    void removeWorkspace (const juce::String& name);
    juce::String workspaceName() const { return workspace; }
    static juce::String lowerPaneKey (LowerPane pane);
    static LowerPane lowerPaneFromKey (const juce::String& key);

    // Piano roll helpers
    bool scaleSnapOn() const noexcept { return scaleSnap; }
    void setScaleSnap (bool on);
    ChordKind chordTool() const noexcept { return chord; }
    void setChordTool (ChordKind kind);

    // ---- transport ----------------------------------------------------------------------------------
    bool isPlaying() const noexcept { return transportPlaying; }
    void play();
    void stop();
    void togglePlay();
    void returnToStart();
    void setPlayhead (Tick t);
    Tick playhead() const;                   // where the transport is now
    bool metronomeOn() const noexcept { return metronome; }
    void setMetronome (bool on);
    void toggleCycle();
    void setCycle (Tick start, Tick end);

    // ---- recording (spec section 4) -----------------------------------------------------------------
    // Starts recording on the armed audio tracks (with the count-in), or stops and keeps the takes.
    void toggleRecord();
    bool isRecording() const noexcept { return recording; }
    Tick recordStart() const noexcept { return recordFrom; }
    // Arming opens the device's inputs the first time (the microphone is not opened before that).
    void setArm (const juce::String& trackId, bool on);
    void setMonitor (const juce::String& trackId, bool on);
    int numInputChannels() const;

    // ---- other song-wide actions -------------------------------------------------------------------
    // Imports files as new tracks at the playhead. One undo step.
    void importFiles (const juce::Array<juce::File>& files);
    // Opens an auto-saved song (it gets no file: Save asks where).
    juce::Result recover (const autosave::Entry& entry);
    // Writes the auto-save now if the song changed since the last one (the timer does this every 90 s).
    void autoSaveNow();
    juce::String autoSaveKey() const { return autosaveKey; }

    // "Hear proposed": plays a changed copy of the song from rom without touching the song.
    void hearCopy (const juce::ValueTree& copy, Tick from);
    void stopHearing();
    bool isHearingCopy() const noexcept { return hearing; }

    // ---- generating (spec section 10) ------------------------------------------------------------------
    ai::Service& ai() noexcept { return aiService; }
    // The "With" choice, remembered separately for notes and for words (in ui.json).
    juce::String noteEngine() const { return notesWith; }
    juce::String wordEngine() const { return wordsWith; }
    void setNoteEngine (const juce::String& key) { notesWith = key; savePrefs(); }
    void setWordEngine (const juce::String& key) { wordsWith = key; savePrefs(); }
    // The take drawn over the song while a two-takes popup shows it (owned by the popup), or nullptr.
    void showTake (const ai::Take* take, const ai::Plan* plan);
    const ai::Take* shownTake() const noexcept { return takeShown; }
    const ai::Plan* shownPlan() const noexcept { return planShown; }

    // ---- MIDI keyboards (spec section 8) ----------------------------------------------------------------
    MidiDevices& midiDevices() noexcept { return *midi; }
    juce::String liveTarget() const { return liveTargetId; }          // "designer", a track id, or empty
    juce::String liveTargetName() const;                              // "Felt piano", "the Sound designer"
    juce::String keyboardName() const { return lastKeyboard; }
    bool midiActive() const;                                          // a note in the last 300 ms
    void updateLiveTarget();
    // The Sound designer's draft while it is open (nullptr when it closes).
    void setDesignerDraft (const PatchParams* draft);
    // MIDI learn: the next controller moved drives `target` ("smart:3" or a control's key).
    MidiLearn& midiLearn() noexcept { return learn; }
    void startLearn (const juce::String& target, const juce::String& name);
    // Controls register so learned controllers can move them.
    void registerControl (const juce::String& key, const void* owner, std::function<void (double normal)> setter);
    void unregisterControl (const void* owner);
    // Turns the last two minutes played (without recording) into a region on the keys' track.
    void captureMidi();
    MidiCapture& midiCapture() noexcept { return capture; }
    // Handles what arrived from keyboards (the timer calls it; the self-test too).
    void handleMidiInput();

    // ---- the live grid (spec section 6). Launching is never saved.
    enum class CellState { Off, Queued, Playing, Stopping };
    // Starts a loop on the next bar (starting the transport if needed), or stops it on the next bar.
    void toggleCell (const juce::String& cellId);
    void launchScene (int scene);
    void stopAllCells();
    CellState cellState (const juce::String& cellId) const;
    double cellProgress (const juce::String& cellId) const;     // 0..1 through the loop while playing
    // Copies a region into its track's grid (the first free scene). One undo step. Returns the cell's id.
    juce::String addToGrid (const juce::String& regionId);
    // Copies a scene's loops into the song at the playhead's bar. One undo step.
    int copySceneToSong (int scene);
    std::int64_t nextBarSample() const;

    // Advances the engine by hand when there is no audio device (self-test).
    void pumpAudio (int numSamples);
    // The same, with a test signal on input 1 and 2 (the self-test records with it).
    void pumpAudioWithInput (int numSamples);
    bool hasAudioDevice() const noexcept { return deviceOpen; }
    juce::AudioDeviceManager& deviceManager() noexcept { return devices; }
    juce::String deviceName() const;

    // ---- status and appearance ---------------------------------------------------------------------
    void setStatus (const juce::String& message);
    juce::String status() const { return statusText; }
    void setTheme (ThemeName name);
    void setTextScale (float scale);

    // ---- listeners ----------------------------------------------------------------------------------
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void documentChanged() {}     // any edit (after it happened)
        virtual void documentReplaced() {}    // new, open, demo
        virtual void selectionChanged() {}
        virtual void viewChanged() {}         // zoom, scroll, tool, snap
        virtual void transportMoved() {}      // about 30 times a second while playing, and on jumps
        virtual void appearanceChanged() {}   // theme, text size
        virtual void statusChanged() {}
    };
    void addListener (Listener* l) { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

    // Rebuilds the engine's plan now instead of on the next message loop turn.
    void flushPlan();

private:
    void adopt (std::unique_ptr<Project> newProject);
    void rebuildPlan();
    void loadPrefs();
    void savePrefs();
    void reprepareForDevice();
    void syncMonitors();
    bool ensureInputs();
    void finishRecording();

    void valueTreePropertyChanged (juce::ValueTree& node, const juce::Identifier& property) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { planStale = true; edited(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { planStale = true; edited(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { planStale = true; edited(); }
    void edited();
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    Options options;
    std::unique_ptr<Project> proj;
    AssetPool pool;
    Engine audioEngine;
    CommandRegistry registry;
    juce::AudioDeviceManager devices;
    bool deviceOpen = false;

    juce::StringArray regionSelection;
    juce::String trackSelection;
    Tool currentTool = Tool::Pointer;
    bool snap = true;
    bool metronome = false;
    bool transportPlaying = false;   // what the user asked for; the audio thread follows
    bool dirty = false;
    bool planStale = false;   // false while only mixer settings changed
    TimeAxis timeAxis { 40.0, 0 };
    bool inspector = false, inspectorRight = false, scaleSnap = false, library = false;
    LowerPane lower = LowerPane::None;
    int inspectorW = 268, lowerH = 330;
    std::vector<Workspace> ownWorkspaces;
    juce::String workspace;

    ai::Service aiService;
    juce::String notesWith = "model", wordsWith = "builtin";
    const ai::Take* takeShown = nullptr;
    const ai::Plan* planShown = nullptr;
    std::unique_ptr<MidiDevices> midi;
    MidiLearn learn;
    MidiCapture capture;
    juce::String liveTargetId, lastKeyboard;
    double lastNoteSeconds = -10.0;
    bool wasActive = false;
    int midiPollTicks = 0;
    std::optional<PatchParams> designerDraft;
    struct RecordedNote { Tick t; int pitch; int velocity; };
    std::vector<RecordedNote> midiTake;
    std::map<juce::String, std::vector<std::pair<const void*, std::function<void (double)>>>> controlSetters;
    void applyLearned (const juce::String& target, float normal);
    void saveLearn();
    ChordKind chord = ChordKind::Off;
    Tick stoppedAt = 0;
    std::int64_t lastPublishedPosition = -1;
    juce::String statusText;
    juce::ListenerList<Listener> listeners;

    bool recording = false, hearing = false;
    Tick recordFrom = 0;
    bool changedSinceAutosave = false;
    juce::String autosaveKey;
    int autosaveTicks = 0;
    std::int64_t inputClock = 0;
};
} // namespace take::ui
