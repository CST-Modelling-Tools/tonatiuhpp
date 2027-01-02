#include "SceneExtraction.h"
#include "../NativeBatchPlan.h"

#include "kernel/run/InstanceNode.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/scene/MaterialGL.h"
#include "kernel/shape/ShapeRT.h"
#include "kernel/profiles/ProfileRT.h"
#include "kernel/trackers/TrackerKit.h"

#include <Inventor/SoPrimitiveVertex.h>
#include <Inventor/SbMatrix.h>
#include <Inventor/nodes/SoNode.h>
#include <Inventor/actions/SoCallbackAction.h>
#include <Inventor/nodes/SoCoordinate3.h>
#include <Inventor/nodes/SoIndexedFaceSet.h>
#include <Inventor/nodes/SoQuadMesh.h>
#include <Inventor/nodes/SoShape.h>

#include <exception>
#include <cstring>
#include <limits>
#include <map>
#include <unordered_map>

namespace native_extraction {
namespace {
using namespace visualization;

Vec3 vector(const vec3d& v) { return {v.x,v.y,v.z}; }

Affine placement(const Transform& t)
{
    // Use the canonical instance's existing double-precision transform
    // directly; never decompose into Euler angles or change its coordinate frame.
    return {vector(t.transformVector(vec3d(1,0,0))),
            vector(t.transformVector(vec3d(0,1,0))),
            vector(t.transformVector(vec3d(0,0,1))),
            vector(t.transformPoint(vec3d(0,0,0)))};
}

struct Collector {
    Mesh mesh;
    std::map<std::array<float,6>,std::uint32_t> indices;
    std::exception_ptr error;

    void append(const SbVec3f& p,const SbVec3f& n)
    {
        const std::array<float,6> key{p[0],p[1],p[2],n[0],n[1],n[2]};
        if (!finite({p[0],p[1],p[2]}))
            throw std::runtime_error("Non-finite display coordinate");
        if (mesh.positions.size()>=std::numeric_limits<std::uint32_t>::max())
            throw std::runtime_error("Display vertex count exceeds snapshot index range");
        auto [it,inserted]=indices.emplace(key,std::uint32_t(mesh.positions.size()));
        if (inserted) {
            mesh.positions.push_back({p[0],p[1],p[2]});
            mesh.normals.push_back({n[0],n[1],n[2]});
        }
        mesh.triangles.push_back(it->second);
    }
    static void triangle(void* data,SoCallbackAction* action,const SoPrimitiveVertex* a,
                         const SoPrimitiveVertex* b,const SoPrimitiveVertex* c)
    {
        auto& self=*static_cast<Collector*>(data);
        if (self.error) return;
        try {
            // Callback vertices are in the display shape's object coordinates.
            // Apply internal display-kit state only, not the occurrence matrix.
            const auto normalMatrix=action->getModelMatrix().inverse().transpose();
            for (auto v : {a,b,c}) {
                SbVec3f p,n;
                action->getModelMatrix().multVecMatrix(v->getPoint(),p);
                normalMatrix.multDirMatrix(v->getNormal(),n);
                if (!finite({n[0],n[1],n[2]}) || n.normalize()<=0)
                    throw std::runtime_error("Invalid native display normal");
                self.append(p,n);
            }
        } catch (...) {
            // Do not unwind a C-style callback through Coin traversal.
            self.error=std::current_exception();
        }
    }
};

Mesh captureMesh(const TShapeKit& kit)
{
    // The raw cache can refer to a destroyed constructor child after
    // SoNode::copy(true), before the delayed field sensors repair it.
    auto* display=kit.displayShapeKit();
    if (!display) throw std::runtime_error("Missing native display kit");
    auto* shape=display->getPart("shape",false);
    auto* coordinates=dynamic_cast<SoCoordinate3*>(display->getPart("coordinate3",false));
    // Deliberately fail closed on unimplemented or stale/default primitives.
    // These two types cover the established planar, curved and indexed meshes.
    if (!coordinates || !coordinates->point.getNum() ||
        (!dynamic_cast<SoQuadMesh*>(shape) && !dynamic_cast<SoIndexedFaceSet*>(shape)))
        throw std::runtime_error("Unsupported or missing display mesh");
    Collector collector;
    SoCallbackAction action;
    action.addTriangleCallback(SoShape::getClassTypeId(),Collector::triangle,&collector);
    action.apply(display);
    if (collector.error) std::rethrow_exception(collector.error);
    if (collector.mesh.triangles.empty())
        throw std::runtime_error("Display mesh emitted no triangles");
    return std::move(collector.mesh);
}

// TrackerKit can also own an imported OBJ representation. Omitting that
// geometry silently would give an incomplete display, so reject it for now.
const TrackerKit* passiveTracker(const InstanceNode& node)
{
    auto* tracker=dynamic_cast<TrackerKit*>(node.getNode());
    if (!tracker) return nullptr;
    if (node.childCount()!=0 || tracker->shape.getValue().getString()[0]!='\0')
        throw std::runtime_error("Tracker display mesh or descendants are unsupported: "+
                                 node.getURL().toStdString());
    return tracker;
}

struct Resources { std::size_t mesh,appearance; bool reverse; };
struct Builder {
    std::vector<Mesh> meshes;
    std::vector<Appearance> appearances;
    std::vector<Instance> instances;
    std::vector<Occurrence> occurrences;
    std::vector<TrackerControl> trackerControls;
    std::unordered_map<const TShapeKit*,Resources> cache;
    std::unordered_map<std::size_t,std::vector<std::size_t>> meshKeys,appearanceKeys;

