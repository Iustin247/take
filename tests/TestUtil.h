#pragma once

#include <juce_core/juce_core.h>

namespace take::test
{
// A fresh folder under the system temp folder, deleted again at the end of the scope.
struct TempDir
{
    TempDir()
        : dir (juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getNonexistentChildFile ("take-test", {}, false))
    {
        dir.createDirectory();
    }

    ~TempDir() { dir.deleteRecursively(); }

    TempDir (const TempDir&) = delete;
    TempDir& operator= (const TempDir&) = delete;

    juce::File dir;
};
} // namespace take::test
