#include "ui/MainComponent.h"
#include "core/Patch.h"
#include "core/RegionEdits.h"
#include "engine/OfflineRenderer.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace take::ui
{
namespace
{
    // Bounces on a background thread with real progress; the project is copied first.
    class BounceJob : public juce::ThreadWithProgressWindow
    {
    public:
        BounceJob (Session& s, juce::ValueTree projectCopy, AssetPool assetsCopy, RenderRequest r, juce::File f)
            : juce::ThreadWithProgressWindow ("Bouncing " + f.getFileName(), true, true),
              session (s), project (std::move (projectCopy)), assets (std::move (assetsCopy)), request (std::move (r)), file (f)
        {
        }

        void run() override
        {
            request.progress = [this] (double p)
            {
                setProgress (p);
                return ! threadShouldExit();
            };
            const auto rendered = renderProject (project, assets, request);
            if (rendered.cancelled)
            {
                result = juce::Result::fail ("The bounce was stopped. Nothing was written.");
                return;
            }
            setStatusMessage ("Writing " + file.getFileName());
            result = writeWav24 (rendered.audio, rendered.sampleRate, file);
        }

        void threadComplete (bool userPressedCancel) override
        {
            session.setStatus (userPressedCancel ? juce::String ("The bounce was stopped. Nothing was written.")
                               : result.wasOk() ? "Bounced to " + file.getFullPathName() + " (48 kHz, 24-bit)."
                                                : result.getErrorMessage());
            delete this;
        }

    private:
        Session& session;
        juce::ValueTree project;
        AssetPool assets;
        RenderRequest request;
        juce::File file;
        juce::Result result { juce::Result::ok() };
    };
} // namespace

MainComponent::MainComponent (Session& s)
    : session (s), top (s), arrange (s), status (s), commandPalette (s)
{
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    setLookAndFeel (&lookAndFeel);
    session.addListener (this);
    registerCommands();

    addAndMakeVisible (top);
    addAndMakeVisible (arrange);
    addAndMakeVisible (status);
    addAndMakeVisible (corners);
    addChildComponent (commandPalette);

    setWantsKeyboardFocus (true);
    setSize (1280, 800);
}

MainComponent::~MainComponent()
{
    session.removeListener (this);
    if (devicesWindow != nullptr)
        delete devicesWindow.getComponent();
    setLookAndFeel (nullptr);
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

juce::Component* MainComponent::paneNamed (const juce::String& name)
{
    if (name == "arrangement")
        return &arrange;
    return nullptr;
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Theme::get().c().canvas);
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    top.setBounds (r.removeFromTop (Theme::topBarHeight));
    status.setBounds (r.removeFromBottom (Theme::statusHeight).reduced (Theme::gap, 0));
    auto panes = r.reduced (Theme::gap).withTrimmedBottom (-Theme::gap / 2);
    arrange.setBounds (panes);
    corners.setBounds (getLocalBounds());
    corners.setPaneBounds ({ arrange.getBounds() });

    const int paletteWidth = juce::jmin (600, getWidth() - 80);
    commandPalette.setBounds ((getWidth() - paletteWidth) / 2, Theme::topBarHeight + 30, paletteWidth, commandPalette.idealHeight());
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (commandPalette.isOpen())
        return false;
    return session.commands().keyPressed (key);
}

void MainComponent::appearanceChanged()
{
    lookAndFeel.refreshColours();
    resized();
    repaint();
}

void MainComponent::documentReplaced()
{
    commandPalette.close();
}

// ---- dialogs --------------------------------------------------------------------------------------------

void MainComponent::confirmDiscard (std::function<void()> then)
{
    if (! session.isDirty())
    {
        then();
        return;
    }

    auto* box = new juce::AlertWindow ("Save changes to " + session.title() + "?",
                                       "Your edits since the last save will be lost if you don't save them.",
                                       juce::MessageBoxIconType::NoIcon, this);
    box->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    box->addButton ("Don't save", 2);
    box->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    box->enterModalState (true, juce::ModalCallbackFunction::create ([this, then] (int choice)
    {
        if (choice == 2)
            then();
        else if (choice == 1)
        {
            if (session.hasFile())
            {
                const auto saved = session.save();
                if (saved.wasOk())
                    then();
                else
                    session.setStatus (saved.getErrorMessage());
            }
            else
                chooseSaveAs (then);
        }
    }), true);
}

void MainComponent::chooseOpen()
{
    confirmDiscard ([this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Open a song", juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.take");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            const auto file = fc.getResult();
            if (file == juce::File())
                return;
            const auto result = session.open (file);
            if (result.failed())
                session.setStatus (result.getErrorMessage());
        });
    });
}

