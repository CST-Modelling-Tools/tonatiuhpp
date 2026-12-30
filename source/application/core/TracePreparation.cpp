#include "TracePreparation.h"


#include <stdexcept>
#include <type_traits>
#include <QHash>
#include <QPair>

#include "core/RayTraceExecutor.h"
#include "kernel/air/AirTransmission.h"
#include "kernel/air/AirVacuum.h"
#include "kernel/photons/PhotonsBuffer.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/run/SceneBvh.h"
#include "kernel/run/SceneLayoutAdapter.h"
#include "kernel/scene/TSceneKit.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/sun/SunAperture.h"
#include "kernel/sun/SunKit.h"
#include "kernel/sun/SunPosition.h"
#include "kernel/sun/SunShape.h"
#include "libraries/math/3D/Transform.h"

namespace
{
static_assert(!std::is_copy_constructible_v<PreparedTraceContext>);
static_assert(!std::is_copy_assignable_v<PreparedTraceContext>);
static_assert(std::is_move_constructible_v<PreparedTraceContext>);

bool fail(QString* errorMessage, const QString& message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}

void reportProgress(const TracePreparationProgress& progress, const QString& message)
{
    if (progress)
        progress(message);
}

void findPhotonExportSurface(InstanceNode* node, const QString& url,
                             InstanceNode*& match, int& count)
{
    if (!node)
        return;
    if (node->getNode() && node->getURL() == url) {
        match = node;
        ++count;
    }
    for (InstanceNode* child : node->children())
        findPhotonExportSurface(child, url, match, count);
}

// Index every matching shape occurrence in one traversal. A repeated URL
// cannot identify a unique surface, even if the authored node is shared.
void findPowerSurfaces(const InstanceNode* node,
                       QHash<QString, QPair<const InstanceNode*, int>>& matches)
{
    if (!node || !node->getNode())
        return;
    if (node->getNode()->getTypeId() == TShapeKit::getClassTypeId()) {
        auto match = matches.find(node->getURL());
        if (match != matches.end()) {
            match.value().first = node;
            ++match.value().second;
        }
    }
    for (const InstanceNode* child : node->children())
        findPowerSurfaces(child, matches);
}

bool resolveSun(TSceneKit* scene,
                SunKit** sunKit,
                SunShape** sunShape,
                SunAperture** sunAperture,
                SunPosition** sunPosition,
                QString* errorMessage)
{
    if (!scene)
        return fail(errorMessage, "Scene is not loaded.");

    *sunKit = static_cast<SunKit*>(scene->getPart("world.sun", false));
    if (!*sunKit)
        return fail(errorMessage, "Scene has no sun at world.sun.");

    *sunShape = static_cast<SunShape*>((*sunKit)->getPart("shape", false));
    if (!*sunShape)
        return fail(errorMessage, "Scene sun is missing shape data.");

    *sunAperture = static_cast<SunAperture*>((*sunKit)->getPart("aperture", false));
    if (!*sunAperture)
        return fail(errorMessage, "Scene sun is missing aperture data.");

    *sunPosition = static_cast<SunPosition*>((*sunKit)->getPart("position", false));
    if (!*sunPosition)
        return fail(errorMessage, "Scene sun is missing position data.");
    return true;
}

}

PreparedTraceContext::PreparedTraceContext() = default;
PreparedTraceContext::~PreparedTraceContext() = default;
PreparedTraceContext::PreparedTraceContext(PreparedTraceContext&&) noexcept = default;
PreparedTraceContext& PreparedTraceContext::operator=(PreparedTraceContext&&) noexcept = default;

double PreparedTraceContext::sunApertureArea() const
{
    return m_illumination ? m_illumination->aperture.getArea() : 0.;
}

double PreparedTraceContext::irradiance() const
{
    return m_illumination ? m_illumination->irradiance : 0.;
}

double PreparedTraceContext::powerPerRay() const
{
    return m_configuration.rays > 0
        ? sunApertureArea() * irradiance() / m_configuration.rays : 0.;
}

