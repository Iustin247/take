#include "core/Paths.h"

namespace take::paths
{
namespace
{
    juce::CriticalSection overrideLock;
    juce::File overrideFolder;
} // namespace

juce::File userDir()
{
    {
        const juce::ScopedLock sl (overrideLock);
        if (overrideFolder != juce::File())
            return overrideFolder;
    }

    const auto fromEnv = juce::SystemStats::getEnvironmentVariable ("TAKE_HOME", {}).trim();
    if (fromEnv.isNotEmpty() && juce::File::isAbsolutePath (fromEnv))
        return juce::File (fromEnv);

    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".take");
}

void setUserDirOverride (const juce::File& folder)
{
    const juce::ScopedLock sl (overrideLock);
    overrideFolder = folder;
}

juce::File soundsDir()        { return userDir().getChildFile ("sounds"); }
juce::File pluginsDir()       { return userDir().getChildFile ("plugins"); }
juce::File autosaveDir()      { return userDir().getChildFile ("autosave"); }
juce::File unsavedAudioDir()  { return userDir().getChildFile ("unsaved"); }
juce::File uiPrefsFile()      { return userDir().getChildFile ("ui.json"); }
juce::File onlineConfigFile() { return userDir().getChildFile ("online.json"); }
juce::File modelDir()         { return userDir().getChildFile ("model"); }
} // namespace take::paths
