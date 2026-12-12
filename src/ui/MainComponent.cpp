#include "ui/MainComponent.h"
#include "core/Patch.h"
#include "core/NoteEdits.h"
#include "core/PatternEdits.h"
#include "core/RegionEdits.h"
#include "core/History.h"
#include "engine/Deliverables.h"
#include "engine/Import.h"
#include "engine/RegionProcessing.h"
#include "engine/Workflows.h"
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
    : session (s), top (s), inspector (s), arrange (s), lower (s), library (s),
      sideGap (true, [this] { dragStartWidth = session.inspectorWidth(); },
               [this] (int d) { session.setPaneSizes (dragStartWidth + (session.inspectorOnRight() ? -d : d), session.lowerHeight()); }),
      lowerGap (false, [this] { dragStartHeight = session.lowerHeight(); },
                [this] (int d) { session.setPaneSizes (session.inspectorWidth(), dragStartHeight - d); }),
      status (s), commandPalette (s)
{
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    setLookAndFeel (&lookAndFeel);
    session.addListener (this);
    registerCommands();
    registerRegionCommands();
    arrange.regionMenuProvider = [this] { return regionMenu(); };
    arrange.onCommentClicked = [this] (const juce::String& id) { editComment (id); };

    addAndMakeVisible (top);
    addChildComponent (inspector);
    addAndMakeVisible (arrange);
    addChildComponent (lower);
    addChildComponent (library);
    addChildComponent (sideGap);
    addChildComponent (lowerGap);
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
    if (name == "inspector")
        return &inspector;
    if (name == "lower")
        return &lower;
    if (name == "library")
        return &library;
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
    juce::Array<juce::Rectangle<int>> paneBounds;

    // Inspector at the side, then the lower pane under the arrangement. The gaps between them resize.
    const bool showInspector = session.inspectorShown();
    inspector.setVisible (showInspector);
    sideGap.setVisible (showInspector);
    if (showInspector)
    {
        const int w = juce::jlimit (220, juce::jmax (220, panes.getWidth() / 2), session.inspectorWidth());
        const auto area = session.inspectorOnRight() ? panes.removeFromRight (w) : panes.removeFromLeft (w);
        const auto gap = session.inspectorOnRight() ? panes.removeFromRight (Theme::gap) : panes.removeFromLeft (Theme::gap);
        inspector.setBounds (area);
        sideGap.setBounds (gap);
        paneBounds.add (area);
    }

    // The Library sits on the other side from the Inspector.
    library.setVisible (session.libraryShown());
    if (session.libraryShown())
    {
        const int w = juce::jlimit (200, juce::jmax (200, panes.getWidth() / 3), 240);
        const bool right = ! session.inspectorOnRight();
        const auto area = right ? panes.removeFromRight (w) : panes.removeFromLeft (w);
        right ? panes.removeFromRight (Theme::gap) : panes.removeFromLeft (Theme::gap);
        library.setBounds (area);
        paneBounds.add (area);
    }

    const bool showLower = session.lowerPane() != LowerPane::None;
    lower.setVisible (showLower);
    lowerGap.setVisible (showLower);
    if (showLower)
    {
        const int h = juce::jlimit (160, juce::jmax (160, panes.getHeight() - 180), session.lowerHeight());
        const auto area = panes.removeFromBottom (h);
        lowerGap.setBounds (panes.removeFromBottom (Theme::gap));
        lower.setBounds (area);
        paneBounds.add (area);
    }

    arrange.setBounds (panes);
    paneBounds.add (panes);
    corners.setBounds (getLocalBounds());
    corners.setPaneBounds (paneBounds);

    const int paletteWidth = juce::jmin (600, getWidth() - 80);
    commandPalette.setBounds ((getWidth() - paletteWidth) / 2, Theme::topBarHeight + 30, paletteWidth, commandPalette.idealHeight());
    if (openSheet != nullptr)
        openSheet->setBounds (getLocalBounds());
}

void MainComponent::showSheet (std::unique_ptr<Sheet> sheet)
{
    closeSheet();
    commandPalette.close();
    openSheet = std::move (sheet);
    openSheet->onClose = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->closeSheet(); }); };
    addAndMakeVisible (*openSheet);
    openSheet->setBounds (getLocalBounds());
    openSheet->grabKeyboardFocus();
}

void MainComponent::showPopup (std::unique_ptr<FloatingPanel> panel)
{
    closePopup();
    openPopup = std::move (panel);
    openPopup->onClose = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->closePopup(); }); };
    popupShadow.setOwner (openPopup.get());
    addAndMakeVisible (*openPopup);
    // Top right, under the top bar; it can be dragged anywhere.
    openPopup->setTopRightPosition (getWidth() - 24, Theme::topBarHeight + 16);
}

void MainComponent::closePopup()
{
    if (openPopup == nullptr)
        return;
    popupShadow.setOwner (nullptr);
    removeChildComponent (openPopup.get());
    openPopup.reset();
}

