#include "TSceneKit.h"

#include <Inventor/nodes/SoTransform.h>
#include <Inventor/nodes/SoGroup.h>


#include "libraries/math/gcf.h"
#include "libraries/math/3D/Transform.h"
#include "libraries/math/3D/vec3d.h"

#include "kernel/trackers/TrackerKit.h"
#include "kernel/air/AirTransmission.h"
#include "kernel/sun/SunShapePillbox.h"
#include "kernel/sun/SunKit.h"
#include "kernel/sun/SunPosition.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/scene/TArrayKit.h"
#include "WorldKit.h"
#include "LocationNode.h"

SO_KIT_SOURCE(TSceneKit)


void TSceneKit::initClass()
{
    SO_KIT_INIT_CLASS(TSceneKit, SoSceneKit, "SceneKit");

    WorldKit::initClass();

    TSeparatorKit::initClass();
    TShapeKit::initClass();
    TArrayKit::initClass();
}

#include <Inventor/nodes/SoSphere.h>
#include <Inventor/nodekits/SoCameraKit.h>
TSceneKit::TSceneKit()
{
    SO_KIT_CONSTRUCTOR(TSceneKit);
    isBuiltIn = TRUE;

    SO_NODE_ADD_FIELD(version, ("") );
    version.setValue("2020");

    SO_KIT_ADD_CATALOG_ENTRY(world, WorldKit, FALSE, this, "", TRUE);

    SO_KIT_ADD_CATALOG_ENTRY(group, TSeparatorKit, FALSE, topSeparator, "", TRUE); // topsep important
//    SO_KIT_CHANGE_ENTRY_TYPE(childList, SoGroup, SoGroup);

    SO_KIT_INIT_INSTANCE();

    setSearchingChildren(true); // for lightList[0]

//    LocationNode* loc = (LocationNode*) getPart("world.location", true);
//    loc->name = "unknown";

    TSeparatorKit* nodeLayout = (TSeparatorKit*) getPart("group", true);
//    nodeLayout->setCulling(false);
    nodeLayout->setName("Node");

//    setPart("cameraList[0]", new SoCameraKit);
//    setCameraNumber(0);
}

TSeparatorKit* TSceneKit::getLayout()
{
    return (TSeparatorKit*) getPart("group", false);
}

void TSceneKit::ensureTrackersCurrent()
{
    auto* sp = static_cast<SunPosition*>(getPart("world.sun.position", false));
    auto* layout = getLayout();
    if (!sp || !layout || !sp->trackable.getValue()) {
        m_trackingCurrent = false;
        return;
    }
    if (m_trackingCurrent && m_trackedRevision == layout->getNodeId() &&
        m_trackedAzimuth == sp->azimuth.getValue() &&
        m_trackedElevation == sp->elevation.getValue())
        return;
    updateTrackers();
}

void TSceneKit::updateTrackers()
{
    m_trackingCurrent = false;
    auto* sp = static_cast<SunPosition*>(getPart("world.sun.position", false));
    auto* layout = getLayout();
    if (!sp || !layout || !sp->trackable.getValue()) return;
    const double azimuth = sp->azimuth.getValue();
    const double elevation = sp->elevation.getValue();
    updateTrackers(layout, Transform::Identity, sp->getSunVector());
    m_trackedRevision = layout->getNodeId();
    m_trackedAzimuth = azimuth;
    m_trackedElevation = elevation;
    m_trackingCurrent = true;
}

void TSceneKit::updateParents(TSeparatorKit* parent)
{
    if (!parent) {
        // Explicit parent rebinding may follow load, copy or structural edit.
        m_trackingCurrent = false;
        parent = getLayout();
    }

    SoGroup* nodes = (SoGroup*) parent->getPart("group", false);
    if (!nodes) return;
    for (int n = 0; n < nodes->getNumChildren(); ++n)
    {
        SoNode* node = nodes->getChild(n);
        if (TSeparatorKit* child = dynamic_cast<TSeparatorKit*>(node))
            updateParents(child);
        else if (TrackerKit* tracker = dynamic_cast<TrackerKit*>(node)) {
            tracker->m_parent = parent;
//            return;
        }
    }
}

TSceneKit::~TSceneKit()
{

}

/*!
 * Updates all trackers transform for the current sun angles.
 */
void TSceneKit::updateTrackers(TSeparatorKit* parent, Transform toGlobal, const vec3d& vSun)
{
    SunPosition* sp = (SunPosition*) getPart("world.sun.position", false);
    if (!sp->trackable.getValue()) return;

    TTransform* tParent = (TTransform*) parent->getPart("transform", true);
    Transform t = toGlobal*tgf::makeTransform(tParent);

    SoGroup* nodes = (SoGroup*) parent->getPart("group", false);
    if (!nodes) return;

    for (int n = 0; n < nodes->getNumChildren(); ++n)
    {
        SoNode* node = nodes->getChild(n);
        if (TSeparatorKit* child = dynamic_cast<TSeparatorKit*>(node))
            updateTrackers(child, t, vSun);
        else if (TrackerKit* tracker = dynamic_cast<TrackerKit*>(node)) {
            tracker->update(parent, t, vSun);
//            return;  // for multitrackers
        }
    }
}

