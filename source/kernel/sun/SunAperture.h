#pragma once

#include "kernel/TonatiuhKernel.h"
#include <vector>
#include <QPair>

#include <Inventor/SbBox3f.h>
#include <Inventor/fields/SoSFDouble.h>
#include <Inventor/fields/SoSFEnum.h>
#include <Inventor/fields/SoSFFloat.h>
#include <Inventor/fields/SoSFString.h>

#include "kernel/shape/ShapeRT.h"
#include "kernel/node/TonatiuhTypes.h"
#include "libraries/sun/PreparedSunAperture.h"

class Transform;
class TShapeKit;
class SunKit;

class TONATIUH_KERNEL SunAperture: public SoNode
{
    SO_NODE_HEADER(SunAperture);

public:
    static void initClass();
    SunAperture();

    double getArea() const;
    const std::vector< QPair<int, int> >& getCells() const {return m_prepared.getCells();}

    vec3d Sample(double u, double v, int w, int h) const;

    void setSize(double xMin, double xMax, double yMin, double yMax, double delta);
    void findTexture(int widthDivisions, int heightDivisions, const QVector<ApertureSurface>& surfaces);
    void projectPrepared(const PreparedSunAperture& prepared) { m_prepared = prepared; }
    const PreparedSunAperture& prepared() const { return m_prepared; }

    SoSFString disabledNodes;

protected:
    ~SunAperture();
    void computeBBox(SoAction* action, SbBox3f& box, SbVec3f& center);
//    void generatePrimitives(SoAction* action);

private:
    PreparedSunAperture m_prepared;
};
