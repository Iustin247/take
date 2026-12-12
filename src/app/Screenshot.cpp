#include "app/AppParts.h"
#include "core/Paths.h"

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
        const auto lowerArg = argAfter (args, "--lower");
        if (lowerArg == "editor") session.setLowerPane (ui::LowerPane::Editor);
        else if (lowerArg == "mixer") session.setLowerPane (ui::LowerPane::Mixer);
        else if (lowerArg == "none") session.setLowerPane (ui::LowerPane::None);
        if (const auto regionName = argAfter (args, "--region"); regionName.isNotEmpty())
        {
            doc::forEach (session.root(), ids::CLIP, [&] (const juce::ValueTree& c)
            {
                if (c.getParent().hasType (ids::CLIPS) && c.getProperty (ids::name).toString() == regionName)
                    session.selectRegions ({ c.getProperty (ids::id).toString() });
            });
        }
        main.resized();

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
