#pragma once
#include "SnapshotMetadata.h"
#include "../WorldPresentation.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
namespace native_extraction::serialization {
using namespace visualization;
inline QJsonArray jsonVec(Vec3 p)
{
    QJsonArray a;
    a.append(p.x); a.append(p.y); a.append(p.z);
    return a;
}

inline QJsonValue cameraJson(const std::optional<SavedCamera>& value)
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
inline QJsonObject worldJson(const WorldPresentation& world)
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
inline QJsonDocument report(const native_extraction::Extraction& scene,const WorldPresentation& world,const QString& geometrySource,
    const QString& trackerPolicy=QStringLiteral("saved_transforms_no_solve"))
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

        style.insert("ambient",jsonVec({mgl.ambient[0],mgl.ambient[1],mgl.ambient[2]}));
        style.insert("specular",jsonVec({mgl.specular[0],mgl.specular[1],mgl.specular[2]}));
        style.insert("emissive",jsonVec({mgl.emissive[0],mgl.emissive[1],mgl.emissive[2]}));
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
    top.insert("geometry_source",geometrySource);
    top.insert("occurrence_identity","snapshot-local ordinal and layout-relative child rows");
    top.insert("meshes",meshes);
    top.insert("appearances",appearances);
    top.insert("display_materials",displayMaterials);
    top.insert("world",worldJson(world));
    top.insert("instances",instances);
    top.insert("tracker_policy",trackerPolicy);
    top.insert("tracker_controls",trackerControls);
    return QJsonDocument(top);
}
}
