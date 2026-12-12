#pragma once

#include "core/FxTable.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <memory>
#include <vector>

// The plugins of one track, laid out flat (spec section 9). Built on the message thread (effects that need
// memory get it there), then handed to the audio thread. Parameter changes go through atomics only.
namespace take
{
class FxUnit
{
public:
    virtual ~FxUnit() = default;
    virtual void process (float* left, float* right, int n, const float* params) noexcept = 0;
};

std::unique_ptr<FxUnit> makeFxUnit (Fx fx, double sampleRate);

class FxChain
{
public:
    FxChain (const FxLayout& layout, double sampleRate);

    const juce::String& key() const noexcept { return structure; }
    int size() const noexcept { return (int) units.size(); }

    // ---- message thread
    void setParams (const FxLayout& layout) noexcept;

    // ---- audio thread
    // overrides: kMaxFxSlots * 3 values from automation; NaN means "use the setting".
    void process (float* left, float* right, int n, const float* overrides) noexcept;

private:
    struct Slot
    {
        Fx fx = Fx::Drive;
        std::atomic<bool> on { true };
        std::array<std::atomic<float>, 3> p {};
    };
    std::vector<std::unique_ptr<FxUnit>> units;
    std::array<Slot, kMaxFxSlots> slots;
    juce::String structure;
};
} // namespace take