void MainComponent::chooseSaveAs (std::function<void()> after)
{
    const auto start = session.hasFile() ? session.project().file()
                                         : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (session.title() + ".take");
    chooser = std::make_unique<juce::FileChooser> ("Save the song as", start, "*.take");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, after] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == juce::File())
            return;
        file = file.withFileExtension ("take");
        const auto result = session.saveAs (file);
        if (result.failed())
            session.setStatus (result.getErrorMessage());
        else if (after)
            after();
    });
}

void MainComponent::chooseBounce (bool cycleOnly)
{
    if (! cycleOnly && projectEndTick (session.root()) == 0)
    {
        session.setStatus ("There is nothing to bounce yet.");
        return;
    }
    const auto name = session.title() + (cycleOnly ? " (cycle)" : "") + ".wav";
    chooser = std::make_unique<juce::FileChooser> (cycleOnly ? "Bounce the cycle to a WAV file" : "Bounce the song to a WAV file",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (name), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, cycleOnly] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == juce::File())
            return;
        file = file.withFileExtension ("wav");
        RenderRequest request;
        if (cycleOnly)
        {
            request.start = doc::getTick (session.root(), ids::loopStart);
            request.end = doc::getTick (session.root(), ids::loopEnd);
        }
        (new BounceJob (session, session.root().createCopy(), session.assets(), request, file))->launchThread();
    });
}

void MainComponent::showDevices()
{
    if (devicesWindow != nullptr)
    {
        devicesWindow->toFront (true);
        return;
    }
    auto* selector = new juce::AudioDeviceSelectorComponent (session.deviceManager(), 0, 0, 2, 2, false, false, true, false);
    selector->setSize (520, 380);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (selector);
    options.dialogTitle = "Audio devices";
    options.dialogBackgroundColour = Theme::get().c().panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.componentToCentreAround = this;
    devicesWindow = options.launchAsync();
}

void MainComponent::showAbout()
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withTitle ("TAKE " TAKE_VERSION_STRING)
                                      .withMessage ("A desktop music studio.\n\n"
                                                    "TAKE is free software under the GNU AGPLv3, and is built with JUCE (AGPLv3). "
                                                    "Its source code comes with it.\n"
                                                    "Fonts: IBM Plex Sans and IBM Plex Mono, under the SIL Open Font License 1.1.")
                                      .withButton ("OK")
                                      .withAssociatedComponent (this),
                                  nullptr);
}

// ---- tracks ---------------------------------------------------------------------------------------------

