#pragma once
#include "libraries/math/2D/Box2D.h"
#include <QPolygonF>

class TONATIUH_LIBRARIES ProfileGeometry
{
public:
    virtual ~ProfileGeometry() = default;
    virtual Box2D getBox() const = 0;
    virtual bool isInside(double u, double v) const = 0;
    static vec2d getAbsMin(const Box2D& box);
    static vec2d getAbsMax(const Box2D& box);
};

class TONATIUH_LIBRARIES BoxProfileGeometry final : public ProfileGeometry
{
public:
    BoxProfileGeometry(double uSizeValue, double vSizeValue): uSize(uSizeValue), vSize(vSizeValue) {}
    Box2D getBox() const override;
    bool isInside(double u, double v) const override;
private:
    double uSize;
    double vSize;
};

class TONATIUH_LIBRARIES RectangularProfileGeometry final : public ProfileGeometry
{
public:
    RectangularProfileGeometry(double uMinValue, double uMaxValue, double vMinValue, double vMaxValue): uMin(uMinValue), uMax(uMaxValue), vMin(vMinValue), vMax(vMaxValue) {}
    Box2D getBox() const override;
    bool isInside(double u, double v) const override;
private:
    double uMin;
    double uMax;
    double vMin;
    double vMax;
};

class TONATIUH_LIBRARIES CircularProfileGeometry final : public ProfileGeometry
{
public:
    CircularProfileGeometry(double rMinValue, double rMaxValue, double phiMinValue, double phiMaxValue): rMin(rMinValue), rMax(rMaxValue), phiMin(phiMinValue), phiMax(phiMaxValue) {}
    Box2D getBox() const override;
    bool isInside(double u, double v) const override;
    double innerRadius() const { return rMin; }
    double outerRadius() const { return rMax; }
    double startAngle() const { return phiMin; }
    double endAngle() const { return phiMax; }
private:
    double rMin;
    double rMax;
    double phiMin;
    double phiMax;
};

class TONATIUH_LIBRARIES RegularProfileGeometry final : public ProfileGeometry
{
public:
    RegularProfileGeometry(double rValue, int nValue): r(rValue), n(nValue) {}
    Box2D getBox() const override;
    bool isInside(double u, double v) const override;
    double radius() const { return r; }
    int sides() const { return n; }
private:
    double r;
    int n;
};

class TONATIUH_LIBRARIES PolygonProfileGeometry final : public ProfileGeometry
{
public:
    PolygonProfileGeometry(QPolygonF polygonValue, Box2D boxValue): m_polygon(polygonValue), m_box(boxValue) {}
    Box2D getBox() const override;
    bool isInside(double u, double v) const override;
    const QPolygonF& polygon() const { return m_polygon; }
private:
    QPolygonF m_polygon;
    Box2D m_box;
};

class TONATIUH_LIBRARIES TriangleProfileGeometry final : public ProfileGeometry
{
public:
    TriangleProfileGeometry(vec2d pACValue, vec2d pBCValue, vec2d pCValue, double detValue, Box2D boxValue): m_pAC(pACValue), m_pBC(pBCValue), m_pC(pCValue), m_det(detValue), m_box(boxValue) {}
    Box2D getBox() const override;
    bool isInside(double u, double v) const override;
    vec2d vertexA() const { return m_pC+m_pAC; }
    vec2d vertexB() const { return m_pC+m_pBC; }
    vec2d vertexC() const { return m_pC; }
private:
    vec2d m_pAC;
    vec2d m_pBC;
    vec2d m_pC;
    double m_det;
    Box2D m_box;
};
