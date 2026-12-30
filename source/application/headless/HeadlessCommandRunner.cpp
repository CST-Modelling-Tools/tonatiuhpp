#include "HeadlessCommandRunner.h"

#include <limits>
#include <memory>

#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QDirIterator>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLibrary>
#include <QPluginLoader>
#include <QTextStream>

#include "benchmark/BenchmarkRunner.h"
#include "core/SurfacePowerFiles.h"
#include "core/TraceResult.h"
#include "headless/HeadlessScriptHost.h"
#include "updater/IfwUpdateService.h"
#ifdef TPP_NATIVE_CLI_ONLY
#include "core/NativeScientificSession.h"
#include "libraries/project/PhotonFileOptions.h"
#else
#include "core/CorePluginRegistry.h"
#include "core/PhotonExportFileService.h"
#include "core/RayTraceExecutor.h"
#include "core/SimulationSession.h"
#include "core/SceneLoader.h"
#include "core/SceneInstanceBuilder.h"
#include "core/TracePreparation.h"
#include "core/TonatiuhCore.h"
#include "kernel/photons/PhotonsAbstract.h"
#include "kernel/photons/PhotonsBuffer.h"
#include "kernel/photons/PhotonsSettings.h"
#include "kernel/run/InstanceNode.h"
#endif

namespace
{
class TextProgressReporter
{
public:
    explicit TextProgressReporter(QTextStream* stream):
        m_stream(stream)
    {
    }

    void operator()(const QString& message) const
    {
        if (m_stream)
            *m_stream << message << Qt::endl;
    }

private:
    QTextStream* m_stream = nullptr;
};

struct UpdateCheckCompletion
{
    IfwUpdateService* service;
    QEventLoop* eventLoop;

    void operator()(IfwUpdateService::Status) const
    {
        if (!service->isChecking())
            eventLoop->quit();
    }
};

#ifndef TPP_NATIVE_CLI_ONLY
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

#endif

bool failParse(QString* errorMessage, const QString& message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}

}

int HeadlessCommandRunner::run(const QStringList& arguments) const
{
    QStringList args = arguments;
    if (!args.isEmpty())
        args.removeFirst();


    if (args.isEmpty() || args[0] == "--help" || args[0] == "-h") {
        printUsage();
        return 0;
    }

    const QString command = args[0];
    if (command == "validate-scene") {
        if (args.size() != 2)
            return printUsageError("validate-scene requires exactly one scene file path.");

        return validateScene(args[1]);
    }

    if (command == "trace-scene" || command == "list-surfaces" || command == "surface-power") {
        if (args.size() == 2 && (args[1] == "--help" || args[1] == "-h")) {
            if (command == "trace-scene")
                printTraceUsage();
            else if (command == "list-surfaces")
                printListSurfacesUsage();
            else
                printSurfacePowerUsage();
            return 0;
        }
        if (command == "list-surfaces")
            return listSurfaces(args.mid(1));
        if (command == "surface-power")
            return surfacePowerJob(args.mid(1));
        return traceScene(args.mid(1));
    }

    if (command == "benchmark")
        return benchmark(args.mid(1));

    if (command == "run-script")
        return runScript(args.mid(1));

    if (command == "check-updates" || command == "update") {
        if (args.size() != 1)
            return printUsageError(QString("%1 takes no arguments.").arg(command));
        QTextStream out(stdout);
        QTextStream err(stderr);
        IfwUpdateService service;
        QEventLoop waitForCheck;
        QTimer deadline;
        deadline.setSingleShot(true);
        QObject::connect(&deadline, &QTimer::timeout, &waitForCheck, &QEventLoop::quit);
        QObject::connect(&service, &IfwUpdateService::statusChanged, &waitForCheck,
                         UpdateCheckCompletion{&service, &waitForCheck});
        service.checkForUpdates();
        if (service.isChecking()) {
            deadline.start(60000);
            waitForCheck.exec();
        }
        if (service.isChecking()) {
            err << "Update check timed out after 60 seconds." << Qt::endl;
            return 1;
        }
        if (service.status() == IfwUpdateService::MaintenanceToolMissing ||
            service.status() == IfwUpdateService::CheckFailed) {
            err << service.statusMessage() << Qt::endl;
            if (!service.updateDetails().isEmpty())
                err << service.updateDetails() << Qt::endl;
            return 1;
        }
        out << service.statusMessage() << Qt::endl;
        if (command == "check-updates")
            return service.updateAvailable() ? 10 : 0;
        if (!service.updateAvailable())
            return 0;
        QString error;
        if (!service.startUpdater(&error)) {
            err << "Unable to launch Tonatiuh++ MaintenanceTool: " << error << Qt::endl;
            return 1;
        }
        out << "MaintenanceTool launched for the complete Tonatiuh++ installation. "
               "Finish the update there; restart Tonatiuh++ manually afterward." << Qt::endl;
        return 0;
    }

    return printUsageError(QString("Unknown headless command: %1.").arg(command));
}

