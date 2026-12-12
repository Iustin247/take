#include "ui/panes/Popups.h"
#include "ai/Sanitize.h"
#include "core/FxTable.h"
#include "core/Patch.h"

namespace take::ui
{
namespace
{
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

    void styleEditor (juce::TextEditor& e, const juce::String& hint)
    {
        e.setFont (Theme::get().control());
        e.setJustification (juce::Justification::centredLeft);
        e.setIndents (10, 0);
        e.setTextToShowWhenEmpty (hint, Theme::get().c().dim);
    }

    // Segments for comparing ("Yours | Take 1 | Take 2"); returns the index under x, or -1.
    void paintSegments (juce::Graphics& g, juce::Rectangle<int> area, const juce::StringArray& names, int selected, std::vector<bool> enabled)
    {
        const auto& c = Theme::get().c();
        g.setColour (c.well);
        g.fillRoundedRectangle (area.toFloat(), Theme::controlRadius);
        const int w = area.getWidth() / names.size();
        for (int i = 0; i < names.size(); ++i)
        {
            auto r = area.removeFromLeft (w);
            if (i == selected)
            {
                g.setColour (c.raised);
                g.fillRoundedRectangle (r.toFloat().reduced (2.0f), Theme::controlRadius - 2.0f);
            }
            g.setColour (! enabled[(size_t) i] ? c.dim.withAlpha (0.4f) : i == selected ? c.text : c.dim);
            g.setFont (Theme::get().sans (12.5f, i == selected));
            g.drawText (names[i], r, juce::Justification::centred, false);
        }
    }

    int segmentAt (juce::Rectangle<int> area, int count, juce::Point<int> p)
    {
        if (! area.contains (p))
            return -1;
        return juce::jlimit (0, count - 1, (p.x - area.getX()) / juce::jmax (1, area.getWidth() / count));
    }
} // namespace

// ---- FloatingPanel ---------------------------------------------------------------------------------------------

FloatingPanel::FloatingPanel (Session& s, const juce::String& t, int width, int height)
    : session (s), title (t)
{
    setTitle (t);
    session.addListener (this);
    closeButton.setTooltip ("Close");
    closeButton.onClick = [this] { close(); };
    addAndMakeVisible (closeButton);
    initialWidth = width + 2 * shadowMargin;
    initialHeight = height + 2 * shadowMargin;
    setOpaque (false);
}

FloatingPanel::~FloatingPanel()
{
    alive->store (false);
    online.removeAllJobs (true, 70000);
    session.removeListener (this);
}

void FloatingPanel::askGeminiConsent (bool notes, std::function<void()> then)
{
    const auto settings = ai::gemini::load();
    if (settings.key.isEmpty())
    {
        session.setStatus ("Gemini needs an API key: set GEMINI_API_KEY, or put it in ~/.take/online.json as \"apiKey\".");
        return;
    }
    if (settings.consented)
    {
        then();
        return;
    }
    auto* box = new juce::AlertWindow ("Send this to Google?", ai::gemini::whatIsSent (notes), juce::MessageBoxIconType::NoIcon, this);
    box->addButton ("Send", 1, juce::KeyPress (juce::KeyPress::returnKey));
    box->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    box->enterModalState (true, juce::ModalCallbackFunction::create ([then] (int choice)
    {
        if (choice != 1)
            return;
        ai::gemini::saveConsent();
        then();
    }), true);
}

void FloatingPanel::close()
{
    if (onClose)
        onClose();
}

void FloatingPanel::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    const auto r = card().toFloat();
    juce::DropShadow (juce::Colours::black.withAlpha (0.4f), shadowMargin, { 0, 4 }).drawForRectangle (g, card().reduced (4));
    g.setColour (c.panel);
    g.fillRoundedRectangle (r, Theme::paneRadius);
    g.setColour (c.text.withAlpha (0.14f));
    g.drawRoundedRectangle (r, Theme::paneRadius, 1.0f);
    g.setColour (c.text);
    g.setFont (Theme::get().sans (14.0f, true));
    g.drawText (title, card().removeFromTop (headerHeight).reduced (16, 0).withTrimmedRight (36), juce::Justification::centredLeft, true);
    paintBody (g, body());
}

