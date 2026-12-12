#include "ui/editors/TakeFolder.h"
#include "core/Comp.h"

namespace take::ui
{
namespace
{
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }
}

TakeFolder::TakeFolder (Session& s, const juce::String& id)
    : session (s), regionId (id)
{
    setTitle ("Take folder");
    session.addListener (this);
}

TakeFolder::~TakeFolder()
{
    session.removeListener (this);
}

juce::ValueTree TakeFolder::region() const
{
    return doc::findById (session.root(), regionId);
}

std::vector<juce::ValueTree> TakeFolder::takes() const
{
    std::vector<juce::ValueTree> list;
    for (const auto& c : region())
        if (c.hasType (ids::TAKE))
            list.push_back (c);
    return list;
}

int TakeFolder::numTakes() const
{
    return (int) takes().size();
}

juce::Rectangle<int> TakeFolder::compBounds() const
{
    return { labelWidth + 12, hintHeight, juce::jmax (10, getWidth() - labelWidth - 24), compHeight - 6 };
}

juce::Rectangle<int> TakeFolder::laneBounds (int i) const
{
    const auto comp = compBounds();
    return { comp.getX(), hintHeight + compHeight + 6 + i * laneHeight - scrollY, comp.getWidth(), laneHeight - 6 };
}

juce::Rectangle<int> TakeFolder::labelBounds (int i) const
{
    const auto lane = laneBounds (i);
    return { 10, lane.getY(), labelWidth - 4, lane.getHeight() };
}

Tick TakeFolder::tickAtX (int x) const
{
    const auto clip = region();
    const auto lane = compBounds();
    const Tick offset = doc::getTick (clip, ids::offset), length = doc::getTick (clip, ids::length);
    const double frac = juce::jlimit (0.0, 1.0, (double) (x - lane.getX()) / juce::jmax (1, lane.getWidth()));
    // Snap in song time, so parts line up with the grid of the arrangement.
    const Tick start = doc::getTick (clip, ids::start);
    const Tick songTick = session.snapped (start + (Tick) std::llround (frac * (double) length));
    return offset + juce::jlimit<Tick> (0, length, songTick - start);
}

int TakeFolder::xForTick (Tick t) const
{
    const auto clip = region();
    const auto lane = compBounds();
    const Tick offset = doc::getTick (clip, ids::offset), length = juce::jmax<Tick> (1, doc::getTick (clip, ids::length));
    return lane.getX() + (int) std::llround ((double) (t - offset) / (double) length * lane.getWidth());
}

void TakeFolder::swipe (int takeIndex, int fromX, int toX)
{
    const auto list = takes();
    if (takeIndex < 0 || takeIndex >= (int) list.size())
        return;
    const Tick a = tickAtX (std::min (fromX, toX)), b = tickAtX (std::max (fromX, toX));
    if (b <= a)
        return;
    session.project().beginGesture ("Comp");
    if (comp::useTake (session.project(), region(), idOf (list[(size_t) takeIndex]), a, b))
        session.setStatus ("Using " + list[(size_t) takeIndex].getProperty (ids::label).toString() + " from "
                           + session.tempo().formatBarBeat (doc::getTick (region(), ids::start) + a - doc::getTick (region(), ids::offset)) + ".");
    else
        session.setStatus ("The region is locked.");
}

void TakeFolder::useWhole (int takeIndex)
{
    const auto list = takes();
    if (takeIndex < 0 || takeIndex >= (int) list.size())
        return;
    session.project().beginGesture ("Use take");
    if (comp::useWholeTake (session.project(), region(), idOf (list[(size_t) takeIndex])))
        session.setStatus ("Using all of " + list[(size_t) takeIndex].getProperty (ids::label).toString() + ".");
}

