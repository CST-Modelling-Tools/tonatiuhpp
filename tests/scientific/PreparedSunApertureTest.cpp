#include "libraries/sun/PreparedSunAperture.h"

#include "libraries/optics/AtmosphericTransmission.h"
#include "libraries/optics/SolarDistribution.h"
#include "libraries/optics/OpticalMaterial.h"
#include "libraries/geometry/SurfaceGeometry.h"
#include "libraries/geometry/TriangleMeshGeometry.h"
#include "libraries/tracking/TrackerSolvers.h"
#include <utility>
#include "libraries/math/3D/Ray.h"
#include <cmath>
#include <initializer_list>
#include <iostream>
#include <stdexcept>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

class SequenceRandom final : public Random
{
public:
    SequenceRandom(std::initializer_list<double> values): m_values(values) {}
    double RandomDouble() override
    {
        if (m_index >= m_values.size())
            throw std::runtime_error("unexpected additional random draw");
        return m_values[m_index++];
    }
    std::size_t draws() const { return m_index; }
private:
    std::vector<double> m_values;
    std::size_t m_index = 0;
};

void checkOpticalModels()
{
    const VacuumTransmission vacuum;
    const ExponentialTransmission exponential(0.001);
    const PolynomialTransmission polynomial(1., -0.1, 0.02, -0.001);
    const MirvalTransmission mirval;
    require(vacuum.transmission(1234.) == 1., "vacuum transmission changed");
    require(std::abs(exponential.transmission(1000.) - std::exp(-1.)) < 1e-14,
            "exponential model changed");
    require(std::abs(polynomial.transmission(1000.) - 0.919) < 1e-14,
            "polynomial model or distance units changed");
    require(std::abs(mirval.transmission(1000.) - 0.89531) < 1e-14,
            "MIRVAL short-distance branch changed");
    require(std::abs(mirval.transmission(2000.) - std::exp(-0.2212)) < 1e-14,
            "MIRVAL long-distance branch changed");

    const double thetaMax = 4.65e-3;
    const PillboxDistribution pillbox(thetaMax, std::sin(thetaMax));
    SequenceRandom pillboxSamples{0., 0.25};
    const auto p = pillbox.generateRay(pillboxSamples);
    require(pillboxSamples.draws() == 2 && p.y == 0.
            && std::abs(p.x - 0.5*std::sin(thetaMax)) < 1e-14,
            "pillbox sample or stream order changed");

    const GaussianDistribution gaussian(2.51e-3);
    SequenceRandom gaussianSamples{0., 0.1, 0.};
    const auto g = gaussian.generateRay(gaussianSamples);
    require(gaussianSamples.draws() == 3 && g.y == 0.
            && std::abs(g.x - std::sin(2.51e-3)) < 1e-14,
            "Gaussian accepted sample or stream order changed");

    const BuieDistribution buie(0.02);
    SequenceRandom buieSamples{0., 0., 0.5, 0.};
    const auto b = buie.generateRay(buieSamples);
    require(buieSamples.draws() == 4 && b.y == 0.
            && std::abs(b.x - std::sin(thetaMax/2.)) < 1e-14,
            "Buie disk sample or stream order changed");
    require(buie.shape(0.05) == 0., "Buie angular cutoff changed");
}

