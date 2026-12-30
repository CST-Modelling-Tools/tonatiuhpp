#include "ScientificLayout.h"

#include <stdexcept>
#include <utility>

// Nodes are in parent-before-child order. A resource may be shared; an
// occurrence may not have multiple parents. Reject malformed trees before
// traversing them, including unreachable nodes and cycles.
ScientificLayout::ScientificLayout(std::vector<Node> nodes): m_nodes(std::move(nodes))
{
    if (m_nodes.empty())
        throw std::invalid_argument("Scientific layout requires a root.");
    std::vector<bool> seen(m_nodes.size(), false);
    seen[0] = true;
    for (std::size_t i = 0; i < m_nodes.size(); ++i) {
        if (!seen[i])
            throw std::invalid_argument("Scientific layout contains an unreachable occurrence.");
        for (auto child : m_nodes[i].children) {
            if (child <= i || child >= m_nodes.size() || seen[child])
                throw std::invalid_argument("Scientific layout requires distinct acyclic occurrences.");
            seen[child] = true;
        }
    }
}

void ScientificLayout::resolvePlacements(const Transform& parent)
{
    resolve(0, parent);
}

void ScientificLayout::resolve(std::size_t index, const Transform& parent)
{
    Node& n = m_nodes[index];
    if (n.kind == Kind::Group) {
        // Preserve the original multiplication even for an identity local
        // transform; avoiding it could change floating-point evaluation.
        n.worldTransform = parent * n.localTransform.value();
        Box3D box;
        for (auto child : n.children) {
            resolve(child, n.worldTransform);
            box.expand(m_nodes[child].worldBox);
        }
        n.worldBox = box;
    } else if (n.kind == Kind::Surface) {
        n.worldTransform = n.localTransform ? parent * *n.localTransform : parent;
        n.worldBox = n.worldTransform(n.localBox);
    }
    // Non-scientific nodes retain their pre-existing bounds and placement.
}

bool ScientificLayout::collectAperture(const QStringList& disabledPaths,
                                      const Transform& worldToSun,
                                      QVector<ApertureSurface>& surfaces) const
{
    surfaces.clear();
    return aperture(0, disabledPaths, worldToSun, surfaces);
}

bool ScientificLayout::aperture(std::size_t index, const QStringList& disabledPaths,
                                const Transform& worldToSun,
                                QVector<ApertureSurface>& surfaces) const
{
    const Node& n = m_nodes[index];
    if (disabledPaths.contains(n.path)) return false;
    if (n.kind == Kind::Surface) {
        if (n.apertureEligible)
            surfaces.append(ApertureSurface{n.localBox, worldToSun*n.worldTransform});
        return true;
    }
    bool selected = false;
    if (n.kind == Kind::Group) {
        for (auto child : n.children)
            if (aperture(child, disabledPaths, worldToSun, surfaces))
                selected = true;
    }
    return selected;
}

std::vector<std::size_t> ScientificLayout::traceLeaves() const
{
    std::vector<std::size_t> leaves;
    if (!collect(0, leaves))
        throw std::domain_error("Scene BVH requires finite, conservative world-space bounds.");
    return leaves;
}

bool ScientificLayout::collect(std::size_t index, std::vector<std::size_t>& leaves) const
{
    const Node& n = m_nodes[index];
    if (!n.valid) return false;
    const auto previous = leaves.size();
    if (n.children.size() == 1) {
        if (!collect(n.children.front(), leaves)) return false;
    } else if (n.kind == Kind::Surface && n.traceableType) {
        if (!isFinitePreparedBox(n.worldBox)) return false;
        leaves.push_back(index);
        return true;
    } else if (n.kind == Kind::Group && n.traceableType) {
        for (auto child : n.children)
            if (!collect(child, leaves)) return false;
    } else {
        return true;
    }
    for (auto i = previous; i < leaves.size(); ++i)
        if (!preparedBoxContains(n.worldBox, m_nodes[leaves[i]].worldBox))
            return false;
    return true;
}

void ScientificLayout::setPlacement(std::size_t index, std::optional<Transform> placement)
{
    Node& n = m_nodes.at(index);
    if (n.kind == Kind::Other || (n.kind == Kind::Group && !placement) ||
        (placement && (!placement->getMatrix() || !placement->inversed().getMatrix())))
        throw std::invalid_argument("Invalid scientific occurrence placement.");
    if (placement) {
        placement = placement->detached();
    }
    n.localTransform = std::move(placement);
}

void ScientificLayout::setSurface(std::size_t index,
        std::shared_ptr<const OpticalMaterial> material,
        std::shared_ptr<const SurfaceGeometry> shape,
        std::shared_ptr<const ProfileGeometry> profile)
{
    Node& n = m_nodes.at(index);
    if (n.kind != Kind::Surface || !shape || !profile)
        throw std::invalid_argument("Scientific surface requires shape and profile resources.");
    const Box3D box = shape->getBox(profile.get());
    if (!isFinitePreparedBox(box))
        throw std::domain_error("Scientific surface has invalid local bounds.");
    n.localBox = box;
    n.apertureEligible = true;
    setOptics(index, std::move(material), std::move(shape), std::move(profile));
}

void ScientificLayout::setOptics(std::size_t index,
        std::shared_ptr<const OpticalMaterial> material,
        std::shared_ptr<const SurfaceGeometry> shape,
        std::shared_ptr<const ProfileGeometry> profile)
{
    Node& n = m_nodes.at(index);
    n.material = std::move(material);
    n.shape = std::move(shape);
    n.profile = std::move(profile);
}

std::unique_ptr<PreparedScene> ScientificLayout::prepareScene() const
{
    const auto leaves = traceLeaves();
    std::vector<PreparedSurface> surfaces;
    surfaces.reserve(leaves.size());
    for (auto index : leaves) {
        const Node& n = m_nodes[index];
        surfaces.push_back(PreparedSurface{surfaces.size()+2, n.worldBox,
                        n.worldTransform, n.material, n.shape, n.profile});
    }
    return std::make_unique<PreparedScene>(bounds(), std::move(surfaces));
}
