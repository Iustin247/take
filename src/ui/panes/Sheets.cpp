#include "ui/panes/Sheets.h"
#include "core/History.h"
#include "engine/OfflineRenderer.h"

namespace take::ui
{
namespace
{
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

    juce::String formatDb (double v, const juce::String& unit)
    {
        return loudness::formatLufs (v) + " " + unit;
    }
} // namespace

// ---- CheckBox ------------------------------------------------------------------------------------------

CheckBox::CheckBox (const juce::String& text) : juce::Button (text)
{
    setButtonText (text);
    setClickingTogglesState (true);
    setToggleState (true, juce::dontSendNotification);
}

void CheckBox::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const auto& c = Theme::get().c();
    auto r = getLocalBounds();
    auto box = r.removeFromLeft (r.getHeight()).toFloat().withSizeKeepingCentre (17.0f, 17.0f);
    const bool on = getToggleState();
    g.setColour (on ? c.accent : (highlighted ? c.raised.brighter (0.08f) : c.raised));
    g.fillRoundedRectangle (box, 4.0f);
    if (on)
    {
        juce::Path tick;
        tick.startNewSubPath (box.getX() + 4.0f, box.getCentreY());
        tick.lineTo (box.getX() + 7.5f, box.getBottom() - 4.5f);
        tick.lineTo (box.getRight() - 4.0f, box.getY() + 4.5f);
        g.setColour (c.ink);
        g.strokePath (tick, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (isEnabled() ? c.text : c.dim);
    g.setFont (Theme::get().control());
    g.drawFittedText (getButtonText(), r.withTrimmedLeft (6), juce::Justification::centredLeft, 1, 0.9f);
    if (hasKeyboardFocus (false))
        drawFocusRing (g, getLocalBounds().toFloat(), 5.0f);
}

// ---- BackgroundJob -------------------------------------------------------------------------------------

BackgroundJob::BackgroundJob (Work w, std::function<void()> d)
    : juce::Thread ("TAKE job"), work (std::move (w)), done (std::move (d))
{
}

BackgroundJob::~BackgroundJob()
{
    alive->store (false);
    stopThread (10000);
}

juce::String BackgroundJob::what() const
{
    const juce::ScopedLock sl (lock);
    return label;
}

void BackgroundJob::run()
{
    work ([this] (double p, const juce::String& text)
    {
        fraction.store (p);
        {
            const juce::ScopedLock sl (lock);
            label = text;
        }
        return ! threadShouldExit();
    });
    auto flag = alive;
    auto callback = done;
    juce::MessageManager::callAsync ([flag, callback]
    {
        if (flag->load() && callback)
            callback();
    });
}

// ---- Sheet ---------------------------------------------------------------------------------------------

Sheet::Sheet (Session& s, const juce::String& t, int w)
    : session (s), title (t), width (w)
{
    setTitle (t);
    setWantsKeyboardFocus (true);
    session.addListener (this);
    closeButton.setTooltip ("Close (Esc)");
    closeButton.onClick = [this] { close(); };
    addAndMakeVisible (closeButton);
}

Sheet::~Sheet()
{
    session.removeListener (this);
}

void Sheet::close()
{
    if (onClose)
        onClose();
}

juce::Rectangle<int> Sheet::card() const
{
    const int w = juce::jmin (width, getWidth() - 40);
    const int h = juce::jmin (headerHeight + bodyHeight() + footerHeight, getHeight() - 40);
    return getLocalBounds().withSizeKeepingCentre (w, h);
}

juce::Rectangle<int> Sheet::bodyArea() const
{
    return card().withTrimmedTop (headerHeight).withTrimmedBottom (footerHeight).reduced (20, 0);
}

void Sheet::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    g.fillAll (c.canvas.withAlpha (0.6f));
    const auto r = card();
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillRoundedRectangle (r.toFloat().translated (0.0f, 4.0f), Theme::paneRadius);
    g.setColour (c.panel);
    g.fillRoundedRectangle (r.toFloat(), Theme::paneRadius);
    g.setColour (c.text);
    g.setFont (Theme::get().sans (16.0f, true));
    g.drawFittedText (title, r.withHeight (headerHeight).reduced (20, 0).withTrimmedRight (36), juce::Justification::centredLeft, 1, 0.9f);
    g.setColour (c.canvas.withAlpha (0.5f));
    g.fillRect (r.getX(), r.getBottom() - footerHeight, r.getWidth(), 1);

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (bodyArea().expanded (4, 0));
    paintBody (g, bodyArea());
}

void Sheet::resized()
{
    const auto r = card();
    closeButton.setBounds (r.getRight() - 44, r.getY() + 12, 28, 28);
    layout (bodyArea(), r.withTop (r.getBottom() - footerHeight).reduced (20, 11));
}

bool Sheet::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    return true;   // keys do not reach the song while a sheet is open
}

