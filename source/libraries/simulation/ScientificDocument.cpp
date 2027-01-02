#include "ScientificDocument.h"

#include <cmath>
#include <stdexcept>
#include "libraries/math/gcf.h"

SolarApertureSizing SolarApertureSizing::calculate(const Box3D& bounds,
                                                   const Transform& worldToSun,
                                                   double thetaMax)
{
    const Box3D box = worldToSun(bounds);
    vec3d vA = box.min();
    vec3d vB = box.max();
    double distMax = vB.z + 10. - vA.z;
    double back = vA.z - 10.;
    if (-gcf::infinity == box.volume()) {
        vA.x = 0.;
        vB.x = 0.;
        vA.y = 0.;
        vB.y = 0.;
        distMax = 0.;
    }
    double delta = 0.01;
    if (thetaMax > 0.)
        delta = distMax*tan(thetaMax);
    return {vA.x, vB.x, vA.y, vB.y, delta, back};
}

namespace
{
std::vector<ScientificLayout::Node> ownAuthoredNodes(std::vector<ScientificLayout::Node> nodes)
{
    // Native callers may retain the original value or matrix storage.
    // Prepared geometry/material/profile handles remain immutable and shared.
    for (auto& node : nodes) {
        if (node.localTransform)
            node.localTransform = node.localTransform->detached();
        if (node.worldTransform.getMatrix())
            node.worldTransform = node.worldTransform.detached();
    }
    return nodes;
}
}

ScientificDocument::ScientificDocument(std::vector<ScientificLayout::Node> nodes):
    m_layout(ownAuthoredNodes(std::move(nodes)))
{
}

ScientificDocument::ScientificDocument(ScientificLayout&& importedLayout):
    m_layout(std::move(importedLayout))
{
}

void ScientificDocument::replaceLayout(std::vector<ScientificLayout::Node> nodes)
{
    // Reject invalid topology without replacing a valid active layout.
    ScientificLayout replacement(ownAuthoredNodes(std::move(nodes)));
    m_layout = std::move(replacement);
    m_trackers = std::vector<ScientificTrackerInput>{};
    m_trackerAngles.clear();
}

void ScientificDocument::setWorld(ScientificWorld world)
{
    if (!world.solar || !world.worldToSun.getMatrix() ||
        !world.worldToSun.inversed().getMatrix())
        throw std::invalid_argument("Scientific document requires a solar distribution and frame.");
    world.worldToSun = world.worldToSun.detached();
    m_world = std::move(world);
    m_trackerAngles.clear();
}

namespace
{
std::size_t firstGroup(const ScientificLayout& layout, std::size_t parent)
{
    for (auto child : layout.node(parent).children)
        if (layout.node(child).kind == ScientificLayout::Kind::Group)
            return child;
    throw std::invalid_argument("Tracker requires an authored joint group.");
}

double authoredAngle(double radians)
{
    // TrackerTarget::angles stores degrees as SFVec2f. The legacy update
    // converts those stored degrees to float radians before applying them.
    const float degrees = static_cast<float>(radians/gcf::degree);
    const float angle = static_cast<float>(degrees*gcf::degree);
    if (!std::isfinite(angle))
        throw std::domain_error("Nonfinite tracker solution.");
    return angle;
}

Transform jointPlacement(const ArmatureJoint& joint, double solution, const vec3d& scale)
{
    if (scale.x==0. || scale.y==0. || scale.z==0. ||
        !std::isfinite(scale.norm2()))
        throw std::invalid_argument("Invalid tracked joint scale.");
    const Transform t = joint.getTransform(authoredAngle(solution))*
        Transform::scale(scale.x, scale.y, scale.z);
    const auto direct=t.getMatrix(), inverse=t.inversed().getMatrix();
    for (int i=0;i<4;++i)
        for (int j=0;j<4;++j)
            if (!std::isfinite(direct->m[i][j]) || !std::isfinite(inverse->m[i][j]))
                throw std::domain_error("Nonfinite tracker placement.");
    return t;
}

void applyTracking(ScientificLayout& layout, std::size_t group,
                   const Transform& parent, const vec3d& sun,
                   const std::vector<const ScientificTrackerInput*>& inputs,
                   std::map<std::size_t,Angles>* solved)
{
    const auto& node=layout.node(group);
    const Transform global=parent*node.localTransform.value();
    // Legacy TSceneKit walks children in authored order. A tracker updates
    // the first separator child and (for two axes) its first separator.
    bool applied=false;
    for (auto child : node.children) {
        if (layout.node(child).kind == ScientificLayout::Kind::Group) {
            applyTracking(layout, child, global, sun, inputs, solved);
        } else if (const auto* tracker=inputs[child]) {
            if (!tracker->enabled) continue;
            if (applied)
                throw std::invalid_argument("Multiple enabled trackers bound to one parent.");
            applied=true;
            const auto primary=firstGroup(layout,group);
            if (primary != tracker->primaryGroup)
                throw std::invalid_argument("Tracker primary joint binding no longer matches layout.");
            if (tracker->secondaryGroup) {
                const auto secondary=firstGroup(layout,primary);
                if (secondary != *tracker->secondaryGroup)
                    throw std::invalid_argument("Tracker secondary joint binding no longer matches layout.");
                const TrackerSolver2A solver(tracker->primary,tracker->secondary,
                    tracker->facet,tracker->defaults);
                const Angles angles=solver.solve(global,sun,tracker->aimingPoint,tracker->aim);
                if (solved) solved->emplace(child,Angles{float(angles.x/gcf::degree),float(angles.y/gcf::degree)});
                layout.setPlacement(primary,jointPlacement(tracker->primary,angles.x,tracker->primaryScale));
                layout.setPlacement(secondary,jointPlacement(tracker->secondary,angles.y,tracker->secondaryScale));
            } else {
                const TrackerSolver1A solver(tracker->primary,tracker->facet,tracker->defaults.x);
                const double angle=solver.solve(global,sun,tracker->aimingPoint,tracker->aim);
                if (solved) solved->emplace(child,Angles{float(angle/gcf::degree),0.});
                layout.setPlacement(primary,jointPlacement(tracker->primary,angle,tracker->primaryScale));
            }
        }
    }
}
}

