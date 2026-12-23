#include "SceneTreeModel.h"
#include "libraries/ConstructionTiming.h"

#include <QIcon>
#include <memory>
#include <QMessageBox>

#include <Inventor/actions/SoGetBoundingBoxAction.h>
#include <Inventor/actions/SoSearchAction.h>
#include <Inventor/lists/SoPathList.h>
#include <Inventor/nodekits/SoBaseKit.h>
#include <Inventor/nodekits/SoNodeKitListPart.h>
#include <Inventor/nodekits/SoSceneKit.h>
#include <Inventor/nodes/SoSelection.h>
#include <Inventor/nodes/SoMaterial.h>

#include "application/view/GraphicRoot.h"
#include "core/SceneInstanceBuilder.h"
#include "kernel/profiles/ProfileRT.h"
#include "kernel/material/MaterialRT.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/scene/TSceneKit.h"
#include "kernel/trackers/TrackerKit.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/scene/TArrayKit.h"
#include "kernel/scene/WorldKit.h"
#include "kernel/scene/LocationNode.h"
#include "kernel/scene/TerrainKit.h"
#include "kernel/shape/ShapeRT.h"
#include "kernel/air/AirKit.h"
#include "kernel/sun/SunKit.h"
#include "kernel/sun/SunKit.h"
#include "kernel/trackers/TrackerKit.h"
#include "libraries/math/gcf.h"
#include "tree/SoPathVariant.h"
#include "main/Document.h"


SceneTreeModel::SceneTreeModel(QObject* parent):
    QAbstractItemModel(parent),
    m_nodeRoot(0),
    m_nodeScene(0),
    m_instanceScene(0),
    m_instanceLayout(0)
{

}

SceneTreeModel::~SceneTreeModel()
{
    clearInstanceTree();
}

/*!
 * Clears the model scene
 *
 * Clears nodes from the model.
 */
void SceneTreeModel::clear()
{
    if (!m_instanceScene && m_mapCoinQt.empty() && m_instances.isEmpty()) return;

    beginResetModel();
    clearInstanceTree();
    endResetModel();
}

void SceneTreeModel::clearInstanceTree()
{
    deleteInstanceTree(m_instanceScene);

    delete m_instanceScene;
    m_instanceScene = 0;
    m_instanceLayout = 0;
    m_nodeRoot = 0;
    m_nodeScene = 0;
    m_mapCoinQt.clear();
    m_instances.clear();
}

/*!
 * Sets the model scene to the given \a coinScene.
 *
 * Creates nodes for the model to the scene subnodes.
 */
void SceneTreeModel::setDocument(Document* document)
{
    beginResetModel();

    clearInstanceTree();
    if (!document || !document->getSceneKit())
    {
        endResetModel();
        return;
    }

    m_nodeRoot = document->getSceneKit()->m_graphicRoot->getRoot();
    m_nodeScene = document->getSceneKit();

    // Both GUI and headless use the same canonical instance construction.
    SceneInstanceTree tree = SceneInstanceBuilder::build(m_nodeScene);
    m_instanceScene = tree.sceneRoot.release();
    m_instanceLayout = tree.layoutRoot;
    TONATIUHPP_CONSTRUCTION_SCOPE(registerTiming, "symbolic_tree_register");
    registerInstanceSubtree(m_instanceScene);
    TONATIUHPP_CONSTRUCTION_END(registerTiming);

    endResetModel();
}

void SceneTreeModel::registerInstanceSubtree(InstanceNode* instance)
{
    if (!instance) return;

    // GUI-only lookup/index bookkeeping; never construct scene instances here.
    m_mapCoinQt[instance->getNode()].append(instance);
    m_instances.insert(instance);
    for (InstanceNode* child : instance->children())
        registerInstanceSubtree(child);
}

