#pragma once

#include "ui/MainComponent.h"

namespace take::app
{
void attachParentConsole();
void printLine (const char* utf8);

class MainWindow : public juce::DocumentWindow, private ui::Session::Listener
{
public:
    MainWindow (ui::Session& session, bool visible);
    ~MainWindow() override;

    ui::MainComponent& content() { return *main; }
    void closeButtonPressed() override;

private:
    void documentChanged() override { updateTitle(); }
    void documentReplaced() override { updateTitle(); }
    void updateTitle();

    ui::Session& session;
    ui::MainComponent* main = nullptr;
};

// --screenshot out.png [--size WxH] [--show window|arrangement|inspector|lower|palette|empty] [--theme graphite|ivory]
//              [--text 1.0] [--inspector] [--lower editor|mixer|none] [--region "Region name"] [--query text]
// Renders offscreen with the demo song, in temporary folders. Returns the process exit code.
int runScreenshot (const juce::StringArray& args);

// --selftest [log]: drives the real window through the demo song and prints PASS or FAIL per check.
class SelfTest;
SelfTest* startSelfTest (const juce::File& logFile, std::function<void (int failures)> onFinished);
void deleteSelfTest (SelfTest*);

struct SelfTestDeleter
{
    void operator() (SelfTest* t) const { deleteSelfTest (t); }
};
} // namespace take::app