// Adapt an already available GUI instance tree or a freshly built headless
// tree to the same numerical preparation pipeline. Ownership remains in
// PreparedTraceContext; this method never creates an extra instance tree.
bool TracePreparation::prepareResolvedTrace(PreparedTraceContext&& prepared,
                                            SunKit* sunKit,
                                            SunShape* sunShape,
                                            AirTransmission* tracingAir,
                                            SunAperture* sunAperture,
                                            SunPosition* sunPosition,
                                            const SimulationConfig& configuration,
                                            const TracePreparationProgress& progress,
                                            const QString& invalidBoundsMessage,
                                            bool sunTransformBeforeSampling,
                                            bool reuseLiveLayout,
                                            PreparedTraceContext* context,
                                            QString* errorMessage)
{
    // The adapters validate the configuration and resolve the sun before
    // scene synchronization, preserving their original initialization order.
    reportProgress(progress, "Updating ray-tracing instance tree.");
    std::shared_ptr<SceneLayoutAdapter> layout;
    try {
        if (reuseLiveLayout) {
            reportProgress(progress, "Sizing sun aperture.");
            layout = sunKit->sizeFromLiveLayout(*prepared.m_layoutRoot);
            if (!layout)
                return fail(errorMessage, invalidBoundsMessage);
        } else {
            // Headless callers retain a fresh, run-scoped scientific document.
            layout = std::make_shared<SceneLayoutAdapter>(
                prepared.m_layoutRoot, SceneLayoutAdapter::Placement::ResolveLocal);
            layout->resolveAndProject(Transform::Identity);
            const Box3D& layoutBox = layout->layout().bounds();
            if (!layoutBox.isValid())
                return fail(errorMessage, invalidBoundsMessage);
            reportProgress(progress, "Sizing sun aperture.");
            sunKit->setBox(layoutBox);
        }
    } catch (const std::exception& error) {
        return fail(errorMessage, QString::fromUtf8(error.what()));
    }

    // Preserve historical observable ordering: headless assigns the sun
    // transform before findTexture; GUI assigns it only after success.
    if (sunTransformBeforeSampling) {
        prepared.m_sunInstance->setNode(sunKit);
        prepared.m_sunInstance->setTransform(tgf::makeTransform(sunKit->m_transform));
    }

    reportProgress(progress, "Finding sun aperture cells.");
    ScientificWorld world;
    world.worldToSun = sunKit->worldToSun();
    world.irradiance = sunPosition->irradiance.getValue();
    world.trackable = sunPosition->trackable.getValue();
    world.disabledPaths = QString(sunAperture->disabledNodes.getValue().getString()).split(";", Qt::SkipEmptyParts);
    world.solar = sunShape->prepareDistribution();
    if (!world.solar) return fail(errorMessage, "Sun distribution preparation failed.");
    if (tracingAir) {
        world.air = tracingAir->prepareTransmission();
        if (!world.air) return fail(errorMessage, "Atmospheric transmission preparation failed.");
    }
    try {
        layout->document().setWorld(std::move(world));
        prepared.m_illumination = layout->document().prepareResolvedIllumination(
            configuration.sunWidthDivisions, configuration.sunHeightDivisions,
            tgf::makeTransform(sunKit->m_transform));
    } catch (const std::exception& error) {
        return fail(errorMessage, QString::fromUtf8(error.what()));
    }
    if (!prepared.m_illumination)
        return fail(errorMessage, "There are no surfaces defined for ray tracing.");
    // The Coin solar aperture is only a projection of the prepared value.
    sunAperture->projectPrepared(prepared.m_illumination->aperture);

    if (!sunTransformBeforeSampling) {
        prepared.m_sunInstance->setNode(sunKit);
        prepared.m_sunInstance->setTransform(tgf::makeTransform(sunKit->m_transform));
    }


    // Build once after final world transforms and tracker synchronization.
    // Invalid/nonconservative boxes are a preparation error, never a hidden
    // switch back to recursive authored-tree traversal.
    try {
        prepared.m_sceneBvh = std::make_unique<SceneBvh>(*layout);
    } catch (const std::domain_error& error) {
        return fail(errorMessage, QString::fromUtf8(error.what()));
    }
    if (!prepared.m_sceneBvh->isActive())
        return fail(errorMessage, "Scene BVH contains no traceable shape occurrences.");

    if (!configuration.surfacePowerTargets.empty()) {
        QHash<QString, QPair<const InstanceNode*, int>> matches;
        for (const auto& target : configuration.surfacePowerTargets) {
            if (target.surfaceUrl.isEmpty())
                return fail(errorMessage, "Empty surface power URL.");
            if (!matches.contains(target.surfaceUrl))
                matches.insert(target.surfaceUrl, {nullptr, 0});
        }
        findPowerSurfaces(prepared.m_layoutRoot, matches);
        std::size_t index = 0;
        for (const auto& target : configuration.surfacePowerTargets) {
            const auto match = matches.value(target.surfaceUrl);
            if (match.second != 1)
                return fail(errorMessage,
                    QString("Selected power surface '%1' has %2 shape matches (expected 1).")
                        .arg(target.surfaceUrl).arg(match.second));
            auto& slot = prepared.m_surfacePowerSelection[match.first][target.isFront ? 1 : 0];
            if (slot)
                return fail(errorMessage,
                    QString("Duplicate power surface '%1' (%2).")
                        .arg(target.surfaceUrl, target.isFront ? QStringLiteral("front") : QStringLiteral("back")));
            slot = index++;
        }
    }

    // Store the entire validated effective configuration once: propagation,
    // result normalization and diagnostics must agree on rays, seed and grid.
    prepared.m_configuration = configuration;
    *context = std::move(prepared);
    return true;
}