void MainComponent::closeSheet()
{
    if (openSheet == nullptr)
        return;
    removeChildComponent (openSheet.get());
    openSheet.reset();
    grabKeyboardFocus();
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (commandPalette.isOpen() || openSheet != nullptr)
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
    closeSheet();
    closePopup();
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
            // Exactly the cycle, without the tail, so it loops cleanly.
            request.start = doc::getTick (session.root(), ids::loopStart);
            request.end = doc::getTick (session.root(), ids::loopEnd);
            request.maxTailSeconds = 0.0;
        }
        (new BounceJob (session, session.root().createCopy(), session.assets(), request, file))->launchThread();
    });
}

void MainComponent::chooseImport()
{
    chooser = std::make_unique<juce::FileChooser> ("Import audio or MIDI files", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   importing::wildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc) { session.importFiles (fc.getResults()); });
}

void MainComponent::chooseMidiExport()
{
    chooser = std::make_unique<juce::FileChooser> ("Export the notes as a MIDI file",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (session.title() + ".mid"), "*.mid");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == juce::File())
            return;
        file = file.withFileExtension ("mid");
        const auto result = deliverables::exportMidi (session.root(), file);
        session.setStatus (result.wasOk() ? "Exported the notes to " + file.getFileName() + "." : result.getErrorMessage());
    });
}

void MainComponent::togglePunch()
{
    auto& root = session.root();
    session.project().beginGesture ("Autopunch");
    const bool on = ! (bool) root.getProperty (ids::punchOn, false);
    // The punch range: the selected regions, else the range already set, else the middle half of the cycle.
    Tick a = std::numeric_limits<Tick>::max(), b = 0;
    for (const auto& r : edits::findRegions (root, selection()))
    {
        a = std::min (a, doc::getTick (r, ids::start));
        b = std::max (b, doc::getTick (r, ids::start) + doc::getTick (r, ids::length));
    }
    if (on && (b > a || doc::getTick (root, ids::punchOut) <= doc::getTick (root, ids::punchIn)))
    {
        if (b <= a)
        {
            const Tick ls = doc::getTick (root, ids::loopStart), le = doc::getTick (root, ids::loopEnd);
            const Tick bar = session.tempo().ticksPerBar();
            a = gridLineAtOrBefore (ls + (le - ls) / 4, bar);
            b = std::max (a + bar, gridLineAtOrBefore (le - (le - ls) / 4, bar));
        }
        root.setProperty (ids::punchIn, (juce::int64) a, session.project().um());
        root.setProperty (ids::punchOut, (juce::int64) b, session.project().um());
    }
    root.setProperty (ids::punchOn, on, session.project().um());
    const auto tempo = session.tempo();
    session.setStatus (on ? "Autopunch on: recording keeps " + tempo.formatBarBeat (doc::getTick (root, ids::punchIn)) + " to "
                                + tempo.formatBarBeat (doc::getTick (root, ids::punchOut)) + "."
                          : juce::String ("Autopunch off."));
}

void MainComponent::addComment()
{
    const Tick at = session.playhead();
    auto* box = new juce::AlertWindow ("Add a comment at " + session.tempo().formatBarBeat (at), "It sits on the bar ruler. Click it later to edit it.",
                                       juce::MessageBoxIconType::NoIcon, this);
    box->addTextEditor ("text", {}, "Comment");
    box->addButton ("Add", 1, juce::KeyPress (juce::KeyPress::returnKey));
    box->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    box->enterModalState (true, juce::ModalCallbackFunction::create ([this, box, at] (int choice)
    {
        const auto text = box->getTextEditorContents ("text").trim();
        if (choice != 1 || text.isEmpty())
            return;
        session.project().beginGesture ("Comment");
        comments::add (session.project(), at, text);
        session.setStatus ("Added a comment at " + session.tempo().formatBarBeat (at) + ".");
    }), true);
}

void MainComponent::editComment (const juce::String& commentId)
{
    const auto comment = doc::findById (session.root(), commentId);
    if (! comment.hasType (ids::COMMENT))
        return;
    auto* box = new juce::AlertWindow ("Comment at " + session.tempo().formatBarBeat (doc::getTick (comment, ids::t)), {},
                                       juce::MessageBoxIconType::NoIcon, this);
    box->addTextEditor ("text", comment.getProperty (ids::text).toString(), "Comment");
    box->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    box->addButton ("Delete", 2);
    box->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    box->enterModalState (true, juce::ModalCallbackFunction::create ([this, box, commentId] (int choice)
    {
        if (choice == 1)
        {
            session.project().beginGesture ("Edit comment");
            comments::edit (session.project(), commentId, box->getTextEditorContents ("text"));
        }
        else if (choice == 2)
        {
            session.project().beginGesture ("Delete comment");
            comments::remove (session.project(), commentId);
            session.setStatus ("Deleted the comment.");
        }
    }), true);
}

