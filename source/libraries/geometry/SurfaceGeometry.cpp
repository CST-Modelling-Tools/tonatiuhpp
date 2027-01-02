#include "SurfaceGeometry.h"
#include "libraries/math/3D/Ray.h"
#include "libraries/math/3D/Transform.h"
#include "libraries/math/2D/Interpolation2D.h"
#include "libraries/math/gcf.h"
#include <algorithm>
#include <cmath>

using gcf::pow2;

vec3d SurfaceGeometry::getPoint(double u, double v) const
{
    return vec3d(u, v, 0.);
}

vec3d SurfaceGeometry::getNormal(double u, double v) const
{
    Q_UNUSED(u)
    Q_UNUSED(v)
    return vec3d(0., 0., 1.);
}

vec3d SurfaceGeometry::getDerivativeU(double u, double v) const
{
    Q_UNUSED(u)
    Q_UNUSED(v)
    return vec3d(1., 0., 0.);
}

vec3d SurfaceGeometry::getDerivativeV(double u, double v) const
{
    Q_UNUSED(u)
    Q_UNUSED(v)
    return vec3d(0., 1., 0.);
}

double SurfaceGeometry::findArea(double u0, double v0, double u1, double v1, const Transform& t) const
{
    vec3d p00 = getPoint(u0, v0);
    vec3d p01 = getPoint(u0, v1);
    vec3d p10 = getPoint(u1, v0);
    vec3d p11 = getPoint(u1, v1);

    double a1 = cross(t.transformVector(p10 - p00), t.transformVector(p01 - p00)).norm();
    double a2 = cross(t.transformVector(p10 - p11), t.transformVector(p01 - p11)).norm();
    return (a1 + a2)/2;
}

vec2d SurfaceGeometry::getUV(const vec3d& p) const
{
    return vec2d(p.x, p.y);
}

double SurfaceGeometry::getStepHint(double u, double v) const
{
    Q_UNUSED(u)
    Q_UNUSED(v)
    return 1.; // use infinity
}

Box3D SurfaceGeometry::getBox(const ProfileGeometry* profile) const
{
    Box2D box = profile->getBox();
    double zMax = 0.01*box.size().max();
    return Box3D(
        vec3d(box.min(), -zMax),
        vec3d(box.max(), zMax)
                );
}

bool SurfaceGeometry::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const
{
    // r0_z + d_z*t = 0
    double t = -ray.origin.z*ray.invDirection().z;

    if (t < ray.tMin + 1e-5 || t > ray.tMax) return false;

    vec3d pHit = ray.point(t);
    if (!profile->isInside(pHit.x, pHit.y)) return false;

    if (tHit == 0 && dg == 0)
        return true;
    else if (tHit == 0 || dg == 0)
        gcf::SevereError("ShapePlanar::intersect");

    *tHit = t;
    dg->point = pHit;
    dg->uv = vec2d(pHit.x, pHit.y);
    dg->dpdu = vec3d(1., 0., 0.);
    dg->dpdv = vec3d(0., 1., 0.);
    dg->normal = vec3d(0., 0., 1.);

    dg->isFront = dot(dg->normal, ray.direction()) <= 0.;
    return true;
}

vec3d SphereSurfaceGeometry::getPoint(double u, double v) const
{
    return vec3d(
        cos(u)*cos(v),
        sin(u)*cos(v),
        sin(v)
    );
}

vec3d SphereSurfaceGeometry::getNormal(double u, double v) const
{
    return getPoint(u, v);
}

vec2d SphereSurfaceGeometry::getUV(const vec3d& p) const
{
    double phi = atan2(p.y, p.x);
    double alpha = asin(gcf::clamp(p.z, -1., 1.));
    return vec2d(phi, alpha);
}

