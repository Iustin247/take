#include "ai/Generate.h"
#include "core/Doc.h"
#include "core/Hash.h"
#include "core/History.h"
#include "core/Patch.h"
#include "core/Pattern.h"
#include "core/PatternEdits.h"
#include "core/Project.h"
#include "core/RegionEdits.h"
#include "engine/PlanBuilder.h"

#include <map>

namespace take::ai
{
namespace
{
    juce::String idOf (const juce::ValueTree& n) { return n.getProperty (ids::id).toString(); }

    juce::String baseName (const juce::String& name)
    {
        return name.trimCharactersAtEnd (" 0123456789").trim();
    }

    bool isEdge (const juce::String& base)   // intro and outro leave out drums and lead
    {
        return base.containsIgnoreCase ("intro") || base.containsIgnoreCase ("outro");
    }

    float unit (Rng32& r) { return 0.5f * (r.bipolar() + 1.0f); }

    std::uint32_t seedFor (std::uint32_t seed, const juce::String& what)
    {
        return (std::uint32_t) (mix64 (hashString (hashMix (hashSeed, seed), what)) | 1u);
    }

    // The pitch with pitch class `pc` nearest to `centre`.
    int nearest (int pc, int centre)
    {
        int best = centre;
        for (int p = centre - 6; p <= centre + 6; ++p)
            if (((p % 12) + 12) % 12 == ((pc % 12) + 12) % 12)
                best = p;
        return best;
    }

    std::array<int, 3> triad (const Chord& c) { return { c.root, c.root + (c.minor ? 3 : 4), c.root + 7 }; }

    bool inKey (int pc, int keyRoot, bool minor)
    {
        static const int majorSteps[] = { 0, 2, 4, 5, 7, 9, 11 };
        static const int minorSteps[] = { 0, 2, 3, 5, 7, 8, 10 };
        const int rel = ((pc - keyRoot) % 12 + 12) % 12;
        for (int s : (minor ? minorSteps : majorSteps))
            if (s == rel)
                return true;
        return false;
    }

    struct Words
    {
        float density = 0.5f;     // busy / sparse
        int octaveShift = 0;      // bright / dark
        juce::String drumStyle;   // from the prompt
    };

    Words readPrompt (const juce::String& prompt, double bpm)
    {
        Words w;
        const auto p = prompt.toLowerCase();
        if (p.contains ("busy") || p.contains ("energetic") || p.contains ("fast")) w.density = 0.8f;
        if (p.contains ("sparse") || p.contains ("calm") || p.contains ("minimal") || p.contains ("chill")) w.density = 0.25f;
        if (p.contains ("dark") || p.contains ("low")) w.octaveShift = -12;
        if (p.contains ("bright") || p.contains ("high")) w.octaveShift = 12;
        for (const auto& style : patterns::grooveStyles())
            if (p.contains (style.toLowerCase()))
                w.drumStyle = style;
        if (w.drumStyle.isEmpty())
            w.drumStyle = bpm < 85 ? "hip-hop" : bpm < 110 ? "pop" : bpm < 124 ? "rock" : "house";
        return w;
    }

    const char* factorySoundFor (Role role)
    {
        switch (role)
        {
            case Role::Keys: return "Felt Keys";
            case Role::Pad: return "Warm Pad";
            case Role::Bass: return "Round Bass";
            case Role::Lead: return "Glass Pluck";
            case Role::Drums: break;
        }
        return "Felt Keys";
    }

