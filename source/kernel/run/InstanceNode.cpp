#include "InstanceNode.h"
#include "SceneLayoutAdapter.h"
#include "libraries/simulation/PreparedScene.h"

#include <iostream>
#include <memory>
#include <cmath>
#include <stdexcept>
#include <utility>

#include <QDataStream>
#include <QtAlgorithms>
#include <QtGlobal>

#include <Inventor/nodes/SoNode.h>
#include <Inventor/nodes/SoGroup.h>
#include <Inventor/actions/SoGetBoundingBoxAction.h>

#include "kernel/node/TonatiuhFunctions.h"
#include "kernel/material/MaterialTransparent.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/shape/ShapeRT.h"
#include "kernel/profiles/ProfileRT.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/math/3D/Ray.h"
#include "libraries/math/3D/Transform.h"
#include "scene/TShapeKit.h"
#include "shape/DifferentialGeometry.h"
#include "sun/SunKit.h"
#include "trackers/TrackerArmature.h"

struct InstanceNode::CachedLayout
{
    decltype(std::declval<SoNode&>().getNodeId()) revision;
    QString rootPath;
    std::shared_ptr<SceneLayoutAdapter> adapter;
};

InstanceNode::InstanceNode(SoNode* node)
    : m_node(node)
    , m_parent(nullptr)
{
}

InstanceNode::~InstanceNode()
{
    m_resolvedLayout.reset();
    qDeleteAll(m_children);
}

void InstanceNode::setNode(SoNode* node)
{
    if (m_node == node) return;
    invalidateResolvedLayout();
    m_node = node;
}

void InstanceNode::invalidateResolvedLayout()
{
    // Structural model changes may precede or bypass Coin notifications.
    // Drop any adapter that could hold a pointer to a removed occurrence.
    for (auto* node = this; node; node = node->m_parent)
        node->m_resolvedLayout.reset();
}

namespace
{
// Verify the editor topology before following any borrowed child pointer.
// A direct legacy graph edit not yet reflected by the model must fail
// closed, not publish or trace a stale/dangling occurrence.
bool matchesAuthoredTopology(const InstanceNode& occurrence, SoNode* authored)
{
    if (!authored || occurrence.getNode() != authored) return false;
    auto* kit = dynamic_cast<TSeparatorKit*>(authored);
    auto* group = kit ? static_cast<SoGroup*>(kit->getPart("group", false)) : nullptr;
    const int count = group ? group->getNumChildren() : 0;
    if (occurrence.childCount() != count) return false;
    for (int i = 0; i < count; ++i) {
        const auto* child = occurrence.childAt(i);
        if (!child || !matchesAuthoredTopology(*child, group->getChild(i)))
            return false;
    }
    return true;
}
}

std::shared_ptr<SceneLayoutAdapter> InstanceNode::resolvedLayout()
{
    if (!m_node)
        throw std::invalid_argument("Scientific layout requires an authored root.");
    const auto revision = m_node->getNodeId();
    const QString path = getURL();
    if (m_resolvedLayout && m_resolvedLayout->revision == revision &&
        m_resolvedLayout->rootPath == path)
        return m_resolvedLayout->adapter;

    m_resolvedLayout.reset();
    if (!matchesAuthoredTopology(*this, m_node))
        throw std::runtime_error("Scientific occurrence tree does not match the authored layout.");
    auto adapter = std::make_shared<SceneLayoutAdapter>(
        this, SceneLayoutAdapter::Placement::ResolveLocal);
    adapter->resolveAndProject(Transform::Identity);
    // A lazily created node-kit part may have caused a notification during
    // import. Use this freshly resolved result, but don't cache it under a
    // different revision identifier.
    if (m_node->getNodeId() == revision)
        m_resolvedLayout = std::make_unique<CachedLayout>(
            CachedLayout{revision, path, adapter});
    return adapter;
}

bool InstanceNode::canAdopt(const InstanceNode* child) const
{
    if (!child || child->m_parent)
        return false;
    // Prevent a detached tree root from becoming a child of its descendant.
    for (const InstanceNode* ancestor = this; ancestor; ancestor = ancestor->m_parent)
        if (ancestor == child)
            return false;
    return true;
}

void InstanceNode::addChild(InstanceNode* child)
{
    if (!canAdopt(child))
        throw std::invalid_argument("InstanceNode child must be unparented and acyclic.");
    invalidateResolvedLayout();
    child->m_resolvedLayout.reset();
    m_children << child;
    child->m_parent = this;
}

void InstanceNode::insertChild(int row, InstanceNode* child)
{
    if (!canAdopt(child))
        throw std::invalid_argument("InstanceNode child must be unparented and acyclic.");
    if (row < 0)
        row = 0;
    if (row > m_children.size())
        row = m_children.size();
    invalidateResolvedLayout();
    child->m_resolvedLayout.reset();
    m_children.insert(row, child);
    child->m_parent = this;
}

