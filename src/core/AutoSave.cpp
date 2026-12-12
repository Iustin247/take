#include "core/AutoSave.h"
#include "core/Doc.h"
#include "core/Paths.h"
#include "core/Project.h"
#include "core/ProjectIO.h"

namespace take::autosave
{
namespace
{
    juce::File folder() { return paths::autosaveDir(); }

    juce::String safeKey (const juce::String& key)
    {
        return key.retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_");
    }

    void prune()
    {
        auto entries = list();
        for (size_t i = (size_t) keep; i < entries.size(); ++i)
        {
            entries[i].file.deleteFile();
            entries[i].file.withFileExtension ("json").deleteFile();
        }
    }
} // namespace

juce::Result write (const Project& project, const juce::String& key)
{
    const auto k = safeKey (key);
    if (k.isEmpty())
        return juce::Result::fail ("No auto-save key.");
    if (! folder().createDirectory())
        return juce::Result::fail ("Could not make the auto-save folder.");

    const auto file = folder().getChildFile (k + ".take");
    const auto meta = folder().getChildFile (k + ".json");

    // Write beside, then move into place, so a crash mid-write never leaves a broken copy.
    const auto temp = file.getSiblingFile (k + ".tmp");
    if (! temp.replaceWithText (io::projectToJson (project.state())) || ! temp.moveFileTo (file))
        return juce::Result::fail ("Could not write the auto-save.");

    auto* info = new juce::DynamicObject();
    info->setProperty ("title", project.state().getProperty (ids::title).toString());
    info->setProperty ("original", project.file().getFullPathName());
    info->setProperty ("audioFolder", project.audioFolder().getFullPathName());
    info->setProperty ("time", juce::Time::currentTimeMillis());
    if (! meta.replaceWithText (juce::JSON::toString (juce::var (info))))
        return juce::Result::fail ("Could not write the auto-save.");

    prune();
    return juce::Result::ok();
}

std::vector<Entry> list()
{
    std::vector<Entry> entries;
    for (const auto& f : folder().findChildFiles (juce::File::findFiles, false, "*.take"))
    {
        Entry e;
        e.file = f;
        const auto info = juce::JSON::parse (f.withFileExtension ("json").loadFileAsString());
        e.title = info.getProperty ("title", f.getFileNameWithoutExtension()).toString();
        const auto original = info.getProperty ("original", {}).toString();
        const auto audio = info.getProperty ("audioFolder", {}).toString();
        if (juce::File::isAbsolutePath (original))
            e.original = juce::File (original);
        if (juce::File::isAbsolutePath (audio))
            e.audioFolder = juce::File (audio);
        e.time = juce::Time ((juce::int64) info.getProperty ("time", f.getLastModificationTime().toMilliseconds()));
        entries.push_back (e);
    }
    std::sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b) { return a.time > b.time; });
    return entries;
}

void remove (const juce::String& key)
{
    const auto k = safeKey (key);
    if (k.isEmpty())
        return;
    folder().getChildFile (k + ".take").deleteFile();
    folder().getChildFile (k + ".json").deleteFile();
}

std::unique_ptr<Project> recover (const Entry& entry, juce::String& error)
{
    auto root = io::projectFromJson (entry.file.loadFileAsString(), error);
    if (! root.isValid())
        return nullptr;
    auto project = std::make_unique<Project> (root);
    project->setAudioFolder (entry.audioFolder);
    return project;
}
} // namespace take::autosave
