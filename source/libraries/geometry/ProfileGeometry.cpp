#include "ProfileGeometry.h"
#include "libraries/math/gcf.h"
#include <algorithm>
#include <cmath>

Box2D BoxProfileGeometry::getBox() const
{
    vec2d v(uSize/2., vSize/2.);
    return Box2D(-v, v);
}

bool BoxProfileGeometry::isInside(double u, double v) const
{
    return 2.*std::abs(u) <= uSize &&
           2.*std::abs(v) <= vSize;
}

Box2D RectangularProfileGeometry::getBox() const
{
    return Box2D(
        vec2d(uMin, vMin),
        vec2d(uMax, vMax)
    );
}

bool RectangularProfileGeometry::isInside(double u, double v) const
{
    return uMin <= u && u <= uMax &&
           vMin <= v && v <= vMax;
}

Box2D CircularProfileGeometry::getBox() const
{
    double rMinV = rMin;
    double rMaxV = rMax;
    double phiMinV = phiMin;
    double phiMaxV = phiMax;

    double xMin = cos(phiMinV);
    double xMax = cos(phiMaxV);
    double yMin = sin(phiMinV);
    double yMax = sin(phiMaxV);
    if (xMin > xMax) std::swap(xMin, xMax);
    if (yMin > yMax) std::swap(yMin, yMax);

    if (phiMinV <= 0. && 0. <= phiMaxV)
        xMax = 1.;
    if (phiMinV <= -gcf::pi || phiMaxV >= gcf::pi)
        xMin = -1.;
    if (phiMinV <= 0.5*gcf::pi && 0.5*gcf::pi <= phiMaxV)
        yMax = 1.;
    if (phiMinV <= -0.5*gcf::pi && -0.5*gcf::pi <= phiMaxV)
        yMin = -1.;

    xMax *= xMax > 0. ? rMaxV : rMinV;
    xMin *= xMin > 0. ? rMinV : rMaxV;

    yMax *= yMax > 0. ? rMaxV : rMinV;
    yMin *= yMin > 0. ? rMinV : rMaxV;

    return Box2D(
        vec2d(xMin, yMin),
        vec2d(xMax, yMax)
    );
}

bool CircularProfileGeometry::isInside(double u, double v) const
{
    double r2 = u*u + v*v;
    if (r2 < gcf::pow2(rMin)) return false;
    if (r2 > gcf::pow2(rMax)) return false;
    double phi = atan2(v, u);
    if (phi < phiMin) return false;
    if (phi > phiMax) return false;
    return true;
}

Box2D RegularProfileGeometry::getBox() const
{
    double rV = r;
    vec2d h(rV, rV);
    return Box2D(-h, h);
}

bool RegularProfileGeometry::isInside(double u, double v) const
{
    double r2 = u*u + v*v;
    double rOut = r;
    if (r2 > rOut*rOut) return false;

    double phiStep = gcf::TwoPi/n;
    double rIn = rOut*cos(phiStep/2.);
    if (r2 < rIn*rIn) return true;

    double phi = atan2(v, u) + phiStep/2. + 90.*gcf::degree;
    phi -= std::floor(phi/phiStep)*phiStep + phiStep/2.;
    return sqrt(r2)*cos(phi) < rIn;
}

Box2D PolygonProfileGeometry::getBox() const
{
    return m_box;
}

bool PolygonProfileGeometry::isInside(double u, double v) const
{
    return m_polygon.containsPoint(QPointF(u, v), Qt::OddEvenFill);
}

Box2D TriangleProfileGeometry::getBox() const
{
    return m_box;
}

bool TriangleProfileGeometry::isInside(double u, double v) const
{
    if (gcf::eqz(m_det)) return false;

    vec2d p(u, v);
    p -= m_pC;
    double alpha = cross(p, m_pBC)/m_det;
    if (alpha < 0.) return false;
    double beta = cross(m_pAC, p)/m_det;
    if (beta < 0.) return false;
    if (alpha + beta > 1.) return false;
    return true;
}

vec2d ProfileGeometry::getAbsMin(const Box2D& b)
{
    const vec2d& vA = b.min();
    const vec2d& vB = b.max();
    vec2d ans = vec2d::min(vA.abs(), vB.abs());
    if (vA.x <= 0. && 0. <= vB.x) ans.x = 0.;
    if (vA.y <= 0. && 0. <= vB.y) ans.y = 0.;
    return ans;
}

vec2d ProfileGeometry::getAbsMax(const Box2D& b)
{
    return vec2d::max(b.min().abs(), b.max().abs());
}
