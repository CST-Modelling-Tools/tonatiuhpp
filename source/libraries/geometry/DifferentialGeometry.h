#pragma once

#include "libraries/TonatiuhLibraries.h"
#include "libraries/math/3D/vec3d.h"

struct TONATIUH_LIBRARIES DifferentialGeometry
{
    DifferentialGeometry();
    DifferentialGeometry(const vec3d& point,
        double u, double v,
        const vec3d& dpdu, const vec3d& dpdv,
        const vec3d& normal,
        bool isFront);

    vec3d point; // in local coords?
    vec3d dpdu; // not normalized
    vec3d dpdv; // not normalized
    vec3d normal; // normalized
    vec2d uv; // discard? not for all surfaces? replace with shape->getUV()

    bool isFront = false;
};
