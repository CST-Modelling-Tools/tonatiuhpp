#pragma once

#include <functional>
#include <atomic>
#include <memory>
#include <utility>
#include <vector>

#include <QFuture>
#include <QMutex>
#include <QVector>
#include <QString>
#include <qglobal.h>

#include "kernel/run/RayEnergyBudget.h"
#include "kernel/run/SurfacePowerTally.h"

class InstanceNode;
class PhotonsBuffer;
class Random;
class AirTransmission;
class SunAperture;
class SunShape;
class RayTraceExecutor;
class PreparedTraceContext;
struct RayTracerHit;
struct RayTraceWorkerState;

struct IntegratedSurfacePower
{
    double incident = 0.;
    double absorbed = 0.;
    double reflected = 0.;
    double transmitted = 0.;
};

struct SurfacePowerResult
{
    QString surfaceUrl;
    bool isFront;
    SurfacePowerCounts counts;
};

struct RayTraceExecutorResult
{
    double elapsedSeconds = 0.;
    double raysPerSecond = 0.;
    double sunApertureArea = 0.;
    double irradiance = 0.;
    double powerPerRay = 0.;
    ulong raysTraced = 0;
    int workerCount = 1;
    ulong chunkSize = 0;
    qulonglong chunkCount = 0;
    bool exportFailed = false;
    RayEnergyBudget energyBudget;
    // Published only after successful completion of the whole session.
    std::vector<SurfacePowerResult> surfacePower;
    IntegratedSurfacePower powerWatts(const SurfacePowerCounts& counts) const
    {
        return {counts.incident() * powerPerRay, counts.absorbed * powerPerRay,
                counts.reflected * powerPerRay, counts.transmitted * powerPerRay};
    }
    double inputPowerWatts() const { return sunApertureArea * irradiance; }
};

struct RayTraceExecution
{
private:
    // Declared before the future so prepared worker inputs are destroyed after
    // the future state if a handle is released unexpectedly.
    std::shared_ptr<PreparedTraceContext> preparedContext;

public:
    RayTraceExecution() = default;
    RayTraceExecution(const RayTraceExecution&) = delete;
    RayTraceExecution& operator=(const RayTraceExecution&) = delete;
    RayTraceExecution(RayTraceExecution&& other):
        preparedContext(std::move(other.preparedContext)),
        started(other.started),
        future(std::move(other.future)),
        errorMessage(std::move(other.errorMessage)),
        fullyCompletedRays(other.fullyCompletedRays),
        fullyCompletedChunks(other.fullyCompletedChunks),
        energyBudget(other.energyBudget),
        surfacePowerCounts(std::move(other.surfacePowerCounts)),
        owner(other.owner)
    {
        other.started = false;
        other.owner = nullptr;
    }
    RayTraceExecution& operator=(RayTraceExecution&&) = delete;

    bool started = false;
    QFuture<void> future;
    QString errorMessage;
    // Only full chunks count. A failed mid-chunk exporter never inflates these.
    qulonglong fullyCompletedRays = 0;
    qulonglong fullyCompletedChunks = 0;
    RayEnergyBudget energyBudget;
    std::vector<SurfacePowerCounts> surfacePowerCounts;
    const PreparedTraceContext* context() const { return preparedContext.get(); }

private:
    const RayTraceExecutor* owner = nullptr;
    friend class RayTraceExecutor;
};

class RayTraceExecutor
{
public:
    RayTraceExecutor() = default;
    ~RayTraceExecutor() noexcept;
    RayTraceExecutor(const RayTraceExecutor&) = delete;
    RayTraceExecutor& operator=(const RayTraceExecutor&) = delete;

    using ProgressCallback = std::function<void(const QString&)>;
    using HitCallback = std::function<void(const RayTracerHit&)>;

    // Retained for source compatibility; returns the fixed-size chunks
    // acquired dynamically by long-lived global-pool workers.
    static QVector<ulong> guiRaysPerThread(ulong rays);
    static qulonglong taskCountForRays(ulong rays);
    static int workerCountForRays(ulong rays);

    // One executor instance supports one active execution at a time. Every
    // successful launch must be completed through waitForFinished().
    RayTraceExecution start(PreparedTraceContext&& context);

    bool waitForFinished(RayTraceExecution* execution, QString* errorMessage = nullptr) noexcept;
    bool isRunning() const { return m_active.load(); }

    bool exportFailed() const { return m_exportFailed.load(); }

private:
    // If task submission fails after some workers start, cancel and join
    // the submitted subset before dropping callbacks or buffers.
    void abortPartialStart(int submittedWorkers, int plannedWorkers) noexcept;

    QMutex m_photonBufferMutex;
    std::atomic_bool m_active{false};
    std::atomic_bool m_exportFailed{false};
    std::shared_ptr<RayTraceWorkerState> m_workerState;
    std::shared_ptr<PreparedTraceContext> m_activeContext;
};
