#include "SnapshotExport.h"
#include "SceneExtraction.h"
#include "kernel/scene/GridNode.h"
#include "kernel/scene/TCameraKit.h"
#include "kernel/sun/SunPosition.h"
#include "kernel/scene/TSceneKit.h"
#include <QJsonArray>
#include <QJsonDocument>
namespace native_extraction {
using namespace visualization;
namespace {

QJsonArray jsonVec(Vec3 p)
{
    QJsonArray a;
    a.append(p.x); a.append(p.y); a.append(p.z);
    return a;
}

WorldPresentation readWorld(TSceneKit& scene)
{
    const auto* grid=dynamic_cast<GridNode*>(scene.getPart("world.terrain.grid",false));
    auto* sun=dynamic_cast<SunPosition*>(scene.getPart("world.sun.position",false));
    if (!grid || !sun) throw std::runtime_error("Missing native World terrain or Sun");
    if (grid->file.getValue().getString()[0]!='\0')
        throw std::runtime_error("File-backed World terrain is unsupported by this prototype");
    auto vec=[](const SbVec3d& v){ return Vec3{v[0],v[1],v[2]}; };
    const auto v=sun->getSunVector();
    WorldPresentation world;
    world.azimuth=sun->azimuth.getValue();
    world.elevation=sun->elevation.getValue();
    world.dni=sun->irradiance.getValue();
    world.rayDirection={-v.x,-v.y,-v.z};
    world.terrain={bool(grid->fill.getValue()),bool(grid->grid.getValue()),
                   vec(grid->min.getValue()),vec(grid->max.getValue()),vec(grid->steps.getValue()),
                   {grid->divisions.getValue()[0],grid->divisions.getValue()[1],grid->divisions.getValue()[2]}};
    world.camera=readCamera(scene);
    (void)world.illumination();
    (void)terrainGeometry(world.terrain);
    return world;
}
QJsonObject worldJson(const WorldPresentation& world)
{
    QJsonObject sun,terrain,top;
    sun.insert("azimuth_deg",world.azimuth);
    sun.insert("elevation_deg",world.elevation);
    sun.insert("dni_w_m2",world.dni);
    sun.insert("ray_direction",jsonVec(world.rayDirection));
    const auto& g=world.terrain;
    terrain.insert("fill",g.fill); terrain.insert("grid",g.grid);
    terrain.insert("min",jsonVec(g.min)); terrain.insert("max",jsonVec(g.max));
    terrain.insert("steps",jsonVec(g.steps));
    QJsonArray divs; for (int n:g.divisions) divs.append(n);
    terrain.insert("divisions",divs);
    top.insert("sun",sun); top.insert("terrain",terrain);
    top.insert("camera",cameraJson(world.camera));
    return top;
}
QJsonDocument report(const native_extraction::Extraction& scene,const WorldPresentation& world)
{
    QJsonArray meshes,appearances,instances,displayMaterials;
    for (const auto& m : scene.snapshot.meshes()) {
        QJsonArray positions,triangles,normals;
        for (auto p : m.positions) positions.append(jsonVec(p));
        for (auto i : m.triangles) triangles.append(double(i));
        QJsonObject entry;
        for (auto n : m.normals) normals.append(jsonVec(n));
        entry.insert("normals",normals);
        entry.insert("positions",positions);
        entry.insert("triangles",triangles);
        meshes.append(entry);
    }
    for (const auto& m : scene.snapshot.appearances()) {
        QJsonArray rgba;
        for (float v : m.rgba) rgba.append(double(v));
        appearances.append(rgba);
        const auto& mgl=m.legacy.value();
        QJsonObject style;
        const auto rgb=[](std::array<float,3> v){return jsonVec({v[0],v[1],v[2]});};
        style.insert("ambient",rgb(mgl.ambient));
        style.insert("specular",rgb(mgl.specular));
        style.insert("emissive",rgb(mgl.emissive));
        style.insert("shininess",double(mgl.shininess));
        style.insert("finish",m.finish==DisplayFinish::Mirror ? "mirror" : "matte");
        displayMaterials.append(style);
    }
    for (std::size_t n=0;n<scene.snapshot.instances().size();++n) {
        const auto& i=scene.snapshot.instances()[n];
        const auto& meta=scene.occurrences[n];
        QJsonObject entry,affine;
        affine.insert("origin",jsonVec(i.transform.origin));
        affine.insert("x",jsonVec(i.transform.x));
        affine.insert("y",jsonVec(i.transform.y));
        affine.insert("z",jsonVec(i.transform.z));
        QJsonArray path;
        for (int row : meta.childRows) path.append(row);
        entry.insert("id",QString::number(qulonglong(i.id)));
        entry.insert("url",meta.url);
        entry.insert("child_rows",path);
        entry.insert("shape_type",meta.shapeType);
        entry.insert("mesh",double(i.mesh));
        entry.insert("appearance",double(i.appearance));
        entry.insert("affine",affine);
        entry.insert("selectable",i.selectable);
        entry.insert("casts_shadows",i.castsShadows);
        entry.insert("receives_shadows",i.receivesShadows);
        entry.insert("reverse_normals",meta.reverseNormals);
        instances.append(entry);
    }
    QJsonArray trackerControls;
    for (const auto& tracker : scene.trackerControls) {
        QJsonObject entry;
        QJsonArray path;
        for (int row : tracker.childRows) path.append(row);
        entry.insert("url",tracker.url);
        entry.insert("child_rows",path);
        entry.insert("enabled",tracker.enabled);
        trackerControls.append(entry);
    }
    QJsonObject top;
    top.insert("schema","tonatiuhpp.visualization-snapshot.v4");
    top.insert("coordinate_system","right-handed XYZ metres, Z up");
    top.insert("geometry_source","Coin display triangles, not optical geometry");
    top.insert("occurrence_identity","snapshot-local ordinal and layout-relative child rows");
    top.insert("meshes",meshes);
    top.insert("appearances",appearances);
    top.insert("display_materials",displayMaterials);
    top.insert("world",worldJson(world));
    top.insert("instances",instances);
    top.insert("tracker_policy","saved_transforms_no_solve");
    top.insert("tracker_controls",trackerControls);
    return QJsonDocument(top);
}
}

std::optional<SavedCamera> readCamera(TSceneKit& scene)
{
    std::optional<SavedCamera> result;
    // Camera is a read-only optional part; do not instantiate an absent
    // camera or attach a GUI bridge/sensor on the private loaded scene.
    const auto* camera=dynamic_cast<TCameraKit*>(scene.getPart("world.camera",false));
    if (camera) {
        const auto p=camera->position.getValue();
        const auto r=camera->rotation.getValue();
        result=SavedCamera{{p[0],p[1],p[2]},r[0],r[1],
            bool(camera->perspective.getValue()),camera->angle.getValue(),
            camera->orthographicHeight.getValue()};
        result->validate();
    }
    return result;
}
QJsonValue cameraJson(const std::optional<SavedCamera>& value)
{
    if (!value) return QJsonValue(QJsonValue::Null);
    const auto& c=*value;
    QJsonObject camera;
    camera.insert("position",jsonVec(c.position));
    camera.insert("azimuth_deg",c.azimuth);
    camera.insert("elevation_deg",c.elevation);
    camera.insert("perspective",c.perspective);
    camera.insert("angle_deg",c.angle);
    camera.insert("orthographic_height_m",c.orthographicHeight);
    return camera;
}
WorldPresentation readWorldPresentation(TSceneKit& scene)
{
    return readWorld(scene);
}
QJsonObject snapshotJson(const Extraction& extraction,const WorldPresentation& world)
{
    return report(extraction,world).object();
}
QJsonObject snapshotJson(const Extraction& extraction,TSceneKit& scene)
{
    return snapshotJson(extraction,readWorldPresentation(scene));
}
}
