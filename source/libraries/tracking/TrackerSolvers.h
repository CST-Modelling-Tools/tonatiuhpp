#pragma once

#include "libraries/tracking/ArmatureJoint.h"
#include <QVector>

// Scientific inputs and results, independent of authored nodes. Angles are
// radians, distances are metres, and aiming points use the specified frame.
enum class TrackerAim { None, Local, Global };
using Angles = vec2d;

class TONATIUH_LIBRARIES TrackerSolver1A
{
public:
    TrackerSolver1A() = default;
    TrackerSolver1A(const ArmatureJoint& primary, const ArmatureVertex& facet, double angle0);

    vec3d findFacetPoint(double angle) const;
    double solveReflectionPrimary(const vec3d& vSun, const vec3d& rAim) const;
    double solveReflectionGlobal(const vec3d& vSun, const vec3d& rAim) const;
    double selectSolution(double solution) const;
    double solve(const Transform& toGlobal, const vec3d& vSun,
                 const vec3d& rAim, TrackerAim aim) const;

private:
    ArmatureJoint m_primary;
    ArmatureVertex m_facet;
    double m_angle0 = 0.;
};

class TONATIUH_LIBRARIES TrackerSolver2A
{
public:
    TrackerSolver2A() = default;
    TrackerSolver2A(const ArmatureJoint& primary, const ArmatureJoint& secondary,
                    const ArmatureVertex& facet, const Angles& angles0);

    vec3d findFacetPoint(const Angles& angles) const;
    QVector<Angles> solveRotation(const vec3d& v0, const vec3d& v) const;
    QVector<Angles> solveFacetNormal(const vec3d& normal) const;
    QVector<Angles> solveReflectionSecondary(const vec3d& vSun, const vec3d& rAim) const;
    QVector<Angles> solveReflectionGlobal(const vec3d& vSun, const vec3d& rAim) const;
    Angles selectSolution(const QVector<Angles>& solutions) const;
    Angles solve(const Transform& toGlobal, const vec3d& vSun,
                 const vec3d& rAim, TrackerAim aim) const;

private:
    ArmatureJoint m_primary;
    ArmatureJoint m_secondary;
    ArmatureVertex m_facet;
    Angles m_angles0;
};