AirTransmission* TracePreparation::effectiveTracingAir(AirTransmission* air)
{
    return air && air->getTypeId() != AirVacuum::getClassTypeId()
        ? air : nullptr;
}

bool TracePreparation::prepareGuiTrace(const GuiTracePreparationInput& input,
                                       PreparedTraceContext* context,
                                       QString* errorMessage)
{
    if (!context)
        return fail(errorMessage, "Prepared trace context is null.");
    if (!input.configuration.validate(errorMessage))
        return false;
    if (!input.layoutRoot || !input.sunInstance)
        return fail(errorMessage, "GUI trace preparation is missing its layout or sun instance.");

    PreparedTraceContext prepared;
    SunKit* sunKit = nullptr;
    SunShape* sunShape = nullptr;
    SunAperture* sunAperture = nullptr;
    SunPosition* sunPosition = nullptr;
    if (!resolveSun(input.scene, &sunKit, &sunShape, &sunAperture,
                    &sunPosition, errorMessage))
        return false;

    if (input.layoutRoot->getNode() != input.scene->getLayout())
        return fail(errorMessage, "GUI occurrence tree does not match the authored layout.");

    // GUI owns the tree and sun instance; synchronization updates its scene
    // before the one shared analytical preparation pipeline runs.
    if (input.synchronizeScene) {
        input.synchronizeScene();
    }

    prepared.m_scene = input.scene;
    prepared.m_layoutRoot = input.layoutRoot;
    prepared.m_sunInstance = input.sunInstance;
    prepared.m_photonBuffer = input.photonBuffer;
    prepared.m_exportSurfaceList = input.exportSurfaceList;
    prepared.m_hitCallback = input.hitCallback;
    prepared.m_historyCallback = input.historyCallback;

    return prepareResolvedTrace(std::move(prepared), sunKit, sunShape, input.tracingAir, sunAperture, sunPosition, input.configuration,
                                TracePreparationProgress(),
                                "GUI scene has no valid analytical ray-tracing bounds.",
                                false, true, context, errorMessage);
}