void checkMaterialModels()
{
    const vec3d point(2., 3., 0.), dpdu(1., 0., 0.), dpdv(0., 1., 0.), normal(0., 0., 1.);
    const OpticalSurfaceFrame hit{point, dpdu, dpdv, normal};
    const Ray incoming(vec3d(2., 3., 1.), vec3d(0., 0., -1.));
    Ray outgoing;

    const AbsorbingMaterial absorber;
    SequenceRandom absorbSamples{0.5};
    require(absorber.interact(incoming, hit, absorbSamples, outgoing) == MaterialInteraction::Absorbed
            && absorbSamples.draws() == 1, "absorber interaction changed");

    const PassThroughMaterial pass;
    SequenceRandom passSamples{0.5};
    require(pass.interact(incoming, hit, passSamples, outgoing) == MaterialInteraction::Transmission
            && passSamples.draws() == 1 && outgoing.origin == point
            && outgoing.direction() == incoming.direction(), "pass-through interaction changed");

    const RoughOpticalMaterial rough(0.2, 0.6, static_cast<int>(RoughScatterDistribution::Beckmann), 0.);
    SequenceRandom roughSpecular{0.1};
    require(rough.interact(incoming, hit, roughSpecular, outgoing) == MaterialInteraction::SpecularReflection
            && roughSpecular.draws() == 1 && outgoing.direction() == normal,
            "rough specular interaction changed");
    SequenceRandom roughDiffuse{0.4, 0., 0.25};
    require(rough.interact(incoming, hit, roughDiffuse, outgoing) == MaterialInteraction::DiffuseReflection
            && roughDiffuse.draws() == 3 && outgoing.origin == point
            && outgoing.direction().z > 0., "rough diffuse interaction changed");

    const FresnelOpticalMaterial fresnel(1., 1.5, static_cast<int>(SlopeDistribution::Gaussian), 0.);
    SequenceRandom fresnelReflect{0.03}, fresnelTransmit{0.5};
    require(fresnel.interact(incoming, hit, fresnelReflect, outgoing) == MaterialInteraction::SpecularReflection
            && fresnelReflect.draws() == 1 && outgoing.direction() == normal, "Fresnel reflection changed");
    require(fresnel.interact(incoming, hit, fresnelTransmit, outgoing) == MaterialInteraction::Transmission
            && fresnelTransmit.draws() == 1 && outgoing.direction() == incoming.direction(),
            "Fresnel transmission changed");

    const SpecularOpticalMaterial mirror(0.95, static_cast<int>(SlopeDistribution::Gaussian), 0.002);
    SequenceRandom mirrorSamples{0.1, 0.75, 0.5};
    require(mirror.interact(incoming, hit, mirrorSamples, outgoing) == MaterialInteraction::SpecularReflection
            && mirrorSamples.draws() == 3 && outgoing.origin == point
            && outgoing.direction().z > 0., "specular slope sampling changed");
}

void checkGeometryModels()
{
    const BoxProfileGeometry box(2., 2.);
    const RectangularProfileGeometry rectangle(-1., 1., -0.5, 0.5);
    const CircularProfileGeometry ring(0.25, 1., -gcf::pi, gcf::pi);
    const RegularProfileGeometry regular(1., 6);
    const QPolygonF polygon = QPolygonF() << QPointF(-1., -1.) << QPointF(1., -1.)
        << QPointF(1., 1.) << QPointF(-1., 1.);
    const PolygonProfileGeometry polygonProfile(polygon, box.getBox());
    const TriangleProfileGeometry triangleProfile(vec2d(1., 0.), vec2d(0., 1.),
        vec2d(0., 0.), 1., Box2D(vec2d(0., 0.), vec2d(1., 1.)));
    require(box.isInside(1., 1.) && !box.isInside(1.01, 0.), "box boundary");
    require(rectangle.isInside(0., 0.) && !rectangle.isInside(0., 0.51), "rectangle boundary");
    require(!ring.isInside(0., 0.) && ring.isInside(0.5, 0.) && !ring.isInside(1.01, 0.), "annulus");
    require(regular.isInside(0., 0.) && !regular.isInside(2., 0.), "regular polygon");
    require(polygonProfile.isInside(0., 0.) && !polygonProfile.isInside(2., 0.), "polygon");
    require(triangleProfile.isInside(0.25, 0.25) && !triangleProfile.isInside(0.75, 0.75), "triangle");

    const SurfaceGeometry plane;
    const Ray vertical(vec3d(0.25, 0.25, 3.), vec3d(0., 0., -1.));
    DifferentialGeometry dg;
    double distance = 0.;
    require(plane.intersect(vertical, &distance, &dg, &box) && distance == 3.
            && dg.normal == vec3d::UnitZ && dg.isFront, "plane intersection");
    require(plane.findArea(0., 0., 2., 3., Transform::Identity) == 6., "planar area");

    const ParabolicSurfaceGeometry parabola(2., 3.);
    const EllipticSurfaceGeometry ellipse(2., 3., 1.);
    const HyperbolicSurfaceGeometry hyperbola(2., 3., 1.);
    for (const SurfaceGeometry* surface : {static_cast<const SurfaceGeometry*>(&parabola),
                                            static_cast<const SurfaceGeometry*>(&ellipse),
                                            static_cast<const SurfaceGeometry*>(&hyperbola)}) {
        require(surface->intersect(vertical, &distance, &dg, &box), "curved intersection");
        require(std::abs(dg.point.z - surface->getPoint(0.25, 0.25).z) < 1e-12
                && dg.isFront, "analytical elevation and normal");
    }

    const RectangularProfileGeometry angular(-gcf::pi, gcf::pi, -1.5, 1.5);
    const Ray side(vec3d(3., 0.25, 0.), vec3d(-1., 0., 0.));
    const SphereSurfaceGeometry sphere;
    const CylinderSurfaceGeometry cylinder(CylinderSurfaceGeometry::none);
    const ConeSurfaceGeometry cone(0.2);
    const CubeSurfaceGeometry cube;
    for (const SurfaceGeometry* surface : {static_cast<const SurfaceGeometry*>(&sphere),
                                            static_cast<const SurfaceGeometry*>(&cylinder),
                                            static_cast<const SurfaceGeometry*>(&cone),
                                            static_cast<const SurfaceGeometry*>(&cube)}) {
        require(surface->intersect(side, &distance, &dg, &angular)
                && dg.isFront && distance > 0., "closed or angular surface intersection");
    }

    Matrix2D<vec3d> normals(2, 2);
    normals.fill(vec3d::UnitZ);
    const Grid grid(Interval(-1., 1.), 1);
    const MapNSurfaceGeometry map(normals, grid, grid);
    normals.fill(vec3d::UnitX);
    require(map.intersect(vertical, &distance, &dg, &box)
            && dg.normal == vec3d::UnitZ, "normal-map snapshot ownership");

    std::vector<MeshTriangle> triangles;
    triangles.emplace_back(vec3d(1., -1., 0.), vec3d(-1., 1., 0.), vec3d(-1., -1., 0.),
        vec3d::UnitZ, vec3d::UnitZ, vec3d::UnitZ);
    triangles.emplace_back(vec3d(1., -1., 0.), vec3d(-1., 1., 0.), vec3d(1., 1., 0.),
        vec3d::UnitZ, vec3d::UnitZ, vec3d::UnitZ);
    const TriangleMeshGeometry mesh(std::move(triangles));
    require(mesh.intersect(vertical, &distance, &dg, nullptr) && distance == 3.
            && dg.normal == vec3d::UnitZ, "shared numerical triangle BVH");
}

