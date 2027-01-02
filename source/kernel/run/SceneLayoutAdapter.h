#pragma once

#include "kernel/TonatiuhKernel.h"
#include "libraries/simulation/ScientificDocument.h"

class InstanceNode;

// The legacy instance tree is only an identity and placement projection.
// Own one neutral scientific layout per resolved revision. The editor may
// retain that revision for preview/trace/presentation reuse; it is not an
// independently editable mirror of authored Coin data.
class TONATIUH_KERNEL SceneLayoutAdapter
{
public:
    enum class Placement { ResolveLocal, ExistingWorld, ExistingWorldWithAperture };
    SceneLayoutAdapter(const InstanceNode* root, Placement mode);
    void resolveAndProject(const Transform& parent);
    ScientificLayout& layout() { return m_document.layout(); }
    const ScientificLayout& layout() const { return m_document.layout(); }
    ScientificDocument& document() { return m_document; }
    const InstanceNode* instance(std::size_t index) const { return m_instances.at(index); }
private:
    std::vector<ScientificLayout::Node> extract(const InstanceNode* root, Placement mode);
    std::size_t append(const InstanceNode* node, Placement mode,
                       std::vector<ScientificLayout::Node>& nodes);
    std::vector<const InstanceNode*> m_instances;
    ScientificDocument m_document;
};
