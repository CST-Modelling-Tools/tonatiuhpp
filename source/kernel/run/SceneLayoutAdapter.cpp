#include "SceneLayoutAdapter.h"
#include "InstanceNode.h"
#include "kernel/node/TonatiuhFunctions.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/shape/ShapeRT.h"
#include "kernel/profiles/ProfileRT.h"
#include <stdexcept>
#include <utility>

SceneLayoutAdapter::SceneLayoutAdapter(const InstanceNode* root, Placement mode):
    m_document(ScientificLayout(extract(root, mode)))
{
}

std::vector<ScientificLayout::Node> SceneLayoutAdapter::extract(const InstanceNode* root,
                                                               Placement mode)
{
    std::vector<ScientificLayout::Node> nodes;
    append(root, mode, nodes);
    return nodes;
}

std::size_t SceneLayoutAdapter::append(const InstanceNode* instance, Placement mode,
                                      std::vector<ScientificLayout::Node>& nodes)
{
    const std::size_t index = nodes.size();
    ScientificLayout::Node node;
    m_instances.push_back(instance);
    node.valid = instance && instance->getNode();
    if (node.valid) {
        auto* authored = instance->getNode();
        node.worldBox = instance->getBox();
        node.worldTransform = instance->getTransform();
        if (mode != Placement::ExistingWorld)
            node.path = instance->getURL();
        if (auto* group = dynamic_cast<TSeparatorKit*>(authored)) {
            node.kind = ScientificLayout::Kind::Group;
            node.traceableType = authored->getTypeId() == TSeparatorKit::getClassTypeId();
            if (mode == Placement::ResolveLocal) {
                auto* t = SO_GET_PART(group, "transform", TTransform);
                node.localTransform = tgf::makeTransform(t);
            }
        } else if (auto* kit = dynamic_cast<TShapeKit*>(authored)) {
            node.kind = ScientificLayout::Kind::Surface;
            node.traceableType = authored->getTypeId() == TShapeKit::getClassTypeId();
            if (mode == Placement::ResolveLocal) {
                auto* t = static_cast<TTransform*>(kit->getPart("transform", false));
                if (t) node.localTransform = tgf::makeTransform(t);
            }
            if (mode != Placement::ExistingWorld) {
                auto* shape = static_cast<ShapeRT*>(kit->shapeRT.getValue());
                auto* profile = static_cast<ProfileRT*>(kit->profileRT.getValue());
                if (!shape && mode == Placement::ResolveLocal)
                    throw std::domain_error("Scientific layout surface is missing shape geometry.");
                if (shape && (profile || mode == Placement::ResolveLocal))
                    node.localBox = shape->getBox(profile);
                node.apertureEligible = shape && profile;
            }
        }
    }
    nodes.push_back(std::move(node));
    if (instance) {
        for (const InstanceNode* child : instance->children()) {
            const auto childIndex = append(child, mode, nodes);
            nodes[index].children.push_back(childIndex);
        }
    }
    return index;
}

void SceneLayoutAdapter::resolveAndProject(const Transform& parent)
{
    layout().resolvePlacements(parent);
    for (std::size_t i = 0; i < m_instances.size(); ++i) {
        if (!m_instances[i]) continue;
        auto* instance = const_cast<InstanceNode*>(m_instances[i]);
        const auto& node = layout().node(i);
        instance->setBox(node.worldBox);
        instance->setTransform(node.worldTransform);
    }
}