void checkTrackingModels()
{
    const ArmatureJoint primary1(vec3d(0., 0., 1.), vec3d(0., 2., 0.));
    const ArmatureVertex facet(vec3d::Zero, vec3d::UnitZ);
    const TrackerSolver1A one(primary1, facet, 0.1);
    const vec3d sun1(0.5, 0., std::sqrt(0.75));
    const vec3d aim(0., 0., 6.);
    const Transform world = Transform::translate(5., -4., 3.)*Transform::rotateZ(0.3);
    const double alpha = one.solve(world, world.transformVector(sun1),
                                   world.transformPoint(aim), TrackerAim::Global);
    require(std::abs(alpha - 15.*gcf::degree) < 1e-12,
            "one-axis global bisector or world transform changed");
    require(std::abs(one.solve(world, world.transformVector(sun1),
                               aim, TrackerAim::Local) - 30.*gcf::degree) < 1e-12,
            "one-axis primary-frame aim changed");
    require(one.findFacetPoint(alpha) == vec3d(0., 0., 1.),
            "one-axis pivot changed");
    require(one.selectSolution(gcf::pi) == 0.1,
            "one-axis travel limit fallback changed");

    const ArmatureJoint primary2(vec3d(0., 0., 1.), -vec3d::UnitZ);
    const ArmatureJoint secondary(vec3d::Zero, vec3d::UnitX);
    const TrackerSolver2A two(primary2, secondary, facet, Angles(0., 0.));
    const vec3d sun2(0., -0.5, std::sqrt(0.75));
    const Angles global = two.solve(world, world.transformVector(sun2),
                                    world.transformPoint(aim), TrackerAim::Global);
    require(std::abs(global.x) < 1e-12
            && std::abs(global.y - 15.*gcf::degree) < 1e-12,
            "two-axis global bisector changed");
    const Angles local = two.solve(world, world.transformVector(sun2), aim, TrackerAim::Local);
    require(std::abs(local.x) < 1e-12
            && std::abs(local.y - 30.*gcf::degree) < 1e-12,
            "two-axis secondary-frame aim changed");

    // Nonzero facet offset exercises iterative global aiming, not just
    // rotation about a coincident mirror centre. Verify the reflected ray.
    const ArmatureVertex offsetFacet(vec3d(0.1, 0.2, 0.3), vec3d::UnitZ);
    const TrackerSolver2A offset(primary2, secondary, offsetFacet, Angles(0., 0.));
    const Angles offsetAngles = offset.solve(Transform::Identity, sun2, aim, TrackerAim::Global);
    const Transform mirror = primary2.getTransform(offsetAngles.x)
                           * secondary.getTransform(offsetAngles.y);
    const vec3d point = offset.findFacetPoint(offsetAngles);
    const vec3d outgoing = (-sun2).reflected(mirror.transformVector(offsetFacet.normal));
    require(cross(aim - point, outgoing).norm() < 0.001 && dot(aim - point, outgoing) > 0.,
            "two-axis offset mirror does not aim within legacy convergence tolerance");

    // Both candidates are in range and equidistant from the default, so
    // the historical last-candidate selection rule is observable.
    const Angles tie = two.selectSolution({Angles(-0.2, 0.), Angles(0.2, 0.)});
    require(std::abs(tie.x - 0.2) < 1e-12 && tie.y == 0.,
            "two-axis equal-distance tie changed");
    const Angles fallback(0.1, -0.2);
    const TrackerSolver2A parallel(primary2, primary2, facet, fallback);
    require(parallel.solveRotation(vec3d::UnitZ, sun2).empty(),
            "degenerate parallel-axis solve changed");
    const Angles noSolution = parallel.solve(Transform::Identity, sun2, aim, TrackerAim::Global);
    require(noSolution.x == fallback.x && noSolution.y == fallback.y,
            "two-axis unsolved fallback changed");
}