    Role roleOfTrack (const juce::ValueTree& track)
    {
        if (doc::kindOf (track) == TrackKind::Drums)
            return Role::Drums;
        const auto name = track.getProperty (ids::name).toString().toLowerCase();
        switch (doc::familyOf (track))
        {
            case Family::Bass: return Role::Bass;
            case Family::Drums: case Family::DrumMachine: return Role::Drums;
            case Family::Vocals: return Role::Lead;
            default: break;
        }
        if (name.contains ("pad") || name.contains ("string")) return Role::Pad;
        if (name.contains ("lead") || name.contains ("melody")) return Role::Lead;
        return Role::Keys;
    }
} // namespace

juce::String roleName (Role role) { return roleTitle (role).toLowerCase(); }

juce::String roleTitle (Role role)
{
    switch (role)
    {
        case Role::Keys: return "Keys";
        case Role::Pad: return "Pad";
        case Role::Bass: return "Bass";
        case Role::Drums: return "Drums";
        case Role::Lead: return "Lead";
    }
    return "Keys";
}

int Plan::totalBars() const
{
    int bars = 0;
    for (const auto& s : sections)
        bars = std::max (bars, s.firstBar + s.numBars);
    return std::max (bars, (int) chords.size());
}

const Section* Plan::sectionAt (int bar) const
{
    for (const auto& s : sections)
        if (bar >= s.firstBar && bar < s.firstBar + s.numBars)
            return &s;
    return nullptr;
}

juce::String Plan::describe() const
{
    juce::StringArray names;
    for (const auto& p : parts)
        names.add (roleName (p.role) + (p.trackId.isEmpty() ? " (new track)" : juce::String()));
    if (names.isEmpty())
        return "There is nothing to write here: every part is audio, locked or already there.";
    juce::String list = names.size() == 1 ? names[0]
                                          : names.joinIntoString (", ", 0, names.size() - 1) + " and " + names[names.size() - 1];
    return "Writes " + list + " over " + (numBars == totalBars() ? juce::String ("the whole song") : "bars " + juce::String (firstBar + 1) + " to " + juce::String (firstBar + numBars))
           + " (" + juce::String (numBars) + (numBars == 1 ? " bar)." : " bars).");
}

std::vector<Chord> detectChords (const juce::ValueTree& project, int numBars, int keyRoot, bool minor, bool& fromSong)
{
    const auto tempo = TempoMap::fromProject (project);
    const Tick bar = tempo.ticksPerBar();
    std::vector<std::array<double, 12>> weight ((size_t) numBars, std::array<double, 12> {});

    for (const auto& track : doc::container (project, ids::TRACKS))
    {
        if (doc::kindOf (track) != TrackKind::Midi || (bool) track.getProperty (ids::mute, false))
            continue;
        for (const auto& clip : track.getChildWithName (ids::CLIPS))
        {
            if ((bool) clip.getProperty (ids::mute, false))
                continue;
            const Tick start = doc::getTick (clip, ids::start), offset = doc::getTick (clip, ids::offset), length = doc::getTick (clip, ids::length);
            const int transpose = clip.getProperty (ids::transpose, 0);
            for (const auto& note : doc::activeTake (clip))
            {
                const Tick t = doc::getTick (note, ids::t);
                if (! note.hasType (ids::NOTE) || t < offset || t >= offset + length)
                    continue;
                const Tick songT = start + t - offset;
                const Tick songEnd = std::min (songT + std::max<Tick> (1, doc::getTick (note, ids::d)), start + length);
                const int pc = (((int) note.getProperty (ids::p) + transpose) % 12 + 12) % 12;
                for (Tick b = songT / bar * bar; b < songEnd; b += bar)
                {
                    const int index = (int) (b / bar);
                    if (index < 0 || index >= numBars)
                        continue;
                    weight[(size_t) index][(size_t) pc] += (double) (std::min (songEnd, b + bar) - std::max (songT, b));
                }
            }
        }
    }

    std::vector<Chord> chords ((size_t) numBars);
    std::vector<bool> known ((size_t) numBars, false);
    int knownBars = 0;
    for (int b = 0; b < numBars; ++b)
    {
        const auto& w = weight[(size_t) b];
        double total = 0.0;
        for (double x : w)
            total += x;
        if (total < (double) kTicksPerQuarter * 2.0)   // less than two beats of notes: too little to go on
            continue;
        double best = -1.0e9;
        for (int root = 0; root < 12; ++root)
            for (bool m : { false, true })
            {
                const int third = (root + (m ? 3 : 4)) % 12, fifth = (root + 7) % 12;
                double score = w[(size_t) root] * 1.0 + w[(size_t) third] * 0.8 + w[(size_t) fifth] * 0.6;
                for (int pc = 0; pc < 12; ++pc)
                    if (pc != root && pc != third && pc != fifth)
                        score -= w[(size_t) pc] * 0.25;
                if (inKey (root, keyRoot, minor) && inKey (third, keyRoot, minor) && inKey (fifth, keyRoot, minor))
                    score += total * 0.05;
                if (score > best)
                {
                    best = score;
                    chords[(size_t) b] = { root, m };
                }
            }
        known[(size_t) b] = true;
        ++knownBars;
    }

    fromSong = knownBars > 0;

    // A progression in the key (I V vi IV in major, i VI III VII in minor) for bars with too little to go on.
    const std::array<Chord, 4> progression = minor ? std::array<Chord, 4> { Chord { keyRoot, true }, Chord { (keyRoot + 8) % 12, false },
                                                                             Chord { (keyRoot + 3) % 12, false }, Chord { (keyRoot + 10) % 12, false } }
                                                   : std::array<Chord, 4> { Chord { keyRoot, false }, Chord { (keyRoot + 7) % 12, false },
                                                                             Chord { (keyRoot + 9) % 12, true }, Chord { (keyRoot + 5) % 12, false } };
    for (int b = 0; b < numBars; ++b)
        if (! known[(size_t) b])
            chords[(size_t) b] = progression[(size_t) (b % 4)];
    return chords;
}

Plan makePlan (const juce::ValueTree& project, const Where& where, WriteMode mode, Role partRole,
               const juce::String& besideTrack, const juce::String& prompt)
{
    Plan plan;
    const auto tempo = TempoMap::fromProject (project);
    const Tick bar = tempo.ticksPerBar();
    plan.bpm = tempo.bpm();
    plan.beatsPerBar = tempo.meter().num;
    plan.keyRoot = juce::jlimit (0, 11, (int) project.getProperty (ids::keyTonic, 0));
    plan.minor = project.getProperty (ids::keyMinor, false);
    plan.mode = mode;
    plan.besideTrack = besideTrack;
    plan.prompt = prompt.substring (0, 500);

    for (const auto& s : doc::container (project, ids::SECTIONS))
    {
        Section sec;
        sec.name = s.getProperty (ids::name).toString();
        sec.base = baseName (sec.name);
        sec.firstBar = (int) (doc::getTick (s, ids::start) / bar);
        sec.numBars = std::max (1, (int) ((doc::getTick (s, ids::end) - doc::getTick (s, ids::start) + bar - 1) / bar));
        plan.sections.push_back (sec);
    }
    std::sort (plan.sections.begin(), plan.sections.end(), [] (const Section& a, const Section& b) { return a.firstBar < b.firstBar; });

    bool anyRegion = false;
    for (const auto& t : doc::container (project, ids::TRACKS))
        anyRegion = anyRegion || t.getChildWithName (ids::CLIPS).getNumChildren() > 0;
    plan.emptySong = ! anyRegion && plan.sections.empty();
    if (plan.emptySong)
    {
        int at = 0;
        for (auto [name, bars] : { std::pair { "Intro", 4 }, { "Verse", 8 }, { "Chorus", 8 }, { "Verse 2", 8 }, { "Chorus 2", 8 }, { "Outro", 4 } })
        {
            plan.sections.push_back ({ name, baseName (name), at, bars });
            at += bars;
        }
    }

    int songBars = (int) ((projectEndTick (project) + bar - 1) / bar);
    for (const auto& s : plan.sections)
        songBars = std::max (songBars, s.firstBar + s.numBars);
    songBars = juce::jlimit (1, 512, std::max (songBars, (int) project.getProperty (ids::lengthBars, 0) * (plan.emptySong ? 0 : 1)));
    if (plan.sections.empty())
        plan.sections.push_back ({ "Song", "Song", 0, songBars });
    plan.chords = detectChords (project, songBars, plan.keyRoot, plan.minor, plan.chordsFromSong);

    // Where
    plan.firstBar = 0;
    plan.numBars = songBars;
    if (where.kind == Where::Kind::Section)
    {
        const auto s = doc::findById (project, where.section);
        if (s.hasType (ids::SECTION))
        {
            plan.firstBar = (int) (doc::getTick (s, ids::start) / bar);
            plan.numBars = std::max (1, (int) ((doc::getTick (s, ids::end) - doc::getTick (s, ids::start) + bar - 1) / bar));
        }
    }
    else if (where.kind == Where::Kind::Bars)
    {
        plan.firstBar = juce::jlimit (0, songBars - 1, where.firstBar);
        plan.numBars = juce::jlimit (1, songBars - plan.firstBar, where.numBars);
    }
    else if (where.kind == Where::Kind::Cycle)
    {
        const Tick a = doc::getTick (project, ids::loopStart), b = doc::getTick (project, ids::loopEnd);
        if (b > a)
        {
            plan.firstBar = (int) (a / bar);
            plan.numBars = std::max (1, (int) ((b + bar - 1) / bar) - plan.firstBar);
        }
    }
    if (plan.firstBar + plan.numBars > (int) plan.chords.size())
    {
        // Writing past the end: the progression carries on.
        bool ignored = false;
        const auto more = detectChords (juce::ValueTree (ids::PROJECT), plan.firstBar + plan.numBars, plan.keyRoot, plan.minor, ignored);
        for (size_t b = plan.chords.size(); b < more.size(); ++b)
            plan.chords.push_back (more[b]);
    }

    // Targets
    std::map<Role, bool> coveredByAudio;
    std::vector<Part> existing;
    const Tick from = plan.firstBar * bar, to = (plan.firstBar + plan.numBars) * bar;
    for (const auto& t : doc::container (project, ids::TRACKS))
    {
        const auto kind = doc::kindOf (t);
        if (kind == TrackKind::Audio)
        {
            const auto fam = doc::familyOf (t);
            if (fam == Family::Drums) coveredByAudio[Role::Drums] = true;
            if (fam == Family::Bass) coveredByAudio[Role::Bass] = true;
            if (fam == Family::Vocals) coveredByAudio[Role::Lead] = true;
            if (fam == Family::Keys) coveredByAudio[Role::Keys] = true;
            continue;
        }
        if ((kind != TrackKind::Midi && kind != TrackKind::Drums) || (bool) t.getProperty (ids::locked, false))
            continue;
        if (mode == WriteMode::MissingOnly)
        {
            bool hasContent = false;
            for (const auto& c : t.getChildWithName (ids::CLIPS))
                hasContent = hasContent || (doc::getTick (c, ids::start) < to && doc::getTick (c, ids::start) + doc::getTick (c, ids::length) > from);
            if (hasContent)
            {
                coveredByAudio[roleOfTrack (t)] = true;   // present: not missing
                continue;
            }
        }
        existing.push_back ({ roleOfTrack (t), idOf (t), t.getProperty (ids::name).toString() });
    }

    if (mode == WriteMode::Part)
        plan.parts.push_back ({ partRole, {}, roleTitle (partRole) });
    else
    {
        plan.parts = existing;
        for (auto role : { Role::Keys, Role::Bass, Role::Drums, Role::Lead })
        {
            const bool present = coveredByAudio[role]
                              || std::any_of (existing.begin(), existing.end(), [role] (const Part& p) { return p.role == role; });
            if (! present)
                plan.parts.push_back ({ role, {}, roleTitle (role) });
        }
    }
    std::stable_sort (plan.parts.begin(), plan.parts.end(), [] (const Part& a, const Part& b) { return (int) a.role < (int) b.role; });
    if (plan.parts.size() > 12)
        plan.parts.resize (12);

    // The music already there, from 8 bars before the range to its end.
    const Tick contextFrom = std::max<Tick> (0, from - 8 * bar);
    const double ticksPerBeat = (double) tempo.ticksPerBeat();
    for (const auto& t : doc::container (project, ids::TRACKS))
    {
        const auto kind = doc::kindOf (t);
        if ((kind != TrackKind::Midi && kind != TrackKind::Drums) || (bool) t.getProperty (ids::mute, false))
            continue;
        const auto role = roleOfTrack (t);
        for (const auto& clip : t.getChildWithName (ids::CLIPS))
        {
            if ((bool) clip.getProperty (ids::mute, false) || clip.getProperty (ids::pattern).toString().isNotEmpty())
                continue;
            const Tick start = doc::getTick (clip, ids::start), offset = doc::getTick (clip, ids::offset), length = doc::getTick (clip, ids::length);
            for (const auto& n : doc::activeTake (clip))
            {
                const Tick nt = doc::getTick (n, ids::t);
                const Tick songT = start + nt - offset;
                if (! n.hasType (ids::NOTE) || nt < offset || nt >= offset + length || songT < contextFrom || songT >= to || plan.context.size() >= 4000)
                    continue;
                plan.context.push_back ({ role, juce::jlimit (0, 127, (int) n.getProperty (ids::p) + (int) clip.getProperty (ids::transpose, 0)),
                                          (double) (songT - from) / ticksPerBeat, (double) std::max<Tick> (1, doc::getTick (n, ids::d)) / ticksPerBeat });
            }
        }
    }
    return plan;
}

// ---- the built-in composer --------------------------------------------------------------------------------------

Take compose (const Plan& plan, std::uint32_t seed)
{
    Take take;
    take.engine = "Built in (not AI)";
    const TempoMap tempo (plan.bpm, { plan.beatsPerBar, 4 });
    const Tick bar = tempo.ticksPerBar(), beat = tempo.ticksPerBeat(), eighth = kTicksPerQuarter / 2;
    const auto words = readPrompt (plan.prompt, plan.bpm);
    const int steps = (int) (bar / kTicksPerSixteenth);

    for (const auto& part : plan.parts)
    {
        GeneratedPart out;
        out.role = part.role;
        out.trackId = part.trackId;
        out.trackName = part.trackName;

        for (int b = plan.firstBar; b < plan.firstBar + plan.numBars; ++b)
        {
            const auto* section = plan.sectionAt (b);
            const juce::String base = section != nullptr ? section->base : juce::String ("Song");
            if ((part.role == Role::Drums || part.role == Role::Lead) && isEdge (base))
                continue;
            // Sections with the same base name share a block of up to 4 bars.
            const int sectionStart = section != nullptr ? section->firstBar : 0;
            const int blockLen = section != nullptr ? juce::jlimit (1, 4, section->numBars) : 4;
            const int blockBar = (b - sectionStart) % blockLen;
            Rng32 r (seedFor (seed, base + "/" + roleName (part.role) + "/" + juce::String (blockBar)));
            const auto chord = plan.chords[(size_t) juce::jlimit (0, (int) plan.chords.size() - 1, b)];
            const Tick t0 = (Tick) b * bar;
            auto add = [&] (int pitch, Tick t, Tick d, int vel)
            {
                out.notes.push_back ({ juce::jlimit (0, 127, pitch), t0 + t, std::max<Tick> (1, std::min (d, bar - t)), juce::jlimit (1, 127, vel) });
            };

            switch (part.role)
            {
                case Role::Keys:
                {
                    const int figure = (int) (unit (r) * 4.0f);
                    std::vector<std::pair<Tick, Tick>> hits;
                    if (figure == 0) hits = { { 0, bar } };
                    else if (figure == 1) hits = { { 0, bar / 2 }, { bar / 2, bar / 2 } };
                    else if (figure == 2) for (int k = 0; k < plan.beatsPerBar; ++k) hits.push_back ({ k * beat, beat * 3 / 4 });
                    else hits = { { 0, beat + eighth }, { beat + eighth, beat + eighth }, { 3 * beat, beat } };
                    for (auto [t, d] : hits)
                        for (int pc : triad (chord))
                            add (nearest (pc, 64 + words.octaveShift), t, d, 78 + (int) (unit (r) * 14.0f));
                    break;
                }
                case Role::Pad:
                    for (int pc : triad (chord))
                        add (nearest (pc, 57 + words.octaveShift), 0, bar, 70);
                    add (nearest (chord.root, 50 + words.octaveShift), 0, bar, 66);
                    break;
                case Role::Bass:
                {
                    const int root = nearest (chord.root, 40);
                    add (root, 0, eighth * (unit (r) < 0.5f ? 2 : 1), 105);   // the root at the chord's start
                    for (Tick t = eighth; t < bar; t += eighth)
                    {
                        if (unit (r) > words.density * (t % beat == 0 ? 1.0f : 0.7f))
                            continue;
                        const float pick = unit (r);
                        const int pitch = pick < 0.6f ? root : pick < 0.85f ? root + 7 : root + 12;
                        add (pitch, t, eighth, t % beat == 0 ? 96 : 84);
                    }
                    break;
                }
                case Role::Drums:
                {
                    // A groove from the Drummer, a fill at the end of each 4-bar block.
                    const bool fill = blockBar == blockLen - 1 && blockLen == 4;
                    const auto groove = patterns::groove (words.drumStyle, fill);
                    static const int rowPitch[3] = { 36, 37, 42 };
                    for (int row = 0; row < kPatternRows; ++row)
                        for (int s = 0; s < std::min (steps, kPatternSteps); ++s)
                            if (const int level = groove.level[(size_t) row][(size_t) s]; level > 0)
                                add (rowPitch[row], s * kTicksPerSixteenth, kTicksPerSixteenth / 2, levelToVelocity (level));
                    break;
                }
                case Role::Lead:
                {
                    static const int majorSteps[] = { 0, 2, 4, 5, 7, 9, 11 };
                    static const int minorSteps[] = { 0, 2, 3, 5, 7, 8, 10 };
                    int pitch = nearest (chord.root + 4, 74 + words.octaveShift);
                    for (Tick t = 0; t < bar; t += eighth)
                    {
                        const bool strong = t % beat == 0;
                        if (unit (r) > words.density + (strong ? 0.2f : -0.1f))
                            continue;
                        Tick d = eighth * (unit (r) < 0.35f ? 2 : 1);
                        if (strong)
                        {
                            // Chord tones on the beat.
                            const auto tones = triad (chord);
                            pitch = nearest (tones[(size_t) (unit (r) * 2.99f)], pitch);
                        }
                        else
                        {
                            // A step along the scale.
                            const int dir = unit (r) < 0.5f ? -1 : 1;
                            for (int k = 1; k <= 2; ++k)
                            {
                                const int candidate = pitch + dir * k;
                                const int rel = ((candidate - plan.keyRoot) % 12 + 12) % 12;
                                bool ok = false;
                                for (int s : (plan.minor ? minorSteps : majorSteps))
                                    ok = ok || s == rel;
                                if (ok)
                                {
                                    pitch = candidate;
                                    break;
                                }
                            }
                        }
                        pitch = juce::jlimit (62 + words.octaveShift, 86 + words.octaveShift, pitch);
                        if (blockBar == blockLen - 1 && t >= bar - beat)
                            d = beat;   // phrases end on a longer note
                        add (pitch, t, d, strong ? 98 : 86);
                    }
                    break;
                }
            }
        }
        take.parts.push_back (std::move (out));
    }
    return take;
}

// ---- applying a take ---------------------------------------------------------------------------------------------

juce::StringArray apply (Project& project, const Take& take, const Plan& plan)
{
    juce::StringArray made;
    auto& root = project.state();
    const auto tempo = project.tempo();
    const Tick bar = tempo.ticksPerBar();
    const Tick from = (Tick) plan.firstBar * bar, to = (Tick) (plan.firstBar + plan.numBars) * bar;
    auto* um = project.um();

    for (const auto& part : take.parts)
    {
        juce::ValueTree track;
        if (part.trackId.isNotEmpty())
        {
            track = doc::findById (root, part.trackId);
            const auto kind = doc::kindOf (track);
            if (! track.hasType (ids::TRACK) || (bool) track.getProperty (ids::locked, false)
                || (kind != TrackKind::Midi && kind != TrackKind::Drums))
                continue;   // never audio, never locked
        }
        else
        {
            int index = -1;
            if (const auto beside = doc::findById (root, plan.besideTrack); beside.hasType (ids::TRACK))
                index = doc::container (root, ids::TRACKS).indexOf (beside) + 1;
            const bool drums = part.role == Role::Drums;
            track = doc::addTrack (project, drums ? TrackKind::Drums : TrackKind::Midi,
                                   drums ? Family::DrumMachine : part.role == Role::Bass ? Family::Bass : Family::Keys,
                                   part.trackName.isNotEmpty() ? part.trackName : roleTitle (part.role), index);
            if (! drums)
            {
                const auto patchId = project.newId ('p');
                doc::container (root, ids::PATCHES).appendChild (patchToTree (*findFactorySound (factorySoundFor (part.role)), patchId), um);
                track.setProperty (ids::patch, patchId, um);
            }
        }

        // Make room: unlocked regions in the range go (or are cut back); locked ones stay, and nothing is
        // written over them.
        std::vector<std::pair<Tick, Tick>> lockedSpans;
        auto clips = track.getOrCreateChildWithName (ids::CLIPS, um);
        for (int i = clips.getNumChildren(); --i >= 0;)
        {
            auto c = clips.getChild (i);
            const Tick s = doc::getTick (c, ids::start), e = s + doc::getTick (c, ids::length);
            if (e <= from || s >= to)
                continue;
            if (doc::isRegionLocked (c))
            {
                lockedSpans.push_back ({ s, e });
                continue;
            }
            if (s >= from && e <= to)
                clips.removeChild (c, um);
            else if (s < from)
                c.setProperty (ids::length, (juce::int64) (from - s), um);   // keeps its start; its tail is cut
            else
            {
                c.setProperty (ids::offset, (juce::int64) (doc::getTick (c, ids::offset) + (to - s)), um);
                c.setProperty (ids::start, (juce::int64) to, um);
                c.setProperty (ids::length, (juce::int64) (e - to), um);
            }
        }
        auto clear = [&] (const Note& n)
        {
            if (n.t < from || n.t >= to)
                return false;
            for (auto [s, e] : lockedSpans)
                if (n.t < e && n.t + n.d > s)
                    return false;
            return true;
        };

        auto region = doc::addClip (project, track, from, to - from, roleTitle (part.role) + " take " + juce::String (take.number));
        if (doc::kindOf (track) == TrackKind::Drums)
        {
            // Drum notes become step patterns: one per distinct bar, listed bar by bar.
            juce::StringArray list;
            std::map<juce::String, juce::String> byContent;
            for (int b = 0; b < plan.numBars; ++b)
            {
                PatternData data;
                const Tick bs = from + (Tick) b * bar;
                for (const auto& n : part.notes)
                {
                    if (n.t < bs || n.t >= bs + bar || ! clear (n))
                        continue;
                    const int row = n.pitch == 36 || n.pitch == 35 ? 0 : (n.pitch >= 37 && n.pitch <= 40) ? 1 : (n.pitch == 42 || n.pitch == 44 || n.pitch == 46) ? 2 : -1;
                    const int step = (int) ((n.t - bs) / kTicksPerSixteenth);
                    if (row < 0 || step >= kPatternSteps)
                        continue;
                    data.level[(size_t) row][(size_t) step] = (std::uint8_t) juce::jlimit (1, 9, juce::roundToInt (n.velocity / 127.0 * 9.0));
                }
                juce::String key;
                for (const auto& r : data.level)
                    for (auto v : r)
                        key << (int) v;
                auto it = byContent.find (key);
                if (it == byContent.end())
                    it = byContent.emplace (key, idOf (patterns::addPattern (project, roleTitle (part.role) + " " + juce::String (b + 1), data))).first;
                list.add (it->second);
            }
            region.setProperty (ids::pattern, list.joinIntoString (","), um);
        }
        else
        {
            auto t = doc::addTake (project, region, "Take " + juce::String (take.number), "generated");
            for (const auto& n : part.notes)
                if (clear (n))
                    doc::addNote (project, t, n.pitch, n.t - from, std::min (n.d, to - n.t), n.velocity);
        }
        made.add (idOf (region));
    }
    return made;
}

juce::ValueTree preview (const Project& project, const Take& take, const Plan& plan)
{
    Project copy (project.state().createCopy());
    apply (copy, take, plan);
    return copy.state();
}

juce::StringArray keep (Project& project, const Take& take, const Plan& plan)
{
    project.beginGesture ("Keep take " + juce::String (take.number));
    snapshots::take (project, "Before take " + juce::String (take.number));
    return apply (project, take, plan);
}
} // namespace take::ai