Box3D SphereSurfaceGeometry::getBox(const ProfileGeometry* profile) const
{
    Box2D box = profile->getBox();
    double phiMin = box.min().x;
    double phiMax = box.max().x;
    double alphaMin = gcf::clamp(box.min().y, -gcf::pi/2, gcf::pi/2);
    double alphaMax = gcf::clamp(box.max().y, -gcf::pi/2, gcf::pi/2);

    double rMin = cos(alphaMin);
    double rMax = cos(alphaMax);
    if (rMin > rMax) std::swap(rMin, rMax);
    if (alphaMin <= 0. && 0. <= alphaMax)
        rMax = 1.;

    double xMin = cos(phiMin);
    double xMax = cos(phiMax);
    double yMin = sin(phiMin);
    double yMax = sin(phiMax);
    if (xMin > xMax) std::swap(xMin, xMax);
    if (yMin > yMax) std::swap(yMin, yMax);

    if (phiMin <= 0. && 0. <= phiMax)
        xMax = 1.;
    if (phiMin <= -gcf::pi || phiMax >= gcf::pi)
        xMin = -1.;
    if (phiMin <= 0.5*gcf::pi && 0.5*gcf::pi <= phiMax)
        yMax = 1.;
    if (phiMin <= -0.5*gcf::pi && -0.5*gcf::pi <= phiMax)
        yMin = -1.;

    xMax *= xMax > 0. ? rMax : rMin;
    xMin *= xMin > 0. ? rMin : rMax;
    yMax *= yMax > 0. ? rMax : rMin;
    yMin *= yMin > 0. ? rMin : rMax;

    double zMin = sin(alphaMin);
    double zMax = sin(alphaMax);

    return Box3D(
        vec3d(xMin, yMin, zMin),
        vec3d(xMax, yMax, zMax)
    );
}

double SphereSurfaceGeometry::getStepHint(double u, double v) const
{
    Q_UNUSED(u)
    Q_UNUSED(v)

//    r = n = {cosu cosv, sinu cosv, sinv};
//    ru = {-sinu cosv, cosu cosv, 0};
//    rv = {-cosu sinv, -sinu sinv, cosv};
//    ruu = {-cosu cosv, -sinu cosv, 0};
//    ruv = {sinu sinv, -cosu sinv, 0};
//    rvv = -r;

//    L = ruu.n = -cosv^2;
//    M = ruv.n = 0;
//    N = rvv.n = -1;

//    double t1, t2;
//    gcf::solveQuadratic(1., -(L + N), L*N - M*M, &t1, &t2);
//    double radius = 1./std::max(std::abs(t1), std::abs(t2));
//    double radius = std::min(std::abs(1./L), std::abs(1./N));

//    double radius = 1.;
//    return 2*gcf::pi*radius/48/gcf::degree;

    return 2*gcf::pi/48;
}

bool SphereSurfaceGeometry::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const
{
    const vec3d& rayO = ray.origin;
    const vec3d& rayD = ray.direction();

    // |r|^2 = 1, r = r0 + t*d
    double A = rayD.norm2();
    double B = 2.*dot(rayD, rayO);
    double C = rayO.norm2() - 1.;
    double ts[2];
    if (!gcf::solveQuadratic(A, B, C, &ts[0], &ts[1])) return false;

    for (int i = 0; i < 2; ++i)
    {
        double t = ts[i];
        if (t < ray.tMin + 1e-5 || t > ray.tMax) continue;

        vec3d pHit = ray.point(t);
        vec2d uv = getUV(pHit);
        if (!profile->isInside(uv.x, uv.y)) continue;

        if (tHit == 0 && dg == 0)
            return true;
        else if (tHit == 0 || dg == 0)
            gcf::SevereError("ShapeSphere::intersect");

        *tHit = t;
        dg->point = pHit;
        dg->uv = uv;
        dg->dpdu = vec3d(-pHit.y, pHit.x, 0.);
        dg->dpdv = vec3d(-cos(uv.x)*pHit.z, -sin(uv.x)*pHit.z, cos(uv.y));
        dg->normal = pHit;

        dg->isFront = dot(dg->normal, rayD) <= 0.;
        return true;
    }
    return false;
}

vec3d ParabolicSurfaceGeometry::getPoint(double u, double v) const
{
    return vec3d(
        u,
        v,
        (u*u/fX + v*v/fY)/4.
    );
}

vec3d ParabolicSurfaceGeometry::getNormal(double u, double v) const
{
    return vec3d(
        -u/fX,
        -v/fY,
        2.
    ).normalized();
}

double ParabolicSurfaceGeometry::getStepHint(double u, double v) const
{
    vec3d n = getNormal(u, v);

//    double L = n.z/(2.*fX);
//    double M = 0.;
//    double N = n.z/(2.*fY);
//    double radius = std::min(std::abs(1./L), std::abs(1./N));

    double fMin = std::min(std::abs(fX), std::abs(fY));
    double radius = 2*fMin/std::abs(n.z);
    return 2*gcf::pi*radius/48;
}