void SceneTreeModel::deleteInstanceTree(InstanceNode* instance)
{
    if (!instance) return;

    // Children are detached before deletion; the owning parent may never
    // retain a dangling pointer, even while descendant indexes are removed.
    while (instance->childCount() > 0)
    {
        std::unique_ptr<InstanceNode> child(instance->takeChildAt(instance->childCount() - 1));
        if (child)
            deleteInstanceTree(child.get());
    }

    std::map<SoNode*, QList<InstanceNode*> >::iterator it = m_mapCoinQt.find(instance->getNode());
    if (it != m_mapCoinQt.end())
    {
        QList<InstanceNode*>& instanceList = it->second;
        int q = instanceList.indexOf(instance);
        if (q >= 0) instanceList.removeAt(q);
        if (instanceList.isEmpty()) m_mapCoinQt.erase(it);
    }

    if (InstanceNode* instanceParent = instance->getParent())
    {
        const int row = instanceParent->indexOfChild(instance);
        if (row >= 0)
            instanceParent->takeChildAt(row);
    }
    m_instances.remove(instance);
}

QModelIndex SceneTreeModel::index(int row, int column, const QModelIndex& parent) const
{
    if (column != 0 || row < 0) return QModelIndex();

    InstanceNode* instance = getInstance(parent);
    if (!instance) return QModelIndex();
    if (row >= instance->childCount()) return QModelIndex();

    InstanceNode* child = instance->childAt(row);
    if (!containsInstance(child)) return QModelIndex();
    if (child->getParent() != instance) return QModelIndex();

    return createIndex(row, column, child);
}

int SceneTreeModel::rowCount(const QModelIndex& index) const
{
    if (index.isValid() && index.column() != 0) return 0;

    InstanceNode* instance = getInstance(index);
    return instance ? instance->childCount() : 0;
}

int SceneTreeModel::columnCount(const QModelIndex& /*index*/) const
{
    return 1;
}

QModelIndex SceneTreeModel::parent(const QModelIndex& index) const
{
    TONATIUHPP_CONSTRUCTION_BATCH(parentTiming, "scene_tree_parent");
    if (!index.isValid() || index.model() != this || index.column() != 0) return QModelIndex();

    InstanceNode* instance = getInstance(index);
    if (!instance) return QModelIndex();

    InstanceNode* instanceParent = instance->getParent();
    if (!instanceParent) return QModelIndex();
    if (!containsInstance(instanceParent)) return QModelIndex();
    // Current model indexes already carry the row. Validate it in constant
    // time before searching siblings; retain the identity-based fallback for
    // a live instance whose row has changed after a layout notification.
    const int childRow = index.row();
    if ((childRow < 0 || childRow >= instanceParent->childCount()
         || instanceParent->childAt(childRow) != instance)
        && instanceParent->indexOfChild(instance) < 0)
        return QModelIndex();

    InstanceNode* instanceGrandparent = instanceParent->getParent();
    if (!instanceGrandparent) return QModelIndex();
    if (!containsInstance(instanceGrandparent)) return QModelIndex();

    int row = instanceGrandparent->indexOfChild(instanceParent);
    if (row < 0) return QModelIndex();

    return createIndex(row, 0, instanceParent);
}

