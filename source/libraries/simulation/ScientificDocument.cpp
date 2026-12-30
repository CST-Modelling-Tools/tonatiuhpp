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
}

void ScientificDocument::setWorld(ScientificWorld world)
{
    if (!world.solar || !world.worldToSun.getMatrix() ||
        !world.worldToSun.inversed().getMatrix())
        throw std::invalid_argument("Scientific document requires a solar distribution and frame.");
    world.worldToSun = world.worldToSun.detached();
    m_world = std::move(world);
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