int HeadlessCommandRunner::validateScene(const QString& fileName) const
{
    QTextStream out(stdout);
    QTextStream err(stderr);

#ifdef TPP_NATIVE_CLI_ONLY
    QString errorMessage;
    if (!ScientificProjectReader::read(fileName, &errorMessage,
            ScientificProjectReader::TrackerPolicy::UseStoredPlacements)) {
        err << "Scene validation failed: " << errorMessage << Qt::endl;
        return 1;
    }
#else
    TonatiuhCore::initializeCoin();
    CorePluginRegistry plugins;
    initializeSceneServices(fileName, &plugins);

    LoadedScene scene;
    QString errorMessage;
    if (!SceneLoader::readFile(fileName, &scene, &errorMessage)) {
        err << "Scene validation failed: " << errorMessage << Qt::endl;
        return 1;
    }

#endif
    out << "Scene validation succeeded: " << QFileInfo(fileName).absoluteFilePath() << Qt::endl;
    return 0;
}

int HeadlessCommandRunner::listSurfaces(const QStringList& args) const
{
    if (args.size() != 3 || args[0].isEmpty() || args[0].startsWith('-') || args[1] != "--output" ||
        args[2].isEmpty() || args[2].startsWith("--"))
        return printUsageError("list-surfaces requires a scene path and --output FILE.");
    QTextStream err(stderr);
    const QString catalogPath = QFileInfo(args[2]).absoluteFilePath();
    if (QFileInfo::exists(catalogPath) || QFileInfo(catalogPath).isSymLink())
        return printUsageError("Catalog output must be a new file.");
#ifdef TPP_NATIVE_CLI_ONLY
    QString error;
    auto scene = ScientificProjectReader::read(args[0], &error,
        ScientificProjectReader::TrackerPolicy::UseStoredPlacements);
    if (!scene) {
        err << "Scene load failed: " << error << Qt::endl;
        return 1;
    }
    const auto urls = NativeScientificSession::catalog(scene->layout());
#else
    TonatiuhCore::initializeCoin();
    CorePluginRegistry plugins;
    initializeSceneServices(args[0], &plugins);
    LoadedScene scene;
    QString error;
    if (!SceneLoader::readFile(args[0], &scene, &error)) {
        err << "Scene load failed: " << error << Qt::endl;
        return 1;
    }
    const SceneInstanceTree tree = SceneInstanceBuilder::build(scene.get());
    if (!tree.layoutRoot) {
        err << "Scene has no layout." << Qt::endl;
        return 1;
    }
    const auto urls = SurfacePowerFiles::catalog(tree.layoutRoot);
#endif
    QJsonArray rows;
    for (auto it = urls.cbegin(); it != urls.cend(); ++it)
        rows.append(QJsonObject{{"surface_url", it.key()}, {"occurrence_count", it.value()},
                                {"selectable", it.value() == 1 && !it.key().isEmpty()}});
    QJsonObject catalog{{"schema_version", 1},
        {"scene_file", QFileInfo(args[0]).absoluteFilePath()}, {"surfaces", rows}};
#ifdef TPP_NATIVE_CLI_ONLY
    catalog.insert("scientific_backend", "native");
#endif
    if (!SurfacePowerFiles::writeNewJson(catalogPath, catalog, &error)) {
        err << error << Qt::endl;
        return 1;
    }
    QTextStream out(stdout);
    out << "Surface catalog: " << catalogPath << Qt::endl;
    return 0;
}

