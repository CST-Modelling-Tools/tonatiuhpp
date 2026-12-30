#include "libraries/sun/PreparedSunAperture.h"

#include "libraries/optics/AtmosphericTransmission.h"
#include "libraries/optics/SolarDistribution.h"
#include "libraries/optics/OpticalMaterial.h"
#include "libraries/geometry/SurfaceGeometry.h"
#include "libraries/geometry/TriangleMeshGeometry.h"
#include "libraries/tracking/TrackerSolvers.h"
#include "libraries/simulation/ScientificRayTracer.h"
#include "libraries/simulation/ScientificTraceExecutor.h"
#include <QThreadPool>
#include "libraries/simulation/ScientificLayout.h"
#include "libraries/simulation/ScientificDocument.h"
#include "libraries/random/StandardRandom.h"
#include "libraries/project/ProjectDocument.h"
#include "libraries/project/ScientificProjectReader.h"
#include "libraries/project/NativeProjectEditor.h"
#include <QTemporaryDir>
#include <QDirIterator>
#include <QDir>
#include <QFile>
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

void checkScientificLayout()
{
    using Node = ScientificLayout::Node;
    using Kind = ScientificLayout::Kind;
    const auto plane = std::make_shared<const SurfaceGeometry>();
    const auto profile = std::make_shared<const BoxProfileGeometry>(4., 4.);
    const auto absorber = std::make_shared<const AbsorbingMaterial>();
    std::vector<Node> nodes(5);
    nodes[0].kind = Kind::Group;
    nodes[0].localTransform = Transform::translate(0., 0., 2.);
    nodes[0].path = "/root";
    nodes[0].children = {1, 4};
    nodes[1].kind = Kind::Group;
    nodes[1].localTransform = Transform::translate(3., 0., 0.);
    nodes[1].path = "/root/nested";
    nodes[1].children = {2, 3};
    for (std::size_t i = 2; i < nodes.size(); ++i) {
        nodes[i].kind = Kind::Surface;
        nodes[i].localBox = plane->getBox(profile.get());
        nodes[i].apertureEligible = true;
        nodes[i].material = absorber;
        nodes[i].shape = plane;
        nodes[i].profile = profile;
    }
    nodes[2].path = "/root/nested/shared";
    nodes[3].path = "/root/nested/shared";
    nodes[4].path = "/root/other";
    nodes[4].localTransform = Transform::translate(0., 0., 3.);

    ScientificLayout layout(nodes);
    layout.resolvePlacements(Transform::Identity);
    require(layout.node(2).worldBox.center().x == 3.
            && layout.node(2).worldBox.center().z == 2.
            && layout.node(4).worldBox.center().z == 5.,
            "nested scientific placement changed");
    require(preparedBoxContains(layout.bounds(), layout.node(2).worldBox)
            && preparedBoxContains(layout.bounds(), layout.node(4).worldBox),
            "scientific parent bounds are not conservative");
    require(layout.traceLeaves() == std::vector<std::size_t>{2, 3, 4},
            "scientific occurrence order changed");
    QVector<ApertureSurface> aperture;
    require(layout.collectAperture({"/root/nested"}, Transform::Identity, aperture)
            && aperture.size() == 1
            && aperture[0].toSun.transformPoint(vec3d::Zero).z == 5.,
            "disabled subtree must affect only solar aperture");
    require(layout.collectAperture({"/root/nested/shared"}, Transform::Identity, aperture)
            && aperture.size() == 1, "duplicate paths must both be excluded");
    require(!layout.collectAperture({"/root"}, Transform::Identity, aperture)
            && aperture.empty(), "disabled root must exclude the whole aperture");
    require(layout.collectAperture({}, Transform::Identity, aperture)
            && aperture.size() == 3, "shared surfaces lost from aperture");
    const auto scene = layout.prepareScene();
    PreparedIntersection hit;
    require(scene->shapeCount() == 3
            && scene->findNearestHit(Ray(vec3d(3., 0., 0.), vec3d::UnitZ), hit)
            && hit.occurrence == 2 && hit.distance == 2.,
            "shared-resource occurrence identity or tie order changed");
    bool rejected = false;
    nodes[0].children.push_back(2);
    try { ScientificLayout invalid(nodes); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "scientific hierarchy accepted a multiply parented occurrence");
    nodes[0].children.pop_back();
    ScientificLayout unresolved(nodes);
    rejected = false;
    try { unresolved.traceLeaves(); }
    catch (const std::domain_error&) { rejected = true; }
    require(rejected, "scientific hierarchy accepted unresolved bounds");
}

