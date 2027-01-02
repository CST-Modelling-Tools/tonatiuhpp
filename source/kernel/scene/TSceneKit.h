#pragma once

#include <Inventor/nodekits/SoSceneKit.h>
#include <utility>

#include "kernel/TonatiuhKernel.h"
#include "kernel/node/TonatiuhTypes.h"
#include "kernel/node/TonatiuhFunctions.h"

class TSeparatorKit;
class Transform;
struct vec3d;
class GraphicRoot;
class SoSensor;
class SoFieldSensor;


class TONATIUH_KERNEL TSceneKit: public SoSceneKit
{
    SO_KIT_HEADER(TSceneKit);

    SoSFString version;
    SO_KIT_CATALOG_ENTRY_HEADER(world);
    SO_KIT_CATALOG_ENTRY_HEADER(group); // scene

public:
    static void initClass();
    TSceneKit();

    TSeparatorKit* getLayout();

    void updateTrackers();
    // Automatic GUI notifications need not repeat an explicit update for
    // the same inputs. Explicit updateTrackers() still forces a fresh solve.
    void ensureTrackersCurrent();
    void updateParents(TSeparatorKit* parent = 0);

    GraphicRoot* m_graphicRoot;

protected:
    ~TSceneKit();
    void updateTrackers(TSeparatorKit* parent, Transform t, const vec3d& vSun);

private:
    // The tracker inputs are the authored layout and solar direction.
    // The revision is captured *after* projecting the solved joint angles.
    // Repeated aperture/irradiance notifications must not solve them again.
    bool m_trackingCurrent = false;
    decltype(std::declval<SoNode&>().getNodeId()) m_trackedRevision = 0;
    double m_trackedAzimuth = 0.;
    double m_trackedElevation = 0.;
};
