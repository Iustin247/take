#pragma once

#include <juce_core/juce_core.h>
#include <cstdint>
#include <cstring>

// Small deterministic hashes. Anything random in TAKE (noise, chance steps, humanize, demo
// recordings) is seeded from these, so a bounce is the same every time.
namespace take
{
inline constexpr std::uint64_t hashSeed = 1469598103934665603ull;   // FNV-1a offset basis

inline std::uint64_t hashBytes (std::uint64_t h, const void* data, size_t size) noexcept
{
    const auto* bytes = static_cast<const unsigned char*> (data);
    for (size_t i = 0; i < size; ++i)
    {
        h ^= bytes[i];
        h *= 1099511628211ull;
    }
    return h;
}

inline std::uint64_t hashMix (std::uint64_t h, std::uint64_t value) noexcept
{
    return hashBytes (h, &value, sizeof (value));
}

inline std::uint64_t hashString (std::uint64_t h, const juce::String& text) noexcept
{
    const char* utf8 = text.toRawUTF8();
    return hashBytes (h, utf8, std::strlen (utf8));
}

// splitmix64 finaliser: spreads the bits of a hash evenly.
inline std::uint64_t mix64 (std::uint64_t x) noexcept
{
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

// A number in [0, 1) from a hash.
inline double unitFromHash (std::uint64_t h) noexcept
{
    return (double) (mix64 (h) >> 11) * (1.0 / 9007199254740992.0);
}

// A tiny deterministic random generator (xorshift32) for the audio thread.
struct Rng32
{
    std::uint32_t state = 0x12345678u;

    explicit Rng32 (std::uint32_t seed = 0x12345678u) noexcept : state (seed != 0 ? seed : 0x12345678u) {}

    std::uint32_t next() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    // -1 .. 1
    float bipolar() noexcept { return (float) ((double) next() * (2.0 / 4294967295.0) - 1.0); }
    // 0 .. 1
    float unit() noexcept { return (float) ((double) next() * (1.0 / 4294967295.0)); }
};
} // namespace take