Box3D ParabolicSurfaceGeometry::getBox(const ProfileGeometry* profile) const
{
    Box2D box = profile->getBox();
    vec2d v = profile->getAbsMax(box);
    double zX = v.x*v.x/(4.*fX);
    double zY = v.y*v.y/(4.*fY);

    double zMin = std::min({0., zX, zY, zX + zY});
    double zMax = std::max({0., zX, zY, zX + zY});
    return Box3D(
        vec3d(box.min(), zMin),
        vec3d(box.max(), zMax)
    );
}

bool ParabolicSurfaceGeometry::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const
{
    const vec3d& rayO = ray.origin;
    const vec3d& rayD = ray.direction();
    double gX = 1./fX;
    double gY = 1./fY;

    double A = pow2(rayD.x)*gX + pow2(rayD.y)*gY;
    double B = 2.*(rayD.x*rayO.x*gX + rayD.y*rayO.y*gY) - 4.*rayD.z;
    double C = pow2(rayO.x)*gX + pow2(rayO.y)*gY - 4.*rayO.z;
    double ts[2];
    if (!gcf::solveQuadratic(A, B, C, &ts[0], &ts[1])) return false;

    for (int i = 0; i < 2; ++i)
    {
        double t = ts[i];
        if (t < ray.tMin + 1e-5 || t > ray.tMax) continue;

        vec3d pHit = ray.point(t);
        if (!profile->isInside(pHit.x, pHit.y)) continue;

        if (tHit == 0 && dg == 0)
            return true;
        else if (tHit == 0 || dg == 0)
            gcf::SevereError("ShapeParabolic::intersect");

        *tHit = t;
        dg->point = pHit;
        dg->uv = vec2d(pHit.x, pHit.y);
        dg->dpdu = vec3d(1., 0., pHit.x*gX/2.);
        dg->dpdv = vec3d(0., 1., pHit.y*gY/2.);
        dg->normal = vec3d(-dg->dpdu.z, -dg->dpdv.z, 1.).normalized();

        dg->isFront = dot(dg->normal, rayD) <= 0.;
        return true;
    }
    return false;
}

vec3d ConeSurfaceGeometry::getPoint(double u, double v) const
{
    double r = 1. + dr*v;
    return vec3d(r*cos(u), r*sin(u), v);
}

vec3d ConeSurfaceGeometry::getNormal(double u, double v) const
{
    double drV = dr;
    double r = 1. + drV*v;
    r = r >= 0. ? 1. : -1;
    return vec3d(r*cos(u), r*sin(u), -r*drV).normalized();
}

vec2d ConeSurfaceGeometry::getUV(const vec3d& p) const
{
    return vec2d(atan2(p.y, p.x), p.z);
}

Box3D ConeSurfaceGeometry::getBox(const ProfileGeometry* aperture) const
{
    Box2D box = aperture->getBox();
    double zMin = box.min().y;
    double zMax = box.max().y;
    double drV = dr;
    double rMin = std::abs(1. + drV*zMin);
    double rMax = std::abs(1. + drV*zMax);
    if (rMin > rMax) std::swap(rMin, rMax);

    return Box3D(
        vec3d(-rMax, -rMax, zMin),
        vec3d(rMax, rMax, zMax)
    );
}

bool ConeSurfaceGeometry::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* aperture) const
{
    const vec3d& rayO = ray.origin;
    const vec3d& rayD = ray.direction();
    double drV = dr;

    // |rxy|^2 = |1 + dr*z|^2, r = r0 + t*d
    double rz = 1. + drV*rayO.z;
    double dz = drV*rayD.z;
    double A = pow2(rayD.x) + pow2(rayD.y) - pow2(dz);
    double B = 2.*(rayD.x*rayO.x + rayD.y*rayO.y - dz*rz);
    double C = pow2(rayO.x) + pow2(rayO.y) - pow2(rz);
    double ts[2];
    if (!gcf::solveQuadratic(A, B, C, &ts[0], &ts[1])) return false;

    for (int i = 0; i < 2; ++i)
    {
        double t = ts[i];
        if (t < ray.tMin + 1e-5 || t > ray.tMax) continue;

        vec3d pHit = ray.point(t);
        vec2d uv = getUV(pHit);
        if (!aperture->isInside(uv.x, uv.y)) continue;

        if (tHit == 0 && dg == 0)
            return true;
        else if (tHit == 0 || dg == 0)
            gcf::SevereError("ShapeCone::intersect");

        double r = 1. + drV*uv.y;
        if (gcf::eqz(r)) return false;

        *tHit = t;
        dg->point = pHit;
        dg->uv = uv;
        dg->dpdu = vec3d(-pHit.y, pHit.x, 0.);
        dg->dpdv = vec3d(drV*pHit.x/r, drV*pHit.y/r, 1.);
        dg->normal = vec3d(pHit.x, pHit.y, -drV*r).normalized();

        dg->isFront = dot(dg->normal, rayD) <= 0.;
        return true;
    }
    return false;
}

