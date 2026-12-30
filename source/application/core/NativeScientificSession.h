#pragma once
#include <memory>
#include <optional>
#include <QElapsedTimer>
#include <QMap>
#include "core/SimulationConfig.h"
#include "core/TraceResult.h"
#include "libraries/project/ScientificProjectReader.h"
#include "libraries/simulation/ScientificTraceExecutor.h"

// File-first native session. Uses the same numerical ray tracer, scheduler,
// counts and result record as the legacy SimulationSession.
class NativeScientificSession
{
public:
    enum class State { Idle, Prepared, Running, Completed, Cancelled, Failed };
    bool prepare(const QString& path, const SimulationConfig& config, bool updateTrackers,
                 QString* error, ScientificRayTracer::HitCallback hit = {});
    bool start(QString* error);
    bool waitForFinished(QString* error);
    void cancel();
    bool isRunning() const { return m_state == State::Running; }
    State state() const { return m_state; }
    const RayTraceExecutorResult& result() const { return m_result; }
    qulonglong fullyCompletedRays() const { return m_result.raysTraced; }
    qulonglong fullyCompletedChunks() const { return m_execution ? m_execution->fullyCompletedChunks : 0; }
    bool exportFailed() const { return m_result.exportFailed; }
    static QMap<QString, int> catalog(const ScientificLayout& layout);
private:
    bool fail(const QString& message, QString* error);
    State m_state = State::Idle;
    SimulationConfig m_config;
    RayTraceExecutorResult m_result;
    QElapsedTimer m_timer;
    std::optional<PreparedScientificDocument> m_input;
    std::vector<std::pair<OccurrenceId, bool>> m_targets;
    ScientificRayTracer::HitCallback m_hit;
    std::optional<ScientificTraceExecution> m_execution;
    // Destroy the executor first, ensuring any running workers are joined.
    ScientificTraceExecutor m_executor;
};