void TakeFolder::paintTake (juce::Graphics& g, const juce::ValueTree& take, juce::Rectangle<int> r, juce::Colour colour, bool audio) const
{
    const auto clip = region();
    const auto tempo = session.tempo();
    const Tick offset = doc::getTick (clip, ids::offset), length = doc::getTick (clip, ids::length);
    g.setColour (colour);
    if (audio)
    {
        const auto asset = session.assets().get (take.getProperty (ids::asset).toString());
        if (asset == nullptr)
            return;
        const double sr = asset->sampleRate;
        const double startSeconds = (double) take.getProperty (ids::assetOffset, 0.0) + tempo.ticksToSeconds ((double) offset);
        const double secondsPerPixel = tempo.ticksToSeconds ((double) length) / juce::jmax (1, r.getWidth());
        const float mid = (float) r.getCentreY(), half = (float) r.getHeight() * 0.48f;
        for (int x = 0; x < r.getWidth(); ++x)
        {
            const auto from = (std::int64_t) ((startSeconds + x * secondsPerPixel) * sr);
            const auto to = (std::int64_t) ((startSeconds + (x + 1) * secondsPerPixel) * sr);
            const auto step = std::max<std::int64_t> (1, (to - from) / 64);
            float peak = 0.0f;
            for (auto i = std::max<std::int64_t> (0, from); i < std::min (to, asset->numSamples()); i += step)
                for (int ch = 0; ch < asset->numChannels(); ++ch)
                    peak = std::max (peak, std::abs (asset->audio.getSample (ch, (int) i)));
            const float h = juce::jmax (0.5f, juce::jmin (1.0f, peak) * half);
            g.fillRect ((float) (r.getX() + x), mid - h, 1.0f, 2.0f * h);
        }
        return;
    }

    // Notes, pitch range fitted to the take.
    int lo = 127, hi = 0;
    for (const auto& n : take)
        if (n.hasType (ids::NOTE))
        {
            lo = std::min (lo, (int) n.getProperty (ids::p));
            hi = std::max (hi, (int) n.getProperty (ids::p));
        }
    if (hi < lo)
        return;
    const float rowH = juce::jmin (5.0f, (float) (r.getHeight() - 4) / (float) (hi - lo + 1));
    for (const auto& n : take)
    {
        if (! n.hasType (ids::NOTE))
            continue;
        const Tick t = doc::getTick (n, ids::t);
        if (t + doc::getTick (n, ids::d) < offset || t > offset + length)
            continue;
        const int x1 = xForTick (t) - compBounds().getX() + r.getX();
        const int x2 = xForTick (t + doc::getTick (n, ids::d)) - compBounds().getX() + r.getX();
        const float y = (float) r.getBottom() - 2.0f - (float) ((int) n.getProperty (ids::p) - lo + 1) * rowH;
        g.fillRoundedRectangle ((float) x1, y, (float) juce::jmax (2, x2 - x1 - 1), juce::jmax (2.0f, rowH - 1.0f), 1.0f);
    }
}

