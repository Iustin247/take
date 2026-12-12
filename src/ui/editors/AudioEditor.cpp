#include "ui/editors/Editors.h"
#include "core/Fades.h"
#include "engine/Dsp.h"
#include "engine/RegionProcessing.h"

namespace take::ui
{
namespace
{
    constexpr int toolbarH = 44;

    juce::String curveName (const juce::String& key)
    {
        const auto c = fadeCurveFromString (key);
        return c == FadeCurve::Sine ? "Sine" : c == FadeCurve::SCurve ? "S-curve" : "Linear";
    }
} // namespace

AudioEditor::AudioEditor (Session& s, const juce::String& id)
    : session (s), regionId (id)
{
    setTitle ("Audio editor");
    setWantsKeyboardFocus (true);
    session.addListener (this);
    region = doc::findById (session.root(), regionId);

    for (auto [button, label, prop] : { std::tuple { &fadeInShape, "Fade in", &ids::fadeInCurve },
                                        std::tuple { &fadeOutShape, "Fade out", &ids::fadeOutCurve } })
    {
        button->setLabel (label);
        const juce::Identifier id2 = *prop;
        button->buildMenu = [this, id2]
        {
            juce::PopupMenu m;
            for (auto [name, curve] : { std::pair { "Linear", FadeCurve::Linear }, std::pair { "Sine", FadeCurve::Sine },
                                        std::pair { "S-curve", FadeCurve::SCurve } })
            {
                const auto value = toString (curve);
                m.addItem (name, true, region.getProperty (id2).toString() == value, [this, id2, value]
                {
                    session.project().beginGesture ("Fade shape");
                    region.setProperty (id2, value, session.project().um());
                });
            }
            return m;
        };
        button->setTooltip (juce::String (label) + " shape: linear, sine or S-curve");
        addAndMakeVisible (button);
    }

    findButton.setLabel ("Find");
    findButton.setValue ("Off");
    findButton.setTooltip ("Show transients or silence before splitting");
    findButton.buildMenu = [this]
    {
        juce::PopupMenu m;
        m.addItem ("Off", true, finding == Find::Off, [this] { setFind (Find::Off); });
        m.addItem ("Transients", true, finding == Find::Transients, [this] { setFind (Find::Transients); });
        m.addItem ("Silence", true, finding == Find::Silence, [this] { setFind (Find::Silence); });
        return m;
    };
    addAndMakeVisible (findButton);

    amount.buildMenu = [this]
    {
        juce::PopupMenu m;
        if (finding == Find::Transients)
            for (int pct : { 20, 35, 50, 65, 80 })
                m.addItem (juce::String (pct) + "%", true, juce::roundToInt (sensitivity * 100) == pct, [this, pct]
                {
                    sensitivity = pct / 100.0;
                    refind();
                });
        else
            for (int db : { -30, -40, -45, -50, -60 })
                m.addItem (juce::String (db) + " dB", true, juce::roundToInt (thresholdDb) == db, [this, db]
                {
                    thresholdDb = db;
                    refind();
                });
        return m;
    };
    addChildComponent (amount);

    actions.setValue ("Actions");
    actions.setTooltip ("Split, remove silence, normalize, reverse");
    actions.buildMenu = [this] { return actionsMenu(); };
    addAndMakeVisible (actions);

    documentChanged();
}

AudioEditor::~AudioEditor()
{
    session.removeListener (this);
}

void AudioEditor::setFind (Find f)
{
    finding = f;
    refind();
}

void AudioEditor::refind()
{
    transients.clear();
    silence.clear();
    if (finding == Find::Transients)
        transients = processing::transientTicks (session.project(), session.assets(), region, sensitivity);
    else if (finding == Find::Silence)
        silence = processing::silentTicks (session.project(), session.assets(), region, thresholdDb, 0.25);

    findButton.setValue (finding == Find::Off ? "Off" : finding == Find::Transients ? "Transients" : "Silence");
    amount.setVisible (finding != Find::Off);
    amount.setLabel (finding == Find::Transients ? "Sensitivity" : "Below");
    amount.setValue (finding == Find::Transients ? juce::String (juce::roundToInt (sensitivity * 100)) + "%"
                                                 : juce::String (juce::roundToInt (thresholdDb)) + " dB");
    if (finding == Find::Transients)
        session.setStatus ("Found " + juce::String ((int) transients.size()) + " transients. Actions > Split at the transients cuts there.");
    else if (finding == Find::Silence)
        session.setStatus ("Found " + juce::String ((int) silence.size()) + " silent stretches. Actions > Remove the silence deletes them.");
    resized();
    repaint();
}

juce::PopupMenu AudioEditor::actionsMenu()
{
    juce::PopupMenu m;
    auto& s = session;
    const auto id = regionId;
    m.addItem ("Split at the transients", finding == Find::Transients && ! transients.empty(), false, [this]
    {
        session.project().beginGesture ("Split at transients");
        const auto r = processing::splitAtTransients (session.project(), session.assets(), region, sensitivity);
        session.setStatus (r.message);
        if (r.ok)
            session.selectRegions (r.made);
    });
    m.addItem ("Remove the silence", finding == Find::Silence && ! silence.empty(), false, [this]
    {
        session.project().beginGesture ("Remove silence");
        const auto r = processing::removeSilence (session.project(), session.assets(), region, thresholdDb, 0.25);
        session.setStatus (r.message);
        if (r.ok)
            session.selectRegions (r.made);
    });
    m.addSeparator();
    m.addItem ("Normalize", [&s, id]
    {
        s.project().beginGesture ("Normalize");
        s.setStatus (processing::normalize (s.project(), s.assets(), doc::findById (s.root(), id)).message);
    });
    m.addItem ("Reverse (new take)", [&s, id]
    {
        s.project().beginGesture ("Reverse");
        s.setStatus (processing::reverse (s.project(), s.assets(), doc::findById (s.root(), id)).message);
    });
    return m;
}

void AudioEditor::documentChanged()
{
    region = doc::findById (session.root(), regionId);
    if (! region.isValid())
        return;
    fadeInShape.setValue (curveName (region.getProperty (ids::fadeInCurve).toString()));
    fadeOutShape.setValue (curveName (region.getProperty (ids::fadeOutCurve).toString()));

    // Show the region's part of the recording with a margin either side.
    const auto tempo = session.tempo();
    const auto take = doc::activeTake (region);
    const double start = (double) take.getProperty (ids::assetOffset, 0.0) + tempo.ticksToSeconds ((double) doc::getTick (region, ids::offset));
    const double length = tempo.ticksToSeconds ((double) doc::getTick (region, ids::length));
    const double margin = juce::jmax (0.25, length * 0.12);
    viewStart = start - margin;
    viewEnd = start + length + margin;
    repaint();
}

juce::Rectangle<int> AudioEditor::waveArea() const
{
    return getLocalBounds().withTrimmedTop (toolbarH).reduced (12, 10);
}

double AudioEditor::secondsAtX (int x) const
{
    const auto r = waveArea();
    return viewStart + (viewEnd - viewStart) * (double) (x - r.getX()) / juce::jmax (1, r.getWidth());
}

int AudioEditor::xAtSeconds (double s) const
{
    const auto r = waveArea();
    return r.getX() + juce::roundToInt ((s - viewStart) / juce::jmax (1.0e-9, viewEnd - viewStart) * r.getWidth());
}

juce::Rectangle<int> AudioEditor::fadeInHandle() const
{
    const auto tempo = session.tempo();
    const auto take = doc::activeTake (region);
    const double start = (double) take.getProperty (ids::assetOffset, 0.0) + tempo.ticksToSeconds ((double) doc::getTick (region, ids::offset));
    const int x = xAtSeconds (start + (double) region.getProperty (ids::fadeIn, 0.0));
    return juce::Rectangle<int> (12, 12).withCentre ({ x, waveArea().getY() + 8 });
}

juce::Rectangle<int> AudioEditor::fadeOutHandle() const
{
    const auto tempo = session.tempo();
    const auto take = doc::activeTake (region);
    const double start = (double) take.getProperty (ids::assetOffset, 0.0) + tempo.ticksToSeconds ((double) doc::getTick (region, ids::offset));
    const double length = tempo.ticksToSeconds ((double) doc::getTick (region, ids::length));
    const int x = xAtSeconds (start + length - (double) region.getProperty (ids::fadeOut, 0.0));
    return juce::Rectangle<int> (12, 12).withCentre ({ x, waveArea().getY() + 8 });
}

juce::Rectangle<int> AudioEditor::gainHandle() const
{
    const auto w = waveArea();
    const double gain = region.getProperty (ids::gainDb, 0.0);
    const int y = w.getBottom() - juce::roundToInt ((gain + 24.0) / 48.0 * w.getHeight());
    const int x = (fadeInHandle().getCentreX() + fadeOutHandle().getCentreX()) / 2;
    return juce::Rectangle<int> (14, 10).withCentre ({ x, juce::jlimit (w.getY() + 20, w.getBottom() - 5, y) });
}

void AudioEditor::pressAt (juce::Point<int> p)
{
    grabKeyboardFocus();
    pressPos = p;
    drag = Drag::None;
    if (! region.isValid() || doc::isRegionLocked (region))
        return;
    if (fadeInHandle().expanded (4).contains (p))
    {
        drag = Drag::FadeIn;
        dragStartValue = region.getProperty (ids::fadeIn, 0.0);
        session.project().beginGesture ("Fade-in");
    }
    else if (fadeOutHandle().expanded (4).contains (p))
    {
        drag = Drag::FadeOut;
        dragStartValue = region.getProperty (ids::fadeOut, 0.0);
        session.project().beginGesture ("Fade-out");
    }
    else if (gainHandle().expanded (6).contains (p))
    {
        drag = Drag::Gain;
        dragStartValue = region.getProperty (ids::gainDb, 0.0);
        session.project().beginGesture ("Region gain");
    }
}

void AudioEditor::dragTo (juce::Point<int> p)
{
    if (drag == Drag::None)
        return;
    const double length = session.tempo().ticksToSeconds ((double) doc::getTick (region, ids::length));
    const double secondsPerPixel = (viewEnd - viewStart) / juce::jmax (1, waveArea().getWidth());
    const double dx = (p.x - pressPos.x) * secondsPerPixel;
    auto* um = session.project().um();

    if (drag == Drag::FadeIn)
    {
        const double other = region.getProperty (ids::fadeOut, 0.0);
        region.setProperty (ids::fadeIn, juce::jlimit (0.0, juce::jmax (0.0, length - other), std::round ((dragStartValue + dx) * 1000.0) / 1000.0), um);
    }
    else if (drag == Drag::FadeOut)
    {
        const double other = region.getProperty (ids::fadeIn, 0.0);
        region.setProperty (ids::fadeOut, juce::jlimit (0.0, juce::jmax (0.0, length - other), std::round ((dragStartValue - dx) * 1000.0) / 1000.0), um);
    }
    else
    {
        const double db = dragStartValue - (p.y - pressPos.y) * 48.0 / juce::jmax (1, waveArea().getHeight());
        region.setProperty (ids::gainDb, juce::jlimit (-24.0, 24.0, std::round (db * 10.0) / 10.0), um);
    }
}

void AudioEditor::release()
{
    drag = Drag::None;
}

void AudioEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    if (fadeInHandle().expanded (4).contains (p) || fadeOutHandle().expanded (4).contains (p))
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else if (gainHandle().expanded (6).contains (p))
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);
}

