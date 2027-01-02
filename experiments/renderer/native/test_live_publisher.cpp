#include "LiveSnapshotPublisher.h"
#include "SceneExtraction.h"
#include "SnapshotExport.h"
#include "core/SceneInstanceBuilder.h"
#include "kernel/run/InstanceNode.h"
#include "core/CorePluginRegistry.h"
#include "core/SceneLoader.h"
#include "core/TonatiuhCore.h"
#include "kernel/scene/TSceneKit.h"
#include "kernel/scene/TCameraKit.h"
#include "kernel/scene/GridNode.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include <QScopedValueRollback>
#include <Inventor/nodes/SoGroup.h>
#include <Inventor/nodes/SoMaterial.h>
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
        auto* panelGroup=dynamic_cast<SoGroup*>(firstPanel->getPart("group",false));
        require(panelGroup && panelGroup->getNumChildren()==1,"Missing source panel");
        auto* sourcePanel=dynamic_cast<TShapeKit*>(panelGroup->getChild(0));
        require(sourcePanel && sourcePanel->displayShapeKit(),"Missing source display kit");
        auto* material=dynamic_cast<SoMaterial*>(sourcePanel->material.getValue());
        require(material!=nullptr,"Missing authored display material");
        const auto originalAmbient=material->ambientColor[0];
        const auto originalDiffuse=material->diffuseColor[0];
        const auto beforeColor=read(path);
        const auto index=beforeColor.value("instances").toArray().at(0).toObject().value("appearance").toInt();
        material->ambientColor.setValue(.25f,.75f,.5f);
        settle();
        publisher.poll();
        const auto ambientOnly=read(path);
        const auto legacy=ambientOnly.value("display_materials").toArray().at(index).toObject();
        require(legacy.value("ambient").toArray()==QJsonArray{.25,.75,.5} &&
                ambientOnly.value("appearances")==beforeColor.value("appearances"),
                "Ambient edit not independently published");
        material->diffuseColor.setValue(1.f,.5f,0.f);
        settle();
        publisher.poll();
        const auto diffuseOnly=read(path);
        const auto rgba=diffuseOnly.value("appearances").toArray().at(index).toArray();
        require(rgba.size()==4 && rgba.at(0).toDouble()==1 && rgba.at(1).toDouble()==.5 &&
                rgba.at(2).toDouble()==0 && diffuseOnly.value("display_materials")==ambientOnly.value("display_materials"),
                "Diffuse edit not independently published");
        require(material->ambientColor[0]==SbColor(.25f,.75f,.5f) &&
                material->diffuseColor[0]==SbColor(1.f,.5f,0.f),
                "Publisher changed authored display colors");
        material->ambientColor.setValue(originalAmbient);
        material->diffuseColor.setValue(originalDiffuse);
        settle();
        publisher.poll();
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
        // Reproduce GUI Paste Copy: Coin deep-copies a separator, including
        // its TShapeKit display children, then inserts it in the layout.
        // Extract immediately, without processing delayed field sensors.
        auto* copied=dynamic_cast<TSeparatorKit*>(firstPanel->copy(true));
        require(copied,"Copy of separator failed");
        copied->ref(); // command-like lifetime across removal and reinsertion
        group->addChild(copied);
        auto* copyGroup=dynamic_cast<SoGroup*>(copied->getPart("group",false));
        require(copyGroup && copyGroup->getNumChildren()==1,"Missing copied panel group");
        auto* copyPanel=dynamic_cast<TShapeKit*>(copyGroup->getChild(0));
        require(copyPanel && copyPanel!=sourcePanel && copyPanel->displayShapeKit() &&
                copyPanel->displayShapeKit()!=sourcePanel->displayShapeKit(),
                "Deep copy does not own its own display kit");
        // Use the same frozen occurrence preparation as the embedded GUI.
        const auto capture=[&] {
            auto tree=SceneInstanceBuilder::build(first.get());
            const auto resolved=tree.layoutRoot->resolvedLayout();
            native_extraction::validateLayout(*tree.layoutRoot);
            const auto snapshot=native_extraction::snapshotJson(native_extraction::extract(*tree.layoutRoot,true),*first.get());
            // The shared live revision must project precisely the same
            // occurrence and mesh data as the accepted standalone path.
            tree.layoutRoot->updateTree(Transform::Identity);
            require(native_extraction::snapshotJson(native_extraction::extract(*tree.layoutRoot,true),*first.get())==snapshot,
                    "Live scientific placement differs from fresh extraction");
            return snapshot;
        };
        const auto copiedSnapshot=capture(); // actual immediate copy path
        const auto copyInstances=copiedSnapshot.value("instances").toArray();
        require(copyInstances.size()==4,"Copied occurrence missing");
        auto originalInstance=copyInstances.at(0).toObject();
        auto copiedInstance=copyInstances.at(3).toObject();
        const auto meshes=copiedSnapshot.value("meshes").toArray();
        const auto appearances=copiedSnapshot.value("appearances").toArray();
        const auto styles=copiedSnapshot.value("display_materials").toArray();
        require(meshes.at(originalInstance.value("mesh").toInt())==
                meshes.at(copiedInstance.value("mesh").toInt()) &&
                appearances.at(originalInstance.value("appearance").toInt())==
                appearances.at(copiedInstance.value("appearance").toInt()) &&
                styles.at(originalInstance.value("appearance").toInt())==
                styles.at(copiedInstance.value("appearance").toInt()) &&
                originalInstance.value("affine")==copiedInstance.value("affine"),
                "Copied display geometry, material or placement differs");
        // Deterministic check even if a particular Coin build refreshes the
        // legacy cache synchronously: extraction must not depend on it.
        {
            QScopedValueRollback<SoShapeKit*> cache(copyPanel->m_shapeKit,nullptr);
            require(capture()==copiedSnapshot,"Extraction depends on transient display cache");
        }
        settle();
        require(capture()==copiedSnapshot,"Copy changed after delayed sensor processing");
        group->removeChild(copied);
        require(capture().value("instances").toArray().size()==3,"Removal not reflected");
        group->addChild(copied);
        require(capture()==copiedSnapshot,"Reinserted copy differs");
        group->removeChild(copied);
        copied->unref();
        group->addChild(firstPanel); // Paste Link: shared Coin identity, distinct occurrence
        const auto linked=capture().value("instances").toArray();
        require(linked.size()==4 &&
                linked.at(0).toObject().value("mesh")==linked.at(3).toObject().value("mesh"),
                "Linked occurrence missing or not shared");
        group->removeChild(group->getNumChildren()-1);
        require(capture().value("instances").toArray().size()==3,"Linked removal not reflected");
        // The embedded editor accepts an intentionally empty document,
        // unlike the standalone extractor and historical file publisher.
        group->removeAllChildren();
        settle();
        const auto tree=SceneInstanceBuilder::build(first.get());
        require(tree.layoutRoot!=nullptr,"Empty editor layout root missing");
        native_extraction::validateLayout(*tree.layoutRoot);
        tree.layoutRoot->updateTree(Transform::Identity);
        bool rejected=false;
        try { (void)native_extraction::extract(*tree.layoutRoot); }
        catch (const std::runtime_error&) { rejected=true; }
        require(rejected,"Standalone empty-scene rejection changed");
        const auto blank=native_extraction::extract(*tree.layoutRoot,true);
        require(blank.snapshot.instances().empty() && blank.occurrences.empty(),"Empty editor extraction incorrect");
        require(native_extraction::snapshotJson(blank,*first.get()).value("instances").toArray().isEmpty(),
                "Empty editor snapshot has authored instances");
        require(bytes(fixture)==original,"Fixture changed on disk");
        qInfo() << "PASS: initial publication, camera-only revision, terrain and layout sensors, suspended publication, error and recovery, document replacement, source preserved";
    } catch (const std::exception& e) {
        qCritical() << e.what();
        return 1;
    }
    return 0;
}