void Sheet::mouseDown (const juce::MouseEvent& e)
{
    if (! card().contains (e.getPosition()))
        close();
}

// ---- WorkflowSheet -------------------------------------------------------------------------------------

WorkflowSheet::WorkflowSheet (Session& s, const juce::String& workflowId)
    : Sheet (s, {}, 680)
{
    for (const auto& w : workflows::all())
        if (w.id == workflowId)
            workflow = w;
    title = workflow.name;
    rows = workflows::propose (workflowId, session.project(), session.assets());

    for (size_t i = 0; i < rows.size(); ++i)
    {
        auto check = std::make_unique<CheckBox> ("");
        check->setTooltip ("Include this region");
        check->onClick = [this, i] { rows[i].included = checks[i]->getToggleState(); applyButton.setEnabled (! included().empty()); };
        table.addAndMakeVisible (*check);
        checks.push_back (std::move (check));
    }
    table.painter = [this] (juce::Graphics& g)
    {
        const auto& c = Theme::get().c();
        for (size_t i = 0; i < rows.size(); ++i)
        {
            auto r = juce::Rectangle<int> (0, (int) i * 32, table.getWidth(), 32);
            if (i % 2 == 1)
            {
                g.setColour (c.text.withAlpha (0.03f));
                g.fillRect (r);
            }
            r.removeFromLeft (34);
            const bool on = rows[i].included;
            g.setColour (on ? c.text : c.dim);
            g.setFont (Theme::get().sans (13.0f, true));
            g.drawFittedText (rows[i].regionName, r.removeFromLeft (190).reduced (0, 4), juce::Justification::centredLeft, 1, 0.9f);
            g.setFont (Theme::get().control());
            g.setColour (on ? c.text : c.dim);
            g.drawFittedText (rows[i].change, r.reduced (6, 4), juce::Justification::centredLeft, 1, 0.9f);
        }
    };
    viewport.setViewedComponent (&table, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    hearButton.setTooltip ("Play the song with these changes, without changing it");
    hearButton.onClick = [this] { hear(); };
    cancelButton.onClick = [this] { close(); };
    applyButton.setTooltip ("Make the ticked changes (one undo step)");
    applyButton.onClick = [this] { apply(); };
    applyButton.setEnabled (! rows.empty());
    hearButton.setEnabled (! rows.empty());
    for (auto* b : { &hearButton, &cancelButton, &applyButton })
        addAndMakeVisible (b);
}

WorkflowSheet::~WorkflowSheet()
{
    session.stopHearing();
}

void WorkflowSheet::setIncluded (int row, bool on)
{
    if (row < 0 || row >= (int) rows.size())
        return;
    rows[(size_t) row].included = on;
    checks[(size_t) row]->setToggleState (on, juce::dontSendNotification);
    applyButton.setEnabled (! included().empty());
    table.repaint();
}

std::vector<workflows::Row> WorkflowSheet::included() const
{
    std::vector<workflows::Row> list;
    for (const auto& r : rows)
        if (r.included)
            list.push_back (r);
    return list;
}

void WorkflowSheet::hear()
{
    if (session.isHearingCopy())
    {
        session.stopHearing();
        return;
    }
    const auto chosen = included();
    if (chosen.empty())
        return;
    Tick from = std::numeric_limits<Tick>::max();
    for (const auto& r : chosen)
        from = std::min (from, doc::getTick (doc::findById (session.root(), r.regionId), ids::start));
    session.hearCopy (workflows::previewTree (session.project(), rows), from);
}

void WorkflowSheet::apply()
{
    session.stopHearing();
    const auto result = workflows::apply (session.project(), workflow.name, rows);
    session.setStatus (workflow.name + ": " + result.message);
    close();
}

void WorkflowSheet::transportMoved()
{
    hearButton.setButtonText (session.isHearingCopy() ? "Stop" : "Hear proposed");
}

int WorkflowSheet::bodyHeight() const
{
    return 30 + 26 + juce::jlimit (1, 9, (int) rows.size()) * 32 + 8;
}

void WorkflowSheet::layout (juce::Rectangle<int> body, juce::Rectangle<int> footer)
{
    body.removeFromTop (30 + 26);
    viewport.setBounds (body.withTrimmedBottom (8));
    table.setBounds (0, 0, viewport.getMaximumVisibleWidth(), (int) rows.size() * 32);
    for (size_t i = 0; i < checks.size(); ++i)
        checks[i]->setBounds (4, (int) i * 32 + 4, 24, 24);

    applyButton.setBounds (footer.removeFromRight (juce::jmax (90, applyButton.idealWidth())));
    footer.removeFromRight (8);
    cancelButton.setBounds (footer.removeFromRight (juce::jmax (90, cancelButton.idealWidth())));
    hearButton.setBounds (footer.removeFromLeft (juce::jmax (130, hearButton.idealWidth())));
}

void WorkflowSheet::paintBody (juce::Graphics& g, juce::Rectangle<int> body)
{
    const auto& c = Theme::get().c();
    g.setColour (c.dim);
    g.setFont (Theme::get().control());
    g.drawFittedText (rows.empty() ? "Nothing to change: " + workflow.description.substring (0, 1).toLowerCase() + workflow.description.substring (1)
                                   : workflow.description,
                      body.removeFromTop (30), juce::Justification::centredLeft, 2, 0.9f);
    auto header = body.removeFromTop (26);
    g.setFont (Theme::get().label());
    header.removeFromLeft (34);
    g.drawText ("Region", header.removeFromLeft (190), juce::Justification::centredLeft, false);
    g.drawText ("Change", header.withTrimmedLeft (6), juce::Justification::centredLeft, false);
}

// ---- SnapshotsSheet --------------------------------------------------------------------------------------

SnapshotsSheet::SnapshotsSheet (Session& s)
    : Sheet (s, "Snapshots", 560)
{
    nameEditor.setTextToShowWhenEmpty (snapshots::nextName (session.root()), Theme::get().c().dim);
    nameEditor.setFont (Theme::get().control());
    nameEditor.setJustification (juce::Justification::centredLeft);
    nameEditor.setIndents (10, 0);
    nameEditor.onReturnKey = [this] { takeSnapshot(); };
    addAndMakeVisible (nameEditor);
    takeButton.setTooltip ("Save the song as it is now, inside the song (Ctrl+Alt+S)");
    takeButton.onClick = [this] { takeSnapshot(); };
    doneButton.onClick = [this] { close(); };
    addAndMakeVisible (takeButton);
    addAndMakeVisible (doneButton);

    list.painter = [this] (juce::Graphics& g)
    {
        const auto& c = Theme::get().c();
        for (size_t i = 0; i < entries.size(); ++i)
        {
            auto r = juce::Rectangle<int> (0, (int) i * 40, list.getWidth() - 140, 40);
            g.setColour (c.text);
            g.setFont (Theme::get().sans (13.0f, true));
            g.drawFittedText (entries[i].name, r.removeFromTop (22).withTrimmedTop (4), juce::Justification::bottomLeft, 1, 0.9f);
            g.setColour (c.dim);
            g.setFont (Theme::get().label());
            g.drawText (entries[i].when, r, juce::Justification::topLeft, false);
        }
    };
    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    rebuild();
}

int SnapshotsSheet::numSnapshots() const
{
    return (int) entries.size();
}

void SnapshotsSheet::rebuild()
{
    entries.clear();
    const auto all = doc::container (session.root(), ids::SNAPSHOTS);
    for (int i = all.getNumChildren(); --i >= 0;)   // newest first
    {
        const auto s = all.getChild (i);
        Entry e;
        e.id = idOf (s);
        e.name = s.getProperty (ids::name).toString();
        e.when = juce::Time ((juce::int64) s.getProperty (ids::time, 0)).formatted ("%d %b %Y, %H:%M");
        e.restore = std::make_unique<SoftButton> ("Restore");
        e.restore->setTooltip ("Go back to this snapshot. The song as it is now is saved first.");
        const auto index = (int) entries.size();
        e.restore->onClick = [this, index] { restore (index); };
        e.remove = std::make_unique<IconButton> ("Delete this snapshot", Icon::Close);
        e.remove->setTooltip ("Delete this snapshot");
        const auto id = e.id;
        e.remove->onClick = [this, id]
        {
            session.project().beginGesture ("Delete snapshot");
            snapshots::remove (session.project(), id);
        };
        list.addAndMakeVisible (*e.restore);
        list.addAndMakeVisible (*e.remove);
        entries.push_back (std::move (e));
    }
    nameEditor.setTextToShowWhenEmpty (snapshots::nextName (session.root()), Theme::get().c().dim);
    if (getWidth() > 0)
        relayout();
}

void SnapshotsSheet::takeSnapshot()
{
    session.project().beginGesture ("Take snapshot");
    const auto made = snapshots::take (session.project(), nameEditor.getText());
    nameEditor.clear();
    session.setStatus ("Saved \"" + made.getProperty (ids::name).toString() + "\" inside the song.");
    rebuild();
}

void SnapshotsSheet::restore (int index)
{
    if (index < 0 || index >= (int) entries.size())
        return;
    const auto name = entries[(size_t) index].name;
    session.project().beginGesture ("Restore snapshot");
    if (snapshots::restore (session.project(), entries[(size_t) index].id))
        session.setStatus ("Restored " + name + ". The song before it is kept as \"Before restoring " + name + "\".");
    rebuild();
}

int SnapshotsSheet::bodyHeight() const
{
    return 50 + (entries.empty() ? 50 : juce::jlimit (1, 7, (int) entries.size()) * 40) + 8;
}

void SnapshotsSheet::layout (juce::Rectangle<int> body, juce::Rectangle<int> footer)
{
    auto top = body.removeFromTop (50).withTrimmedBottom (12);
    takeButton.setBounds (top.removeFromRight (juce::jmax (130, takeButton.idealWidth())));
    top.removeFromRight (8);
    nameEditor.setBounds (top);
    viewport.setBounds (body.withTrimmedBottom (8));
    list.setBounds (0, 0, viewport.getMaximumVisibleWidth(), (int) entries.size() * 40);
    for (size_t i = 0; i < entries.size(); ++i)
    {
        auto r = juce::Rectangle<int> (list.getWidth() - 132, (int) i * 40 + 5, 132, 30);
        entries[i].remove->setBounds (r.removeFromRight (30));
        r.removeFromRight (6);
        entries[i].restore->setBounds (r);
    }
    doneButton.setBounds (footer.removeFromRight (juce::jmax (90, doneButton.idealWidth())));
}

void SnapshotsSheet::paintBody (juce::Graphics& g, juce::Rectangle<int> body)
{
    if (! entries.empty())
        return;
    body.removeFromTop (50);
    g.setColour (Theme::get().c().dim);
    g.setFont (Theme::get().control());
    g.drawFittedText ("No snapshots yet. A snapshot keeps the whole song as it is now, so you can try things and come back.",
                      body.removeFromTop (50), juce::Justification::centredLeft, 2, 0.9f);
}

// ---- LoudnessSheet -------------------------------------------------------------------------------------

LoudnessSheet::LoudnessSheet (Session& s, bool runNow)
    : Sheet (s, "Loudness", 560)
{
    saveButton.setTooltip ("Save these numbers as a text file");
    saveButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Save the loudness report",
                                                       juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                           .getChildFile (session.title() + " - loudness.txt"), "*.txt");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto file = fc.getResult();
                                  if (file != juce::File())
                                      session.setStatus (file.replaceWithText (loudness::report (measured, session.title()))
                                                             ? "Saved " + file.getFileName() + "." : "Could not write " + file.getFileName() + ".");
                              });
    };
    saveButton.setEnabled (false);
    doneButton.onClick = [this] { close(); };
    addAndMakeVisible (saveButton);
    addAndMakeVisible (doneButton);

    if (projectEndTick (session.root()) == 0)
    {
        error = "There is nothing to measure yet.";
        done = true;
        return;
    }

    auto song = session.root().createCopy();
    auto pool = session.assets();
    if (runNow)
    {
        const auto rendered = renderProject (song, pool, {});
        finished (loudness::measure (rendered.audio, rendered.sampleRate));
        return;
    }

    auto result = std::make_shared<loudness::Result>();
    job = std::make_unique<BackgroundJob> ([song, pool, result] (const auto& progress)
    {
        RenderRequest request;
        request.progress = [&progress] (double p) { return progress (p * 0.9, "Playing the song"); };
        const auto rendered = renderProject (song, pool, request);
        if (rendered.cancelled)
            return;
        progress (0.92, "Measuring");
        *result = loudness::measure (rendered.audio, rendered.sampleRate);
    }, [this, result] { finished (*result); });
    job->start();
    startTimerHz (15);
}