void AudioEditor::resized()
{
    auto bar = getLocalBounds().removeFromTop (toolbarH).reduced (12, 6);
    for (auto* b : { &fadeInShape, &fadeOutShape, &findButton })
    {
        b->setBounds (bar.removeFromLeft (juce::jmax (150, b->idealWidth())));
        bar.removeFromLeft (8);
    }
    if (amount.isVisible())
    {
        amount.setBounds (bar.removeFromLeft (juce::jmax (150, amount.idealWidth())));
        bar.removeFromLeft (8);
    }
    actions.setBounds (bar.removeFromRight (110));
}

void AudioEditor::paint (juce::Graphics& g)
{
    const auto& c = Theme::get().c();
    g.fillAll (c.panel);
    if (! region.isValid())
        return;

    const auto area = waveArea();
    g.setColour (c.well);
    g.fillRoundedRectangle (area.toFloat(), 8.0f);

    const auto take = doc::activeTake (region);
    const auto asset = session.assets().get (take.getProperty (ids::asset).toString());
    const auto tempo = session.tempo();
    const double regionStart = (double) take.getProperty (ids::assetOffset, 0.0) + tempo.ticksToSeconds ((double) doc::getTick (region, ids::offset));
    const double length = tempo.ticksToSeconds ((double) doc::getTick (region, ids::length));
    const auto colour = Theme::get().trackColour (doc::trackOf (region));

    const int x1 = xAtSeconds (regionStart), x2 = xAtSeconds (regionStart + length);
    g.setColour (colour.withAlpha (0.08f));
    g.fillRect (juce::Rectangle<int> (x1, area.getY(), x2 - x1, area.getHeight()));

    if (asset == nullptr)
    {
        g.setColour (c.dim);
        g.setFont (Theme::get().control());
        g.drawText ("The audio for this take is missing.", area, juce::Justification::centred, false);
        return;
    }

    const float mid = (float) area.getCentreY();
    const float half = (float) area.getHeight() * 0.45f;
    const float gain = dsp::dbToGain ((float) (double) region.getProperty (ids::gainDb, 0.0));
    const double fadeIn = region.getProperty (ids::fadeIn, 0.0), fadeOut = region.getProperty (ids::fadeOut, 0.0);
    const auto inCurve = fadeCurveFromString (region.getProperty (ids::fadeInCurve).toString());
    const auto outCurve = fadeCurveFromString (region.getProperty (ids::fadeOutCurve).toString());

    // Silence found: shaded first, under the waveform.
    for (const auto& [a, b] : silence)
    {
        const double sa = regionStart + tempo.ticksToSeconds ((double) (a - doc::getTick (region, ids::start)));
        const double sb = regionStart + tempo.ticksToSeconds ((double) (b - doc::getTick (region, ids::start)));
        g.setColour (c.dim.withAlpha (0.16f));
        g.fillRect (juce::Rectangle<int> (xAtSeconds (sa), area.getY(), xAtSeconds (sb) - xAtSeconds (sa), area.getHeight()));
    }

    for (int x = area.getX(); x < area.getRight(); ++x)
    {
        const double s0 = secondsAtX (x), s1 = secondsAtX (x + 1);
        const auto a = (std::int64_t) std::floor (s0 * asset->sampleRate);
        const auto b = std::max (a + 1, (std::int64_t) std::ceil (s1 * asset->sampleRate));
        auto range = asset->peakRange (0, a, b);
        if (asset->numChannels() > 1)
        {
            const auto other = asset->peakRange (1, a, b);
            range.min = juce::jmin (range.min, other.min);
            range.max = juce::jmax (range.max, other.max);
        }
        if (range.max == 0.0f && range.min == 0.0f)
            continue;

        // The source, faint.
        g.setColour (c.text.withAlpha (0.16f));
        g.fillRect ((float) x, mid - range.max * half, 1.0f, juce::jmax (1.0f, (range.max - range.min) * half));

        // The edited sound inside the region, with gain and fades: what plays.
        const double t = (s0 + s1) * 0.5 - regionStart;
        if (t >= 0.0 && t < length)
        {
            const float level = gain * (float) regionFadeGain (t, length, fadeIn, inCurve, fadeOut, outCurve);
            const float top = juce::jlimit (-1.0f, 1.0f, range.max * level), bottom = juce::jlimit (-1.0f, 1.0f, range.min * level);
            g.setColour (colour);
            g.fillRect ((float) x, mid - top * half, 1.0f, juce::jmax (1.0f, (top - bottom) * half));
        }
    }

    // Fade curves
    auto drawFade = [&] (double from, double to, bool in, FadeCurve curve)
    {
        if (to - from <= 0.0)
            return;
        juce::Path p;
        for (int i = 0; i <= 40; ++i)
        {
            const double x = (double) i / 40.0;
            const double gainAt = in ? take::fadeInShape (x, curve) : take::fadeOutShape (x, curve);
            const float px = (float) xAtSeconds (from + (to - from) * x);
            const float py = (float) area.getBottom() - (float) gainAt * (float) (area.getHeight() - 16) - 4.0f;
            if (i == 0)
                p.startNewSubPath (px, py);
            else
                p.lineTo (px, py);
        }
        g.setColour (c.text.withAlpha (0.75f));
        g.strokePath (p, juce::PathStrokeType (1.5f));
    };
    drawFade (regionStart, regionStart + fadeIn, true, inCurve);
    drawFade (regionStart + length - fadeOut, regionStart + length, false, outCurve);

    // Region edges
    g.setColour (colour);
    g.fillRect (x1, area.getY(), 1, area.getHeight());
    g.fillRect (x2, area.getY(), 1, area.getHeight());

    // Transients found
    g.setColour (c.accent);
    for (auto t : transients)
    {
        const double s = regionStart + tempo.ticksToSeconds ((double) (t - doc::getTick (region, ids::start)));
        g.fillRect (xAtSeconds (s), area.getY() + 4, 1, area.getHeight() - 8);
    }

    // Handles: fades and gain
    const bool locked = doc::isRegionLocked (region);
    for (const auto& h : { fadeInHandle(), fadeOutHandle() })
    {
        g.setColour (locked ? c.dim : c.text);
        g.fillRect (h.reduced (1));
    }
    const auto gh = gainHandle();
    g.setColour (c.text.withAlpha (0.35f));
    g.fillRect (x1, gh.getCentreY(), x2 - x1, 1);
    g.setColour (locked ? c.dim : c.text);
    g.fillRoundedRectangle (gh.toFloat(), 3.0f);
    {
        const auto label = formatDb (region.getProperty (ids::gainDb, 0.0));
        g.setFont (Theme::get().mono (11.0f));
        const auto box = juce::Rectangle<int> (gh.getRight() + 6, gh.getCentreY() - 9, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), label) + 12, 18);
        g.setColour (c.well.withAlpha (0.85f));
        g.fillRoundedRectangle (box.toFloat(), 5.0f);
        g.setColour (c.text);
        g.drawText (label, box, juce::Justification::centred, false);
    }

    // Info line
    g.setColour (c.dim);
    g.setFont (Theme::get().label());
    const auto info = take.getProperty (ids::label).toString() + ",  " + juce::String (length, 2) + " s"
                    + (locked ? ",  locked" : "");
    g.drawText (info, area.reduced (10, 6).removeFromBottom (16), juce::Justification::bottomLeft, false);

    if (hasKeyboardFocus (false))
        drawFocusRing (g, area.toFloat(), 8.0f);
}
} // namespace take::ui