void checkScientificDocument()
{
    using Node = ScientificLayout::Node;
    using Kind = ScientificLayout::Kind;
    std::vector<Node> nodes(2);
    nodes[0].kind = Kind::Group;
    nodes[0].children = {1};
    Transform rootPlacement = Transform::translate(0., 0., 0.);
    nodes[0].localTransform = rootPlacement;
    nodes[0].path = "/root";
    nodes[1].kind = Kind::Surface;
    nodes[1].path = "/root/receiver";
    ScientificDocument document(std::move(nodes));
    rootPlacement.getMatrix()->m[2][3] = 100.;
    const auto plane = std::make_shared<const SurfaceGeometry>();
    const auto profile = std::make_shared<const BoxProfileGeometry>(4., 4.);
    const auto material = std::make_shared<const AbsorbingMaterial>();
    document.setSurface(1, material, plane, profile);
    Transform original = Transform::translate(0., 0., 2.);
    document.setPlacement(1, original);
    original.getMatrix()->m[2][3] = 100.; // independent authored placement
    ScientificWorld world;
    world.irradiance = 950.;
    world.solar = std::make_shared<PillboxDistribution>(0., 0.);
    document.setWorld(world);
    auto initial = document.prepare(40, 40);
    PreparedIntersection hit;
    const Ray vertical(vec3d::Zero, vec3d::UnitZ);
    require(initial.scene->findNearestHit(vertical, hit) && hit.distance == 2.,
            "native document placement is not independently owned");
    require(initial.illumination.aperture.getArea() > 0.
            && initial.illumination.irradiance == 950.
            && std::abs(initial.illumination.launchTransform.transformPoint(vec3d::Zero).z + 8.04) < 1e-12,
            "native document solar source preparation failed");
    StandardRandom random(12345);
    ScientificRayTracer tracer(*initial.scene, SunOccurrence,
        initial.illumination.aperture, initial.illumination.launchTransform,
        initial.illumination.solar.get(), initial.illumination.air.get(), &random);
    tracer(64);
    require(tracer.energyBudget().matches(64)
            && tracer.energyBudget().surfaceAbsorbed > 0,
            "native document cannot execute the existing scientific tracer");

    document.setPlacement(1, Transform::translate(0., 0., 5.));
    world.irradiance = 800.;
    world.air = std::make_shared<ExponentialTransmission>(0.3);
    document.setWorld(world);
    auto revised = document.prepare(40, 40);
    PreparedIntersection moved, old;
    require(revised.scene->findNearestHit(vertical, moved) && moved.distance == 5.
            && initial.scene->findNearestHit(vertical, old) && old.distance == 2.,
            "document edit changed a previously prepared scene");
    require(revised.illumination.irradiance == 800. && revised.illumination.air
            && std::abs(revised.illumination.air->transmission(5.) - std::exp(-0.3*5.)) < 1e-14
            && initial.illumination.irradiance == 950. && !initial.illumination.air
            && std::abs(revised.illumination.launchTransform.transformPoint(vec3d::Zero).z + 5.04) < 1e-12,
            "edited document world changed a previous simulation");
    world.disabledPaths = QStringList{"/root/receiver"};
    document.setWorld(world);
    bool rejected = false;
    try { document.prepare(40, 40); }
    catch (const std::domain_error&) { rejected = true; }
    require(rejected, "excluded native document launched rays without a selected surface");
    std::vector<Node> malformed(1);
    malformed[0].children = {0};
    rejected = false;
    try { document.replaceLayout(std::move(malformed)); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected && document.layout().size() == 2,
            "invalid document replacement destroyed the active layout");
}

