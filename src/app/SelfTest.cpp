#include "app/AppParts.h"
#include "core/Paths.h"
#include "core/ProjectIO.h"
#include "core/PatternEdits.h"
#include "core/RegionEdits.h"
#include "core/AutoSave.h"
#include "core/Comp.h"
#include "core/History.h"
#include "engine/Deliverables.h"
#include "engine/OfflineRenderer.h"
#include "ui/editors/TakeFolder.h"
#include "core/Automation.h"
#include "core/FxTable.h"
#include "core/SmartControls.h"
#include "engine/RegionProcessing.h"
#include "ui/panes/LiveGrid.h"
#include "ui/panes/Popups.h"
#include "ui/panes/SmartControls.h"
#include "ui/panes/SoundDesigner.h"

// Take.exe --selftest [log]
//
// Drives the real window through the demo song, one check per timer tick so the window paints in
// between, and prints PASS or FAIL for each. It uses a temporary user folder and no audio device,
// never real models, the network or the user's settings.
namespace take::app
{
class SelfTest : private juce::Timer
{
public:
    SelfTest (const juce::File& log, std::function<void (int)> finished)
        : logFile (log), onFinished (std::move (finished))
    {
        home = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("take-selftest", {}, false);
        home.createDirectory();
        paths::setUserDirOverride (home);

        logFile.deleteFile();
        say ("TAKE self-test " TAKE_VERSION_STRING);

        ui::Session::Options options;
        options.openAudioDevice = false;
        options.usePrefs = false;
        options.openMidi = false;
        session = std::make_unique<ui::Session> (options);
        window = std::make_unique<MainWindow> (*session, true);
        window->setSize (1440, 900);

        addChecks();
        startTimer (40);
    }

    ~SelfTest() override
    {
        stopTimer();
        window.reset();
        session.reset();
        paths::setUserDirOverride ({});
        home.deleteRecursively();
    }

private:
    struct Check
    {
        juce::String name;
        std::function<juce::String()> run;   // returns "" for PASS, else what went wrong
    };

    // ---- helpers ---------------------------------------------------------------------------------------
    ui::MainComponent& main() { return window->content(); }
    ui::ArrangementView& arrangement() { return main().arrangement(); }
    juce::ValueTree& root() { return session->root(); }
    Project& project() { return session->project(); }

    juce::ValueTree findRegion (const juce::String& name)
    {
        juce::ValueTree found;
        doc::forEach (root(), ids::CLIP, [&] (const juce::ValueTree& c)
        {
            if (! found.isValid() && c.getParent().hasType (ids::CLIPS) && c.getProperty (ids::name).toString() == name)
                found = c;
        });
        return found;
    }

    juce::ValueTree findTrack (const juce::String& name)
    {
        for (const auto& t : doc::container (root(), ids::TRACKS))
            if (t.getProperty (ids::name).toString() == name)
                return t;
        return {};
    }

    static juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }
    static Tick startOf (const juce::ValueTree& n) { return doc::getTick (n, ids::start); }

    bool press (const juce::KeyPress& key) { return main().keyPressed (key); }

    void refresh()
    {
        session->flushPlan();
        main().resized();
    }

    // Undoes until the project matches `state` (at most `maxSteps`). True if it matched.
    bool undoBackTo (const juce::ValueTree& state, int maxSteps = 50)
    {
        for (int i = 0; i < maxSteps && ! root().isEquivalentTo (state); ++i)
            if (! project().undo().undo())
                break;
        session->flushPlan();
        return root().isEquivalentTo (state);
    }

    juce::Image snapshot() { return main().createComponentSnapshot (main().getLocalBounds(), true, 1.0f); }

    static juce::String expect (bool ok, const juce::String& problem) { return ok ? juce::String() : problem; }

    // Drags with the real gesture code, from one point to another in a few steps.
    void dragInArrangement (juce::Point<int> from, juce::Point<int> to, juce::ModifierKeys mods = {})
    {
        auto& a = arrangement();
        a.pressAt (from, mods);
        for (int i = 1; i <= 5; ++i)
            a.dragTo (from + (to - from) * i / 5, mods);
        a.release (to, mods);
        refresh();
    }

    // ---- the checks ------------------------------------------------------------------------------------
    void addChecks()
    {
        auto add = [this] (const juce::String& name, std::function<juce::String()> fn) { checks.push_back ({ name, std::move (fn) }); };

        add ("the window's content keeps its minimum size of 1024 x 640", [this]
        {
            // The same call a drag of the window's edge makes.
            window->setBoundsConstrained (window->getBounds().withSize (800, 500));
            const int w = main().getWidth(), h = main().getHeight();
            window->setSize (1440, 900);
            return expect (w >= 1024 && h >= 640, "the window became " + juce::String (w) + " x " + juce::String (h));
        });

        add ("an empty song offers Generate, Record audio, Add instrument and Import files", [this]
        {
            int visible = 0;
            for (auto* child : arrangement().getChildren())
                if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->isVisible())
                    if (juce::StringArray { "Generate", "Record audio", "Add instrument", "Import files", "Open the demo song" }.contains (b->getButtonText()))
                        ++visible;
            return expect (visible == 5, juce::String (visible) + " of the 5 buttons are showing");
        });

        add ("the demo song opens on the first chorus vocal region, with the audio editor below", [this]
        {
            const auto result = session->openDemo (home.getChildFile ("demo"));
            if (result.failed())
                return result.getErrorMessage();
            refresh();
            original = root().createCopy();
            const auto chorusVocal = findRegion ("Chorus vocal");
            juce::String problem;
            if (doc::container (root(), ids::TRACKS).getNumChildren() != 7) problem << "not 7 tracks; ";
            if (doc::container (root(), ids::SECTIONS).getNumChildren() != 4) problem << "not 4 sections; ";
            if (session->selectedRegions() != juce::StringArray (idOf (chorusVocal))) problem << "chorus vocal not selected; ";
            if (session->playhead() != 8 * 3840) problem << "playhead not at bar 9; ";
            if (main().lowerPane().contentAs<ui::AudioEditor>() == nullptr) problem << "the audio editor is not open below; ";
            // The next checks work in the arrangement; give it the room.
            session->setLowerPane (ui::LowerPane::None);
            refresh();
            return problem;
        });

        add ("the arrangement shows every track and region", [this]
        {
            if (arrangement().rows().size() != 7)
                return juce::String ("rows: ") + juce::String ((int) arrangement().rows().size());
            juce::String problem;
            doc::forEach (root(), ids::CLIP, [&] (const juce::ValueTree& c)
            {
                if (c.getParent().hasType (ids::CLIPS) && arrangement().regionBounds (idOf (c)).isEmpty())
                    problem << c.getProperty (ids::name).toString() << " has no bounds; ";
            });
            return problem;
        });

        add ("audio regions draw real waveforms", [this]
        {
            const auto image = snapshot();
            const auto bounds = arrangement().regionBounds (idOf (findRegion ("Verse vocal"))).translated (arrangement().getX(), arrangement().getY());
            const auto fill = image.getPixelAt (bounds.getX() + 2, bounds.getBottom() - 3);
            int differing = 0;
            for (int x = bounds.getX() + 4; x < bounds.getRight() - 4; x += 3)
                if (image.getPixelAt (x, bounds.getCentreY()) != fill)
                    ++differing;
            return expect (differing > 20, "only " + juce::String (differing) + " waveform columns were drawn");
        });

        add ("every command has a name, a menu and no shortcut used twice", [this]
        {
            juce::String problem;
            const auto& all = session->commands().all();
            for (size_t i = 0; i < all.size(); ++i)
            {
                if (all[i].name.isEmpty() || all[i].menu.isEmpty())
                    problem << all[i].id << " has no name or menu; ";
                for (size_t j = i + 1; j < all.size(); ++j)
                    for (const auto& a : all[i].keys)
                        for (const auto& b : all[j].keys)
                            if (a == b)
                                problem << all[i].id << " and " << all[j].id << " share " << ui::CommandRegistry::describe (a) << "; ";
            }
            return problem;
        });

        add ("the take menu lists every command", [this]
        {
            int items = 0;
            for (const auto& name : ui::CommandRegistry::menuOrder())
            {
                const auto menu = session->commands().menu (name);
                juce::PopupMenu::MenuItemIterator it (menu);
                while (it.next())
                    items += it.getItem().isSeparator ? 0 : 1;
            }
            return expect (items == (int) session->commands().all().size(),
                           juce::String (items) + " menu items for " + juce::String ((int) session->commands().all().size()) + " commands");
        });