int HeadlessCommandRunner::surfacePowerJob(const QStringList& args) const
{
    if (args.size() != 1 || args[0].startsWith("--"))
        return printUsageError("surface-power requires one JSON job file.");
    SurfacePowerFiles::Job job;
    QString error;
    if (!SurfacePowerFiles::readJob(args[0], &job, &error))
        return printUsageError(error);
    TraceSceneArguments parsed;
    parsed.sceneFileName = job.sceneFile;
    parsed.rays = job.configuration.rays;
    parsed.seed = static_cast<ulong>(job.configuration.masterSeed);
    parsed.hasRays = parsed.hasSeed = parsed.noExport = true;
    parsed.surfacePowerTargets = std::move(job.configuration.surfacePowerTargets);
    parsed.surfacePowerOutputDirectory = job.outputDirectory;
    parsed.updateTrackers = job.updateTrackers;
    return traceScene(parsed);
}

int HeadlessCommandRunner::traceScene(const QStringList& args) const
{
    TraceSceneArguments parsed;
    QString errorMessage;
    if (!parseTraceSceneArguments(args, &parsed, &errorMessage))
        return printUsageError(errorMessage);
    return traceScene(parsed);
}

int HeadlessCommandRunner::traceScene(const TraceSceneArguments& parsed) const
{
    QTextStream out(stdout);
    QTextStream err(stderr);
    QString errorMessage;

    const bool fileResults = !parsed.surfacePowerOutputDirectory.isEmpty();
    if (fileResults && !SurfacePowerFiles::validateNewResultDirectory(parsed.surfacePowerOutputDirectory, &errorMessage))
        return printUsageError(errorMessage);

#ifdef TPP_NATIVE_CLI_ONLY
    const QString sceneFilePath = QFileInfo(parsed.sceneFileName).absoluteFilePath();
    NativeScientificSession session;
    SimulationConfig config;
    config.rays = parsed.rays;
    config.masterSeed = parsed.seed;
    config.surfacePowerTargets = parsed.surfacePowerTargets;
    const NativePhotonExportOptions photons{parsed.photonExportDirectory, parsed.photonFileName,
        parsed.photonFileSize, parsed.photonSurfaceUrls};
    if (!session.prepare(parsed.sceneFileName, config, parsed.updateTrackers, &errorMessage, {}, photons)) {
        err << "Trace failed: " << errorMessage << Qt::endl;
        return 1;
    }
    out << "scientific_backend: native" << Qt::endl;
    if (!fileResults) {
        out << "Tracing scene: " << sceneFilePath << Qt::endl;
        out << "scene_file: " << sceneFilePath << Qt::endl;
        out << "rays: " << parsed.rays << Qt::endl;
        out << "seed: " << parsed.seed << Qt::endl;
        out << "photon_export: " << (!parsed.photonExportDirectory.isEmpty() ? "true" : "false") << Qt::endl;
        out << "export_path: " << (parsed.photonExportDirectory.isEmpty()
            ? QStringLiteral("none") : parsed.photonExportDirectory) << Qt::endl;
        if (parsed.updateTrackers) out << "tracker_update: enabled" << Qt::endl;
    }
    out << "Tracing " << parsed.rays << " rays..." << Qt::endl;
    if (!session.start(&errorMessage) || !session.waitForFinished(&errorMessage)) {
        err << "Trace failed: " << errorMessage << Qt::endl;
        return 1;
    }
    const auto& result = session.result();
#else
    TonatiuhCore::initializeCoin();
    auto plugins = std::make_shared<CorePluginRegistry>();
    initializeSceneServices(parsed.sceneFileName, plugins.get());

    auto scene = std::make_shared<LoadedScene>();
    if (!SceneLoader::readFile(parsed.sceneFileName, scene.get(), &errorMessage)) {
        err << "Scene load failed: " << errorMessage << Qt::endl;
        return 1;
    }

    const QString sceneFilePath = QFileInfo(parsed.sceneFileName).absoluteFilePath();
    if (!fileResults) {
        out << "Tracing scene: " << sceneFilePath << Qt::endl;
        out << "scene_file: " << sceneFilePath << Qt::endl;
        out << "rays: " << parsed.rays << Qt::endl;
        out << "seed: " << parsed.seed << Qt::endl;
        out << "photon_export: " << (!parsed.photonExportDirectory.isEmpty() ? "true" : "false") << Qt::endl;
        out << "export_path: " << (parsed.photonExportDirectory.isEmpty()
            ? QStringLiteral("none") : parsed.photonExportDirectory) << Qt::endl;
        if (parsed.updateTrackers)
            out << "tracker_update: enabled" << Qt::endl;
    }

    // Retain exporter, plugin, settings and buffer until tracing is finished.
    // --no-export keeps the original non-recording headless path intact.
    auto photonPlugin = std::make_shared<PhotonExporterPlugin>();
    PhotonsSettings photonSettings{};
    std::shared_ptr<PhotonsBuffer> photonBuffer;
    if (!parsed.photonExportDirectory.isEmpty()) {
        if (!createPhotonFileExporter(parsed.photonExportDirectory,
                    TonatiuhCore::pluginSearchPaths(QCoreApplication::applicationDirPath()),
                    parsed.photonFileName, parsed.photonFileSize,
                    parsed.photonSurfaceUrls, photonPlugin.get(),
                    &photonSettings, &errorMessage)) {
            err << "Photon export failed: " << errorMessage << Qt::endl;
            return 1;
        }
        photonBuffer = std::make_shared<PhotonsBuffer>(100000);
        if (!photonBuffer->setExporter(photonPlugin->exporter.get())) {
            err << "Photon export failed to initialize the output." << Qt::endl;
            return 1;
        }
    }

    SimulationSession session;
    session.retainResource(plugins);
    session.retainResource(scene);
    session.retainResource(photonPlugin);
    session.retainResource(photonBuffer);
    TextProgressReporter progress(fileResults ? nullptr : &out);
    HeadlessTracePreparationInput preparationInput;
    preparationInput.scene = scene->get();
    preparationInput.photonBuffer = photonBuffer.get();
    preparationInput.exportSurfaceUrls = parsed.photonSurfaceUrls;
    preparationInput.configuration.rays = parsed.rays;
    preparationInput.configuration.masterSeed = parsed.seed;
    preparationInput.configuration.surfacePowerTargets = parsed.surfacePowerTargets;
    preparationInput.updateTrackers = parsed.updateTrackers;
    preparationInput.progress = progress;
    if (!session.prepareHeadless(preparationInput, &errorMessage)) {
        err << "Trace failed: " << errorMessage << Qt::endl;
        return 1;
    }
    if (fileResults)
        out << "Tracing " << parsed.rays << " rays..." << Qt::endl;
    else
        progress("Starting ray loop.");
    if (!session.start(&errorMessage) || !session.waitForFinished(&errorMessage)) {
        err << "Trace failed: " << errorMessage << Qt::endl;
        return 1;
    }
    const RayTraceExecutorResult& result = session.result();

    if (photonBuffer &&
        !photonBuffer->endExport(result.powerPerRay)) {
        err << "Photon export failed to finish writing." << Qt::endl;
        return 1;
    }
#endif
    if (fileResults) {
        if (session.state() != decltype(session)::State::Completed || result.surfacePower.empty()) {
            err << "Surface power trace did not complete." << Qt::endl;
            return 1;
        }
        if (!SurfacePowerFiles::saveSurfacePowerResults(parsed.surfacePowerOutputDirectory, sceneFilePath, parsed.seed,
                                     parsed.updateTrackers, !parsed.photonExportDirectory.isEmpty(), result, &errorMessage)) {
            err << errorMessage << Qt::endl;
            return 1;
        }
        out << "Surface power results: " << parsed.surfacePowerOutputDirectory << Qt::endl;
        return 0;
    }

    if (!result.surfacePower.empty())
        out << "surface_power: " << QString::fromUtf8(
            QJsonDocument(SurfacePowerFiles::integratedSurfacePowerJson(result)).toJson(QJsonDocument::Compact))
            << Qt::endl;

    out.setRealNumberNotation(QTextStream::FixedNotation);
    out.setRealNumberPrecision(6);
    out << "Trace completed." << Qt::endl;
    out << "rays_traced: " << result.raysTraced << Qt::endl;
    out << "elapsed_seconds: " << result.elapsedSeconds << Qt::endl;
    out << "rays_per_second: " << result.raysPerSecond << Qt::endl;
    out << "worker_count: " << result.workerCount << Qt::endl;
    out << "chunk_count: " << result.chunkCount << Qt::endl;
    out << "chunk_size: " << result.chunkSize << Qt::endl;
#ifdef TPP_NATIVE_CLI_ONLY
    out << "surface_absorbed: " << result.energyBudget.surfaceAbsorbed << Qt::endl;
    out << "air_absorbed: " << result.energyBudget.airAbsorbed << Qt::endl;
    out << "escaped: " << result.energyBudget.escaped << Qt::endl;
    out << "power_per_ray_w: " << result.powerPerRay << Qt::endl;
#endif
    return 0;
}