void MainComponent::showDevices()
{
    if (devicesWindow != nullptr)
    {
        devicesWindow->toFront (true);
        return;
    }
    auto* selector = new juce::AudioDeviceSelectorComponent (session.deviceManager(), 0, 2, 2, 2, false, false, true, false);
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
    add ("file.import.import", "Import audio or MIDI...", "File", { key ('I', ctrl()) }, [this] { chooseImport(); }, {}, {}, true);
    add ("file.export.deliverables", "Export deliverables...", "File", { key ('E', ctrlShift()) },
         [this] { showSheet (std::make_unique<DeliverablesSheet> (session)); }, {}, {}, true);
    add ("file.export.loudness", "Loudness...", "File", { key ('L', ctrlShift()) },
         [this] { showSheet (std::make_unique<LoudnessSheet> (session, false)); }, {}, {}, true);
    add ("file.export.midi", "Export MIDI...", "File", {}, [this] { chooseMidiExport(); }, {}, {}, true);
    add ("file.history.snapshot", "Take a snapshot", "File", { key ('S', ctrlAlt()) }, [this]
    {
        session.project().beginGesture ("Take snapshot");
        const auto made = snapshots::take (session.project(), {});
        session.setStatus ("Saved \"" + made.getProperty (ids::name).toString() + "\" inside the song. File > Snapshots restores it.");
    });
    add ("file.history.snapshots", "Snapshots...", "File", {}, [this] { showSheet (std::make_unique<SnapshotsSheet> (session)); }, {}, {}, true);
    add ("file.history.recover", "Recover an auto-saved song...", "File", {}, [this]
    {
        showSheet (std::make_unique<RecoverSheet> (session, [this] (const autosave::Entry& entry)
        {
            closeSheet();
            confirmDiscard ([this, entry]
            {
                if (const auto r = session.recover (entry); r.failed())
                    session.setStatus (r.getErrorMessage());
            });
        }));
    }, {}, {}, true);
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
    add ("edit.comment.comment", "Add a comment at the playhead...", "Edit", { key ('C', ctrlAlt()) }, [this] { addComment(); }, {}, {}, true);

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
    auto audioTrackSelected = [this] { return doc::kindOf (doc::findById (session.root(), session.selectedTrack())) == TrackKind::Audio
                                              && doc::findById (session.root(), session.selectedTrack()).isValid(); };
    add ("track.state.arm", "Arm for recording", "Track", { key ('R', ctrlAlt()) }, [this]
    {
        const auto t = doc::findById (session.root(), session.selectedTrack());
        session.setArm (session.selectedTrack(), ! (bool) t.getProperty (ids::arm, false));
    }, audioTrackSelected, [this] { return (bool) doc::findById (session.root(), session.selectedTrack()).getProperty (ids::arm, false); });
    add ("track.state.monitor", "Hear the input", "Track", { key ('I', ctrlAlt()) }, [this]
    {
        const auto t = doc::findById (session.root(), session.selectedTrack());
        session.setMonitor (session.selectedTrack(), ! (bool) t.getProperty (ids::monitor, false));
    }, audioTrackSelected, [this] { return (bool) doc::findById (session.root(), session.selectedTrack()).getProperty (ids::monitor, false); });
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
    add ("transport.record", "Record", "Transport", { key ('R') }, [&s] { s.toggleRecord(); }, {}, [&s] { return s.isRecording(); });
    reg.edit ("transport.record")->dynamicName = [&s] { return s.isRecording() ? juce::String ("Stop recording") : juce::String ("Record"); };
    add ("transport.autopunch", "Autopunch", "Transport", { key ('P', ctrlAlt()) }, [this] { togglePunch(); }, {},
         [&s] { return (bool) s.root().getProperty (ids::punchOn, false); });
    add ("transport.capture", "Capture what you just played", "Transport", { key ('R', ctrlShift()) }, [&s] { s.captureMidi(); });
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

    // ---- Create (spec section 10)
    add ("create.song.song", "Two takes for the song...", "Create", { key ('G', ctrlShift()) },
         [this] { showPopup (std::make_unique<TwoTakesPopup> (session, ai::WriteMode::NewVersion)); }, {}, {}, true);
    add ("create.song.part", "Two takes for one part...", "Create", { key ('G', ctrlAlt()) },
         [this] { showPopup (std::make_unique<TwoTakesPopup> (session, ai::WriteMode::Part, ai::Role::Bass)); }, {}, {}, true);
    add ("create.words.sound", "Describe a sound...", "Create", {}, [this] { showPopup (std::make_unique<SoundPopup> (session)); }, {}, {}, true);
    add ("create.words.plugins", "Plugin ideas...", "Create", {}, [this] { showPopup (std::make_unique<PluginsPopup> (session)); }, {}, {}, true);
    add ("region.generation.takesHere", "Two takes for these bars...", "Region", {}, [this]
    {
        auto panel = std::make_unique<TwoTakesPopup> (session, ai::WriteMode::NewVersion);
        const auto bar = session.tempo().ticksPerBar();
        Tick a = std::numeric_limits<Tick>::max(), b = 0;
        for (const auto& r : edits::findRegions (session.root(), selection()))
        {
            a = std::min (a, doc::getTick (r, ids::start));
            b = std::max (b, doc::getTick (r, ids::start) + doc::getTick (r, ids::length));
        }
        ai::Where w;
        w.kind = ai::Where::Kind::Bars;
        w.firstBar = (int) (a / bar);
        w.numBars = std::max (1, (int) ((b + bar - 1) / bar) - w.firstBar);
        panel->setWhere (w);
        showPopup (std::move (panel));
    }, [this] { return hasSelection(); }, {}, true);

    // ---- Workflows (each previews a table before changing anything)
    for (const auto& w : workflows::all())
    {
        const auto id = w.id;
        add ("workflows.region." + id, w.name + "...", "Workflows", {},
             [this, id] { showSheet (std::make_unique<WorkflowSheet> (session, id)); }, {}, {}, true);
    }
    {
        int n = 0;
        for (const auto& w : Session::builtInWorkspaces())
        {
            ++n;
            add ("view.workspace.workspace" + juce::String (n), w.name + " workspace", "View", { key ('0' + n, alt()) },
                 [&s, w] { s.applyWorkspace (w); }, {}, [&s, name = w.name] { return s.workspaceName() == name; });
        }
    }
    add ("view.workspace.saveWorkspace", "Save the layout as a workspace...", "View", {}, [this]
    {
        auto* box = new juce::AlertWindow ("Save the layout as a workspace", "Which panes are showing, and their sizes.",
                                           juce::MessageBoxIconType::NoIcon, this);
        box->addTextEditor ("name", "My workspace", "Name");
        box->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        box->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        box->enterModalState (true, juce::ModalCallbackFunction::create ([this, box] (int choice)
        {
            if (choice == 1)
                session.saveWorkspace (box->getTextEditorContents ("name"));
        }), true);
    }, {}, {}, true);
    add ("view.panes.grid", "Live grid", "View", { key ('G') }, [&s]
    {
        s.setLowerPane (s.lowerPane() == LowerPane::Grid ? LowerPane::None : LowerPane::Grid);
    }, {}, [&s] { return s.lowerPane() == LowerPane::Grid; });
    add ("view.panes.library", "Library", "View", { key ('Y') }, [&s] { s.showLibrary (! s.libraryShown()); }, {},
         [&s] { return s.libraryShown(); });
    add ("view.panes.soundDesigner", "Sound designer", "View", { key ('Y', shift()) }, [&s]
    {
        s.setLowerPane (s.lowerPane() == LowerPane::Sound ? LowerPane::None : LowerPane::Sound);
    }, {}, [&s] { return s.lowerPane() == LowerPane::Sound; });
    add ("view.panes.smart", "Smart Controls", "View", { key ('B') }, [&s]
    {
        s.setLowerPane (s.lowerPane() == LowerPane::Smart ? LowerPane::None : LowerPane::Smart);
    }, {}, [&s] { return s.lowerPane() == LowerPane::Smart; });
    add ("track.state.automation", "Show automation", "Track", { key ('V') }, [this]
    {
        auto t = doc::findById (session.root(), session.selectedTrack());
        session.project().beginGesture ("Automation lane");
        t.setProperty (ids::showAuto, ! (bool) t.getProperty (ids::showAuto, false), session.project().um());
    }, [this] { return doc::findById (session.root(), session.selectedTrack()).isValid(); },
       [this] { return (bool) doc::findById (session.root(), session.selectedTrack()).getProperty (ids::showAuto, false); });
    add ("view.panes.takes", "Take folder", "View", { key ('T') }, [&s]
    {
        s.setLowerPane (s.lowerPane() == LowerPane::Takes ? LowerPane::None : LowerPane::Takes);
    }, {}, [&s] { return s.lowerPane() == LowerPane::Takes; });

    // ---- Help
    add ("help.keys.shortcuts", "Keyboard shortcuts", "Help", {}, [this] { commandPalette.open(); });
    add ("help.about.about", "About TAKE", "Help", {}, [this] { showAbout(); }, {}, {}, true);

    reg.onCommandRun = [this] (const juce::String&) { top.repaint(); };
}

