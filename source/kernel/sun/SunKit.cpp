#include "libraries/simulation/ScientificDocument.h"
#include "SunKit.h"
#include <stdexcept>
#include <utility>

#include "SunPosition.h"
#include "SunShapePillbox.h"
#include "SunAperture.h"

#include <Inventor/actions/SoGetBoundingBoxAction.h>
#include <Inventor/nodes/SoDirectionalLight.h>
#include <Inventor/nodes/SoLabel.h>
#include <Inventor/nodes/SoMaterial.h>
#include <Inventor/nodes/SoShapeHints.h>
#include <Inventor/nodes/SoSeparator.h>
#include <Inventor/nodes/SoTexture2.h>
#include <Inventor/nodes/SoTransform.h>
#include <Inventor/nodekits/SoNodekitCatalog.h>

#include "kernel/node/TonatiuhFunctions.h"
#include "scene/TSceneKit.h"
#include "scene/TSeparatorKit.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/run/SceneLayoutAdapter.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/math/3D/Matrix4x4.h"
#include "libraries/math/3D/Transform.h"
#include "libraries/math/gcf.h"
#include "scene/TShapeKit.h"

SO_KIT_SOURCE(SunKit)


void SunKit::initClass()
{
    SO_KIT_INIT_CLASS(SunKit, SoBaseKit, "BaseKit");

    SunPosition::initClass();
    SunShape::initClass();
    SunAperture::initClass();
}

SunKit::SunKit()
{
    SO_KIT_CONSTRUCTOR(SunKit);
    isBuiltIn = TRUE;

    SO_KIT_ADD_CATALOG_ENTRY(position, SunPosition, FALSE, this, "", TRUE);
    SO_KIT_ADD_CATALOG_ABSTRACT_ENTRY(shape, SunShape, SunShapePillbox, FALSE, this, "", TRUE);
    SO_KIT_ADD_CATALOG_ENTRY(aperture, SunAperture, FALSE, this, "", TRUE);

    SO_KIT_INIT_INSTANCE();
    setSearchingChildren(true);

    // temp
    m_transform = new SoTransform;
    m_transform->ref();
    updateTransform();
    SbMatrix mr;
    mr.setRotate(m_transform->rotation.getValue());
    SbVec3f res;
    mr.multVecMatrix(SbVec3f(0., 0., -10.), res);
    m_transform->translation = res;

    m_imageMaterial = new SoMaterial;
    m_imageMaterial->ref();
    m_imageMaterial->transparency = 0.75f;

    int sizeX = 10;
    int sizeY = 10;
    QVector<uchar> bitmap(sizeX*sizeY);
    bitmap.fill(255);

    m_imageTexture = new SoTexture2;
    m_imageTexture->ref();
    m_imageTexture->image.setValue(SbVec2s(sizeX, sizeY), 1, bitmap.data());
    m_imageTexture->model = SoTexture2::BLEND;
    m_imageTexture->blendColor.setValue(1.f, 1.f, 1.f);

    setName("Sun");
}

SunKit::~SunKit()
{
    // These are not node-kit parts; SunKit holds one Coin reference to each.
    m_imageTexture->unref();
    m_imageMaterial->unref();
    m_transform->unref();
}

void SunKit::updateTransform()
{
    SunPosition* sp = (SunPosition*) getPart("position", true);
    m_transform->rotation =
        SbRotation(SbVec3f(1., 0., 0.), (90. + sp->elevation.getValue())*gcf::degree)*
        SbRotation(SbVec3f(0., 0., 1.), -sp->azimuth.getValue()*gcf::degree);
}

Transform SunKit::worldToSun() const
{
    SbMatrix mr;
    mr.setRotate(m_transform->rotation.getValue());
    return tgf::makeTransform(mr).inversed();
}

void SunKit::setBox(Box3D box)
{
    updateTransform();
    SbMatrix mr;
    mr.setRotate(m_transform->rotation.getValue());

    SunShape* sunshape = static_cast<SunShape*>(getPart("shape", false));
    if (!sunshape) return;
    const auto sizing = SolarApertureSizing::calculate(
        box, tgf::makeTransform(mr).inversed(), sunshape->getThetaMax());

    SunAperture* shape = static_cast<SunAperture*>(getPart("aperture", false));
    if (!shape) return;
    shape->setSize(sizing.xMin, sizing.xMax, sizing.yMin, sizing.yMax, sizing.delta);

    SbVec3f res;
    mr.multVecMatrix(SbVec3f(0., 0., sizing.back), res);
    m_transform->translation = res;
}

std::shared_ptr<SceneLayoutAdapter> SunKit::sizeFromLiveLayout(InstanceNode& root)
{
    auto layout = root.resolvedLayout();
    // Legacy aperture sizing can synchronously notify GraphicRoot and
    // update tracking. Re-resolve only if that changes the revision; never
    // size from stale geometry. An unstable layout cannot be traced.
    for (int attempt = 0; ; ++attempt) {
        const auto& bounds = layout->layout().bounds();
        if (!bounds.isValid()) return {};
        setBox(bounds);
        auto current = root.resolvedLayout();
        if (current == layout) return layout;
        if (attempt == 2)
            throw std::runtime_error("Scientific layout changed repeatedly during aperture sizing.");
        layout = std::move(current);
    }
}

void SunKit::setBox(TSceneKit* scene)
{
    if (!scene) return;

    TSeparatorKit* separatorKit = scene->getLayout();
    if (!separatorKit) return;

    // Dispatch through SoAction::apply() to initialize Coin's traversal state.
    // Calling getBoundingBox() on the node directly bypasses this setup.
    SoGetBoundingBoxAction action{SbViewportRegion()};
    action.apply(separatorKit);
    SbBox3f box = action.getBoundingBox();

    if (!box.isEmpty() )
    {
        Box3D sceneBox(
            vec3d(box.getMin()[0], box.getMin()[1], box.getMin()[2]),
            vec3d(box.getMax()[0], box.getMax()[1], box.getMax()[2])
        );
        setBox(sceneBox);
    }
}

bool SunKit::findTexture(int sizeX, int sizeY, InstanceNode* instanceRoot)
{
    if (!instanceRoot) return false;

    SceneLayoutAdapter adapter(instanceRoot, SceneLayoutAdapter::Placement::ExistingWorldWithAperture);
    return findTexture(sizeX, sizeY, adapter.layout());
}


bool SunKit::findTexture(int sizeX, int sizeY, const ScientificLayout& layout)
{
    auto* aperture = static_cast<SunAperture*>(getPart("aperture", false));
    if (!aperture) return false;
    const QStringList disabled = QString(aperture->disabledNodes.getValue().getString()).split(";", Qt::SkipEmptyParts);
    const Transform tSun = worldToSun();
    QVector<ApertureSurface> surfaces;
    if (!layout.collectAperture(disabled, tSun, surfaces)) return false;
    aperture->findTexture(sizeX, sizeY, surfaces);
    return true;
}
