#include "app/AppParts.h"

namespace take::app
{
class TakeApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "TAKE"; }
    const juce::String getApplicationVersion() override { return TAKE_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& commandLine) override
    {
        auto args = juce::StringArray::fromTokens (commandLine, true);
        args.trim();
        args.removeEmptyStrings();

        if (args.contains ("--screenshot"))
        {
            attachParentConsole();
            setApplicationReturnValue (runScreenshot (args));
            quit();
            return;
        }

        if (args.contains ("--selftest"))
        {
            attachParentConsole();
            const int i = args.indexOf ("--selftest");
            auto log = (i + 1 < args.size() && ! args[i + 1].startsWith ("--"))
                           ? juce::File::getCurrentWorkingDirectory().getChildFile (args[i + 1].unquoted())
                           : juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("take-selftest.log");
            selfTest.reset (startSelfTest (log, [this] (int failures)
            {
                setApplicationReturnValue (failures == 0 ? 0 : 1);
                quit();
            }));
            return;
        }

        session = std::make_unique<ui::Session> (ui::Session::Options {});
        window = std::make_unique<MainWindow> (*session, true);

        // A .take file given on the command line (or by double-clicking one) opens.
        for (const auto& a : args)
        {
            const juce::File file (a.unquoted());
            if (file.hasFileExtension ("take") && file.existsAsFile())
            {
                const auto result = session->open (file);
                if (result.failed())
                    session->setStatus (result.getErrorMessage());
            }
        }
    }

    void shutdown() override
    {
        selfTest.reset();
        window.reset();
        session.reset();
    }

    void systemRequestedQuit() override
    {
        if (window != nullptr)
            window->content().confirmDiscard ([] { juce::JUCEApplicationBase::quit(); });
        else
            quit();
    }

    void anotherInstanceStarted (const juce::String&) override {}

private:
    std::unique_ptr<ui::Session> session;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<SelfTest, SelfTestDeleter> selfTest;
};
} // namespace take::app

START_JUCE_APPLICATION (take::app::TakeApplication)