int HeadlessCommandRunner::benchmark(const QStringList& args) const
{
    QTextStream err(stderr);

    if (args.size() != 1)
        return printUsageError("benchmark requires exactly one benchmark config JSON file path.");

    BenchmarkRunner benchmarkRunner;
    QString errorMessage;
    const QString sceneFileName = benchmarkRunner.sceneFileName(args[0], &errorMessage);
    if (sceneFileName.isEmpty()) {
        err << "Benchmark configuration failed: " << errorMessage << Qt::endl;
        return 1;
    }

#ifdef TPP_NATIVE_CLI_ONLY
    const int result = benchmarkRunner.run(args[0], nullptr, &errorMessage);
#else
    TonatiuhCore::initializeCoin();
    CorePluginRegistry plugins;
    initializeSceneServices(sceneFileName, &plugins);

    LoadedScene scene;
    if (!SceneLoader::readFile(sceneFileName, &scene, &errorMessage)) {
        err << "Scene load failed: " << errorMessage << Qt::endl;
        return 1;
    }

    const int result = benchmarkRunner.run(args[0], scene.get(), &errorMessage);
#endif
    if (result != 0)
        err << "Benchmark failed: " << errorMessage << Qt::endl;
    return result;
}

int HeadlessCommandRunner::runScript(const QStringList& args) const
{
    if (args.size() != 1)
        return printUsageError("run-script requires exactly one script file path.");

    HeadlessScriptHost host;
    return host.runScript(args[0]);
}

