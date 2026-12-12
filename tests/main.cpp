#include <catch2/catch_session.hpp>
#include <juce_events/juce_events.h>

#include "core/Paths.h"

// Runs the Catch2 tests with JUCE initialised and with TAKE's user folder pointed at a temporary
// folder, so tests never read or write the real ~/.take.
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    const auto home = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getNonexistentChildFile ("take-tests-home", {}, false);
    home.createDirectory();
    take::paths::setUserDirOverride (home);

    const int result = Catch::Session().run (argc, argv);

    take::paths::setUserDirOverride ({});
    home.deleteRecursively();
    return result;
}
