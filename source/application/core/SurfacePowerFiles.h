#pragma once

#include <QJsonObject>
#include <QMap>
#include <QString>

#include "core/SimulationConfig.h"

class InstanceNode;
struct RayTraceExecutorResult;

// Widget-free file contract shared by the GUI and CLI. Selection identity,
// counting and normalization remain in TracePreparation/SimulationSession.
namespace SurfacePowerFiles
{
struct Job
{
    QString sceneFile;
    // A live-only job is a parameter descriptor, not an independently
    // executable file job. The original filename is informational only.
    bool inMemoryScene = false;
    QString sourceSceneFile;
    QString outputDirectory;
    SimulationConfig configuration;
    bool updateTrackers = false;
};

QMap<QString, int> catalog(const InstanceNode* layoutRoot);
// Shared scientific parameters, independent of file or live-scene provenance.
bool parseAnalysisParameters(const QJsonObject& document, SimulationConfig* configuration,
                             bool* updateTrackers, QString* error);
bool parseJob(const QJsonObject& document, const QString& baseDirectory, Job* job, QString* error, bool allowInMemory = false);
bool readJob(const QString& path, Job* job, QString* error, bool allowInMemory = false);
QJsonObject jobJson(const Job& job);
bool writeNewJson(const QString& path, const QJsonObject& document, QString* error);
bool validateNewResultDirectory(const QString& directory, QString* error);
QJsonObject integratedSurfacePowerJson(const RayTraceExecutorResult& result);
bool saveSurfacePowerResults(const QString& directory, const QString& scenePath,
                             std::uint64_t seed, bool updateTrackers, bool photonExport,
                             const RayTraceExecutorResult& result, QString* error,
                             bool liveScene = false, bool inMemoryScene = false,
                             const QString& sourceSceneFile = QString());
}
