#include "ShapeSphere.h"

#include "kernel/profiles/ProfileBox.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/shape/DifferentialGeometry.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/math/3D/Ray.h"

SO_NODE_SOURCE(ShapeSphere)


void ShapeSphere::initClass()
{
    SO_NODE_INIT_CLASS(ShapeSphere, ShapeRT, "ShapeRT");
}

ShapeSphere::ShapeSphere()
{
	SO_NODE_CONSTRUCTOR(ShapeSphere);
    isBuiltIn = TRUE;
}

ProfileRT* ShapeSphere::getDefaultProfile() const
{
    ProfileBox* pr = new ProfileBox;
    pr->uSize.set("360d");
    pr->vSize.set("180d");
    return pr;
}

vec3d ShapeSphere::getPoint(double u, double v) const
{
    return SphereSurfaceGeometry().getPoint(u, v);
}

vec3d ShapeSphere::getNormal(double u, double v) const
{
    return SphereSurfaceGeometry().getNormal(u, v);
}

vec2d ShapeSphere::getUV(const vec3d& p) const
{
    return SphereSurfaceGeometry().getUV(p);
}


Box3D ShapeSphere::getBox(ProfileRT* profile) const
{
    const auto preparedProfile = profile ? profile->prepareProfile() : nullptr;
    return SphereSurfaceGeometry().getBox(preparedProfile.get());
}

// https://en.wikipedia.org/wiki/Second_fundamental_form
double ShapeSphere::getStepHint(double u, double v) const
{
    return SphereSurfaceGeometry().getStepHint(u, v);
}

void ShapeSphere::updateShapeGL(TShapeKit* parent)
{
    ProfileRT* profile = (ProfileRT*) parent->profileRT.getValue();
    vec2d v = profile->getBox().size()/(2*gcf::pi);

    int rows = 1 + ceil(48*v.x);
    int columns = 1 + ceil(48*v.y);
    makeQuadMesh(parent, QSize(rows, columns));
}

bool ShapeSphere::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, ProfileRT* profile) const
{
    const auto preparedProfile = profile ? profile->prepareProfile() : nullptr;
    return SphereSurfaceGeometry().intersect(ray, tHit, dg, preparedProfile.get());
}

std::shared_ptr<const SurfaceGeometry> ShapeSphere::prepareShape() const
{
    return std::make_shared<SphereSurfaceGeometry>();
}