#ifndef TPP_NATIVE_CLI_ONLY
void HeadlessCommandRunner::initializeSceneServices(const QString& fileName, CorePluginRegistry* plugins) const
{
    if (plugins)
        plugins->loadScenePlugins(TonatiuhCore::pluginSearchPaths(QCoreApplication::applicationDirPath()));
    TonatiuhCore::setProjectSearchPaths(fileName);
}

#endif

bool HeadlessCommandRunner::parseTraceSceneArguments(const QStringList& args, TraceSceneArguments* parsed, QString* errorMessage) const
{
    if (parsed)
        *parsed = TraceSceneArguments();

    if (!parsed)
        return failParse(errorMessage, "Internal argument parser error.");
    if (args.isEmpty())
        return failParse(errorMessage, "trace-scene requires a scene file path.");

    parsed->sceneFileName = args[0];
    if (parsed->sceneFileName.startsWith("--"))
        return failParse(errorMessage, "trace-scene requires a scene file path before options.");

    for (int i = 1; i < args.size(); ++i) {
        const QString option = args[i];

        if (option == "--rays") {
            if (parsed->hasRays)
                return failParse(errorMessage, "--rays was specified more than once.");
            if (++i >= args.size())
                return failParse(errorMessage, "--rays requires a positive integer value.");
            if (!parseUnsignedLongOption("--rays", args[i], false, &parsed->rays, errorMessage))
                return false;
            parsed->hasRays = true;
        } else if (option == "--seed") {
            if (parsed->hasSeed)
                return failParse(errorMessage, "--seed was specified more than once.");
            if (++i >= args.size())
                return failParse(errorMessage, "--seed requires an integer value.");
            if (!parseUnsignedLongOption("--seed", args[i], true, &parsed->seed, errorMessage))
                return false;
            parsed->hasSeed = true;
        } else if (option == "--no-export") {
            if (parsed->noExport || !parsed->photonExportDirectory.isEmpty())
                return failParse(errorMessage, "--no-export conflicts with a photon export selection.");
            parsed->noExport = true;
        } else if (option == "--photon-export-dir") {
            if (parsed->noExport || !parsed->photonExportDirectory.isEmpty())
                return failParse(errorMessage, "--photon-export-dir conflicts with an export selection.");
            if (++i >= args.size() || args[i].isEmpty() || args[i].startsWith("--"))
                return failParse(errorMessage, "--photon-export-dir requires a directory path.");
            parsed->photonExportDirectory = args[i];
        } else if (option == "--photon-file-name") {
            if (parsed->hasPhotonFileName)
                return failParse(errorMessage, "--photon-file-name was specified more than once.");
            if (++i >= args.size() || args[i].isEmpty() || args[i].startsWith("--"))
                return failParse(errorMessage, "--photon-file-name requires a basename.");
            parsed->photonFileName = args[i];
            parsed->hasPhotonFileName = true;
        } else if (option == "--photon-file-size") {
            if (parsed->hasPhotonFileSize)
                return failParse(errorMessage, "--photon-file-size was specified more than once.");
            if (++i >= args.size() || args[i].isEmpty())
                return failParse(errorMessage, "--photon-file-size requires -1 or a positive integer.");
            parsed->photonFileSize = args[i];
            parsed->hasPhotonFileSize = true;
        } else if (option == "--photon-surface") {
            if (++i >= args.size() || args[i].isEmpty() || args[i].startsWith("--"))
                return failParse(errorMessage, "--photon-surface requires a scene surface URL.");
            if (parsed->photonSurfaceUrls.contains(args[i]))
                return failParse(errorMessage, "--photon-surface URL was specified more than once.");
            parsed->photonSurfaceUrls.append(args[i]);
        } else if (option == "--surface-power") {
            if (++i >= args.size() || args[i].isEmpty() || args[i].startsWith("--"))
                return failParse(errorMessage, "--surface-power requires a scene surface URL and front or back.");
            const QString url = args[i];
            if (++i >= args.size() || (args[i] != "front" && args[i] != "back"))
                return failParse(errorMessage, "--surface-power requires an explicit side: front or back.");
            const bool isFront = args[i] == "front";
            for (const auto& selected : parsed->surfacePowerTargets)
                if (selected.surfaceUrl == url && selected.isFront == isFront)
                    return failParse(errorMessage, "--surface-power URL and side were specified more than once.");
            parsed->surfacePowerTargets.emplace_back(url, isFront);
        } else if (option == "--surface-power-output-dir") {
            if (!parsed->surfacePowerOutputDirectory.isEmpty())
                return failParse(errorMessage, "--surface-power-output-dir was specified more than once.");
            if (++i >= args.size() || args[i].trimmed().isEmpty() || args[i].startsWith("--"))
                return failParse(errorMessage, "--surface-power-output-dir requires a new directory path.");
            parsed->surfacePowerOutputDirectory = QDir::cleanPath(QFileInfo(args[i]).absoluteFilePath());
        } else if (option == "--update-trackers") {
            if (parsed->updateTrackers)
                return failParse(errorMessage, "--update-trackers was specified more than once.");
            parsed->updateTrackers = true;
        } else {
            return failParse(errorMessage, QString("Unknown trace-scene option: %1.").arg(option));
        }
    }

    if (!parsed->surfacePowerOutputDirectory.isEmpty() && parsed->surfacePowerTargets.empty())
        return failParse(errorMessage, "--surface-power-output-dir requires at least one --surface-power selection.");
    if (!parsed->hasRays)
        return failParse(errorMessage, "trace-scene requires --rays N.");
    if (!parsed->hasSeed)
        return failParse(errorMessage, "trace-scene requires --seed S.");
    if (!parsed->noExport && parsed->photonExportDirectory.isEmpty())
        return failParse(errorMessage, "trace-scene requires --no-export or --photon-export-dir PATH.");
    if (!parsed->photonSurfaceUrls.isEmpty() && parsed->photonExportDirectory.isEmpty())
        return failParse(errorMessage, "--photon-surface requires --photon-export-dir PATH.");
    if ((parsed->hasPhotonFileName || parsed->hasPhotonFileSize) &&
        parsed->photonExportDirectory.isEmpty())
        return failParse(errorMessage, "File options require --photon-export-dir PATH.");
    if (!parsed->photonExportDirectory.isEmpty()) {
        if (!PhotonExportFileService::validateFileOptions(
                parsed->photonFileName, parsed->photonFileSize, errorMessage))
            return false;
    }

    return true;
}