// ---- the region menu and its commands ------------------------------------------------------------------

MainComponent::Kinds MainComponent::selectionKinds() const
{
    Kinds k;
    for (const auto& r : edits::findRegions (session.root(), session.selectedRegions()))
    {
        const auto kind = doc::kindOf (doc::trackOf (r));
        if (kind == TrackKind::Audio)
            k.audio = true;
        else if (kind == TrackKind::Drums && r.getProperty (ids::pattern).toString().isNotEmpty())
            k.pattern = true;
        else if (kind != TrackKind::Group)
            k.midi = true;
    }
    return k;
}

juce::Array<juce::ValueTree> MainComponent::selectedOf (bool audio, bool midi, bool pattern) const
{
    juce::Array<juce::ValueTree> result;
    for (const auto& r : edits::findRegions (session.root(), session.selectedRegions()))
    {
        const auto kind = doc::kindOf (doc::trackOf (r));
        const bool isPattern = kind == TrackKind::Drums && r.getProperty (ids::pattern).toString().isNotEmpty();
        if ((audio && kind == TrackKind::Audio) || (pattern && isPattern) || (midi && ! isPattern && kind != TrackKind::Audio && kind != TrackKind::Group))
            result.add (r);
    }
    return result;
}

void MainComponent::reportResults (const juce::StringArray& messages)
{
    juce::StringArray unique;
    for (const auto& m : messages)
        unique.addIfNotAlreadyThere (m);
    session.setStatus (unique.joinIntoString (" "));
}

