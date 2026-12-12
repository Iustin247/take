#pragma once

#include "engine/Deliverables.h"
#include "engine/Loudness.h"
#include "engine/Workflows.h"
#include "ui/Session.h"
#include "ui/widgets/Widgets.h"

// Sheets: cards over the window for things that need more than a menu (spec sections 6 and 7): the
// workflow preview table, snapshots, loudness, export deliverables and recovering auto-saves.
namespace take::ui
{
// A component painted by a function (tables inside viewports).
class Painted : public juce::Component
{
public:
    std::function<void (juce::Graphics&)> painter;
    void paint (juce::Graphics& g) override
    {
        if (painter)
            painter (g);
    }
};

// A box that ticks.
class CheckBox : public juce::Button
{
public:
    explicit CheckBox (const juce::String& text);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
};

// Runs work off the message thread and reports back on it. The work gets a progress function that
// returns false once the job should stop.
class BackgroundJob : private juce::Thread
{
public:
    using Work = std::function<void (const std::function<bool (double, const juce::String&)>& progress)>;
    BackgroundJob (Work work, std::function<void()> done);
    ~BackgroundJob() override;

    void start() { startThread(); }
    double progress() const noexcept { return fraction.load(); }
    juce::String what() const;

private:
    void run() override;
    Work work;
    std::function<void()> done;
    std::atomic<double> fraction { 0.0 };
    juce::CriticalSection lock;
    juce::String label;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};

class Sheet : public juce::Component, protected Session::Listener
{
public:
    Sheet (Session& session, const juce::String& title, int cardWidth);
    ~Sheet() override;

    // Called when the sheet wants to go (Esc, Close, done). The owner removes it later.
    std::function<void()> onClose;
    void close();

    juce::Rectangle<int> card() const;
    virtual int bodyHeight() const = 0;
    virtual void layout (juce::Rectangle<int> body, juce::Rectangle<int> footer) = 0;
    virtual void paintBody (juce::Graphics&, juce::Rectangle<int>) {}

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int headerHeight = 52, footerHeight = 56;

protected:
    juce::Rectangle<int> bodyArea() const;
    void relayout() { resized(); repaint(); }

    Session& session;
    juce::String title;
    int width;
    IconButton closeButton { "Close", Icon::Close };
};

// ---- Workflows: the preview table ----------------------------------------------------------------------
class WorkflowSheet : public Sheet
{
public:
    WorkflowSheet (Session& session, const juce::String& workflowId);
    ~WorkflowSheet() override;

    int numRows() const { return (int) rows.size(); }
    void setIncluded (int row, bool on);
    void hear();          // "Hear proposed": plays a changed copy, or stops it
    void apply();
    bool isHearing() const { return session.isHearingCopy(); }

    int bodyHeight() const override;
    void layout (juce::Rectangle<int> body, juce::Rectangle<int> footer) override;
    void paintBody (juce::Graphics&, juce::Rectangle<int>) override;

private:
    void transportMoved() override;
    std::vector<workflows::Row> included() const;

    workflows::Workflow workflow;
    std::vector<workflows::Row> rows;
    std::vector<std::unique_ptr<CheckBox>> checks;
    juce::Viewport viewport;
    Painted table;
    SoftButton hearButton { "Hear proposed" }, cancelButton { "Cancel" }, applyButton { "Apply", true };
};

// ---- Snapshots -------------------------------------------------------------------------------------------
class SnapshotsSheet : public Sheet
{
public:
    explicit SnapshotsSheet (Session& session);
    void takeSnapshot();
    void restore (int index);
    int numSnapshots() const;

    int bodyHeight() const override;
    void layout (juce::Rectangle<int> body, juce::Rectangle<int> footer) override;
    void paintBody (juce::Graphics&, juce::Rectangle<int>) override;

private:
    void documentChanged() override { rebuild(); }
    void rebuild();

    juce::TextEditor nameEditor;
    SoftButton takeButton { "Take snapshot", true }, doneButton { "Close" };
    struct Entry
    {
        juce::String id, name, when;
        std::unique_ptr<SoftButton> restore;
        std::unique_ptr<IconButton> remove;
    };
    std::vector<Entry> entries;
    juce::Viewport viewport;
    Painted list;
};

// ---- Loudness ---------------------------------------------------------------------------------------------
class LoudnessSheet : public Sheet, private juce::Timer
{
public:
    // runNow: measure on this thread before returning (the self-test and screenshots).
    LoudnessSheet (Session& session, bool runNow);
    ~LoudnessSheet() override;

    bool isDone() const noexcept { return done; }
    const loudness::Result& result() const noexcept { return measured; }

    int bodyHeight() const override;
    void layout (juce::Rectangle<int> body, juce::Rectangle<int> footer) override;
    void paintBody (juce::Graphics&, juce::Rectangle<int>) override;

private:
    void timerCallback() override { repaint(); }
    void finished (const loudness::Result& r);

    std::unique_ptr<BackgroundJob> job;
    loudness::Result measured;
    bool done = false;
    juce::String error;
    SoftButton saveButton { "Save report..." }, doneButton { "Close", true };
    std::unique_ptr<juce::FileChooser> chooser;
};

// ---- Export deliverables ---------------------------------------------------------------------------------
class DeliverablesSheet : public Sheet, private juce::Timer
{
public:
    explicit DeliverablesSheet (Session& session);
    ~DeliverablesSheet() override;

    deliverables::Options options() const;
    void setFolder (const juce::File& folder);
    juce::File folder() const { return target; }
    // Exports now on this thread (the self-test), or in the background (the Export button).
    deliverables::Output exportNow();
    void exportInBackground();
    bool isBusy() const { return job != nullptr && ! finishedJob; }
    CheckBox& check (const juce::String& name);

    int bodyHeight() const override;
    void layout (juce::Rectangle<int> body, juce::Rectangle<int> footer) override;
    void paintBody (juce::Graphics&, juce::Rectangle<int>) override;

private:
    void timerCallback() override { repaint(); }
    void showResult (const deliverables::Output& out);

    CheckBox master { "Master" }, instrumental { "Instrumental (no vocals)" }, acappella { "A cappella (vocals only)" },
        stems { "Stems (one file per group and track)" }, snippet { "Snippet from the chorus" }, report { "Loudness report" };
    DropdownButton snippetLength { "Snippet length" };
    int snippetSeconds = 30;
    SoftButton chooseButton { "Choose..." }, revealButton { "Show the files" }, cancelButton { "Close" }, exportButton { "Export", true };
    juce::File target;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<BackgroundJob> job;
    bool finishedJob = false;
    juce::String resultText;
};

// ---- Recover auto-saved songs ---------------------------------------------------------------------------
class RecoverSheet : public Sheet
{
public:
    // open: called with the chosen entry (the owner asks about unsaved edits first).
    RecoverSheet (Session& session, std::function<void (const autosave::Entry&)> open);
    int numEntries() const { return (int) entries.size(); }

    int bodyHeight() const override;
    void layout (juce::Rectangle<int> body, juce::Rectangle<int> footer) override;
    void paintBody (juce::Graphics&, juce::Rectangle<int>) override;

private:
    std::vector<autosave::Entry> entries;
    std::vector<std::unique_ptr<SoftButton>> openButtons;
    SoftButton doneButton { "Close", true };
};
} // namespace take::ui