bool HeadlessCommandRunner::parseUnsignedLongOption(const QString& optionName, const QString& value, bool allowZero, ulong* parsed, QString* errorMessage) const
{
    bool ok = false;
    const qulonglong parsedValue = value.toULongLong(&ok);
    if (!ok) {
        if (errorMessage)
            *errorMessage = QString("%1 requires an integer value.").arg(optionName);
        return false;
    }

    if (!allowZero && parsedValue == 0) {
        if (errorMessage)
            *errorMessage = QString("%1 requires a positive integer value.").arg(optionName);
        return false;
    }

    if (parsedValue > std::numeric_limits<ulong>::max()) {
        if (errorMessage)
            *errorMessage = QString("%1 value is too large for this build.").arg(optionName);
        return false;
    }

    if (parsed)
        *parsed = static_cast<ulong>(parsedValue);
    return true;
}

void HeadlessCommandRunner::printUsage() const
{
    QTextStream out(stdout);
    out << "Tonatiuh++ headless mode" << Qt::endl;
#ifdef TPP_NATIVE_CLI_ONLY
    out << "Native scientific backend (no Coin3D). Supported ASCII projects only. "
           "Supports native File photon export; unsupported authored nodes require the compatibility build." << Qt::endl;
#endif
    out << Qt::endl;
    out << "Usage:" << Qt::endl;
    out << "  tonatiuhpp-cli --help" << Qt::endl;
    out << "  tonatiuhpp-cli validate-scene <scene.tnhpp>" << Qt::endl;
    out << "  tonatiuhpp-cli trace-scene <scene.tnhpp> --rays N --seed S (--no-export | --photon-export-dir DIR)\n"
           "      [--update-trackers] [--surface-power URL front|back]... [--surface-power-output-dir DIR]" << Qt::endl;
    out << "  tonatiuhpp-cli list-surfaces <scene.tnhpp> --output FILE" << Qt::endl;
    out << "  tonatiuhpp-cli surface-power <job.json>" << Qt::endl;
    out << "  tonatiuhpp-cli benchmark <benchmark_config.json>" << Qt::endl;
    out << "  tonatiuhpp-cli run-script <script.tnhpps>" << Qt::endl;
    out << "  tonatiuhpp-cli check-updates" << Qt::endl;
    out << "  tonatiuhpp-cli update" << Qt::endl;
    out << Qt::endl;
    out << "Commands:" << Qt::endl;
    out << "  validate-scene <scene.tnhpp>                         Validate that a Tonatiuh++ scene can be loaded." << Qt::endl;
    out << "  trace-scene    Trace rays; use trace-scene --help for all options." << Qt::endl;
    out << "  list-surfaces  Write the scene's optical surface URLs to a new JSON catalog." << Qt::endl;
    out << "  surface-power Run an oriented surface power analysis from a JSON job file." << Qt::endl;
    out << "  benchmark <benchmark_config.json>                  Run a headless benchmark and write JSON results." << Qt::endl;
    out << "  run-script <script.tnhpps>                         Run a script through the limited true-headless API." << Qt::endl;
    out << "  check-updates                                       Check the complete IFW installation (exit 10 if available)." << Qt::endl;
    out << "  update                                              Check and open MaintenanceTool if updates are available." << Qt::endl;
    out << "                                                      Does not silently install or restart running jobs." << Qt::endl;
    out << Qt::endl;
    out << "Headless script API:" << Qt::endl;
    out << "  print(value)" << Qt::endl;
    out << "  tn.writeJson(path, value)" << Qt::endl;
    out << "  tn.validateScene(path)" << Qt::endl;
    out << "  tn.runBenchmark(path)" << Qt::endl;
    out << "  tn.traceScene({ scene, rays, seed, noExport: true })" << Qt::endl;
    out << "  tn.runSurfacePowerAnalysis({ rays, seed, surfaces: [{ surface_url, side }],"
           " updateTrackers: false, outputDir: optionalNewDirectory })" << Qt::endl;
}