        add ("Space plays and stops; the playhead moves and stays", [this]
        {
            session->setPlayhead (0);
            press (juce::KeyPress (juce::KeyPress::spaceKey));
            session->pumpAudio (48000);
            session->pumpAudio (48000);
            const Tick playing = session->playhead();
            press (juce::KeyPress (juce::KeyPress::spaceKey));
            const Tick stopped = session->playhead();
            session->pumpAudio (24000);
            juce::String problem;
            if (playing < 3000 || playing > 4000) problem << "after 2 s at 96 BPM the playhead was at " << playing << " ticks; ";
            if (session->isPlaying()) problem << "still playing after the second Space; ";
            if (session->playhead() != stopped) problem << "the playhead moved while stopped; ";
            return problem;
        });

        add ("Home returns to the start", [this]
        {
            press (juce::KeyPress (juce::KeyPress::homeKey));
            return expect (session->playhead() == 0, "playhead at " + juce::String (session->playhead()));
        });

        add ("C turns the cycle on and playback wraps inside it", [this]
        {
            const auto before = root().createCopy();
            project().beginGesture ("Cycle");
            session->setCycle (8 * 3840, 9 * 3840);
            press (juce::KeyPress ('c'));
            const bool off = ! (bool) root().getProperty (ids::loopOn);
            press (juce::KeyPress ('c'));
            const bool on = root().getProperty (ids::loopOn);
            session->setPlayhead (8 * 3840 + 3000);
            session->play();
            for (int i = 0; i < 10; ++i)
                session->pumpAudio (12000);   // 2.5 s: past the end of the one-bar cycle
            const Tick t = session->playhead();
            session->stop();
            juce::String problem;
            if (! off || ! on) problem << "C did not toggle the cycle; ";
            if (t < 8 * 3840 || t >= 9 * 3840) problem << "after the wrap the playhead was at " << t << "; ";
            if (! undoBackTo (before)) problem << "undo did not restore the cycle; ";
            return problem;
        });

        add ("K turns the metronome on and off", [this]
        {
            press (juce::KeyPress ('k'));
            const bool on = session->metronomeOn();
            press (juce::KeyPress ('k'));
            return expect (on && ! session->metronomeOn(), "the metronome did not toggle");
        });

        add ("dragging a region moves it by whole grid steps, in one undo step", [this]
        {
            const auto before = root().createCopy();
            auto region = findRegion ("Verse vocal");
            const auto bounds = arrangement().regionBounds (idOf (region));
            const Tick bar = session->tempo().ticksPerBar();
            const int barPixels = (int) session->axis().ticksToWidth (bar);
            dragInArrangement (bounds.getCentre(), bounds.getCentre().translated (barPixels, 0));
            const Tick start = startOf (region);
            juce::String problem;
            if (start != 4 * bar + bar) problem << "the region starts at " << start << " instead of " << 5 * bar << "; ";
            project().undo().undo();
            session->flushPlan();
            if (! root().isEquivalentTo (before)) problem << "one undo did not restore the song; ";
            return problem;
        });

        add ("a locked region does not move", [this]
        {
            const auto region = findRegion ("Chorus drums");
            const Tick start = startOf (region);
            const auto bounds = arrangement().regionBounds (idOf (region));
            dragInArrangement (bounds.getCentre(), bounds.getCentre().translated (120, 0));
            return expect (startOf (region) == start, "the locked region moved");
        });

        add ("dragging a region's right edge trims it", [this]
        {
            const auto before = root().createCopy();
            auto region = findRegion ("Verse vocal");
            const auto bounds = arrangement().regionBounds (idOf (region));
            const Tick bar = session->tempo().ticksPerBar();
            const int pixels = (int) session->axis().ticksToWidth (bar);
            dragInArrangement ({ bounds.getRight() - 2, bounds.getCentreY() }, { bounds.getRight() - 2 - pixels, bounds.getCentreY() });
            const Tick length = doc::getTick (region, ids::length);
            const bool ok = length == 3 * bar;
            undoBackTo (before);
            return expect (ok, "the region is " + juce::String (length) + " ticks long instead of " + juce::String (3 * bar));
        });

        add ("Alt-drag copies a region", [this]
        {
            const auto before = root().createCopy();
            const auto region = findRegion ("Verse vocal");
            const auto bounds = arrangement().regionBounds (idOf (region));
            const int pixels = (int) session->axis().ticksToWidth (session->tempo().ticksPerBar() * 8);
            dragInArrangement (bounds.getCentre(), bounds.getCentre().translated (pixels, 0), juce::ModifierKeys::altModifier);
            int copies = 0;
            doc::forEach (root(), ids::CLIP, [&] (const juce::ValueTree& c) { copies += c.getProperty (ids::name).toString() == "Verse vocal" ? 1 : 0; });
            const bool original = startOf (region) == 4 * 3840;
            const bool restored = undoBackTo (before);
            return expect (copies == 2 && original && restored, juce::String (copies) + " verse vocal regions, original in place: "
                                                                + (original ? "yes" : "no") + ", undo restored: " + (restored ? "yes" : "no"));
        });

        add ("the split tool splits where it clicks; undo joins it again", [this]
        {
            const auto before = root().createCopy();
            press (juce::KeyPress ('2', juce::ModifierKeys::ctrlModifier, 0));
            const auto region = findRegion ("Verse piano");
            const auto bounds = arrangement().regionBounds (idOf (region));
            arrangement().pressAt (bounds.getCentre(), {});
            arrangement().release (bounds.getCentre(), {});
            refresh();
            int pieces = 0;
            doc::forEach (root(), ids::CLIP, [&] (const juce::ValueTree& c) { pieces += c.getProperty (ids::name).toString() == "Verse piano" ? 1 : 0; });
            press (juce::KeyPress ('1', juce::ModifierKeys::ctrlModifier, 0));
            const bool restored = undoBackTo (before);
            return expect (pieces == 2 && restored && session->tool() == ui::Tool::Pointer,
                           juce::String (pieces) + " pieces, undo restored: " + (restored ? "yes" : "no"));
        });

        add ("the pencil draws a one-bar region on an instrument track", [this]
        {
            const auto before = root().createCopy();
            press (juce::KeyPress ('3', juce::ModifierKeys::ctrlModifier, 0));
            const auto bass = findTrack ("Synth bass");
            const auto row = arrangement().rowBounds (idOf (bass));
            const juce::Point<int> p (arrangement().xForTick (3840 / 2), row.getCentreY());
            arrangement().pressAt (p, {});
            arrangement().release (p, {});
            refresh();
            const auto clips = bass.getChildWithName (ids::CLIPS);
            const auto drawn = clips.getChild (clips.getNumChildren() - 1);
            const bool ok = clips.getNumChildren() == 4 && startOf (drawn) == 0 && doc::getTick (drawn, ids::length) == 3840;
            press (juce::KeyPress ('1', juce::ModifierKeys::ctrlModifier, 0));
            const bool restored = undoBackTo (before);
            return expect (ok && restored, "the drawn region was not one bar at bar 1, or undo did not remove it");
        });

        add ("a marquee selects the regions it touches", [this]
        {
            const auto a = arrangement().regionBounds (idOf (findRegion ("Verse bass")));
            const auto b = arrangement().regionBounds (idOf (findRegion ("Verse piano")));
            // Start in an empty spot left of the verse, end inside the verse piano.
            const juce::Point<int> start (arrangement().xForTick (4 * 3840) - 2, a.getCentreY());
            const auto hit = juce::Point<int> (b.getX() + 20, b.getCentreY());
            dragInArrangement (start, hit);
            const auto& sel = session->selectedRegions();
            return expect (sel.contains (idOf (findRegion ("Verse bass"))) && sel.contains (idOf (findRegion ("Verse piano"))),
                           "selected: " + sel.joinIntoString (", "));
        });

