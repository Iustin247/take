#include "ui/panes/Inspector.h"
#include "core/Patch.h"
#include "core/PatternEdits.h"
#include "core/Quantize.h"
#include "core/RegionEdits.h"
#include "engine/Recording.h"
#include "ui/panes/PluginMenus.h"
#include "ui/panes/Panes.h"

namespace take::ui
{
namespace
{
    constexpr int pad = 14;
    constexpr int headerH = 30;
    constexpr int fieldH = 30;
    constexpr int knobH = 72;
    constexpr int dropdownH = 32;
    constexpr int infoH = 22;

    juce::String seconds (double s) { return juce::String (s * 1000.0, 0) + " ms"; }

    juce::String gridName (Tick g)
    {
        if (g <= 0) return "Off";
        if (g == 960) return "1/4";
        if (g == 480) return "1/8";
        if (g == 240) return "1/16";
        if (g == 120) return "1/32";
        if (g == 320) return "1/8 triplet";
        if (g == 160) return "1/16 triplet";
        return juce::String (g) + " ticks";
    }
} // namespace

Inspector::Inspector (Session& s)
    : session (s)
{
    setTitle ("Inspector");
    session.addListener (this);
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);
    rebuild();
}

Inspector::~Inspector()
{
    session.removeListener (this);
}

// What the track section's controls depend on: its plugins and its sampler.
juce::String Inspector::structureOf (const juce::ValueTree& track) const
{
    juce::String key;
    for (const auto& insert : track.getChildWithName (ids::INSERTS))
        key << insert.getProperty (ids::id).toString() << insert.getProperty (ids::fx).toString() << plugins::numControls (insert) << ";";
    const auto sampler = track.getChildWithName (ids::SAMPLER);
    key << (sampler.isValid() ? "sampler:" + sampler.getProperty (ids::smode).toString() : juce::String());
    return key;
}

void Inspector::documentChanged()
{
    // Rebuild when the selected things went away or changed kind; otherwise just refresh values.
    const auto region = doc::findById (session.root(), regionShown);
    const auto track = doc::findById (session.root(), trackShown);
    if ((regionShown.isNotEmpty() && ! region.isValid()) || (trackShown.isNotEmpty() && ! track.isValid())
        || (track.isValid() && structureOf (track) != structureShown))
    {
        rebuild();
        return;
    }
    for (auto& [fn, button] : dropdownValues)
        button->setValue (fn());
    content.repaint();
    for (auto& c : owned)
        c->repaint();
}

ValueControl* Inspector::control (const juce::String& name)
{
    for (auto& c : owned)
        if (auto* v = dynamic_cast<ValueControl*> (c.get()); v != nullptr && v->binding().name == name)
            return v;
    return nullptr;
}

juce::TextEditor* Inspector::nameField (bool region)
{
    int seen = 0;
    for (auto& c : owned)
        if (auto* e = dynamic_cast<juce::TextEditor*> (c.get()))
        {
            if ((region && regionShown.isNotEmpty() && seen == 0) || (! region && (regionShown.isEmpty() || seen == 1)))
                return e;
            ++seen;
        }
    return nullptr;
}

void Inspector::addSection (const juce::String& title)
{
    rows.push_back ({ Row::Header, title, {}, {} });
}

void Inspector::addInfo (std::function<juce::String()> text)
{
    rows.push_back ({ Row::Info, {}, {}, std::move (text) });
}

juce::TextEditor* Inspector::addNameField (juce::ValueTree node, const juce::String& title)
{
    auto editor = std::make_unique<juce::TextEditor>();
    auto* e = editor.get();
    e->setTitle (title);
    e->setFont (Theme::get().sans (13.0f, true));
    e->setText (node.getProperty (ids::name).toString(), false);
    e->setIndents (8, 6);
    auto commit = [this, e, node, title] () mutable
    {
        const auto text = e->getText().trim();
        if (text.isNotEmpty() && text != node.getProperty (ids::name).toString())
        {
            session.project().beginGesture ("Rename");
            node.setProperty (ids::name, text, session.project().um());
        }
    };
    e->onReturnKey = commit;
    e->onFocusLost = commit;
    e->onEscapeKey = [e, node] { e->setText (node.getProperty (ids::name).toString(), false); };
    content.addAndMakeVisible (e);
    owned.push_back (std::move (editor));
    rows.push_back ({ Row::Field, title, { e }, {} });
    return e;
}