juce::ValueTree MainComponent::addTrackOfKind (TrackKind kind)
{
    auto& project = session.project();
    project.beginGesture ("Add track");

    auto countOf = [&] (TrackKind k)
    {
        int n = 0;
        for (const auto& t : doc::container (session.root(), ids::TRACKS))
            n += doc::kindOf (t) == k ? 1 : 0;
        return n;
    };
    auto addPatch = [&] (const juce::String& factory)
    {
        const auto id = project.newId ('p');
        doc::container (session.root(), ids::PATCHES).appendChild (patchToTree (*findFactorySound (factory), id), project.um());
        return id;
    };

    juce::ValueTree track;
    switch (kind)
    {
        case TrackKind::Midi:
            track = doc::addTrack (project, TrackKind::Midi, Family::Keys, "Instrument " + juce::String (countOf (kind) + 1));
            track.setProperty (ids::patch, addPatch ("Felt Keys"), project.um());
            break;
        case TrackKind::Drums:
        {
            track = doc::addTrack (project, TrackKind::Drums, Family::DrumMachine, "Drum machine " + juce::String (countOf (kind) + 1));
            auto rows = track.getOrCreateChildWithName (ids::ROWS, project.um());
            const std::tuple<const char*, int, const char*> pads[] = { { "Kick", 36, "Round Kick" }, { "Rim", 37, "Wood Rim" }, { "Hat", 42, "Tight Hat" } };
            for (const auto& [name, pitch, sound] : pads)
            {
                juce::ValueTree row (ids::ROW);
                row.setProperty (ids::name, name, nullptr);
                row.setProperty (ids::patch, addPatch (sound), nullptr);
                row.setProperty (ids::pitch, pitch, nullptr);
                rows.appendChild (row, project.um());
            }
            break;
        }
        case TrackKind::Audio:
            track = doc::addTrack (project, TrackKind::Audio, Family::Vocals, "Audio " + juce::String (countOf (kind) + 1));
            break;
        case TrackKind::Group:
            track = doc::addTrack (project, TrackKind::Group, Family::Group, "Group " + juce::String (countOf (kind) + 1));
            break;
    }
    session.selectTrack (track.getProperty (ids::id).toString());
    return track;
}

// ---- commands -------------------------------------------------------------------------------------------

void MainComponent::regionCommand (const juce::String& undoName, bool repeatable,
                                   const std::function<int (Project&, const juce::StringArray&)>& fn, const juce::String& commandId)
{
    auto& project = session.project();
    if (repeatable)
        project.beginControlEdit (commandId, undoName);
    else
        project.beginGesture (undoName);
    const int changed = fn (project, selection());
    if (changed == 0)
        session.setStatus ("Nothing changed: the selected regions are locked or don't take this edit.");
}

