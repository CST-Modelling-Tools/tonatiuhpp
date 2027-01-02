#include "TrackerSolvers.h"

#include "libraries/math/gcf.h"

// rotation around a from m to v
static double findAngle(const vec3d& a, const vec3d& m, const vec3d& v)
{
    return atan2(dot(a, cross(m, v)), dot(m, v));
}

TrackerSolver1A::TrackerSolver1A(const ArmatureJoint& primary, const ArmatureVertex& facet, double angle0):
    m_primary(primary), m_facet(facet), m_angle0(angle0)
{
    m_facet.normal -= dot(m_facet.normal, m_primary.axis)*m_primary.axis;
    m_facet.normal.normalize();
}

vec3d TrackerSolver1A::findFacetPoint(double angle) const
{
    return m_primary.getTransform(angle).transformPoint(m_facet.shift);
}

double TrackerSolver1A::solveReflectionPrimary(const vec3d& vSun, const vec3d& rAim) const
{
    const vec3d& a = m_primary.axis;
    const vec3d& n = m_facet.normal;

    vec3d t = rAim - m_facet.shift;
    t -= dot(t, a)*a;
    t.normalize();
    vec3d v0 = -t.reflected(n);

    vec3d v = vSun - dot(vSun, a)*a;
    v.normalize();

    return findAngle(a, v0, v);
}

double TrackerSolver1A::solveReflectionGlobal(const vec3d& vSun, const vec3d& rAim) const
{
    const vec3d& a = m_primary.axis;
    const vec3d& n0 = m_facet.normal;

    vec3d v = vSun - dot(vSun, a)*a;
    v.normalize();

    int iMax = 5; // max iterations
    double deltaMin = 0.001; // accuracy in meters

    double ans;
    vec3d rFacet = findFacetPoint(m_angle0);
    for (int i = 0; i < iMax; ++i)
    {
        vec3d t = rAim - rFacet;
        t -= dot(t, a)*a;
        t.normalize();
        vec3d n = (v + t).normalized();
        ans = findAngle(a, n0, n);
        rFacet = findFacetPoint(ans);
        double delta = dot(cross(t, a), rAim - rFacet);
        if (std::abs(delta) > deltaMin) continue;
    }
    return ans;
}

double TrackerSolver1A::selectSolution(double solution) const
{
    double temp = m_primary.angles.normalizeAngle(solution);
    if (m_primary.angles.isInside(temp)) return temp;
    return m_angle0;
}

double TrackerSolver1A::solve(const Transform& toGlobal, const vec3d& vSun,
                              const vec3d& rAim, TrackerAim aim) const
{
    Transform toLocal = toGlobal.inversed();
    vec3d vSunL = toLocal.transformVector(vSun);
    double angle;
    if (aim == TrackerAim::Global)
        angle = solveReflectionGlobal(vSunL, toLocal.transformPoint(rAim));
    else if (aim == TrackerAim::Local)
        angle = solveReflectionPrimary(vSunL, rAim);
    else
        angle = 0.;
    return selectSolution(angle);
}

// rotation around a from m to v
static double findAngle(const vec3d& a, const vec3d& m, const vec3d& v, double av)
{
    return atan2(dot(a, cross(m, v)), dot(m, v) - av*av);
}


TrackerSolver2A::TrackerSolver2A(const ArmatureJoint& primary, const ArmatureJoint& secondary,
                                 const ArmatureVertex& facet, const Angles& angles0):
    m_primary(primary), m_secondary(secondary), m_facet(facet), m_angles0(angles0)
{
}

vec3d TrackerSolver2A::findFacetPoint(const Angles& angles) const
{
    vec3d r = m_secondary.getTransform(angles.y).transformPoint(m_facet.shift);
    return m_primary.getTransform(angles.x).transformPoint(r);
}

// rotate v0 to v
QVector<Angles> TrackerSolver2A::solveRotation(const vec3d& v0, const vec3d& v) const
{
    const vec3d& a = m_primary.axis;
    const vec3d& b = m_secondary.axis;

    vec3d k = cross(a, b);
    double k2 = k.norm2();
    double ab = dot(a, b);
    double det = 1. - ab*ab;
    if (std::abs(det) < 1e-8) return {};

    double av = dot(a, v);
    double bv0 = dot(b, v0);
    double ma = (av - ab*bv0)/det;
    double mb = (bv0 - ab*av)/det;
    double mk = 1. - ma*ma - mb*mb - 2.*ma*mb*ab;
    if (mk < 0.) return {};

    mk = sqrt(mk/k2);
    vec3d m0 = ma*a + mb*b;
    QVector<Angles> ans;
    vec3d m = m0 - mk*k;
    ans << Angles(findAngle(a, m, v, av), findAngle(b, v0, m, bv0));
    m = m0 + mk*k;
    ans << Angles(findAngle(a, m, v, av), findAngle(b, v0, m, bv0));
    return ans;
}

// rotate facet.normal to normal
QVector<Angles> TrackerSolver2A::solveFacetNormal(const vec3d& normal) const
{
    return solveRotation(m_facet.normal, normal);
}

QVector<Angles> TrackerSolver2A::solveReflectionSecondary(const vec3d& vSun, const vec3d& rAim) const
{
    vec3d vTarget0 = (rAim - m_facet.shift).normalized();
    vec3d vSun0 = -vTarget0.reflected(m_facet.normal);
    return solveRotation(vSun0, vSun);
}

QVector<Angles> TrackerSolver2A::solveReflectionGlobal(const vec3d& vSun, const vec3d& rAim) const
{
    QVector<Angles> ans;
    int iMax = 5; // max iterations
    double deltaMin = 0.001; // accuracy in meters

    for (int s = 0; s < 2; ++s) // solutions
    {
        vec3d rFacet = findFacetPoint(m_angles0);
        for (int i = 0; i < iMax; ++i)
        {
            vec3d vTarget = (rAim - rFacet).normalized();
            vec3d normal = (vSun + vTarget).normalized();
            QVector<Angles> temp = solveFacetNormal(normal);
            if (temp.empty()) break;
            Angles& angles = temp[s];
            rFacet = findFacetPoint(angles);
            double delta = cross(rAim - rFacet, vTarget).norm();
            if (delta > deltaMin) continue;
            ans << angles;
            break;
        }
    }

    return ans;
}

Angles TrackerSolver2A::selectSolution(const QVector<Angles>& solutions) const
{
    Angles ans;
    double zAns = gcf::infinity;

    for (const Angles& solution : solutions)
    {
        Angles temp;
        temp.x = m_primary.angles.normalizeAngle(solution.x);
        if (!m_primary.angles.isInside(temp.x)) continue;
        temp.y = m_secondary.angles.normalizeAngle(solution.y);
        if (!m_secondary.angles.isInside(temp.y)) continue;
        double z = (temp - m_angles0).norm2();
        if (z > zAns) continue;
        ans = temp;
        zAns = z;
    }

    if (zAns < gcf::infinity)
        return ans;
    return m_angles0;
}

Angles TrackerSolver2A::solve(const Transform& toGlobal, const vec3d& vSun,
                              const vec3d& rAim, TrackerAim aim) const
{
    QVector<Angles> solutions;
    Transform toLocal = toGlobal.inversed();
    vec3d vSunL = toLocal.transformVector(vSun);
    if (aim == TrackerAim::Global)
        solutions = solveReflectionGlobal(vSunL, toLocal.transformPoint(rAim));
    else if (aim == TrackerAim::Local)
        solutions = solveReflectionSecondary(vSunL, rAim);
    return selectSolution(solutions);
}