Knob* Inspector::addKnob (Binding b)
{
    auto knob = std::make_unique<Knob> (session);
    knob->setBinding (std::move (b));
    auto* k = knob.get();
    content.addAndMakeVisible (k);
    owned.push_back (std::move (knob));
    if (rows.empty() || rows.back().kind != Row::Knobs || rows.back().items.size() >= 4)
        rows.push_back ({ Row::Knobs, {}, {}, {} });
    rows.back().items.push_back (k);
    return k;
}

DropdownButton* Inspector::addDropdown (const juce::String& label, std::function<juce::String()> value, std::function<juce::PopupMenu()> menu)
{
    auto button = std::make_unique<DropdownButton> (label);
    auto* b = button.get();
    b->setLabel (label);
    b->setValue (value());
    b->buildMenu = std::move (menu);
    content.addAndMakeVisible (b);
    owned.push_back (std::move (button));
    dropdownValues.push_back ({ std::move (value), b });
    rows.push_back ({ Row::Dropdown, label, { b }, {} });
    return b;
}

void Inspector::rebuild()
{
    owned.clear();
    rows.clear();
    dropdownValues.clear();
    content.removeAllChildren();

    auto& project = session.project();
    const auto tempo = session.tempo();
    const auto& sel = session.selectedRegions();
    auto region = sel.isEmpty() ? juce::ValueTree() : doc::findById (session.root(), sel[0]);
    auto track = region.isValid() ? doc::trackOf (region) : doc::findById (session.root(), session.selectedTrack());
    regionShown = region.isValid() ? sel[0] : juce::String();
    trackShown = track.isValid() ? track.getProperty (ids::id).toString() : juce::String();
    structureShown = track.isValid() ? structureOf (track) : juce::String();

    // ---- Region
    if (region.isValid())
    {
        addSection (sel.size() > 1 ? "Region (" + juce::String (sel.size()) + " selected)" : "Region");
        addNameField (region, "Region name");
        addInfo ([region, tempo]
        {
            const Tick start = doc::getTick (region, ids::start), length = doc::getTick (region, ids::length);
            const double bars = (double) length / (double) tempo.ticksPerBar();
            return "Starts at " + tempo.formatBarBeat (start) + ", " + juce::String (bars, bars == std::floor (bars) ? 0 : 2)
                 + (bars == 1.0 ? " bar" : " bars") + (doc::isRegionLocked (region) ? ", locked" : "");
        });

        const auto kind = doc::kindOf (track);
        if (kind == TrackKind::Audio)
        {
            addKnob (propertyBinding (session, region, ids::gainDb, "Gain", -24.0, 24.0, 0.0, formatDb, false, true));
            addKnob (propertyBinding (session, region, ids::fadeIn, "Fade in", 0.0, 4.0, 0.0, seconds));
            addKnob (propertyBinding (session, region, ids::fadeOut, "Fade out", 0.0, 4.0, 0.0, seconds));
            for (auto [label, prop] : { std::pair { "Fade-in shape", &ids::fadeInCurve }, std::pair { "Fade-out shape", &ids::fadeOutCurve } })
            {
                const juce::Identifier id = *prop;
                addDropdown (label, [region, id]
                {
                    const auto c = fadeCurveFromString (region.getProperty (id).toString());
                    return c == FadeCurve::Sine ? juce::String ("Sine") : c == FadeCurve::SCurve ? juce::String ("S-curve") : juce::String ("Linear");
                }, [this, region, id]
                {
                    juce::PopupMenu m;
                    for (auto [name, curve] : { std::pair { "Linear", FadeCurve::Linear }, std::pair { "Sine", FadeCurve::Sine },
                                                std::pair { "S-curve", FadeCurve::SCurve } })
                    {
                        auto r = region;
                        const auto value = toString (curve);
                        m.addItem (name, true, r.getProperty (id).toString() == value, [this, r, id, value] () mutable
                        {
                            session.project().beginGesture ("Fade shape");
                            r.setProperty (id, value, session.project().um());
                        });
                    }
                    return m;
                });
            }
        }
        else if (region.getProperty (ids::pattern).toString().isEmpty())
        {
            addKnob (propertyBinding (session, region, ids::transpose, "Transpose", -24.0, 24.0, 0.0,
                                      [] (double v) { const int st = juce::roundToInt (v); return (st > 0 ? "+" : "") + juce::String (st) + " st"; },
                                      false, true));
            addKnob (propertyBinding (session, region, ids::velScale, "Velocity", 0.0, 2.0, 1.0, formatPercent));
            // Quantize: choosing a grid quantizes from the performed onsets, so it can be changed freely.
            addDropdown ("Quantize", [region] { return gridName (doc::getTick (region, ids::qGrid)); }, [this, region]
            {
                juce::PopupMenu m;
                for (Tick g : { (Tick) 0, (Tick) 960, (Tick) 480, (Tick) 240, (Tick) 120, (Tick) 320, (Tick) 160 })
                {
                    const auto id = region.getProperty (ids::id).toString();
                    m.addItem (gridName (g), true, doc::getTick (region, ids::qGrid) == g, [this, id, g]
                    {
                        session.project().beginGesture ("Quantize");
                        const double strength = doc::findById (session.root(), id).getProperty (ids::qStrength, 1.0);
                        edits::quantize (session.project(), { id }, g, g > 0 ? strength : 0.0);
                        doc::findById (session.root(), id).setProperty (ids::qGrid, (juce::int64) g, session.project().um());
                    });
                }
                return m;
            });
            auto strength = propertyBinding (session, region, ids::qStrength, "Strength", 0.0, 1.0, 1.0, formatPercent);
            const auto regionId = region.getProperty (ids::id).toString();
            auto set = strength.set;
            strength.set = [this, set, regionId] (double v) mutable
            {
                set (v);
                const auto r = doc::findById (session.root(), regionId);
                const Tick g = doc::getTick (r, ids::qGrid);
                if (g > 0)
                    edits::quantize (session.project(), { regionId }, g, v);
            };
            addKnob (strength);
        }
        else
        {
            addInfo ([this, region]
            {
                const auto pattern = patterns::patternAtBar (session.root(), region, 0);
                const int users = patterns::usersOf (session.root(), pattern.getProperty (ids::id).toString());
                return "Pattern: " + pattern.getProperty (ids::name).toString()
                     + (users > 1 ? ", shared by " + juce::String (users) + " regions" : juce::String());
            });
        }

        // Takes (audio recordings, processed versions)
        juce::StringArray takeIds;
        for (const auto& t : region)
            if (t.hasType (ids::TAKE))
                takeIds.add (t.getProperty (ids::id).toString());
        if (takeIds.size() > 1)
        {
            addDropdown ("Take", [region] { return doc::activeTake (region).getProperty (ids::label).toString(); }, [this, region]
            {
                juce::PopupMenu m;
                for (const auto& t : region)
                {
                    if (! t.hasType (ids::TAKE))
                        continue;
                    const auto id = t.getProperty (ids::id).toString();
                    auto r = region;
                    m.addItem (t.getProperty (ids::label).toString(), true, doc::activeTake (region) == t, [this, r, id] () mutable
                    {
                        session.project().beginGesture ("Choose take");
                        r.setProperty (ids::activeTake, id, session.project().um());
                    });
                }
                return m;
            });
        }
    }

    // ---- Track
    if (track.isValid())
    {
        addSection ("Track");
        addNameField (track, "Track name");
        const auto kind = doc::kindOf (track);

        if (kind == TrackKind::Midi)
        {
            // Sampler: Off (the synth plays), Classic or Slice, from one of the song's recordings.
            auto samplerMode = [track]
            {
                const auto s = track.getChildWithName (ids::SAMPLER);
                return ! s.isValid() ? juce::String ("Off") : s.getProperty (ids::smode).toString() == "slice" ? juce::String ("Slice") : juce::String ("Classic");
            };
            addDropdown ("Sampler", samplerMode, [this, track]
            {
                juce::PopupMenu m;
                const auto current = track.getChildWithName (ids::SAMPLER);
                m.addItem ("Off (the synth plays)", true, ! current.isValid(), [this, track] () mutable
                {
                    session.project().beginGesture ("Sampler");
                    if (auto s = track.getChildWithName (ids::SAMPLER); s.isValid())
                        track.removeChild (s, session.project().um());
                });
                for (const auto& asset : doc::container (session.root(), ids::ASSETS))
                {
                    const auto assetId = asset.getProperty (ids::id).toString();
                    const bool chosen = current.isValid() && current.getProperty (ids::asset).toString() == assetId;
                    m.addItem ("Classic: " + asset.getProperty (ids::file).toString().upToLastOccurrenceOf (".", false, false), true, chosen,
                               [this, track, assetId] () mutable
                    {
                        session.project().beginGesture ("Sampler");
                        auto s = track.getOrCreateChildWithName (ids::SAMPLER, session.project().um());
                        s.setProperty (ids::smode, "classic", session.project().um());
                        s.setProperty (ids::asset, assetId, session.project().um());
                    });
                }
                if (current.isValid() && current.getProperty (ids::slices).toString().isNotEmpty())
                    m.addItem ("Slice (one key per slice from C1)", true, current.getProperty (ids::smode).toString() == "slice", [this, track] () mutable
                    {
                        session.project().beginGesture ("Sampler");
                        track.getChildWithName (ids::SAMPLER).setProperty (ids::smode, "slice", session.project().um());
                    });
                return m;
            });
            if (auto sampler = track.getChildWithName (ids::SAMPLER); sampler.isValid())
            {
                addKnob (propertyBinding (session, sampler, ids::rootKey, "Root key", 24.0, 96.0, 60.0,
                                          [] (double v) { return pitchName (juce::roundToInt (v)); }));
                addKnob (propertyBinding (session, sampler, ids::attackMs, "Attack", 0.0, 2000.0, 2.0, [] (double v) { return juce::String (juce::roundToInt (v)) + " ms"; }));
                addKnob (propertyBinding (session, sampler, ids::releaseMs, "Release", 0.0, 5000.0, 50.0, [] (double v) { return juce::String (juce::roundToInt (v)) + " ms"; }));
            }

            addDropdown ("Sound", [this, track]
            {
                const auto patch = doc::findById (session.root(), track.getProperty (ids::patch).toString());
                return patch.isValid() ? patch.getProperty (ids::name).toString() : juce::String ("Felt Keys");
            }, [this, track]
            {
                juce::PopupMenu m;
                for (const auto& sound : factorySounds())
                {
                    const auto name = sound.name;
                    auto t = track;
                    m.addItem (name, [this, t, name] () mutable
                    {
                        // A new copy of the factory sound for this track only.
                        session.project().beginGesture ("Choose sound");
                        const auto id = session.project().newId ('p');
                        doc::container (session.root(), ids::PATCHES).appendChild (patchToTree (*findFactorySound (name), id), session.project().um());
                        t.setProperty (ids::patch, id, session.project().um());
                    });
                }
                return m;
            });
        }

        if (kind == TrackKind::Audio)
        {
            addDropdown ("Input", [track]
            {
                int first = 0, num = 1;
                recording::parseInput (track.getProperty (ids::input).toString(), first, num);
                return num == 2 ? juce::String (first + 1) + "+" + juce::String (first + 2) : juce::String (first + 1);
            }, [this, track]
            {
                juce::PopupMenu m;
                m.addSectionHeader ("Record from input");
                for (const auto& choice : recording::inputChoices (juce::jmax (2, session.numInputChannels())))
                {
                    auto t = track;
                    m.addItem (choice.contains ("+") ? "Inputs " + choice + " (stereo)" : "Input " + choice, [this, t, choice] () mutable
                    {
                        session.project().beginGesture ("Input");
                        t.setProperty (ids::input, choice, session.project().um());
                    });
                }
                return m;
            });
        }

        addKnob (gainBinding (session, track, ids::gainDb, "Volume"));
        addKnob (propertyBinding (session, track, ids::pan, "Pan", -1.0, 1.0, 0.0, formatPan, false, true));
        addKnob (propertyBinding (session, track, ids::reverbSend, "Reverb", 0.0, 1.0, 0.0, formatPercent));
        addKnob (propertyBinding (session, track, ids::echoSend, "Echo", 0.0, 1.0, 0.0, formatPercent));

        addSection ("Tone");
        auto eq = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB"; };
        addKnob (propertyBinding (session, track, ids::eqLow, "Low", -12.0, 12.0, 0.0, eq, false, true));
        addKnob (propertyBinding (session, track, ids::eqMid, "Mid", -12.0, 12.0, 0.0, eq, false, true));
        addKnob (propertyBinding (session, track, ids::eqHigh, "High", -12.0, 12.0, 0.0, eq, false, true));

        addDropdown ("Compressor", [track] { return (bool) track.getProperty (ids::compOn, false) ? juce::String ("On") : juce::String ("Off"); },
                     [this, track]
        {
            juce::PopupMenu m;
            for (bool on : { false, true })
            {
                auto t = track;
                m.addItem (on ? "On" : "Off", true, (bool) track.getProperty (ids::compOn, false) == on, [this, t, on] () mutable
                {
                    session.project().beginGesture ("Compressor");
                    t.setProperty (ids::compOn, on, session.project().um());
                });
            }
            return m;
        });
        addKnob (propertyBinding (session, track, ids::compThresh, "Threshold", -60.0, 0.0, -18.0, formatDb));
        addKnob (propertyBinding (session, track, ids::delayMix, "Delay", 0.0, 1.0, 0.0, formatPercent));
        addKnob (propertyBinding (session, track, ids::delayFb, "Repeats", 0.0, 0.95, 0.35, formatPercent));

        // ---- Plugins (spec section 9)
        addSection ("Plugins");
        int number = 0;
        for (const auto& insertNode : track.getChildWithName (ids::INSERTS))
        {
            auto insert = insertNode;
            ++number;
            addDropdown (juce::String (number), [insert]
            {
                return plugins::nameOf (insert) + ((bool) insert.getProperty (ids::fxOn, true) ? juce::String() : juce::String (" (off)"));
            }, [this, insert] { return pluginmenus::insertMenu (session, insert); });
            for (int n = 0; n < plugins::numControls (insert); ++n)
            {
                const auto info = plugins::controlInfo (insert, n);
                auto b = propertyBinding (session, insert, plugins::controlId (n), plugins::controlName (insert, n),
                                          info.minValue, info.maxValue, info.defaultValue,
                                          [info] (double v) { return formatFxValue (info, (float) v); }, info.logarithmic);
                if (info.choice)
                {
                    auto set = b.set;
                    b.set = [set] (double v) mutable { set (std::round (v)); };
                }
                addKnob (b);
            }
        }
        if (number < kMaxInserts)
            addDropdown ({}, [] { return juce::String ("Add plugin"); }, [this, track] { return pluginmenus::addMenu (session, track); });
    }

    if (! region.isValid() && ! track.isValid())
    {
        addSection ("Song");
        addInfo ([] { return "Select a region or a track to see its settings."; });
        addKnob (gainBinding (session, session.root(), ids::mainGainDb, "Main"));
        addKnob (gainBinding (session, session.root(), ids::reverbReturnDb, "Reverb return"));
        addKnob (gainBinding (session, session.root(), ids::echoReturnDb, "Echo return"));
    }

    juce::ignoreUnused (project);
    resized();
    repaint();
}

