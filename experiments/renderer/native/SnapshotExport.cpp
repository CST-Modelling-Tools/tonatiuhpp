#include "SnapshotExport.h"
#include "SnapshotSerialization.h"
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
    return serialization::cameraJson(value);
}
WorldPresentation readWorldPresentation(TSceneKit& scene)
{
    return readWorld(scene);
}
QJsonObject snapshotJson(const Extraction& extraction,const WorldPresentation& world)
{
    return serialization::report(extraction,world,"Coin display triangles, not optical geometry").object();
}
QJsonObject snapshotJson(const Extraction& extraction,TSceneKit& scene)
{
    return snapshotJson(extraction,readWorldPresentation(scene));
}
}