Box3D CubeSurfaceGeometry::getBox(const ProfileGeometry* aperture) const
{
    Q_UNUSED(aperture)
    return Box3D::UnitCentered;
}

bool CubeSurfaceGeometry::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* aperture) const
{
    const vec3d& rayO = ray.origin;
    const vec3d& rayI = ray.invDirection();
    double tMin, tMax, tyMin, tyMax, tzMin, tzMax;
    double h = 0.5;

    if (rayI.x >= 0.)
    {
        tMin = (-h - rayO.x)*rayI.x;
        tMax = (h - rayO.x)*rayI.x;
    }
    else
    {
        tMin = (h - rayO.x)*rayI.x;
        tMax = (-h - rayO.x)*rayI.x;
    }

    if (rayI.y >= 0.)
    {
        tyMin = (-h - rayO.y)*rayI.y;
        tyMax = (h - rayO.y)*rayI.y;
    }
    else
    {
        tyMin = (h - rayO.y)*rayI.y;
        tyMax = (-h - rayO.y)*rayI.y;
    }
    if (tyMin > tMax || tyMax < tMin) return false;
    if (tyMin > tMin) tMin = tyMin;
    if (tyMax < tMax) tMax = tyMax;

    if (rayI.z >= 0.)
    {
        tzMin = (-h - rayO.z)*rayI.z;
        tzMax = (h - rayO.z)*rayI.z;
    }
    else
    {
        tzMin = (h - rayO.z)*rayI.z;
        tzMax = (-h - rayO.z)*rayI.z;
    }
    if (tzMin > tMax || tzMax < tMin) return false;
    if (tzMin > tMin) tMin = tzMin;
    if (tzMax < tMax) tMax = tzMax;

    double ts[2];
    ts[0] = tMin;
    ts[1] = tMax;
    for (int i = 0; i < 2; ++i)
    {
        double t = ts[i];
        if (t < ray.tMin + 1e-5 || t > ray.tMax) continue;

        vec3d pHit = ray.point(t);
        Q_UNUSED(aperture)

        if (tHit == 0 && dg == 0)
            return true;
        else if (tHit == 0 || dg == 0)
            gcf::SevereError("ShapeCube::intersect");

        int s = pHit.abs().maxDimension();
        if (s == 0)
        {
            if (pHit[s] > 0.) {
                dg->dpdu = vec3d::UnitY;
                dg->dpdv = vec3d::UnitZ;
                dg->normal = vec3d::UnitX;
            } else {
                dg->dpdu = vec3d::UnitZ;
                dg->dpdv = vec3d::UnitY;
                dg->normal = -vec3d::UnitX;
            }
        }
        else if (s == 1)
        {
            if (pHit[s] > 0.) {
                dg->dpdu = vec3d::UnitZ;
                dg->dpdv = vec3d::UnitX;
                dg->normal = vec3d::UnitY;
            } else {
                dg->dpdu = vec3d::UnitX;
                dg->dpdv = vec3d::UnitZ;
                dg->normal = -vec3d::UnitY;
            }
        }
        else
        {
            if (pHit[s] > 0.) {
                dg->dpdu = vec3d::UnitX;
                dg->dpdv = vec3d::UnitY;
                dg->normal = vec3d::UnitZ;
            } else {
                dg->dpdu = vec3d::UnitY;
                dg->dpdv = vec3d::UnitX;
                dg->normal = -vec3d::UnitZ;
            }
        }

        *tHit = tMin;
        dg->point = pHit;
        dg->uv = vec2d(0., 0.); //?

        dg->isFront = dot(dg->normal,  ray.direction()) <= 0.;
        return true;
    }
    return false;
}