LoudnessSheet::~LoudnessSheet()
{
    stopTimer();
    job.reset();
}

void LoudnessSheet::finished (const loudness::Result& r)
{
    stopTimer();
    measured = r;
    done = true;
    saveButton.setEnabled (true);
    session.setStatus ("Integrated loudness " + formatDb (r.integrated, "LUFS") + ", true peak " + formatDb (r.truePeak, "dBTP") + ".");
    repaint();
}

int LoudnessSheet::bodyHeight() const
{
    return 300;
}

void LoudnessSheet::layout (juce::Rectangle<int>, juce::Rectangle<int> footer)
{
    doneButton.setBounds (footer.removeFromRight (juce::jmax (90, doneButton.idealWidth())));
    saveButton.setBounds (footer.removeFromLeft (juce::jmax (130, saveButton.idealWidth())));
}

void LoudnessSheet::paintBody (juce::Graphics& g, juce::Rectangle<int> body)
{
    const auto& c = Theme::get().c();
    if (error.isNotEmpty())
    {
        g.setColour (c.dim);
        g.setFont (Theme::get().control());
        g.drawText (error, body, juce::Justification::centred, false);
        return;
    }
    if (! done)
    {
        const double p = job != nullptr ? job->progress() : 0.0;
        auto r = body.withSizeKeepingCentre (body.getWidth(), 60);
        g.setColour (c.text);
        g.setFont (Theme::get().control());
        g.drawText ((job != nullptr ? job->what() : juce::String ("Playing the song")) + "... " + juce::String (juce::roundToInt (p * 100)) + "%",
                    r.removeFromTop (28), juce::Justification::centredLeft, false);
        auto bar = r.removeFromTop (8).toFloat();
        g.setColour (c.well);
        g.fillRoundedRectangle (bar, 4.0f);
        g.setColour (c.accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) p), 4.0f);
        return;
    }

    auto top = body.removeFromTop (78);
    g.setColour (c.text);
    g.setFont (Theme::get().mono (30.0f, true));
    g.drawText (loudness::formatLufs (measured.integrated) + " LUFS", top.removeFromTop (50), juce::Justification::bottomLeft, false);
    g.setColour (c.dim);
    g.setFont (Theme::get().label());
    g.drawText ("Integrated loudness of the whole song (ITU-R BS.1770-4, gated)", top, juce::Justification::topLeft, false);

    auto stats = body.removeFromTop (60);
    const struct { const char* name; double value; const char* unit; bool warn; } cells[] = {
        { "Max short-term", measured.maxShortTerm, "LUFS", false },
        { "Sample peak", measured.samplePeak, "dBFS", measured.samplePeak > -0.1 },
        { "True peak", measured.truePeak, "dBTP", measured.truePeak > -1.0 },
    };
    const int cw = stats.getWidth() / 3;
    for (const auto& cell : cells)
    {
        auto r = stats.removeFromLeft (cw);
        g.setColour (cell.warn ? c.record : c.text);
        g.setFont (Theme::get().mono (17.0f, true));
        g.drawText (formatDb (cell.value, cell.unit), r.removeFromTop (30), juce::Justification::bottomLeft, false);
        g.setColour (c.dim);
        g.setFont (Theme::get().label());
        g.drawText (cell.name, r, juce::Justification::topLeft, false);
    }

    body.removeFromTop (6);
    g.setColour (c.text);
    g.setFont (Theme::get().sans (13.0f, true));
    g.drawText ("What playback services would do", body.removeFromTop (26), juce::Justification::centredLeft, false);
    g.setFont (Theme::get().control());
    for (const auto& s : loudness::streamingPreview (measured))
    {
        auto r = body.removeFromTop (26);
        g.setColour (c.dim);
        g.drawText (s.name + " (" + juce::String (s.target, 0) + " LUFS)", r.removeFromLeft (r.getWidth() * 3 / 5), juce::Justification::centredLeft, false);
        g.setColour (c.text);
        juce::String what = std::abs (s.change) < 0.05 ? juce::String ("no change")
                          : (s.change < 0 ? "turned down " : "turned up ") + juce::String (std::abs (s.change), 1) + " dB";
        if (s.limitedByPeak)
            what << " (peaks)";
        g.drawText (what, r, juce::Justification::centredLeft, false);
    }
    if (measured.truePeak > -1.0)
    {
        g.setColour (c.record);
        g.setFont (Theme::get().label());
        g.drawFittedText ("The true peak is above -1 dBTP: lossy encoding may clip it.", body.removeFromTop (24), juce::Justification::centredLeft, 1, 0.9f);
    }
}

