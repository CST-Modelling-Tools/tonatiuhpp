#include "ShapeCylinder.h"

#include <Inventor/nodes/SoCoordinate3.h>
#include <Inventor/nodes/SoNormal.h>
#include <Inventor/nodes/SoQuadMesh.h>
#include <Inventor/nodes/SoIndexedFaceSet.h>

#include "kernel/profiles/ProfileBox.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/shape/DifferentialGeometry.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/math/3D/Ray.h"

SO_NODE_SOURCE(ShapeCylinder)


void ShapeCylinder::initClass()
{
    SO_NODE_INIT_CLASS(ShapeCylinder, ShapeRT, "ShapeRT");
}

ShapeCylinder::ShapeCylinder()
{
    SO_NODE_CONSTRUCTOR(ShapeCylinder);
    isBuiltIn = TRUE;

    SO_NODE_DEFINE_ENUM_VALUE(Caps, none);
    SO_NODE_DEFINE_ENUM_VALUE(Caps, bottom);
    SO_NODE_DEFINE_ENUM_VALUE(Caps, top);
    SO_NODE_DEFINE_ENUM_VALUE(Caps, both);

    SO_NODE_SET_SF_ENUM_TYPE(caps, Caps);
    SO_NODE_ADD_FIELD(caps, (none) );
}

ProfileRT* ShapeCylinder::getDefaultProfile() const
{
    ProfileBox* pr = new ProfileBox;
    pr->uSize.set("360d");
    return pr;
}

vec3d ShapeCylinder::getPoint(double u, double v) const
{
    return CylinderSurfaceGeometry(caps.getValue()).getPoint(u, v);
}

vec3d ShapeCylinder::getNormal(double u, double v) const
{
    return CylinderSurfaceGeometry(caps.getValue()).getNormal(u, v);
}

vec3d ShapeCylinder::getDerivativeU(double u, double v) const
{
    return CylinderSurfaceGeometry(caps.getValue()).getDerivativeU(u, v);
}

vec3d ShapeCylinder::getDerivativeV(double u, double v) const
{
    return CylinderSurfaceGeometry(caps.getValue()).getDerivativeV(u, v);
}

vec2d ShapeCylinder::getUV(const vec3d& p) const
{
    return CylinderSurfaceGeometry(caps.getValue()).getUV(p);
}

Box3D ShapeCylinder::getBox(ProfileRT* profile) const
{
    const auto preparedProfile = profile ? profile->prepareProfile() : nullptr;
    return CylinderSurfaceGeometry(caps.getValue()).getBox(preparedProfile.get());
}

double ShapeCylinder::getStepHint(double u, double v) const
{
    return CylinderSurfaceGeometry(caps.getValue()).getStepHint(u, v);
}

void ShapeCylinder::updateShapeGL(TShapeKit* parent)
{
    ProfileRT* profile = (ProfileRT*) parent->profileRT.getValue();
    Box2D box = profile->getBox();
    vec2d v = box.size();

    double s = v.x/(2*gcf::pi);
    if (s > 1.) s = 1.;
    int rows = 1 + ceil(48*s);

    makeQuadMesh(parent, QSize(rows, 2), true);

    // add
    if (caps.getValue() != Caps::none) {
        SoShapeKit* shapeKit = parent->m_shapeKit;
        SoCoordinate3* sCoords = (SoCoordinate3*) shapeKit->getPart("coordinate3", false);
        SoNormal* sNormals = (SoNormal*) shapeKit->getPart("normal", false);
        SoIndexedFaceSet* sMesh = (SoIndexedFaceSet*) shapeKit->getPart("shape", false);
        int iVertices = sCoords->point.getNum() - 1;
        int iFaces = sMesh->coordIndex.getNum() - 1;
        Box2D box2d = profile->getBox();
        if (caps.getValue() & Caps::top) {
            for (int r = 0; r < rows; ++r) {
                vec3d p = getPoint(2*gcf::pi*(r/(rows - 1.) - 0.5), box2d.max().y);
                sCoords->point.set1Value(++iVertices, p.x, p.y, p.z);
                sNormals->vector.set1Value(iVertices, 0, 0, 1);
                sMesh->coordIndex.set1Value(++iFaces, iVertices);
            }
            sMesh->coordIndex.set1Value(++iFaces, -1);
        }
        if (caps.getValue() & Caps::bottom) {
            for (int r = 0; r < rows; ++r) {
                vec3d p = getPoint(2*gcf::pi*(r/(rows - 1.) - 0.5), box2d.min().y);
                sCoords->point.set1Value(++iVertices, p.x, p.y, p.z);
                sNormals->vector.set1Value(iVertices, 0, 0, -1);
                sMesh->coordIndex.set1Value(++iFaces, iVertices);
            }
            sMesh->coordIndex.set1Value(++iFaces, -1);
        }
    }
}

bool ShapeCylinder::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, ProfileRT* profile) const
{
    const auto preparedProfile = profile ? profile->prepareProfile() : nullptr;
    return CylinderSurfaceGeometry(caps.getValue()).intersect(ray, tHit, dg, preparedProfile.get());
}

std::shared_ptr<const SurfaceGeometry> ShapeCylinder::prepareShape() const
{
    return std::make_shared<CylinderSurfaceGeometry>(caps.getValue());
}