void Inspector::paint (juce::Graphics& g)
{
    g.fillAll (Theme::get().c().panel);
}

void Inspector::resized()
{
    viewport.setBounds (getLocalBounds());
    const int w = getWidth() - 8;
    int y = 6;
    struct Painted
    {
        juce::String text;
        juce::Rectangle<int> area;
        bool header;
        std::function<juce::String()> fn;
    };
    std::vector<Painted> labels;

    for (auto& row : rows)
    {
        switch (row.kind)
        {
            case Row::Header:
                labels.push_back ({ row.title, { pad, y + 8, w - 2 * pad, headerH - 8 }, true, {} });
                y += headerH;
                break;
            case Row::Field:
                row.items[0]->setBounds (pad, y, w - 2 * pad, fieldH);
                y += fieldH + 6;
                break;
            case Row::Info:
                labels.push_back ({ {}, { pad, y, w - 2 * pad, infoH }, false, row.text });
                y += infoH + 4;
                break;
            case Row::Dropdown:
                row.items[0]->setBounds (pad, y, w - 2 * pad, dropdownH);
                y += dropdownH + 6;
                break;
            case Row::Knobs:
            {
                const int cell = (w - 2 * pad) / 4;
                for (size_t i = 0; i < row.items.size(); ++i)
                    row.items[i]->setBounds (pad + (int) i * cell, y, cell, knobH);
                y += knobH + 4;
                break;
            }
        }
    }
    content.setSize (w, y + 10);

    // Headers and info lines are painted by a small painter on the content.
    struct LabelPainter : juce::Component
    {
        std::vector<Painted> labels;
        void paint (juce::Graphics& g) override
        {
            const auto& c = Theme::get().c();
            for (const auto& l : labels)
            {
                if (l.header)
                {
                    g.setColour (c.text);
                    g.setFont (Theme::get().sans (12.0f, true));
                    g.drawText (l.text, l.area, juce::Justification::centredLeft, true);
                }
                else
                {
                    g.setColour (c.dim);
                    g.setFont (Theme::get().label());
                    g.drawFittedText (l.fn ? l.fn() : l.text, l.area, juce::Justification::centredLeft, 2, 0.9f);
                }
            }
        }
    };
    LabelPainter* painter = nullptr;
    for (auto* child : content.getChildren())
        if (auto* p = dynamic_cast<LabelPainter*> (child))
            painter = p;
    if (painter == nullptr)
    {
        auto created = std::make_unique<LabelPainter>();
        painter = created.get();
        painter->setInterceptsMouseClicks (false, false);
        content.addAndMakeVisible (painter);
        owned.push_back (std::move (created));
    }
    painter->labels = labels;
    painter->setBounds (content.getLocalBounds());
    painter->toBack();
}
} // namespace take::ui
