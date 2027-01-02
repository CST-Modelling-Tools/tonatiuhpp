#include "LiveSnapshotPublisher.h"
#include "SceneExtraction.h"
#include "SnapshotExport.h"
#include "core/SceneInstanceBuilder.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/scene/TSceneKit.h"
#include "kernel/scene/TSeparatorKit.h"
#include <QDebug>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>

namespace native_extraction {
LiveSnapshotPublisher::LiveSnapshotPublisher(QObject* parent,std::function<TSceneKit*()> scene,
                                             const QString& path,bool startTimer,std::function<bool()> ready)
    : QObject(parent),scene_(std::move(scene)),ready_(std::move(ready)),path_(QFileInfo(path).absoluteFilePath()),
      layout_(changed,this),sun_(changed,this),terrain_(changed,this)
{
    const QFileInfo info(path_);
    if (path.isEmpty() || info.suffix().compare("json",Qt::CaseInsensitive)!=0 ||
        info.exists() || info.isSymLink() || !QFileInfo(info.absolutePath()).isDir()) {
        qWarning() << "Live snapshot disabled: use a new .json file in a private existing directory";
        return;
    }
    usable_=true;
    // The delay queue runs normally under SoQt. Do not force it, invoke
    // updateTrackers(), or export inside a Coin notification callback.
    timer_.setInterval(400);
    connect(&timer_,&QTimer::timeout,this,&LiveSnapshotPublisher::poll);
    if (startTimer) timer_.start();
}

void LiveSnapshotPublisher::changed(void* data,SoSensor*)
{
    static_cast<LiveSnapshotPublisher*>(data)->dirty_=true;
}

bool LiveSnapshotPublisher::attach(SoNodeSensor& sensor,SoNode* node)
{
    if (sensor.getAttachedNode()==node) return false;
    if (sensor.getAttachedNode()) sensor.detach();
    if (node) sensor.attach(node);
    return true;
}

void LiveSnapshotPublisher::publish(const QJsonObject& object)
{
    const auto bytes=QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (bytes==published_) return;
    QSaveFile file(path_);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
        throw std::runtime_error("Atomic live snapshot publication failed: "+file.errorString().toStdString());
    published_=bytes;
}

void LiveSnapshotPublisher::poll()
{
    if (!usable_ || pauses_ || (ready_ && !ready_())) return;
    try {
        TSceneKit* scene=scene_();
        const bool changedLayout=attach(layout_,scene ? scene->getLayout() : nullptr);
        const bool changedSun=attach(sun_,scene ? scene->getPart("world.sun",false) : nullptr);
        const bool changedTerrain=attach(terrain_,scene ? scene->getPart("world.terrain",false) : nullptr);
        if (scene!=lastScene_ || changedLayout) {
            lastScene_=scene;
            document_=QUuid::createUuid().toString(QUuid::WithoutBraces);
            cached_=QJsonObject{};
            dirty_=true;
        }
        dirty_=dirty_ || changedSun || changedTerrain || retry_;
        if (!scene) throw std::runtime_error("No active scene");
        const auto camera=cameraJson(readCamera(*scene));
        if (dirty_) {
            dirty_=false;
            cached_=QJsonObject{};
            // Temporary canonical occurrence tree, exactly as GUI preview
            // bounds and the accepted extractor use. No tracker recomputation.
            auto tree=SceneInstanceBuilder::build(scene);
            if (!tree.layoutRoot) throw std::runtime_error("Missing layout root");
            validateLayout(*tree.layoutRoot);
            tree.layoutRoot->updateTree(Transform::Identity);
            cached_=snapshotJson(extract(*tree.layoutRoot),*scene);
            cached_.insert("live_document",document_);
        } else if (cached_.isEmpty()) {
            return; // last scene extraction rejected; await relevant change
        } else {
            auto world=cached_.value("world").toObject();
            if (world.value("camera")==camera && !retry_) return;
            world.insert("camera",camera);
            cached_.insert("world",world);
        }
        publish(cached_);
        retry_=false;
    } catch (const std::exception& e) {
        cached_=QJsonObject{};
        dirty_=true;
        const QJsonObject rejected{{"schema","tonatiuhpp.live-error.v1"},
                                  {"message",QString::fromUtf8(e.what())}};
        const auto previous=published_;
        try {
            publish(rejected); // viewer retains last valid revision, visibly stale
            retry_=false;
        } catch (const std::exception&) {
            retry_=true; // e.g. a transient Windows sharing violation
        }
        if (previous!=published_ || retry_) qWarning() << "Live snapshot unavailable:" << e.what();
    }
}
}
