#include "ui/panes/LowerPane.h"
#include "ui/editors/TakeFolder.h"
#include "ui/panes/LiveGrid.h"
#include "ui/panes/SmartControls.h"
#include "ui/panes/SoundDesigner.h"

namespace take::ui
{
LowerPaneView::LowerPaneView (Session& s)
    : session (s)
{
    setTitle ("Lower pane");
    session.addListener (this);
    title.setTooltip ("Switch this pane: Editor (E), Takes (T) or Mixer (X)");
    title.buildMenu = [this]
    {
        juce::PopupMenu m;
        for (auto pane : { LowerPane::Editor, LowerPane::Takes, LowerPane::Mixer, LowerPane::Smart, LowerPane::Grid, LowerPane::Sound })
            m.addItem (Session::lowerPaneName (pane), true, session.lowerPane() == pane, [this, pane] { session.setLowerPane (pane); });
        return m;
    };
    close.setTooltip ("Close the lower pane");
    close.onClick = [this] { session.setLowerPane (LowerPane::None); };
    addAndMakeVisible (title);
    addAndMakeVisible (close);
    refresh();
}

LowerPaneView::~LowerPaneView()
{
    session.removeListener (this);
}

void LowerPaneView::refresh()
{
    juce::String key;
    message.clear();
    const auto pane = session.lowerPane();

    if (pane == LowerPane::Mixer)
        key = "mixer";
    else if (pane == LowerPane::Smart)
        key = "smart";
    else if (pane == LowerPane::Sound)
        key = "sound";
    else if (pane == LowerPane::Grid)
        key = "grid";
    else if (pane == LowerPane::Takes)
    {
        const auto& sel = session.selectedRegions();
        const auto region = sel.isEmpty() ? juce::ValueTree() : doc::findById (session.root(), sel[0]);
        if (! region.hasType (ids::CLIP) || doc::kindOf (doc::trackOf (region)) == TrackKind::Group
            || region.getProperty (ids::pattern).toString().isNotEmpty())
            message = "Select an audio or instrument region to see its takes.";
        else
            key = "takes:" + sel[0];
    }
    else if (pane == LowerPane::Editor)
    {
        const auto& sel = session.selectedRegions();
        const auto region = sel.isEmpty() ? juce::ValueTree() : doc::findById (session.root(), sel[0]);
        if (! region.isValid() || ! region.hasType (ids::CLIP))
            message = "Select a region to edit it here.";
        else
        {
            const auto kind = doc::kindOf (doc::trackOf (region));
            const auto id = sel[0];
            if (kind == TrackKind::Audio)
                key = "audio:" + id;
            else if (kind == TrackKind::Drums && region.getProperty (ids::pattern).toString().isNotEmpty())
                key = "steps:" + id;
            else if (kind != TrackKind::Group)
                key = "notes:" + id;
        }
    }

    juce::String titleText = Session::lowerPaneName (pane);
    if (key.contains (":"))
    {
        const auto region = doc::findById (session.root(), key.fromFirstOccurrenceOf (":", false, false));
        titleText << ": " << region.getProperty (ids::name).toString();
    }
    title.setValue (titleText);

    if (key == shownKey && (body != nullptr || key.isEmpty()))
    {
        repaint();
        return;
    }
    shownKey = key;
    body.reset();

    const auto regionId = key.fromFirstOccurrenceOf (":", false, false);
    if (key == "mixer")
        body = std::make_unique<Mixer> (session);
    else if (key == "smart")
        body = std::make_unique<SmartControlsView> (session);
    else if (key == "sound")
        body = std::make_unique<SoundDesigner> (session);
    else if (key == "grid")
        body = std::make_unique<LiveGrid> (session);
    else if (key.startsWith ("audio:"))
        body = std::make_unique<AudioEditor> (session, regionId);
    else if (key.startsWith ("notes:"))
        body = std::make_unique<PianoRoll> (session, regionId);
    else if (key.startsWith ("steps:"))
        body = std::make_unique<StepSequencer> (session, regionId);
    else if (key.startsWith ("takes:"))
        body = std::make_unique<TakeFolder> (session, regionId);

    if (body != nullptr)
        addAndMakeVisible (*body);
    resized();
    repaint();
}

void LowerPaneView::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    g.fillAll (c.panel);
    g.setColour (c.canvas.withAlpha (0.5f));
    g.fillRect (0, headerHeight - 1, getWidth(), 1);
    if (body == nullptr && message.isNotEmpty())
    {
        g.setColour (c.dim);
        g.setFont (Theme::get().control());
        g.drawText (message, getLocalBounds().withTrimmedTop (headerHeight), juce::Justification::centred, false);
    }
}

void LowerPaneView::resized()
{
    auto header = getLocalBounds().removeFromTop (headerHeight).reduced (10, 6);
    close.setBounds (header.removeFromRight (header.getHeight()));
    title.setBounds (header.removeFromLeft (juce::jmin (header.getWidth(), juce::jmax (180, title.idealWidth()))));
    if (body != nullptr)
        body->setBounds (getLocalBounds().withTrimmedTop (headerHeight));
}
} // namespace take::ui
