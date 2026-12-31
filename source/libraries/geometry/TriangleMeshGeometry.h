#pragma once
#include "SurfaceGeometry.h"
#include "MeshTriangle.h"
#include <memory>
#include <vector>

class MeshBvh;

// One immutable triangle set and its original acceleration tree. Shared with
// prepared traces, even if the authored plugin later replaces its geometry.
class TONATIUH_LIBRARIES TriangleMeshGeometry final : public SurfaceGeometry
{
public:
    explicit TriangleMeshGeometry(std::vector<MeshTriangle> triangles);
    ~TriangleMeshGeometry() override;
    TriangleMeshGeometry(const TriangleMeshGeometry&) = delete;
    TriangleMeshGeometry& operator=(const TriangleMeshGeometry&) = delete;
    const std::vector<MeshTriangle>& triangles() const { return m_triangles; }
    Box3D getBox(const ProfileGeometry* profile) const override;
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg,
                   const ProfileGeometry* profile) const override;
private:
    std::vector<MeshTriangle> m_triangles;
    std::vector<MeshTriangle*> m_order;
    std::unique_ptr<MeshBvh> m_bvh;
};
