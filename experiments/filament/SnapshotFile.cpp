#include "SnapshotFile.h"
#include <QFile>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <limits>
#include <set>

namespace {
using namespace visualization;
void require(bool ok,const char* message) { if (!ok) throw std::invalid_argument(message); }
QJsonArray array(QJsonValue v) { require(v.isArray(),"Expected snapshot array"); return v.toArray(); }
QJsonObject object(QJsonValue v) { require(v.isObject(),"Expected snapshot object"); return v.toObject(); }
double number(QJsonValue v) {
    require(v.isDouble() && std::isfinite(v.toDouble()),"Expected finite number"); return v.toDouble();
}
std::uint32_t index(QJsonValue v) {
    const auto n=number(v);
    require(n>=0 && n<=std::numeric_limits<std::uint32_t>::max() && std::floor(n)==n,"Invalid snapshot index");
    return std::uint32_t(n);
}
Vec3 vec(QJsonValue v) {
    const auto a=array(v); require(a.size()==3,"Expected XYZ vector");
    return {number(a[0]),number(a[1]),number(a[2])};
}
std::array<float,3> rgb(QJsonValue v) {
    const auto c=vec(v);
    for (double n:{c.x,c.y,c.z}) require(n>=0 && n<=1,"Invalid display RGB");
    return {float(c.x),float(c.y),float(c.z)};
}
bool flag(QJsonValue v) { require(v.isBool(),"Expected snapshot boolean"); return v.toBool(); }
}
SnapshotFile parseSnapshot(const QByteArray& bytes,bool allowEmpty)
{
    using namespace visualization;
    QJsonParseError err;
    const auto doc=QJsonDocument::fromJson(bytes,&err);
    require(err.error==QJsonParseError::NoError && doc.isObject(),"Invalid snapshot JSON");
    const auto top=doc.object();
    const auto schema=top.value("schema").toString();
    const bool version4=schema=="tonatiuhpp.visualization-snapshot.v4";
    require((version4 || schema=="tonatiuhpp.visualization-snapshot.v3") &&
            top.value("coordinate_system").toString()=="right-handed XYZ metres, Z up" &&
            (top.value("geometry_source").toString()=="Coin display triangles, not optical geometry" ||
             (version4 && top.value("geometry_source").toString()=="Native scientific surface tessellation, not optical intersections")) &&
            (top.value("tracker_policy").toString()=="saved_transforms_no_solve" ||
             (version4 && top.value("geometry_source").toString()=="Native scientific surface tessellation, not optical intersections" &&
              top.value("tracker_policy").toString()=="native_updated_transforms")),
            "Unsupported snapshot contract");
    const auto w=object(top.value("world"));
    const auto sun=object(w.value("sun")),grid=object(w.value("terrain"));
    WorldPresentation world;
    if (version4) {
        const auto camera=w.value("camera");
        require(!camera.isUndefined(),"Missing saved camera entry");
        if (!camera.isNull()) {
            const auto c=object(camera);
            world.camera=SavedCamera{vec(c.value("position")),number(c.value("azimuth_deg")),
                number(c.value("elevation_deg")),flag(c.value("perspective")),
                number(c.value("angle_deg")),number(c.value("orthographic_height_m"))};
            world.camera->validate();
        }
    }
    world.azimuth=number(sun.value("azimuth_deg"));
    world.elevation=number(sun.value("elevation_deg"));
    world.dni=number(sun.value("dni_w_m2"));
    world.rayDirection=vec(sun.value("ray_direction"));
    world.terrain.fill=flag(grid.value("fill"));
    world.terrain.grid=flag(grid.value("grid"));
    world.terrain.min=vec(grid.value("min"));
    world.terrain.max=vec(grid.value("max"));
    world.terrain.steps=vec(grid.value("steps"));
    const auto divs=array(grid.value("divisions"));
    require(divs.size()==3,"Invalid terrain divisions");
    for (int k=0;k<3;++k) {
        const auto d=index(divs[k]);
        require(d>0 && d<=std::numeric_limits<int>::max(),"Invalid terrain divisions");
        world.terrain.divisions[k]=int(d);
    }
    (void)world.illumination();
    auto terrain=terrainGeometry(world.terrain);
    std::vector<Mesh> meshes;
    std::vector<Appearance> appearances;
    std::vector<Instance> instances;
    QStringList urls;
    std::vector<OccurrenceHint> hints;
    std::set<std::vector<std::uint32_t>> paths;
    for (auto v:array(top.value("meshes"))) {
        const auto o=object(v);
        Mesh m;
        for (auto p:array(o.value("positions"))) m.positions.push_back(vec(p));
        require(o.value("normals").isArray(),"Missing native normals: re-export using M3.3.2 extractor");
        for (auto n:array(o.value("normals"))) m.normals.push_back(vec(n));
        require(m.normals.size()==m.positions.size(),"Invalid native normal count");
        for (auto i:array(o.value("triangles"))) m.triangles.push_back(index(i));
        meshes.push_back(std::move(m));
    }
    const auto styles=array(top.value("display_materials"));
    const auto colors=array(top.value("appearances"));
    require(styles.size()==colors.size(),"Missing legacy display materials");
    for (qsizetype idx=0;idx<colors.size();++idx) {
        const auto v=colors[idx];
        const auto a=array(v); require(a.size()==4,"Expected RGBA color");
        Appearance m;
        for (int k=0;k<4;++k) {
            const auto c=number(a[k]); require(c>=0 && c<=1,"Invalid RGBA color"); m.rgba[k]=float(c);
        }
        const auto style=object(styles[idx]);
        const auto shininess=number(style.value("shininess"));
        require(shininess>=0 && shininess<=1,"Invalid display shininess");
        m.legacy=LegacyDisplayMaterial{rgb(style.value("ambient")),rgb(style.value("specular")),
            rgb(style.value("emissive")),float(shininess)};
        const auto finish=style.value("finish").toString();
        require(finish=="matte" || finish=="mirror","Invalid display finish");
        m.finish=finish=="mirror" ? DisplayFinish::Mirror : DisplayFinish::Matte;
        require(m.finish!=DisplayFinish::Mirror || m.rgba[3]==1,"Mirror finish requires opacity");
        appearances.push_back(m);
    }
    for (auto v:array(top.value("instances"))) {
        const auto o=object(v),a=object(o.value("affine"));
        const auto str=o.value("id").toString(); bool ok=false;
        const auto id=str.toULongLong(&ok);
        require(ok && str==QString::number(id),"Invalid occurrence ID");
        const auto url=o.value("url").toString();
        require(!url.isEmpty(),"Missing occurrence URL");
        const auto shape=o.value("shape_type").toString();
        require(!shape.isEmpty(),"Missing occurrence shape type");
        const auto urlBytes=url.toUtf8(), shapeBytes=shape.toUtf8();
        hints.push_back({id,std::string(urlBytes.constData(),std::size_t(urlBytes.size())),
                            std::string(shapeBytes.constData(),std::size_t(shapeBytes.size()))});
        std::vector<std::uint32_t> rows;
        for (auto r:array(o.value("child_rows"))) rows.push_back(index(r));
        require(paths.insert(rows).second,"Duplicate occurrence child path");
        (void)flag(o.value("reverse_normals")); // already reflected by the native display geometry
        instances.push_back({id,index(o.value("mesh")),index(o.value("appearance")),
            {vec(a.value("x")),vec(a.value("y")),vec(a.value("z")),vec(a.value("origin"))},
            flag(o.value("selectable")),flag(o.value("casts_shadows")),flag(o.value("receives_shadows"))});
        urls.append(url);
    }
    require(allowEmpty || !instances.empty(),"Empty snapshot");
    // Validate authored references *before* adding presentation-only ground
    // resources, so invalid authored indices cannot accidentally become valid.
    for (const auto& i:instances)
        require(i.mesh<meshes.size() && i.appearance<appearances.size(),"Invalid authored resource reference");
    const auto count=instances.size();
    if (terrain.fill) {
        std::unordered_set<OccurrenceId> ids;
        for (const auto& i:instances) ids.insert(i.id);
        OccurrenceId id=0;
        while (ids.count(id)) ++id;
        Affine pose; pose.origin=terrain.origin;
        instances.push_back({id,meshes.size(),appearances.size(),pose,false,false,true});
        meshes.push_back(terrain.ground());
        appearances.push_back(terrainAppearance());
        urls.append("World/Terrain (display only)");
    }
    auto withoutCamera=top;
    auto worldWithoutCamera=w;
    worldWithoutCamera.remove("camera");
    withoutCamera.insert("world",worldWithoutCamera);
    const auto contentDigest=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
    const auto sceneDigest=QCryptographicHash::hash(
        QJsonDocument(withoutCamera).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256);
    return {SceneSnapshot(std::move(meshes),std::move(appearances),std::move(instances)),
            std::move(urls),std::move(hints),count,world,std::move(terrain),contentDigest,sceneDigest};
}
QByteArray readSnapshotBytes(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open snapshot");
    const auto bytes=file.readAll();
    if (file.error()!=QFileDevice::NoError) throw std::runtime_error("Cannot read snapshot");
    return bytes;
}
SnapshotFile readSnapshot(const QString& path)
{
    return parseSnapshot(readSnapshotBytes(path));
}