    Resources resources(const TShapeKit& kit)
    {
        if (auto it=cache.find(&kit);it!=cache.end()) return it->second;
        auto* material=dynamic_cast<MaterialGL*>(kit.material.getValue());
        if (!material || material->diffuseColor.getNum()!=1 || material->transparency.getNum()!=1 ||
            material->ambientColor.getNum()!=1 || material->specularColor.getNum()!=1 ||
            material->emissiveColor.getNum()!=1 || material->shininess.getNum()!=1)
            throw std::runtime_error("Only single-color MaterialGL appearances are supported");
        const auto color=material->diffuseColor[0];
        const bool reverse=material->reverseNormals.getValue();
        const auto mesh=internDisplayResource(meshes,meshKeys,captureMesh(kit),meshHash,sameMesh);
        const auto rgb=[](const SbColor& c) { return std::array<float,3>{c[0],c[1],c[2]}; };
        // Exact plugin class is a one-way visualization hint only. Do not
        // access reflectivity, slope error or any scientific parameters.
        const auto* optical=kit.materialRT.getValue();
        const bool mirror=material->transparency[0]==0.f && optical &&
            std::strcmp(optical->getTypeId().getName().getString(),"MaterialSpecular")==0;
        const Appearance appearance{{color[0],color[1],color[2],1.f-material->transparency[0]},
            LegacyDisplayMaterial{rgb(material->ambientColor[0]),rgb(material->specularColor[0]),
                                  rgb(material->emissiveColor[0]),material->shininess[0]},
            mirror ? DisplayFinish::Mirror : DisplayFinish::Matte};
        const auto style=internDisplayResource(appearances,appearanceKeys,appearance,appearanceHash,sameAppearance);
        const Resources r{mesh,style,reverse};
        cache.emplace(&kit,r);
        return r;
    }

    void visit(const InstanceNode& node,std::vector<int>& rows)
    {
        auto* authored=node.getNode();
        if (auto* kit=dynamic_cast<TShapeKit*>(authored)) {
            if (node.childCount()!=0 || !kit->shapeRT.getValue())
                throw std::runtime_error("Malformed shape occurrence");
            const auto r=resources(*kit);
            const auto id=OccurrenceId(instances.size());
            // Presentation policy only. These flags are never inferred from
            // ray interaction materials or the scientific aperture.
            instances.push_back({id,r.mesh,r.appearance,placement(node.getTransform()),true,true,true});
            occurrences.push_back({id,node.getURL(),
                QString::fromLatin1(kit->shapeRT.getValue()->getTypeId().getName().getString()),
                rows,r.reverse});
        } else if (dynamic_cast<TSeparatorKit*>(authored)) {
            for (int i=0;i<node.childCount();++i) {
                rows.push_back(i);
                visit(*node.childAt(i),rows);
                rows.pop_back();
            }
        } else if (const auto* tracker=passiveTracker(node)) {
            // No geometry, no instance ID, no transform recomputation.
            trackerControls.push_back({node.getURL(),rows,bool(tracker->enabled.getValue())});
        } else {
            // Reject rather than silently omit arrays or other non-shape
            // descendants whose display semantics differ.
            throw std::runtime_error("Unsupported layout occurrence: "+
                node.getURL().toStdString());
        }
    }
};
}

void validateLayout(const InstanceNode& node)
{
    if (auto* kit=dynamic_cast<TShapeKit*>(node.getNode())) {
        if (!dynamic_cast<ShapeRT*>(kit->shapeRT.getValue()) ||
            !dynamic_cast<ProfileRT*>(kit->profileRT.getValue()) || node.childCount())
            throw std::runtime_error("Invalid canonical shape or profile");
    } else if (dynamic_cast<TSeparatorKit*>(node.getNode())) {
        for (auto* child : node.children()) validateLayout(*child);
    } else if (!passiveTracker(node)) {
        throw std::runtime_error("Unsupported layout occurrence: "+node.getURL().toStdString());
    }
}

Extraction extract(const InstanceNode& layout,bool allowEmpty)
{
    Builder b;
    std::vector<int> rows;
    b.visit(layout,rows);
    if (!allowEmpty && b.instances.empty()) throw std::runtime_error("No displayable shape occurrences");
    return {SceneSnapshot(std::move(b.meshes),std::move(b.appearances),std::move(b.instances)),
            std::move(b.occurrences),std::move(b.trackerControls)};
}
}
