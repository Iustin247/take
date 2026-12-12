#pragma once

#include <juce_core/juce_core.h>

// Where TAKE keeps the user's own things: ~/.take, unless TAKE_HOME is set or a test overrides it.
namespace take::paths
{
juce::File userDir();

// Tests and the self-test point TAKE at a temporary folder so they never touch real settings.
// An empty File removes the override.
void setUserDirOverride (const juce::File& folder);

juce::File soundsDir();        // user sounds (JSON), shared by all projects
juce::File pluginsDir();       // "My plugins" racks (JSON)
juce::File autosaveDir();
juce::File unsavedAudioDir();  // audio of projects that were never saved
juce::File uiPrefsFile();      // ui.json
juce::File onlineConfigFile(); // online.json (Gemini key); never logged
juce::File modelDir();         // local music model and its Python environment
} // namespace take::paths
