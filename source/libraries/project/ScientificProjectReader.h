#pragma once

#include <memory>
#include <QString>
#include <QByteArray>
#include "libraries/TonatiuhLibraries.h"
#include "libraries/simulation/ScientificDocument.h"

class ProjectDocument;

// Independent interpreter for the supported scientific project
// subset. Unsupported or ambiguous scientific input fails explicitly;
// this interface never falls back to Coin or changes the authored file.
class TONATIUH_LIBRARIES ScientificProjectReader
{
public:
    // The usual legacy headless operation traces saved placements unless
    // tracker updates are explicitly requested. Make that choice explicit
    // at this boundary; never silently ignore a tracker. UpdateTrackers
    // interprets supported tracker inputs and aims once using the saved sun;
    // callers may subsequently update the world and call updateTrackers().
    enum class TrackerPolicy { Reject, UseStoredPlacements, UpdateTrackers };

    static std::unique_ptr<ScientificDocument> interpret(
        const ProjectDocument& project, QString* error = nullptr,
        TrackerPolicy trackers = TrackerPolicy::Reject);
    // Transactional authored editing: reject ambiguous/shared occurrences,
    // revalidate with the same interpreter, and preserve unrelated bytes.
    static std::unique_ptr<ScientificDocument> replaceNodeBody(
        ProjectDocument& project, const QString& path, const QByteArray& body, QString* error = nullptr);
    static std::unique_ptr<ScientificDocument> setTransformField(
        ProjectDocument& project, const QString& path, const QString& field,
        const QString& value, QString* error = nullptr);
    static std::unique_ptr<ScientificDocument> read(
        const QString& fileName, QString* error = nullptr,
        TrackerPolicy trackers = TrackerPolicy::Reject);
};