void MainComponent::registerCommands()
{
    auto& reg = session.commands();
    auto& s = session;
    auto selected = [this] { return hasSelection(); };
    auto trackSelected = [this] { return doc::findById (session.root(), session.selectedTrack()).isValid(); };

    auto add = [&reg] (const juce::String& id, const juce::String& name, const juce::String& menu,
                       juce::Array<juce::KeyPress> keys, std::function<void()> run, std::function<bool()> enabled = {},
                       std::function<bool()> ticked = {}, bool opensWindow = false, bool repeatable = false)
    {
        // Ids are written "menu.group.name" here; the command's id is "menu.name" and its group "group".
        juce::StringArray parts;
        parts.addTokens (id, ".", {});
        Command c;
        c.id = parts.size() == 3 ? parts[0] + "." + parts[2] : id;
        c.group = parts.size() == 3 ? parts[1] : parts[0];
        c.name = name;
        c.menu = menu;
        c.keys = std::move (keys);
        c.run = std::move (run);
        c.enabled = std::move (enabled);
        c.ticked = std::move (ticked);
        c.opensWindow = opensWindow;
        c.repeatable = repeatable;
        reg.add (std::move (c));
    };

    // ---- File
    add ("file.doc.new", "New song", "File", { key ('N', ctrl()) }, [this] { confirmDiscard ([this] { session.newProject(); }); }, {}, {}, true);
    add ("file.doc.open", "Open...", "File", { key ('O', ctrl()) }, [this] { chooseOpen(); }, {}, {}, true);
    add ("file.demo", "Open the demo song", "File", {}, [this]
    {
        confirmDiscard ([this]
        {
            const auto result = session.openDemo (Session::defaultDemoFolder());
            if (result.failed())
                session.setStatus (result.getErrorMessage());
        });
    }, {}, {}, true);
    add ("file.save.save", "Save", "File", { key ('S', ctrl()) }, [this]
    {
        if (! session.hasFile())
            chooseSaveAs ({});
        else if (const auto r = session.save(); r.failed())
            session.setStatus (r.getErrorMessage());
    }, {}, {}, true);
    add ("file.save.saveAs", "Save as...", "File", { key ('S', ctrlShift()) }, [this] { chooseSaveAs ({}); }, {}, {}, true);
    add ("file.bounce.song", "Bounce to WAV...", "File", { key ('B', ctrl()) }, [this] { chooseBounce (false); }, {}, {}, true);
    add ("file.bounce.cycle", "Bounce the cycle to WAV...", "File", { key ('B', ctrlShift()) }, [this] { chooseBounce (true); },
         [&s] { return doc::getTick (s.root(), ids::loopEnd) > doc::getTick (s.root(), ids::loopStart); }, {}, true);
    add ("file.app.devices", "Audio devices...", "File", { key (',', ctrl()) }, [this] { showDevices(); },
         [&s] { return s.hasAudioDevice(); }, {}, true);
    add ("file.app.quit", "Quit", "File", { key ('Q', ctrl()) },
         [] { if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit(); }, {}, {}, true);

    // ---- Edit
    add ("edit.undo", "Undo", "Edit", { key ('Z', ctrl()) }, [&s]
    {
        s.project().undo().undo();
        s.setStatus ("Undid " + s.project().undo().getRedoDescription().toLowerCase() + ".");
    }, [&s] { return s.project().undo().canUndo(); });
    add ("edit.redo", "Redo", "Edit", { key ('Z', ctrlShift()), key ('Y', ctrl()) }, [&s]
    {
        s.project().undo().redo();
        s.setStatus ("Redid " + s.project().undo().getUndoDescription().toLowerCase() + ".");
    }, [&s] { return s.project().undo().canRedo(); });
    add ("edit.region.delete", "Delete", "Edit", { key (juce::KeyPress::deleteKey), key (juce::KeyPress::backspaceKey) }, [this]
    {
        regionCommand ("Delete", false, [] (Project& p, const juce::StringArray& ids) { return edits::deleteRegions (p, ids); }, "edit.delete");
        session.clearSelection();
    }, selected);
    add ("edit.region.duplicate", "Duplicate", "Edit", { key ('D', ctrl()) }, [this]
    {
        session.project().beginGesture ("Duplicate");
        const auto made = edits::duplicateRegions (session.project(), selection());
        if (! made.isEmpty())
            session.selectRegions (made);
    }, selected);
    add ("edit.region.split", "Split at the playhead", "Edit", { key ('T', ctrl()) }, [this]
    {
        session.project().beginGesture ("Split");
        const auto made = edits::splitRegions (session.project(), selection(), session.playhead());
        if (made.isEmpty())
            session.setStatus ("The playhead is not inside a selected region.");
    }, selected);
    add ("edit.select.all", "Select all", "Edit", { key ('A', ctrl()) }, [this]
    {
        juce::StringArray all;
        doc::forEach (session.root(), ids::CLIP, [&all] (const juce::ValueTree& c)
        {
            if (c.getParent().hasType (ids::CLIPS))
                all.add (c.getProperty (ids::id).toString());
        });
        session.selectRegions (all);
    });
    add ("edit.select.section", "Select the section", "Edit", { key ('A', ctrlShift()) }, [this]
    {
        const Tick t = session.playhead();
        for (const auto& section : doc::container (session.root(), ids::SECTIONS))
        {
            const Tick a = doc::getTick (section, ids::start), b = doc::getTick (section, ids::end);
            if (t < a || t >= b)
                continue;
            juce::StringArray inside;
            doc::forEach (session.root(), ids::CLIP, [&] (const juce::ValueTree& c)
            {
                if (c.getParent().hasType (ids::CLIPS) && doc::getTick (c, ids::start) < b && doc::getTick (c, ids::start) + doc::getTick (c, ids::length) > a)
                    inside.add (c.getProperty (ids::id).toString());
            });
            session.selectRegions (inside);
            session.setStatus ("Selected the " + section.getProperty (ids::name).toString() + ".");
        }
    }, [&s] { return doc::container (s.root(), ids::SECTIONS).getNumChildren() > 0; });
    add ("edit.select.deselect", "Deselect", "Edit", { key (juce::KeyPress::escapeKey) }, [&s] { s.clearSelection(); }, selected);
    add ("edit.tool.toolPointer", "Pointer tool", "Edit", { key ('1', ctrl()) }, [&s] { s.setTool (Tool::Pointer); }, {},
         [&s] { return s.tool() == Tool::Pointer; });
    add ("edit.tool.toolSplit", "Split tool", "Edit", { key ('2', ctrl()) }, [&s] { s.setTool (Tool::Split); }, {},
         [&s] { return s.tool() == Tool::Split; });
    add ("edit.tool.toolPencil", "Pencil tool", "Edit", { key ('3', ctrl()) }, [&s] { s.setTool (Tool::Pencil); }, {},
         [&s] { return s.tool() == Tool::Pencil; });
    add ("edit.tool.snap", "Snap to grid", "Edit", { key ('G', ctrl()) }, [&s] { s.setSnap (! s.snapOn()); }, {},
         [&s] { return s.snapOn(); });
    add ("edit.find.search", "Search...", "Edit", { key ('K', ctrl()) }, [this] { commandPalette.open(); });

    // ---- Region
    auto regionAdd = [&] (const juce::String& id, const juce::String& name, juce::Array<juce::KeyPress> keys, const juce::String& undoName,
                          std::function<int (Project&, const juce::StringArray&)> fn, bool repeatable)
    {
        add (id, name, "Region", std::move (keys), [this, undoName, fn, repeatable, id] { regionCommand (undoName, repeatable, fn, id); },
             selected, {}, false, repeatable);
    };
    auto grid = [this] { return session.grid(); };

    regionAdd ("region.move.nudgeLeft", "Nudge left", { key (juce::KeyPress::leftKey) }, "Nudge",
               [grid] (Project& p, const juce::StringArray& ids) { return edits::moveRegions (p, ids, -grid()); }, true);
    regionAdd ("region.move.nudgeRight", "Nudge right", { key (juce::KeyPress::rightKey) }, "Nudge",
               [grid] (Project& p, const juce::StringArray& ids) { return edits::moveRegions (p, ids, grid()); }, true);
    regionAdd ("region.move.nudgeLeftFine", "Nudge left by 10 ticks", { key (juce::KeyPress::leftKey, alt()) }, "Nudge",
               [] (Project& p, const juce::StringArray& ids) { return edits::moveRegions (p, ids, -10); }, true);
    regionAdd ("region.move.nudgeRightFine", "Nudge right by 10 ticks", { key (juce::KeyPress::rightKey, alt()) }, "Nudge",
               [] (Project& p, const juce::StringArray& ids) { return edits::moveRegions (p, ids, 10); }, true);
    regionAdd ("region.trim.endShorter", "Trim the end earlier", { key (juce::KeyPress::leftKey, shift()) }, "Trim",
               [grid] (Project& p, const juce::StringArray& ids) { return edits::trimEnd (p, ids, -grid()); }, true);
    regionAdd ("region.trim.endLonger", "Trim the end later", { key (juce::KeyPress::rightKey, shift()) }, "Trim",
               [grid] (Project& p, const juce::StringArray& ids) { return edits::trimEnd (p, ids, grid()); }, true);
    regionAdd ("region.trim.startEarlier", "Trim the start earlier", { key (juce::KeyPress::leftKey, ctrlShift()) }, "Trim",
               [grid] (Project& p, const juce::StringArray& ids) { return edits::trimStart (p, ids, -grid()); }, true);
    regionAdd ("region.trim.startLater", "Trim the start later", { key (juce::KeyPress::rightKey, ctrlShift()) }, "Trim",
               [grid] (Project& p, const juce::StringArray& ids) { return edits::trimStart (p, ids, grid()); }, true);
    regionAdd ("region.fade.inShorter", "Shorter fade-in", { key ('[', ctrl()) }, "Fade-in",
               [] (Project& p, const juce::StringArray& ids) { return edits::adjustFade (p, ids, true, -0.01); }, true);
    regionAdd ("region.fade.inLonger", "Longer fade-in", { key (']', ctrl()) }, "Fade-in",
               [] (Project& p, const juce::StringArray& ids) { return edits::adjustFade (p, ids, true, 0.01); }, true);
    regionAdd ("region.fade.outShorter", "Shorter fade-out", { key ('[', ctrlShift()) }, "Fade-out",
               [] (Project& p, const juce::StringArray& ids) { return edits::adjustFade (p, ids, false, -0.01); }, true);
    regionAdd ("region.fade.outLonger", "Longer fade-out", { key (']', ctrlShift()) }, "Fade-out",
               [] (Project& p, const juce::StringArray& ids) { return edits::adjustFade (p, ids, false, 0.01); }, true);
    regionAdd ("region.level.gainUp", "Gain up 1 dB", { key (juce::KeyPress::upKey, ctrl()) }, "Gain",
               [] (Project& p, const juce::StringArray& ids) { return edits::adjustGain (p, ids, 1.0); }, true);
    regionAdd ("region.level.gainDown", "Gain down 1 dB", { key (juce::KeyPress::downKey, ctrl()) }, "Gain",
               [] (Project& p, const juce::StringArray& ids) { return edits::adjustGain (p, ids, -1.0); }, true);
    regionAdd ("region.pitch.transposeUp", "Transpose up a semitone", { key (juce::KeyPress::upKey, shift()) }, "Transpose",
               [] (Project& p, const juce::StringArray& ids) { return edits::transpose (p, ids, 1); }, true);
    regionAdd ("region.pitch.transposeDown", "Transpose down a semitone", { key (juce::KeyPress::downKey, shift()) }, "Transpose",
               [] (Project& p, const juce::StringArray& ids) { return edits::transpose (p, ids, -1); }, true);
    regionAdd ("region.pitch.quantize", "Quantize to 1/16", { key ('Q') }, "Quantize",
               [] (Project& p, const juce::StringArray& ids) { return edits::quantize (p, ids, kTicksPerSixteenth, 1.0); }, false);

    auto& arrangeRef = arrange;
    add ("region.name.rename", "Rename...", "Region", { key (juce::KeyPress::F2Key) },
         [this, &arrangeRef] { arrangeRef.startRename (session.selectedRegions()[0]); }, selected);
    add ("region.state.mute", "Mute region", "Region", { key ('M', shift()) }, [this]
    {
        const auto regions = edits::findRegions (session.root(), selection());
        const bool anyOn = std::any_of (regions.begin(), regions.end(), [] (const juce::ValueTree& r) { return ! (bool) r.getProperty (ids::mute, false); });
        regionCommand ("Mute region", false, [anyOn] (Project& p, const juce::StringArray& ids) { return edits::setRegionProperty (p, ids, ids::mute, anyOn); }, "region.mute");
    }, selected, [this]
    {
        const auto regions = edits::findRegions (session.root(), selection());
        return ! regions.isEmpty() && std::all_of (regions.begin(), regions.end(), [] (const juce::ValueTree& r) { return (bool) r.getProperty (ids::mute, false); });
    });
    add ("region.state.lock", "Lock region", "Region", { key ('L') }, [this]
    {
        const auto regions = edits::findRegions (session.root(), selection());
        const bool anyOff = std::any_of (regions.begin(), regions.end(), [] (const juce::ValueTree& r) { return ! (bool) r.getProperty (ids::locked, false); });
        session.project().beginGesture (anyOff ? "Lock region" : "Unlock region");
        edits::setRegionProperty (session.project(), selection(), ids::locked, anyOff);
    }, selected, [this]
    {
        const auto regions = edits::findRegions (session.root(), selection());
        return ! regions.isEmpty() && std::all_of (regions.begin(), regions.end(), [] (const juce::ValueTree& r) { return (bool) r.getProperty (ids::locked, false); });
    });
    add ("region.copy.repeat", "Repeat once", "Region", {}, [this]
    {
        session.project().beginGesture ("Repeat");
        juce::StringArray made;
        for (const auto& id : selection())
            made.addArray (edits::repeatRegion (session.project(), id, 1));
        session.selectRegions (made);
    }, selected);
    add ("region.copy.menu", "Region menu", "Region", { key (juce::KeyPress::F10Key, shift()) }, [this, &arrangeRef]
    {
        const auto bounds = arrangeRef.regionBounds (session.selectedRegions()[0]);
        arrangeRef.regionMenu().showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (arrangeRef.localAreaToGlobal (bounds)));
    }, selected, {}, true);

    // ---- Track
    add ("track.state.mute", "Mute track", "Track", { key ('M') }, [this]
    {
        auto t = doc::findById (session.root(), session.selectedTrack());
        session.project().beginGesture ("Mute");
        t.setProperty (ids::mute, ! (bool) t.getProperty (ids::mute, false), session.project().um());
    }, trackSelected, [this] { return (bool) doc::findById (session.root(), session.selectedTrack()).getProperty (ids::mute, false); });
    add ("track.state.solo", "Solo track", "Track", { key ('S') }, [this]
    {
        auto t = doc::findById (session.root(), session.selectedTrack());
        session.project().beginGesture ("Solo");
        t.setProperty (ids::solo, ! (bool) t.getProperty (ids::solo, false), session.project().um());
    }, trackSelected, [this] { return (bool) doc::findById (session.root(), session.selectedTrack()).getProperty (ids::solo, false); });
    add ("track.add.newInstrument", "New instrument track", "Track", { key ('M', ctrlAlt()) }, [this] { addTrackOfKind (TrackKind::Midi); });
    add ("track.add.newDrums", "New drum machine track", "Track", {}, [this] { addTrackOfKind (TrackKind::Drums); });
    add ("track.add.newAudio", "New audio track", "Track", { key ('A', ctrlAlt()) }, [this] { addTrackOfKind (TrackKind::Audio); });
    add ("track.size.taller", "Taller track", "Track", { key (juce::KeyPress::upKey, ctrlAlt()) }, [this]
    {
        auto t = doc::findById (session.root(), session.selectedTrack());
        session.project().beginControlEdit ("track.height", "Track height");
        t.setProperty (ids::height, juce::jlimit (40, 240, (int) t.getProperty (ids::height, 72) + 12), session.project().um());
    }, trackSelected, {}, false, true);
    add ("track.size.shorter", "Shorter track", "Track", { key (juce::KeyPress::downKey, ctrlAlt()) }, [this]
    {
        auto t = doc::findById (session.root(), session.selectedTrack());
        session.project().beginControlEdit ("track.height", "Track height");
        t.setProperty (ids::height, juce::jlimit (40, 240, (int) t.getProperty (ids::height, 72) - 12), session.project().um());
    }, trackSelected, {}, false, true);
    auto stepTrack = [this] (int step)
    {
        const auto& rows = arrange.rows();
        if (rows.empty())
            return;
        int index = -1;
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].track.getProperty (ids::id).toString() == session.selectedTrack())
                index = (int) i;
        index = juce::jlimit (0, (int) rows.size() - 1, index < 0 ? 0 : index + step);
        session.selectTrack (rows[(size_t) index].track.getProperty (ids::id).toString());
    };
    add ("track.select.previous", "Select the track above", "Track", { key (juce::KeyPress::upKey) }, [stepTrack] { stepTrack (-1); });
    add ("track.select.next", "Select the track below", "Track", { key (juce::KeyPress::downKey) }, [stepTrack] { stepTrack (1); });
    add ("track.remove.delete", "Delete track", "Track", {}, [this]
    {
        auto t = doc::findById (session.root(), session.selectedTrack());
        session.project().beginGesture ("Delete track");
        t.getParent().removeChild (t, session.project().um());
        session.selectTrack ({});
    }, trackSelected);

    // ---- Transport
    add ("transport.play", "Play or stop", "Transport", { key (juce::KeyPress::spaceKey) }, [&s] { s.togglePlay(); });
    add ("transport.return", "Return to start", "Transport", { key (juce::KeyPress::homeKey) }, [&s] { s.returnToStart(); });
    add ("transport.cycle", "Cycle", "Transport", { key ('C') }, [&s] { s.toggleCycle(); }, {},
         [&s] { return (bool) s.root().getProperty (ids::loopOn, false); });
    add ("transport.cycleSelection", "Cycle the selection", "Transport", { key ('C', ctrlShift()) }, [this]
    {
        Tick a = std::numeric_limits<Tick>::max(), b = 0;
        for (const auto& r : edits::findRegions (session.root(), selection()))
        {
            a = std::min (a, doc::getTick (r, ids::start));
            b = std::max (b, doc::getTick (r, ids::start) + doc::getTick (r, ids::length));
        }
        session.project().beginGesture ("Cycle");
        session.setCycle (a, b);
    }, selected);
    add ("transport.metronome", "Metronome", "Transport", { key ('K') }, [&s] { s.setMetronome (! s.metronomeOn()); }, {},
         [&s] { return s.metronomeOn(); });

    // ---- View
    add ("view.zoom.fit", "Zoom to fit", "View", { key ('Z') }, [this] { arrange.zoomToFit(); });
    add ("view.zoom.zoomIn", "Zoom in", "View", { key ('=', ctrl()), key ('+', ctrl()) },
         [this] { arrange.zoomBy (1.5, arrange.xForTick (session.playhead())); });
    add ("view.zoom.zoomOut", "Zoom out", "View", { key ('-', ctrl()) },
         [this] { arrange.zoomBy (1.0 / 1.5, arrange.xForTick (session.playhead())); });
    add ("view.theme.graphite", "Graphite theme", "View", {}, [&s] { s.setTheme (ThemeName::Graphite); }, {},
         [] { return Theme::get().name() == ThemeName::Graphite; });
    add ("view.theme.ivory", "Ivory theme", "View", {}, [&s] { s.setTheme (ThemeName::Ivory); }, {},
         [] { return Theme::get().name() == ThemeName::Ivory; });
    add ("view.text.smaller", "Smaller text", "View", {}, [&s] { s.setTextScale (Theme::get().textScale() - 0.1f); },
         [] { return Theme::get().textScale() > 0.85f; });
    add ("view.text.normal", "Normal text size", "View", {}, [&s] { s.setTextScale (1.0f); }, {},
         [] { return std::abs (Theme::get().textScale() - 1.0f) < 0.01f; });
    add ("view.text.larger", "Larger text", "View", {}, [&s] { s.setTextScale (Theme::get().textScale() + 0.1f); },
         [] { return Theme::get().textScale() < 1.35f; });

    // ---- Help
    add ("help.keys.shortcuts", "Keyboard shortcuts", "Help", {}, [this] { commandPalette.open(); });
    add ("help.about.about", "About TAKE", "Help", {}, [this] { showAbout(); }, {}, {}, true);

    reg.onCommandRun = [this] (const juce::String&) { top.repaint(); };
}
} // namespace take::ui