void MainComponent::askTempo()
{
    const auto regions = selectedOf (true, false, false);
    if (regions.isEmpty())
        return;
    const double detected = processing::detectTempo (session.project(), session.assets(), regions[0]);
    auto* box = new juce::AlertWindow ("Change the region's tempo",
                                       detected > 0.0 ? "TAKE hears this region at " + juce::String (detected, 1) + " BPM. Play it at:"
                                                      : juce::String ("TAKE could not hear a steady tempo in this region, so it will be treated as "
                                                                      + juce::String (session.tempo().bpm(), 1) + " BPM. Play it at:"),
                                       juce::MessageBoxIconType::NoIcon, this);
    box->addTextEditor ("bpm", juce::String (session.tempo().bpm(), 1), "New tempo (BPM)");
    box->addButton ("Change", 1, juce::KeyPress (juce::KeyPress::returnKey));
    box->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    const double from = detected > 0.0 ? detected : session.tempo().bpm();
    box->enterModalState (true, juce::ModalCallbackFunction::create ([this, box, from] (int choice)
    {
        if (choice != 1)
            return;
        const double to = box->getTextEditorContents ("bpm").getDoubleValue();
        if (to < 20.0 || to > 400.0)
        {
            session.setStatus ("A tempo between 20 and 400 BPM, please.");
            return;
        }
        session.project().beginGesture ("Change tempo");
        juce::StringArray messages;
        for (auto r : selectedOf (true, false, false))
            messages.add (processing::matchTempo (session.project(), session.assets(), r, from, to).message);
        reportResults (messages);
    }), true);
}

