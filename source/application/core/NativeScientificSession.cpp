#include "NativeScientificSession.h"
#include <cmath>
#include <stdexcept>
#include <utility>
#include <QHash>

bool NativeScientificSession::fail(const QString& message, QString* error)
{
    m_state = State::Failed;
    if (error) *error = message;
    return false;
}

QMap<QString, int> NativeScientificSession::catalog(const ScientificLayout& layout)
{
    QMap<QString, int> urls;
    for (std::size_t i=0; i<layout.size(); ++i)
        if (layout.node(i).kind == ScientificLayout::Kind::Surface)
            ++urls[layout.node(i).path];
    return urls;
}

bool NativeScientificSession::prepare(const QString& path, const SimulationConfig& config,
    bool updateTrackers, QString* error, ScientificRayTracer::HitCallback hit)
{
    if (isRunning()) {
        if (error) *error = "Cannot prepare a simulation while another run is active.";
        return false;
    }
    m_input.reset();
    m_execution.reset();
    m_targets.clear();
    m_result = {};
    m_result.scientificBackend = "native";
    m_config = config;
    m_hit = std::move(hit);
    QString message;
    if (!config.validate(&message)) return fail(message, error);
    using Policy = ScientificProjectReader::TrackerPolicy;
    auto document = ScientificProjectReader::read(path, &message,
        updateTrackers ? Policy::UpdateTrackers : Policy::UseStoredPlacements);
    if (!document) return fail(message, error);
    m_timer.start();
    try {
        m_input.emplace(document->prepare(config.sunWidthDivisions, config.sunHeightDivisions));
        if (!config.surfacePowerTargets.empty()) {
            const auto counts = catalog(document->layout());
            QHash<QString, OccurrenceId> ids;
            OccurrenceId id = 2;
            for (auto index : document->layout().traceLeaves())
                ids.insert(document->layout().node(index).path, id++);
            for (const auto& target : config.surfacePowerTargets) {
                if (counts.value(target.surfaceUrl) != 1 || !ids.contains(target.surfaceUrl))
                    return fail("Surface power target is absent, ambiguous or nontraceable: " +
                        target.surfaceUrl, error);
                m_targets.emplace_back(ids.value(target.surfaceUrl), target.isFront);
            }
        }
        const auto& light = m_input->illumination;
        m_result.sunApertureArea = light.aperture.getArea();
        m_result.irradiance = light.irradiance;
        m_result.powerPerRay = m_result.sunApertureArea * m_result.irradiance / config.rays;
        if (!std::isfinite(m_result.powerPerRay) || m_result.powerPerRay < 0. ||
            light.aperture.getCells().empty())
            return fail("Invalid scientific illumination.", error);
        m_result.chunkSize = qMin(config.rays, ScientificTraceExecutor::rayChunkSize());
        m_result.chunkCount = ScientificTraceExecutor::taskCountForRays(config.rays);
        m_result.workerCount = ScientificTraceExecutor::workerCountForRays(config.rays);
        m_state = State::Prepared;
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) {
        return fail(QString::fromUtf8(e.what()), error);
    }
}

bool NativeScientificSession::start(QString* error)
{
    if (m_state != State::Prepared || !m_input) {
        if (error) *error = "Simulation must be prepared before starting.";
        return false;
    }
    m_execution.emplace(m_executor.start(std::move(*m_input), m_config.rays,
        m_config.masterSeed, std::move(m_targets), std::move(m_hit)));
    m_input.reset();
    if (!m_execution->started) return fail(m_execution->errorMessage, error);
    m_state = State::Running;
    return true;
}

void NativeScientificSession::cancel()
{
    if (isRunning()) m_execution->future.cancel();
}

bool NativeScientificSession::waitForFinished(QString* error)
{
    if (!isRunning()) {
        if (error) *error = "There is no running simulation to finish.";
        return false;
    }
    QString message;
    bool ok = m_executor.waitForFinished(&*m_execution, &message);
    m_result.elapsedSeconds = m_timer.elapsed() / 1000.;
    m_result.raysTraced = static_cast<ulong>(m_execution->fullyCompletedRays);
    m_result.raysPerSecond = m_result.elapsedSeconds > 0. ?
        m_result.raysTraced / m_result.elapsedSeconds : 0.;
    m_result.energyBudget = m_execution->energyBudget;
    m_result.exportFailed = m_executor.exportFailed();
    if (!ok) return fail(message, error);
    if (m_execution->future.isCanceled()) {
        m_state = State::Cancelled;
        if (error) *error = "Ray tracing was cancelled; partial results are not accepted.";
        return false;
    }
    if (m_result.exportFailed || m_result.raysTraced != m_config.rays ||
        m_execution->fullyCompletedChunks != m_result.chunkCount ||
        !m_result.energyBudget.matches(m_config.rays) ||
        m_execution->surfacePowerCounts.size() != m_config.surfacePowerTargets.size())
        return fail("Scientific integrity failure: incomplete trace.", error);
    for (std::size_t i=0; i<m_config.surfacePowerTargets.size(); ++i) {
        const auto& t = m_config.surfacePowerTargets[i];
        m_result.surfacePower.push_back({t.surfaceUrl, t.isFront, m_execution->surfacePowerCounts[i]});
    }
    m_state = State::Completed;
    if (error) error->clear();
    return true;
}
