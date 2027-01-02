#pragma once

#include <memory>
#include <optional>
#include <vector>
#include <QString>
#include <QStringList>
#include "libraries/simulation/PreparedScene.h"
#include "libraries/sun/PreparedSunAperture.h"

// A scientific hierarchy of distinct occurrences. Resource handles may be
// shared, but local placement, path, bounds and child order are per occurrence.
// This is not a display graph or a persistent document format.
class TONATIUH_LIBRARIES ScientificLayout
{
public:
    enum class Kind { Other, Group, Surface };
    struct Node
    {
        Kind kind = Kind::Other;
        // Legacy derived kits participate in placement/aperture, but only
        // exact group/surface types participate in BVH collection.
        bool traceableType = true;
        bool valid = true;
        QString path;
        std::optional<Transform> localTransform;
        Box3D localBox;
        bool apertureEligible = false;
        Box3D worldBox;
        Transform worldTransform;
        std::vector<std::size_t> children;
        std::shared_ptr<const OpticalMaterial> material;
        std::shared_ptr<const SurfaceGeometry> shape;
        std::shared_ptr<const ProfileGeometry> profile;
    };

    explicit ScientificLayout(std::vector<Node> nodes);
    const Node& node(std::size_t index) const { return m_nodes.at(index); }
    std::size_t size() const { return m_nodes.size(); }
    const Box3D& bounds() const { return m_nodes.front().worldBox; }
    void resolvePlacements(const Transform& parent);
    // Retains the distinction between no selected shapes and selected
    // shapes without aperture geometry (legacy findTexture semantics).
    bool collectAperture(const QStringList& disabledPaths, const Transform& worldToSun,
                         QVector<ApertureSurface>& surfaces) const;
    std::vector<std::size_t> traceLeaves() const;
    // Edits are applied to authored inputs; resolvePlacements recomputes
    // all affected world transforms and bounds before the next preparation.
    void setPlacement(std::size_t index, std::optional<Transform> placement);
    void setSurface(std::size_t index, std::shared_ptr<const OpticalMaterial> material,
                    std::shared_ptr<const SurfaceGeometry> shape,
                    std::shared_ptr<const ProfileGeometry> profile);
    void setOptics(std::size_t index, std::shared_ptr<const OpticalMaterial> material,
                   std::shared_ptr<const SurfaceGeometry> shape,
                   std::shared_ptr<const ProfileGeometry> profile);
    std::unique_ptr<PreparedScene> prepareScene() const;

private:
    void resolve(std::size_t index, const Transform& parent);
    bool aperture(std::size_t index, const QStringList& disabledPaths,
                  const Transform& worldToSun, QVector<ApertureSurface>& surfaces) const;
    bool collect(std::size_t index, std::vector<std::size_t>& leaves) const;
    std::vector<Node> m_nodes;
};