vec3d CylinderSurfaceGeometry::getPoint(double u, double v) const
{
    return vec3d(cos(u), sin(u), v);
}

vec3d CylinderSurfaceGeometry::getNormal(double u, double v) const
{
    Q_UNUSED(v)
    return vec3d(cos(u), sin(u), 0.);
}

vec3d CylinderSurfaceGeometry::getDerivativeU(double u, double /*v*/) const
{
    return vec3d(-sin(u), cos(u), 0.);
}

vec3d CylinderSurfaceGeometry::getDerivativeV(double /*u*/, double /*v*/) const
{
    return vec3d(0., 0., 1.);
}

vec2d CylinderSurfaceGeometry::getUV(const vec3d& p) const
{
    return vec2d(atan2(p.y, p.x), p.z);
}

Box3D CylinderSurfaceGeometry::getBox(const ProfileGeometry* profile) const
{
    Box2D box = profile->getBox();
    double phiMin = box.min().x;
    double phiMax = box.max().x;
    double zMin = box.min().y;
    double zMax = box.max().y;

    double xMin = cos(phiMin);
    double xMax = cos(phiMax);
    double yMin = sin(phiMin);
    double yMax = sin(phiMax);
    if (xMin > xMax) std::swap(xMin, xMax);
    if (yMin > yMax) std::swap(yMin, yMax);

    if (phiMin <= 0. && 0. <= phiMax)
        xMax = 1.;
    if (phiMin <= -gcf::pi || phiMax >= gcf::pi)
        xMin = -1.;
    if (phiMin <= 0.5*gcf::pi && 0.5*gcf::pi <= phiMax)
        yMax = 1.;
    if (phiMin <= -0.5*gcf::pi && -0.5*gcf::pi <= phiMax)
        yMin = -1.;

    return Box3D(
        vec3d(xMin, yMin, zMin),
        vec3d(xMax, yMax, zMax)
    );
}

double CylinderSurfaceGeometry::getStepHint(double u, double v) const
{
    Q_UNUSED(u)
    Q_UNUSED(v)

    //    r = {cosu, sinu, v};
    //    n = {cosu, sinu, 0};
    //    ru = {-sinu, cosu, 0};
    //    rv = {0, 0, 1};
    //    ruu = -n;
    //    ruv = 0;
    //    rvv = 0;

    //    L = ruu.n = -1;
    //    M = ruv.n = 0;
    //    N = rvv.n = 0;

    return 2*gcf::pi/48;
}

bool CylinderSurfaceGeometry::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const
{
    const vec3d& rayO = ray.origin;
    const vec3d& rayD = ray.direction();

    // |rxy|^2 = 1, r = r0 + t*d
    double A = rayD.x*rayD.x + rayD.y*rayD.y;
    double B = 2.*(rayD.x*rayO.x + rayD.y*rayO.y);
    double C = rayO.x*rayO.x + rayO.y*rayO.y - 1.;
    double ts[2];
    if (!gcf::solveQuadratic(A, B, C, &ts[0], &ts[1])) return false;

    bool ans = false;
    for (int i = 0; i < 2; ++i)
    {
        double t = ts[i];
        if (t < ray.tMin + 1e-5 || t > ray.tMax) continue;

        vec3d pHit = ray.point(t);
        vec2d uv = getUV(pHit);
        if (!profile->isInside(uv.x, uv.y)) continue;

        if (tHit == 0 && dg == 0)
            {ans = true; break;}
        else if (tHit == 0 || dg == 0)
            gcf::SevereError("ShapeCylinder::intersect");

        *tHit = t;
        dg->point = pHit;
        dg->uv = uv;
        dg->dpdu = vec3d(-pHit.y, pHit.x, 0.);
        dg->dpdv = vec3d(0., 0., 1.);
        dg->normal = vec3d(pHit.x, pHit.y, 0.);

        dg->isFront = dot(dg->normal, rayD) <= 0.;
        {ans = true; break;}
    }

    if (caps != Caps::none) {
        Box2D box2d = profile->getBox();
        if (caps & Caps::top) {
            double t = (box2d.max().y - rayO.z)*ray.invDirection().z;
            if (t < ray.tMin + 1e-5 || t > ray.tMax || (ans && t > *tHit)) {}
            else {
                vec3d pHit = ray.point(t);
                if (pHit.x*pHit.x + pHit.y*pHit.y <= 1) {
                    double phi = atan2(pHit.y, pHit.x);
                    if (phi <= box2d.max().x && phi >= box2d.min().x) {
                        *tHit = t;
                        dg->point = pHit;
                        dg->uv = vec2d(phi, box2d.max().y);
                        dg->dpdu = vec3d(1., 0., 0.);
                        dg->dpdv = vec3d(0., 1., 0.);
                        dg->normal = vec3d(0., 0., 1.);

                        dg->isFront = dot(dg->normal, rayD) <= 0.;
                        ans = true;
                    }
                }
            }
        }
        if (caps & Caps::bottom) {
            double t = (box2d.min().y - rayO.z)*ray.invDirection().z;
            if (t < ray.tMin + 1e-5 || t > ray.tMax || (ans && t > *tHit)) {}
            else {
                vec3d pHit = ray.point(t);
                if (pHit.x*pHit.x + pHit.y*pHit.y <= 1) {
                    double phi = atan2(pHit.y, pHit.x);
                    if (phi <= box2d.max().x && phi >= box2d.min().x) {
                        *tHit = t;
                        dg->point = pHit;
                        dg->uv = vec2d(phi, box2d.min().y);
                        dg->dpdu = vec3d(1., 0., 0.);
                        dg->dpdv = vec3d(0., -1., 0.);
                        dg->normal = vec3d(0., 0., -1.);

                        dg->isFront = dot(dg->normal, rayD) <= 0.;
                        ans = true;
                    }
                }
            }
        }
    }

    return ans;
}