void FloatingPanel::resized()
{
    closeButton.setBounds (card().getRight() - 40, card().getY() + 7, 28, 28);
    layout (body());
}

void FloatingPanel::mouseDown (const juce::MouseEvent& e)
{
    if (e.y < card().getY() + headerHeight)
        dragger.startDraggingComponent (this, e);
}

void FloatingPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mouseDownPosition.y < card().getY() + headerHeight)
    {
        dragger.dragComponent (this, e, nullptr);
        if (auto* parent = getParentComponent())
            setBounds (getBounds().constrainedWithin (parent->getLocalBounds()));
    }
}

// ---- TwoTakesPopup ---------------------------------------------------------------------------------------------

TwoTakesPopup::TwoTakesPopup (Session& s, ai::WriteMode m, ai::Role r)
    : FloatingPanel (s, "Two takes", 440, 320), mode (m), role (r)
{
    besideTrack = session.selectedTrack();
    engineKey = session.noteEngine();
    juce::String why;
    if (session.ai().notes (engineKey) == nullptr || ! session.ai().notes (engineKey)->available (why))
        engineKey = "builtin";

    styleEditor (prompt, "Optional: what you want, like \"sparse and dark\"");
    prompt.onTextChange = [this] { replan(); };
    addAndMakeVisible (prompt);

    whereButton.setLabel ("Where");
    whereButton.buildMenu = [this]
    {
        juce::PopupMenu menu;
        menu.addItem ("Whole song", true, where.kind == ai::Where::Kind::Song, [this] { setWhere ({}); });
        for (const auto& sec : doc::container (session.root(), ids::SECTIONS))
            menu.addItem ("Section: " + sec.getProperty (ids::name).toString(), true,
                          where.kind == ai::Where::Kind::Section && where.section == idOf (sec),
                          [this, id = idOf (sec)] { ai::Where w; w.kind = ai::Where::Kind::Section; w.section = id; setWhere (w); });
        const auto& sel = session.selectedRegions();
        if (! sel.isEmpty())
        {
            const auto bar = session.tempo().ticksPerBar();
            Tick a = std::numeric_limits<Tick>::max(), b = 0;
            for (const auto& id : sel)
            {
                const auto c = doc::findById (session.root(), id);
                a = std::min (a, doc::getTick (c, ids::start));
                b = std::max (b, doc::getTick (c, ids::start) + doc::getTick (c, ids::length));
            }
            ai::Where w;
            w.kind = ai::Where::Kind::Bars;
            w.firstBar = (int) (a / bar);
            w.numBars = std::max (1, (int) ((b + bar - 1) / bar) - w.firstBar);
            menu.addItem ("These bars: " + juce::String (w.firstBar + 1) + " to " + juce::String (w.firstBar + w.numBars), [this, w] { setWhere (w); });
        }
        const bool cycle = doc::getTick (session.root(), ids::loopEnd) > doc::getTick (session.root(), ids::loopStart);
        menu.addItem ("The cycle", cycle, where.kind == ai::Where::Kind::Cycle, [this] { ai::Where w; w.kind = ai::Where::Kind::Cycle; setWhere (w); });
        return menu;
    };
    writeButton.setLabel ("Write");
    writeButton.buildMenu = [this]
    {
        juce::PopupMenu menu;
        menu.addItem ("A new version of every part", true, mode == ai::WriteMode::NewVersion, [this] { mode = ai::WriteMode::NewVersion; replan(); });
        menu.addItem ("Only the missing parts", true, mode == ai::WriteMode::MissingOnly, [this] { mode = ai::WriteMode::MissingOnly; replan(); });
        juce::PopupMenu part;
        for (auto r2 : { ai::Role::Keys, ai::Role::Pad, ai::Role::Bass, ai::Role::Drums, ai::Role::Lead })
            part.addItem (ai::roleTitle (r2), true, mode == ai::WriteMode::Part && role == r2,
                          [this, r2] { mode = ai::WriteMode::Part; role = r2; besideTrack = session.selectedTrack(); replan(); });
        menu.addSubMenu ("One part, on a new track", part);
        return menu;
    };
    withButton.setLabel ("With");
    withButton.buildMenu = [this]
    {
        juce::PopupMenu menu;
        for (const auto& key : session.ai().noteKeys())
        {
            auto* engine = session.ai().notes (key);
            juce::String why;
            const bool ok = engine->available (why);
            menu.addItem (engine->title() + (ok ? juce::String() : " (" + why + ")"), ok, key == engineKey, [this, key] { setEngine (key); });
        }
        return menu;
    };
    for (auto* b : { &whereButton, &writeButton, &withButton })
        addAndMakeVisible (b);

    goButton.onClick = [this] { busy ? stop() : generate(); };
    keepButton.onClick = [this] { keepShown(); };
    moreButton.onClick = [this] { seed += 2; generate(); };
    moreButton.setTooltip ("Try again: two new takes");
    for (auto* b : { &goButton, &keepButton, &moreButton })
        addAndMakeVisible (b);
    replan();
    setSize (initialWidth, initialHeight);
}

