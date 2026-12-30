#include "PreparedScene.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include "libraries/math/3D/Ray.h"
#include "libraries/optics/OpticalMaterial.h"

// A planar surface may have a zero-width coordinate interval; don't use
// Box3D::isValid(), whose contract differs for degenerate intervals.
bool isFinitePreparedBox(const Box3D& box)
{
    for (int axis = 0; axis < 3; ++axis) {
        const double a = box.min()[axis];
        const double b = box.max()[axis];
        if (!std::isfinite(a) || !std::isfinite(b) || a > b)
            return false;
    }
    return true;
}

bool preparedBoxContains(const Box3D& outer, const Box3D& inner)
{
    if (!isFinitePreparedBox(outer) || !isFinitePreparedBox(inner))
        return false;
    for (int axis = 0; axis < 3; ++axis) {
        if (outer.min()[axis] > inner.min()[axis] ||
            outer.max()[axis] < inner.max()[axis])
            return false;
    }
    return true;
}

namespace
{
constexpr std::size_t kLeafCapacity = 4;
double candidateLimit(double distance)
{
    // Give equal-distance occurrences a chance to participate in the
    // original-order tie break, without introducing a geometric tolerance.
    return std::nextafter(distance, std::numeric_limits<double>::infinity());
}
}


bool intersectSurfaceGeometry(const Box3D& box, const Transform& transform,
    const Ray& rayIn, PreparedIntersection& best, const SurfaceGeometry& shape,
    const ProfileGeometry* profile)
{
    Ray boundedRay = rayIn;
    boundedRay.tMax = best.distance;
    if (!box.intersect(boundedRay))
        return false;

    Ray rayLocal = transform.transformInverse(boundedRay);
    double distance = 0.;
    DifferentialGeometry geometry;
    if (!shape.intersect(rayLocal, &distance, &geometry, profile))
        return false;
    if (!std::isfinite(distance) || distance < rayIn.tMin)
        throw std::domain_error("Scientific integrity failure: invalid surface-intersection distance.");
    if (distance >= best.distance)
        return false;

    geometry.point = transform.transformPoint(geometry.point);
    geometry.dpdu = transform.transformVector(geometry.dpdu);
    geometry.dpdv = transform.transformVector(geometry.dpdv);
    geometry.normal = transform.transformNormal(geometry.normal);

    best.geometry = geometry;
    best.distance = distance;
    return true;
}

bool PreparedScene::CentroidLess::operator()(const Leaf& a, const Leaf& b) const
{
    const double left = a.center[axis];
    const double right = b.center[axis];
    return left < right || (left == right && a.originalOrder < b.originalOrder);
}

PreparedScene::PreparedScene(const Box3D& layoutBox, std::vector<PreparedSurface> surfaces):
    m_layoutBox(layoutBox)
{
    std::unordered_set<OccurrenceId> ids;
    ids.reserve(surfaces.size());
    m_leaves.reserve(surfaces.size());
    for (PreparedSurface& surface : surfaces) {
        if (!preparedBoxContains(layoutBox, surface.box))
            throw std::domain_error("Scene BVH requires finite, conservative world-space bounds.");
        if (surface.id <= SunOccurrence || surface.id == InvalidOccurrence
            || !ids.insert(surface.id).second)
            throw std::invalid_argument("Prepared scene requires unique surface occurrence IDs.");
        if (surface.material && surface.shape) {
            // Transform copies normally share mutable matrix storage. Freeze
            // both matrices verbatim; do not invert again or change rounding.
            const auto direct = surface.transform.getMatrix();
            const auto inverse = surface.transform.inversed().getMatrix();
            if (!direct || !inverse)
                throw std::domain_error("Prepared surface requires a resolved transform.");
            surface.transform = Transform(std::make_shared<Matrix4x4>(*direct),
                                          std::make_shared<Matrix4x4>(*inverse));
        }
        const vec3d center = surface.box.center();
        m_leaves.push_back(Leaf{std::move(surface), center, m_leaves.size() + 1});
    }
    if (m_leaves.empty())
        return;
    m_nodes.reserve(2 * m_leaves.size());
    buildNode(0, m_leaves.size());
}