void MainComponent::registerRegionCommands()
{
    auto& reg = session.commands();
    auto add = [&reg] (const juce::String& id, const juce::String& name, juce::Array<juce::KeyPress> keys,
                       std::function<void()> run, std::function<bool()> enabled, bool opensWindow = false)
    {
        juce::StringArray parts;
        parts.addTokens (id, ".", {});
        Command c;
        c.id = parts.size() == 3 ? parts[0] + "." + parts[2] : id;
        c.group = parts.size() == 3 ? parts[1] : parts[0];
        c.name = name;
        c.menu = parts[0] == "view" ? "View" : "Region";
        c.keys = std::move (keys);
        c.run = std::move (run);
        c.enabled = std::move (enabled);
        c.opensWindow = opensWindow;
        reg.add (std::move (c));
    };

    auto hasAudio = [this] { return selectionKinds().audio; };
    auto hasMidi = [this] { return selectionKinds().midi; };
    auto hasPattern = [this] { return selectionKinds().pattern; };
    auto hasRenderable = [this] { const auto k = selectionKinds(); return k.midi || k.pattern; };
    auto selected = [this] { return hasSelection(); };

    // Runs a processing step over the selected regions of a kind, as one undo step.
    auto overRegions = [this] (const juce::String& undoName, bool audio, bool midi, bool pattern,
                               std::function<processing::Result (juce::ValueTree)> fn)
    {
        return [this, undoName, audio, midi, pattern, fn]
        {
            session.project().beginGesture (undoName);
            juce::StringArray messages;
            for (auto r : selectedOf (audio, midi, pattern))
                messages.add (fn (r).message);
            reportResults (messages);
        };
    };
    auto& project = session.project();
    juce::ignoreUnused (project);
    auto& s = session;

    add ("region.open.open", "Open in the editor", { key (juce::KeyPress::returnKey) }, [this]
    {
        session.setLowerPane (LowerPane::Editor);
    }, selected);

    // ---- audio
    add ("region.audio.detectTempo", "Detect tempo", {}, [this]
    {
        juce::StringArray messages;
        for (const auto& r : selectedOf (true, false, false))
        {
            const double bpm = processing::detectTempo (session.project(), session.assets(), r);
            messages.add (r.getProperty (ids::name).toString() + ": " + (bpm > 0.0 ? juce::String (bpm, 1) + " BPM." : juce::String ("no steady tempo heard.")));
        }
        reportResults (messages);
    }, hasAudio);
    add ("region.audio.matchTempo", "Match the song's tempo", {}, overRegions ("Match tempo", true, false, false, [&s] (juce::ValueTree r)
    {
        const double bpm = processing::detectTempo (s.project(), s.assets(), r);
        if (bpm <= 0.0)
        {
            processing::Result result;
            result.message = r.getProperty (ids::name).toString() + ": no steady tempo heard, so nothing changed.";
            return result;
        }
        return processing::matchTempo (s.project(), s.assets(), r, bpm, s.tempo().bpm());
    }), hasAudio);
    add ("region.audio.changeTempo", "Change tempo...", {}, [this] { askTempo(); }, hasAudio, true);
    add ("region.speed.halfSpeed", "Half speed, pitch kept", {}, overRegions ("Speed", true, false, false, [&s] (juce::ValueTree r)
        { return processing::changeSpeed (s.project(), s.assets(), r, 0.5, true); }), hasAudio);
    add ("region.speed.doubleSpeed", "Double speed, pitch kept", {}, overRegions ("Speed", true, false, false, [&s] (juce::ValueTree r)
        { return processing::changeSpeed (s.project(), s.assets(), r, 2.0, true); }), hasAudio);
    add ("region.speed.tapeHalf", "Half speed, tape style", {}, overRegions ("Speed", true, false, false, [&s] (juce::ValueTree r)
        { return processing::changeSpeed (s.project(), s.assets(), r, 0.5, false); }), hasAudio);
    add ("region.speed.tapeDouble", "Double speed, tape style", {}, overRegions ("Speed", true, false, false, [&s] (juce::ValueTree r)
        { return processing::changeSpeed (s.project(), s.assets(), r, 2.0, false); }), hasAudio);
    add ("region.pitch.pitchUp", "Pitch up a semitone", {}, overRegions ("Pitch shift", true, false, false, [&s] (juce::ValueTree r)
        { return processing::pitchShift (s.project(), s.assets(), r, 1.0); }), hasAudio);
    add ("region.pitch.pitchDown", "Pitch down a semitone", {}, overRegions ("Pitch shift", true, false, false, [&s] (juce::ValueTree r)
        { return processing::pitchShift (s.project(), s.assets(), r, -1.0); }), hasAudio);
    add ("region.level.normalize", "Normalize", {}, overRegions ("Normalize", true, false, false, [&s] (juce::ValueTree r)
        { return processing::normalize (s.project(), s.assets(), r); }), hasAudio);
    add ("region.cut.splitTransients", "Split at transients", {}, overRegions ("Split at transients", true, false, false, [&s] (juce::ValueTree r)
        { return processing::splitAtTransients (s.project(), s.assets(), r, 0.5); }), hasAudio);
    add ("region.cut.removeSilence", "Remove silence", {}, overRegions ("Remove silence", true, false, false, [&s] (juce::ValueTree r)
        { return processing::removeSilence (s.project(), s.assets(), r, -45.0, 0.25); }), hasAudio);
    add ("region.grid.addToGrid", "Put in the live grid", {}, [this]
    {
        for (const auto& id : selection())
            session.addToGrid (id);
    }, [this] { return hasSelection(); });
    add ("region.sampler.sliceTransients", "At its transients", {}, overRegions ("Slice to a sampler track", true, false, false, [&s] (juce::ValueTree r)
        { return processing::sliceToSampler (s.project(), s.assets(), r, true); }), hasAudio);
    add ("region.sampler.sliceEven8", "Into 8 even slices", {}, overRegions ("Slice to a sampler track", true, false, false, [&s] (juce::ValueTree r)
        { return processing::sliceToSampler (s.project(), s.assets(), r, false, 8); }), hasAudio);
    add ("region.sampler.sliceEven16", "Into 16 even slices", {}, overRegions ("Slice to a sampler track", true, false, false, [&s] (juce::ValueTree r)
        { return processing::sliceToSampler (s.project(), s.assets(), r, false, 16); }), hasAudio);

    // ---- both
    add ("region.order.reverse", "Reverse", {}, [this]
    {
        session.project().beginGesture ("Reverse");
        juce::StringArray messages;
        for (auto r : selectedOf (true, false, false))
            messages.add (processing::reverse (session.project(), session.assets(), r).message);
        juce::StringArray midiIds;
        for (const auto& r : selectedOf (false, true, false))
            midiIds.add (r.getProperty (ids::id).toString());
        if (notes::reverse (session.project(), midiIds) > 0)
            messages.add ("Reversed the notes.");
        reportResults (messages);
    }, [hasAudio, hasMidi] { return hasAudio() || hasMidi(); });

    // ---- MIDI
    auto midiOp = [this] (const juce::String& undoName, std::function<int (Project&, const juce::StringArray&)> fn, juce::String done)
    {
        return [this, undoName, fn, done]
        {
            juce::StringArray ids;
            for (const auto& r : selectedOf (false, true, false))
                ids.add (r.getProperty (take::ids::id).toString());
            session.project().beginGesture (undoName);
            session.setStatus (fn (session.project(), ids) > 0 ? done : juce::String ("Nothing changed: the regions are locked."));
        };
    };
    add ("region.notes.velocityUp", "Louder notes (+10%)", {}, midiOp ("Velocity", [] (Project& p, const juce::StringArray& i) { return notes::scaleVelocity (p, i, 1.1); }, "Notes are 10% louder."), hasMidi);
    add ("region.notes.velocityDown", "Softer notes (-10%)", {}, midiOp ("Velocity", [] (Project& p, const juce::StringArray& i) { return notes::scaleVelocity (p, i, 0.9); }, "Notes are 10% softer."), hasMidi);
    add ("region.notes.doubleSpeedNotes", "Double speed", {}, midiOp ("Double speed", [] (Project& p, const juce::StringArray& i) { return notes::changeSpeed (p, i, 2.0); }, "Played twice as fast."), hasMidi);
    add ("region.notes.halfSpeedNotes", "Half speed", {}, midiOp ("Half speed", [] (Project& p, const juce::StringArray& i) { return notes::changeSpeed (p, i, 0.5); }, "Played half as fast."), hasMidi);
    add ("region.notes.humanize", "Humanize", {}, [this]
    {
        juce::StringArray ids;
        for (const auto& r : selectedOf (false, true, false))
            ids.add (r.getProperty (take::ids::id).toString());
        session.project().beginGesture ("Humanize");
        notes::humanize (session.project(), ids, 15, 8, humanizeSeed++);
        session.setStatus ("Moved each note a little (up to 15 ticks) and varied its velocity.");
    }, hasMidi);
    add ("region.notes.legato", "Legato", {}, midiOp ("Legato", [] (Project& p, const juce::StringArray& i) { return notes::legato (p, i); }, "Each note now lasts until the next one."), hasMidi);

    // ---- MIDI and patterns
    add ("region.render.bounce", "Bounce to audio", {}, overRegions ("Bounce to audio", false, true, true, [&s] (juce::ValueTree r)
        { return processing::bounceRegion (s.project(), s.assets(), r); }), hasRenderable);

    // ---- patterns
    add ("region.pattern.makeUnique", "Make the pattern unique", {}, [this]
    {
        session.project().beginGesture ("Make unique");
        for (auto r : selectedOf (false, false, true))
            patterns::makeUnique (session.project(), r);
        session.setStatus ("The selected regions now have their own patterns.");
    }, hasPattern);
    add ("region.pattern.clearPattern", "Clear the pattern", {}, [this]
    {
        session.project().beginGesture ("Clear pattern");
        for (auto r : selectedOf (false, false, true))
        {
            // A shared pattern is copied first, so other regions keep theirs.
            auto p = patterns::patternAtBar (session.root(), r, 0);
            if (patterns::usersOf (session.root(), p.getProperty (ids::id).toString()) > 1)
                p = patterns::makeUnique (session.project(), r);
            if (p.isValid())
            {
                PatternData empty;
                for (auto& row : empty.level)
                    row.fill (0);
                patterns::write (session.project(), p, empty);
            }
        }
        session.setStatus ("Cleared. Shared patterns were copied first, so other regions are unchanged.");
    }, hasPattern);

    // ---- view: panes
    add ("view.panes.inspector", "Inspector", { key ('I') }, [this] { session.showInspector (! session.inspectorShown()); }, {});
    add ("view.panes.editor", "Editor", { key ('E') }, [this]
    {
        session.setLowerPane (session.lowerPane() == LowerPane::Editor ? LowerPane::None : LowerPane::Editor);
    }, {});
    add ("view.panes.mixer", "Mixer", { key ('X') }, [this]
    {
        session.setLowerPane (session.lowerPane() == LowerPane::Mixer ? LowerPane::None : LowerPane::Mixer);
    }, {});
    add ("view.panes.arrangementOnly", "Arrangement only", { key ('A') }, [this]
    {
        session.showInspector (false);
        session.setLowerPane (LowerPane::None);
    }, {});
    add ("view.panes.inspectorRight", "Inspector on the right", {}, [this] { session.setInspectorOnRight (! session.inspectorOnRight()); }, {});

    // Ticks for the pane toggles.
    reg.edit ("view.inspector")->ticked = [this] { return session.inspectorShown(); };
    reg.edit ("view.editor")->ticked = [this] { return session.lowerPane() == LowerPane::Editor; };
    reg.edit ("view.mixer")->ticked = [this] { return session.lowerPane() == LowerPane::Mixer; };
    reg.edit ("view.inspectorRight")->ticked = [this] { return session.inspectorOnRight(); };
}