void checkIndependentSimulation()
{
    const auto plane = std::make_shared<const SurfaceGeometry>();
    const auto profile = std::make_shared<const BoxProfileGeometry>(4., 4.);
    const auto mirror = std::make_shared<const SpecularOpticalMaterial>(
        1., static_cast<int>(SlopeDistribution::Gaussian), 0.);
    const auto absorber = std::make_shared<const AbsorbingMaterial>();
    const Box3D localBox = plane->getBox(profile.get());
    Transform mirrorTransform = Transform::translate(0., 0., 3.);
    const Transform receiverTransform = Transform::translate(0., 0., -2.);
    const Transform transparentTransform = Transform::translate(0., 0., 1.);
    const Box3D mirrorBox = mirrorTransform(localBox);
    const Box3D receiverBox = receiverTransform(localBox);
    const Box3D transparentBox = transparentTransform(localBox);
    Box3D layout = mirrorBox;
    layout.expand(receiverBox);
    layout.expand(transparentBox);

    // Non-monotonic IDs deliberately differ from input order. Two exactly
    // coincident mirror/absorber surfaces exercise the original-order tie.
    const PreparedScene scene(layout, {
        {90, mirrorBox, mirrorTransform, mirror, plane, profile},
        {2, mirrorBox, mirrorTransform, absorber, plane, profile},
        {8, receiverBox, receiverTransform, absorber, plane, profile},
        {10, transparentBox, transparentTransform, {}, plane, profile},
        {11, transparentBox, transparentTransform, {}, plane, profile}
    });
    require(scene.shapeCount() == 5, "distinct prepared occurrences lost");
    // A caller may edit original matrix storage after preparing a snapshot.
    mirrorTransform.getMatrix()->m[2][3] = 100.;
    mirrorTransform.inversed().getMatrix()->m[2][3] = -100.;
    const Ray vertical(vec3d::Zero, vec3d::UnitZ);
    PreparedIntersection nearest;
    require(scene.findNearestHit(vertical, nearest) && nearest.occurrence == 90
            && nearest.distance == 3. && nearest.geometry.point.z == 3.,
            "prepared transform, excluded leaf or tie behavior changed");
    PreparedIntersection initial;
    initial.distance = 3.;
    initial.occurrence = 777;
    require(!scene.findNearestHit(vertical, initial) && initial.occurrence == 777,
            "caller-supplied equal-distance hit priority changed");

    PreparedSunAperture aperture;
    aperture.setSize(-0.5, 0.5, -0.5, 0.5, 0.5);
    aperture.findTexture(4, 4, {
        {Box3D(vec3d(-1., -1., -0.1), vec3d(1., 1., 0.1)), Transform::Identity}
    });
    require(!aperture.getCells().empty(), "simulation aperture is empty");
    const PillboxDistribution sun(0., 0.);
    constexpr ulong rays = 64;
    StandardRandom random(12345);
    ScientificRayTracer nonRecording(scene, SunOccurrence, aperture, Transform::Identity,
                                    &sun, nullptr, &random);
    nonRecording(rays);
    const auto budget = nonRecording.energyBudget();
    require(budget.matches(rays) && budget.surfaceAbsorbed == rays,
            "independent two-surface reflection and absorption failed");

    // Existing output semantics: the sun, reflected mirror hit, final
    // absorbed receiver, in path order, with exactly the same random stream.
    StandardRandom recordingRandom(12345);
    std::vector<ScientificPhoton> photons;
    std::vector<ScientificRayHistory> histories;
    std::size_t reflected = 0, absorbed = 0;
    ScientificRayTracer recording(scene, SunOccurrence, aperture, Transform::Identity,
        &sun, nullptr, &recordingRandom,
        [&photons](const std::vector<ScientificPhoton>& chunk) {
            photons = chunk;
            return true;
        }, {}, nullptr, {},
        [&histories](const ScientificRayHistory& history) { histories.push_back(history); }, 100,
        [&reflected, &absorbed](OccurrenceId id, bool front, MaterialInteraction event) {
            if (id == 90 && !front && event == MaterialInteraction::SpecularReflection)
                ++reflected;
            if (id == 8 && front && event == MaterialInteraction::Absorbed)
                ++absorbed;
        });
    recording(rays);
    require(recording.energyBudget().matches(rays)
            && recording.energyBudget().surfaceAbsorbed == rays
            && random.nextUInt64() == recordingRandom.nextUInt64(),
            "recording changed terminal energy or random stream");
    require(photons.size() == 3*rays && histories.size() == rays
            && reflected == rays && absorbed == rays,
            "photon, history or oriented surface events missing");
    for (ulong i = 0; i < rays; ++i) {
        const auto& history = histories[i];
        require(history.rayIndex == 100+i && history.steps.size() == 2
                && history.termination == RayHistoryTermination::Surface
                && history.steps[0].surface == 90 && history.steps[0].continued
                && history.steps[1].surface == 8 && !history.steps[1].continued,
                "ordered numerical ray history changed");
        require(photons[3*i].surface == SunOccurrence && photons[3*i].id == 0
                && photons[3*i+1].surface == 90 && photons[3*i+1].id == 1
                && photons[3*i+1].isAbsorbed
                && photons[3*i+2].surface == 8 && photons[3*i+2].id == 2,
                "photon occurrence mapping or path IDs changed");
    }

    // Only the finite post-reflection segment is attenuated; the direct
    // solar leg remains exempt even when transmission is exactly zero.
    const PolynomialTransmission opaqueAir(0., 0., 0., 0.);
    StandardRandom airRandom(12345);
    ScientificRayTracer attenuated(scene, SunOccurrence, aperture, Transform::Identity,
                                  &sun, &opaqueAir, &airRandom);
    attenuated(rays);
    require(attenuated.energyBudget().matches(rays)
            && attenuated.energyBudget().airAbsorbed == rays,
            "independent post-reflection atmosphere failed");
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

namespace {
void checkProjectPersistence(const QString& repository)
{
    const QByteArray source = "#Inventor V2.1 ascii\r\n"
        "TSceneKit { version \"2020\" # bracket ] ignored\r\n"
        "group DEF Shared Group { label \"a\\\" # { ]\" children [ Group {} USE Shared ] } }\r\n";
    ProjectDocument document;
    QString error;
    require(document.parse(source, &error), "independent parsing failed");
    require(document.blocks().size() == 4 && document.roots().size() == 1, "wrong structural hierarchy");
    require(document.blocks().at(0).children.size() == 1, "wrong child hierarchy");
    require(document.bytes() == source, "source bytes changed");
    require(!document.parse("#Inventor V2.1 ascii\nTSceneKit { ]", &error), "unbalanced block accepted");
    require(!document.parse("#Inventor V2.1 binary\n", &error), "binary accepted as ASCII");
    require(!document.parse("#Inventor V2.1 ascii\nTSceneKit { \"unfinished", &error), "unterminated string accepted");
    require(document.bytes() == source, "failed parse changed previous document");
    require(!document.replaceBlock(3, "{} {}", &error), "multiple replacement blocks accepted");
    require(document.replaceBlock(3, "{ name \"edited\" }", &error), "valid replacement rejected");
    QByteArray edited = source;
    edited.replace("Group {}", "Group { name \"edited\" }");
    require(document.bytes() == edited, "edit changed unrelated authored bytes");
    QTemporaryDir directory;
    require(directory.isValid(), "temporary directory unavailable");
    const QString file = directory.filePath("roundtrip.tnhpp");
    require(document.write(file, false, &error), "independent no-overwrite write failed");
    require(!document.write(file, false, &error), "unexpected overwrite");
    ProjectDocument loaded;
    require(loaded.read(file, &error) && loaded.bytes() == edited, "independent read/write differed");
    require(document.parse(source, &error) && document.write(file, true, &error), "atomic replacement failed");
    require(loaded.read(file, &error) && loaded.bytes() == source, "atomic replacement differed");

    // Exercise every repository example/fixture without loading Coin.
    int count = 0;
    for (const QString& subdirectory : {QString("examples"), QString("tests")}) {
        QDirIterator scenes(repository + "/" + subdirectory, {"*.tnhpp"}, QDir::Files,
                            QDirIterator::Subdirectories);
        while (scenes.hasNext()) {
            const QString scene = scenes.next();
            QFile original(scene);
            require(original.open(QIODevice::ReadOnly), "cannot open legacy fixture");
            const QByteArray bytes = original.readAll();
            if (!ProjectDocument::isAsciiProject(bytes))
                continue; // the numerical codec deliberately does not support binary Inventor
            if (!document.parse(bytes, &error))
                throw std::runtime_error((scene + ": " + error).toStdString());
            require(document.write(file, true, &error), "legacy fixture write failed");
            require(loaded.read(file, &error) && loaded.bytes() == bytes, "legacy fixture lost data");
            ++count;
        }
    }
    require(count > 0, "no ASCII legacy fixtures found");
    std::cout << "PASS: independent project persistence, " << count << " byte-exact legacy round trips\n";
}
}

namespace {
void checkIndependentProjectInterpretation(const QString& repository)
{
    const QByteArray bytes = R"PROJECT(#Inventor V2.1 ascii
TSceneKit {
 version "2020"
 world WorldKit {
  sun SunKit { position SunPosition { azimuth 0 elevation 90 irradiance 850 }
    shape SunShapePillbox { thetaMax 0 }
    aperture SunAperture { disabledNodes "//Node/B" }
  }
  air AirKit { transmission AirExponential { constant 0.02 } }
 }
 group DEF Node TSeparatorKit { group Group {
  DEF A TSeparatorKit { transform TTransform { translation 0 0 2 }
   group Group { DEF Shared TShapeKit {
    shapeRT ShapePlanar {}
    profileRT ProfileBox { uSize 4 vSize 4 }
    materialRT MaterialAbsorber {}
   } }
  }
  DEF B TSeparatorKit { transform TTransform { translation 0 0 1 }
   group Group { USE Shared }
  }
 } }
}
)PROJECT";
    ProjectDocument project;
    QString error;
    require(project.parse(bytes,&error), "authored scientific fixture parse failed");
    auto document=ScientificProjectReader::interpret(project,&error);
    if (!document) throw std::runtime_error(error.toStdString());
    require(document->layout().size()==5, "distinct shared occurrences lost");
    const auto& a=document->layout().node(2);
    const auto& b=document->layout().node(4);
    require(a.path=="//Node/A/Shared" && b.path=="//Node/B/Shared", "occurrence path changed");
    require(a.shape==b.shape && a.profile==b.profile && a.material==b.material,
            "shared authored resources were not reused");
    require(document->world().disabledPaths==QStringList{"//Node/B"},
            "disabled aperture paths not read");
    require(document->world().air &&
        std::abs(document->world().air->transmission(5.)-std::exp(-.1))<1e-14,
        "authored atmospheric parameters changed");
    auto prepared=document->prepare(100,100);
    PreparedIntersection hit;
    require(prepared.scene->shapeCount()==2 &&
        prepared.scene->findNearestHit(Ray(vec3d(0.,0.,5.),vec3d(0.,0.,-1.)),hit) &&
        hit.occurrence==2 && std::abs(hit.distance-3.)<1e-12,
        "native project placement or nearest physical hit changed");
    require(prepared.illumination.irradiance==850. &&
        prepared.illumination.aperture.getArea()>0. &&
        prepared.illumination.launchTransform.transformVector(vec3d::UnitZ).z < -.999999,
        "authored sun position or aperture changed");
    StandardRandom rng(12345);
    ScientificRayTracer tracer(*prepared.scene,SunOccurrence,prepared.illumination.aperture,
        prepared.illumination.launchTransform,prepared.illumination.solar.get(),
        prepared.illumination.air.get(),&rng);
    tracer(2000);
    require(tracer.energyBudget().matches(2000) && tracer.energyBudget().surfaceAbsorbed>0,
        "independent persisted project trace failed energy accounting");

    // Unsupported scientific inputs must fail rather than be silently ignored.
    for (const QByteArray& replacement : {
         QByteArray("ShapeMesh {}"), QByteArray("ShapePlanar { unknownParameter 1 }"),
         QByteArray("ShapePlanar { unsupported 1 }")}) {
        QByteArray malformed=bytes;
        malformed.replace("ShapePlanar {}",replacement);
        require(project.parse(malformed,&error), "malformed test fixture was not structurally valid");
        require(!ScientificProjectReader::interpret(project,&error) && !error.isEmpty(),
            "unsupported scientific geometry or field was accepted");
    }
    QByteArray malformed=bytes;
    malformed.replace("USE Shared","USE Missing");
    require(project.parse(malformed,&error) && !ScientificProjectReader::interpret(project,&error),
        "unresolved DEF/USE accepted");
    malformed=bytes;
    malformed.replace("USE Shared","DEF Shared TShapeKit {} USE Shared");
    require(project.parse(malformed,&error) && !ScientificProjectReader::interpret(project,&error),
        "ambiguous DEF/USE accepted");
    malformed=bytes;
    malformed.replace("translation 0 0 1","scale 1 0 1");
    require(project.parse(malformed,&error) && !ScientificProjectReader::interpret(project,&error),
        "singular transformation accepted");
    const QString fixtures=repository+"/tests/scientific/fixtures/";
    for (const QString& file : {repository+"/examples/benchmarks/cylinder.tnhpp",
                               fixtures+"specular-two-reflections.tnhpp",
                               fixtures+"fresnel-two-surface.tnhpp"}) {
        auto actual=ScientificProjectReader::read(file,&error);
        if (!actual) throw std::runtime_error((file+": "+error).toStdString());
        auto scene=actual->prepare(100,100);
        require(scene.scene->isActive() && scene.illumination.aperture.getArea()>0.,
            "existing legacy fixture failed independent preparation");
    }
    require(!ScientificProjectReader::read(fixtures+"one-axis-tracker.tnhpp",&error) &&
        !error.isEmpty(),"unsupported tracker was silently accepted");
    const QString field=repository+"/examples/benchmarks/benchmark_heliostat_field_v1.tnhpp";
    auto actual=ScientificProjectReader::read(field,&error,
        ScientificProjectReader::TrackerPolicy::UseStoredPlacements);
    if (!actual) throw std::runtime_error((field+": "+error).toStdString());
    auto plant=actual->prepare(200,200);
    require(plant.scene->shapeCount()==3944 && plant.illumination.aperture.getArea()>0.,
        "actual benchmark field lost authored scientific surfaces");
    StandardRandom fieldRandom(12345);
    ScientificRayTracer fieldTracer(*plant.scene,SunOccurrence,plant.illumination.aperture,
        plant.illumination.launchTransform,plant.illumination.solar.get(),
        plant.illumination.air.get(),&fieldRandom);
    fieldTracer(10000);
    require(fieldTracer.energyBudget().matches(10000) &&
        fieldTracer.energyBudget().surfaceAbsorbed>0,"independent actual-field trace failed");
    std::cout << "PASS: independent persisted scientific interpretation, shared occurrences, trace and rejection cases; actual field 3944 surfaces\n";
}

// The native numerical target now runs the same chunk scheduler as the
// application. Compare real optical outcomes against explicit sequential
// chunk streams, including a non-full final chunk and different pool sizes.
void checkParallelScientificExecution(const QString& repository)
{
    using Policy = ScientificProjectReader::TrackerPolicy;
    QString error;
    auto document = ScientificProjectReader::read(
        repository+"/examples/benchmarks/benchmark_heliostat_field_v1.tnhpp",
        &error, Policy::UseStoredPlacements);
    if (!document) throw std::runtime_error(error.toStdString());
    constexpr ulong rays = 20137;
    constexpr std::uint64_t seed = 12345;
    auto input = document->prepare(200, 200);
    RayEnergyBudget expected;
    std::uint64_t firstRay = 0;
    const auto chunks = ScientificTraceExecutor::chunkSizes(rays);
    require(chunks.size()==3 && chunks[0]==10000 && chunks[1]==10000 &&
        chunks[2]==137, "chunk partition changed");
    for (qsizetype i=0; i<chunks.size(); ++i) {
        StandardRandom random(StandardRandom::deriveChunkSeed(seed, i));
        const auto& light = input.illumination;
        ScientificRayTracer tracer(*input.scene, SunOccurrence, light.aperture,
            light.launchTransform, light.solar.get(), light.air.get(), &random,
            {}, {}, nullptr, {}, {}, firstRay);
        tracer(chunks[i]);
        const auto budget = tracer.energyBudget();
        require(budget.matches(chunks[i]), "serial chunk accounting failed");
        expected.launched += budget.launched;
        expected.surfaceAbsorbed += budget.surfaceAbsorbed;
        expected.airAbsorbed += budget.airAbsorbed;
        expected.escaped += budget.escaped;
        firstRay += chunks[i];
    }
    require(expected.matches(rays) && expected.surfaceAbsorbed>0,
        "serial reference did not trace the actual field");

    auto* pool = QThreadPool::globalInstance();
    struct RestorePoolLimit {
        QThreadPool* pool;
        int original;
        ~RestorePoolLimit() { pool->setMaxThreadCount(original); }
    } restore{pool, pool->maxThreadCount()};
    ScientificTraceExecutor executor;
    auto invalid = executor.start(std::move(input), 0, seed);
    require(!invalid.started && !executor.isRunning(), "zero-ray execution accepted");
    for (int workers : {1, 4}) {
        pool->setMaxThreadCount(workers);
        auto execution = executor.start(document->prepare(200, 200), rays, seed);
        if (!execution.started) throw std::runtime_error(execution.errorMessage.toStdString());
        require(executor.isRunning(), "active execution state lost");
        auto duplicate = executor.start(document->prepare(200, 200), rays, seed);
        require(!duplicate.started, "overlapping execution was accepted");
        require(executor.waitForFinished(&execution, &error), "native parallel execution failed");
        require(!executor.isRunning() && !executor.exportFailed() &&
            !execution.future.isCanceled() && execution.fullyCompletedRays==rays &&
            execution.fullyCompletedChunks==3 && execution.energyBudget.matches(rays),
            "incomplete native parallel execution");
        require(execution.energyBudget.surfaceAbsorbed==expected.surfaceAbsorbed &&
            execution.energyBudget.airAbsorbed==expected.airAbsorbed &&
            execution.energyBudget.escaped==expected.escaped,
            "parallel scientific outcomes differ from serial chunk streams");
    }
    std::cout << "PASS: Coin-independent parallel actual-field execution, stable chunk streams and terminal accounting; 1/4 pool threads\n";
}

void checkIndependentTracking(const QString& repository)
{
    using Policy=ScientificProjectReader::TrackerPolicy;
    const QString fixture=repository+"/tests/scientific/fixtures/one-axis-tracker.tnhpp";
    QString error;
    auto saved=ScientificProjectReader::read(fixture,&error,Policy::UseStoredPlacements);
    if (!saved) throw std::runtime_error(error.toStdString());
    auto active=ScientificProjectReader::read(fixture,&error,Policy::UpdateTrackers);
    if (!active) throw std::runtime_error(error.toStdString());
    require(!saved->trackerInputs() && active->trackerInputs() &&
        active->trackerInputs()->size()==1,"tracker policy did not retain the expected typed input");
    bool refused=false;
    try { saved->updateTrackers(); } catch (const std::logic_error&) { refused=true; }
    require(refused,"stored-only project accepted an untyped tracker update");
    const auto primary=active->trackerInputs()->front().primaryGroup;
    const auto savedNormal=saved->layout().node(primary).localTransform->transformVector(vec3d::UnitZ);
    const auto activeNormal=active->layout().node(primary).localTransform->transformVector(vec3d::UnitZ);
    require((savedNormal-activeNormal).norm()>.1,"tracker orientation was not recalculated");
    // The global reference has a horizontal mirror-to-receiver separation of
    // zero; the shared solver must tilt by half the 30-degree solar zenith.
    require(std::abs(activeNormal.x-std::sin(15.*gcf::degree))<1e-6 &&
            std::abs(activeNormal.z-std::cos(15.*gcf::degree))<1e-6,
            "one-axis reflection normal is incorrect");
    const auto originalWorld=active->world();
    auto movedWorld=originalWorld;
    movedWorld.worldToSun=(Transform::rotateZ(-90.*gcf::degree)*
                          Transform::rotateX(130.*gcf::degree)).inversed();
    active->setWorld(movedWorld);
    active->updateTrackers();
    require((active->layout().node(primary).localTransform->transformVector(vec3d::UnitZ)-
             activeNormal).norm()>.05,"second sun position did not re-aim the tracker");
    active->setWorld(originalWorld);
    active->updateTrackers();
    require((active->layout().node(primary).localTransform->transformVector(vec3d::UnitZ)-
             activeNormal).norm()<1e-12,"tracking repeatability changed");

    QFile source(fixture);
    require(source.open(QIODevice::ReadOnly),"cannot load tracker fixture");
    const QByteArray bytes=source.readAll();
    ProjectDocument project;
    for (const auto& pair : {std::pair<QByteArray,QByteArray>{"TrackerKit {","TrackerKit { enabled FALSE"},
                             {"SunPosition {","SunPosition { trackable FALSE"}}) {
        QByteArray disabled=bytes;
        disabled.replace(pair.first,pair.second);
        require(project.parse(disabled,&error),"disabled tracker fixture parse failed");
        auto doc=ScientificProjectReader::interpret(project,&error,Policy::UpdateTrackers);
        if (!doc) throw std::runtime_error(error.toStdString());
        require((doc->layout().node(primary).localTransform->transformVector(vec3d::UnitZ)-
                 savedNormal).norm()<1e-12,"disabled tracker or sun changed stored orientation");
    }
    QByteArray scaled=bytes;
    scaled.replace("translation 0 0 1","translation 0 0 1 scale 1.5 2 0.5");
    require(project.parse(scaled,&error),"scaled tracker fixture parse failed");
    auto scaledDoc=ScientificProjectReader::interpret(project,&error,Policy::UpdateTrackers);
    if (!scaledDoc) throw std::runtime_error(error.toStdString());
    const auto scales=scaledDoc->layout().node(primary).localTransform->getScales();
    require((scales-vec3d(1.5,2.,.5)).norm()<1e-12,"tracked joint lost its authored scale");
    QByteArray invalid=bytes;
    invalid.replace("TrackerArmature1A {}","TrackerArmature1A { primaryAxis 0 0 0 }");
    require(project.parse(invalid,&error) &&
            !ScientificProjectReader::interpret(project,&error,Policy::UpdateTrackers),
            "invalid tracker axis was accepted");
    invalid=bytes;
    invalid.replace("TrackerArmature1A {}","UnknownArmature {}");
    require(project.parse(invalid,&error) &&
            !ScientificProjectReader::interpret(project,&error,Policy::UpdateTrackers),
            "unsupported active tracker was accepted");

    // Check an independent field preparation with all real trackers enabled.
    auto field=ScientificProjectReader::read(repository+"/examples/benchmarks/benchmark_heliostat_field_v1.tnhpp",
        &error,Policy::UpdateTrackers);
    if (!field) throw std::runtime_error(error.toStdString());
    require(field->trackerInputs() && field->trackerInputs()->size()==1971,
        "actual field lost tracked occurrences");
    const auto inputs=*field->trackerInputs();
    const auto group=inputs.front().primaryGroup;
    const auto normal=field->layout().node(group).localTransform->transformVector(vec3d::UnitX);
    auto world=field->world();
    world.worldToSun=(Transform::rotateZ(-170.*gcf::degree)*Transform::rotateX(150.*gcf::degree)).inversed();
    field->setWorld(world);
    auto invalidBindings=inputs;
    invalidBindings[1].primaryGroup=0; // fail after the first placement was staged
    field->setTrackerInputs(std::move(invalidBindings));
    bool failed=false;
    try { field->updateTrackers(); } catch (const std::invalid_argument&) { failed=true; }
    require(failed && (field->layout().node(group).localTransform->transformVector(vec3d::UnitX)-
             normal).norm()<1e-12,"failed field update partially changed authored placements");
    field->setTrackerInputs(inputs);
    field->updateTrackers();
    require((field->layout().node(group).localTransform->transformVector(vec3d::UnitX)-
             normal).norm()>.01,"field orientation did not respond to changed sun");
    auto prepared=field->prepare(200,200);
    require(prepared.scene->shapeCount()==3944,"tracked field surface count changed");
    StandardRandom random(12345);
    ScientificRayTracer tracer(*prepared.scene,SunOccurrence,prepared.illumination.aperture,
        prepared.illumination.launchTransform,prepared.illumination.solar.get(),
        prepared.illumination.air.get(),&random);
    tracer(10000);
    require(tracer.energyBudget().matches(10000) &&
            tracer.energyBudget().surfaceAbsorbed>0,"actively tracked field energy accounting failed");
    std::cout << "PASS: independent tracker interpretation, repeat update, disabled and invalid cases; actual field 1971 trackers / 3944 surfaces\n";
}

}