// ---- DeliverablesSheet ---------------------------------------------------------------------------------

DeliverablesSheet::DeliverablesSheet (Session& s)
    : Sheet (s, "Export deliverables", 600)
{
    instrumental.setToggleState (false, juce::dontSendNotification);
    acappella.setToggleState (false, juce::dontSendNotification);
    stems.setToggleState (false, juce::dontSendNotification);
    snippet.setToggleState (false, juce::dontSendNotification);
    master.setTooltip ("The whole song as you hear it");
    instrumental.setTooltip ("Every track but the vocals");
    acappella.setTooltip ("The vocal tracks only");
    stems.setTooltip ("Each group, and each track outside a group, on its own");
    snippet.setTooltip ("A short excerpt starting at the first chorus, fading out");
    report.setTooltip ("The master's loudness and peaks as a text file");
    for (auto* b : { &master, &instrumental, &acappella, &stems, &snippet, &report })
        addAndMakeVisible (b);

    snippetLength.setLabel ("Length");
    snippetLength.setValue ("30 s");
    snippetLength.buildMenu = [this]
    {
        juce::PopupMenu m;
        for (int sec : { 15, 30, 60 })
            m.addItem (juce::String (sec) + " s", true, snippetSeconds == sec, [this, sec]
            {
                snippetSeconds = sec;
                snippetLength.setValue (juce::String (sec) + " s");
            });
        return m;
    };
    addAndMakeVisible (snippetLength);

    const auto name = juce::File::createLegalFileName (session.title() + " deliverables");
    target = session.project().file() != juce::File() ? session.project().file().getParentDirectory().getChildFile (name)
                                                      : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("TAKE").getChildFile (name);

    chooseButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a folder for the files", target.getParentDirectory());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult() != juce::File())
                                      setFolder (fc.getResult());
                              });
    };
    revealButton.onClick = [this] { target.revealToUser(); };
    cancelButton.onClick = [this] { close(); };
    exportButton.setTooltip ("Render the files (48 kHz, 24-bit WAV)");
    exportButton.onClick = [this] { exportInBackground(); };
    for (auto* b : { &chooseButton, &cancelButton, &exportButton })
        addAndMakeVisible (b);
    addChildComponent (revealButton);   // shown once the files are written
}

