#include "ShapeElliptic.h"

#include "kernel/profiles/ProfileRT.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/shape/DifferentialGeometry.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/math/3D/Ray.h"
using gcf::pow2;

SO_NODE_SOURCE(ShapeElliptic)


void ShapeElliptic::initClass()
{
    SO_NODE_INIT_CLASS(ShapeElliptic, ShapeRT, "ShapeRT");
}

ShapeElliptic::ShapeElliptic()
{
    SO_NODE_CONSTRUCTOR(ShapeElliptic);

    SO_NODE_ADD_FIELD( aX, (1.) );
    SO_NODE_ADD_FIELD( aY, (1.) );
    SO_NODE_ADD_FIELD( aZ, (1.) );
}

vec3d ShapeElliptic::getPoint(double u, double v) const
{
    return EllipticSurfaceGeometry(aX.getValue(), aY.getValue(), aZ.getValue()).getPoint(u, v);
}

vec3d ShapeElliptic::getNormal(double u, double v) const
{
    return EllipticSurfaceGeometry(aX.getValue(), aY.getValue(), aZ.getValue()).getNormal(u, v);
}

Box3D ShapeElliptic::getBox(ProfileRT* profile) const
{
    const auto preparedProfile = profile ? profile->prepareProfile() : nullptr;
    return EllipticSurfaceGeometry(aX.getValue(), aY.getValue(), aZ.getValue()).getBox(preparedProfile.get());
}

bool ShapeElliptic::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, ProfileRT* profile) const
{
    const auto preparedProfile = profile ? profile->prepareProfile() : nullptr;
    return EllipticSurfaceGeometry(aX.getValue(), aY.getValue(), aZ.getValue()).intersect(ray, tHit, dg, preparedProfile.get());
}

void ShapeElliptic::updateShapeGL(TShapeKit* parent)
{
    ProfileRT* profile = (ProfileRT*) parent->profileRT.getValue();

    Box2D box = profile->getBox();
    vec2d q = profile->getAbsMin(box);
    vec2d s = box.size();

    double cx = aX.getValue()*aX.getValue()/std::abs(aZ.getValue());
    double cy = aY.getValue()*aY.getValue()/std::abs(aZ.getValue());
    double sx = 0.1*cx*(1. + pow2(q.x/cx));
    double sy = 0.1*cy*(1. + pow2(q.y/cy));
    int rows = 1 + ceil(s.x/sx);
    int columns = 1 + ceil(s.y/sy);

    makeQuadMesh(parent, QSize(rows, columns));
}

std::shared_ptr<const SurfaceGeometry> ShapeElliptic::prepareShape() const
{
    return std::make_shared<EllipticSurfaceGeometry>(aX.getValue(), aY.getValue(), aZ.getValue());
}