juce::PopupMenu MainComponent::regionMenu()
{
    auto& commands = session.commands();
    juce::PopupMenu m;
    auto add = [&commands] (juce::PopupMenu& menu, const juce::String& id)
    {
        juce::PopupMenu::Item item (commands.nameOf (id));
        item.isEnabled = commands.isEnabled (id);
        item.isTicked = commands.isTicked (id);
        item.shortcutKeyDescription = commands.shortcutText (id);
        item.action = [&commands, id] { commands.run (id); };
        menu.addItem (item);
    };

    add (m, "region.open");
    add (m, "region.rename");
    add (m, "region.mute");
    add (m, "region.lock");
    m.addSeparator();
    add (m, "edit.duplicate");
    add (m, "region.repeat");
    add (m, "edit.split");

    const auto k = selectionKinds();
    const bool onlyAudio = k.audio && ! k.midi && ! k.pattern;
    const bool onlyMidi = k.midi && ! k.audio && ! k.pattern;
    const bool onlyPattern = k.pattern && ! k.audio && ! k.midi;
    auto& s = session;

    if (onlyAudio)
    {
        m.addSeparator();
        juce::PopupMenu tempo;
        for (const auto* id : { "region.detectTempo", "region.matchTempo", "region.changeTempo" })
            add (tempo, id);
        m.addSubMenu ("Tempo", tempo);

        juce::PopupMenu speed;
        for (double v : { 0.5, 0.75, 1.25, 1.5, 2.0 })
            speed.addItem (juce::String (juce::roundToInt (v * 100)) + "%, pitch kept", [this, v]
            {
                session.project().beginGesture ("Speed");
                juce::StringArray messages;
                for (auto r : selectedOf (true, false, false))
                    messages.add (processing::changeSpeed (session.project(), session.assets(), r, v, true).message);
                reportResults (messages);
            });
        speed.addSeparator();
        for (double v : { 0.5, 0.75, 1.25, 1.5, 2.0 })
            speed.addItem (juce::String (juce::roundToInt (v * 100)) + "%, tape style", [this, v]
            {
                session.project().beginGesture ("Speed");
                juce::StringArray messages;
                for (auto r : selectedOf (true, false, false))
                    messages.add (processing::changeSpeed (session.project(), session.assets(), r, v, false).message);
                reportResults (messages);
            });
        m.addSubMenu ("Speed", speed);

        juce::PopupMenu pitch;
        for (int st : { 12, 7, 5, 2, 1, -1, -2, -5, -7, -12 })
            pitch.addItem ((st > 0 ? "+" : "") + juce::String (st) + " semitone" + (std::abs (st) == 1 ? "" : "s"), [this, st]
            {
                session.project().beginGesture ("Pitch shift");
                juce::StringArray messages;
                for (auto r : selectedOf (true, false, false))
                    messages.add (processing::pitchShift (session.project(), session.assets(), r, st).message);
                reportResults (messages);
            });
        m.addSubMenu ("Pitch shift", pitch);

        juce::PopupMenu fades;
        for (const auto* id : { "region.inLonger", "region.inShorter", "region.outLonger", "region.outShorter" })
            add (fades, id);
        m.addSubMenu ("Fades", fades);
        juce::PopupMenu level;
        for (const auto* id : { "region.normalize", "region.gainUp", "region.gainDown" })
            add (level, id);
        m.addSubMenu ("Gain", level);
        add (m, "region.reverse");
        add (m, "region.splitTransients");
        add (m, "region.removeSilence");
        add (m, "region.addToGrid");
        juce::PopupMenu slice;
        for (const auto* id : { "region.sliceTransients", "region.sliceEven8", "region.sliceEven16" })
            add (slice, id);
        m.addSubMenu ("Slice to a sampler track", slice);
    }
    else if (onlyMidi)
    {
        m.addSeparator();
        add (m, "region.quantize");
        juce::PopupMenu transpose;
        for (const auto* id : { "region.transposeUp", "region.transposeDown" })
            add (transpose, id);
        m.addSubMenu ("Transpose", transpose);
        juce::PopupMenu velocity;
        for (const auto* id : { "region.velocityUp", "region.velocityDown" })
            add (velocity, id);
        m.addSubMenu ("Velocity", velocity);
        for (const auto* id : { "region.doubleSpeedNotes", "region.halfSpeedNotes", "region.humanize", "region.legato", "region.reverse", "region.bounce" })
            add (m, id);
    }
    else if (onlyPattern)
    {
        m.addSeparator();
        add (m, "region.makeUnique");
        add (m, "region.clearPattern");

        // Pad sounds: choose a factory sound for each pad.
        juce::PopupMenu pads;
        const auto regions = selectedOf (false, false, true);
        if (! regions.isEmpty())
        {
            auto rows = doc::trackOf (regions[0]).getChildWithName (ids::ROWS);
            for (int i = 0; i < rows.getNumChildren(); ++i)
            {
                auto row = rows.getChild (i);
                juce::PopupMenu sounds;
                for (const auto& sound : factorySounds())
                {
                    const auto name = sound.name;
                    sounds.addItem (name, [&s, row, name] () mutable
                    {
                        s.project().beginGesture ("Pad sound");
                        const auto id = s.project().newId ('p');
                        doc::container (s.root(), ids::PATCHES).appendChild (patchToTree (*findFactorySound (name), id), s.project().um());
                        row.setProperty (ids::patch, id, s.project().um());
                    });
                }
                pads.addSubMenu (row.getProperty (ids::name).toString(), sounds);
            }
        }
        m.addSubMenu ("Pad sounds", pads);
        add (m, "region.bounce");
    }

    m.addSeparator();
    add (m, "edit.delete");
    m.addSeparator();
    juce::PopupMenu generation;
    add (generation, "region.takesHere");
    m.addSubMenu ("Generation", generation);
    return m;
}} // namespace take::ui