DeliverablesSheet::~DeliverablesSheet()
{
    stopTimer();
    job.reset();
}

CheckBox& DeliverablesSheet::check (const juce::String& name)
{
    for (auto* b : { &master, &instrumental, &acappella, &stems, &snippet, &report })
        if (b->getButtonText().startsWithIgnoreCase (name))
            return *b;
    return master;
}

void DeliverablesSheet::setFolder (const juce::File& folder)
{
    target = folder;
    repaint();
}

deliverables::Options DeliverablesSheet::options() const
{
    deliverables::Options o;
    o.master = master.getToggleState();
    o.instrumental = instrumental.getToggleState();
    o.acappella = acappella.getToggleState();
    o.stems = stems.getToggleState();
    o.snippet = snippet.getToggleState();
    o.snippetSeconds = snippetSeconds;
    o.report = report.getToggleState();
    return o;
}

deliverables::Output DeliverablesSheet::exportNow()
{
    const auto out = deliverables::exportAll (session.root(), session.assets(), target, options());
    showResult (out);
    return out;
}

void DeliverablesSheet::exportInBackground()
{
    if (isBusy())
        return;
    if (projectEndTick (session.root()) == 0)
    {
        resultText = "There is nothing to export yet.";
        repaint();
        return;
    }
    auto song = session.root().createCopy();
    auto pool = session.assets();
    auto opts = options();
    auto folder = target;
    auto out = std::make_shared<deliverables::Output>();
    finishedJob = false;
    resultText.clear();
    exportButton.setEnabled (false);
    job = std::make_unique<BackgroundJob> ([song, pool, opts, folder, out] (const auto& progress)
    {
        *out = deliverables::exportAll (song, pool, folder, opts, progress);
    }, [this, out]
    {
        finishedJob = true;
        stopTimer();
        showResult (*out);
    });
    job->start();
    startTimerHz (15);
}

