#pragma once

#include <memory>
#include <optional>
#include <utility>
#include "libraries/simulation/ScientificLayout.h"
#include "libraries/simulation/ScientificWorld.h"

struct PreparedScientificDocument
{
    std::unique_ptr<PreparedScene> scene;
    PreparedIllumination illumination;
};

// Owns the editable scientific input (hierarchy, resources and world).
// Does not own Coin nodes, file-format metadata or graphical state. Native
// clients can construct/replace inputs and independently prepare a trace.
class TONATIUH_LIBRARIES ScientificDocument
{
public:
    explicit ScientificDocument(std::vector<ScientificLayout::Node> nodes);
    // Importer has already captured independent legacy local placements;
    // take ownership without a second per-occurrence matrix copy.
    explicit ScientificDocument(ScientificLayout&& importedLayout);
    const ScientificLayout& layout() const { return m_layout; }
    ScientificLayout& layout() { return m_layout; }
    const ScientificWorld& world() const { return m_world; }
    void replaceLayout(std::vector<ScientificLayout::Node> nodes);
    void setWorld(ScientificWorld world);
    void setPlacement(std::size_t occurrence, std::optional<Transform> placement);
    void setSurface(std::size_t occurrence, std::shared_ptr<const OpticalMaterial> material,
                    std::shared_ptr<const SurfaceGeometry> geometry,
                    std::shared_ptr<const ProfileGeometry> profile);

    // Native document preparation always resolves new placements. The
    // resolved methods also serve adapters with existing world transforms.
    PreparedScientificDocument prepare(int width, int height,
                                       const Transform& parent = Transform::Identity);
    std::unique_ptr<PreparedScene> prepareResolvedScene() const;
    std::optional<PreparedIllumination> prepareResolvedIllumination(
        int width, int height,
        const std::optional<Transform>& legacyLaunch = std::nullopt) const;
private:
    ScientificLayout m_layout;
    ScientificWorld m_world;
};
