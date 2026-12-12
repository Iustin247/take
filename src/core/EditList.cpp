#include "core/EditList.h"
#include "core/Doc.h"
#include "core/Project.h"

namespace take
{
EditReport applyEdits (Project& project, const std::vector<RegionEdit>& edits, const juce::String& undoName)
{
    EditReport report;
    report.status.reserve (edits.size());

    project.beginGesture (undoName);

    for (const auto& edit : edits)
    {
        auto region = doc::findById (project.state(), edit.regionId);
        if (! region.isValid() || ! region.hasType (ids::CLIP) || ! edit.property.isValid())
        {
            report.status.push_back (EditStatus::Missing);
            ++report.missing;
            continue;
        }

        if (edit.property != ids::locked && doc::isRegionLocked (region))
        {
            report.status.push_back (EditStatus::Locked);
            ++report.locked;
            continue;
        }

        if (region.getProperty (edit.property) != edit.expected)
        {
            report.status.push_back (EditStatus::Stale);
            ++report.stale;
            continue;
        }

        region.setProperty (edit.property, edit.value, project.um());
        report.status.push_back (EditStatus::Applied);
        ++report.applied;
    }

    return report;
}
} // namespace take
