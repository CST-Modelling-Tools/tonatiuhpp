#pragma once
#include "ProfileGeometry.h"
#include "DifferentialGeometry.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/math/1D/Grid.h"
#include "libraries/math/2D/Matrix2D.h"

class Transform;
class Ray;

// Immutable numerical surface; no authored node or display-kit access.
class TONATIUH_LIBRARIES SurfaceGeometry
{
public:
    virtual ~SurfaceGeometry() = default;
    virtual vec3d getPoint(double u, double v) const;
    virtual vec3d getNormal(double u, double v) const;
    virtual vec3d getDerivativeU(double u, double v) const;
    virtual vec3d getDerivativeV(double u, double v) const;
    double findArea(double u0, double v0, double u1, double v1, const Transform& t) const;
    virtual vec2d getUV(const vec3d& p) const;
    virtual double getStepHint(double u, double v) const;
    virtual Box3D getBox(const ProfileGeometry* profile) const;
    virtual bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const;
};

class TONATIUH_LIBRARIES SphereSurfaceGeometry final : public SurfaceGeometry
{
public:
    vec3d getPoint(double u, double v) const override;
    vec3d getNormal(double u, double v) const override;
    vec2d getUV(const vec3d& p) const override;
    Box3D getBox(const ProfileGeometry* profile) const override;
    double getStepHint(double u, double v) const override;
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const override;
};

class TONATIUH_LIBRARIES ParabolicSurfaceGeometry final : public SurfaceGeometry
{
public:
    ParabolicSurfaceGeometry(double fXValue, double fYValue): fX(fXValue), fY(fYValue) {}
    vec3d getPoint(double u, double v) const override;
    vec3d getNormal(double u, double v) const override;
    double getStepHint(double u, double v) const override;
    Box3D getBox(const ProfileGeometry* profile) const override;
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const override;
private:
    double fX;
    double fY;
};

class TONATIUH_LIBRARIES ConeSurfaceGeometry final : public SurfaceGeometry
{
public:
    ConeSurfaceGeometry(double drValue): dr(drValue) {}
    vec3d getPoint(double u, double v) const override;
    vec3d getNormal(double u, double v) const override;
    vec2d getUV(const vec3d& p) const override;
    Box3D getBox(const ProfileGeometry* aperture) const override;
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* aperture) const override;
private:
    double dr;
};

class TONATIUH_LIBRARIES CubeSurfaceGeometry final : public SurfaceGeometry
{
public:
    Box3D getBox(const ProfileGeometry* aperture) const override;
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* aperture) const override;
};

class TONATIUH_LIBRARIES CylinderSurfaceGeometry final : public SurfaceGeometry
{
public:
    enum Caps { none = 0, bottom, top, both };
    CylinderSurfaceGeometry(int capsValue): caps(capsValue) {}
    vec3d getPoint(double u, double v) const override;
    vec3d getNormal(double u, double v) const override;
    vec3d getDerivativeU(double u, double v) const override;
    vec3d getDerivativeV(double u, double v) const override;
    vec2d getUV(const vec3d& p) const override;
    Box3D getBox(const ProfileGeometry* profile) const override;
    double getStepHint(double u, double v) const override;
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const override;
    int capMask() const { return caps; }
private:
    int caps;
};

class TONATIUH_LIBRARIES EllipticSurfaceGeometry final : public SurfaceGeometry
{
public:
    EllipticSurfaceGeometry(double aXValue, double aYValue, double aZValue): aX(aXValue), aY(aYValue), aZ(aZValue) {}
    vec3d getPoint(double u, double v) const override;
    vec3d getNormal(double u, double v) const override;
    Box3D getBox(const ProfileGeometry* profile) const override;
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const override;
private:
    double aX;
    double aY;
    double aZ;
};

class TONATIUH_LIBRARIES HyperbolicSurfaceGeometry final : public SurfaceGeometry
{
public:
    HyperbolicSurfaceGeometry(double aXValue, double aYValue, double aZValue): aX(aXValue), aY(aYValue), aZ(aZValue) {}
    vec3d getPoint(double u, double v) const override;
    vec3d getNormal(double u, double v) const override;
    Box3D getBox(const ProfileGeometry* profile) const override;
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const override;
private:
    double aX;
    double aY;
    double aZ;
};

class TONATIUH_LIBRARIES MapNSurfaceGeometry final : public SurfaceGeometry
{
public:
    MapNSurfaceGeometry(const Matrix2D<vec3d>& matrixNormalsValue, const Grid& gridXValue, const Grid& gridYValue): m_matrixNormals(matrixNormalsValue), m_gridX(gridXValue), m_gridY(gridYValue) {}
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg, const ProfileGeometry* profile) const override;
private:
    Matrix2D<vec3d> m_matrixNormals;
    Grid m_gridX;
    Grid m_gridY;
};
