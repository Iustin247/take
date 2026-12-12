#include "ui/Session.h"
#include "core/Paths.h"
#include "core/RegionEdits.h"
#include "core/ProjectIO.h"
#include "engine/DemoSong.h"
#include "engine/Dsp.h"
#include "engine/Import.h"
#include "engine/OfflineRenderer.h"
#include "engine/Recording.h"
#include "engine/RegionProcessing.h"

namespace take::ui
{
Session::Session (Options o)
    : options (o), proj (std::make_unique<Project>()), autosaveKey (juce::Uuid().toDashedString().removeCharacters ("-"))
{
    if (options.usePrefs)
        loadPrefs();

    proj->state().addListener (this);
    audioEngine.prepare (48000.0, 512);
    rebuildPlan();

    if (options.openAudioDevice)
    {
        const auto error = devices.initialiseWithDefaultDevices (0, 2);
        deviceOpen = error.isEmpty() && devices.getCurrentAudioDevice() != nullptr;
        if (deviceOpen)
        {
            devices.addChangeListener (this);
            reprepareForDevice();
        }
        else
            statusText = "No audio output: " + (error.isNotEmpty() ? error : juce::String ("no device found")) + ".";
    }

    startTimerHz (30);
}

Session::~Session()
{
    stopTimer();
    cancelPendingUpdate();
    if (recording)
        audioEngine.recorder.stop();
    if (! dirty)
        autosave::remove (autosaveKey);   // nothing to recover
    if (deviceOpen)
    {
        devices.removeChangeListener (this);
        devices.removeAudioCallback (&audioEngine);
        devices.closeAudioDevice();
    }
    proj->state().removeListener (this);
}

// ---- the document -----------------------------------------------------------------------------------

void Session::adopt (std::unique_ptr<Project> newProject)
{
    audioEngine.stop();
    if (recording)
        audioEngine.recorder.stop();
    recording = hearing = false;
    transportPlaying = false;
    if (! dirty)
        autosave::remove (autosaveKey);
    autosaveKey = juce::Uuid().toDashedString().removeCharacters ("-");
    changedSinceAutosave = false;
    proj->state().removeListener (this);
    proj = std::move (newProject);
    proj->state().addListener (this);

    pool.clear();
    const auto problems = pool.loadProjectAssets (proj->state(), proj->audioFolder());
    regionSelection.clear();
    trackSelection.clear();
    stoppedAt = doc::getTick (proj->state(), ids::playhead);
    dirty = false;
    rebuildPlan();
    syncMonitors();
    audioEngine.setPosition (audioEngine.sampleRate() > 0 ? tempo().ticksToSamples (stoppedAt, audioEngine.sampleRate()) : 0);

    listeners.call ([] (Listener& l) { l.documentReplaced(); });
    setStatus (problems.isEmpty() ? juce::String() : problems.joinIntoString (" "));
}

void Session::newProject()
{
    adopt (std::make_unique<Project>());
    setStatus ("New song.");
}

juce::Result Session::open (const juce::File& file)
{
    auto loaded = io::loadProject (file);
    if (loaded.project == nullptr)
        return juce::Result::fail (loaded.error);
    adopt (std::move (loaded.project));
    if (! loaded.warnings.isEmpty())
        setStatus (loaded.warnings.joinIntoString (" "));
    else
        setStatus ("Opened " + file.getFileName() + ".");
    return juce::Result::ok();
}

juce::Result Session::save()
{
    if (! hasFile())
        return juce::Result::fail ("This song has no file yet.");
    return saveAs (proj->file());
}

juce::Result Session::saveAs (const juce::File& file)
{
    // The playhead is remembered in the file but is not an edit.
    proj->state().removeListener (this);
    proj->state().setProperty (ids::playhead, (juce::int64) playhead(), nullptr);
    proj->state().addListener (this);

    const auto result = io::saveProject (*proj, file);
    if (result.wasOk())
    {
        dirty = false;
        changedSinceAutosave = false;
        autosave::remove (autosaveKey);
        setStatus ("Saved " + file.getFileName() + ".");
        listeners.call ([] (Listener& l) { l.documentChanged(); });
    }
    return result;
}

juce::File Session::defaultDemoFolder()
{
    return paths::userDir().getChildFile ("demo");
}

juce::Result Session::openDemo (const juce::File& folder)
{
    auto demo = demo::createDemo (folder);
    if (demo.project == nullptr)
        return juce::Result::fail (demo.error);
    adopt (std::move (demo.project));

    // The demo opens on the first chorus vocal region.
    for (const auto& track : doc::container (root(), ids::TRACKS))
        for (const auto& clip : track.getChildWithName (ids::CLIPS))
            if (clip.getProperty (ids::name).toString() == "Chorus vocal")
            {
                selectTrack (track.getProperty (ids::id).toString());
                selectRegions ({ clip.getProperty (ids::id).toString() });
                setPlayhead (doc::getTick (clip, ids::start));
            }
    setLowerPane (LowerPane::Editor);
    setStatus ("Low Water: a demo song. Its recordings were made by TAKE and are demo material.");
    return juce::Result::ok();
}

juce::String Session::title() const
{
    const auto t = proj->state().getProperty (ids::title).toString();
    if (hasFile())
        return proj->file().getFileNameWithoutExtension();
    return t.isNotEmpty() ? t : "Untitled";
}

juce::Result Session::bounceTo (const juce::File& file, bool cycleOnly)
{
    RenderRequest request;
    if (cycleOnly)
    {
        request.start = doc::getTick (root(), ids::loopStart);
        request.end = doc::getTick (root(), ids::loopEnd);
        request.maxTailSeconds = 0.0;   // exactly the cycle, so it loops cleanly
        if (request.end <= request.start)
            return juce::Result::fail ("The cycle is empty.");
    }
    else if (projectEndTick (root()) == 0)
        return juce::Result::fail ("There is nothing to bounce yet.");

    const auto result = bounceToWav (root(), pool, file, request);
    if (result.wasOk())
        setStatus ("Bounced to " + file.getFileName() + " (48 kHz, 24-bit).");
    return result;
}

// ---- edits and the plan -------------------------------------------------------------------------------

void Session::valueTreePropertyChanged (juce::ValueTree& node, const juce::Identifier& property)
{
    // Mixer settings reach the engine through atomics; everything else needs a new plan.
    static const juce::Identifier* mixOnly[] = { &ids::gainDb, &ids::pan, &ids::mute, &ids::solo, &ids::eqLow, &ids::eqMid,
                                                 &ids::eqHigh, &ids::compOn, &ids::compThresh, &ids::delayMix, &ids::delayFb,
                                                 &ids::reverbSend, &ids::echoSend, &ids::reverbReturnDb, &ids::echoReturnDb,
                                                 &ids::mainGainDb, &ids::height, &ids::collapsed, &ids::showAuto };
    // Plugin values reach the engine the same way; a different effect needs a new plan (its lanes may move).
    if ((node.hasType (ids::INSERT) || node.hasType (ids::DEVICE) || node.hasType (ids::MACRO) || node.hasType (ids::MOVE))
        && property != ids::fx)
    {
        edited();
        return;
    }
    bool settingsOnly = node.hasType (ids::TRACK) || node.hasType (ids::PROJECT);
    if (settingsOnly)
    {
        settingsOnly = false;
        for (auto* id : mixOnly)
            settingsOnly = settingsOnly || *id == property;
    }
    if (! settingsOnly)
        planStale = true;
    edited();
}

void Session::edited()
{
    dirty = true;
    changedSinceAutosave = true;
    triggerAsyncUpdate();
}

void Session::handleAsyncUpdate()
{
    // Structural changes (adding a track, for instance) also need a plan. While a changed copy is being
    // heard, the song's plan waits.
    if (hearing)
        return;
    if (planStale)
        rebuildPlan();
    else
        audioEngine.syncSettings (proj->state());
    planStale = false;
    syncMonitors();
    listeners.call ([] (Listener& l) { l.documentChanged(); });
}

void Session::flushPlan()
{
    if (isUpdatePending())
        handleUpdateNowIfNeeded();
}

void Session::rebuildPlan()
{
    audioEngine.update (proj->state(), pool);
}

// ---- selection ---------------------------------------------------------------------------------------

void Session::selectRegions (const juce::StringArray& ids)
{
    regionSelection = ids;
    if (! ids.isEmpty())
        if (auto clip = doc::findById (root(), ids[0]); clip.isValid())
            trackSelection = doc::trackOf (clip).getProperty (ids::id).toString();
    listeners.call ([] (Listener& l) { l.selectionChanged(); });
}

void Session::selectTrack (const juce::String& id)
{
    trackSelection = id;
    listeners.call ([] (Listener& l) { l.selectionChanged(); });
}

void Session::clearSelection()
{
    regionSelection.clear();
    listeners.call ([] (Listener& l) { l.selectionChanged(); });
}

void Session::setTool (Tool t)
{
    currentTool = t;
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

juce::String Session::toolName (Tool t)
{
    switch (t)
    {
        case Tool::Pointer: return "Pointer";
        case Tool::Split: return "Split";
        case Tool::Pencil: return "Pencil";
    }
    return "Pointer";
}

void Session::setSnap (bool on)
{
    snap = on;
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

void Session::setAxis (const TimeAxis& a)
{
    timeAxis = a;
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

Tick Session::grid() const
{
    return timeAxis.gridForSpacing (tempo(), 14.0);
}

Tick Session::snapped (Tick t) const
{
    return snap ? nearestGridLine (t, grid()) : t;
}

// ---- panes -------------------------------------------------------------------------------------------

void Session::showInspector (bool show)
{
    inspector = show;
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

void Session::showLibrary (bool show)
{
    library = show;
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

void Session::setInspectorOnRight (bool right)
{
    inspectorRight = right;
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

void Session::setLowerPane (LowerPane pane)
{
    lower = pane;
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

juce::String Session::lowerPaneName (LowerPane pane)
{
    switch (pane)
    {
        case LowerPane::Editor: return "Editor";
        case LowerPane::Mixer: return "Mixer";
        case LowerPane::Takes: return "Takes";
        case LowerPane::Smart: return "Smart Controls";
        case LowerPane::Grid: return "Live grid";
        case LowerPane::Sound: return "Sound designer";
        case LowerPane::None: break;
    }
    return {};
}

std::vector<Session::Workspace> Session::builtInWorkspaces()
{
    return {
        { "Arrange", false, false, false, LowerPane::None, 268, 330 },
        { "Record", true, false, false, LowerPane::Takes, 268, 300 },
        { "Edit", true, false, false, LowerPane::Editor, 268, 380 },
        { "Mix", false, false, false, LowerPane::Mixer, 268, 420 },
        { "Produce", true, false, true, LowerPane::Smart, 268, 260 },
    };
}

juce::String Session::lowerPaneKey (LowerPane pane)
{
    switch (pane)
    {
        case LowerPane::Editor: return "editor";
        case LowerPane::Mixer: return "mixer";
        case LowerPane::Takes: return "takes";
        case LowerPane::Smart: return "smart";
        case LowerPane::Grid: return "grid";
        case LowerPane::Sound: return "sound";
        case LowerPane::None: break;
    }
    return "none";
}

LowerPane Session::lowerPaneFromKey (const juce::String& key)
{
    for (auto pane : { LowerPane::Editor, LowerPane::Mixer, LowerPane::Takes, LowerPane::Smart, LowerPane::Grid, LowerPane::Sound })
        if (lowerPaneKey (pane) == key)
            return pane;
    return LowerPane::None;
}

void Session::applyWorkspace (const Workspace& w)
{
    inspector = w.inspector;
    inspectorRight = w.inspectorRight;
    library = w.library;
    lower = w.lower;
    inspectorW = juce::jlimit (220, 420, w.inspectorWidth);
    lowerH = juce::jlimit (160, 2000, w.lowerHeight);
    workspace = w.name;
    listeners.call ([] (Listener& l) { l.viewChanged(); });
    setStatus ("Workspace: " + w.name + ".");
}

Session::Workspace Session::currentLayout (const juce::String& name) const
{
    return { name, inspector, inspectorRight, library, lower, inspectorW, lowerH };
}

void Session::saveWorkspace (const juce::String& name)
{
    const auto clean = name.trim().substring (0, 30);
    if (clean.isEmpty())
        return;
    removeWorkspace (clean);
    ownWorkspaces.push_back (currentLayout (clean));
    workspace = clean;
    savePrefs();
    setStatus ("Saved the layout as the workspace \"" + clean + "\".");
}

void Session::removeWorkspace (const juce::String& name)
{
    ownWorkspaces.erase (std::remove_if (ownWorkspaces.begin(), ownWorkspaces.end(), [&] (const Workspace& w) { return w.name == name; }),
                         ownWorkspaces.end());
    savePrefs();
}

void Session::setPaneSizes (int inspectorWidth, int lowerHeight)
{
    inspectorW = juce::jlimit (220, 420, inspectorWidth);
    lowerH = juce::jlimit (160, 2000, lowerHeight);
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

void Session::setScaleSnap (bool on)
{
    scaleSnap = on;
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

void Session::setChordTool (ChordKind kind)
{
    chord = kind;
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

// ---- transport ---------------------------------------------------------------------------------------

void Session::play()
{
    if (hearing)
        stopHearing();
    flushPlan();
    audioEngine.setPosition (tempo().ticksToSamples (stoppedAt, audioEngine.sampleRate()));
    audioEngine.play (0);
    transportPlaying = true;
    listeners.call ([] (Listener& l) { l.transportMoved(); });
}

void Session::stop()
{
    if (hearing)
    {
        stopHearing();
        return;
    }
    stopAllCells();
    if (isPlaying())
        stoppedAt = playhead();
    audioEngine.stop();
    transportPlaying = false;
    if (recording)
        finishRecording();
    listeners.call ([] (Listener& l) { l.transportMoved(); });
}

void Session::togglePlay()
{
    if (isPlaying())
        stop();
    else
        play();
}

void Session::returnToStart()
{
    setPlayhead (0);
}

void Session::setPlayhead (Tick t)
{
    stoppedAt = std::max<Tick> (0, t);
    audioEngine.setPosition (tempo().ticksToSamples (stoppedAt, audioEngine.sampleRate()));
    lastPublishedPosition = -1;
    listeners.call ([] (Listener& l) { l.transportMoved(); });
}

Tick Session::playhead() const
{
    if (transportPlaying && audioEngine.isPlaying())
        return tempo().samplesToTicks (audioEngine.position(), audioEngine.sampleRate());
    return stoppedAt;
}

void Session::setMetronome (bool on)
{
    metronome = on;
    audioEngine.setMetronome (on);
    listeners.call ([] (Listener& l) { l.viewChanged(); });
}

void Session::toggleCycle()
{
    proj->beginGesture ("Cycle");
    root().setProperty (ids::loopOn, ! (bool) root().getProperty (ids::loopOn, false), proj->um());
}

void Session::setCycle (Tick start, Tick end)
{
    if (end <= start)
        return;
    root().setProperty (ids::loopStart, (juce::int64) start, proj->um());
    root().setProperty (ids::loopEnd, (juce::int64) end, proj->um());
    root().setProperty (ids::loopOn, true, proj->um());
}

void Session::pumpAudio (int numSamples)
{
    flushPlan();
    juce::AudioBuffer<float> scratch (2, juce::jmax (1, numSamples));
    audioEngine.process (scratch.getArrayOfWritePointers(), 2, numSamples);
    timerCallback();
}

void Session::pumpAudioWithInput (int numSamples)
{
    flushPlan();
    juce::AudioBuffer<float> in (2, juce::jmax (1, numSamples)), out (2, juce::jmax (1, numSamples));
    for (int i = 0; i < numSamples; ++i)
    {
        const auto v = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) (inputClock + i) / audioEngine.sampleRate());
        in.setSample (0, i, v);
        in.setSample (1, i, v);
    }
    inputClock += numSamples;
    audioEngine.processWithInputs (in.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 2, numSamples);
    timerCallback();
}

// ---- recording ---------------------------------------------------------------------------------------

int Session::numInputChannels() const
{
    if (auto* device = devices.getCurrentAudioDevice())
        return device->getActiveInputChannels().countNumberOfSetBits();
    return 2;   // no device: the self-test feeds two inputs
}

bool Session::ensureInputs()
{
    if (! deviceOpen)
        return true;
    if (numInputChannels() > 0)
        return true;
    auto setup = devices.getAudioDeviceSetup();
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    setup.inputChannels.setRange (0, 2, true);
    const auto error = devices.setAudioDeviceSetup (setup, true);
    reprepareForDevice();
    if (error.isNotEmpty() || numInputChannels() == 0)
    {
        setStatus ("This audio device has no inputs to record from" + (error.isNotEmpty() ? ": " + error : juce::String (".")));
        return false;
    }
    return true;
}

void Session::setArm (const juce::String& trackId, bool on)
{
    auto track = doc::findById (root(), trackId);
    if (! track.hasType (ids::TRACK))
        return;
    proj->beginGesture (on ? "Arm" : "Disarm");
    track.setProperty (ids::arm, on, proj->um());
    if (on)
        ensureInputs();
}

void Session::setMonitor (const juce::String& trackId, bool on)
{
    auto track = doc::findById (root(), trackId);
    if (! track.hasType (ids::TRACK))
        return;
    proj->beginGesture ("Monitor");
    track.setProperty (ids::monitor, on, proj->um());
    if (on)
        ensureInputs();
}

void Session::syncMonitors()
{
    audioEngine.clearMonitors();
    int slot = 0;
    for (const auto& track : doc::container (root(), ids::TRACKS))
    {
        if (slot >= Engine::maxMonitors || doc::kindOf (track) != TrackKind::Audio || ! (bool) track.getProperty (ids::arm, false)
            || ! (bool) track.getProperty (ids::monitor, false) || (bool) track.getProperty (ids::mute, false))
            continue;
        int first = 0, num = 1;
        recording::parseInput (track.getProperty (ids::input).toString(), first, num);
        audioEngine.setMonitor (slot++, first, num, dsp::dbToGain ((float) (double) track.getProperty (ids::gainDb, 0.0)),
                                (float) (double) track.getProperty (ids::pan, 0.0));
    }
}

void Session::toggleRecord()
{
    if (recording)
    {
        stop();
        return;
    }
    if (hearing)
        stopHearing();

    const auto targets = recording::targetsFor (root(), processing::audioFolder (*proj));
    if (targets.empty())
    {
        setStatus ("Arm an audio track first: R on its header.");
        return;
    }
    if (! ensureInputs())
        return;

    flushPlan();
    if (const auto error = audioEngine.recorder.start (targets, audioEngine.sampleRate()); error.isNotEmpty())
    {
        setStatus (error);
        return;
    }
    recording = true;
    if (isPlaying())
        recordFrom = playhead();
    else
    {
        recordFrom = stoppedAt;
        audioEngine.setPosition (tempo().ticksToSamples (stoppedAt, audioEngine.sampleRate()));
        audioEngine.play ((int) root().getProperty (ids::countIn, 0));
        transportPlaying = true;
    }
    juce::StringArray names;
    for (const auto& t : targets)
        names.add (doc::findById (root(), t.trackId).getProperty (ids::name).toString());
    setStatus ("Recording on " + names.joinIntoString (", ") + ". Press R or Space to stop.");
    listeners.call ([] (Listener& l) { l.transportMoved(); });
}

void Session::finishRecording()
{
    recording = false;
    const auto captured = audioEngine.recorder.stop();
    double latency = 0.0;
    if (auto* device = devices.getCurrentAudioDevice(); device != nullptr && deviceOpen)
        latency = (device->getInputLatencyInSamples() + device->getOutputLatencyInSamples()) / juce::jmax (1.0, device->getCurrentSampleRate());

    proj->beginGesture ("Record");
    const auto made = recording::addTakes (*proj, pool, captured, recording::settingsOf (root(), latency));
    if (! made.regions.isEmpty())
    {
        selectRegions (made.regions);
        if (made.takes.size() > made.regions.size())
            setLowerPane (LowerPane::Takes);
    }
    setStatus (made.message);
}

// ---- other song-wide actions ---------------------------------------------------------------------------

void Session::importFiles (const juce::Array<juce::File>& files)
{
    if (files.isEmpty())
        return;
    const auto bar = tempo().ticksPerBar();
    proj->beginGesture ("Import");
    const auto result = importing::importFiles (*proj, pool, files, gridLineAtOrBefore (stoppedAt, bar));
    if (! result.regions.isEmpty())
        selectRegions (result.regions);
    setStatus (result.message);
}

juce::Result Session::recover (const autosave::Entry& entry)
{
    juce::String error;
    auto project = autosave::recover (entry, error);
    if (project == nullptr)
        return juce::Result::fail ("Could not recover " + entry.title + ": " + error);
    adopt (std::move (project));
    dirty = true;   // it is not saved anywhere yet
    setStatus ("Recovered \"" + entry.title + "\" from " + entry.time.toString (true, true, false) + ". Save it to keep it.");
    return juce::Result::ok();
}

void Session::autoSaveNow()
{
    if (! changedSinceAutosave)
        return;
    if (autosave::write (*proj, autosaveKey).wasOk())
        changedSinceAutosave = false;
}

void Session::hearCopy (const juce::ValueTree& copy, Tick from)
{
    stop();
    hearing = true;
    audioEngine.update (copy, pool);
    audioEngine.setPosition (tempo().ticksToSamples (from, audioEngine.sampleRate()));
    audioEngine.play (0);
    transportPlaying = true;
    listeners.call ([] (Listener& l) { l.transportMoved(); });
}

void Session::stopHearing()
{
    if (! hearing)
        return;
    audioEngine.stop();
    transportPlaying = false;
    hearing = false;
    rebuildPlan();
    planStale = false;
    listeners.call ([] (Listener& l) { l.transportMoved(); });
}

// ---- the live grid ---------------------------------------------------------------------------------------

namespace
{
    // The cell node, its track, and its index among the track's cells.
    struct CellRef
    {
        juce::ValueTree cell, track;
        int index = -1;
    };

    CellRef findCell (const juce::ValueTree& root, const juce::String& cellId)
    {
        CellRef ref;
        ref.cell = doc::findById (root, cellId);
        if (! ref.cell.hasType (ids::CLIP) || ! ref.cell.getParent().hasType (ids::CELLS))
            return {};
        ref.track = doc::trackOf (ref.cell);
        int i = 0;
        for (const auto& c : ref.cell.getParent())
        {
            if (c == ref.cell)
                ref.index = i;
            i += c.hasType (ids::CLIP) ? 1 : 0;
        }
        return ref;
    }
} // namespace

std::int64_t Session::nextBarSample() const
{
    const auto t = tempo();
    const double sr = audioEngine.sampleRate();
    const auto bar = t.ticksToSamples (t.ticksPerBar(), sr);
    const auto pos = audioEngine.position();
    return ((pos + bar - 1) / bar) * bar;
}

void Session::toggleCell (const juce::String& cellId)
{
    const auto ref = findCell (root(), cellId);
    if (ref.index < 0)
        return;
    flushPlan();
    auto processor = audioEngine.processorOf (ref.track.getProperty (ids::id).toString());
    if (processor == nullptr)
        return;
    const auto state = cellState (cellId);
    if (state == CellState::Playing || state == CellState::Queued)
    {
        if (state == CellState::Queued)
            processor->clearCell();
        else
            processor->stopCell (nextBarSample());
        listeners.call ([] (Listener& l) { l.transportMoved(); });
        return;
    }
    if (! isPlaying())
    {
        // Start from the bar the playhead is in, with the loop right away.
        const Tick bar = tempo().ticksPerBar();
        setPlayhead (gridLineAtOrBefore (stoppedAt, bar));
        play();
        processor->launchCell (ref.index, tempo().ticksToSamples (stoppedAt, audioEngine.sampleRate()));
    }
    else
        processor->launchCell (ref.index, nextBarSample());
    setStatus ("\"" + ref.cell.getProperty (ids::name).toString() + "\" starts on the next bar; "
               + ref.track.getProperty (ids::name).toString() + "'s arrangement is silent while it plays.");
    listeners.call ([] (Listener& l) { l.transportMoved(); });
}

void Session::launchScene (int scene)
{
    flushPlan();
    if (! isPlaying())
    {
        setPlayhead (gridLineAtOrBefore (stoppedAt, tempo().ticksPerBar()));
        play();
    }
    const auto at = isPlaying() && audioEngine.isPlaying() ? nextBarSample() : tempo().ticksToSamples (stoppedAt, audioEngine.sampleRate());
    for (const auto& track : doc::container (root(), ids::TRACKS))
    {
        auto processor = audioEngine.processorOf (track.getProperty (ids::id).toString());
        if (processor == nullptr)
            continue;
        int index = 0, found = -1;
        for (const auto& c : track.getChildWithName (ids::CELLS))
        {
            if (! c.hasType (ids::CLIP))
                continue;
            if ((int) c.getProperty (ids::scene, 0) == scene && found < 0)
                found = index;
            ++index;
        }
        if (found >= 0)
            processor->launchCell (found, at);
        else if (processor->launchedCell() >= 0)
            processor->stopCell (at);
    }
    setStatus ("Scene " + juce::String (scene + 1) + " starts on the next bar.");
    listeners.call ([] (Listener& l) { l.transportMoved(); });
}

void Session::stopAllCells()
{
    for (const auto& track : doc::container (root(), ids::TRACKS))
        if (auto processor = audioEngine.processorOf (track.getProperty (ids::id).toString()))
            processor->clearCell();
}

Session::CellState Session::cellState (const juce::String& cellId) const
{
    const auto ref = findCell (proj->state(), cellId);
    if (ref.index < 0)
        return CellState::Off;
    auto processor = audioEngine.processorOf (ref.track.getProperty (ids::id).toString());
    if (processor == nullptr || processor->launchedCell() != ref.index)
        return CellState::Off;
    const auto pos = audioEngine.position();
    if (pos < processor->cellStartSample())
        return CellState::Queued;
    return processor->cellStopSample() >= 0 ? CellState::Stopping : CellState::Playing;
}

double Session::cellProgress (const juce::String& cellId) const
{
    const auto ref = findCell (proj->state(), cellId);
    auto processor = ref.index >= 0 ? audioEngine.processorOf (ref.track.getProperty (ids::id).toString()) : nullptr;
    if (processor == nullptr || processor->launchedCell() != ref.index)
        return 0.0;
    const auto len = std::max<std::int64_t> (1, tempo().ticksToSamples (doc::getTick (ref.cell, ids::length), audioEngine.sampleRate()));
    const auto since = audioEngine.position() - processor->cellStartSample();
    return since < 0 ? 0.0 : (double) (since % len) / (double) len;
}

juce::String Session::addToGrid (const juce::String& regionId)
{
    const auto region = doc::findById (root(), regionId);
    if (! region.hasType (ids::CLIP) || ! region.getParent().hasType (ids::CLIPS))
        return {};
    auto track = doc::trackOf (region);
    if (doc::kindOf (track) == TrackKind::Group)
        return {};
    proj->beginGesture ("Add to the live grid");
    auto cells = track.getOrCreateChildWithName (ids::CELLS, proj->um());
    int scene = 0;
    for (bool taken = true; taken && scene < 63; )
    {
        taken = false;
        for (const auto& c : cells)
            taken = taken || (int) c.getProperty (ids::scene, 0) == scene;
        if (taken)
            ++scene;
    }
    auto copy = edits::copyWithNewIds (*proj, region);
    copy.setProperty (ids::start, 0, nullptr);
    copy.setProperty (ids::scene, scene, nullptr);
    cells.appendChild (copy, proj->um());
    setStatus ("Put \"" + region.getProperty (ids::name).toString() + "\" in the live grid, scene " + juce::String (scene + 1) + ".");
    return copy.getProperty (ids::id).toString();
}

int Session::copySceneToSong (int scene)
{
    const Tick at = gridLineAtOrBefore (playhead(), tempo().ticksPerBar());
    proj->beginGesture ("Copy scene into the song");
    int copied = 0;
    for (auto track : doc::container (root(), ids::TRACKS))
        for (const auto& c : track.getChildWithName (ids::CELLS))
            if (c.hasType (ids::CLIP) && (int) c.getProperty (ids::scene, 0) == scene)
            {
                auto copy = edits::copyWithNewIds (*proj, c);
                copy.removeProperty (ids::scene, nullptr);
                copy.setProperty (ids::start, (juce::int64) at, nullptr);
                track.getOrCreateChildWithName (ids::CLIPS, proj->um()).appendChild (copy, proj->um());
                ++copied;
            }
    setStatus (copied > 0 ? "Copied scene " + juce::String (scene + 1) + " into the song at " + tempo().formatBarBeat (at) + "."
                          : "Scene " + juce::String (scene + 1) + " is empty.");
    return copied;
}

juce::String Session::deviceName() const
{
    if (auto* device = devices.getCurrentAudioDevice())
        return device->getName();
    return {};
}

void Session::reprepareForDevice()
{
    auto* device = devices.getCurrentAudioDevice();
    if (device == nullptr)
        return;
    const double rate = device->getCurrentSampleRate();
    if (rate != audioEngine.sampleRate() || ! deviceOpen)
    {
        devices.removeAudioCallback (&audioEngine);
        audioEngine.prepare (rate, juce::jmax (512, device->getCurrentBufferSizeSamples()));
        rebuildPlan();
        audioEngine.setPosition (tempo().ticksToSamples (stoppedAt, rate));
    }
    devices.removeAudioCallback (&audioEngine);
    devices.addAudioCallback (&audioEngine);
}

void Session::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // The audio device changed (another device, another sample rate).
    if (audioEngine.deviceSampleRate() != audioEngine.sampleRate())
    {
        const bool wasPlaying = isPlaying();
        stop();
        reprepareForDevice();
        if (wasPlaying)
            play();
    }
    listeners.call ([] (Listener& l) { l.statusChanged(); });
}

void Session::timerCallback()
{
    audioEngine.collectGarbage();

    if (++autosaveTicks >= autosave::intervalSeconds * 30)
    {
        autosaveTicks = 0;
        autoSaveNow();
    }

    const auto pos = audioEngine.position();
    if (pos != lastPublishedPosition)
    {
        lastPublishedPosition = pos;
        listeners.call ([] (Listener& l) { l.transportMoved(); });
    }
}

// ---- status and appearance ---------------------------------------------------------------------------

void Session::setStatus (const juce::String& message)
{
    statusText = message;
    listeners.call ([] (Listener& l) { l.statusChanged(); });
}

void Session::setTheme (ThemeName name)
{
    Theme::get().setName (name);
    savePrefs();
    listeners.call ([] (Listener& l) { l.appearanceChanged(); });
}

void Session::setTextScale (float scale)
{
    Theme::get().setTextScale (scale);
    savePrefs();
    listeners.call ([] (Listener& l) { l.appearanceChanged(); });
}

void Session::loadPrefs()
{
    const auto json = juce::JSON::parse (paths::uiPrefsFile());
    if (auto* obj = json.getDynamicObject())
    {
        Theme::get().setName (Theme::themeFromKey (obj->getProperty ("theme").toString()));
        const double scale = obj->getProperty ("textScale");
        if (scale > 0.0)
            Theme::get().setTextScale ((float) scale);
        if (auto* list = obj->getProperty ("workspaces").getArray())
            for (const auto& item : *list)
            {
                if (! item.isObject() || ownWorkspaces.size() >= 20)
                    continue;
                Workspace w;
                w.name = item.getProperty ("name", {}).toString().trim().substring (0, 30);
                if (w.name.isEmpty())
                    continue;
                w.inspector = item.getProperty ("inspector", false);
                w.inspectorRight = item.getProperty ("inspectorRight", false);
                w.library = item.getProperty ("library", false);
                w.lower = lowerPaneFromKey (item.getProperty ("lower", "none").toString());
                w.inspectorWidth = juce::jlimit (220, 420, (int) item.getProperty ("inspectorWidth", 268));
                w.lowerHeight = juce::jlimit (160, 2000, (int) item.getProperty ("lowerHeight", 330));
                ownWorkspaces.push_back (w);
            }
    }
}

void Session::savePrefs()
{
    if (! options.usePrefs)
        return;
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("theme", Theme::themeKey (Theme::get().name()));
    obj->setProperty ("textScale", Theme::get().textScale());
    juce::Array<juce::var> list;
    for (const auto& w : ownWorkspaces)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("name", w.name);
        item->setProperty ("inspector", w.inspector);
        item->setProperty ("inspectorRight", w.inspectorRight);
        item->setProperty ("library", w.library);
        item->setProperty ("lower", lowerPaneKey (w.lower));
        item->setProperty ("inspectorWidth", w.inspectorWidth);
        item->setProperty ("lowerHeight", w.lowerHeight);
        list.add (juce::var (item));
    }
    obj->setProperty ("workspaces", list);
    const auto file = paths::uiPrefsFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::JSON::toString (juce::var (obj)));
}
} // namespace take::ui
