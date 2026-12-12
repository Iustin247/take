#pragma once

#include "assets/AssetPool.h"
#include "core/Project.h"
#include "engine/Engine.h"
#include "ui/Commands.h"
#include "ui/Theme.h"

#include <juce_audio_devices/juce_audio_devices.h>

namespace take::ui
{
enum class Tool { Pointer, Split, Pencil };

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

    // Advances the engine by hand when there is no audio device (self-test).
    void pumpAudio (int numSamples);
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

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { edited(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { edited(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { edited(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { edited(); }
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
    TimeAxis timeAxis { 40.0, 0 };
    Tick stoppedAt = 0;
    std::int64_t lastPublishedPosition = -1;
    juce::String statusText;
    juce::ListenerList<Listener> listeners;
};
} // namespace take::ui
