#include "SceneExtraction.h"
#include "SnapshotExport.h"

#include "core/CorePluginRegistry.h"
#include "core/SceneInstanceBuilder.h"
#include "core/SceneLoader.h"
#include "core/TonatiuhCore.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/scene/TSceneKit.h"

#include <Inventor/SoDB.h>
#include <Inventor/sensors/SoSensorManager.h>

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QDebug>

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if (args.size()!=3) {
        qCritical() << "Usage: tonatiuhpp-scene-snapshot <scene.tnhpp> <new-snapshot.json>";
        return 2;
    }
    if (!QFileInfo(args[1]).isFile() || QFileInfo::exists(args[2])) {
        qCritical() << "Input must be an existing scene; output must be a new file";
        return 2;
    }
    try {
        TonatiuhCore::setHeadlessPluginMode(true);
        TonatiuhCore::initializeCoin();
        CorePluginRegistry plugins;
        plugins.loadScenePlugins(TonatiuhCore::pluginSearchPaths(app.applicationDirPath()));
        TonatiuhCore::setProjectSearchPaths(args[1]);

        // Private loaded copy only. Let load-triggered display sensors finish
        // before capturing; do not call updateTrackers or change optical fields.
        LoadedScene scene;
        QString error;
        if (!SceneLoader::readFile(args[1],&scene,&error))
            throw std::runtime_error(error.toStdString());
        const auto tree=SceneInstanceBuilder::build(scene.get());
        if (!tree.layoutRoot) throw std::runtime_error("Missing layout root");
        native_extraction::validateLayout(*tree.layoutRoot);
        // Reject unsupported imported tracker meshes before processing the
        // queued display sensors. Tracker parents remain unset in this private
        // load; the tracker target sensor therefore does not update geometry.
        SoDB::getSensorManager()->processDelayQueue(TRUE);
        // Same transform preparation as scientific tracing, on our private tree.
        tree.layoutRoot->updateTree(Transform::Identity);
        const auto extracted=native_extraction::extract(*tree.layoutRoot);
        const auto bytes=QJsonDocument(native_extraction::snapshotJson(extracted,*scene.get())).toJson(QJsonDocument::Compact);
        QSaveFile file(args[2]);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
            throw std::runtime_error("Writing snapshot failed: "+file.errorString().toStdString());
        qInfo() << "PASS:" << extracted.snapshot.instances().size()
                << "occurrences," << extracted.snapshot.meshes().size() << "shared display meshes,"
                << extracted.trackerControls.size() << "passive tracker controls";
    } catch (const std::exception& e) {
        qCritical() << e.what();
        return 1;
    }
    return 0;
}
