#pragma once

#include <cstddef>
#include <limits>
#include <memory>
#include <vector>

#include "libraries/TonatiuhLibraries.h"
#include "libraries/geometry/SurfaceGeometry.h"
#include "libraries/math/3D/Transform.h"

class OpticalMaterial;
class Ray;

// IDs are local to a prepared trace, not names, authored pointers or GPU IDs.
// Zero denotes no surface (escape/air); one is the solar launch occurrence.
using OccurrenceId = std::size_t;
inline constexpr OccurrenceId NoOccurrence = 0;
inline constexpr OccurrenceId SunOccurrence = 1;
inline constexpr OccurrenceId InvalidOccurrence = std::numeric_limits<OccurrenceId>::max();

// Immutable shared scientific resources, distinct placement and occurrence.
// An empty material identifies a non-intersecting leaf (e.g. transparent).
struct PreparedSurface
{
    OccurrenceId id = NoOccurrence;
    Box3D box;
    Transform transform;
    std::shared_ptr<const OpticalMaterial> material;
    std::shared_ptr<const SurfaceGeometry> shape;
    std::shared_ptr<const ProfileGeometry> profile;
};

struct PreparedIntersection
{
    OccurrenceId occurrence = NoOccurrence;
    const OpticalMaterial* preparedMaterial = nullptr;
    DifferentialGeometry geometry;
    double distance = std::numeric_limits<double>::infinity();
};

// Shared primitive arithmetic used by the numerical BVH and legacy single
// surface queries. No scene extraction or material decision is made here.
TONATIUH_LIBRARIES bool intersectSurfaceGeometry(
    const Box3D& box, const Transform& transform, const Ray& rayIn,
    PreparedIntersection& best, const SurfaceGeometry& shape,
    const ProfileGeometry* profile);
TONATIUH_LIBRARIES bool preparedBoxContains(const Box3D& outer, const Box3D& inner);
TONATIUH_LIBRARIES bool isFinitePreparedBox(const Box3D& box);

class TONATIUH_LIBRARIES PreparedScene
{
public:
    // The input order is the original nearest-hit tie-break order. IDs
    // must be unique, even when resources and transforms are identical.
    PreparedScene(const Box3D& layoutBox, std::vector<PreparedSurface> surfaces);
    ~PreparedScene();
    PreparedScene(const PreparedScene&) = delete;
    PreparedScene& operator=(const PreparedScene&) = delete;
    bool isActive() const { return !m_nodes.empty(); }
    std::size_t shapeCount() const { return m_leaves.size(); }
    bool findNearestHit(const Ray& ray, PreparedIntersection& hit) const;

private:
    struct Leaf
    {
        PreparedSurface surface;
        vec3d center;
        std::size_t originalOrder = 0;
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
    int buildNode(std::size_t begin, std::size_t end);
    bool traverse(int nodeIndex, const Ray& ray, PreparedIntersection& best,
                  std::size_t& bestOrder) const;

    Box3D m_layoutBox;
    std::vector<Leaf> m_leaves;
    std::vector<Node> m_nodes;
};