void DeliverablesSheet::showResult (const deliverables::Output& out)
{
    exportButton.setEnabled (true);
    resultText = out.message;
    revealButton.setVisible (out.ok);
    session.setStatus (out.message);
    relayout();
}

int DeliverablesSheet::bodyHeight() const
{
    return 6 * 32 + 16 + 40 + 44;
}

void DeliverablesSheet::layout (juce::Rectangle<int> body, juce::Rectangle<int> footer)
{
    body.removeFromTop (6);
    for (auto* b : { &master, &instrumental, &acappella, &stems, &snippet, &report })
    {
        auto row = body.removeFromTop (32);
        if (b == &snippet)
            snippetLength.setBounds (row.removeFromRight (130).reduced (0, 2));
        b->setBounds (row.withWidth (juce::jmin (row.getWidth(), 360)).reduced (0, 4));
    }
    body.removeFromTop (10);
    auto folderRow = body.removeFromTop (34);
    chooseButton.setBounds (folderRow.removeFromRight (juce::jmax (100, chooseButton.idealWidth())));

    exportButton.setBounds (footer.removeFromRight (juce::jmax (100, exportButton.idealWidth())));
    footer.removeFromRight (8);
    cancelButton.setBounds (footer.removeFromRight (juce::jmax (90, cancelButton.idealWidth())));
    revealButton.setBounds (footer.removeFromLeft (juce::jmax (130, revealButton.idealWidth())));
}