void InstanceNode::replaceChild(int row, InstanceNode* child)
{
    if (row < 0 || row >= m_children.size())
        throw std::out_of_range("InstanceNode child replacement index is invalid.");
    if (m_children[row] == child)
        return;
    if (!canAdopt(child))
        throw std::invalid_argument("InstanceNode child must be unparented and acyclic.");
    invalidateResolvedLayout();
    child->m_resolvedLayout.reset();
    std::unique_ptr<InstanceNode> replaced(m_children[row]);
    m_children[row] = child;
    child->m_parent = this;
    if (replaced)
        replaced->m_parent = nullptr;
}

InstanceNode* InstanceNode::takeChildAt(int row)
{
    if (row < 0 || row >= m_children.size())
        return nullptr;
    invalidateResolvedLayout();
    InstanceNode* child = m_children.takeAt(row);
    if (child) child->m_resolvedLayout.reset();
    if (child)
        child->m_parent = nullptr;
    return child;
}

bool InstanceNode::operator==(const InstanceNode& other)
{
    if (m_node != other.m_node) return false;

    // Root-safe comparison
    if (m_parent == nullptr && other.m_parent == nullptr) return true;
    if (m_parent == nullptr || other.m_parent == nullptr) return false;

    return m_parent->m_node == other.m_parent->m_node;
}

QString InstanceNode::getURL() const
{
    QString url;
    if (m_parent) url = m_parent->getURL();
    return url + "/" + m_node->getName().getString();
}

void InstanceNode::Print(int level) const
{
    for (int i = 0; i < level; ++i)
        std::cout << " ";

    std::cout << m_node->getTypeId().getName().getString()
              << " has " << m_children.size()
              << " children " << std::endl;

    for (InstanceNode* child : m_children)
        child->Print(level + 1); // was level++
}

// One shape-leaf intersection, with no recursive scene-tree traversal.
// Preserve the established transform, distance, profile and normal math;
// SceneBvh alone selects the nearest shape occurrence.
bool InstanceNode::intersectShape(const Ray& rayIn, Intersection& best) const
{
    if (!m_node || m_node->getTypeId() != TShapeKit::getClassTypeId())
        return false;
    auto* kit = static_cast<TShapeKit*>(m_node);
    auto* material = static_cast<MaterialRT*>(kit->materialRT.getValue());
    if (!material || material->getTypeId() == MaterialTransparent::getClassTypeId())
        return false;
    if (!intersectGeometry(rayIn, best))
        return false;
    best.material = material;
    return true;
}

bool InstanceNode::intersectGeometry(const Ray& rayIn, Intersection& best) const
{
    if (!m_node || m_node->getTypeId() != TShapeKit::getClassTypeId())
        return false;

    auto* kit = static_cast<TShapeKit*>(m_node);
    auto* shape = static_cast<ShapeRT*>(kit->shapeRT.getValue());
    if (!shape)
        return false;
    auto* profile = static_cast<ProfileRT*>(kit->profileRT.getValue());
    const auto preparedShape = shape->prepareShape();
    if (!preparedShape)
        return false;
    const auto preparedProfile = profile ? profile->prepareProfile() : nullptr;
    return intersectPreparedGeometry(rayIn, best, *preparedShape, preparedProfile.get());
}

bool InstanceNode::intersectPreparedGeometry(const Ray& rayIn, Intersection& best,
    const SurfaceGeometry& shape, const ProfileGeometry* profile) const
{
    PreparedIntersection numerical;
    numerical.distance = best.distance;
    if (!intersectSurfaceGeometry(m_box, m_transform, rayIn, numerical, shape, profile))
        return false;

    best.instance = const_cast<InstanceNode*>(this);
    best.material = nullptr;
    best.preparedMaterial = nullptr;
    best.geometry = numerical.geometry;
    best.distance = numerical.distance;
    return true;
}

MaterialInteraction InstanceNode::sampleMaterial(
    const Ray& rayIn, const Intersection& nearest, Random& random, Ray& outgoing)
{
    // Nonvirtual contract enforces one validated shared surface-roulette draw.
    return nearest.material->interact(rayIn, nearest.geometry, random, outgoing);
}

void InstanceNode::extendBoxForLight(SbBox3f* extendedBox)
{
    SoGetBoundingBoxAction* action = new SoGetBoundingBoxAction(SbViewportRegion());
    getNode()->getBoundingBox(action);
    SbBox3f box = action->getXfBoundingBox().project();
    delete action;
    extendedBox->extendBy(box);
}

/**
 * Set node world to object transform to \a nodeTransform .
 */
void InstanceNode::updateTree(const Transform& tParent)
{
    invalidateResolvedLayout();
    SceneLayoutAdapter adapter(this, SceneLayoutAdapter::Placement::ResolveLocal);
    adapter.resolveAndProject(tParent);
}

// -----------------------------------------------------------------------------
// QDataStream operators
// NOTE: operator>> must take a NON-CONST reference.
// Also ensure your InstanceNode.h declares these with the same signatures.
// -----------------------------------------------------------------------------

QDataStream& operator<<(QDataStream& s, const InstanceNode& node)
{
    // Minimal serialization placeholder.
    // Replace with whatever you actually want to serialize.
    s << node.getURL();
    return s;
}

QDataStream& operator>>(QDataStream& s, InstanceNode& node)
{
    // Minimal deserialization placeholder.
    // This exists mainly so the symbol is available to the linker.
    QString dummy;
    s >> dummy;
    Q_UNUSED(node);
    return s;
}
