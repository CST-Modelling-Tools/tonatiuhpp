#include "ShapeParabolic.h"

#include "kernel/profiles/ProfileRT.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/shape/DifferentialGeometry.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/math/3D/Ray.h"
using gcf::pow2;

SO_NODE_SOURCE(ShapeParabolic)


void ShapeParabolic::initClass()
{
    SO_NODE_INIT_CLASS(ShapeParabolic, ShapeRT, "ShapeRT");
}

ShapeParabolic::ShapeParabolic()
{
    SO_NODE_CONSTRUCTOR(ShapeParabolic);

    SO_NODE_ADD_FIELD( fX, (1.) );
    SO_NODE_ADD_FIELD( fY, (1.) );
}

vec3d ShapeParabolic::getPoint(double u, double v) const
{
    return ParabolicSurfaceGeometry(fX.getValue(), fY.getValue()).getPoint(u, v);
}

vec3d ShapeParabolic::getNormal(double u, double v) const
{
    return ParabolicSurfaceGeometry(fX.getValue(), fY.getValue()).getNormal(u, v);
}

double ShapeParabolic::getStepHint(double u, double v) const
{
    return ParabolicSurfaceGeometry(fX.getValue(), fY.getValue()).getStepHint(u, v);
}

void ShapeParabolic::updateShapeGL(TShapeKit* parent)
{
    ProfileRT* profile = (ProfileRT*) parent->profileRT.getValue();
    vec2d s = profile->getBox().size();

    double Rx = 2.*std::abs(fX.getValue());
    double Ax = 2*gcf::pi*Rx/48/2;
    int rows = 1 + ceil(s.x/Ax);

    double Ry = 2.*std::abs(fY.getValue());
    double Ay = 2*gcf::pi*Ry/48/2;
    int columns = 1 + ceil(s.y/Ay);

    makeQuadMesh(parent, QSize(rows, columns));
}

Box3D ShapeParabolic::getBox(ProfileRT* profile) const
{
    const auto preparedProfile = profile ? profile->prepareProfile() : nullptr;
    return ParabolicSurfaceGeometry(fX.getValue(), fY.getValue()).getBox(preparedProfile.get());
}

// x^2*gx + y^2*gy = 4z
// r = r0 + d*t
bool ShapeParabolic::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, ProfileRT* profile) const
{
    const auto preparedProfile = profile ? profile->prepareProfile() : nullptr;
    return ParabolicSurfaceGeometry(fX.getValue(), fY.getValue()).intersect(ray, tHit, dg, preparedProfile.get());
}

std::shared_ptr<const SurfaceGeometry> ShapeParabolic::prepareShape() const
{
    return std::make_shared<ParabolicSurfaceGeometry>(fX.getValue(), fY.getValue());
}
