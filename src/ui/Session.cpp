#include "ui/Session.h"
#include "core/Paths.h"
#include "core/ProjectIO.h"
#include "engine/DemoSong.h"
#include "engine/OfflineRenderer.h"

namespace take::ui
{
Session::Session (Options o)
    : options (o), proj (std::make_unique<Project>())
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
    transportPlaying = false;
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
    triggerAsyncUpdate();
}

void Session::handleAsyncUpdate()
{
    // Structural changes (adding a track, for instance) also need a plan.
    if (planStale)
        rebuildPlan();
    else
        audioEngine.syncSettings (proj->state());
    planStale = false;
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
        case LowerPane::None: break;
    }
    return {};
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
    flushPlan();
    audioEngine.setPosition (tempo().ticksToSamples (stoppedAt, audioEngine.sampleRate()));
    audioEngine.play (0);
    transportPlaying = true;
    listeners.call ([] (Listener& l) { l.transportMoved(); });
}

void Session::stop()
{
    if (isPlaying())
        stoppedAt = playhead();
    audioEngine.stop();
    transportPlaying = false;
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
    }
}

void Session::savePrefs()
{
    if (! options.usePrefs)
        return;
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("theme", Theme::themeKey (Theme::get().name()));
    obj->setProperty ("textScale", Theme::get().textScale());
    const auto file = paths::uiPrefsFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::JSON::toString (juce::var (obj)));
}
} // namespace take::ui