QVariant SceneTreeModel::data(const QModelIndex& index, int role) const
{
    if (role != Qt::DisplayRole && role != Qt::UserRole && role != Qt::DecorationRole) return QVariant();
    if (!index.isValid() || index.model() != this || index.column() != 0) return QVariant();

    InstanceNode* instance = getInstance(index);
    if (!instance) return QVariant();

    SoNode* node = instance->getNode();
    if (!node) return QVariant();

    if (role == Qt::DisplayRole)
    {
        TONATIUHPP_CONSTRUCTION_BATCH(displayTiming, "scene_tree_display");
        QString name;
        if (node->getName() == SbName())
            name = node->getTypeId().getName().getString();
        else
            name = node->getName().getString();

        // The suffix describes occurrences in the symbolic layout tree.
        // Registration/removal already maintain this index, including every
        // occurrence below a shared ancestor. Do not traverse the Coin
        // graph (or count non-symbolic graphical references) during painting.
        const auto occurrences = m_mapCoinQt.find(node);
        const auto count = occurrences == m_mapCoinQt.end()
            ? 0 : occurrences->second.size();
        if (count > 1)
            name = QString("%1 [%2]").arg(name).arg(count);

        return name;
    }
    if (role == Qt::UserRole)
    {
        SoNodeKitPath* path = pathFromIndex(index);
        SoPathVariant pathWrapper(path);
        return QVariant::fromValue(pathWrapper);
    }
    if (role == Qt::DecorationRole)
    {
        SoType type = node->getTypeId();
        if (type.isDerivedFrom(TSeparatorKit::getClassTypeId()))
        {
            return QIcon(":/images/scene/nodeGroup.png");
        }
        else if (type.isDerivedFrom(TShapeKit::getClassTypeId()))
        {
            return QIcon(":/images/scene/nodeShape.png");
        }
        else if (type.isDerivedFrom(TrackerKit::getClassTypeId()))
        {
            return QIcon(":/images/scene/nodeTracker.png");
        }
        else if (type.isDerivedFrom(TArrayKit::getClassTypeId()))
        {
            return QIcon(":/images/scene/nodeArray.png");
        }

        //        else if (type.isDerivedFrom(ShapeRT::getClassTypeId()))
//        {
//            ShapeRT* shape = static_cast<ShapeRT*>(node);
//            return QIcon(shape->getTypeIcon());
//        }
    }

    return QVariant();
}

QVariant SceneTreeModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Horizontal) {
        if (role == Qt::DisplayRole) {
            if (section == 0) return "Node";
        }
    }
    return QVariant();
}

Qt::ItemFlags SceneTreeModel::flags(const QModelIndex& index) const
{
    Qt::ItemFlags defaultFlags = QAbstractItemModel::flags(index);
    if (!index.isValid()) return defaultFlags;
    if (index.column() > 0) return defaultFlags;
    return Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled | Qt::ItemIsEditable | defaultFlags;
}

Qt::DropActions SceneTreeModel::supportedDropActions() const
{
    return Qt::CopyAction | Qt::MoveAction;
}

Qt::DropActions SceneTreeModel::supportedDragActions() const
{
    return Qt::CopyAction | Qt::MoveAction;
}

InstanceNode* SceneTreeModel::getInstance(const QModelIndex& index) const
{
    if (!index.isValid())
        return containsInstance(m_instanceScene) ? m_instanceScene : 0;
    if (index.model() != this) return 0;

    InstanceNode* instance = (InstanceNode*) index.internalPointer();
    return containsInstance(instance) ? instance : 0;
}

bool SceneTreeModel::containsInstance(InstanceNode* instance) const
{
    return instance && m_instances.contains(instance);
}

bool SceneTreeModel::setNodeName(SoNode* node, QString name)
{
    if (!node)
        return false;
    SbName sbname(name.toStdString().c_str());

    // Undo may refer to a pinned Coin node with no current scene instances.
    // Never dereference a stale model instance or mutate the map on lookup.
    const auto it = m_mapCoinQt.find(node);
    if (it != m_mapCoinQt.end()) {
        for (InstanceNode* instance : it->second) {
            if (!containsInstance(instance))
                continue;
            InstanceNode* parent = instance->getParent();
            if (!parent)
                continue;
            for (InstanceNode* sibling : parent->children()) {
                if (sibling == instance || !containsInstance(sibling))
                    continue;
                SoNode* siblingNode = sibling->getNode();
                if (siblingNode && siblingNode->getName() == sbname)
                    return false;
            }
        }
    }
    node->setName(sbname);
    emit layoutChanged();
    return true;
}

bool SceneTreeModel::setNodeNameUnique(SoNode* node, QString name)
{
    QString nameU = name;
    int count = 0;
    while (!setNodeName(node, nameU))
        nameU = name + "_" + QString::number(++count);
    return true;
}

