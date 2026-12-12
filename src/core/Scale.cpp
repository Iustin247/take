#include "core/Scale.h"

namespace take
{
const std::vector<ScaleType>& scaleTypes()
{
    static const std::vector<ScaleType> types = {
        { "major", "Major", { 0, 2, 4, 5, 7, 9, 11 } },
        { "minor", "Minor", { 0, 2, 3, 5, 7, 8, 10 } },
        { "dorian", "Dorian", { 0, 2, 3, 5, 7, 9, 10 } },
        { "mixolydian", "Mixolydian", { 0, 2, 4, 5, 7, 9, 10 } },
        { "harmonicMinor", "Harmonic minor", { 0, 2, 3, 5, 7, 8, 11 } },
        { "majorPentatonic", "Major pentatonic", { 0, 2, 4, 7, 9, -1, -1 } },
        { "minorPentatonic", "Minor pentatonic", { 0, 3, 5, 7, 10, -1, -1 } },
    };
    return types;
}

const ScaleType* findScale (const juce::String& key)
{
    for (const auto& s : scaleTypes())
        if (key == s.key)
            return &s;
    return nullptr;
}

bool isInScale (int pitch, int root, const juce::String& type)
{
    const auto* scale = findScale (type);
    if (scale == nullptr)
        return true;
    const int pc = ((pitch - root) % 12 + 12) % 12;
    for (int s : scale->steps)
        if (s == pc)
            return true;
    return false;
}

int snapToScale (int pitch, int root, const juce::String& type)
{
    for (int d = 0; d <= 6; ++d)
    {
        if (isInScale (pitch - d, root, type))
            return juce::jlimit (0, 127, pitch - d);
        if (isInScale (pitch + d, root, type))
            return juce::jlimit (0, 127, pitch + d);
    }
    return pitch;
}

juce::String toString (ChordKind kind)
{
    switch (kind)
    {
        case ChordKind::Off: return "off";
        case ChordKind::Triad: return "triad";
        case ChordKind::Seventh: return "seventh";
        case ChordKind::Power: return "power";
    }
    return "off";
}

ChordKind chordKindFromString (const juce::String& text)
{
    if (text == "triad") return ChordKind::Triad;
    if (text == "seventh") return ChordKind::Seventh;
    if (text == "power") return ChordKind::Power;
    return ChordKind::Off;
}

std::vector<int> chordPitches (int root, ChordKind kind, int scaleRoot, const juce::String& scaleType)
{
    std::vector<int> pitches;
    auto add = [&pitches] (int p) { if (p >= 0 && p <= 127) pitches.push_back (p); };

    switch (kind)
    {
        case ChordKind::Off:
            add (root);
            break;

        case ChordKind::Power:
            add (root);
            add (root + 7);
            add (root + 12);
            break;

        case ChordKind::Triad:
        case ChordKind::Seventh:
        {
            const int count = kind == ChordKind::Triad ? 3 : 4;
            const auto* scale = findScale (scaleType);
            if (scale == nullptr || ! isInScale (root, scaleRoot, scaleType))
            {
                const int major[] = { 0, 4, 7, 11 };
                for (int i = 0; i < count; ++i)
                    add (root + major[i]);
                break;
            }

            // Stack every other note of the scale, starting from the root.
            std::vector<int> degrees;
            for (int s : scale->steps)
                if (s >= 0)
                    degrees.push_back (s);
            const int n = (int) degrees.size();
            const int pc = ((root - scaleRoot) % 12 + 12) % 12;
            int index = 0;
            for (int i = 0; i < n; ++i)
                if (degrees[(size_t) i] == pc)
                    index = i;
            for (int i = 0; i < count; ++i)
            {
                const int step = index + i * 2;
                const int octave = step / n;
                const int interval = degrees[(size_t) (step % n)] - degrees[(size_t) index] + 12 * octave;
                add (root + interval);
            }
            break;
        }
    }
    return pitches;
}

juce::String pitchClassName (int pc)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[((pc % 12) + 12) % 12];
}

juce::String pitchName (int pitch)
{
    return pitchClassName (pitch) + juce::String (pitch / 12 - 1);
}
} // namespace take