void DeliverablesSheet::paintBody (juce::Graphics& g, juce::Rectangle<int> body)
{
    const auto& c = Theme::get().c();
    body.removeFromTop (6 + 6 * 32 + 10);
    auto folderRow = body.removeFromTop (34).withTrimmedRight (110);
    g.setColour (c.dim);
    g.setFont (Theme::get().label());
    g.drawText ("Folder", folderRow.removeFromTop (14), juce::Justification::topLeft, false);
    g.setColour (c.text);
    g.setFont (Theme::get().control());
    g.drawFittedText (target.getFullPathName(), folderRow, juce::Justification::centredLeft, 1, 0.8f);

    auto status = body.withTrimmedTop (8);
    if (isBusy())
    {
        const double p = job->progress();
        g.setColour (c.text);
        g.drawText ("Rendering " + job->what() + "... " + juce::String (juce::roundToInt (p * 100)) + "%", status.removeFromTop (22),
                    juce::Justification::centredLeft, false);
        auto bar = status.removeFromTop (8).toFloat();
        g.setColour (c.well);
        g.fillRoundedRectangle (bar, 4.0f);
        g.setColour (c.accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) p), 4.0f);
    }
    else
    {
        g.setColour (resultText.isNotEmpty() ? c.text : c.dim);
        g.drawFittedText (resultText.isNotEmpty() ? resultText : juce::String ("48 kHz, 24-bit WAV files, named after the song."),
                          status, juce::Justification::topLeft, 2, 0.9f);
    }
}

