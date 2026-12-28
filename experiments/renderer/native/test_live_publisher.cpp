#include "LiveSnapshotPublisher.h"
#include "core/CorePluginRegistry.h"
#include "core/SceneLoader.h"
#include "core/TonatiuhCore.h"
#include "kernel/scene/TSceneKit.h"
#include "kernel/scene/TCameraKit.h"
#include "kernel/scene/GridNode.h"
#include "kernel/scene/TSeparatorKit.h"
#include <Inventor/nodes/SoGroup.h>
#include <Inventor/fields/SoField.h>
#include <Inventor/SbString.h>
#include <QJsonArray>
#include <Inventor/SoDB.h>
#include <Inventor/sensors/SoSensorManager.h>
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QDebug>
#include <stdexcept>

namespace {
void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
QByteArray bytes(const QString& path) {
    QFile f(path);
    require(f.open(QIODevice::ReadOnly),"Cannot read publication");
    const auto data=f.readAll();
    require(f.error()==QFileDevice::NoError,"Read failed");
    return data;
}
QJsonObject read(const QString& path) {
    const auto doc=QJsonDocument::fromJson(bytes(path));
    require(doc.isObject(),"Missing atomic JSON publication");
    return doc.object();
}
QJsonObject nonCamera(QJsonObject snapshot) {
    auto world=snapshot.value("world").toObject();
    world.remove("camera");
    snapshot.insert("world",world);
    return snapshot;
}
void settle() { SoDB::getSensorManager()->processDelayQueue(TRUE); }
}
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
    try {
        require(app.arguments().size()==2,"Expected fixture path");
        const auto fixture=app.arguments().at(1);
        const auto original=bytes(fixture);
        TonatiuhCore::setHeadlessPluginMode(true);
        TonatiuhCore::initializeCoin();
        CorePluginRegistry plugins;
        plugins.loadScenePlugins(TonatiuhCore::pluginSearchPaths(app.applicationDirPath()));
        TonatiuhCore::setProjectSearchPaths(fixture);
        LoadedScene first,second;
        QString error;
        require(SceneLoader::readFile(fixture,&first,&error),"Fixture load failed");
        require(SceneLoader::readFile(fixture,&second,&error),"Second fixture load failed");
        settle();
        QTemporaryDir directory;
        require(directory.isValid(),"Temporary directory failed");
        const auto path=directory.filePath("live.json");
        auto* active=first.get();
        native_extraction::LiveSnapshotPublisher publisher(nullptr,[&]{return active;},path,false);
        publisher.poll();
        const auto initial=read(path);
        require(initial.value("schema").toString()=="tonatiuhpp.visualization-snapshot.v4","Initial export rejected");
        require(!initial.value("live_document").toString().isEmpty(),"Missing live document token");
        auto* camera=dynamic_cast<TCameraKit*>(active->getPart("world.camera",false));
        auto* grid=dynamic_cast<GridNode*>(active->getPart("world.terrain.grid",false));
        require(camera && grid,"Missing fixture camera or terrain");
        auto position=camera->position.getValue();
        position[0]+=3;
        camera->position.setValue(position);
        settle();
        publisher.poll();
        const auto moved=read(path);
        require(moved!=initial && nonCamera(moved)==nonCamera(initial),"Camera-only publication changed scene");
        require(camera->position.getValue()==position,"Publisher changed camera");
        const bool fill=!grid->fill.getValue();
        publisher.pause();
        grid->fill.setValue(fill);
        settle();
        publisher.poll();
        require(read(path)==moved,"Publication while suspended");
        publisher.resume();
        publisher.poll();
        const auto terrain=read(path);
        require(terrain.value("world").toObject().value("terrain").toObject().value("fill").toBool()==fill,
                "Terrain notification not published");
        require(nonCamera(terrain)!=nonCamera(moved),"Terrain edit did not change scene");
        grid->fill.setValue(!fill);
        settle();
        publisher.poll();
        require(read(path).value("world").toObject().value("terrain").toObject().value("fill").toBool()!=fill,
                "Unpaused terrain notification not published");
        auto* group=dynamic_cast<SoGroup*>(active->getLayout()->getPart("group",false));
        require(group && group->getNumChildren()>0,"Missing layout group");
        auto* firstPanel=dynamic_cast<TSeparatorKit*>(group->getChild(0));
        require(firstPanel,"Missing first panel separator");
        auto* transform=firstPanel->getPart("transform",false);
        require(transform,"Missing authored transform");
        auto* translation=transform->getField("translation");
        require(translation && translation->set("5 4 4"),"Cannot edit translation");
        SbString before;
        translation->get(before);
        settle();
        publisher.poll();
        const auto instances=read(path).value("instances").toArray();
        const auto origin=instances.at(0).toObject().value("affine").toObject().value("origin").toArray();
        require(origin.at(0).toDouble()==5.0,"Live transform change not exported");
        SbString after;
        translation->get(after);
        require(before==after,"Publication changed authored transform");
        active=nullptr;
        publisher.poll();
        require(read(path).value("schema").toString()=="tonatiuhpp.live-error.v1","Missing rejected status");
        active=second.get();
        publisher.poll();
        const auto reopened=read(path);
        require(reopened.value("schema")==initial.value("schema") &&
                reopened.value("live_document")!=initial.value("live_document"),"Document replacement not published");
        // Refuse to overwrite any pre-existing file, even one containing valid JSON.
        native_extraction::LiveSnapshotPublisher refused(nullptr,[&]{return active;},path,false);
        refused.poll();
        require(read(path)==reopened,"Existing file overwritten by second publisher");
        require(bytes(fixture)==original,"Fixture changed on disk");
        qInfo() << "PASS: initial publication, camera-only revision, terrain and layout sensors, suspended publication, error and recovery, document replacement, source preserved";
    } catch (const std::exception& e) {
        qCritical() << e.what();
        return 1;
    }
    return 0;
}
