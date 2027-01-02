#include "TriangleMeshGeometry.h"
#include "MeshBvh.h"
#include "libraries/math/3D/Ray.h"
#include <utility>

TriangleMeshGeometry::TriangleMeshGeometry(std::vector<MeshTriangle> triangles):
    m_triangles(std::move(triangles))
{
    m_order.reserve(m_triangles.size());
    for (auto& triangle : m_triangles)
        m_order.push_back(&triangle);
    m_bvh = std::make_unique<MeshBvh>(&m_order, 1);
}

TriangleMeshGeometry::~TriangleMeshGeometry() = default;

Box3D TriangleMeshGeometry::getBox(const ProfileGeometry* profile) const
{
    Q_UNUSED(profile)
    if (m_bvh) return m_bvh->box();
    return Box3D();
}

bool TriangleMeshGeometry::intersect(const Ray& ray, double* tHit,
    DifferentialGeometry* dg, const ProfileGeometry* profile) const
{
    Q_UNUSED(profile)
    if (!m_bvh) return false;
    double tHitT = ray.tMax;
    DifferentialGeometry dgT;
    if (!m_bvh->intersect(ray, &tHitT, &dgT)) return false;

    if (tHit == 0 && dg == 0) return true;
    if (tHit == 0 || dg == 0) gcf::SevereError( "ShapeMesh::intersect");

    *tHit = tHitT;
    *dg = dgT;

    return true;
}
