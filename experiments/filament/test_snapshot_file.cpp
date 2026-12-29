#include "SnapshotFile.h"
#include "../renderer/SnapshotView.h"
#include <QByteArray>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <iostream>

void check(bool value) { if (!value) throw std::runtime_error("Snapshot JSON test failed"); }
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
    const QByteArray valid=R"({
      "schema":"tonatiuhpp.visualization-snapshot.v4",
      "coordinate_system":"right-handed XYZ metres, Z up",
      "geometry_source":"Coin display triangles, not optical geometry",
      "tracker_policy":"saved_transforms_no_solve",
      "meshes":[{"positions":[[0,0,0],[1,0,0],[0,1,0]],"normals":[[0,0,1],[0,0,1],[0,0,1]],"triangles":[0,1,2]}],
      "appearances":[[0.2,0.4,0.6,0.75]],
      "display_materials":[{"ambient":[0.65,0.72,0.79],"specular":[0.3,0.25,0.2],"emissive":[0,0,0],"shininess":0.5,"finish":"matte"}],
      "world":{"camera":{"position":[10,20,100],"azimuth_deg":25,"elevation_deg":-90,"perspective":false,"angle_deg":30,"orthographic_height_m":40},"sun":{"azimuth_deg":0,"elevation_deg":90,"dni_w_m2":1000,"ray_direction":[0,0,-1]},
        "terrain":{"fill":true,"grid":true,"min":[0,0,0],"max":[30,40,0],"steps":[1,1,1],"divisions":[5,5,5]}},
      "instances":[
        {"id":"0","url":"/same","shape_type":"ShapePlanar","child_rows":[0],"mesh":0,"appearance":0,
         "affine":{"x":[2,0,0],"y":[0,3,0],"z":[0,0,1],"origin":[10,20,30]},
         "selectable":true,"casts_shadows":true,"receives_shadows":true,"reverse_normals":false},
        {"id":"18446744073709551615","url":"/same","shape_type":"ShapePlanar","child_rows":[1],"mesh":0,"appearance":0,
         "affine":{"x":[2,0,0],"y":[0,3,0],"z":[0,0,1],"origin":[10,20,31]},
         "selectable":true,"casts_shadows":true,"receives_shadows":true,"reverse_normals":false}]
    })";
    const auto parsed=parseSnapshot(valid);
    auto movedCamera=valid;
    movedCamera.replace("[10,20,100]","[10,20,105]");
    check(movedCamera!=valid);
    const auto cameraRevision=parseSnapshot(movedCamera);
    check(cameraRevision.sourceDigest!=parsed.sourceDigest &&
          cameraRevision.nonCameraDigest==parsed.nonCameraDigest);
    auto otherDocument=valid;
    otherDocument.replace("\"schema\"","\"live_document\":\"new-document\",\"schema\"");
    check(parseSnapshot(otherDocument).nonCameraDigest!=parsed.nonCameraDigest);
    check(parsed.authoredCount==2 && parsed.scene.instances().size()==3 && parsed.scene.meshes().size()==2);
    const auto& ground=parsed.scene.instances().back();
    check(ground.id==1 && !ground.selectable && !ground.castsShadows && ground.receivesShadows);
    check(parsed.world.camera && !parsed.world.camera->perspective &&
          parsed.world.camera->elevation==-90 && parsed.world.camera->orthographicHeight==40);
    auto legacy=valid;
    legacy.replace("snapshot.v4","snapshot.v3");
    check(!parseSnapshot(legacy).world.camera);
    auto cameraNull=valid;
    cameraNull.replace("{\"position\":[10,20,100],\"azimuth_deg\":25,\"elevation_deg\":-90,\"perspective\":false,\"angle_deg\":30,\"orthographic_height_m\":40}","null");
    check(!parseSnapshot(cameraNull).world.camera);
    check(parsed.terrain.fill && parsed.terrain.width==30 && parsed.terrain.height==40);
    check(parsed.urls[0]==parsed.urls[1]);
    check(parsed.hints.size()==2 && parsed.hints[0].id==0 &&
          parsed.hints[0].url=="/same" && parsed.hints[0].shapeType=="ShapePlanar");
    check(!visualization::remapSelection(parsed.scene,parsed.hints,parsed.scene,parsed.hints,0));
    auto ambientEdit=valid;
    ambientEdit.replace("[0.65,0.72,0.79]","[1,0,0]");
    auto diffuseEdit=valid;
    diffuseEdit.replace("[0.2,0.4,0.6,0.75]","[0,1,0,0.75]");
    const auto ambientRevision=parseSnapshot(ambientEdit);
    const auto diffuseRevision=parseSnapshot(diffuseEdit);
    const auto originalDisplay=visualization::displayMaterial(parsed.scene.appearances()[0]);
    const auto ambientDisplay=visualization::displayMaterial(ambientRevision.scene.appearances()[0]);
    const auto diffuseDisplay=visualization::displayMaterial(diffuseRevision.scene.appearances()[0]);
    check(ambientRevision.nonCameraDigest!=parsed.nonCameraDigest &&
          diffuseRevision.nonCameraDigest!=parsed.nonCameraDigest);
    check(ambientDisplay.diffuse==originalDisplay.diffuse && ambientDisplay.ambient!=originalDisplay.ambient);
    check(diffuseDisplay.ambient==originalDisplay.ambient && diffuseDisplay.diffuse!=originalDisplay.diffuse);
    // Exercise the real decoded correspondence metadata and changed ordinal.
    auto before=valid;
    before.replace("\"id\":\"0\",\"url\":\"/same\"","\"id\":\"0\",\"url\":\"/A\"");
    auto after=before;
    after.replace("\"id\":\"0\"","\"id\":\"42\"");
    after.replace("\"origin\":[10,20,30]","\"origin\":[12,20,30]");
    const auto oldRevision=parseSnapshot(before);
    const auto newRevision=parseSnapshot(after);
    check(visualization::remapSelection(oldRevision.scene,oldRevision.hints,
                                       newRevision.scene,newRevision.hints,0)==42);
    check(oldRevision.nonCameraDigest!=newRevision.nonCameraDigest);
    check(oldRevision.scene.find(0)->transform.origin.x==10 &&
          newRevision.scene.find(42)->transform.origin.x==12);
    check(parsed.scene.instances()[1].id==std::numeric_limits<std::uint64_t>::max());
    const visualization::SnapshotView view(parsed.scene,parsed.authoredCount);
    check(view.center().z==30.5);
    check(view.pick({{10.2,20.2,40},{0,0,-1}})==parsed.scene.instances()[1].id);
    check(!view.pick({{15,15,40},{0,0,-1}})); // terrain cannot be selected
    auto gridOnly=valid;
    gridOnly.replace("\"fill\":true","\"fill\":false");
    const auto parsedGrid=parseSnapshot(gridOnly);
    check(parsedGrid.scene.instances().size()==parsedGrid.authoredCount && !parsedGrid.terrain.fill &&
          !parsedGrid.terrain.lines[0].empty());
    auto empty=QJsonDocument::fromJson(valid).object();
    for (const auto* key:{"meshes","appearances","display_materials","instances"})
        empty.insert(QString::fromLatin1(key),QJsonArray{});
    const auto bytes=QJsonDocument(empty).toJson();
    bool emptyRejected=false;
    try { (void)parseSnapshot(bytes); } catch (const std::invalid_argument&) { emptyRejected=true; }
    check(emptyRejected);
    auto editor=parseSnapshot(bytes,true);
    auto fallback=editor.editorBounds();
    check(editor.authoredCount==0 && editor.scene.instances().size()==1);
    visualization::SnapshotView terrainOnly(editor.scene,0,&fallback);
    check(!terrainOnly.pick({{10,10,100},{0,0,-1}}));
    auto world=empty.value("world").toObject();
    auto terrain=world.value("terrain").toObject();
    terrain["fill"]=false; terrain["grid"]=false;
    world["terrain"]=terrain; empty["world"]=world;
    auto trulyEmpty=parseSnapshot(QJsonDocument(empty).toJson(),true);
    check(trulyEmpty.scene.instances().empty());
    const auto emptyBounds=trulyEmpty.editorBounds();
    visualization::SnapshotView emptyView(trulyEmpty.scene,0,&emptyBounds);
    check(!emptyView.pick({{0,0,10},{0,0,-1}}));
    auto reflective=valid;
    reflective.replace("0.6,0.75","0.6,1.0");
    reflective.replace("\"finish\":\"matte\"","\"finish\":\"mirror\"");
    const auto parsedReflective=parseSnapshot(reflective);
    check(visualization::reflectiveFinish(parsedReflective.scene.appearances()[0]));
    check(!visualization::reflectiveFinish(parsedReflective.scene.appearances().back()));
    auto reject=[&](const char* from,const char* to) {
        auto bad=valid; bad.replace(from,to); check(bad!=valid);
        bool failed=false;
        try { (void)parseSnapshot(bad); } catch (const std::invalid_argument&) { failed=true; }
        check(failed);
    };
    reject("\"camera\"","\"missing_camera\"");
    reject("\"angle_deg\":30","\"angle_deg\":180");
    reject("\"orthographic_height_m\":40","\"orthographic_height_m\":0");
    reject("\"perspective\":false","\"perspective\":0");
    reject("\"shape_type\"","\"missing_shape_type\"");
    reject("\"normals\"","\"old_normals\"");
    reject("[0,0,1],[0,0,1],[0,0,1]","[0,0,0],[0,0,1],[0,0,1]");
    reject("[0,1,2]","[0,1,3]");
    reject("\"child_rows\":[1]","\"child_rows\":[0]");
    reject("18446744073709551615","0");
    reject("\"appearance\":0","\"appearance\":1");
    reject("\"selectable\":true","\"selectable\":1");
    reject("saved_transforms_no_solve","unknown");
    reject("\"finish\":\"matte\"","\"finish\":\"mirror\""); // translucent
    reject("\"finish\":\"matte\"","\"finish\":\"unknown\"");
    reject("\"world\"","\"missing_world\"");
    reject("\"ray_direction\":[0,0,-1]","\"ray_direction\":[0,1,0]");
    reject("\"steps\":[1,1,1]","\"steps\":[0,1,1]");
    reject("\"display_materials\"","\"old_materials\"");
    reject("\"x\":[2,0,0]","\"x\":[0,0,0]");
    std::cout << "PASS: native snapshot parsing, resource references and malformed input rejection\n";
}