/**
 * Returns the index of item with the \a nodeUrl.
 *
 * If \a nodeUrl is not a valid node url, the function returns root node index.
 *
 *
 * \sa IndexFromNodeUrl, NodeFromIndex, PathFromIndex.
**/
QModelIndex SceneTreeModel::indexFromUrl(QString url) const
{
    QStringList path = url.split("/", Qt::SkipEmptyParts);

    if (path.size() == 0) return QModelIndex();

    QString nodeName = path.last();
    path.removeLast();
    QString parentURL = QString("//") + path.join("/");
    QModelIndex parentIndex = indexFromUrl(parentURL);
    InstanceNode* instanceParent = getInstance(parentIndex);
    if (!instanceParent) return QModelIndex();

    int row = 0;
    for (InstanceNode* child : instanceParent->children())
    {
        if (containsInstance(child) && child->getNode()
            && child->getNode()->getName() == nodeName.toStdString().c_str())
        {
            return index(row, 0, parentIndex);
        }
        row++;
    }

    return QModelIndex();
}

/**
 * Returns the index of item with the \a coinNodePath.
 *
 * If \a coinNodePath is not a valid node path, the function returns root node index.
 *
 *
 * \sa IndexFromNodeUrl, NodeFromIndex, PathFromIndex.
**/
#include <QDebug>
QModelIndex SceneTreeModel::indexFromPath(const SoNodeKitPath& path) const
{
    if (!m_instanceScene) return QModelIndex();

//    qDebug() << "asd";
//    for (int q = 0; q < path.getLength(); q++)
//    {
//        qDebug() << path.getNodeFromTail(q)->getName().getString() << "/";
//    }
//    qDebug() <<"fin";

    SoBaseKit* coinNode = static_cast<SoBaseKit*>(path.getTail());
    if (!coinNode) gcf::SevereError("IndexFromPath Null coinNode.");

    if (path.getLength() <= 1) return QModelIndex();
    int temp = 1;
    SoBaseKit* coinParent = static_cast<SoBaseKit*>(path.getNodeFromTail(temp));
    if (!coinParent) return QModelIndex();
//        gcf::SevereError("IndexFromPath Null coinParent.");

    if (coinParent->getTypeId().isDerivedFrom(SoSceneKit::getClassTypeId()))
    {
        int row = 0;
        for (InstanceNode* child : m_instanceScene->children())
        {
            if (containsInstance(child) && child->getNode() == coinNode)
                return index(row, 0);
            row++;
        }
        return QModelIndex();
    }


    while (coinParent->getTypeId().isDerivedFrom(SoShapeKit::getClassTypeId()))
    {
        coinNode = coinParent;
        coinParent = (SoBaseKit*) path.getNodeFromTail(++temp);
        if (!coinParent) return QModelIndex();
    }
    if (coinParent->getTypeId().isDerivedFrom(TShapeKit::getClassTypeId())
        || coinParent->getTypeId().isDerivedFrom(TrackerKit::getClassTypeId()))
    {
        coinNode = coinParent;
        coinParent = (SoBaseKit*) path.getNodeFromTail(++temp);
        if (!coinParent) return QModelIndex();
        if (coinParent->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId()))
        {
            coinNode = coinParent;
            coinParent = (SoBaseKit*) path.getNodeFromTail(++temp);
            if (!coinParent) return QModelIndex();
        }
    }

    SoGroup* coinPartList = static_cast<SoGroup*>(coinParent->getPart("group", true));
    if (!coinPartList)
        return QModelIndex(); // todo
//        gcf::SevereError("IndexFromPath Null coinPartList.");
    int row = coinPartList->findChild(coinNode);

    SoNodeKitPath* pathParent = static_cast<SoNodeKitPath*>(path.copy());
    pathParent->ref();
    pathParent->truncate(pathParent->getLength() - temp);
    QModelIndex indexParent = indexFromPath(*pathParent);
    pathParent->unref();
    return index(row, 0, indexParent);
}

