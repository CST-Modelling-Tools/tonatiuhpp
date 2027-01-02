#include "DifferentialGeometry.h"


DifferentialGeometry::DifferentialGeometry():
    uv(vec2d::Zero)
{

}

DifferentialGeometry::DifferentialGeometry(
    const vec3d& point,
    double u, double v,
    const vec3d& dpdu, const vec3d& dpdv,
    const vec3d& normal,
    bool isFront):
    point(point),
    dpdu(dpdu), dpdv(dpdv),
    normal(normal),
    uv(u, v),
    isFront(isFront)
{

}