void TakeFolder::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    const auto clip = region();
    if (! clip.isValid())
        return;
    const auto track = doc::trackOf (clip);
    const bool audio = doc::kindOf (track) == TrackKind::Audio;
    const auto colour = Theme::get().trackColour (track);
    const auto list = takes();
    auto segments = comp::segments (clip);
    const bool comped = ! segments.empty();
    if (! comped)
        segments.push_back ({ idOf (doc::activeTake (clip)), doc::getTick (clip, ids::offset),
                              doc::getTick (clip, ids::offset) + doc::getTick (clip, ids::length) });

    g.setColour (c.dim);
    g.setFont (Theme::get().label());
    g.drawFittedText (list.size() > 1 ? "Swipe across a take to use that part. Click a take's name to use all of it."
                                      : "This region has one take. Record with Cycle on to get more.",
                      juce::Rectangle<int> (labelWidth + 12, 0, getWidth() - labelWidth - 24, hintHeight), juce::Justification::centredLeft, 1, 0.9f);

    // The comp: which take plays where.
    const auto comp = compBounds();
    g.setColour (c.text);
    g.setFont (Theme::get().sans (13.0f, true));
    g.drawText (comped ? "Comp" : "Playing", juce::Rectangle<int> (10, comp.getY(), labelWidth - 4, comp.getHeight()), juce::Justification::centredLeft, false);
    g.setColour (c.well);
    g.fillRoundedRectangle (comp.toFloat(), 5.0f);
    for (const auto& s : segments)
    {
        int index = 0;
        for (size_t i = 0; i < list.size(); ++i)
            if (idOf (list[i]) == s.take)
                index = (int) i;
        const int x1 = xForTick (s.start), x2 = xForTick (s.end);
        auto part = juce::Rectangle<int> (x1, comp.getY(), juce::jmax (2, x2 - x1 - 1), comp.getHeight());
        g.setColour (colour);
        g.fillRoundedRectangle (part.toFloat(), 5.0f);
        g.setColour (c.ink);
        g.setFont (Theme::get().sans (11.5f, true));
        g.drawFittedText ("Take " + juce::String (index + 1), part.reduced (7, 0), juce::Justification::centredLeft, 1, 0.9f);
    }

    // The takes, the parts in use bright.
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (0, hintHeight + compHeight, getWidth(), getHeight() - hintHeight - compHeight);
    for (size_t i = 0; i < list.size(); ++i)
    {
        const auto lane = laneBounds ((int) i);
        if (lane.getBottom() < hintHeight + compHeight || lane.getY() > getHeight())
            continue;
        const auto label = labelBounds ((int) i);
        const bool playing = std::any_of (segments.begin(), segments.end(), [&] (const comp::Segment& s) { return s.take == idOf (list[i]); });
        g.setColour (playing ? c.text : c.dim);
        g.setFont (Theme::get().sans (13.0f, playing));
        g.drawText (list[i].getProperty (ids::label).toString(), label.withTrimmedBottom (label.getHeight() / 2), juce::Justification::bottomLeft, true);
        g.setColour (c.dim);
        g.setFont (Theme::get().label());
        g.drawText (list[i].getProperty (ids::source).toString(), label.withTrimmedTop (label.getHeight() / 2), juce::Justification::topLeft, true);

        g.setColour (c.well);
        g.fillRoundedRectangle (lane.toFloat(), 5.0f);
        paintTake (g, list[i], lane.reduced (0, 3), colour.withAlpha (0.35f), audio);
        for (const auto& s : segments)
            if (s.take == idOf (list[i]))
            {
                juce::Graphics::ScopedSaveState part (g);
                const int x1 = xForTick (s.start), x2 = xForTick (s.end);
                g.reduceClipRegion (x1, lane.getY(), x2 - x1, lane.getHeight());
                g.setColour (colour.withAlpha (0.22f));
                g.fillRoundedRectangle (lane.toFloat(), 5.0f);
                paintTake (g, list[i], lane.reduced (0, 3), colour, audio);
            }

        if (dragLane == (int) i)
        {
            const int x1 = std::min (dragFromX, dragToX), x2 = std::max (dragFromX, dragToX);
            g.setColour (c.selection.withAlpha (0.25f));
            g.fillRect (x1, lane.getY(), x2 - x1, lane.getHeight());
            g.setColour (c.selection);
            g.drawRect (x1, lane.getY(), x2 - x1, lane.getHeight(), 1);
        }
    }
}

void TakeFolder::mouseDown (const juce::MouseEvent& e)
{
    dragLane = -1;
    for (int i = 0; i < numTakes(); ++i)
    {
        if (labelBounds (i).contains (e.getPosition()))
        {
            useWhole (i);
            return;
        }
        if (laneBounds (i).contains (e.getPosition()))
        {
            dragLane = i;
            dragFromX = dragToX = e.x;
            repaint();
            return;
        }
    }
}

void TakeFolder::mouseDrag (const juce::MouseEvent& e)
{
    if (dragLane < 0)
        return;
    dragToX = juce::jlimit (compBounds().getX(), compBounds().getRight(), e.x);
    repaint();
}

void TakeFolder::mouseUp (const juce::MouseEvent&)
{
    if (dragLane >= 0 && std::abs (dragToX - dragFromX) > 2)
        swipe (dragLane, dragFromX, dragToX);
    dragLane = -1;
    repaint();
}

void TakeFolder::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const int content = numTakes() * laneHeight;
    const int visible = getHeight() - hintHeight - compHeight - 6;
    scrollY = juce::jlimit (0, juce::jmax (0, content - visible), scrollY - (int) (w.deltaY * 120.0f));
    repaint();
}
} // namespace take::ui