SoNodeKitPath* SceneTreeModel::pathFromIndex(const QModelIndex& index) const
{
    InstanceNode* instance = getInstance(index);
    if (!instance || !m_nodeRoot) return 0;

    // search for kits only
    SoNode* node = instance->getNode();
    if (!node) return 0;

    if (!node->getTypeId().isDerivedFrom(SoBaseKit::getClassTypeId()))
    {
        QModelIndex parentIndex = parent(index);
        if (!parentIndex.isValid()) return 0;
        return pathFromIndex(parentIndex);
    }

    // Shared Coin nodes can occur in several scene branches. Resolve the
    // selected occurrence, not merely the first path to the node.
    const auto occurrences = m_mapCoinQt.find(node);
    const bool shared = occurrences != m_mapCoinQt.end() && occurrences->second.size() > 1;
    SoSearchAction action;
    action.setNode(node);
    action.setInterest(shared ? SoSearchAction::ALL : SoSearchAction::FIRST);
    action.apply(m_nodeRoot);

    SoNodeKitPath* path = nullptr;
    if (shared) {
        const SoPathList& paths = action.getPaths();
        for (int i = 0; i < paths.getLength(); ++i) {
            auto* candidate = static_cast<SoNodeKitPath*>(paths[i]);
            if (indexFromPath(*candidate) == index) {
                path = candidate;
                break;
            }
        }
    } else {
        path = static_cast<SoNodeKitPath*>(action.getPath());
    }
    if (!path) return 0;
    path->ref(); // otherwise destroyed with action

    //
//    SoNodeList nodeList;
//    InstanceNode* instance = getInstance(index);
//    while (instance->getParent())
//    {
//        nodeList.append(instance->getNode());
//        instance = instance->getParent();
//    }

//    for (int i = nodeList.getLength() - 1; i >= 0; --i)
//    {
//        SoBaseKit* coinNode = static_cast<SoBaseKit*>(nodeList[i]);
//        if (coinNode) path->append(coinNode);
//    }

    return path; // make unref later
}

bool SceneTreeModel::hasChild(SoType type, SoBaseKit* parent)
{
    TSeparatorKit* kit = dynamic_cast<TSeparatorKit*>(parent);
    if (!kit) return false;

    SoGroup* group = (SoGroup*) parent->getPart("group", true);
    for (int n = 0; n < group->getNumChildren(); ++n)
        if (group->getChild(n)->getTypeId() == type)  return true;
    return false;
}

int SceneTreeModel::insertCoinNode(SoNode* node, SoBaseKit* parent)
{
    TONATIUHPP_CONSTRUCTION_SCOPE(insertTiming, "gui_model_insert");
    int row = -1;
    if (dynamic_cast<TSeparatorKit*>(parent))
    {
            SoGroup* group = (SoGroup*) parent->getPart("group", true);
            row = group->getNumChildren();

//            if (SoBaseKit* kit = dynamic_cast<SoBaseKit*>(node))
//            {
//                kit->setSearchingChildren(true);
                group->addChild(node);
//            }
    }

    for (InstanceNode* instanceParent : m_mapCoinQt[parent])
    {
        TONATIUHPP_CONSTRUCTION_SCOPE(buildTiming, "gui_instance_subtree_insert");
        InstanceNode* instance = SceneInstanceBuilder::insertSubtree(instanceParent, node, row);
        TONATIUHPP_CONSTRUCTION_END(buildTiming);
        TONATIUHPP_CONSTRUCTION_SCOPE(registerTiming, "symbolic_subtree_register");
        registerInstanceSubtree(instance);
        TONATIUHPP_CONSTRUCTION_END(registerTiming);
    }

    TONATIUHPP_CONSTRUCTION_SCOPE(notifyTiming, "gui_layout_notification");
    emit layoutChanged();
    TONATIUHPP_CONSTRUCTION_END(notifyTiming);
    return row;
}

