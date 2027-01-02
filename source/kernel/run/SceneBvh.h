#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "kernel/TonatiuhKernel.h"
#include "kernel/run/InstanceNode.h"
#include "libraries/simulation/PreparedScene.h"

class SceneLayoutAdapter;

// Authored-model adapter. Only this boundary knows InstanceNode identity;
// the numerical scene owns its geometry/resources and performs all traversal.
class TONATIUH_KERNEL SceneBvh
{
public:
    explicit SceneBvh(const InstanceNode* layoutRoot);
    explicit SceneBvh(SceneLayoutAdapter& adapter);
    ~SceneBvh();
    SceneBvh(const SceneBvh&) = delete;
    SceneBvh& operator=(const SceneBvh&) = delete;
    bool isActive() const { return m_scene->isActive(); }
    std::size_t shapeCount() const { return m_scene->shapeCount(); }
    bool findNearestHit(const Ray& ray, InstanceNode::Intersection& hit) const;

    const PreparedScene& preparedScene() const { return *m_scene; }
    InstanceNode* instanceFor(OccurrenceId id, InstanceNode* sun = nullptr) const;
    OccurrenceId idFor(const InstanceNode* instance, const InstanceNode* sun = nullptr) const;

private:
    struct Builder;
    void initialize(SceneLayoutAdapter& adapter);
    struct Identity
    {
        InstanceNode* instance;
        MaterialRT* material;
    };
    std::vector<Identity> m_identities; // ID = index + 2
    std::unordered_map<const InstanceNode*, OccurrenceId> m_ids;
    std::unique_ptr<PreparedScene> m_scene;
};
