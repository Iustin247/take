#include "core/Doc.h"
#include "core/Patch.h"
#include "core/Project.h"

namespace take
{
// ---- Kinds, families, colours ----------------------------------------------------------------------

juce::String toString (TrackKind kind)
{
    switch (kind)
    {
        case TrackKind::Audio: return "audio";
        case TrackKind::Midi:  return "midi";
        case TrackKind::Drums: return "drums";
        case TrackKind::Group: return "group";
    }
    return "audio";
}

TrackKind trackKindFromString (const juce::String& text)
{
    if (text == "midi")  return TrackKind::Midi;
    if (text == "drums") return TrackKind::Drums;
    if (text == "group") return TrackKind::Group;
    return TrackKind::Audio;
}

juce::String toString (Family family)
{
    switch (family)
    {
        case Family::Drums:       return "drums";
        case Family::Bass:        return "bass";
        case Family::Keys:        return "keys";
        case Family::Guitar:      return "guitar";
        case Family::Vocals:      return "vocals";
        case Family::DrumMachine: return "drumMachine";
        case Family::Group:       return "group";
    }
    return "keys";
}

Family familyFromString (const juce::String& text)
{
    if (text == "drums")       return Family::Drums;
    if (text == "bass")        return Family::Bass;
    if (text == "guitar")      return Family::Guitar;
    if (text == "vocals")      return Family::Vocals;
    if (text == "drumMachine") return Family::DrumMachine;
    if (text == "group")       return Family::Group;
    return Family::Keys;
}

std::uint32_t familyColour (Family family) noexcept
{
    switch (family)
    {
        case Family::Drums:       return 0xD7957A;
        case Family::Bass:        return 0xD8BE7C;
        case Family::Keys:        return 0xA9CDAE;
        case Family::Guitar:      return 0xBFC98F;
        case Family::Vocals:      return 0x98BCD0;
        case Family::DrumMachine: return 0xC6A9C9;
        case Family::Group:       return 0xA6AAA4;
    }
    return 0xA9CDAE;
}

juce::String colourToHex (std::uint32_t rgb)
{
    return juce::String::toHexString ((int) (rgb & 0xFFFFFF)).paddedLeft ('0', 6).toUpperCase();
}

std::uint32_t colourFromHex (const juce::String& hex, std::uint32_t fallback) noexcept
{
    const auto clean = hex.trim().trimCharactersAtStart ("#");
    if (clean.length() != 6 || ! clean.containsOnly ("0123456789abcdefABCDEF"))
        return fallback;
    return (std::uint32_t) clean.getHexValue32() & 0xFFFFFF;
}

namespace doc
{
    // ---- Reading -------------------------------------------------------------------------------------

    juce::ValueTree container (const juce::ValueTree& project, const juce::Identifier& type)
    {
        return project.getChildWithName (type);
    }

    static juce::ValueTree findByIdIn (const juce::ValueTree& node, const juce::String& id)
    {
        for (const auto& child : node)
        {
            if (child.hasType (ids::SNAPSHOTS))
                continue;
            if (child.getProperty (ids::id).toString() == id)
                return child;
            if (auto found = findByIdIn (child, id); found.isValid())
                return found;
        }
        return {};
    }

    juce::ValueTree findById (const juce::ValueTree& project, const juce::String& id)
    {
        if (id.isEmpty())
            return {};
        return findByIdIn (project, id);
    }

    static juce::ValueTree ancestorOfType (const juce::ValueTree& node, const juce::Identifier& type)
    {
        for (auto v = node; v.isValid(); v = v.getParent())
            if (v.hasType (type))
                return v;
        return {};
    }

    juce::ValueTree trackOf (const juce::ValueTree& node) { return ancestorOfType (node, ids::TRACK); }
    juce::ValueTree clipOf (const juce::ValueTree& node)  { return ancestorOfType (node, ids::CLIP); }

    TrackKind kindOf (const juce::ValueTree& track) { return trackKindFromString (track.getProperty (ids::kind).toString()); }
    Family familyOf (const juce::ValueTree& track)  { return familyFromString (track.getProperty (ids::family).toString()); }

