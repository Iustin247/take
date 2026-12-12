#include "app/AppParts.h"
#include "core/Paths.h"
#include "core/Automation.h"
#include "core/Comp.h"
#include "ai/Generate.h"
#include "ui/panes/Popups.h"
#include "ui/panes/SoundDesigner.h"
#include "core/FxTable.h"
#include "core/History.h"

namespace take::app
{
namespace
{
    juce::String argAfter (const juce::StringArray& args, const juce::String& flag, const juce::String& fallback = {})
    {
        const int i = args.indexOf (flag);
        return (i >= 0 && i + 1 < args.size()) ? args[i + 1].unquoted() : fallback;
    }
} // namespace

int runScreenshot (const juce::StringArray& args)
{
    const auto outPath = argAfter (args, "--screenshot");
    if (outPath.isEmpty())
    {
        printLine ("screenshot: give a file, e.g. --screenshot out.png");
        return 2;
    }
    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (outPath);

    const auto size = argAfter (args, "--size", "1280x800");
    const int width = juce::jmax (ui::MainComponent::minWidth, size.upToFirstOccurrenceOf ("x", false, true).getIntValue());
    const int height = juce::jmax (ui::MainComponent::minHeight, size.fromFirstOccurrenceOf ("x", false, true).getIntValue());
    const auto show = argAfter (args, "--show", "window");
    const auto theme = argAfter (args, "--theme", "graphite");
    const double text = argAfter (args, "--text", "1.0").getDoubleValue();

    // Never the user's settings or files.
    const auto home = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("take-screenshot", {}, false);
    home.createDirectory();
    paths::setUserDirOverride (home);

    int code = 0;
    {
        ui::Theme::get().setName (ui::Theme::themeFromKey (theme));
        ui::Theme::get().setTextScale ((float) (text > 0.0 ? text : 1.0));

        ui::Session::Options options;
        options.openAudioDevice = false;
        options.usePrefs = false;
        options.openMidi = false;
        ui::Session session (options);
        ui::MainComponent main (session);
        main.setSize (width, height);

        if (show != "empty")
        {
            const auto result = session.openDemo (home.getChildFile ("demo"));
            if (result.failed())
            {
                printLine (("screenshot: " + result.getErrorMessage()).toRawUTF8());
                code = 1;
            }
        }
        // Panes and the selected region
        if (args.contains ("--inspector"))
            session.showInspector (true);
        if (args.contains ("--library"))
            session.showLibrary (true);
        const auto lowerArg = argAfter (args, "--lower");
        if (lowerArg == "editor") session.setLowerPane (ui::LowerPane::Editor);
        else if (lowerArg == "mixer") session.setLowerPane (ui::LowerPane::Mixer);
        else if (lowerArg == "takes") session.setLowerPane (ui::LowerPane::Takes);
        else if (lowerArg == "smart") session.setLowerPane (ui::LowerPane::Smart);
        else if (lowerArg == "sound") session.setLowerPane (ui::LowerPane::Sound);
        else if (lowerArg == "grid") session.setLowerPane (ui::LowerPane::Grid);
        else if (lowerArg == "none") session.setLowerPane (ui::LowerPane::None);
        if (const auto regionName = argAfter (args, "--region"); regionName.isNotEmpty())
        {
            doc::forEach (session.root(), ids::CLIP, [&] (const juce::ValueTree& c)
            {
                if (c.getParent().hasType (ids::CLIPS) && c.getProperty (ids::name).toString() == regionName)
                    session.selectRegions ({ c.getProperty (ids::id).toString() });
            });
        }
        // Stage 5 extras: a comp on the selected region, a comment, the punch range.
        if (args.contains ("--comp") && ! session.selectedRegions().isEmpty())
        {
            auto clip = doc::findById (session.root(), session.selectedRegions()[0]);
            juce::ValueTree first;
            for (const auto& c : clip)
                if (c.hasType (ids::TAKE) && ! first.isValid())
                    first = c;
            const Tick a = doc::getTick (clip, ids::offset), len = doc::getTick (clip, ids::length);
            session.project().beginGesture();
            comp::useTake (session.project(), clip, first.getProperty (ids::id).toString(), a + len / 4, a + len / 2);
        }
        if (const auto commentText = argAfter (args, "--comment"); commentText.isNotEmpty())
            comments::add (session.project(), 4 * session.tempo().ticksPerBar(), commentText);
        // Stage 6 extras: plugins on the selected track (or a named one), and an automation lane.
        if (const auto trackName = argAfter (args, "--track"); trackName.isNotEmpty())
            for (const auto& t : doc::container (session.root(), ids::TRACKS))
                if (t.getProperty (ids::name).toString() == trackName)
                    session.selectTrack (t.getProperty (ids::id).toString());
        if (args.contains ("--plugins"))
        {
            auto track = doc::findById (session.root(), session.selectedTrack());
            plugins::add (session.project(), track, Fx::Drive);
            plugins::addRack (session.project(), track, plugins::factoryRacks()[2]);
        }
        if (args.contains ("--automation"))
        {
            auto track = doc::findById (session.root(), session.selectedTrack());
            const Tick bar = session.tempo().ticksPerBar();
            for (auto [b, v] : { std::pair { 4, -12.0 }, { 8, 0.0 }, { 12, 0.0 }, { 14, -30.0 } })
                automation::addPoint (session.project(), track, "volume", b * bar, v);
            automation::show (session.project(), track, "volume");
        }
        if (args.contains ("--grid"))
        {
            // A few loops from the demo's regions, two scenes.
            for (const auto* name : { "Groove", "Verse bass", "Verse piano", "Chorus drums", "Chorus bass", "Chorus guitar", "Chorus vocal" })
                doc::forEach (session.root(), ids::CLIP, [&] (const juce::ValueTree& c)
                {
                    if (c.getParent().hasType (ids::CLIPS) && c.getProperty (ids::name).toString() == name)
                        session.addToGrid (c.getProperty (ids::id).toString());
                });
        }
        if (args.contains ("--keyboard"))
        {
            session.midiDevices().inject (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), "Keystation 49");
            session.handleMidiInput();
        }
        if (args.contains ("--punch"))
        {
            const Tick bar = session.tempo().ticksPerBar();
            session.root().setProperty (ids::punchOn, true, nullptr);
            session.root().setProperty (ids::punchIn, (juce::int64) (9 * bar), nullptr);
            session.root().setProperty (ids::punchOut, (juce::int64) (11 * bar), nullptr);
        }
        session.flushPlan();
        main.resized();

        if (const auto page = argAfter (args, "--page"); page.isNotEmpty())
            if (auto* designer = main.lowerPane().contentAs<ui::SoundDesigner>())
                designer->setPage (page.getIntValue());

        // Sheets: --sheet workflow:<id> | snapshots | loudness | deliverables | recover
        if (const auto sheet = argAfter (args, "--sheet"); sheet.isNotEmpty())
        {
            if (sheet.startsWith ("workflow:"))
                main.showSheet (std::make_unique<ui::WorkflowSheet> (session, sheet.fromFirstOccurrenceOf (":", false, false)));
            else if (sheet == "snapshots")
            {
                snapshots::take (session.project(), "First mix");
                snapshots::take (session.project(), "Before the new chorus");
                main.showSheet (std::make_unique<ui::SnapshotsSheet> (session));
            }
            else if (sheet == "loudness")
                main.showSheet (std::make_unique<ui::LoudnessSheet> (session, true));
            else if (sheet == "deliverables")
                main.showSheet (std::make_unique<ui::DeliverablesSheet> (session));
            else if (sheet == "recover")
                main.showSheet (std::make_unique<ui::RecoverSheet> (session, [] (const autosave::Entry&) {}));
        }

        // Generating: a popup, and a take drawn over the song.
        std::optional<ai::Plan> shotPlan;
        std::optional<ai::Take> shotTake;
        if (args.contains ("--take"))
        {
            shotPlan = ai::makePlan (session.root(), {}, ai::WriteMode::NewVersion);
            shotTake = ai::compose (*shotPlan, 1);
            session.showTake (&*shotTake, &*shotPlan);
        }
        if (const auto popup = argAfter (args, "--popup"); popup.isNotEmpty())
        {
            if (popup == "takes")
                main.showPopup (std::make_unique<ui::TwoTakesPopup> (session));
            else if (popup == "sound")
            {
                main.showPopup (std::make_unique<ui::SoundPopup> (session));
                if (auto* p = dynamic_cast<ui::SoundPopup*> (main.popup()))
                    p->describe ("a warm, very bright pad");
            }
            else if (popup == "plugins")
            {
                main.showPopup (std::make_unique<ui::PluginsPopup> (session));
                if (auto* p = dynamic_cast<ui::PluginsPopup*> (main.popup()))
                    p->suggest (argAfter (args, "--query", "warm spacey echo"));
            }
        }

        if (show == "palette")
        {
            main.palette().open();
            main.palette().setSearchText (argAfter (args, "--query", ""));
        }
        main.resized();

        juce::Component* target = &main;
        if (auto* pane = main.paneNamed (show))
            target = pane;

        const auto bounds = target == &main ? main.getLocalBounds() : target->getBoundsInParent();
        const auto image = main.createComponentSnapshot (bounds, true, 1.0f);

        out.getParentDirectory().createDirectory();
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat png;
        if (! stream.openedOk() || ! png.writeImageToStream (image, stream))
        {
            printLine (("screenshot: could not write " + out.getFullPathName()).toRawUTF8());
            code = 1;
        }
        else
            printLine (("screenshot: " + out.getFullPathName() + " (" + juce::String (image.getWidth()) + "x"
                        + juce::String (image.getHeight()) + ", " + theme + ", " + show + ")").toRawUTF8());
    }

    paths::setUserDirOverride ({});
    home.deleteRecursively();
    return code;
}
} // namespace take::app
