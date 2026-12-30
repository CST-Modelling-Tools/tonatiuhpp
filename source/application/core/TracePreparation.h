#pragma once

#include <functional>
#include <cstdint>
#include <memory>
#include <optional>
#include "libraries/sun/PreparedSunAperture.h"

#include <QVector>
#include <QString>
#include <QStringList>

#include "core/SceneInstanceBuilder.h"
#include "core/SimulationConfig.h"
#include "kernel/run/SurfacePowerTally.h"

class AirTransmission;
class InstanceNode;
class SceneBvh;
class PhotonsBuffer;
class SunAperture;
class SunKit;
class SunPosition;
class SunShape;
class SolarDistribution;
class AtmosphericTransmission;
class TSceneKit;
struct RayTraceExecutorResult;
struct RayTracerHit;

using PreparedTraceHitCallback = std::function<void(const RayTracerHit&)>;
struct RayTracerHistory;
using PreparedTraceHistoryCallback = std::function<void(const RayTracerHistory&)>;
using TracePreparationProgress = std::function<void(const QString&)>;

struct GuiTracePreparationInput
{
    TSceneKit* scene = nullptr;
    InstanceNode* layoutRoot = nullptr;
    InstanceNode* sunInstance = nullptr;
    SimulationConfig configuration;
    PhotonsBuffer* photonBuffer = nullptr;
    QVector<InstanceNode*> exportSurfaceList;
    PreparedTraceHitCallback hitCallback;
    PreparedTraceHistoryCallback historyCallback;
    std::function<void()> synchronizeScene;
    AirTransmission* tracingAir = nullptr;
};

struct HeadlessTracePreparationInput
{
    TSceneKit* scene = nullptr;
    // Null by default: legacy headless execution remains non-recording.
    // Explicit photon capture shares the existing GUI RayTracer buffer path.
    PhotonsBuffer* photonBuffer = nullptr;
    // Opt-in to GUI-style tracker setup. False preserves existing CLI,
    // benchmark and script results, including frozen scientific references.
    bool updateTrackers = false;
    // Phase 3B2B1: optional selected-surface URLs for real headless photon
    // filtering, resolved to the owned instance tree before workers start.
    QStringList exportSurfaceUrls;
    // Phase 3B2B2A: opt-in borrowed tree for repeated scripted append.
    // Caller pins its scene and the tree throughout every synchronous run.
    // Null preserves all existing CLI/A0/benchmark preparation semantics.
    SceneInstanceTree* borrowedInstanceTree = nullptr;
    PreparedTraceHitCallback hitCallback;
    PreparedTraceHistoryCallback historyCallback;
    TracePreparationProgress progress;
    SimulationConfig configuration;
};

class PreparedTraceContext
{
public:
    PreparedTraceContext();
    ~PreparedTraceContext();
    PreparedTraceContext(const PreparedTraceContext&) = delete;
    PreparedTraceContext& operator=(const PreparedTraceContext&) = delete;
    PreparedTraceContext(PreparedTraceContext&&) noexcept;
    PreparedTraceContext& operator=(PreparedTraceContext&&) noexcept;

    ulong rays() const { return m_configuration.rays; }
    // Effective inputs preserved from the caller after successful preparation.
    // The executor and optional diagnostics read this same immutable contract.
    const SimulationConfig& configuration() const { return m_configuration; }
    double sunApertureArea() const;
    double irradiance() const;
    double powerPerRay() const;
    PhotonsBuffer* photonBuffer() const { return m_photonBuffer; }

private:
    TSceneKit* m_scene = nullptr;
    SceneInstanceTree m_ownedInstanceTree;
    std::unique_ptr<SceneBvh> m_sceneBvh;
    std::unique_ptr<InstanceNode> m_ownedSunInstance;

    InstanceNode* m_layoutRoot = nullptr;
    InstanceNode* m_sunInstance = nullptr;
    std::optional<PreparedSunAperture> m_sunAperture;
    Transform m_sunTransform;
    double m_irradiance = 0.;
    std::unique_ptr<const SolarDistribution> m_sunShape;
    std::unique_ptr<const AtmosphericTransmission> m_tracingAir;
    SimulationConfig m_configuration;
    PhotonsBuffer* m_photonBuffer = nullptr;
    QVector<InstanceNode*> m_exportSurfaceList;
    SurfacePowerSelection m_surfacePowerSelection;
    PreparedTraceHitCallback m_hitCallback;
    PreparedTraceHistoryCallback m_historyCallback;

    friend class TracePreparation;
    friend class RayTraceExecutor;
};

class TracePreparation
{
public:
    // Vacuum has unit transmission; passing it to RayTracer would still
    // consume random draws after reflected segments.
    static AirTransmission* effectiveTracingAir(AirTransmission* air);

    static bool prepareGuiTrace(const GuiTracePreparationInput& input,
                                PreparedTraceContext* context,
                                QString* errorMessage = nullptr);
    static bool prepareHeadlessTrace(const HeadlessTracePreparationInput& input,
                                     PreparedTraceContext* context,
                                     QString* errorMessage = nullptr);
    static void initializeResult(const PreparedTraceContext& context, RayTraceExecutorResult* result);
    static bool finalizeResult(const PreparedTraceContext& context,
                               bool exportFailed,
                               double elapsedSeconds,
                               RayTraceExecutorResult* result,
                               QString* errorMessage = nullptr);

private:
    // Both owned headless and borrowed GUI adapters converge here. All
    // scientific preparation (bounds, aperture, sampling and normalization
    // inputs) must be performed by this single implementation.
    static bool prepareResolvedTrace(PreparedTraceContext&& prepared,
                                     SunKit* sunKit,
                                     SunShape* sunShape,
                                     AirTransmission* tracingAir,
                                     SunAperture* sunAperture,
                                     SunPosition* sunPosition,
                                     const SimulationConfig& configuration,
                                     const TracePreparationProgress& progress,
                                     const QString& invalidBoundsMessage,
                                     bool sunTransformBeforeSampling,
                                     PreparedTraceContext* context,
                                     QString* errorMessage);
};