    bool isRegionLocked (const juce::ValueTree& clip)
    {
        if ((bool) clip.getProperty (ids::locked, false))
            return true;
        const auto track = trackOf (clip);
        return track.isValid() && (bool) track.getProperty (ids::locked, false);
    }

    juce::ValueTree activeTake (const juce::ValueTree& clip)
    {
        const auto wanted = clip.getProperty (ids::activeTake).toString();
        juce::ValueTree first;
        for (const auto& child : clip)
        {
            if (! child.hasType (ids::TAKE))
                continue;
            if (child.getProperty (ids::id).toString() == wanted)
                return child;
            if (! first.isValid())
                first = child;
        }
        return first;
    }

    static void forEachIn (const juce::ValueTree& node, const juce::Identifier& type,
                           const std::function<void (const juce::ValueTree&)>& fn)
    {
        for (const auto& child : node)
        {
            if (child.hasType (ids::SNAPSHOTS))
                continue;
            if (child.hasType (type))
                fn (child);
            forEachIn (child, type, fn);
        }
    }

    void forEach (const juce::ValueTree& project, const juce::Identifier& type,
                  const std::function<void (const juce::ValueTree&)>& fn)
    {
        forEachIn (project, type, fn);
    }

    // ---- Whole trees ---------------------------------------------------------------------------------

    namespace
    {
        // Project properties in their spec order, with defaults.
        struct Default
        {
            const juce::Identifier& id;
            juce::var value;
        };

        std::vector<Default> projectDefaults()
        {
            const Tick fourBars = 4 * 4 * kTicksPerQuarter;
            return {
                { ids::title, "Untitled" },
                { ids::bpm, 120.0 },
                { ids::tsNum, 4 },
                { ids::tsDen, 4 },
                { ids::keyTonic, 0 },
                { ids::keyMinor, false },
                { ids::lengthBars, 32 },
                { ids::loopOn, false },
                { ids::loopStart, (juce::int64) 0 },
                { ids::loopEnd, (juce::int64) fourBars },
                { ids::playhead, (juce::int64) 0 },
                { ids::countIn, 0 },
                { ids::punchOn, false },
                { ids::punchIn, (juce::int64) 0 },
                { ids::punchOut, (juce::int64) fourBars },
                { ids::reverbReturnDb, 0.0 },
                { ids::echoReturnDb, 0.0 },
                { ids::mainGainDb, 0.0 },
                { ids::scaleRoot, 0 },
                { ids::scaleType, "off" },
            };
        }

        const juce::Identifier* projectContainers[] = {
            &ids::SECTIONS, &ids::TRACKS, &ids::ASSETS, &ids::PATCHES, &ids::PATTERNS, &ids::SNAPSHOTS, &ids::COMMENTS
        };

        std::vector<Default> trackDefaults (Family family)
        {
            return {
                { ids::name, "Track" },
                { ids::family, toString (family) },
                { ids::colour, colourToHex (familyColour (family)) },
                { ids::kind, "audio" },
                { ids::group, juce::String() },
                { ids::collapsed, false },
                { ids::patch, juce::String() },
                { ids::input, 0 },
                { ids::monitor, false },
                { ids::arm, false },
                { ids::gainDb, 0.0 },
                { ids::pan, 0.0 },
                { ids::mute, false },
                { ids::solo, false },
                { ids::locked, false },
                { ids::height, 72 },
                { ids::showAuto, false },
                { ids::autoParam, "volume" },
                { ids::eqLow, 0.0 },
                { ids::eqMid, 0.0 },
                { ids::eqHigh, 0.0 },
                { ids::compOn, false },
                { ids::compThresh, -18.0 },
                { ids::delayMix, 0.0 },
                { ids::delayFb, 0.35 },
                { ids::reverbSend, 0.0 },
                { ids::echoSend, 0.0 },
            };
        }

