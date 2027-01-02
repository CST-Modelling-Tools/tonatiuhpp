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

#include "libraries/simulation/ScientificTraceExecutor.h"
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

#include "core/TraceResult.h"

struct RayTraceExecution : ScientificTraceExecution
{
    RayTraceExecution() = default;
    RayTraceExecution(ScientificTraceExecution&& execution,
                      std::shared_ptr<PreparedTraceContext> context):
        ScientificTraceExecution(std::move(execution)), preparedContext(std::move(context)) {}
    RayTraceExecution(RayTraceExecution&&) = default;
    RayTraceExecution& operator=(RayTraceExecution&&) = delete;
    const PreparedTraceContext* context() const { return preparedContext.get(); }

private:
    std::shared_ptr<PreparedTraceContext> preparedContext;
};

class RayTraceExecutor
{
public:
    RayTraceExecutor() = default;
    RayTraceExecutor(const RayTraceExecutor&) = delete;
    RayTraceExecutor& operator=(const RayTraceExecutor&) = delete;
    using ProgressCallback = std::function<void(const QString&)>;
    using HitCallback = std::function<void(const RayTracerHit&)>;
    static QVector<ulong> guiRaysPerThread(ulong rays) { return ScientificTraceExecutor::chunkSizes(rays); }
    static qulonglong taskCountForRays(ulong rays) { return ScientificTraceExecutor::taskCountForRays(rays); }
    static int workerCountForRays(ulong rays) { return ScientificTraceExecutor::workerCountForRays(rays); }
    RayTraceExecution start(PreparedTraceContext&& context);
    bool waitForFinished(RayTraceExecution* execution, QString* errorMessage = nullptr) noexcept
    { return m_executor.waitForFinished(execution, errorMessage); }
    bool isRunning() const { return m_executor.isRunning(); }
    bool exportFailed() const { return m_executor.exportFailed(); }

private:
    // The scheduler cancels and joins before the photon mutex is destroyed.
    QMutex m_photonBufferMutex;
    ScientificTraceExecutor m_executor;
};
