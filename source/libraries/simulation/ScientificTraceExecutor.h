#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>
#include <QFuture>
#include <QString>
#include <QVector>
#include "libraries/TonatiuhLibraries.h"
#include "libraries/simulation/RayEnergyBudget.h"
#include "libraries/simulation/SurfacePowerCounts.h"
#include "libraries/simulation/ScientificRayTracer.h"

class StandardRandom;
struct PreparedScientificDocument;
class ScientificTraceExecutor;
struct ScientificTraceWorkerState;

// The execution handle contains no authored scene or renderer identity.
struct ScientificTraceExecution
{
    ScientificTraceExecution() = default;
    ScientificTraceExecution(const ScientificTraceExecution&) = delete;
    ScientificTraceExecution& operator=(const ScientificTraceExecution&) = delete;
    ScientificTraceExecution(ScientificTraceExecution&& other):
        started(other.started), future(std::move(other.future)),
        errorMessage(std::move(other.errorMessage)),
        fullyCompletedRays(other.fullyCompletedRays),
        fullyCompletedChunks(other.fullyCompletedChunks), energyBudget(other.energyBudget),
        surfacePowerCounts(std::move(other.surfacePowerCounts)), owner(other.owner)
    {
        other.started = false;
        other.owner = nullptr;
    }
    ScientificTraceExecution& operator=(ScientificTraceExecution&&) = delete;
    bool started = false;
    QFuture<void> future;
    QString errorMessage;
    qulonglong fullyCompletedRays = 0;
    qulonglong fullyCompletedChunks = 0;
    RayEnergyBudget energyBudget;
    std::vector<SurfacePowerCounts> surfacePowerCounts;

private:
    const ScientificTraceExecutor* owner = nullptr;
    friend class ScientificTraceExecutor;
};

// One scheduling implementation for native documents and compatibility
// adapters. Chunk callbacks own/pin their immutable input and are called
// concurrently; every chunk receives its own stable, seeded random stream.
class TONATIUH_LIBRARIES ScientificTraceExecutor
{
public:
    using TraceChunk = std::function<RayEnergyBudget(StandardRandom&, qulonglong,
        ulong, std::vector<SurfacePowerCounts>&, std::atomic_bool&)>;
    ScientificTraceExecutor() = default;
    ~ScientificTraceExecutor() noexcept;
    ScientificTraceExecutor(const ScientificTraceExecutor&) = delete;
    ScientificTraceExecutor& operator=(const ScientificTraceExecutor&) = delete;

    static ulong rayChunkSize();
    static QVector<ulong> chunkSizes(ulong rays);
    static qulonglong taskCountForRays(ulong rays);
    static int workerCountForRays(ulong rays);

    ScientificTraceExecution start(ulong rays, std::uint64_t masterSeed,
        std::size_t powerTargetCount, TraceChunk traceChunk);
    // Native non-recording execution: takes ownership of the prepared
    // scientific document. File export remains adapter policy. A selection
    // uses prepared occurrence IDs; the caller resolves authored identities.
    ScientificTraceExecution start(PreparedScientificDocument&& document,
        ulong rays, std::uint64_t masterSeed,
        std::vector<std::pair<OccurrenceId, bool>> powerTargets = {},
        ScientificRayTracer::HitCallback hit = {},
        ScientificRayTracer::PhotonSink photons = {}, QVector<OccurrenceId> exportSurfaces = {},
        ScientificRayTracer::HistoryCallback history = {});
    // As in the compatibility session, successful worker completion is not
    // sufficient to accept a cancelled or export-failed run. Check the
    // future, exportFailed(), and completed ray/chunk counts as well.
    bool waitForFinished(ScientificTraceExecution* execution, QString* errorMessage = nullptr) noexcept;
    bool isRunning() const { return m_active.load(); }
    bool exportFailed() const { return m_exportFailed.load(); }

private:
    void abortPartialStart(int submittedWorkers, int plannedWorkers) noexcept;
    std::atomic_bool m_active{false};
    std::atomic_bool m_exportFailed{false};
    std::shared_ptr<ScientificTraceWorkerState> m_workerState;
};