vec3d EllipticSurfaceGeometry::getPoint(double u, double v) const
{
    double rX = aX;
    double rY = aY;
    double rZ = aZ;
    double s = 1. - pow2(u/rX) - pow2(v/rY);
    s = 1. - sqrt(s);
    return vec3d(u, v, s*rZ);
}

vec3d EllipticSurfaceGeometry::getNormal(double u, double v) const
{
    double rX = aX;
    double rY = aY;
    double rZ = aZ;
    double s = 1. - pow2(u/rX) - pow2(v/rY);
    return vec3d(-u/(rX*rX), -v/(rY*rY), sqrt(s)/rZ).normalized();
}

Box3D EllipticSurfaceGeometry::getBox(const ProfileGeometry* profile) const
{
    Box2D box = profile->getBox();
    vec2d v = profile->getAbsMax(box);
    double rX = aX;
    double rY = aY;
    double rZ = aZ;
    double s = 1. - pow2(v.x/rX) - pow2(v.y/rY);
    s = 1. - sqrt(s);
    double zMax = s*rZ;
    return Box3D(
        vec3d(box.min(), 0.),
        vec3d(box.max(), zMax)
    );
}

bool EllipticSurfaceGeometry::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const
{
    double rZ = aZ;
    vec3d g(1./aX, 1./aY, 1./rZ);
    vec3d rayO = (ray.origin - vec3d(0., 0., rZ))*g;
    vec3d rayD = ray.direction()*g;

    double A = rayD.norm2();
    double B = 2.*dot(rayD, rayO);
    double C = rayO.norm2() - 1.;
    double ts[2];
    if (!gcf::solveQuadratic(A, B, C, &ts[0], &ts[1])) return false;

    for (int i = 0; i < 2; ++i)
    {
        double t = ts[i];
        if (t < ray.tMin + 1e-5 || t > ray.tMax) continue;

        vec3d pHit = ray.point(t);
        if (pHit.z >= rZ) continue; // discard upper branch
        if (!profile->isInside(pHit.x, pHit.y)) continue;

        if (tHit == 0 && dg == 0)
            return true;
        else if (tHit == 0 || dg == 0)
            gcf::SevereError("ShapeElliptic::intersect");

        *tHit = t;
        dg->point = pHit;
        dg->uv = vec2d(pHit.x, pHit.y);
        double s = 1. - pHit.z/rZ;
        dg->dpdu = vec3d(1., 0., pHit.x/s*g.x*g.x*rZ);
        dg->dpdv = vec3d(0., 1., pHit.y/s*g.y*g.y*rZ);
        dg->normal = vec3d(-dg->dpdu.z, -dg->dpdv.z, 1.).normalized();

        dg->isFront = dot(dg->normal, ray.direction()) <= 0.;
        return true;
    }
    return false;
}

