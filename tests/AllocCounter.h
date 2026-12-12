#pragma once

#include <atomic>

// Counts heap allocations and frees made on this thread while a WatchAllocations is alive. The test
// program replaces the global operator new and delete (AllocCounter.cpp), so JUCE and the standard
// library are counted too.
namespace take::test
{
extern thread_local bool watchingAllocations;
extern std::atomic<int> allocationsSeen;

struct WatchAllocations
{
    WatchAllocations() noexcept
    {
        allocationsSeen.store (0);
        watchingAllocations = true;
    }

    ~WatchAllocations() noexcept { watchingAllocations = false; }

    int count() const noexcept { return allocationsSeen.load(); }
};
} // namespace take::test
