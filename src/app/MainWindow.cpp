#include "app/AppParts.h"

namespace take::app
{
MainWindow::MainWindow (ui::Session& s, bool visible)
    : juce::DocumentWindow ("TAKE", ui::Theme::get().c().canvas, juce::DocumentWindow::allButtons), session (s)
{
    setUsingNativeTitleBar (true);
    main = new ui::MainComponent (session);
    setContentOwned (main, true);
    setResizable (true, false);
    setResizeLimits (ui::MainComponent::minWidth, ui::MainComponent::minHeight, 10000, 10000);
    centreWithSize ((int) juce::jmin (1440.0f, juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.getWidth() - 60.0f),
                    (int) juce::jmin (900.0f, juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.getHeight() - 60.0f));
    session.addListener (this);
    updateTitle();
    setVisible (visible);
    if (visible)
    {
        // The limits apply to the whole window; add the native frame so the content keeps 1024 x 640.
        if (auto* peer = getPeer())
            if (const auto frame = peer->getFrameSizeIfPresent())
                setResizeLimits (ui::MainComponent::minWidth + frame->getLeftAndRight(),
                                 ui::MainComponent::minHeight + frame->getTopAndBottom(), 10000, 10000);
        main->grabKeyboardFocus();
    }
}

MainWindow::~MainWindow()
{
    session.removeListener (this);
    clearContentComponent();
}

void MainWindow::updateTitle()
{
    setName (session.title() + (session.isDirty() ? " (edited)" : "") + " - TAKE");
}

void MainWindow::closeButtonPressed()
{
    if (auto* app = juce::JUCEApplicationBase::getInstance())
        app->systemRequestedQuit();
}
} // namespace take::app