bool TracePreparation::prepareHeadlessTrace(const HeadlessTracePreparationInput& input,
                                            PreparedTraceContext* context,
                                            QString* errorMessage)
{
    if (!context)
        return fail(errorMessage, "Prepared trace context is null.");
    if (!input.configuration.validate(errorMessage))
        return false;

    PreparedTraceContext prepared;
    SunKit* sunKit = nullptr;
    SunShape* sunShape = nullptr;
    SunAperture* sunAperture = nullptr;
    SunPosition* sunPosition = nullptr;
    if (!resolveSun(input.scene, &sunKit, &sunShape, &sunAperture,
                    &sunPosition, errorMessage))
        return false;

    reportProgress(input.progress, "Preparing scene.");
    // Keep historical opt-in: callers controlling the headless scene choose
    // whether to initialize trackers before building the instance tree.
    if (input.updateTrackers) {
        reportProgress(input.progress, "Updating solar trackers.");
        input.scene->updateParents();
        input.scene->updateTrackers();
    }

    reportProgress(input.progress, "Building ray-tracing instance tree.");
    // Shared headless scientific preparation; use an externally pinned
    // instance tree only for explicit, synchronous scripted append. This
    // keeps PhotonsFile's surface-pointer IDs stable across sessions.
    SceneInstanceTree* instanceTree = input.borrowedInstanceTree;
    if (!instanceTree) {
        prepared.m_ownedInstanceTree = SceneInstanceBuilder::build(input.scene);
        instanceTree = &prepared.m_ownedInstanceTree;
    }
    if (!instanceTree->sceneRoot ||
        instanceTree->sceneRoot->getNode() != input.scene)
        return fail(errorMessage, "Could not create ray-tracing scene root.");
    if (!instanceTree->layoutRoot)
        return fail(errorMessage, "Scene has no layout at group.");

    prepared.m_scene = input.scene;
    prepared.m_layoutRoot = instanceTree->layoutRoot;
    // Phase 3B2B1: use the *same* per-instance URLs for GUI and headless
    // selected-surface photon recording; reject absent/ambiguous targets.
    for (const QString& url : input.exportSurfaceUrls) {
        InstanceNode* match = nullptr;
        int count = 0;
        findPhotonExportSurface(instanceTree->sceneRoot.get(), url, match, count);
        if (count != 1)
            return fail(errorMessage,
                QString("Selected photon export surface '%1' has %2 matches (expected 1).")
                    .arg(url).arg(count));
        prepared.m_exportSurfaceList.append(match);
    }
    prepared.m_ownedSunInstance = std::make_unique<InstanceNode>(sunKit);
    prepared.m_sunInstance = prepared.m_ownedSunInstance.get();

    AirTransmission* air = static_cast<AirTransmission*>(
        input.scene->getPart("world.air.transmission", false));
    // Retain the original headless policy through the shared helper.
    AirTransmission* tracingAir = effectiveTracingAir(air);

    prepared.m_photonBuffer = input.photonBuffer;
    prepared.m_hitCallback = input.hitCallback;
    prepared.m_historyCallback = input.historyCallback;

    return prepareResolvedTrace(std::move(prepared), sunKit, sunShape, tracingAir, sunAperture, sunPosition, input.configuration,
                                input.progress,
                                "Scene layout has no valid ray-tracing bounds. Check that it contains ray-traceable surfaces with shape and profile data.",
                                true, false, context, errorMessage);
}

void TracePreparation::initializeResult(const PreparedTraceContext& context, RayTraceExecutorResult* result)
{
    if (!result)
        return;
    *result = RayTraceExecutorResult();
    const QVector<ulong> workItems = RayTraceExecutor::guiRaysPerThread(context.m_configuration.rays);
    result->sunApertureArea = context.sunApertureArea();
    result->irradiance = context.irradiance();
    result->powerPerRay = context.powerPerRay();
    result->workerCount = RayTraceExecutor::workerCountForRays(context.m_configuration.rays);
    result->chunkSize = workItems.isEmpty() ? 0 : workItems.first();
    result->chunkCount = static_cast<qulonglong>(workItems.size());
}

bool TracePreparation::finalizeResult(const PreparedTraceContext& context,
                                      bool exportFailed,
                                      double elapsedSeconds,
                                      RayTraceExecutorResult* result,
                                      QString* errorMessage)
{
    if (result) {
        result->elapsedSeconds = elapsedSeconds;
        result->raysTraced = exportFailed ? 0 : context.m_configuration.rays;
        result->raysPerSecond = elapsedSeconds > 0.
            ? static_cast<double>(result->raysTraced) / elapsedSeconds
            : 0.;
        result->exportFailed = exportFailed || (context.m_photonBuffer && context.m_photonBuffer->hasExportFailed());
    }
    if (exportFailed)
        return fail(errorMessage, "Photon buffer/export failed during ray tracing.");
    return true;
}
