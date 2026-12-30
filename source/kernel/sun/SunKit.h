#pragma once

#include "kernel/TonatiuhKernel.h"

#include <Inventor/nodekits/SoBaseKit.h>
#include <memory>

#include "kernel/node/TonatiuhTypes.h"
#include "libraries/math/3D/Box3D.h"

class InstanceNode;
class ScientificLayout;
class SceneLayoutAdapter;
class Transform;
class TSceneKit;
class SoTransform;
class SoMaterial;
class SoTexture2;

/*!
 * \brief The SunKit class
 */
class TONATIUH_KERNEL SunKit: public SoBaseKit
{
    SO_KIT_HEADER(SunKit);

    SO_KIT_CATALOG_ENTRY_HEADER(position);
    SO_KIT_CATALOG_ENTRY_HEADER(shape);
    SO_KIT_CATALOG_ENTRY_HEADER(aperture);

public:
    static void initClass(void);
    /// Constructor
    SunKit();
    ~SunKit() override;

    void updateTransform();
    Transform worldToSun() const;
    void setBox(Box3D box);
    void setBox(TSceneKit* scene);
    // Shared by the light preview and GUI trace preparation. Returns null
    // for an empty/invalid layout, otherwise pins the final sized revision.
    std::shared_ptr<SceneLayoutAdapter> sizeFromLiveLayout(InstanceNode& layout);
    bool findTexture(int sizeX, int sizeY, InstanceNode* instanceRoot);
    bool findTexture(int sizeX, int sizeY, const ScientificLayout& layout);

public:
    // Borrowed access only: SunKit holds one owning Coin reference each.
    SoMaterial* m_imageMaterial;
    SoTexture2* m_imageTexture;
    SoTransform* m_transform;
};