void checkPreparedAperture()
{
    PreparedSunAperture aperture;
    // Expanded x/y bounds are exactly [-2, 2] and [-1, 1].
    // The projected box covers the entire 8 by 4, half-metre grid.
    aperture.setSize(-1.5, 1.5, -0.5, 0.5, 0.5);
    const QVector<ApertureSurface> surfaces{
        {Box3D(vec3d(-2., -1., -0.1), vec3d(2., 1., 0.1)), Transform::Identity}
    };
    aperture.findTexture(8, 4, surfaces);

    const auto& cells = aperture.getCells();
    require(cells.size() == 32, "full projected box must cover 32 cells");
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 4; ++j)
            require(cells[4*i+j] == QPair<int, int>(i,j), "cell ordering changed");
    require(aperture.getArea() == 8., "full-grid area must be 8 square metres");
    const auto p = aperture.Sample(0.25, 0.75, 2, 1);
    require(p.x == -0.875 && p.y == -0.125 && p.z == 0., "sample differs");

    // A translated planar box must activate cells only around its actual
    // projection, not around the local origin or the whole aperture.
    aperture.setSize(0.5, 7.5, 0.5, 7.5, 0.5);
    const QVector<ApertureSurface> translated{
        {Box3D(vec3d(0., 0., 0.), vec3d(0.25, 0.25, 0.)), Transform::translate(5., 5., 0.)}
    };
    aperture.findTexture(8, 8, translated);
    require(!aperture.getCells().empty(), "translated surface must activate cells");
    require(aperture.getCells().size() < 64, "translated surface must not cover grid");
    for (const auto& cell : aperture.getCells())
        require(cell.first >= 4 && cell.first <= 6 && cell.second >= 4 && cell.second <= 6,
                "translation or one-cell dilation changed");
    require(aperture.getArea() == static_cast<double>(aperture.getCells().size()),
            "one-square-metre cell area changed");

    // Copy owns the occupied cells and bounds, not mutable authored data.
    const PreparedSunAperture saved = aperture;
    aperture.findTexture(8, 8, {});
    require(aperture.getCells().empty(), "empty aperture retained stale cells");
    require(aperture.getArea() == 0., "empty grid must have zero area");
    require(!saved.getCells().empty(), "prepared value lost its own cells");
}
}

int main()
{
    try {
        checkPreparedAperture();
        checkOpticalModels();
        checkMaterialModels();
        checkGeometryModels();
        checkTrackingModels();
        std::cout << "PASS: prepared aperture, atmosphere, solar distributions, optical materials, geometry and tracking\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