TwoTakesPopup::~TwoTakesPopup()
{
    stopTimer();
    if (auto* engine = session.ai().notes (engineKey))
        engine->cancel();
    session.showTake (nullptr, nullptr);
    session.stopHearing();
}

void TwoTakesPopup::setEngine (const juce::String& key)
{
    engineKey = key;
    session.setNoteEngine (key);
    replan();
}

void TwoTakesPopup::setWhere (ai::Where w)
{
    where = w;
    replan();
}

void TwoTakesPopup::replan()
{
    if (busy)
        return;
    currentPlan = ai::makePlan (session.root(), where, mode, role, besideTrack, prompt.getText());
    whereButton.setValue (where.kind == ai::Where::Kind::Song ? "Whole song"
                          : where.kind == ai::Where::Kind::Cycle ? "The cycle"
                          : where.kind == ai::Where::Kind::Section ? doc::findById (session.root(), where.section).getProperty (ids::name).toString()
                                                                   : "Bars " + juce::String (currentPlan.firstBar + 1) + " to " + juce::String (currentPlan.firstBar + currentPlan.numBars));
    writeButton.setValue (mode == ai::WriteMode::NewVersion ? "New version" : mode == ai::WriteMode::MissingOnly ? "Missing parts" : ai::roleTitle (role));
    if (auto* engine = session.ai().notes (engineKey))
        withButton.setValue (engine->title());
    refreshButtons();
    repaint();
}

juce::String TwoTakesPopup::summary() const
{
    auto text = currentPlan.describe();
    if (auto* engine = session.ai().notes (engineKey); engine != nullptr && ! currentPlan.parts.empty())
    {
        const double s = engine->estimateSeconds (currentPlan) * 2.0;
        text << " Two takes take about " << (s < 2.0 ? juce::String ("a second") : s < 90.0 ? juce::String (juce::roundToInt (s)) + " seconds"
                                                                                               : juce::String (juce::roundToInt (s / 60.0)) + " minutes") << ".";
    }
    return text;
}

int TwoTakesPopup::numReady() const
{
    return (takes[0].has_value() ? 1 : 0) + (takes[1].has_value() ? 1 : 0);
}

void TwoTakesPopup::generate()
{
    if (busy || currentPlan.parts.empty())
        return;
    if (engineKey == "gemini" && ! ai::gemini::load().consented)
    {
        askGeminiConsent (true, [this] { generate(); });
        return;
    }
    replan();
    takes[0].reset();
    takes[1].reset();
    show (0);
    nextNumber = 1;
    busy = true;
    message.clear();
    startNext();
    startTimerHz (12);
    refreshButtons();
}

void TwoTakesPopup::startNext()
{
    auto* engine = session.ai().notes (engineKey);
    if (engine == nullptr)
        return;
    const int number = nextNumber;
    startedAt = juce::Time::getMillisecondCounterHiRes() * 0.001;
    progress = {};
    juce::Component::SafePointer<TwoTakesPopup> safe (this);
    engine->start (currentPlan, seed + (std::uint32_t) (number - 1), number,
                   [safe] (const ai::Progress& p) { if (safe != nullptr) safe->progress = p; },
                   [safe, number] (ai::Take take, juce::String error)
    {
        if (safe == nullptr)
            return;
        auto& self = *safe;
        if (error.isNotEmpty())
        {
            self.busy = false;
            self.message = error;
            self.stopTimer();
            self.refreshButtons();
            self.repaint();
            return;
        }
        take.number = number;
        if (auto* g = dynamic_cast<ai::GeminiNotes*> (self.session.ai().notes (self.engineKey)))
            self.session.setStatus ("Gemini: " + g->lastTokens() + ".");
        self.takes[(size_t) (number - 1)] = std::move (take);
        if (number == 1)
            self.show (1);   // the first take appears as soon as it is ready
        if (number < 2)
        {
            self.nextNumber = 2;
            self.startNext();
        }
        else
        {
            self.busy = false;
            self.stopTimer();
        }
        self.refreshButtons();
        self.repaint();
    });
}

