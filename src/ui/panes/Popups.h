#pragma once

#include "ai/Generate.h"
#include "ai/PluginAdvisor.h"
#include "ai/Service.h"
#include "ai/Words.h"
#include "ai/Gemini.h"
#include "ui/Session.h"
#include "ui/widgets/Widgets.h"

// The generating popups (spec section 10): small, floating, draggable and not modal.
namespace take::ui
{
class FloatingPanel : public juce::Component, protected Session::Listener
{
public:
    FloatingPanel (Session& session, const juce::String& title, int width, int height);
    ~FloatingPanel() override;

    std::function<void()> onClose;
    void close();

    // Before the first use of Gemini: what is sent, and that the key may be billed. Calls `then` on yes.
    void askGeminiConsent (bool notes, std::function<void()> then);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    static constexpr int headerHeight = 40;
    static constexpr int shadowMargin = 14;   // the panel paints its own soft shadow around the card
    juce::Rectangle<int> card() const { return getLocalBounds().reduced (shadowMargin); }

protected:
    virtual void layout (juce::Rectangle<int> body) = 0;
    virtual void paintBody (juce::Graphics&, juce::Rectangle<int>) {}
    juce::Rectangle<int> body() const { return card().reduced (14, 0).withTrimmedTop (headerHeight).withTrimmedBottom (12); }

    Session& session;
    juce::String title;
    IconButton closeButton { "Close", Icon::Close };
    juce::ComponentDragger dragger;
    juce::ThreadPool online { 1 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    // Sized by the derived class once it is built (resized() calls its layout()).
    int initialWidth, initialHeight;
};

// "Two takes": prompt, Where, Write, With; what it will write and roughly how long; takes one at a time;
// "Yours | Take 1 | Take 2"; Keep this take; Two more; Stop.
class TwoTakesPopup : public FloatingPanel, private juce::Timer
{
public:
    TwoTakesPopup (Session& session, ai::WriteMode mode = ai::WriteMode::NewVersion, ai::Role role = ai::Role::Bass);
    ~TwoTakesPopup() override;

    // ---- actions (buttons call these, and so does the self-test)
    void generate();          // two takes, one at a time
    void stop();
    void show (int which);    // 0 = yours, 1 or 2 = a take (listening plays a changed copy)
    bool keepShown();
    int numReady() const;
    bool isBusy() const noexcept { return busy; }
    const ai::Plan& plan() const noexcept { return currentPlan; }
    void setEngine (const juce::String& key);
    void setWhere (ai::Where where);

    juce::String summary() const;

private:
    void layout (juce::Rectangle<int> body) override;
    void paintBody (juce::Graphics&, juce::Rectangle<int>) override;
    void timerCallback() override { repaint(); }
    void replan();
    void startNext();
    void refreshButtons();
    juce::Rectangle<int> compareArea() const;
    void mouseUp (const juce::MouseEvent&) override;

    ai::WriteMode mode;
    ai::Role role;
    juce::String besideTrack;
    ai::Where where;
    juce::String engineKey;
    ai::Plan currentPlan;
    std::array<std::optional<ai::Take>, 2> takes;
    int shown = 0;
    bool busy = false;
    int nextNumber = 1;
    std::uint32_t seed = 1;
    double startedAt = 0.0;
    ai::Progress progress;
    juce::String message;

    juce::TextEditor prompt;
    DropdownButton whereButton { "Where" }, writeButton { "Write" }, withButton { "With" };
    SoftButton goButton { "Generate two takes", true }, keepButton { "Keep this take", true }, moreButton { "Two more" };
};

// "Describe a sound": two ideas, "Before | Idea 1 | Idea 2", each played once.
class SoundPopup : public FloatingPanel
{
public:
    explicit SoundPopup (Session& session);

    void describe (const juce::String& words);
    void setGemini (bool use);
    void choose (int which);   // 0 before, 1 or 2 an idea: plays it once
    bool use();
    const ai::words::Result& result() const noexcept { return ideas; }
    juce::String target() const { return targetId; }

private:
    void layout (juce::Rectangle<int> body) override;
    void paintBody (juce::Graphics&, juce::Rectangle<int>) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::Rectangle<int> compareArea() const;
    const Patch& chosenPatch() const;

    juce::String targetId;
    Patch before;
    ai::words::Result ideas;
    bool hasIdeas = false, useGemini = false, waiting = false;
    int chosen = 0;
    juce::TextEditor prompt;
    DropdownButton withButton { "With" };
    SoftButton goButton { "Two ideas", true }, useButton { "Use", true };
};

// "Plugin ideas": an empty prompt suggests one per track by measuring it; a prompt builds a rack.
// Each has Listen, Add and Save to My plugins.
class PluginsPopup : public FloatingPanel
{
public:
    explicit PluginsPopup (Session& session);

    void suggest (const juce::String& words);
    int numIdeas() const { return (int) ideas.size(); }
    bool add (int index);
    void listen (int index);
    const std::vector<ai::advisor::Idea>& list() const noexcept { return ideas; }

private:
    void layout (juce::Rectangle<int> body) override;
    void paintBody (juce::Graphics&, juce::Rectangle<int>) override;
    void rebuildRows();

    std::vector<ai::advisor::Idea> ideas;
    juce::String message;
    bool useGemini = false, waiting = false;
    void setGemini (bool use);
    juce::TextEditor prompt;
    DropdownButton withButton { "With" };
    SoftButton goButton { "Suggest", true };
    struct Row
    {
        std::unique_ptr<SoftButton> listen, add, save;
    };
    std::vector<Row> rows;
};
} // namespace take::ui
