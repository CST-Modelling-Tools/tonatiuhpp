#include "SceneBvh.h"
#include "SceneLayoutAdapter.h"

#include <stdexcept>
#include <utility>
#include <Inventor/nodes/SoNode.h>

#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/material/MaterialTransparent.h"
#include "kernel/shape/ShapeRT.h"
#include "kernel/profiles/ProfileRT.h"
#include "libraries/optics/OpticalMaterial.h"

struct SceneBvh::Builder
{
    SceneBvh& owner;
    std::unordered_map<const MaterialRT*, std::shared_ptr<const OpticalMaterial>> m_materials;
    std::unordered_map<const ShapeRT*, std::shared_ptr<const SurfaceGeometry>> m_shapes;
    std::unordered_map<const ProfileRT*, std::shared_ptr<const ProfileGeometry>> m_profiles;
    void prepareOptics(SceneLayoutAdapter& adapter, std::size_t index);
};

SceneBvh::SceneBvh(const InstanceNode* layoutRoot)
{
    if (!layoutRoot)
        throw std::invalid_argument("Scene BVH requires a non-null layout root.");
    SceneLayoutAdapter adapter(layoutRoot, SceneLayoutAdapter::Placement::ExistingWorld);
    initialize(adapter);
}

SceneBvh::SceneBvh(SceneLayoutAdapter& adapter)
{
    initialize(adapter);
}

void SceneBvh::initialize(SceneLayoutAdapter& adapter)
{
    Builder builder{*this};
    const auto leaves = adapter.layout().traceLeaves();
    for (auto index : leaves)
        builder.prepareOptics(adapter, index);
    m_scene = adapter.document().prepareResolvedScene();
}

SceneBvh::~SceneBvh() = default;

void SceneBvh::Builder::prepareOptics(SceneLayoutAdapter& adapter, std::size_t index)
{
    const auto* instance = adapter.instance(index);
    auto* kit = static_cast<TShapeKit*>(instance->getNode());
    auto* authored = static_cast<MaterialRT*>(kit->materialRT.getValue());
    std::shared_ptr<const OpticalMaterial> material;
    // Transparent surfaces remain excluded from physical intersections.
    // Keep their leaves and original order/bounds for compatibility.
    if (authored && authored->getTypeId() != MaterialTransparent::getClassTypeId()) {
        auto found = m_materials.find(authored);
        if (found == m_materials.end()) {
            auto prepared = authored->prepareMaterial();
            if (!prepared)
                throw std::domain_error("Scientific integrity failure: missing prepared material.");
            found = m_materials.emplace(authored, std::move(prepared)).first;
        }
        material = found->second;
    }
    std::shared_ptr<const SurfaceGeometry> shape;
    std::shared_ptr<const ProfileGeometry> profile;
    if (material) {
        auto* authoredShape = static_cast<ShapeRT*>(kit->shapeRT.getValue());
        auto* authoredProfile = static_cast<ProfileRT*>(kit->profileRT.getValue());
        if (authoredShape) {
            auto found = m_shapes.find(authoredShape);
            if (found == m_shapes.end())
                found = m_shapes.emplace(authoredShape, authoredShape->prepareShape()).first;
            shape = found->second;
        }
        if (authoredProfile) {
            auto found = m_profiles.find(authoredProfile);
            if (found == m_profiles.end()) {
                auto prepared = authoredProfile->prepareProfile();
                if (!prepared)
                    throw std::domain_error("Scientific integrity failure: missing prepared profile.");
                found = m_profiles.emplace(authoredProfile, std::move(prepared)).first;
            }
            profile = found->second;
        }
    }
    const OccurrenceId id = owner.m_identities.size() + 2;
    adapter.layout().setOptics(index, std::move(material), std::move(shape), std::move(profile));
    owner.m_identities.push_back(Identity{const_cast<InstanceNode*>(instance), authored});
    owner.m_ids.emplace(instance, id);
}

OccurrenceId SceneBvh::idFor(const InstanceNode* instance, const InstanceNode* sun) const
{
    if (!instance) return NoOccurrence;
    if (instance == sun) return SunOccurrence;
    const auto found = m_ids.find(instance);
    return found == m_ids.end() ? InvalidOccurrence : found->second;
}

InstanceNode* SceneBvh::instanceFor(OccurrenceId id, InstanceNode* sun) const
{
    if (id == SunOccurrence) return sun;
    if (id < 2 || id - 2 >= m_identities.size()) return nullptr;
    return m_identities[id - 2].instance;
}

bool SceneBvh::findNearestHit(const Ray& ray, InstanceNode::Intersection& best) const
{
    PreparedIntersection numerical;
    numerical.distance = best.distance;
    if (!m_scene->findNearestHit(ray, numerical))
        return false;
    const Identity& identity = m_identities.at(numerical.occurrence - 2);
    best.instance = identity.instance;
    best.material = identity.material;
    best.preparedMaterial = numerical.preparedMaterial;
    best.geometry = numerical.geometry;
    best.distance = numerical.distance;
    return true;
}