namespace {
void checkNativeAuthoredEditing(const QString& repository)
{
    NativeProjectEditor editor;
    QString error;
    const QString fixture = repository + "/tests/scientific/fixtures/specular-two-reflections.tnhpp";
    require(editor.load(fixture, &error), "native authored project failed to load");
    QTemporaryDir directory;
    require(directory.isValid(), "temporary directory unavailable");
    const auto saved = directory.filePath("edited.tnhpp");
    require(editor.setTransformField("//Node/Receiver", "translation", "100 0 -2", &error),
            "native transform edit failed");
    require(editor.save(saved, &error), "native edited project save failed");
    ProjectDocument initial, reloaded;
    require(initial.read(saved, &error), "edited project read failed");
    require(!editor.setTransformField("//Node/Receiver", "scale", "0 1 1", &error),
            "singular scale accepted");
    require(!editor.replaceNodeBody("//Node/Receiver/Shape", "{ shapeRT UnsupportedShape {} }", &error),
            "unsupported body accepted");
    require(editor.save(saved, &error) && reloaded.read(saved, &error) &&
            reloaded.bytes() == initial.bytes(), "rejected edit altered authored bytes");
    require(editor.replaceNodeBody("//Node/Receiver/Shape",
            "{ shapeRT ShapePlanar {} profileRT ProfileBox { uSize 4 vSize 3 } materialRT MaterialAbsorber {} }", &error),
            "supported shape body replacement failed");
    require(editor.snapshot(false, &error) != nullptr, "edited snapshot failed");
    require(editor.save(saved, &error) && reloaded.read(saved, &error) &&
            reloaded.bytes().contains("100 0 -2"), "authored translation not preserved");
    // A group body must not change another occurrence's DEF/USE resource.
    QFile original(fixture);
    require(original.open(QIODevice::ReadOnly), "fixture unavailable");
    QByteArray shared = original.readAll();
    const auto at = shared.indexOf("DEF Shape TShapeKit");
    require(at >= 0, "missing definition");
    shared.replace(at, qsizetype(sizeof("DEF Shape TShapeKit") - 1), "DEF SharedShape TShapeKit");
    shared.replace("DEF Second TSeparatorKit", "DEF Replica TSeparatorKit { group Group { USE SharedShape } } DEF Second TSeparatorKit");
    const auto sharedFile = directory.filePath("shared.tnhpp");
    ProjectDocument sharedProject;
    require(sharedProject.parse(shared, &error) && sharedProject.write(sharedFile, false, &error),
            "shared fixture construction failed");
    NativeProjectEditor sharedEditor;
    require(sharedEditor.load(sharedFile, &error), "shared fixture load failed");
    require(!sharedEditor.replaceNodeBody("//Node/First", "{ group Group {} }", &error),
            "edit of shared descendant accepted");
    NativeProjectEditor roundtrip;
    require(roundtrip.load(saved, &error), "native editor round trip failed");
    require(roundtrip.scientific()->layout().size() == editor.scientific()->layout().size(),
            "editable scene hierarchy did not round trip");
    std::cout << "PASS: native transactional authored editing and save/reload\n";
}
}

int main(int argc, char** argv)
{
    try {
        checkPreparedAperture();
        checkOpticalModels();
        checkMaterialModels();
        checkGeometryModels();
        checkTrackingModels();
        checkIndependentSimulation();
        checkScientificLayout();
        checkScientificDocument();
        require(argc == 2, "repository fixture path required");
        checkProjectPersistence(QString::fromLocal8Bit(argv[1]));
        checkIndependentProjectInterpretation(QString::fromLocal8Bit(argv[1]));
        checkNativeAuthoredEditing(QString::fromLocal8Bit(argv[1]));
        checkIndependentTracking(QString::fromLocal8Bit(argv[1]));
        checkParallelScientificExecution(QString::fromLocal8Bit(argv[1]));
        std::cout << "PASS: prepared aperture, atmosphere, solar distributions, optical materials, geometry, tracking and independent simulation\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