void ScientificDocument::setTrackerInputs(std::optional<std::vector<ScientificTrackerInput>> inputs)
{
    m_trackers=std::move(inputs);
    m_trackerAngles.clear();
}

void ScientificDocument::updateTrackers(const Transform& parent,bool recordAngles)
{
    if (!m_trackers)
        throw std::logic_error("Stored tracker placements were loaded without tracker interpretation.");
    if (!m_world.trackable || m_trackers->empty()) { m_trackerAngles.clear(); return; }
    if (m_layout.node(0).kind != ScientificLayout::Kind::Group)
        throw std::invalid_argument("Tracker update requires a group layout root.");
    std::vector<const ScientificTrackerInput*> inputs(m_layout.size(),nullptr);
    for (const auto& tracker : *m_trackers) {
        if (tracker.occurrence >= inputs.size() || inputs[tracker.occurrence] ||
            m_layout.node(tracker.occurrence).kind != ScientificLayout::Kind::Other)
            throw std::invalid_argument("Invalid tracker occurrence binding.");
        inputs[tracker.occurrence]=&tracker;
    }
    const vec3d sun=m_world.worldToSun.inversed().transformVector(-vec3d::UnitZ);
    if (!std::isfinite(sun.norm2()) || !(sun.norm2()>0.))
        throw std::domain_error("Invalid solar direction for tracking.");
    ScientificLayout replacement=m_layout;
    std::map<std::size_t,Angles> solved;
    applyTracking(replacement,0,parent,sun,inputs,recordAngles?&solved:nullptr);
    replacement.resolvePlacements(parent);
    m_layout=std::move(replacement);
    m_trackerAngles=std::move(solved);
}
std::optional<Angles> ScientificDocument::trackerAngles(std::size_t occurrence) const
{
    const auto it=m_trackerAngles.find(occurrence);
    if (it==m_trackerAngles.end()) return {};
    return it->second;
}

void ScientificDocument::setPlacement(std::size_t occurrence,
                                      std::optional<Transform> placement)
{
    m_layout.setPlacement(occurrence, std::move(placement));
}

void ScientificDocument::setSurface(std::size_t occurrence,
        std::shared_ptr<const OpticalMaterial> material,
        std::shared_ptr<const SurfaceGeometry> geometry,
        std::shared_ptr<const ProfileGeometry> profile)
{
    m_layout.setSurface(occurrence, std::move(material), std::move(geometry), std::move(profile));
}

std::unique_ptr<PreparedScene> ScientificDocument::prepareResolvedScene() const
{
    return m_layout.prepareScene();
}

std::optional<PreparedIllumination> ScientificDocument::prepareResolvedIllumination(
    int width, int height, const std::optional<Transform>& legacyLaunch) const
{
    if (!m_world.solar || width <= 0 || height <= 0 ||
        !isFinitePreparedBox(m_layout.bounds()))
        throw std::domain_error("Invalid scientific illumination inputs.");
    QVector<ApertureSurface> surfaces;
    if (!m_layout.collectAperture(m_world.disabledPaths, m_world.worldToSun, surfaces))
        return std::nullopt;

    const auto sizing = SolarApertureSizing::calculate(m_layout.bounds(),
        m_world.worldToSun, m_world.solar->getThetaMax());
    PreparedIllumination result;
    result.aperture.setSize(sizing.xMin, sizing.xMax, sizing.yMin, sizing.yMax, sizing.delta);
    result.aperture.findTexture(width, height, surfaces);

    // Native documents use the resolved numerical frame. During migration,
    // the legacy adapter supplies the exact historical float-rounded launch.
    if (legacyLaunch)
        result.launchTransform = legacyLaunch->detached();
    else
        result.launchTransform = m_world.worldToSun.inversed() *
                                 Transform::translate(0., 0., sizing.back);
    result.irradiance = m_world.irradiance;
    result.solar = m_world.solar;
    result.air = m_world.air;
    return result;
}

PreparedScientificDocument ScientificDocument::prepare(int width, int height,
                                                        const Transform& parent)
{
    m_layout.resolvePlacements(parent);
    auto illumination = prepareResolvedIllumination(width, height);
    if (!illumination)
        throw std::domain_error("There are no surfaces defined for ray tracing.");
    auto scene = prepareResolvedScene();
    if (!scene->isActive())
        throw std::domain_error("Scene contains no traceable shape occurrences.");
    return {std::move(scene), std::move(*illumination)};
}