        std::vector<Default> clipDefaults()
        {
            return {
                { ids::name, juce::String() },
                { ids::start, (juce::int64) 0 },
                { ids::length, (juce::int64) (4 * kTicksPerQuarter) },
                { ids::offset, (juce::int64) 0 },
                { ids::locked, false },
                { ids::mute, false },
                { ids::activeTake, juce::String() },
                { ids::gainDb, 0.0 },
                { ids::fadeIn, 0.0 },
                { ids::fadeOut, 0.0 },
                { ids::fadeInCurve, "linear" },
                { ids::fadeOutCurve, "linear" },
                { ids::transpose, 0 },
                { ids::velScale, 1.0 },
                { ids::qGrid, (juce::int64) 0 },
                { ids::qStrength, 1.0 },
                { ids::pattern, juce::String() },
            };
        }

        std::vector<Default> takeDefaults()
        {
            return {
                { ids::label, "Take" },
                { ids::source, "recorded" },
                { ids::asset, juce::String() },
                { ids::assetOffset, 0.0 },
            };
        }

        int fillMissing (juce::ValueTree& node, const std::vector<Default>& defaults)
        {
            int added = 0;
            for (const auto& d : defaults)
            {
                if (! node.hasProperty (d.id))
                {
                    node.setProperty (d.id, d.value, nullptr);
                    ++added;
                }
            }
            return added;
        }

        int ensureChild (juce::ValueTree& node, const juce::Identifier& type)
        {
            if (node.getChildWithName (type).isValid())
                return 0;
            node.appendChild (juce::ValueTree (type), nullptr);
            return 1;
        }

        int normaliseTrack (juce::ValueTree& track)
        {
            int added = fillMissing (track, trackDefaults (familyOf (track)));
            if (kindOf (track) == TrackKind::Drums)
                added += ensureChild (track, ids::ROWS);
            for (auto* type : { &ids::CLIPS, &ids::CELLS, &ids::AUTOMATION, &ids::INSERTS })
                added += ensureChild (track, *type);

            for (auto* holder : { &ids::CLIPS, &ids::CELLS })
            {
                for (auto clip : track.getChildWithName (*holder))
                {
                    if (! clip.hasType (ids::CLIP))
                        continue;
                    added += fillMissing (clip, clipDefaults());
                    if (holder == &ids::CELLS && ! clip.hasProperty (ids::scene))
                    {
                        clip.setProperty (ids::scene, 0, nullptr);
                        ++added;
                    }

                    for (auto take : clip)
                    {
                        if (! take.hasType (ids::TAKE))
                            continue;
                        added += fillMissing (take, takeDefaults());
                        for (auto note : take)
                        {
                            if (note.hasType (ids::NOTE) && ! note.hasProperty (ids::ot))
                            {
                                note.setProperty (ids::ot, note.getProperty (ids::t, (juce::int64) 0), nullptr);
                                ++added;
                            }
                        }
                    }
                }
            }
            return added;
        }
    } // namespace

    juce::ValueTree makeEmptyProject (const juce::String& title)
    {
        juce::ValueTree project (ids::PROJECT);
        for (const auto& d : projectDefaults())
            project.setProperty (d.id, d.value, nullptr);
        project.setProperty (ids::title, title, nullptr);

        for (auto* type : projectContainers)
            project.appendChild (juce::ValueTree (*type), nullptr);

        return project;
    }

    int normalise (juce::ValueTree& project)
    {
        int added = 0;
        for (const auto& d : projectDefaults())
        {
            if (! project.hasProperty (d.id))
            {
                project.setProperty (d.id, d.value, nullptr);
                ++added;
            }
        }

        for (auto* type : projectContainers)
        {
            if (! project.getChildWithName (*type).isValid())
            {
                project.appendChild (juce::ValueTree (*type), nullptr);
                ++added;
            }
        }

        for (auto track : container (project, ids::TRACKS))
            if (track.hasType (ids::TRACK))
                added += normaliseTrack (track);

        for (auto patch : container (project, ids::PATCHES))
            if (patch.hasType (ids::PATCH))
                added += normalisePatchNode (patch);

        return added;
    }

    // ---- Edits ---------------------------------------------------------------------------------------

