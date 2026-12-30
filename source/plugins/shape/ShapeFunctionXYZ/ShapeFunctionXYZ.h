#pragma once

#include <QSharedPointer>
#include <Inventor/fields/SoMFInt32.h>
#include <Inventor/fields/SoSFVec2i32.h>

#include "kernel/shape/ShapeRT.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/geometry/TriangleMeshGeometry.h"


class ShapeFunctionXYZ: public ShapeRT
{
    SO_NODE_HEADER(ShapeFunctionXYZ);

public:
    static void initClass();
    ShapeFunctionXYZ();
    std::shared_ptr<const SurfaceGeometry> prepareShape() const override;

    Box3D getBox(ProfileRT* profile) const;
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, ProfileRT* profile) const;

    SoSFString functionX;
    SoSFString functionY;
    SoSFString functionZ;
    SoSFVec2i32 dims;

    QVector<SbVec3f> vertices;
    QVector<SbVec3f> normals;
    QVector<int> faces;

    NAME_ICON_FUNCTIONS("FunctionXYZ", ":/ShapeFunctionXYZ.png")
    void updateShapeGL(TShapeKit* parent);

protected:
    ~ShapeFunctionXYZ();

    std::shared_ptr<const TriangleMeshGeometry> m_geometry;

    void buildMesh(TShapeKit* parent);
};



class ShapeFunctionXYZFactory:
    public QObject, public ShapeFactoryT<ShapeFunctionXYZ>
{
    Q_OBJECT
    Q_INTERFACES(ShapeFactory)
    Q_PLUGIN_METADATA(IID "tonatiuh.ShapeFactory" FILE "../../tonatiuhpp-headless-plugin.json")
};

// https://en.wikipedia.org/wiki/Wavefront_.obj_file
