#include "core/History.h"
#include "core/Doc.h"
#include "core/Project.h"

namespace take
{
namespace snapshots
{
    juce::ValueTree take (Project& project, const juce::String& name)
    {
        auto copy = project.state().createCopy();
        copy.removeChild (copy.getChildWithName (ids::SNAPSHOTS), nullptr);

        juce::ValueTree snapshot (ids::SNAPSHOT);
        snapshot.setProperty (ids::id, project.newId ('h'), nullptr);
        snapshot.setProperty (ids::name, name.trim().isNotEmpty() ? name.trim() : nextName (project.state()), nullptr);
        snapshot.setProperty (ids::time, juce::Time::currentTimeMillis(), nullptr);
        snapshot.appendChild (copy, nullptr);
        doc::container (project.state(), ids::SNAPSHOTS).appendChild (snapshot, project.um());
        return snapshot;
    }

    bool restore (Project& project, const juce::String& snapshotId)
    {
        auto root = project.state();
        const auto snapshotsNode = doc::container (root, ids::SNAPSHOTS);
        juce::ValueTree snapshot;
        for (const auto& s : snapshotsNode)
            if (s.getProperty (ids::id).toString() == snapshotId)
                snapshot = s;
        const auto saved = snapshot.getChildWithName (ids::PROJECT);
        if (! saved.isValid())
            return false;

        take (project, "Before restoring " + snapshot.getProperty (ids::name).toString());

        // Properties: set what the snapshot has, remove what it lacks.
        for (int i = root.getNumProperties(); --i >= 0;)
        {
            const auto name = root.getPropertyName (i);
            if (! saved.hasProperty (name))
                root.removeProperty (name, project.um());
        }
        for (int i = 0; i < saved.getNumProperties(); ++i)
        {
            const auto name = saved.getPropertyName (i);
            root.setProperty (name, saved.getProperty (name), project.um());
        }

        // Children: everything but the snapshots themselves.
        for (int i = root.getNumChildren(); --i >= 0;)
            if (! root.getChild (i).hasType (ids::SNAPSHOTS))
                root.removeChild (i, project.um());
        int index = 0;
        for (const auto& child : saved)
            root.addChild (child.createCopy(), index++, project.um());
        return true;
    }

    bool remove (Project& project, const juce::String& snapshotId)
    {
        auto container = doc::container (project.state(), ids::SNAPSHOTS);
        for (const auto& s : container)
            if (s.getProperty (ids::id).toString() == snapshotId)
            {
                container.removeChild (s, project.um());
                return true;
            }
        return false;
    }

    juce::String nextName (const juce::ValueTree& root)
    {
        return "Snapshot " + juce::String (doc::container (root, ids::SNAPSHOTS).getNumChildren() + 1);
    }
} // namespace snapshots

namespace comments
{
    juce::ValueTree add (Project& project, Tick t, const juce::String& text)
    {
        juce::ValueTree comment (ids::COMMENT);
        comment.setProperty (ids::id, project.newId ('m'), nullptr);
        comment.setProperty (ids::t, (juce::int64) std::max<Tick> (0, t), nullptr);
        comment.setProperty (ids::text, text.trim(), nullptr);

        // Keep them in time order.
        auto container = doc::container (project.state(), ids::COMMENTS);
        int index = 0;
        while (index < container.getNumChildren() && doc::getTick (container.getChild (index), ids::t) <= t)
            ++index;
        container.addChild (comment, index, project.um());
        return comment;
    }

    bool edit (Project& project, const juce::String& commentId, const juce::String& text)
    {
        auto comment = doc::findById (project.state(), commentId);
        if (! comment.hasType (ids::COMMENT))
            return false;
        comment.setProperty (ids::text, text.trim(), project.um());
        return true;
    }

    bool remove (Project& project, const juce::String& commentId)
    {
        auto comment = doc::findById (project.state(), commentId);
        if (! comment.hasType (ids::COMMENT))
            return false;
        comment.getParent().removeChild (comment, project.um());
        return true;
    }
} // namespace comments
} // namespace take