    juce::ValueTree addTrack (Project& project, TrackKind kind, Family family, const juce::String& name, int index)
    {
        juce::ValueTree track (ids::TRACK);
        track.setProperty (ids::id, project.newId ('t'), nullptr);
        fillMissing (track, trackDefaults (family));
        track.setProperty (ids::name, name, nullptr);
        track.setProperty (ids::kind, toString (kind), nullptr);

        if (kind == TrackKind::Drums)
            track.appendChild (juce::ValueTree (ids::ROWS), nullptr);
        track.appendChild (juce::ValueTree (ids::CLIPS), nullptr);
        track.appendChild (juce::ValueTree (ids::CELLS), nullptr);
        track.appendChild (juce::ValueTree (ids::AUTOMATION), nullptr);
        track.appendChild (juce::ValueTree (ids::INSERTS), nullptr);

        auto tracks = container (project.state(), ids::TRACKS);
        tracks.addChild (track, index, project.um());
        return track;
    }

    juce::ValueTree addSection (Project& project, const juce::String& name, Tick start, Tick end)
    {
        juce::ValueTree section (ids::SECTION);
        section.setProperty (ids::id, project.newId ('s'), nullptr);
        section.setProperty (ids::name, name, nullptr);
        section.setProperty (ids::start, (juce::int64) start, nullptr);
        section.setProperty (ids::end, (juce::int64) end, nullptr);

        // Keep sections sorted by start.
        auto sections = container (project.state(), ids::SECTIONS);
        int index = 0;
        while (index < sections.getNumChildren() && getTick (sections.getChild (index), ids::start) <= start)
            ++index;
        sections.addChild (section, index, project.um());
        return section;
    }

    juce::ValueTree addClip (Project& project, juce::ValueTree track, Tick start, Tick length, const juce::String& name)
    {
        juce::ValueTree clip (ids::CLIP);
        clip.setProperty (ids::id, project.newId ('c'), nullptr);
        fillMissing (clip, clipDefaults());
        clip.setProperty (ids::name, name.isNotEmpty() ? name : track.getProperty (ids::name).toString(), nullptr);
        clip.setProperty (ids::start, (juce::int64) start, nullptr);
        clip.setProperty (ids::length, (juce::int64) length, nullptr);

        track.getOrCreateChildWithName (ids::CLIPS, project.um()).appendChild (clip, project.um());
        return clip;
    }

    juce::ValueTree addTake (Project& project, juce::ValueTree clip, const juce::String& label,
                             const juce::String& source, bool makeActive)
    {
        juce::ValueTree take (ids::TAKE);
        take.setProperty (ids::id, project.newId ('k'), nullptr);
        fillMissing (take, takeDefaults());
        take.setProperty (ids::label, label, nullptr);
        take.setProperty (ids::source, source, nullptr);

        clip.appendChild (take, project.um());
        if (makeActive)
            clip.setProperty (ids::activeTake, take.getProperty (ids::id), project.um());
        return take;
    }

    juce::ValueTree addNote (Project& project, juce::ValueTree take, int pitch, Tick t, Tick d, int velocity)
    {
        juce::ValueTree note (ids::NOTE);
        note.setProperty (ids::id, project.newId ('n'), nullptr);
        note.setProperty (ids::p, juce::jlimit (0, 127, pitch), nullptr);
        note.setProperty (ids::t, (juce::int64) t, nullptr);
        note.setProperty (ids::d, (juce::int64) std::max<Tick> (1, d), nullptr);
        note.setProperty (ids::v, juce::jlimit (1, 127, velocity), nullptr);
        note.setProperty (ids::ot, (juce::int64) t, nullptr);
        take.appendChild (note, project.um());
        return note;
    }

    juce::ValueTree addAsset (Project& project, const juce::String& fileName, int channels, double sampleRate,
                              std::int64_t lengthInSamples)
    {
        juce::ValueTree asset (ids::ASSET);
        asset.setProperty (ids::id, project.newId ('a'), nullptr);
        asset.setProperty (ids::file, fileName, nullptr);
        asset.setProperty (ids::channels, channels, nullptr);
        asset.setProperty (ids::sampleRate, sampleRate, nullptr);
        asset.setProperty (ids::samples, (juce::int64) lengthInSamples, nullptr);
        container (project.state(), ids::ASSETS).appendChild (asset, project.um());
        return asset;
    }
} // namespace doc
} // namespace take
