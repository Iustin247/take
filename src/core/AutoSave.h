#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <vector>

// Auto-save (spec section 7): every 90 s a changed song is written to ~/.take/autosave, never to the
// user's own file. File > Recover lists them.
namespace take
{
class Project;

namespace autosave
{
    inline constexpr int intervalSeconds = 90;
    inline constexpr int keep = 20;

    struct Entry
    {
        juce::File file;            // the .take copy in the autosave folder
        juce::String title;
        juce::File original;        // the user's file, if the song was saved
        juce::File audioFolder;     // where its audio is
        juce::Time time;
    };

    // Writes the song under its key (one key per open song). Keeps the newest `keep` entries.
    juce::Result write (const Project& project, const juce::String& key);

    std::vector<Entry> list();      // newest first
    void remove (const juce::String& key);

    // Opens an auto-saved song. It has no file yet, so Save asks where to put it.
    std::unique_ptr<Project> recover (const Entry& entry, juce::String& error);
} // namespace autosave
} // namespace take