vec3d HyperbolicSurfaceGeometry::getPoint(double u, double v) const
{
    double rX = aX;
    double rY = aY;
    double rZ = aZ;
    double s = 1. + pow2(u/rX) + pow2(v/rY);
    s = sqrt(s) - 1.;
    return vec3d(u, v, s*rZ);
}

vec3d HyperbolicSurfaceGeometry::getNormal(double u, double v) const
{
    double rX = aX;
    double rY = aY;
    double rZ = aZ;
    double s = 1. + pow2(u/rX) + pow2(v/rY);
    return vec3d(-u/(rX*rX), -v/(rY*rY), sqrt(s)/rZ).normalized();
}

Box3D HyperbolicSurfaceGeometry::getBox(const ProfileGeometry* profile) const
{
    Box2D box = profile->getBox();
    vec3d v = profile->getAbsMax(box);
    double rX = aX;
    double rY = aY;
    double rZ = aZ;
    double s = 1. + pow2(v.x/rX) + pow2(v.y/rY);
    s = sqrt(s) - 1.;
    double zMax = s*rZ;
    return Box3D(
        vec3d(box.min(), 0.),
        vec3d(box.max(), zMax)
    );
}

bool HyperbolicSurfaceGeometry::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const
{
    double rZ = aZ;
    vec3d g(1./aX, 1./aY, 1./rZ);
    vec3d rayO = (ray.origin + vec3d(0., 0., rZ))*g;
    vec3d rayD = ray.direction()*g;

    double A = pow2(rayD.x) + pow2(rayD.y) - pow2(rayD.z);
    double B = 2.*(rayD.x*rayO.x + rayD.y*rayO.y - rayD.z*rayO.z);
    double C = pow2(rayO.x) + pow2(rayO.y) - pow2(rayO.z) + 1.;
    double ts[2];
    if (!gcf::solveQuadratic(A, B, C, &ts[0], &ts[1])) return false;

    for (int i = 0; i < 2; ++i)
    {
        double t = ts[i];
        if (t < ray.tMin + 1e-5 || t > ray.tMax) continue;

        vec3d pHit = ray.point(t);
        if (pHit.z < 0.) continue; // discard lower branch
        if (!profile->isInside(pHit.x, pHit.y)) continue;

        if (tHit == 0 && dg == 0)
            return true;
        else if (tHit == 0 || dg == 0)
            gcf::SevereError("ShapeHyperbolic::intersect");

        *tHit = t;
        dg->point = pHit;
        dg->uv = vec2d(pHit.x, pHit.y);
        double s = 1. + pHit.z/rZ;
        dg->dpdu = vec3d(1., 0., pHit.x/s*g.x*g.x*rZ);
        dg->dpdv = vec3d(0., 1., pHit.y/s*g.y*g.y*rZ);
        dg->normal = vec3d(-dg->dpdu.z, -dg->dpdv.z, 1.).normalized();

        dg->isFront = dot(dg->normal, ray.direction()) <= 0.;
        return true;
    }
    return false;
}

bool MapNSurfaceGeometry::intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const
{
    // r0_z + d_z*t = 0
    double t = -ray.origin.z*ray.invDirection().z;

    if (t < ray.tMin + 1e-5 || t > ray.tMax) return false;

    vec3d pHit = ray.point(t);
    if (!profile->isInside(pHit.x, pHit.y)) return false;

    if (tHit == 0 && dg == 0)
        return true;
    else if (tHit == 0 || dg == 0)
        gcf::SevereError("ShapePlanar::intersect");

    vec2d p(
        m_gridX.toNormalized(pHit.x),
        m_gridY.toNormalized(pHit.y)
    );
    vec3d vN = interpolateLinear<vec3d>(m_matrixNormals, p);
    vN.normalize();
    vec3d vU = vN.findOrthogonal().normalize();
    vec3d vV = cross(vN, vU);

    *tHit = t;
    dg->point = pHit;
    dg->uv = vec2d(pHit.x, pHit.y);
    dg->dpdu = vU;
    dg->dpdv = vV;
    dg->normal = vN;
    dg->isFront = dot(vN, ray.direction()) <= 0.;
    return true;
}
