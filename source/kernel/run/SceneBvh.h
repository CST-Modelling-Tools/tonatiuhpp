#pragma once

#include <cstddef>
#include <vector>
#include <memory>
#include <unordered_map>

#include "kernel/TonatiuhKernel.h"
#include "kernel/run/InstanceNode.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/geometry/SurfaceGeometry.h"

class Ray;
class ShapeRT;
class ProfileRT;

// Immutable, per-prepared-trace spatial index. Leaves borrow the canonical
// InstanceNode occurrences; neither their identity nor their ownership changes.
class TONATIUH_KERNEL SceneBvh
{
public:
    explicit SceneBvh(const InstanceNode* layoutRoot);
    ~SceneBvh();
    SceneBvh(const SceneBvh&) = delete;
    SceneBvh& operator=(const SceneBvh&) = delete;

    // A BVH is constructed even for a single shape; empty scenes have no hits.
    bool isActive() const { return !m_nodes.empty(); }
    std::size_t shapeCount() const { return m_leaves.size(); }
    bool findNearestHit(const Ray& ray, InstanceNode::Intersection& hit) const;

private:
    struct Leaf
    {
        const InstanceNode* instance = nullptr;
        vec3d center;
        std::size_t originalOrder = 0;
        MaterialRT* authoredMaterial = nullptr;
        const OpticalMaterial* material = nullptr;
        const SurfaceGeometry* shape = nullptr;
        const ProfileGeometry* profile = nullptr;
    };

    struct Node
    {
        Box3D box;
        std::size_t begin = 0;
        std::size_t end = 0;
        int left = -1;
        int right = -1;
        bool isLeaf() const { return left < 0; }
    };

    struct CentroidLess
    {
        int axis = 0;
        bool operator()(const Leaf& a, const Leaf& b) const;
    };

    bool collect(const InstanceNode* instance);
    int buildNode(std::size_t begin, std::size_t end);
    bool traverse(int nodeIndex, const Ray& ray,
                  InstanceNode::Intersection& best,
                  std::size_t& bestOrder) const;

    const InstanceNode* m_layoutRoot = nullptr;
    std::unordered_map<const MaterialRT*, std::unique_ptr<const OpticalMaterial>> m_materials;
    std::unordered_map<const ShapeRT*, std::shared_ptr<const SurfaceGeometry>> m_shapes;
    std::unordered_map<const ProfileRT*, std::unique_ptr<const ProfileGeometry>> m_profiles;
    std::vector<Leaf> m_leaves;
    std::vector<Node> m_nodes;
};