void SceneTreeModel::removeCoinNode(int row, SoBaseKit* parent)
{
    if (parent->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId()))
    {
         if (SoGroup* parts = (SoGroup*) parent->getPart("group", false))
            parts->removeChild(row);
    }

    for (InstanceNode* instanceParent : m_mapCoinQt[parent])
    {
        InstanceNode* instance = instanceParent->childAt(row);
        if (!instance) continue;
        deleteInstanceTree(instance);
        delete instance;
    }

    emit layoutChanged();
}

/**
 * Cuts the \a row child from \a coinParent node.
 *
 * Returns whether the cut is successfully done.
**/
bool SceneTreeModel::Cut(SoBaseKit* parent, int row, SoNode* expectedNode)
{
    if (!parent || row < 0)
        return false;

    const auto itParent = m_mapCoinQt.find(parent);
    if (itParent == m_mapCoinQt.end() || itParent->second.isEmpty())
        return false;
    const QList<InstanceNode*> parents = itParent->second;
    InstanceNode* primary = parents.first();
    if (!primary || !primary->getParent() || row >= primary->childCount())
        return false;

    InstanceNode* selected = primary->childAt(row);
    SoNode* node = selected ? selected->getNode() : nullptr;
    if (!node || (expectedNode && node != expectedNode))
        return false;
    // A Coin node may have several InstanceNode occurrences when shared.
    // Check every occurrence before changing either the Coin or Qt tree.
    for (InstanceNode* parentInstance : parents)
        if (!parentInstance || row >= parentInstance->childCount()
            || !parentInstance->childAt(row)
            || parentInstance->childAt(row)->getNode() != node)
            return false;

    const auto itNode = m_mapCoinQt.find(node);
    if (itNode == m_mapCoinQt.end() || itNode->second.isEmpty())
        return false;
    const QList<InstanceNode*> matchingInstances = itNode->second;

    SoGroup* childList = nullptr;
    if (node->getTypeId().isDerivedFrom(SoBaseKit::getClassTypeId())
        && parent->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId()))
    {
        childList = static_cast<SoGroup*>(parent->getPart("group", false));
        if (!childList || row >= childList->getNumChildren() || childList->getChild(row) != node)
            return false;
    }

    const int parentRow = primary->getParent()->indexOfChild(primary);
    if (parentRow < 0)
        return false;
    const QModelIndex indexParent = createIndex(parentRow, 0, primary);
    beginRemoveRows(indexParent, row, row);
    if (childList)
        childList->removeChild(row);

    if (matchingInstances.size() == 1)
    {
        InstanceNode* instance = matchingInstances.first();
        deleteInstanceTree(instance);
        delete instance;
    }
    else
    {
        for (InstanceNode* parentInstance : parents)
        {
            InstanceNode* instance = parentInstance->childAt(row);
            if (!instance) continue;
            deleteInstanceTree(instance);
            delete instance;
        }
    }

    endRemoveRows();
    emit layoutChanged();
    return true;
}

bool SceneTreeModel::Paste(SoBaseKit* parent, SoNode* node, int row,
                          bool isShared, SoNode** insertedNode)
{
    if (insertedNode) *insertedNode = nullptr;
    if (!parent || !node) return false;
    const auto parentIt = m_mapCoinQt.find(parent);
    if (parentIt == m_mapCoinQt.end() || parentIt->second.isEmpty())
        return false;
    SoNode* child;
    if (isShared)
        child = node;
    else
        child = node->copy(true);
    if (!child) return false;

    if (child->getTypeId().isDerivedFrom(SoBaseKit::getClassTypeId()))
    { // for TSeparatorKit, TrackerKit, TShapeKit
        SoGroup* parts = (SoGroup*) parent->getPart("group", true);
        parts->insertChild(child, row);
    }

    for (InstanceNode* instanceParent : m_mapCoinQt[parent])
    {
        InstanceNode* instance = SceneInstanceBuilder::insertSubtree(instanceParent, child, row);
        registerInstanceSubtree(instance);
    }

    if (insertedNode) *insertedNode = child;
    emit layoutChanged();
    return true;
}

void SceneTreeModel::UpdateSceneModel()
{
    emit layoutChanged();
}