void TwoTakesPopup::stop()
{
    if (auto* engine = session.ai().notes (engineKey))
        engine->cancel();
    busy = false;
    stopTimer();
    message = "Stopped.";
    refreshButtons();
    repaint();
}

void TwoTakesPopup::show (int which)
{
    if (which > 0 && ! takes[(size_t) (which - 1)].has_value())
        return;
    shown = which;
    if (which == 0)
    {
        session.showTake (nullptr, nullptr);
        if (session.isHearingCopy())
        {
            const auto at = session.playhead();
            session.stopHearing();
            session.setPlayhead (at);
            session.play();   // yours, from the same place
        }
    }
    else
    {
        const auto& take = *takes[(size_t) (which - 1)];
        session.showTake (&take, &currentPlan);
        // Listening plays a changed copy; the song itself does not change.
        const Tick from = session.isPlaying() ? session.playhead() : (Tick) currentPlan.firstBar * session.tempo().ticksPerBar();
        session.hearCopy (ai::preview (session.project(), take, currentPlan), from);
    }
    refreshButtons();
    repaint();
}

bool TwoTakesPopup::keepShown()
{
    if (shown == 0 || ! takes[(size_t) (shown - 1)].has_value())
        return false;
    const auto take = *takes[(size_t) (shown - 1)];
    session.showTake (nullptr, nullptr);
    session.stopHearing();
    const auto made = ai::keep (session.project(), take, currentPlan);
    session.selectRegions (made);
    session.setStatus ("Kept take " + juce::String (take.number) + ". Ctrl+Z takes it back; the song before it is kept as a snapshot.");
    close();
    return true;
}

void TwoTakesPopup::refreshButtons()
{
    goButton.setButtonText (busy ? "Stop" : numReady() > 0 ? "Generate again" : "Generate two takes");
    goButton.setEnabled (busy || ! currentPlan.parts.empty());
    keepButton.setVisible (numReady() > 0);
    keepButton.setEnabled (shown > 0 && ! busy);
    moreButton.setVisible (numReady() == 2 && ! busy);
    goButton.setVisible (! (numReady() == 2 && ! busy));
}

juce::Rectangle<int> TwoTakesPopup::compareArea() const
{
    return body().withTrimmedTop (36 + 3 * 34 + 64).removeFromTop (32);
}

void TwoTakesPopup::layout (juce::Rectangle<int> b)
{
    prompt.setBounds (b.removeFromTop (32));
    b.removeFromTop (4);
    for (auto* d : { &whereButton, &writeButton, &withButton })
    {
        d->setBounds (b.removeFromTop (30));
        b.removeFromTop (4);
    }
    auto buttons = b.removeFromBottom (32);
    keepButton.setBounds (buttons.removeFromRight (140));
    buttons.removeFromRight (8);
    goButton.setBounds (buttons.removeFromLeft (170));
    moreButton.setBounds (goButton.getBounds());
}

