#pragma once

#include <memory>
#include <optional>
#include <utility>
#include <map>
#include "libraries/simulation/ScientificLayout.h"
#include "libraries/simulation/ScientificWorld.h"
#include "libraries/tracking/TrackerSolvers.h"

// Typed, occurrence-specific tracker inputs. Saved target angles are not a
// solver starting point: the legacy solver uses the authored defaults.
struct ScientificTrackerInput
{
    std::size_t occurrence = 0;
    std::size_t primaryGroup = 0;
    std::optional<std::size_t> secondaryGroup;
    ArmatureJoint primary;
    ArmatureJoint secondary;
    ArmatureVertex facet;
    Angles defaults = {0., 0.};
    TrackerAim aim = TrackerAim::Global;
    vec3d aimingPoint = {0., 0., 100.};
    vec3d primaryScale = {1., 1., 1.};
    vec3d secondaryScale = {1., 1., 1.};
    bool enabled = true;
};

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
    // nullopt identifies a stored-placement import whose tracker semantics
    // have not been interpreted. Explicit updates must not silently succeed.
    void setTrackerInputs(std::optional<std::vector<ScientificTrackerInput>> inputs);
    const std::optional<std::vector<ScientificTrackerInput>>& trackerInputs() const { return m_trackers; }
    // Apply the shared solvers in authored traversal order. Transactional:
    // a failed update leaves all original placements intact.
    void updateTrackers(const Transform& parent = Transform::Identity, bool recordAngles = false);
    // Computed target angles in degrees, from the same authoritative solve
    // that set the resolved joint transforms. Absent for disabled trackers.
    std::optional<Angles> trackerAngles(std::size_t occurrence) const;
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
    std::map<std::size_t,Angles> m_trackerAngles;
    ScientificLayout m_layout;
    ScientificWorld m_world;
    std::optional<std::vector<ScientificTrackerInput>> m_trackers = std::vector<ScientificTrackerInput>{};
};