void HeadlessCommandRunner::printTraceUsage() const
{
    QTextStream out(stdout);
    out << "Usage: tonatiuhpp-cli trace-scene <scene.tnhpp> --rays N --seed S\n"
           "       (--no-export | --photon-export-dir DIR) [--update-trackers]\n"
           "       [--surface-power URL front|back]... [--surface-power-output-dir DIR]\n\n"
           "--rays N                      Positive number of rays.\n"
           "--seed S                      Nonnegative integer master seed.\n"
           "--no-export                   Disable photon export.\n"
           "--photon-export-dir DIR       Existing empty absolute directory; sufficient disk space required.\n"
           "--photon-file-name NAME       Optional File export basename.\n"
           "--photon-file-size N          Optional photons per file (-1: one file).\n"
           "--photon-surface URL          Repeatable; File export only.\n"
           "--update-trackers             Apply GUI-like tracking (opt-in).\n"
           "--surface-power URL SIDE     Repeatable; SIDE must be front or back. Never combined.\n"
           "--surface-power-output-dir DIR  New directory with archived job, JSON and CSV results; concise console output.\n"
           "                              Without this option, surface_power JSON remains on stdout.\n\n"
           "Discover URLs: tonatiuhpp-cli list-surfaces scene.tnhpp --output surfaces.json\n"
           "Example: tonatiuhpp-cli trace-scene scene.tnhpp --rays 10000 --seed 123 --no-export\n"
           "         --surface-power //Node/Shape front --surface-power-output-dir results\n"
           "For file-based jobs: tonatiuhpp-cli surface-power --help" << Qt::endl;
}