void TwoTakesPopup::paintBody (juce::Graphics& g, juce::Rectangle<int> b)
{
    const auto& c = Theme::get().c();
    b.removeFromTop (36 + 3 * 34);
    auto info = b.removeFromTop (60);
    g.setFont (Theme::get().label());
    if (busy)
    {
        // Measured progress with time left once there is enough to judge by; until then, movement.
        auto bar = info.removeFromBottom (8).toFloat();
        g.setColour (c.well);
        g.fillRoundedRectangle (bar, 4.0f);
        g.setColour (c.accent);
        if (progress.fraction >= 0.0)
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) progress.fraction), 4.0f);
        else
        {
            const float t = (float) std::fmod (juce::Time::getMillisecondCounterHiRes() * 0.0008, 1.0);
            g.fillRoundedRectangle (bar.withX (bar.getX() + (bar.getWidth() - 60.0f) * t).withWidth (60.0f), 4.0f);
        }
        g.setColour (c.text);
        juce::String line = "Writing take " + juce::String (nextNumber) + " of 2";
        if (progress.what.isNotEmpty())
            line << ": " << progress.what;
        if (progress.secondsLeft >= 0.0)
            line << ", about " << juce::roundToInt (progress.secondsLeft) << " s left";
        g.drawFittedText (line + ".", info, juce::Justification::centredLeft, 2, 0.9f);
    }
    else
    {
        g.setColour (message.isNotEmpty() ? c.record : c.dim);
        g.drawFittedText (message.isNotEmpty() ? message : summary(), info, juce::Justification::topLeft, 3, 0.9f);
    }
    if (numReady() > 0)
        paintSegments (g, compareArea(), { "Yours", "Take 1", "Take 2" }, shown, { true, takes[0].has_value(), takes[1].has_value() });
}

void TwoTakesPopup::mouseUp (const juce::MouseEvent& e)
{
    if (numReady() > 0)
        if (const int i = segmentAt (compareArea(), 3, e.getPosition()); i >= 0)
            show (i);
}

// ---- SoundPopup ------------------------------------------------------------------------------------------------

SoundPopup::SoundPopup (Session& s)
    : FloatingPanel (s, "Describe a sound", 400, 270)
{
    const auto track = doc::findById (session.root(), session.selectedTrack());
    if (doc::kindOf (track) == TrackKind::Midi && track.isValid())
    {
        targetId = idOf (track);
        const auto patch = doc::findById (session.root(), track.getProperty (ids::patch).toString());
        before = patch.hasType (ids::PATCH) ? patchFromTree (patch) : *findFactorySound ("Felt Keys");
        title = "Describe a sound for " + track.getProperty (ids::name).toString();
    }
    styleEditor (prompt, "Like \"warm, very bright pad\" or \"darker\"");
    prompt.onReturnKey = [this] { describe (prompt.getText()); };
    addAndMakeVisible (prompt);
    withButton.setLabel ("With");
    withButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        const bool key = ai::gemini::load().key.isNotEmpty();
        m.addItem ("Built in (not AI)", true, ! useGemini, [this] { setGemini (false); });
        m.addItem (key ? juce::String ("Gemini (online)") : juce::String ("Gemini (online): no key, set GEMINI_API_KEY"), key, useGemini, [this] { setGemini (true); });
        return m;
    };
    setGemini (session.wordEngine() == "gemini" && ai::gemini::load().key.isNotEmpty());
    addAndMakeVisible (withButton);
    goButton.onClick = [this] { describe (prompt.getText()); };
    useButton.onClick = [this] { use(); };
    addAndMakeVisible (goButton);
    addAndMakeVisible (useButton);
    useButton.setEnabled (false);
    setSize (initialWidth, initialHeight);
}

void SoundPopup::setGemini (bool use)
{
    useGemini = use;
    withButton.setValue (use ? "Gemini (online)" : "Built in (not AI)");
    session.setWordEngine (use ? "gemini" : "builtin");
}

