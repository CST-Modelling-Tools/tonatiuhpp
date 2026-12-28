#pragma once
#include "../renderer/WorldPresentation.h"
#include "../renderer/SnapshotSynchronization.h"
#include <QByteArray>
#include <QString>
#include <QStringList>

struct SnapshotFile {
    visualization::SceneSnapshot scene;
    QStringList urls; // aligned with occurrence order, not a unique identifier
    std::vector<visualization::OccurrenceHint> hints; // authored only, never terrain
    std::size_t authoredCount;
    visualization::WorldPresentation world;
    visualization::TerrainGeometry terrain;
    QByteArray sourceDigest, nonCameraDigest; // exact content, and validated non-camera payload
};
QByteArray readSnapshotBytes(const QString& path);
SnapshotFile readSnapshot(const QString& path);
SnapshotFile parseSnapshot(const QByteArray& bytes);