// ---- RecoverSheet ----------------------------------------------------------------------------------------

RecoverSheet::RecoverSheet (Session& s, std::function<void (const autosave::Entry&)> open)
    : Sheet (s, "Recover an auto-saved song", 600)
{
    for (const auto& e : autosave::list())
        if (e.file.getFileNameWithoutExtension() != session.autoSaveKey())
            entries.push_back (e);
    for (size_t i = 0; i < entries.size() && i < 8; ++i)
    {
        auto b = std::make_unique<SoftButton> ("Open");
        b->setTooltip ("Open this copy. It has no file yet: Save asks where to keep it.");
        const auto entry = entries[i];
        b->onClick = [open, entry] { open (entry); };
        addAndMakeVisible (*b);
        openButtons.push_back (std::move (b));
    }
    doneButton.onClick = [this] { close(); };
    addAndMakeVisible (doneButton);
}

int RecoverSheet::bodyHeight() const
{
    return 34 + (entries.empty() ? 40 : (int) openButtons.size() * 48) + 6;
}

void RecoverSheet::layout (juce::Rectangle<int> body, juce::Rectangle<int> footer)
{
    body.removeFromTop (34);
    for (auto& b : openButtons)
        b->setBounds (body.removeFromTop (48).removeFromRight (90).reduced (0, 9));
    doneButton.setBounds (footer.removeFromRight (juce::jmax (90, doneButton.idealWidth())));
}

void RecoverSheet::paintBody (juce::Graphics& g, juce::Rectangle<int> body)
{
    const auto& c = Theme::get().c();
    g.setColour (c.dim);
    g.setFont (Theme::get().control());
    g.drawFittedText ("TAKE keeps a copy of a changed song every 90 seconds, apart from your own file.",
                      body.removeFromTop (34), juce::Justification::centredLeft, 1, 0.9f);
    if (entries.empty())
    {
        g.drawText ("Nothing to recover.", body.removeFromTop (40), juce::Justification::centredLeft, false);
        return;
    }
    for (size_t i = 0; i < openButtons.size(); ++i)
    {
        auto r = body.removeFromTop (48).withTrimmedRight (100);
        g.setColour (c.text);
        g.setFont (Theme::get().sans (13.0f, true));
        g.drawFittedText (entries[i].title.isNotEmpty() ? entries[i].title : juce::String ("Untitled"), r.removeFromTop (24),
                          juce::Justification::bottomLeft, 1, 0.9f);
        g.setColour (c.dim);
        g.setFont (Theme::get().label());
        const auto from = entries[i].original != juce::File() ? "from " + entries[i].original.getFileName() : juce::String ("never saved");
        g.drawFittedText (entries[i].time.formatted ("%d %b %Y, %H:%M") + ", " + from, r, juce::Justification::topLeft, 1, 0.9f);
    }
}
} // namespace take::ui
