#pragma once

#include <memory>
#include <QString>
#include "libraries/TonatiuhLibraries.h"
#include "libraries/simulation/ScientificDocument.h"

class ProjectDocument;

// Independent interpreter for the supported static scientific project
// subset. Unsupported or ambiguous scientific input fails explicitly;
// this interface never falls back to Coin or changes the authored file.
class TONATIUH_LIBRARIES ScientificProjectReader
{
public:
    // The usual legacy headless operation traces saved placements unless
    // tracker updates are explicitly requested. Make that choice explicit
    // at this boundary; never silently ignore a tracker.
    enum class TrackerPolicy { Reject, UseStoredPlacements };

    static std::unique_ptr<ScientificDocument> interpret(
        const ProjectDocument& project, QString* error = nullptr,
        TrackerPolicy trackers = TrackerPolicy::Reject);
    static std::unique_ptr<ScientificDocument> read(
        const QString& fileName, QString* error = nullptr,
        TrackerPolicy trackers = TrackerPolicy::Reject);
};