void SoundPopup::describe (const juce::String& words)
{
    if (targetId.isEmpty())
    {
        ideas.message = "Select an instrument track first.";
        repaint();
        return;
    }
    if (useGemini)
    {
        if (waiting)
            return;
        askGeminiConsent (false, [this, words]
        {
            waiting = true;
            ideas.message = "Asking Gemini...";
            repaint();
            const auto settings = ai::gemini::load();
            const auto start = before;
            juce::Component::SafePointer<SoundPopup> safe (this);
            auto token = alive;
            online.addJob ([safe, token, settings, words, start]
            {
                auto transport = ai::makeHttpsTransport();
                auto answer = ai::gemini::ask (*transport, settings, ai::gemini::soundPrompt (words, start), ai::gemini::soundSchema());
                juce::MessageManager::callAsync ([safe, token, answer, start]
                {
                    if (! token->load() || safe == nullptr)
                        return;
                    auto& self = *safe;
                    self.waiting = false;
                    self.ideas = {};
                    if (answer.ok)
                    {
                        juce::StringArray notes;
                        const auto* list = answer.json.getProperty ("ideas", {}).getArray();
                        if (list != nullptr && list->size() > 0)
                        {
                            self.ideas.idea1 = ai::sanitize::patch ((*list)[0], start, notes);
                            self.ideas.idea2 = ai::sanitize::patch ((*list)[juce::jmin (1, list->size() - 1)], start, notes);
                            self.ideas.changed = true;
                            self.ideas.understood.add ("Gemini");
                        }
                        self.ideas.message = "Gemini: " + answer.tokens() + "." + (notes.isEmpty() ? juce::String() : " " + notes.joinIntoString (" "));
                    }
                    else
                        self.ideas.message = answer.message;
                    self.hasIdeas = self.ideas.changed;
                    if (self.hasIdeas)
                        self.choose (1);
                    self.useButton.setEnabled (self.hasIdeas && self.chosen > 0);
                    self.repaint();
                });
            });
        });
        return;
    }
    ideas = ai::words::describe (words, before, (std::uint32_t) juce::Time::getMillisecondCounter());
    hasIdeas = ideas.changed;
    chosen = 0;
    if (hasIdeas)
        choose (1);
    useButton.setEnabled (hasIdeas && chosen > 0);
    repaint();
}

const Patch& SoundPopup::chosenPatch() const
{
    return chosen == 1 ? ideas.idea1 : chosen == 2 ? ideas.idea2 : before;
}

void SoundPopup::choose (int which)
{
    if (which > 0 && ! hasIdeas)
        return;
    chosen = which;
    // Each played once: a short chord.
    for (int p : { 60, 64, 67 })
        session.engine().audition (chosenPatch().p, (float) p, 0.75f, 1.2);
    useButton.setEnabled (chosen > 0);
    repaint();
}

bool SoundPopup::use()
{
    auto track = doc::findById (session.root(), targetId);
    if (! track.hasType (ids::TRACK) || chosen == 0)
        return false;
    auto& project = session.project();
    project.beginGesture ("Use sound");
    auto node = patchToTree (chosenPatch(), project.newId ('p'));
    doc::container (session.root(), ids::PATCHES).appendChild (node, project.um());
    track.setProperty (ids::patch, idOf (node), project.um());
    before = chosenPatch();
    session.setStatus (track.getProperty (ids::name).toString() + " now plays \"" + before.name + "\".");
    close();
    return true;
}

juce::Rectangle<int> SoundPopup::compareArea() const
{
    return body().withTrimmedTop (32 + 4 + 30 + 8).removeFromTop (32);
}

void SoundPopup::layout (juce::Rectangle<int> b)
{
    prompt.setBounds (b.removeFromTop (32));
    b.removeFromTop (4);
    withButton.setBounds (b.removeFromTop (30));
    auto buttons = b.removeFromBottom (32);
    useButton.setBounds (buttons.removeFromRight (100));
    goButton.setBounds (buttons.removeFromLeft (120));
}

void SoundPopup::paintBody (juce::Graphics& g, juce::Rectangle<int> b)
{
    const auto& c = Theme::get().c();
    paintSegments (g, compareArea(), { "Before", "Idea 1", "Idea 2" }, chosen, { true, hasIdeas, hasIdeas });
    b.removeFromTop (32 + 4 + 30 + 8 + 32 + 8);
    g.setFont (Theme::get().label());
    g.setColour (c.dim);
    g.drawFittedText (ideas.message.isNotEmpty() ? ideas.message
                                                 : juce::String ("Built-in rules know 18 instruments and 28 kinds of words, with \"very\", \"slightly\" and \"not\"."),
                      b.withTrimmedBottom (40), juce::Justification::topLeft, 3, 0.9f);
}

void SoundPopup::mouseUp (const juce::MouseEvent& e)
{
    if (const int i = segmentAt (compareArea(), 3, e.getPosition()); i >= 0)
        choose (i);
}

// ---- PluginsPopup ----------------------------------------------------------------------------------------------

