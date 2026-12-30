#include "SunAperture.h"

#include "kernel/scene/TShapeKit.h"
#include "kernel/shape/ShapeRT.h"
#include "kernel/profiles/ProfileRT.h"

SO_NODE_SOURCE(SunAperture)

void SunAperture::initClass()
{
    SO_NODE_INIT_CLASS(SunAperture, SoNode, "Node");
}

SunAperture::SunAperture()
{
    SO_NODE_CONSTRUCTOR(SunAperture);
    isBuiltIn = TRUE;
    SO_NODE_ADD_FIELD(disabledNodes, (""));
}

SunAperture::~SunAperture() = default;

double SunAperture::getArea() const
{
    return m_prepared.getArea();
}

vec3d SunAperture::Sample(double u, double v, int w, int h) const
{
    return m_prepared.Sample(u, v, w, h);
}

void SunAperture::setSize(double xMin, double xMax, double yMin, double yMax, double delta)
{
    m_prepared.setSize(xMin, xMax, yMin, yMax, delta);
    // Retain the legacy field notification/update semantics.
    disabledNodes = disabledNodes.getValue().getString();
}

void SunAperture::findTexture(int xPixels, int yPixels,
                              const QVector<QPair<TShapeKit*, Transform>>& surfaces)
{
    QVector<ApertureSurface> resolved;
    resolved.reserve(surfaces.size());
    for (const QPair<TShapeKit*, Transform>& s : surfaces) {
        auto* shape = static_cast<ShapeRT*>(s.first->shapeRT.getValue());
        if (!shape) continue;
        auto* profile = static_cast<ProfileRT*>(s.first->profileRT.getValue());
        if (!profile) continue;
        resolved.append(ApertureSurface{shape->getBox(profile), s.second});
    }
    m_prepared.findTexture(xPixels, yPixels, resolved);
}

void SunAperture::computeBBox(SoAction*, SbBox3f& box, SbVec3f& /*center*/)
{
    box.setBounds(
        SbVec3f(m_prepared.xMin(), m_prepared.yMin(), 0.),
        SbVec3f(m_prepared.xMax(), m_prepared.yMax(), 0.)
    );
}
