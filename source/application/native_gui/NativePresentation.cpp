#include "NativePresentation.h"
#include "native/SnapshotSerialization.h"
#include "NativeBatchPlan.h"
#include "libraries/geometry/SurfaceGeometry.h"
#include "libraries/geometry/TriangleMeshGeometry.h"
#include "libraries/DistMesh/PolygonMesh.h"
#include <QHash>
#include <numbers>
#include <typeinfo>

namespace {
using namespace visualization;
Vec3 vec(const vec3d& p) { return {p.x,p.y,p.z}; }
std::array<float,3> rgb(const vec3d& p) { return {float(p.x),float(p.y),float(p.z)}; }
void triangle(Mesh& m,uint32_t a,uint32_t b,uint32_t c)
{
    const auto n=cross(m.positions[b]-m.positions[a],m.positions[c]-m.positions[a]);
    if (dot(n,n)==0) return;
    if (dot(n,m.normals[a]+m.normals[b]+m.normals[c])<0) std::swap(b,c);
    m.triangles.insert(m.triangles.end(),{a,b,c});
}
void vertex(Mesh& m,const SurfaceGeometry& s,double u,double v,bool reverse)
{
    m.positions.push_back(vec(s.getPoint(u,v)));
    m.normals.push_back(normalized(vec(s.getNormal(u,v)))*(reverse?-1.:1.));
}
void quadGrid(Mesh& m,const SurfaceGeometry& s,const Box2D& box,int nu,int nv,bool reverse)
{
    for (int j=0;j<=nv;++j)
        for (int i=0;i<=nu;++i) {
            const auto p=box.fromNormalized({double(i)/nu,double(j)/nv});
            vertex(m,s,p.x,p.y,reverse);
        }
    for (int j=0;j<nv;++j)
        for (int i=0;i<nu;++i) {
            const uint32_t a=j*(nu+1)+i,b=a+1,c=a+nu+1,d=c+1;
            triangle(m,a,b,d); triangle(m,a,d,c);
        }
}
using PolygonCache = QHash<QByteArray,std::shared_ptr<const PolygonMesh>>;
void polygonMesh(Mesh& m,const SurfaceGeometry& s,const QPolygonF& polygon,bool reverse,
    PolygonCache& cache,const QByteArray& key)
{
    if (!cache.contains(key)) {
        const auto box=polygon.boundingRect();
        const double step=std::max(box.width(),box.height())/12.;
        if (!(step>0) || polygon.size()<3 || polygon.size()>256)
            throw std::runtime_error("Invalid polygon presentation extent.");
        for (qsizetype i=0;i<polygon.size();++i) {
            const auto d=polygon.at(i)-polygon.at((i+1)%polygon.size());
            if (std::hypot(d.x(),d.y())<step/20.)
                throw std::runtime_error("Polygon edge resolution exceeds presentation budget.");
        }
        auto tessellation=std::make_shared<PolygonMesh>(polygon);
        if (!tessellation->makeMesh(step)) throw std::runtime_error("Polygon presentation tessellation failed.");
        cache.insert(key,std::move(tessellation));
    }
    const auto tessellation=cache.value(key);
    for (const auto& p:tessellation->getPoints()) vertex(m,s,p.x,p.y,reverse);
    for (const auto& t:tessellation->getTriangles()) triangle(m,t.a,t.b,t.c);
}
Mesh mesh(const ScientificLayout::Node& n,bool reverse,PolygonCache& cache,const QByteArray& profileKey)
{
    const auto& s=*n.shape;
    const auto& p=*n.profile;
    Mesh m;
    if (const auto* triangles=dynamic_cast<const TriangleMeshGeometry*>(&s)) {
        for (const auto& t:triangles->triangles()) {
            const uint32_t base=uint32_t(m.positions.size());
            m.positions.insert(m.positions.end(),{vec(t.pA()),vec(t.pB()),vec(t.pC())});
            for (const auto& normal:{t.nA(),t.nB(),t.nC()})
                m.normals.push_back(normalized(vec(normal))*(reverse?-1.:1.));
            triangle(m,base,base+1,base+2);
        }
        return m;
    }
    const bool rectangular=dynamic_cast<const RectangularProfileGeometry*>(&p) || dynamic_cast<const BoxProfileGeometry*>(&p);
    if (dynamic_cast<const CubeSurfaceGeometry*>(&s)) {
        const auto bounds=s.getBox(&p);
        const auto center=vec(bounds.center()), size=vec(bounds.size())*.5;
        const Vec3 axes[]={{1,0,0},{0,1,0},{0,0,1}};
        const double half[]={size.x,size.y,size.z};
        for (int k=0;k<3;++k)
            for (double sign:{-1.,1.}) {
                const auto normal=axes[k]*sign;
                const auto origin=center+normal*half[k];
                const auto u=axes[(k+1)%3]*half[(k+1)%3], v=axes[(k+2)%3]*half[(k+2)%3];
                const uint32_t a=uint32_t(m.positions.size());
                m.positions.insert(m.positions.end(),{origin-u-v,origin+u-v,origin+u+v,origin-u+v});
                for (int i=0;i<4;++i) m.normals.push_back(normal*(reverse?-1.:1.));
                triangle(m,a,a+1,a+2); triangle(m,a,a+2,a+3);
            }
        return m;
    }
    const auto* cylinder=dynamic_cast<const CylinderSurfaceGeometry*>(&s);
    const bool angular=cylinder || dynamic_cast<const ConeSurfaceGeometry*>(&s) || dynamic_cast<const SphereSurfaceGeometry*>(&s);
    const bool planar=typeid(s)==typeid(SurfaceGeometry) || dynamic_cast<const MapNSurfaceGeometry*>(&s);
    const bool supported=planar || angular || dynamic_cast<const ParabolicSurfaceGeometry*>(&s) ||
        dynamic_cast<const EllipticSurfaceGeometry*>(&s) || dynamic_cast<const HyperbolicSurfaceGeometry*>(&s);
    if (!supported) throw std::runtime_error("Surface presentation not implemented; use the compatibility GUI.");
    if (cylinder && cylinder->capMask() && !rectangular)
        throw std::runtime_error("Nonrectangular capped cylinder presentation is unsupported.");
    if (rectangular) {
        const auto box=p.getBox();
        quadGrid(m,s,box,planar?1:angular?48:12,planar||cylinder?1:12,reverse);
        if (cylinder && cylinder->capMask()) {
            for (int side=0;side<2;++side) {
                if (!(cylinder->capMask() & (1<<side))) continue;
                const auto z=side?box.max().y:box.min().y;
                const uint32_t a=uint32_t(m.positions.size());
                const Vec3 normal{0,0,(side?1.:-1.)*(reverse?-1.:1.)};
                m.positions.push_back({0,0,z}); m.normals.push_back(normal);
                for (int i=0;i<=48;++i) {
                    const double u=box.min().x+box.size().x*i/48.;
                    m.positions.push_back(vec(s.getPoint(u,z))); m.normals.push_back(normal);
                }
                for (uint32_t i=0;i<48;++i) triangle(m,a,a+i+1,a+i+2);
            }
        }
    } else if (const auto* poly=dynamic_cast<const PolygonProfileGeometry*>(&p)) {
        polygonMesh(m,s,poly->polygon(),reverse,cache,profileKey);
    } else if (const auto* reg=dynamic_cast<const RegularProfileGeometry*>(&p)) {
        if (reg->sides()>256) throw std::runtime_error("Polygon presentation exceeds supported resolution.");
        QPolygonF polygon;
        for (int i=0;i<reg->sides();++i) {
            const double a=std::numbers::pi/2+2*std::numbers::pi*i/reg->sides();
            polygon.append(QPointF(reg->radius()*std::cos(a),reg->radius()*std::sin(a)));
        }
        polygonMesh(m,s,polygon,reverse,cache,profileKey);
    } else if (const auto* tri=dynamic_cast<const TriangleProfileGeometry*>(&p)) {
        QPolygonF polygon;
        for (const auto& v:{tri->vertexA(),tri->vertexB(),tri->vertexC()}) polygon.append(QPointF(v.x,v.y));
        polygonMesh(m,s,polygon,reverse,cache,profileKey);
    } else if (const auto* circle=dynamic_cast<const CircularProfileGeometry*>(&p)) {
        const int angularSteps=64, radialSteps=planar?1:12;
        for (int r=0;r<=radialSteps;++r)
            for (int a=0;a<=angularSteps;++a) {
                const double radius=circle->innerRadius()+(circle->outerRadius()-circle->innerRadius())*r/radialSteps;
                const double angle=circle->startAngle()+(circle->endAngle()-circle->startAngle())*a/angularSteps;
                vertex(m,s,radius*std::cos(angle),radius*std::sin(angle),reverse);
            }
        for (int r=0;r<radialSteps;++r)
            for (int a=0;a<angularSteps;++a) {
                const uint32_t i=r*(angularSteps+1)+a,j=i+angularSteps+1;
                triangle(m,i,i+1,j+1); triangle(m,i,j+1,j);
            }
    } else throw std::runtime_error("This profile is not yet supported by the native viewport.");
    return m;
}
struct Builder {
    const ScientificLayout& layout;
    const NativePresentationInfo& metadata;
    std::vector<Mesh> meshes;
    std::vector<Appearance> appearances;
    std::vector<Instance> instances;
    std::vector<native_extraction::Occurrence> occurrences;
    std::vector<native_extraction::TrackerControl> trackers;
    QHash<QByteArray,std::size_t> meshCache;
    PolygonCache polygonCache;
    std::unordered_map<std::size_t,std::vector<std::size_t>> appearanceKeys,meshKeys;
    void visit(std::size_t i,std::vector<int>& rows) {
        const auto& n=layout.node(i);
        const auto& m=metadata.occurrences.at(i);
        if (n.kind==ScientificLayout::Kind::Surface) {
            if (!meshCache.contains(m.meshKey))
                meshCache.insert(m.meshKey,internDisplayResource(meshes,meshKeys,mesh(n,m.reverseNormals && m.shapeType!="ShapeFunctionXYZ" && m.shapeType!="ShapeFunctionZ",polygonCache,m.profileKey),meshHash,sameMesh));
            const Appearance a{{float(m.diffuse.x),float(m.diffuse.y),float(m.diffuse.z),float(1-m.transparency)},
                LegacyDisplayMaterial{rgb(m.ambient),rgb(m.specular),rgb(m.emissive),float(m.shininess)},
                m.mirror?DisplayFinish::Mirror:DisplayFinish::Matte};
            const auto appearance=internDisplayResource(appearances,appearanceKeys,a,appearanceHash,sameAppearance);
            const auto& t=n.worldTransform;
            instances.push_back({i,meshCache.value(m.meshKey),appearance,
                {vec(t.transformVector({1,0,0})),vec(t.transformVector({0,1,0})),vec(t.transformVector({0,0,1})),vec(t.transformPoint({0,0,0}))},true,true,true});
            occurrences.push_back({i,n.path,m.shapeType,rows,m.reverseNormals});
        } else if (n.kind==ScientificLayout::Kind::Other) trackers.push_back({n.path,rows,m.trackerEnabled});
        for (std::size_t j=0;j<n.children.size();++j) {
            rows.push_back(int(j)); visit(n.children[j],rows); rows.pop_back();
        }
    }
};
}
NativePresentation makeNativePresentation(const NativeProjectEditor& editor)
{
    using namespace visualization;
    QString error;
    NativePresentationInfo metadata;
    if (!ScientificProjectReader::presentation(editor.project(),metadata,&error)) throw std::runtime_error(error.toStdString());
    // Resolve enabled trackers once for this authored scene revision. Both
    // Filament and GUI scientific runs consume this same document.
    const auto* authored=editor.scientific();
    const bool resolveTrackers=authored && !authored->trackerInputs().has_value();
    auto document=editor.snapshot(resolveTrackers,&error);
    if (!document) throw std::runtime_error(error.toStdString());
    document->layout().resolvePlacements(Transform::Identity);
    if (metadata.occurrences.size()!=document->layout().size()) throw std::runtime_error("Native presentation occurrence mismatch.");
    Builder b{document->layout(),metadata};
    std::vector<int> rows;
    b.visit(0,rows);
    WorldPresentation world;
    world.azimuth=metadata.azimuth; world.elevation=metadata.elevation; world.dni=document->world().irradiance;
    world.rayDirection=vec(document->world().worldToSun.inversed().transformVector({0,0,1}));
    world.terrain={metadata.fill,metadata.grid,vec(metadata.min),vec(metadata.max),vec(metadata.steps),metadata.divisions};
    if (metadata.hasCamera) world.camera=SavedCamera{vec(metadata.position),metadata.cameraAzimuth,metadata.cameraElevation,
        metadata.perspective,metadata.angle,metadata.orthographicHeight};
    native_extraction::Extraction extraction{SceneSnapshot(std::move(b.meshes),std::move(b.appearances),std::move(b.instances)),std::move(b.occurrences),std::move(b.trackers)};
    auto bytes=native_extraction::serialization::report(extraction,world,"Native scientific surface tessellation, not optical intersections",
        "native_updated_transforms").toJson(QJsonDocument::Compact);
    auto snapshot=parseSnapshot(bytes,true);
    return {std::move(bytes),std::move(metadata),std::move(snapshot),std::move(document)};
}