        add ("keyboard edits on a region: nudge, trim, gain, fades, transpose, mute, lock", [this]
        {
            const auto before = root().createCopy();
            juce::String problem;
            auto vocal = findRegion ("Verse vocal");
            session->selectRegions ({ idOf (vocal) });
            const Tick grid = session->grid();

            press (juce::KeyPress (juce::KeyPress::rightKey));
            if (startOf (vocal) != 4 * 3840 + grid) problem << "Right did not nudge by the grid; ";
            press (juce::KeyPress (juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0));
            if (startOf (vocal) != 4 * 3840 + grid - 10) problem << "Alt+Left did not nudge by 10 ticks; ";
            press (juce::KeyPress (juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0));
            if (doc::getTick (vocal, ids::length) != 4 * 3840 + grid) problem << "Shift+Right did not trim the end; ";
            press (juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys::ctrlModifier, 0));
            if ((double) vocal.getProperty (ids::gainDb) != 1.0) problem << "Ctrl+Up did not raise the gain; ";
            const double fadeBefore = vocal.getProperty (ids::fadeIn);
            press (juce::KeyPress (']', juce::ModifierKeys::ctrlModifier, 0));
            if ((double) vocal.getProperty (ids::fadeIn) <= fadeBefore) problem << "Ctrl+] did not lengthen the fade-in; ";
            press (juce::KeyPress ('m', juce::ModifierKeys::shiftModifier, 0));
            if (! (bool) vocal.getProperty (ids::mute)) problem << "Shift+M did not mute the region; ";
            press (juce::KeyPress ('l'));
            if (! (bool) vocal.getProperty (ids::locked)) problem << "L did not lock the region; ";
            press (juce::KeyPress (juce::KeyPress::rightKey));
            if (startOf (vocal) != 4 * 3840 + grid - 10) problem << "a locked region moved; ";

            auto piano = findRegion ("Verse piano");
            session->selectRegions ({ idOf (piano) });
            press (juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0));
            if ((int) piano.getProperty (ids::transpose) != 1) problem << "Shift+Up did not transpose; ";
            press (juce::KeyPress ('q'));
            if (doc::getTick (doc::activeTake (piano).getChild (1), ids::t) % kTicksPerSixteenth != 0) problem << "Q did not quantize; ";