PluginsPopup::PluginsPopup (Session& s)
    : FloatingPanel (s, "Plugin ideas", 480, 400)
{
    styleEditor (prompt, "Empty: an idea per track. Or words, like \"warm tape echo\"");
    prompt.onReturnKey = [this] { suggest (prompt.getText()); };
    addAndMakeVisible (prompt);
    withButton.setLabel ("With");
    withButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        const bool key = ai::gemini::load().key.isNotEmpty();
        m.addItem ("Built in (not AI)", true, ! useGemini, [this] { setGemini (false); });
        m.addItem (key ? juce::String ("Gemini (online), for words") : juce::String ("Gemini (online): no key, set GEMINI_API_KEY"), key, useGemini, [this] { setGemini (true); });
        return m;
    };
    setGemini (session.wordEngine() == "gemini" && ai::gemini::load().key.isNotEmpty());
    addAndMakeVisible (withButton);
    goButton.onClick = [this] { suggest (prompt.getText()); };
    addAndMakeVisible (goButton);
    setSize (initialWidth, initialHeight);
}

void PluginsPopup::setGemini (bool use)
{
    useGemini = use;
    withButton.setValue (use ? "Gemini (online)" : "Built in (not AI)");
    session.setWordEngine (use ? "gemini" : "builtin");
}

void PluginsPopup::suggest (const juce::String& words)
{
    if (useGemini && words.trim().isNotEmpty())
    {
        const auto track = doc::findById (session.root(), session.selectedTrack());
        if (! track.hasType (ids::TRACK) || waiting)
            return;
        askGeminiConsent (false, [this, words, trackId = idOf (track), trackName = track.getProperty (ids::name).toString()]
        {
            waiting = true;
            message = "Asking Gemini...";
            ideas.clear();
            rebuildRows();
            const auto settings = ai::gemini::load();
            const double bpm = session.tempo().bpm();
            juce::Component::SafePointer<PluginsPopup> safe (this);
            auto token = alive;
            online.addJob ([safe, token, settings, words, bpm, trackId, trackName]
            {
                auto transport = ai::makeHttpsTransport();
                auto answer = ai::gemini::ask (*transport, settings, ai::gemini::rackPrompt (words, bpm), ai::gemini::rackSchema());
                juce::MessageManager::callAsync ([safe, token, answer, trackId, trackName]
                {
                    if (! token->load() || safe == nullptr)
                        return;
                    auto& self = *safe;
                    self.waiting = false;
                    juce::StringArray notes;
                    if (answer.ok)
                    {
                        auto rack = ai::sanitize::rack (answer.json, notes);
                        if (rack.isValid())
                            self.ideas.push_back ({ trackId, trackName, rack, rack.getProperty (ids::name).toString(),
                                                    rack.getProperty (ids::why).toString() });
                        self.message = "Gemini: " + answer.tokens() + "." + (rack.isValid() ? juce::String() : " Nothing usable came back.");
                    }
                    else
                        self.message = answer.message;
                    self.session.setStatus (self.message);
                    self.rebuildRows();
                });
            });
        });
        return;
    }
    ideas.clear();
    message.clear();
    if (words.trim().isEmpty())
    {
        ideas = ai::advisor::suggest (session.root(), session.assets());
        if (ideas.empty())
            message = "Every track sounds fine as it is: nothing to suggest.";
    }
    else
    {
        const auto track = doc::findById (session.root(), session.selectedTrack());
        if (! track.hasType (ids::TRACK))
            message = "Select a track for the rack first.";
        else
        {
            juce::StringArray understood;
            auto idea = ai::advisor::fromPrompt (words, session.root(), idOf (track), understood);
            if (idea.insert.isValid())
                ideas.push_back (idea);
            else
                message = "TAKE did not recognise any of these words. Try words like warm, spacious, echo, wide, lo-fi or punchy.";
        }
    }
    rebuildRows();
}

void PluginsPopup::rebuildRows()
{
    rows.clear();
    for (size_t i = 0; i < ideas.size(); ++i)
    {
        Row r;
        r.listen = std::make_unique<SoftButton> ("Listen");
        r.add = std::make_unique<SoftButton> ("Add");
        r.listen->onClick = [this, i] { listen ((int) i); };
        r.add->onClick = [this, i] { add ((int) i); };
        addAndMakeVisible (*r.listen);
        addAndMakeVisible (*r.add);
        if (ideas[i].insert.getProperty (ids::fx).toString() == "rack")
        {
            r.save = std::make_unique<SoftButton> ("Save");
            r.save->setTooltip ("Save to My plugins");
            r.save->onClick = [this, i]
            {
                const auto res = plugins::saveUserRack (ideas[i].insert, ideas[i].name);
                session.setStatus (res.wasOk() ? "Saved \"" + ideas[i].name + "\" to My plugins." : res.getErrorMessage());
            };
            addAndMakeVisible (*r.save);
        }
        rows.push_back (std::move (r));
    }
    resized();
    repaint();
}

