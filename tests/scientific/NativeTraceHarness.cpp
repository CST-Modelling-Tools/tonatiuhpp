#include <QCoreApplication>
#include <Inventor/SoDB.h>
#include <Inventor/sensors/SoSensorManager.h>
#include <QFileInfo>
#include <QStringList>
#include <QTextStream>
#include <memory>
#include "NativeTraceSignature.h"
#include "NativeRayHistorySignature.h"
#include "core/CorePluginRegistry.h"
#include "core/PhotonExportFileService.h"
#include "core/SimulationSession.h"
#include "core/SceneLoader.h"
#include "core/TonatiuhCore.h"
#include "kernel/photons/PhotonsBuffer.h"
#include "kernel/photons/PhotonsSettings.h"
namespace {
struct NativeHitRecorder
{
    NativeTraceSignature* signature;
    void operator()(const RayTracerHit& hit) const
    { signature->add(hit); }
};

struct NativeHistoryRecorder
{
    NativeRayHistorySignature* signature;
    void operator()(const RayTracerHistory& ray) const
    { signature->add(ray); }
};

// The direct CLI and scripted hosts now share widget-free factory lookup,
// strict output-directory validation and explicit exporter/plugin ownership.
using PhotonExporterPlugin = PhotonExportFileService::Plugin;

bool createPhotonFileExporter(const QString& directory,
                              const QStringList& pluginRoots,
                              const QString& basename,
                              const QString& fileSize,
                              const QStringList& surfaces,
                              PhotonExporterPlugin* plugin,
                              PhotonsSettings* settings,
                              QString* error)
{
    if (!PhotonExportFileService::validateFileOptions(basename, fileSize, error) ||
        !PhotonExportFileService::validateFreshOutputDirectory(directory, error))
        return false;
    settings->name = QStringLiteral("File");
    settings->saveCoordinates = true;
    settings->saveCoordinatesGlobal = true;
    settings->saveSurfaceID = true;
    settings->saveSurfaceSide = true;
    settings->savePhotonsID = false;
    settings->surfaces = surfaces;
    settings->parameters.insert("ExportDirectory", directory);
    settings->parameters.insert("ExportFile", basename);
    settings->parameters.insert("FileSize", fileSize);
    if (!PhotonExportFileService::createFileExporter(
            pluginRoots, &plugin->loader, &plugin->exporter, error))
        return false;
    plugin->exporter->setPhotonSettings(settings);
    return true;
}

}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    TonatiuhCore::setHeadlessPluginMode(true);
    // Keep a small, deliberately bounded test command, not a second CLI.
    const QStringList args = app.arguments();
    QTextStream out(stdout), err(stderr);
    if (args.size() < 3 || args[1] != "trace-scene") return 2;
    const QString sceneFile = args[2];
    ulong rays = 0, seed = 0;
    bool hasSeed = false, updateTrackers = false, noExport = false;
    QString exportDir;
    for (qsizetype i = 3; i < args.size(); ++i) {
        const QString option = args[i];
        if (option == "--update-trackers") { updateTrackers = true; continue; }
        if (option == "--no-export") { noExport = true; continue; }
        if (++i == args.size()) return 2;
        bool ok = false;
        if (option == "--rays") { rays = args[i].toULong(&ok); if (!ok) return 2; }
        else if (option == "--seed") { seed = args[i].toULong(&ok); if (!ok) return 2; hasSeed = true; }
        else if (option == "--photon-export-dir") exportDir = args[i];
        else return 2;
    }
    QString error;
    if (!hasSeed || noExport == !exportDir.isEmpty() ||
        !NativeTraceSignature::validateRayCount(rays, &error)) {
        err << "Invalid bounded test trace: " << error << Qt::endl;
        return 2;
    }
    const QString hitsPath = NativeTraceSignature::outputPathFromEnvironment();
    const QString historyPath = NativeRayHistorySignature::outputPathFromEnvironment();
    if (hitsPath.isEmpty() && historyPath.isEmpty()) return 2;
    NativeTraceSignature hits;
    NativeRayHistorySignature history;
    TonatiuhCore::initializeCoin();
    CorePluginRegistry plugins;
    plugins.loadScenePlugins(TonatiuhCore::pluginSearchPaths(QCoreApplication::applicationDirPath()));
    TonatiuhCore::setProjectSearchPaths(sceneFile);
    LoadedScene scene;
    if (!SceneLoader::readFile(sceneFile, &scene, &error)) { err << error << Qt::endl; return 1; }
    // Resolve pending authored geometry before scientific preparation.
    SoDB::getSensorManager()->processDelayQueue(TRUE);
    PhotonExporterPlugin photonPlugin;
    PhotonsSettings settings{};
    std::unique_ptr<PhotonsBuffer> buffer;
    if (!exportDir.isEmpty()) {
        if (!createPhotonFileExporter(exportDir,
                TonatiuhCore::pluginSearchPaths(QCoreApplication::applicationDirPath()),
                "PhotonMap", "-1", {}, &photonPlugin, &settings, &error)) {
            err << error << Qt::endl; return 1;
        }
        buffer = std::make_unique<PhotonsBuffer>(100000);
        if (!buffer->setExporter(photonPlugin.exporter.get())) return 1;
    }
    SimulationSession session;
    HeadlessTracePreparationInput input;
    input.scene = scene.get();
    input.photonBuffer = buffer.get();
    input.configuration.rays = rays;
    input.configuration.masterSeed = seed;
    input.updateTrackers = updateTrackers;
    if (!hitsPath.isEmpty()) input.hitCallback = NativeHitRecorder{&hits};
    if (!historyPath.isEmpty()) input.historyCallback = NativeHistoryRecorder{&history};
    if (!session.prepareHeadless(input, &error)) { err << error << Qt::endl; return 1; }
    const auto inputs = NativeTraceSignature::inputsForPreparedTrace(sceneFile, *session.preparedContext());
    if (!session.start(&error) || !session.waitForFinished(&error) ||
        session.state() != SimulationSession::State::Completed ||
        session.result().raysTraced != rays) { err << error << Qt::endl; return 1; }
    if (buffer && !buffer->endExport(session.result().powerPerRay)) return 1;
    if (!hitsPath.isEmpty()) {
        if (!hits.write(hitsPath, "headless-harness", inputs, &error)) { err << error << Qt::endl; return 1; }
        out << "a0_headless_signature: " << hitsPath << Qt::endl;
    }
    if (!historyPath.isEmpty()) {
        if (!history.write(historyPath, "headless-harness", inputs, &error)) { err << error << Qt::endl; return 1; }
        out << "a0_headless_ray_history: " << historyPath << Qt::endl;
    }
    if (updateTrackers) out << "tracker_update: enabled" << Qt::endl;
    out << "Trace completed." << Qt::endl;
    return 0;
}