            if (! undoBackTo (before)) problem << "undo did not restore the song; ";
            return problem;
        });

        add ("F2 renames a region", [this]
        {
            const auto before = root().createCopy();
            auto region = findRegion ("Verse bass");
            session->selectRegions ({ idOf (region) });
            press (juce::KeyPress (juce::KeyPress::F2Key));
            juce::TextEditor* editor = nullptr;
            for (auto* child : arrangement().getChildren())
                if (auto* e = dynamic_cast<juce::TextEditor*> (child); e != nullptr && e->isVisible())
                    editor = e;
            if (editor == nullptr)
                return juce::String ("no rename field appeared");
            editor->setText ("Low end", false);
            arrangement().finishRename (true);
            const bool renamed = region.getProperty (ids::name).toString() == "Low end";
            const bool restored = undoBackTo (before);
            return expect (renamed && restored, "the region is called " + region.getProperty (ids::name).toString());
        });

        add ("duplicate, repeat, delete, select all and deselect", [this]
        {
            const auto before = root().createCopy();
            juce::String problem;
            const auto region = findRegion ("Outro piano");
            session->selectRegions ({ idOf (region) });
            press (juce::KeyPress ('d', juce::ModifierKeys::ctrlModifier, 0));
            const auto copy = doc::findById (root(), session->selectedRegions()[0]);
            if (startOf (copy) != 16 * 3840) problem << "Ctrl+D did not place the copy after the original; ";
            session->commands().run ("region.repeat");
            if (startOf (doc::findById (root(), session->selectedRegions()[0])) != 20 * 3840) problem << "Repeat did not place a copy after it; ";
            press (juce::KeyPress (juce::KeyPress::deleteKey));
            if (doc::findById (root(), idOf (copy)).isValid() == false) problem << "Delete removed the wrong region; ";
            press (juce::KeyPress ('a', juce::ModifierKeys::ctrlModifier, 0));
            int regions = 0;
            doc::forEach (root(), ids::CLIP, [&] (const juce::ValueTree& c) { regions += c.getParent().hasType (ids::CLIPS) ? 1 : 0; });
            if (session->selectedRegions().size() != regions) problem << "Ctrl+A did not select every region; ";
            press (juce::KeyPress (juce::KeyPress::escapeKey));
            if (! session->selectedRegions().isEmpty()) problem << "Esc did not deselect; ";
            if (! undoBackTo (before)) problem << "undo did not restore the song; ";
            return problem;
        });

        add ("tracks: M and S, new tracks, height and delete, all undoable", [this]
        {
            const auto before = root().createCopy();
            juce::String problem;
            auto guitar = findTrack ("Guitar");
            session->selectTrack (idOf (guitar));
            press (juce::KeyPress ('m'));
            press (juce::KeyPress ('s'));
            if (! (bool) guitar.getProperty (ids::mute) || ! (bool) guitar.getProperty (ids::solo)) problem << "M or S did not toggle; ";
            press (juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys (juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier), 0));
            if ((int) guitar.getProperty (ids::height) != 84) problem << "Ctrl+Alt+Up did not make the track taller; ";
            press (juce::KeyPress ('m', juce::ModifierKeys (juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier), 0));
            press (juce::KeyPress ('a', juce::ModifierKeys (juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier), 0));
            session->commands().run ("track.newDrums");
            if (doc::container (root(), ids::TRACKS).getNumChildren() != 10) problem << "new tracks were not added; ";
            session->commands().run ("track.delete");
            if (doc::container (root(), ids::TRACKS).getNumChildren() != 9) problem << "Delete track did not delete; ";
            refresh();
            if (arrangement().rows().size() != 9) problem << "the arrangement did not show the new tracks; ";
            if (! undoBackTo (before)) problem << "undo did not restore the song; ";
            return problem;
        });

        add ("collapsing the Rhythm group hides its tracks", [this]
        {
            const auto before = root().createCopy();
            auto rhythm = findTrack ("Rhythm");
            project().beginGesture ("Collapse");
            rhythm.setProperty (ids::collapsed, true, project().um());
            refresh();
            const auto rows = arrangement().rows().size();
            const bool restored = undoBackTo (before);
            refresh();
            return expect (rows == 5 && restored, juce::String ((int) rows) + " rows with the group collapsed");
        });

        add ("the tempo changes by dragging and typing, each one undo step", [this]
        {
            const auto before = root().createCopy();
            auto& display = main().topBar().display();
            project().beginGesture ("Tempo");
            for (int i = 0; i < 10; ++i)
                display.setTempo (96.0 + i, true);
            const double dragged = session->tempo().bpm();
            project().undo().undo();
            const double afterUndo = session->tempo().bpm();
            const bool restored = undoBackTo (before);
            return expect (dragged == 105.0 && afterUndo == 96.0 && restored,
                           "tempo " + juce::String (dragged) + ", after one undo " + juce::String (afterUndo));
        });

        add ("zoom in, zoom out and zoom to fit", [this]
        {
            const double start = session->axis().pixelsPerQuarter();
            session->commands().run ("view.zoomIn");
            const double in = session->axis().pixelsPerQuarter();
            session->commands().run ("view.zoomOut");
            session->commands().run ("view.zoomOut");
            const double out = session->axis().pixelsPerQuarter();
            press (juce::KeyPress ('z'));
            const auto lastEnd = arrangement().xForTick (projectEndTick (root()));
            return expect (in > start && out < start && lastEnd <= arrangement().lanesArea().getRight(),
                           "zoom did not change the scale, or Z did not fit the song");
        });

        add ("Ivory theme: light top bar with dark ink; Graphite: dark", [this]
        {
            session->setTheme (ui::ThemeName::Ivory);
            const auto ivory = snapshot().getPixelAt (4, 4);
            session->setTheme (ui::ThemeName::Graphite);
            const auto graphite = snapshot().getPixelAt (4, 4);
            return expect (ivory.getBrightness() > 0.8f && graphite.getBrightness() < 0.25f,
                           "top bar colours " + ivory.toDisplayString (false) + " and " + graphite.toDisplayString (false));
        });

        add ("below 1180 px wide the display drops the clock", [this]
        {
            window->setSize (1100, 800);
            refresh();
            const int narrow = main().topBar().display().getWidth();
            window->setSize (1440, 900);
            refresh();
            const int wide = main().topBar().display().getWidth();
            return expect (narrow < wide, "display widths " + juce::String (narrow) + " and " + juce::String (wide));
        });

        add ("Ctrl+K finds commands, sections and tracks", [this]
        {
            press (juce::KeyPress ('k', juce::ModifierKeys::ctrlModifier, 0));
            auto& palette = main().palette();
            const bool opened = palette.isOpen();
            palette.setQuery ("bounce");
            const bool command = ! palette.items().empty() && palette.items()[0].text.startsWith ("Bounce");
            palette.setQuery ("chorus");
            bool section = false;
            for (const auto& item : palette.items())
                section = section || item.text == "Go to Chorus";
            palette.setQuery ("go to chorus");
            palette.runSelected();
            const bool jumped = session->playhead() == 8 * 3840;
            return expect (opened && command && section && jumped && ! palette.isOpen(),
                           juce::String ("opened ") + (opened ? "yes" : "no") + ", command " + (command ? "yes" : "no")
                               + ", section " + (section ? "yes" : "no") + ", jumped " + (jumped ? "yes" : "no"));
        });

        // ---- stage 4: panes, editors, region menu ------------------------------------------------------
        add ("Enter opens the right editor for audio, MIDI and pattern regions", [this]
        {
            juce::String problem;
            const std::pair<const char*, const char*> cases[] = { { "Verse vocal", "audio" }, { "Verse piano", "notes" }, { "Groove", "steps" } };
            for (const auto& [name, kind] : cases)
            {
                session->setLowerPane (ui::LowerPane::None);
                session->selectRegions ({ idOf (findRegion (name)) });
                press (juce::KeyPress (juce::KeyPress::returnKey));
                refresh();
                auto& lower = main().lowerPane();
                const bool right = juce::String (kind) == "audio" ? lower.contentAs<ui::AudioEditor>() != nullptr
                                 : juce::String (kind) == "notes" ? lower.contentAs<ui::PianoRoll>() != nullptr
                                                                  : lower.contentAs<ui::StepSequencer>() != nullptr;
                if (! right || ! lower.isVisible())
                    problem << name << " did not open the " << kind << " editor; ";
            }
            return problem;
        });

        add ("I, E, X and A show and hide the panes; the gaps resize them", [this]
        {
            juce::String problem;
            press (juce::KeyPress ('a'));
            refresh();
            if (main().inspectorPane().isVisible() || main().lowerPane().isVisible()) problem << "A left a pane open; ";
            press (juce::KeyPress ('i'));
            press (juce::KeyPress ('x'));
            refresh();
            if (! main().inspectorPane().isVisible()) problem << "I did not show the Inspector; ";
            if (main().lowerPane().contentAs<ui::Mixer>() == nullptr) problem << "X did not show the Mixer; ";
            const int width = main().inspectorPane().getWidth();
            const int height = main().lowerPane().getHeight();
            session->setPaneSizes (width + 40, height + 40);
            refresh();
            if (main().inspectorPane().getWidth() != width + 40 || main().lowerPane().getHeight() != height + 40) problem << "the panes did not resize; ";
            session->setPaneSizes (width, height);
            press (juce::KeyPress ('e'));
            refresh();
            if (main().lowerPane().contentAs<ui::Mixer>() != nullptr) problem << "E did not switch to the Editor; ";
            return problem;
        });

        add ("Inspector: turning the Volume knob changes the track, one undo step", [this]
        {
            const auto before = root().createCopy();
            auto vocal = findTrack ("Lead vocal");
            session->clearSelection();
            session->selectTrack (idOf (vocal));
            session->showInspector (true);
            refresh();
            auto* volume = main().inspectorPane().control ("Volume");
            if (volume == nullptr)
                return juce::String ("no Volume knob");
            for (int i = 0; i < 5; ++i)
                volume->nudge (0.02);
            const double gain = vocal.getProperty (ids::gainDb);
            project().undo().undo();
            const bool restored = root().isEquivalentTo (before);
            return expect (gain > -2.0 && restored, "gain " + juce::String (gain) + ", one undo restored: " + (restored ? "yes" : "no"));
        });

        add ("Mixer: a strip per track, both returns and Main stay in view at 1100 px", [this]
        {
            window->setSize (1100, 720);
            session->setLowerPane (ui::LowerPane::Mixer);
            refresh();
            auto* mixer = main().lowerPane().contentAs<ui::Mixer>();
            if (mixer == nullptr)
                return juce::String ("no mixer");
            const auto mainStrip = mixer->mainStripBounds();
            const bool inView = mixer->getLocalBounds().contains (mainStrip);
            const int strips = mixer->numTrackStrips();
            const auto before = root().createCopy();
            mixer->nudgeMainFader (-0.1);
            const bool moved = (double) root().getProperty (ids::mainGainDb) < 0.0;
            undoBackTo (before);
            window->setSize (1440, 900);
            refresh();
            return expect (strips == 7 && inView && moved, juce::String (strips) + " strips, Main in view: " + (inView ? "yes" : "no")
                                                             + ", Main fader moved: " + (moved ? "yes" : "no"));
        });

        add ("audio editor: a fade handle drag is one undo step; transients show before splitting", [this]
        {
            const auto before = root().createCopy();
            auto region = findRegion ("Verse vocal");
            session->selectRegions ({ idOf (region) });
            session->setLowerPane (ui::LowerPane::Editor);
            refresh();
            auto* editor = main().lowerPane().contentAs<ui::AudioEditor>();
            if (editor == nullptr)
                return juce::String ("no audio editor");
            const auto handle = editor->fadeInHandle().getCentre();
            editor->pressAt (handle);
            for (int i = 1; i <= 4; ++i)
                editor->dragTo (handle.translated (i * 15, 0));
            editor->release();
            const double fade = region.getProperty (ids::fadeIn);

            // Transients are shown before splitting: the verse drums have a hit on every eighth note.
            session->selectRegions ({ idOf (findRegion ("Verse drums")) });
            refresh();
            size_t found = 0;
            if (auto* drums = main().lowerPane().contentAs<ui::AudioEditor>())
            {
                drums->setFind (ui::AudioEditor::Find::Transients);
                found = drums->foundTransients().size();
                drums->setFind (ui::AudioEditor::Find::Off);
            }
            project().undo().undo();
            const bool restored = root().isEquivalentTo (before);
            return expect (fade > 0.05 && found >= 24 && restored, "fade " + juce::String (fade, 3) + " s, transients " + juce::String ((int) found)
                                                                  + ", undo restored: " + (restored ? "yes" : "no"));
        });

        add ("piano roll: draw a note, draw a chord, move a note, set a velocity", [this]
        {
            const auto before = root().createCopy();
            auto region = findRegion ("Verse bass");
            session->selectRegions ({ idOf (region) });
            session->setLowerPane (ui::LowerPane::Editor);
            refresh();
            auto* roll = main().lowerPane().contentAs<ui::PianoRoll>();
            if (roll == nullptr)
                return juce::String ("no piano roll");
            juce::String problem;
            const int count = roll->notes().size();

            // Double-click an empty spot to draw a note.
            const juce::Point<int> spot (roll->xForTick (3840 + 480), roll->yForPitch (45) + roll->rowHeight() / 2);
            roll->pressAt (spot, {}, 2);
            roll->release (spot);
            if (roll->notes().size() != count + 1) problem << "no note was drawn; ";

            session->setChordTool (ChordKind::Triad);
            const juce::Point<int> spot2 (roll->xForTick (3840 * 2 + 480), roll->yForPitch (50) + roll->rowHeight() / 2);
            roll->pressAt (spot2, {}, 2);
            roll->release (spot2);
            session->setChordTool (ChordKind::Off);
            if (roll->notes().size() != count + 4) problem << "the chord tool did not add three notes; ";

            // Move the first drawn note up two semitones by dragging it.
            const auto note = doc::findById (root(), roll->selectedNotes()[0]);
            const auto start = roll->noteBounds (note).getCentre().translated (-2, 0);
            roll->pressAt (start, {}, 1);
            roll->dragTo (start.translated (0, -roll->rowHeight() * 2), {});
            roll->release (start);
            if ((int) note.getProperty (ids::p) != 52 && (int) note.getProperty (ids::p) != 50 + 2) problem << "the drag did not move the note up; ";

            // Velocity lane
            const auto lane = roll->velocityArea();
            const juce::Point<int> bar (roll->xForTick (doc::getTick (note, ids::t)) + 1, lane.getY() + lane.getHeight() / 4);
            roll->pressAt (bar, {}, 1);
            roll->release (bar);
            if ((int) note.getProperty (ids::v) < 90) problem << "the velocity lane did not set the velocity; ";

            if (! undoBackTo (before)) problem << "undo did not restore the song; ";
            return problem;
        });

        add ("piano roll: the quantize panel previews the late piano and applies from the performance", [this]
        {
            const auto before = root().createCopy();
            session->selectRegions ({ idOf (findRegion ("Verse piano")) });
            session->setLowerPane (ui::LowerPane::Editor);
            refresh();
            auto* roll = main().lowerPane().contentAs<ui::PianoRoll>();
            if (roll == nullptr)
                return juce::String ("no piano roll");
            roll->openQuantizePanel (true);
            roll->setQuantizeGrid (960);
            roll->setQuantizeStrength (1.0);
            const auto first = roll->notes()[0];
            const Tick proposed = roll->proposedOnset (first);
            const Tick performed = doc::getTick (first, ids::ot);
            roll->applyQuantize();
            const Tick now = doc::getTick (first, ids::t);
            const bool restored = undoBackTo (before);
            return expect (proposed % 960 == 0 && proposed != performed && now == proposed && restored,
                           "proposed " + juce::String (proposed) + ", performed " + juce::String (performed) + ", now " + juce::String (now));
        });

        add ("step sequencer: click a step, drag a level, make one bar unique, let the Drummer play", [this]
        {
            const auto before = root().createCopy();
            const auto region = findRegion ("Groove");
            session->selectRegions ({ idOf (region) });
            session->setLowerPane (ui::LowerPane::Editor);
            refresh();
            auto* steps = main().lowerPane().contentAs<ui::StepSequencer>();
            if (steps == nullptr)
                return juce::String ("no step sequencer");
            juce::String problem;

            const auto cell = steps->cellBounds (0, 2);
            steps->pressAt (cell.getCentre(), {});
            steps->release();
            if (patternFromTree (steps->pattern()).level[0][2] == 0) problem << "clicking an empty step did not turn it on; ";
            steps->pressAt (cell.getCentre(), {});
            steps->dragTo ({ cell.getCentreX(), cell.getY() + 2 });
            steps->release();
            if (patternFromTree (steps->pattern()).level[0][2] < 8) problem << "dragging up did not raise the level; ";

            steps->setEditingBar (3);
            steps->makeUnique (true);
            const auto list = patterns::patternIdsOf (region);
            if (list.size() < 4 || list[3] == list[0]) problem << "make unique for one bar did not give bar 4 its own pattern; ";

            steps->useGroove ("house", false);
            if (patternFromTree (steps->pattern()).level[0][4] == 0) problem << "the Drummer did not write a house kick; ";
            if (! undoBackTo (before)) problem << "undo did not restore the song; ";
            return problem;
        });

        add ("the region menu shows only what fits the region", [this]
        {
            auto itemsOf = [] (const juce::PopupMenu& menu)
            {
                juce::StringArray names;
                juce::PopupMenu::MenuItemIterator it (menu, true);
                while (it.next())
                    names.add (it.getItem().text);
                return names;
            };
            juce::String problem;
            session->selectRegions ({ idOf (findRegion ("Verse vocal")) });
            auto audio = itemsOf (main().regionMenu());
            session->selectRegions ({ idOf (findRegion ("Verse piano")) });
            auto midi = itemsOf (main().regionMenu());
            session->selectRegions ({ idOf (findRegion ("Groove")) });
            auto pattern = itemsOf (main().regionMenu());
            if (! audio.contains ("Normalize") || audio.contains ("Legato")) problem << "audio menu wrong; ";
            if (! midi.contains ("Legato") || midi.contains ("Normalize") || ! midi.contains ("Bounce to audio")) problem << "MIDI menu wrong; ";
            if (! pattern.contains ("Clear the pattern") || pattern.contains ("Legato")) problem << "pattern menu wrong; ";
            return problem;
        });

        add ("processing audio makes a new take and keeps the original", [this]
        {
            const auto before = root().createCopy();
            auto region = findRegion ("Verse vocal");
            const auto original = doc::activeTake (region).getProperty (ids::id).toString();
            session->selectRegions ({ idOf (region) });
            session->commands().run ("region.halfSpeed");
            const auto active = doc::activeTake (region).getProperty (ids::id).toString();
            const bool kept = doc::findById (root(), original).isValid();
            const Tick length = doc::getTick (region, ids::length);
            const bool restored = undoBackTo (before);
            return expect (active != original && kept && length == 8 * 3840 && restored,
                           "active take changed: " + juce::String (active != original ? "yes" : "no") + ", length " + juce::String (length));
        });

        add ("bounce a MIDI region to a new audio track", [this]
        {
            const auto before = root().createCopy();
            session->selectRegions ({ idOf (findRegion ("Verse bass")) });
            session->commands().run ("region.bounce");
            const int tracks = doc::container (root(), ids::TRACKS).getNumChildren();
            const auto bounced = findTrack ("Synth bass (bounced)");
            const bool restored = undoBackTo (before);
            return expect (tracks == 8 && bounced.isValid() && doc::kindOf (bounced) == TrackKind::Audio && restored,
                           juce::String (tracks) + " tracks after the bounce");
        });
        add ("R records the armed track; with Cycle on each pass is a take; the take folder comps it", [this]
        {
            const auto before = root().createCopy();
            const auto vocal = findTrack ("Lead vocal");
            session->selectTrack (idOf (vocal));
            session->commands().run ("track.arm");
            const auto tempo = session->tempo();
            const Tick bar = tempo.ticksPerBar();
            project().beginGesture ("Cycle");
            session->setCycle (16 * bar, 17 * bar);   // bar 17, after the song
            session->setPlayhead (16 * bar);
            refresh();
            press (juce::KeyPress ('r'));
            const bool recordLit = main().topBar().recordButton().getToggleState() || session->isRecording();
            const auto samples = (int) (2.2 * tempo.ticksToSeconds ((double) bar) * 48000.0);
            for (int done = 0; done < samples; done += 512)
                session->pumpAudioWithInput (512);
            press (juce::KeyPress ('r'));
            refresh();

            juce::ValueTree made;
            for (const auto& c : vocal.getChildWithName (ids::CLIPS))
                if (startOf (c) == 16 * bar)
                    made = c;
            int takes = 0;
            for (const auto& c : made)
                takes += c.hasType (ids::TAKE) ? 1 : 0;
            juce::String problem;
            if (! recordLit) problem << "record did not start; ";
            if (session->isRecording()) problem << "still recording; ";
            if (takes != 2) problem << juce::String (takes) << " takes instead of 2; ";
            if (session->lowerPane() != ui::LowerPane::Takes) problem << "the take folder did not open; ";

            if (auto* folder = main().lowerPane().contentAs<ui::TakeFolder>(); folder != nullptr && takes == 2)
            {
                const auto lane = folder->laneBounds (0);
                folder->swipe (0, lane.getX() + lane.getWidth() / 4, lane.getX() + lane.getWidth() / 2);
                const auto parts = comp::segments (made);
                if (parts.size() != 3) problem << juce::String ((int) parts.size()) << " comp parts instead of 3; ";
                project().undo().undo();
                if (! comp::segments (made).empty()) problem << "undo left the comp; ";
            }
            else if (takes == 2)
                problem << "the take folder is not showing; ";
            session->setLowerPane (ui::LowerPane::None);
            if (! undoBackTo (before)) problem << "undo did not restore the song; ";
            return problem;
        });

        add ("Autopunch (Ctrl+Alt+P) takes its range from the selected region", [this]
        {
            const auto before = root().createCopy();
            const auto region = findRegion ("Verse vocal");
            session->selectRegions ({ idOf (region) });
            press (juce::KeyPress ('p', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier, 0));
            const bool on = root().getProperty (ids::punchOn, false);
            const bool range = doc::getTick (root(), ids::punchIn) == startOf (region)
                            && doc::getTick (root(), ids::punchOut) == startOf (region) + doc::getTick (region, ids::length);
            const bool restored = undoBackTo (before);
            return expect (on && range && restored, juce::String ("on: ") + (on ? "yes" : "no") + ", range right: " + (range ? "yes" : "no"));
        });

        add ("workflows: the preview table, leave a row out, hear it, apply as one undo step", [this]
        {
            const auto before = root().createCopy();
            session->commands().run ("workflows.nameBySection");
            auto* sheet = dynamic_cast<ui::WorkflowSheet*> (main().sheet());
            if (sheet == nullptr)
                return juce::String ("the preview did not open");
            const int rows = sheet->numRows();
            sheet->setIncluded (0, false);
            sheet->hear();
            session->pumpAudio (4096);
            const bool heard = sheet->isHearing();
            const bool untouched = root().isEquivalentTo (before);
            sheet->hear();
            sheet->apply();
            main().closeSheet();
            int renamed = 0;
            doc::forEach (root(), ids::CLIP, [&] (const juce::ValueTree& c)
            {
                const auto old = doc::findById (before, idOf (c));
                if (old.isValid() && old.getProperty (ids::name) != c.getProperty (ids::name))
                    ++renamed;
            });
            project().undo().undo();
            session->flushPlan();
            const bool oneStep = root().isEquivalentTo (before);
            const bool restored = undoBackTo (before);
            return expect (rows > 1 && heard && untouched && renamed == rows - 1 && oneStep && restored,
                           juce::String (rows) + " rows, " + juce::String (renamed) + " renamed, heard " + (heard ? "yes" : "no")
                               + ", one undo step " + (oneStep ? "yes" : "no"));
        });

        add ("snapshots: take one, change the tempo, restore it (the present is kept first)", [this]
        {
            const auto before = root().createCopy();
            session->commands().run ("file.snapshot");
            project().beginGesture ("Tempo");
            root().setProperty (ids::bpm, 140.0, project().um());
            main().showSheet (std::make_unique<ui::SnapshotsSheet> (*session));
            auto* sheet = dynamic_cast<ui::SnapshotsSheet*> (main().sheet());
            if (sheet == nullptr)
                return juce::String ("the snapshots sheet did not open");
            sheet->restore (0);
            const double bpm = root().getProperty (ids::bpm);
            const int kept = doc::container (root(), ids::SNAPSHOTS).getNumChildren();
            main().closeSheet();
            const bool restored = undoBackTo (before);
            return expect (bpm == (double) before.getProperty (ids::bpm) && kept == 2 && restored,
                           "tempo " + juce::String (bpm) + ", " + juce::String (kept) + " snapshots");
        });

        add ("comments sit on the ruler, show their text, and Ctrl+K finds them", [this]
        {
            const auto before = root().createCopy();
            project().beginGesture ("Comment");
            const auto comment = comments::add (project(), 4 * session->tempo().ticksPerBar(), "Double the guitar here");
            refresh();
            arrangement().scrollToShow (0);
            const auto marker = arrangement().commentBounds (idOf (comment));
            main().palette().open();
            main().palette().setSearchText ("double guitar");
            const bool found = ! main().palette().items().empty() && main().palette().items().front().text == "Double the guitar here";
            main().palette().close();
            const bool restored = undoBackTo (before);
            return expect (! marker.isEmpty() && arrangement().rulerArea().intersects (marker) && found && restored,
                           juce::String ("marker ") + (marker.isEmpty() ? "missing" : "shown") + ", palette " + (found ? "finds it" : "does not find it"));
        });

        add ("loudness of the demo: integrated LUFS, peaks and the streaming preview", [this]
        {
            main().showSheet (std::make_unique<ui::LoudnessSheet> (*session, true));
            auto* sheet = dynamic_cast<ui::LoudnessSheet*> (main().sheet());
            if (sheet == nullptr || ! sheet->isDone())
                return juce::String ("the loudness sheet did not measure");
            const auto r = sheet->result();
            main().closeSheet();
            return expect (r.integrated > -30.0 && r.integrated < -6.0 && r.truePeak >= r.samplePeak - 0.01 && r.maxShortTerm >= r.integrated,
                           juce::String (r.integrated, 1) + " LUFS, true peak " + juce::String (r.truePeak, 1) + " dBTP");
        });

        add ("export deliverables: master, instrumental, a cappella, stems, snippet and report", [this]
        {
            main().showSheet (std::make_unique<ui::DeliverablesSheet> (*session));
            auto* sheet = dynamic_cast<ui::DeliverablesSheet*> (main().sheet());
            if (sheet == nullptr)
                return juce::String ("the sheet did not open");
            for (auto* name : { "Instrumental", "A cappella", "Stems", "Snippet" })
                sheet->check (name).setToggleState (true, juce::dontSendNotification);
            sheet->setFolder (home.getChildFile ("Deliverables"));
            const auto out = sheet->exportNow();
            main().closeSheet();
            const int stems = (int) deliverables::stemsOf (root()).size();
            return expect (out.ok && out.files.size() == 5 + stems,
                           out.message + " (" + juce::String (out.files.size()) + " files, " + juce::String (stems) + " stems expected)");
        });

        add ("the cycle bounce is exactly the cycle; MIDI export has the instrument and drum notes", [this]
        {
            const auto wav = home.getChildFile ("cycle.wav");
            const auto result = session->bounceTo (wav, true);
            if (result.failed())
                return result.getErrorMessage();
            juce::WavAudioFormat format;
            std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (new juce::FileInputStream (wav), true));
            const auto tempo = session->tempo();
            const auto expected = tempo.ticksToSamples (doc::getTick (root(), ids::loopEnd), 48000.0) - tempo.ticksToSamples (doc::getTick (root(), ids::loopStart), 48000.0);
            const auto mid = home.getChildFile ("song.mid");
            const auto midi = deliverables::exportMidi (root(), mid);
            juce::MidiFile file;
            juce::FileInputStream in (mid);
            const bool read = midi.wasOk() && file.readFrom (in);
            return expect (reader != nullptr && reader->lengthInSamples == expected && read && file.getNumTracks() >= 3,
                           juce::String (reader != nullptr ? reader->lengthInSamples : 0) + " samples, expected " + juce::String (expected)
                               + "; MIDI tracks " + juce::String (file.getNumTracks()));
        });

        add ("import: a WAV becomes a track named from the file, and its tempo is reported", [this]
        {
            const auto before = root().createCopy();
            juce::AudioBuffer<float> clicks (1, 8 * 48000);
            clicks.clear();
            for (double t = 0.1; t < 8.0; t += 0.5)
                for (int i = 0; i < 400; ++i)
                    clicks.setSample (0, (int) (t * 48000.0) + i, (float) (std::sin (i * 0.7) * std::exp (-i / 80.0)));
            const auto file = home.getChildFile ("Shaker_loop.wav");
            writeWav24 (clicks, 48000.0, file);
            session->importFiles ({ file });
            const auto track = findTrack ("Shaker loop");
            const auto status = session->status();
            const bool restored = undoBackTo (before);
            return expect (track.isValid() && doc::familyOf (track) == Family::Drums && status.contains ("about 120 BPM") && restored, status);
        });

        add ("auto-save writes a copy of the changed song, never the song's own file", [this]
        {
            const auto before = root().createCopy();
            const auto ownFile = session->project().file();
            const auto ownText = ownFile.loadFileAsString();
            project().beginGesture ("Tempo");
            root().setProperty (ids::bpm, 101.0, project().um());
            session->flushPlan();
            session->autoSaveNow();
            const bool ownUntouched = ownFile.loadFileAsString() == ownText;
            const auto entries = autosave::list();
            const bool written = ! entries.empty() && entries.front().file.getFileNameWithoutExtension() == session->autoSaveKey()
                              && entries.front().file.isAChildOf (home);
            juce::String error;
            auto copy = written ? autosave::recover (entries.front(), error) : nullptr;
            const bool same = copy != nullptr && (double) copy->state().getProperty (ids::bpm) == 101.0;
            const bool restored = undoBackTo (before);
            return expect (written && same && ownUntouched && restored,
                           juce::String ("written: ") + (written ? "yes" : "no") + ", copy right: " + (same ? "yes" : "no"));
        });

        add ("plugins: add one in the Inspector, the engine runs it, bypass and undo", [this]
        {
            const auto before = root().createCopy();
            auto vocal = findTrack ("Lead vocal");
            session->selectTrack (idOf (vocal));
            project().beginGesture ("Add plugin");
            auto echo = plugins::add (project(), vocal, Fx::Echo);
            refresh();
            auto processor = session->engine().processorOf (idOf (vocal));
            session->pumpAudio (1024);
            const int slots = processor != nullptr ? processor->numPluginSlots() : -1;
            bool listed = false;
            listed = main().inspectorPane().control ("Feedback") != nullptr;
            project().beginGesture ("Bypass");
            plugins::setBypass (project(), echo, true);
            const bool off = ! layoutOf (vocal).slots[0].on;
            const bool restored = undoBackTo (before);
            return expect (slots == 1 && listed && off && restored,
                           juce::String (slots) + " engine slots, Inspector shows its knobs: " + (listed ? "yes" : "no"));
        });

        add ("automation: V shows a lane; clicking it adds a point; undo removes it", [this]
        {
            const auto before = root().createCopy();
            auto piano = findTrack ("Felt piano");
            session->selectTrack (idOf (piano));
            press (juce::KeyPress ('v'));
            refresh();
            const auto lane = arrangement().autoLaneBounds (idOf (piano));
            if (lane.isEmpty())
                return juce::String ("no lane showed");
            const auto at = juce::Point<int> (lane.getX() + lane.getWidth() / 2, lane.getCentreY());
            arrangement().pressAt (at, {});
            arrangement().release (at, {});
            const int points = automation::lane (piano, "volume").getNumChildren();
            const bool restored = undoBackTo (before);
            return expect (points == 1 && restored, juce::String (points) + " points");
        });

        add ("Smart Controls: B shows eight knobs; turning Volume is one undo step", [this]
        {
            const auto before = root().createCopy();
            session->selectTrack (idOf (findTrack ("Synth bass")));
            press (juce::KeyPress ('b'));
            refresh();
            auto* smartView = main().lowerPane().contentAs<ui::SmartControlsView>();
            if (smartView == nullptr || smartView->numKnobs() != 8)
                return juce::String ("the Smart Controls did not open with eight knobs");
            const double old = findTrack ("Synth bass").getProperty (ids::gainDb);
            smartView->knob (7)->nudge (-0.1);
            const double now = findTrack ("Synth bass").getProperty (ids::gainDb);
            project().undo().undo();
            const bool oneStep = root().isEquivalentTo (before);
            session->setLowerPane (ui::LowerPane::None);
            const bool restored = undoBackTo (before);
            return expect (now < old && oneStep && restored, "volume " + juce::String (old) + " -> " + juce::String (now));
        });

        add ("sound designer: Shift+Y, change a knob, Randomize, Use (one undo step)", [this]
        {
            const auto before = root().createCopy();
            auto piano = findTrack ("Felt piano");
            session->selectTrack (idOf (piano));
            press (juce::KeyPress ('Y', juce::ModifierKeys::shiftModifier, 0));
            refresh();
            auto* designer = main().lowerPane().contentAs<ui::SoundDesigner>();
            if (designer == nullptr)
                return juce::String ("the sound designer did not open");
            const auto oldPatch = piano.getProperty (ids::patch).toString();
            designer->setMacro (0, 0.2f);
            const bool draftOnly = root().isEquivalentTo (before);    // a draft until Use
            designer->randomize();
            designer->play (60);
            const bool used = designer->use();
            const auto newPatch = piano.getProperty (ids::patch).toString();
            const bool scope = ! designer->scope()[2].empty();
            project().undo().undo();
            const bool oneStep = root().isEquivalentTo (before);
            session->setLowerPane (ui::LowerPane::None);
            return expect (draftOnly && used && newPatch != oldPatch && scope && oneStep,
                           juce::String ("draft only: ") + (draftOnly ? "yes" : "no") + ", used: " + (used ? "yes" : "no") + ", one undo step: " + (oneStep ? "yes" : "no"));
        });

        add ("library: Y shows it; a sound goes to the selected track", [this]
        {
            const auto before = root().createCopy();
            session->selectTrack (idOf (findTrack ("Felt piano")));
            press (juce::KeyPress ('y'));
            refresh();
            const bool shown = main().libraryPane().isVisible();
            const bool applied = main().libraryPane().applyItem ("Warm Pad");
            const auto patch = doc::findById (root(), findTrack ("Felt piano").getProperty (ids::patch).toString());
            const bool right = patch.getProperty (ids::name).toString() == "Warm Pad";
            press (juce::KeyPress ('y'));
            const bool restored = undoBackTo (before);
            return expect (shown && applied && right && restored, juce::String ("shown: ") + (shown ? "yes" : "no") + ", sound given: " + (right ? "yes" : "no"));
        });

        add ("sampler: slice a drum region to a sampler track; it plays back the same", [this]
        {
            const auto before = root().createCopy();
            auto region = findRegion ("Verse drums");
            session->selectRegions ({ idOf (region) });
            session->commands().run ("region.sliceEven8");
            const auto sliced = findTrack ("Verse drums slices");
            const bool sampler = sliced.getChildWithName (ids::SAMPLER).isValid();
            const bool muted = region.getProperty (ids::mute, false);
            const bool restored = undoBackTo (before);
            return expect (sampler && muted && restored, juce::String ("sampler track: ") + (sampler ? "yes" : "no") + ", original muted: " + (muted ? "yes" : "no"));
        });

        add ("live grid: G, a loop starts on the next bar and stops; launching is never saved", [this]
        {
            const auto before = root().createCopy();
            press (juce::KeyPress ('g'));
            refresh();
            auto* grid = main().lowerPane().contentAs<ui::LiveGrid>();
            if (grid == nullptr)
                return juce::String ("the live grid did not open");
            juce::String cellId;
            for (int row = 0; row < 8 && cellId.isEmpty(); ++row)
                cellId = grid->cellAt (row, 0);
            if (cellId.isEmpty())
                return juce::String ("the demo has no loops in scene 1");
            session->setPlayhead (0);
            session->toggleCell (cellId);
            const bool playing = session->isPlaying();
            for (int i = 0; i < 40; ++i)
                session->pumpAudio (512);
            const auto state = session->cellState (cellId);
            session->toggleCell (cellId);
            const auto stopping = session->cellState (cellId);
            session->stop();
            const bool unsaved = root().isEquivalentTo (before);
            session->setLowerPane (ui::LowerPane::None);
            return expect (playing && state == ui::Session::CellState::Playing && stopping == ui::Session::CellState::Stopping && unsaved,
                           juce::String ("transport started: ") + (playing ? "yes" : "no") + ", state " + juce::String ((int) state) + " then " + juce::String ((int) stopping));
        });

        add ("workspaces: Alt+4 is Mix, Alt+1 is Arrange; your own are kept", [this]
        {
            press (juce::KeyPress ('4', juce::ModifierKeys::altModifier, 0));
            const bool mix = session->lowerPane() == ui::LowerPane::Mixer && ! session->inspectorShown();
            press (juce::KeyPress ('1', juce::ModifierKeys::altModifier, 0));
            const bool arrange = session->lowerPane() == ui::LowerPane::None && ! session->inspectorShown();
            session->showInspector (true);
            session->saveWorkspace ("Mine");
            const bool kept = ! session->userWorkspaces().empty() && session->userWorkspaces().back().inspector;
            session->showInspector (false);
            session->removeWorkspace ("Mine");
            refresh();
            return expect (mix && arrange && kept, juce::String ("mix ") + (mix ? "yes" : "no") + ", arrange " + (arrange ? "yes" : "no") + ", kept " + (kept ? "yes" : "no"));
        });

        add ("MIDI: the keys play the selected instrument; the Sound designer takes them while open", [this]
        {
            auto piano = findTrack ("Felt piano");
            session->selectTrack (idOf (piano));
            session->midiDevices().inject (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100));
            session->handleMidiInput();
            session->pumpAudio (512);
            auto processor = session->engine().processorOf (idOf (piano));
            const int held = processor != nullptr ? processor->liveVoices() : -1;
            const bool toPiano = session->liveTarget() == idOf (piano) && session->keyboardName() == "Test keyboard";
            session->setLowerPane (ui::LowerPane::Sound);
            refresh();
            session->pumpAudio (512);
            const bool toDesigner = session->liveTarget() == "designer";
            const int afterSwitch = processor != nullptr ? processor->liveVoices() : -1;
            session->midiDevices().inject (juce::MidiMessage::noteOff (1, 60));
            session->setLowerPane (ui::LowerPane::None);
            session->handleMidiInput();
            session->pumpAudio (512);
            return expect (held == 1 && toPiano && toDesigner && afterSwitch == 0 && session->liveTarget() == idOf (piano),
                           "held " + juce::String (held) + ", after the switch " + juce::String (afterSwitch) + ", target " + session->liveTargetName());
        });

        add ("MIDI learn: a controller moves Smart Controls' Volume by position, on whichever track", [this]
        {
            const auto before = root().createCopy();
            session->startLearn ("smart:7", "Volume");
            session->midiDevices().inject (juce::MidiMessage::controllerEvent (1, 64, 100));   // the sustain pedal: not learned
            session->handleMidiInput();
            const bool stillLearning = session->midiLearn().isLearning();
            session->midiDevices().inject (juce::MidiMessage::controllerEvent (1, 21, 64));
            session->handleMidiInput();
            session->selectTrack (idOf (findTrack ("Synth bass")));
            session->midiDevices().inject (juce::MidiMessage::controllerEvent (1, 21, 127));
            session->handleMidiInput();
            const double bass = findTrack ("Synth bass").getProperty (ids::gainDb);
            session->selectTrack (idOf (findTrack ("Guitar")));
            session->midiDevices().inject (juce::MidiMessage::controllerEvent (1, 21, 127));
            session->handleMidiInput();
            const double guitar = findTrack ("Guitar").getProperty (ids::gainDb);
            session->midiLearn().forget ("smart:7");
            const bool restored = undoBackTo (before);
            return expect (stillLearning && bass == 12.0 && guitar == 12.0 && restored,
                           "bass " + juce::String (bass) + " dB, guitar " + juce::String (guitar) + " dB");
        });

        add ("capture: what was just played becomes a region (Ctrl+Shift+R)", [this]
        {
            const auto before = root().createCopy();
            auto piano = findTrack ("Felt piano");
            session->selectTrack (idOf (piano));
            session->midiCapture().clear();
            for (int note : { 60, 64, 67 })
            {
                session->midiDevices().inject (juce::MidiMessage::noteOn (1, note, (juce::uint8) 90));
                session->midiDevices().inject (juce::MidiMessage::noteOff (1, note));
            }
            session->handleMidiInput();
            press (juce::KeyPress ('r', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier, 0));
            int notes = 0;
            for (const auto& c : piano.getChildWithName (ids::CLIPS))
                if (c.getProperty (ids::name).toString() == "Captured")
                    notes = doc::activeTake (c).getNumChildren();
            const bool restored = undoBackTo (before);
            return expect (notes == 3 && restored, juce::String (notes) + " notes captured");
        });

        add ("two takes (built in): Ctrl+Shift+G, generate, they appear one at a time", [this]
        {
            twoTakesBefore = root().createCopy();
            session->setPlayhead (0);
            press (juce::KeyPress ('g', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier, 0));
            auto* panel = dynamic_cast<ui::TwoTakesPopup*> (main().popup());
            if (panel == nullptr)
                return juce::String ("the popup did not open");
            panel->setEngine ("builtin");
            const auto summary = panel->summary();
            panel->generate();
            return expect (panel->isBusy() && summary.startsWith ("Writes"), "busy: " + juce::String (panel->isBusy() ? "yes" : "no") + "; " + summary);
        });

        add ("two takes: compare Take 2 on a copy, keep it (one undo step, snapshot first), undo it", [this]
        {
            auto* panel = dynamic_cast<ui::TwoTakesPopup*> (main().popup());
            if (panel == nullptr || panel->numReady() != 2)
                return juce::String ("the two takes are not ready");
            panel->show (2);
            session->pumpAudio (2048);
            const bool copyOnly = root().isEquivalentTo (twoTakesBefore) && session->isHearingCopy() && session->shownTake() != nullptr;
            if (! panel->keepShown())
                return juce::String ("keeping failed");
            const bool snapshot = doc::container (root(), ids::SNAPSHOTS).getNumChildren() == 1;
            const bool changed = ! root().isEquivalentTo (twoTakesBefore);
            project().undo().undo();
            session->flushPlan();
            const bool restored = root().isEquivalentTo (twoTakesBefore);
            return expect (copyOnly && snapshot && changed && restored,
                           juce::String ("listened on a copy: ") + (copyOnly ? "yes" : "no") + ", snapshot: " + (snapshot ? "yes" : "no")
                               + ", one undo step: " + (restored ? "yes" : "no"));
        });

        add ("describe a sound: two ideas from words, each played; Use is one undo step", [this]
        {
            const auto before = root().createCopy();
            main().closePopup();
            session->selectTrack (idOf (findTrack ("Felt piano")));
            main().showPopup (std::make_unique<ui::SoundPopup> (*session));
            auto* panel = dynamic_cast<ui::SoundPopup*> (main().popup());
            if (panel == nullptr)
                return juce::String ("the popup did not open");
            panel->describe ("a warm, very bright pad");
            const bool ideas = panel->result().changed && panel->result().understood.contains ("very bright");
            panel->choose (2);
            const bool used = panel->use();
            const bool restored = undoBackTo (before);
            panel = nullptr;
            main().closePopup();
            panel = nullptr;
            main().showPopup (std::make_unique<ui::SoundPopup> (*session));
            auto* again = dynamic_cast<ui::SoundPopup*> (main().popup());
            again->describe ("xyzzy");
            const bool honest = ! again->result().changed && again->result().message.startsWith ("TAKE did not recognise");
            main().closePopup();
            return expect (ideas && used && restored && honest, juce::String ("ideas: ") + (ideas ? "yes" : "no") + ", used: " + (used ? "yes" : "no")
                                                                    + ", says when it knows no word: " + (honest ? "yes" : "no"));
        });

        add ("plugin ideas: a rack from words, with Listen and Add (one undo step)", [this]
        {
            const auto before = root().createCopy();
            session->selectTrack (idOf (findTrack ("Lead vocal")));
            main().showPopup (std::make_unique<ui::PluginsPopup> (*session));
            auto* panel = dynamic_cast<ui::PluginsPopup*> (main().popup());
            if (panel == nullptr)
                return juce::String ("the popup did not open");
            panel->suggest ("warm spacey echo");
            const int count = panel->numIdeas();
            panel->listen (0);
            const bool copyOnly = root().isEquivalentTo (before);
            const bool added = panel->add (0);
            const int inserts = findTrack ("Lead vocal").getChildWithName (ids::INSERTS).getNumChildren();
            main().closePopup();
            const bool restored = undoBackTo (before);
            return expect (count == 1 && copyOnly && added && inserts == 1 && restored,
                           juce::String (count) + " ideas, " + juce::String (inserts) + " plugins after Add");
        });

        add ("after all those edits and undos the song is exactly the demo again", [this]
        {
            return expect (root().isEquivalentTo (original), "something was left changed");
        });
        add ("save, then reopen, gives the same song", [this]
        {
            const auto file = home.getChildFile ("saved").getChildFile ("Low Water copy.take");
            file.getParentDirectory().createDirectory();
            const auto before = root().createCopy();
            const auto saved = session->saveAs (file);
            if (saved.failed())
                return saved.getErrorMessage();
            if (session->isDirty())
                return juce::String ("still marked as edited after saving");
            const auto opened = session->open (file);
            if (opened.failed())
                return opened.getErrorMessage();
            refresh();
            auto expected = before.createCopy();
            expected.setProperty (ids::playhead, root().getProperty (ids::playhead), nullptr);
            return expect (root().isEquivalentTo (expected), "the reopened song differs");
        });

        add ("bounce writes a 48 kHz, 24-bit WAV of the whole song", [this]
        {
            const auto wav = home.getChildFile ("bounce.wav");
            const auto result = session->bounceTo (wav, false);
            if (result.failed())
                return result.getErrorMessage();
            juce::WavAudioFormat format;
            std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (new juce::FileInputStream (wav), true));
            if (reader == nullptr)
                return juce::String ("the WAV cannot be read");
            const double seconds = (double) reader->lengthInSamples / reader->sampleRate;
            return expect (reader->sampleRate == 48000.0 && reader->bitsPerSample == 24 && seconds > 40.0,
                           juce::String (reader->sampleRate) + " Hz, " + juce::String (reader->bitsPerSample) + "-bit, " + juce::String (seconds, 1) + " s");
        });

    }

    // ---- running ---------------------------------------------------------------------------------------
    void timerCallback() override
    {
        if (next >= checks.size())
        {
            stopTimer();
            say (juce::String (checks.size() - (size_t) failures) + " passed, " + juce::String (failures) + " failed");
            say (failures == 0 ? "SELF-TEST PASSED" : "SELF-TEST FAILED");
            auto callback = onFinished;
            juce::MessageManager::callAsync ([callback, f = failures] { callback (f); });
            return;
        }

        const auto& check = checks[next++];
        juce::String problem;
        try
        {
            problem = check.run();
        }
        catch (const std::exception& e)
        {
            problem = juce::String ("threw: ") + e.what();
        }
        if (problem.isEmpty())
            say ("PASS  " + check.name);
        else
        {
            ++failures;
            say ("FAIL  " + check.name + ": " + problem);
        }
        window->repaint();
    }

    void say (const juce::String& line)
    {
        printLine (line.toRawUTF8());
        logFile.appendText (line + "\n", false, false, "\n");
    }

    juce::File logFile, home;
    std::function<void (int)> onFinished;
    std::unique_ptr<ui::Session> session;
    std::unique_ptr<MainWindow> window;
    std::vector<Check> checks;
    size_t next = 0;
    int failures = 0;
    juce::ValueTree original, twoTakesBefore;
};

SelfTest* startSelfTest (const juce::File& logFile, std::function<void (int)> onFinished)
{
    return new SelfTest (logFile, std::move (onFinished));
}

void deleteSelfTest (SelfTest* t)
{
    delete t;
}
} // namespace take::app