void PluginsPopup::listen (int index)
{
    if (index < 0 || index >= (int) ideas.size())
        return;
    // A changed copy with the plugin added; the song does not change.
    Project copy (session.root().createCopy());
    auto track = doc::findById (copy.state(), ideas[(size_t) index].trackId);
    if (ideas[(size_t) index].insert.getProperty (ids::fx).toString() == "rack")
        plugins::addRack (copy, track, ideas[(size_t) index].insert);
    else
    {
        auto insert = ideas[(size_t) index].insert.createCopy();
        insert.setProperty (ids::id, copy.newId ('f'), nullptr);
        track.getOrCreateChildWithName (ids::INSERTS, nullptr).appendChild (insert, nullptr);
    }
    session.hearCopy (copy.state(), session.playhead());
}

bool PluginsPopup::add (int index)
{
    if (index < 0 || index >= (int) ideas.size())
        return false;
    session.stopHearing();
    const auto& idea = ideas[(size_t) index];
    auto track = doc::findById (session.root(), idea.trackId);
    if (! track.hasType (ids::TRACK))
        return false;
    auto& project = session.project();
    project.beginGesture ("Add plugin");
    juce::ValueTree added;
    if (idea.insert.getProperty (ids::fx).toString() == "rack")
        added = plugins::addRack (project, track, idea.insert);
    else if (track.getChildWithName (ids::INSERTS).getNumChildren() < kMaxInserts)
    {
        added = idea.insert.createCopy();
        added.setProperty (ids::id, project.newId ('f'), nullptr);
        track.getOrCreateChildWithName (ids::INSERTS, project.um()).appendChild (added, project.um());
    }
    session.setStatus (added.isValid() ? "Added " + idea.name + " to " + idea.trackName + "." : juce::String ("Six plugins is the most a track can have."));
    return added.isValid();
}

void PluginsPopup::layout (juce::Rectangle<int> b)
{
    prompt.setBounds (b.removeFromTop (32));
    b.removeFromTop (4);
    auto line = b.removeFromTop (30);
    goButton.setBounds (line.removeFromRight (100));
    line.removeFromRight (8);
    withButton.setBounds (line);
    b.removeFromTop (10);
    for (auto& r : rows)
    {
        auto row = b.removeFromTop (70);
        auto buttons = row.removeFromRight (82).withTrimmedTop (4);
        r.listen->setBounds (buttons.removeFromTop (28));
        buttons.removeFromTop (4);
        r.add->setBounds (buttons.removeFromTop (28));
        if (r.save != nullptr)
            r.save->setBounds (r.add->getBounds().withX (r.add->getX() - 70).withWidth (64));
    }
}

void PluginsPopup::paintBody (juce::Graphics& g, juce::Rectangle<int> b)
{
    const auto& c = Theme::get().c();
    b.removeFromTop (32 + 4 + 30 + 10);
    if (ideas.empty())
    {
        g.setColour (c.dim);
        g.setFont (Theme::get().label());
        g.drawFittedText (message.isNotEmpty() ? message
                                               : juce::String ("Built-in rules (not AI) measure each track: peaks against average, noise between notes, how dry it is."),
                          b.removeFromTop (60), juce::Justification::topLeft, 3, 0.9f);
        return;
    }
    for (const auto& idea : ideas)
    {
        auto row = b.removeFromTop (70).withTrimmedRight (90 + (idea.insert.getProperty (ids::fx).toString() == "rack" ? 70 : 0));
        g.setColour (c.text);
        g.setFont (Theme::get().sans (13.0f, true));
        g.drawText (idea.trackName + ": " + idea.name, row.removeFromTop (22), juce::Justification::bottomLeft, true);
        g.setColour (c.dim);
        g.setFont (Theme::get().label());
        g.drawFittedText (idea.reason, row, juce::Justification::topLeft, 3, 0.85f);
    }
}
} // namespace take::ui