void HeadlessCommandRunner::printListSurfacesUsage() const
{
    QTextStream out(stdout);
    out << "Usage: tonatiuhpp-cli list-surfaces <scene.tnhpp> --output FILE\n"
           "Writes a new JSON catalog without tracing rays. FILE must not exist.\n"
           "Only unique URLs (selectable: true) can be selected. Specify front or back\n"
           "when creating a surface-power job; the catalog itself selects nothing." << Qt::endl;
}

void HeadlessCommandRunner::printSurfacePowerUsage() const
{
    QTextStream out(stdout);
    out << "Usage: tonatiuhpp-cli surface-power <job.json>\n"
           "Example job JSON:\n"
           "{\n"
           "  \"schema_version\": 1,\n"
           "  \"scene_file\": \"scene.tnhpp\",\n"
           "  \"rays\": 10000,\n"
           "  \"seed\": 123456789,\n"
           "  \"update_trackers\": false,\n"
           "  \"surfaces\": [{\"surface_url\": \"//Node/Shape\", \"side\": \"front\"}],\n"
           "  \"output_dir\": \"results\"\n"
           "}\n\n"
           "Paths are relative to the job file or absolute. The result directory must not exist; its parent must exist.\n"
           "Rays and seed may be exact decimal strings or safe JSON integers. Tracker updates default to false.\n"
           "Select each URL and side explicitly; no combined side. Photon export is disabled.\n"
           "Writes job.json (executed experiment), surface-power.json (authoritative) and surface-power.csv (readable table).\n"
           "Discover URLs with list-surfaces --help." << Qt::endl;
}

int HeadlessCommandRunner::printUsageError(const QString& message) const
{
    QTextStream err(stderr);
    err << message << Qt::endl;
    err << "Use tonatiuhpp-cli --help for usage." << Qt::endl;
    return 2;
}
