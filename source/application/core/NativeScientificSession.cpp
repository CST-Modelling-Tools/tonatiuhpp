#include "NativeScientificSession.h"
#include <cmath>
#include <stdexcept>
#include <utility>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include "libraries/project/PhotonFileWriter.h"
#include "libraries/project/PhotonFileOptions.h"

class NativePhotonExport
{
public:
    PhotonFileWriter writer;
    QHash<quintptr, FilePhotonSurface> surfaces;

    bool append(const std::vector<ScientificPhoton>& photons)
    {
        QMutexLocker lock(&mutex);
        std::vector<FilePhotonRecord> records;
        records.reserve(photons.size());
        for (const auto& photon : photons)
            records.push_back({photon.id, photon.pos, photon.surface, photon.isFront});
        const SurfaceLookup lookup{&surfaces};
        return writer.savePhotons(records, lookup) == records.size() && !writer.hasExportError();
    }
private:
    struct SurfaceLookup
    {
        const QHash<quintptr, FilePhotonSurface>* surfaces;
        FilePhotonSurface operator()(quintptr id) const
        {
            const auto found = surfaces->constFind(id);
            if (found == surfaces->cend())
                throw std::runtime_error("Unknown scientific photon occurrence.");
            return found.value();
        }
    };
    QMutex mutex;
};
namespace {
struct NativePhotonSink
{
    std::shared_ptr<NativePhotonExport> target;
    bool operator()(const std::vector<ScientificPhoton>& photons) const
    { return target->append(photons); }
};
}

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
    bool updateTrackers, QString* error, ScientificRayTracer::HitCallback hit,
    const NativePhotonExportOptions& photons, ScientificRayTracer::HistoryCallback history)
{
    if (isRunning()) {
        if (error) *error = "Cannot prepare a simulation while another run is active.";
        return false;
    }
    QString message;
    using Policy = ScientificProjectReader::TrackerPolicy;
    auto document = ScientificProjectReader::read(path, &message,
        updateTrackers ? Policy::UpdateTrackers : Policy::UseStoredPlacements);
    if (!document) return fail(message, error);
    return prepare(std::move(document), config, error, std::move(hit), photons,std::move(history));
}

bool NativeScientificSession::prepare(std::unique_ptr<ScientificDocument> document,
    const SimulationConfig& config, QString* error, ScientificRayTracer::HitCallback hit,
    const NativePhotonExportOptions& photons, ScientificRayTracer::HistoryCallback history)
{
    if (isRunning()) {
        if (error) *error = "Cannot prepare a simulation while another run is active.";
        return false;
    }
    m_input.reset();
    m_execution.reset();
    m_targets.clear();
    m_photons.reset();
    m_photonExportDirectory = photons.directory;
    m_exportSurfaces.clear();
    m_result = {};
    m_result.scientificBackend = "native";
    m_config = config;
    m_hit = std::move(hit);
    m_history = std::move(history);
    QString message;
    if (!config.validate(&message)) return fail(message, error);
    if (!document) return fail("No scientific document.", error);
    m_timer.start();
    try {
        m_input.emplace(document->prepare(config.sunWidthDivisions, config.sunHeightDivisions));
        if (!config.surfacePowerTargets.empty() || !photons.directory.isEmpty()) {
            const auto counts = catalog(document->layout());
            QHash<QString, OccurrenceId> ids;
            OccurrenceId id = 2;
            for (auto index : document->layout().traceLeaves())
                ids.insert(document->layout().node(index).path, id++);
            if (!photons.directory.isEmpty()) {
                if (!PhotonExportFileService::validateFileOptions(photons.basename, photons.fileSize, &message) ||
                    !PhotonExportFileService::validateFreshOutputDirectory(photons.directory, &message))
                    return fail(message, error);
                for (const auto& url : photons.surfaceUrls) {
                    if (counts.value(url) != 1 || !ids.contains(url))
                        return fail("Photon export target is absent, ambiguous or nontraceable: " + url, error);
                    m_exportSurfaces.append(ids.value(url));
                }
                m_photons = std::make_shared<NativePhotonExport>();
                m_photons->surfaces.insert(SunOccurrence, {"/Sun", m_input->illumination.launchTransform.inversed()});
                OccurrenceId photonId = 2;
                for (auto index : document->layout().traceLeaves()) {
                    const auto& node = document->layout().node(index);
                    m_photons->surfaces.insert(photonId++, {node.path, node.worldTransform.inversed()});
                }
                m_photons->writer.setFields(photons.fields);
                m_photons->writer.setParameter("ExportDirectory", photons.directory);
                m_photons->writer.setParameter("ExportFile", photons.basename);
                m_photons->writer.setParameter("FileSize", photons.fileSize);
            }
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
    ScientificRayTracer::PhotonSink sink;
    if (m_photons) {
        if (!m_photons->writer.startExport())
            return fail("Cannot initialize the native File photon exporter.", error);
        sink = NativePhotonSink{m_photons};
    }
    m_execution.emplace(m_executor.start(std::move(*m_input), m_config.rays,
        m_config.masterSeed, std::move(m_targets), std::move(m_hit), std::move(sink),
        std::move(m_exportSurfaces),std::move(m_history)));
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
    if (m_photons) {
        m_photons->writer.setPhotonPower(m_result.powerPerRay);
        if (!m_photons->writer.endExport()) {
            m_result.exportFailed = true;
            return fail("Photon export failed to finalize.", error);
        }
    }
    m_result.photonExportPath = m_photonExportDirectory;
    for (std::size_t i=0; i<m_config.surfacePowerTargets.size(); ++i) {
        const auto& t = m_config.surfacePowerTargets[i];
        m_result.surfacePower.push_back({t.surfaceUrl, t.isFront, m_execution->surfacePowerCounts[i]});
    }
    m_state = State::Completed;
    if (error) error->clear();
    return true;
}
