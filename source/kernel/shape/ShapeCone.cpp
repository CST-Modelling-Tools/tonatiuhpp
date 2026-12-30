#include "ShapeCone.h"

#include "kernel/profiles/ProfileBox.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/shape/DifferentialGeometry.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/math/3D/Ray.h"
using gcf::pow2;

SO_NODE_SOURCE(ShapeCone)


void ShapeCone::initClass()
{
    SO_NODE_INIT_CLASS(ShapeCone, ShapeRT, "ShapeRT");
}

ShapeCone::ShapeCone()
{
    SO_NODE_CONSTRUCTOR(ShapeCone);

    SO_NODE_ADD_FIELD( dr, (-1.) );
}

vec3d ShapeCone::getPoint(double u, double v) const
{
    return ConeSurfaceGeometry(dr.getValue()).getPoint(u, v);
}

// |rxy|^2 = |1 + dr*z|^2
// [x, y, -(1 + dr*z)dr]
vec3d ShapeCone::getNormal(double u, double v) const
{
    return ConeSurfaceGeometry(dr.getValue()).getNormal(u, v);
}

ProfileRT* ShapeCone::getDefaultProfile() const
{
    ProfileBox* pr = new ProfileBox;
    pr->uSize.set("360d");
    return pr;
}

vec2d ShapeCone::getUV(const vec3d& p) const
{
    return ConeSurfaceGeometry(dr.getValue()).getUV(p);
}

Box3D ShapeCone::getBox(ProfileRT* aperture) const
{
    const auto preparedProfile = aperture ? aperture->prepareProfile() : nullptr;
    return ConeSurfaceGeometry(dr.getValue()).getBox(preparedProfile.get());
}

bool ShapeCone::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, ProfileRT* aperture) const
{
    const auto preparedProfile = aperture ? aperture->prepareProfile() : nullptr;
    return ConeSurfaceGeometry(dr.getValue()).intersect(ray, tHit, dg, preparedProfile.get());
}

void ShapeCone::updateShapeGL(TShapeKit* parent)
{
    ProfileRT* profile = (ProfileRT*) parent->profileRT.getValue();
    Box2D box = profile->getBox();
    vec2d v = box.size();

    double s = v.x/(2*gcf::pi);
    if (s > 1.) s = 1.;
    int rows = 1 + ceil(48*s);

    makeQuadMesh(parent, QSize(rows, 2));
}

std::shared_ptr<const SurfaceGeometry> ShapeCone::prepareShape() const
{
    return std::make_shared<ConeSurfaceGeometry>(dr.getValue());
}