PreparedScene::~PreparedScene() = default;

int PreparedScene::buildNode(std::size_t begin, std::size_t end)
{
    Node node;
    node.begin = begin;
    node.end = end;
    for (std::size_t i = begin; i < end; ++i)
        node.box.expand(m_leaves[i].surface.box);

    const int index = static_cast<int>(m_nodes.size());
    m_nodes.push_back(node);
    if (end - begin <= kLeafCapacity)
        return index;

    Box3D centers;
    for (std::size_t i = begin; i < end; ++i)
        centers.expand(m_leaves[i].center);
    const vec3d extent = centers.size();
    int axis = 0;
    if (extent.y > extent.x)
        axis = 1;
    if (extent.z > extent[axis])
        axis = 2;

    const std::size_t middle = begin + (end - begin) / 2;
    std::nth_element(m_leaves.begin() + begin,
                     m_leaves.begin() + middle,
                     m_leaves.begin() + end, CentroidLess{axis});
    const int left = buildNode(begin, middle);
    const int right = buildNode(middle, end);
    m_nodes[index].left = left;
    m_nodes[index].right = right;
    return index;
}

bool PreparedScene::findNearestHit(const Ray& ray, PreparedIntersection& best) const
{
    if (!isActive())
        return false;

    // Retain the authored layout's entry culling and its initial hit bound.
    Ray boundedRay = ray;
    boundedRay.tMax = best.distance;
    if (!m_layoutBox.intersect(boundedRay))
        return false;

    // Zero means an existing caller-supplied hit takes priority at a tie.
    // Indexed leaf orders are one-based and follow authored traversal order.
    std::size_t bestOrder = 0;
    return traverse(0, ray, best, bestOrder);
}

bool PreparedScene::traverse(int nodeIndex, const Ray& ray,
                        PreparedIntersection& best,
                        std::size_t& bestOrder) const
{
    const Node& node = m_nodes[nodeIndex];
    Ray boundedRay = ray;
    boundedRay.tMax = candidateLimit(best.distance);
    if (!node.box.intersect(boundedRay))
        return false;

    if (node.isLeaf()) {
        bool found = false;
        for (std::size_t i = node.begin; i < node.end; ++i) {
            const Leaf& leaf = m_leaves[i];
            PreparedIntersection candidate;
            candidate.distance = candidateLimit(best.distance);
            const PreparedSurface& surface = leaf.surface;
            if (!surface.material || !surface.shape ||
                !intersectSurfaceGeometry(surface.box, surface.transform, ray, candidate,
                                          *surface.shape, surface.profile.get()))
                continue;
            candidate.occurrence = surface.id;
            candidate.preparedMaterial = surface.material.get();
            if (candidate.distance < best.distance ||
                (candidate.distance == best.distance && bestOrder != 0 &&
                 leaf.originalOrder < bestOrder)) {
                best = candidate;
                bestOrder = leaf.originalOrder;
                found = true;
            }
        }
        return found;
    }

    double leftNear = 0.;
    double rightNear = 0.;
    const bool intersectsLeft = m_nodes[node.left].box.intersect(boundedRay, &leftNear);
    const bool intersectsRight = m_nodes[node.right].box.intersect(boundedRay, &rightNear);
    if (!intersectsLeft && !intersectsRight)
        return false;

    int first = node.left;
    int second = node.right;
    if (!intersectsLeft || (intersectsRight && rightNear < leftNear))
        std::swap(first, second);

    bool found = false;
    if ((first == node.left ? intersectsLeft : intersectsRight))
        found = traverse(first, ray, best, bestOrder);
    if ((second == node.left ? intersectsLeft : intersectsRight))
        found = traverse(second, ray, best, bestOrder) || found;
    return found;
}
