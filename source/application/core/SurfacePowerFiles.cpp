#include "SurfacePowerFiles.h"


#include <cmath>
#include <limits>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStringList>

#include "core/TraceResult.h"
#ifndef TPP_NATIVE_CLI_ONLY
#include "kernel/run/InstanceNode.h"
#include "kernel/scene/TShapeKit.h"
#endif

namespace SurfacePowerFiles
{
namespace {
bool failParse(QString* errorMessage, const QString& message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}

#ifndef TPP_NATIVE_CLI_ONLY
void collectSurfaceUrls(const InstanceNode* node, QMap<QString, int>& urls)
{
    if (!node || !node->getNode())
        return;
    if (node->getNode()->getTypeId() == TShapeKit::getClassTypeId())
        ++urls[node->getURL()];
    for (const InstanceNode* child : node->children())
        collectSurfaceUrls(child, urls);
}

#endif

bool readJobObject(const QString& path, QJsonObject* job, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return failParse(error, QString("Cannot open job '%1': %2").arg(path, file.errorString()));
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (file.error() != QFileDevice::NoError)
        return failParse(error, QString("Cannot read job '%1': %2").arg(path, file.errorString()));
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return failParse(error, QString("Expected a JSON job object in '%1'.").arg(path));
    *job = doc.object();
    return true;
}

bool onlyKeys(const QJsonObject& object, const QStringList& allowed, QString* error)
{
    for (const QString& key : object.keys())
        if (!allowed.contains(key))
            return failParse(error, QString("Unknown job field '%1'.").arg(key));
    return true;
}

// Accept convenient JSON integers in the exact IEEE-754 integer range and
// decimal strings for larger values; the existing CLI enforces platform limits.
QString jobInteger(const QJsonValue& value)
{
    if (value.isString()) {
        const QString digits = value.toString();
        if (digits.isEmpty())
            return {};
        for (const QChar ch : digits)
            if (ch < QLatin1Char('0') || ch > QLatin1Char('9'))
                return {};
        return digits;
    }
    const double n = value.toDouble(-1.);
    if (!std::isfinite(n) || n < 0. || n > 9007199254740991. || std::floor(n) != n)
        return {};
    return QString::number(static_cast<qulonglong>(n));
}

bool writeNewFile(const QString& path, const QByteArray& data, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return failParse(error, QString("Cannot create JSON file '%1': %2").arg(path, file.errorString()));
    if (file.write(data) == data.size() && file.flush()) {
        file.close();
        if (file.error() == QFileDevice::NoError)
            return true;
    }
    const QString message = file.errorString();
    file.close();
    QFile::remove(path);
    return failParse(error, QString("Cannot write JSON file '%1': %2").arg(path, message));
}

bool saveResultFile(const QString& path, const QByteArray& data, QString* error)
{
    // The directory was exclusively created for this completed run.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return failParse(error, QString("Cannot write result '%1': %2").arg(path, file.errorString()));
    return true;
}

QString csvField(QString value)
{
    value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"") + value + QStringLiteral("\"");
}

QJsonObject surfacePowerJson(const RayTraceExecutorResult& result,
                             const SurfacePowerCounts& counts)
{
    const auto watts = result.powerWatts(counts);
    // Decimal strings preserve exact counts even for JSON readers using doubles.
    return QJsonObject{
        {"incident_count", QString::number(static_cast<qulonglong>(counts.incident()))},
        {"absorbed_count", QString::number(static_cast<qulonglong>(counts.absorbed))},
        {"reflected_count", QString::number(static_cast<qulonglong>(counts.reflected))},
        {"transmitted_count", QString::number(static_cast<qulonglong>(counts.transmitted))},
        {"incident_w", watts.incident},
        {"absorbed_w", watts.absorbed},
        {"reflected_w", watts.reflected},
        {"transmitted_w", watts.transmitted}
    };
}

}

#ifndef TPP_NATIVE_CLI_ONLY
QMap<QString, int> catalog(const InstanceNode* layoutRoot)
{
    QMap<QString, int> urls;
    collectSurfaceUrls(layoutRoot, urls);
    return urls;
}

#endif

bool parseAnalysisParameters(const QJsonObject& document, SimulationConfig* configuration,
                             bool* updateTrackers, QString* error)
{
    if (!configuration || !updateTrackers)
        return failParse(error, "Missing surface-power parameter destination.");
    const QString rays = jobInteger(document.value("rays"));
    const QString seed = jobInteger(document.value("seed"));
    const QJsonValue trackers = document.value("update_trackers");
    const QJsonValue surfaces = document.value("surfaces");
    if (rays.isEmpty() || seed.isEmpty() ||
        (!trackers.isUndefined() && !trackers.isBool()) ||
        !surfaces.isArray() || surfaces.toArray().isEmpty())
        return failParse(error, "Invalid surface-power parameters: require positive ray count, seed and selected sides.");

    bool raysOk = false, seedOk = false;
    const qulonglong rayCount = rays.toULongLong(&raysOk);
    const qulonglong masterSeed = seed.toULongLong(&seedOk);
    if (!raysOk || !seedOk || rayCount == 0 || rayCount > std::numeric_limits<ulong>::max() ||
        masterSeed > std::numeric_limits<ulong>::max())
        return failParse(error, "Ray count or seed is outside the supported integer range.");

    SimulationConfig parsed;
    parsed.rays = static_cast<ulong>(rayCount);
    parsed.masterSeed = masterSeed;
    QMap<QString, int> selected;
    for (const QJsonValue& value : surfaces.toArray()) {
        if (!value.isObject())
            return failParse(error, "Each selected surface must be an object with surface_url and side.");
        const QJsonObject row = value.toObject();
        if (!onlyKeys(row, {"surface_url", "side"}, error))
            return false;
        const QString url = row.value("surface_url").toString();
        const QString side = row.value("side").toString();
        if (url.isEmpty() || url.startsWith("--") || (side != "front" && side != "back"))
            return failParse(error, "Each selected surface requires a URL and explicit side: front or back.");
        const int bit = side == "front" ? 1 : 2;
        if (selected.value(url) & bit)
            return failParse(error, "A surface URL and side were specified more than once.");
        selected[url] |= bit;
        parsed.surfacePowerTargets.emplace_back(url, side == "front");
    }
    *configuration = std::move(parsed);
    *updateTrackers = trackers.toBool();
    return true;
}

bool parseJob(const QJsonObject& document, const QString& baseDirectory, Job* job, QString* error, bool allowInMemory)
{
    const bool inMemory = document.value("schema_version").toDouble() == 2.;
    if (inMemory && !allowInMemory)
        return failParse(error, "In-memory experiment requires the live GUI scene; no saved scene is available for CLI replay.");
    QStringList keys{"schema_version", "scene_file", "rays", "seed",
                     "update_trackers", "surfaces", "output_dir"};
    if (inMemory)
        keys << "scene_source" << "source_scene_file" << "cli_replayable";
    if (!job || !onlyKeys(document, keys, error))
        return false;
    const QJsonValue source = document.value("source_scene_file");
    if (inMemory && (document.value("scene_source").toString() != "in_memory" ||
        !document.value("scene_file").isNull() ||
        !document.value("cli_replayable").isBool() || document.value("cli_replayable").toBool() ||
        (!source.isNull() && (!source.isString() || source.toString().trimmed().isEmpty()))))
        return failParse(error, "Invalid in-memory experiment provenance.");
    const QString scene = document.value("scene_file").toString();
    const QString output = document.value("output_dir").toString();
    if ((!inMemory && (document.value("schema_version").toDouble() != 1. || scene.trimmed().isEmpty())) ||
        output.trimmed().isEmpty())
        return failParse(error, "Invalid surface-power job: require scene and output directory.");

    Job parsed;
    const QDir base(baseDirectory);
    parsed.inMemoryScene = inMemory;
    if (inMemory) {
        if (source.isString())
            parsed.sourceSceneFile = QDir::cleanPath(base.absoluteFilePath(source.toString()));
    } else {
        parsed.sceneFile = QDir::cleanPath(base.absoluteFilePath(scene));
    }
    parsed.outputDirectory = QDir::cleanPath(base.absoluteFilePath(output));
    if (!parseAnalysisParameters(document, &parsed.configuration, &parsed.updateTrackers, error))
        return false;
    *job = std::move(parsed);
    return true;
}

bool readJob(const QString& path, Job* job, QString* error, bool allowInMemory)
{
    QJsonObject document;
    return readJobObject(path, &document, error) &&
        parseJob(document, QFileInfo(path).absolutePath(), job, error, allowInMemory);
}

QJsonObject jobJson(const Job& job)
{
    QJsonArray rows;
    for (const auto& target : job.configuration.surfacePowerTargets)
        rows.append(QJsonObject{{"surface_url", target.surfaceUrl},
                                {"side", target.isFront ? QStringLiteral("front") : QStringLiteral("back")}});
    QJsonObject document{{"schema_version", 1}, {"scene_file", job.sceneFile},
        {"output_dir", job.outputDirectory},
        {"rays", QString::number(static_cast<qulonglong>(job.configuration.rays))},
        {"seed", QString::number(static_cast<qulonglong>(job.configuration.masterSeed))},
        {"update_trackers", job.updateTrackers}, {"surfaces", rows}};
    if (job.inMemoryScene) {
        document.insert("schema_version", 2);
        document.insert("scene_source", "in_memory");
        document.insert("scene_file", QJsonValue(QJsonValue::Null));
        document.insert("source_scene_file", job.sourceSceneFile.isEmpty()
            ? QJsonValue(QJsonValue::Null) : QJsonValue(job.sourceSceneFile));
        document.insert("cli_replayable", false);
    }
    return document;
}

bool writeNewJson(const QString& path, const QJsonObject& document, QString* error)
{
    return writeNewFile(path, QJsonDocument(document).toJson(QJsonDocument::Indented), error);
}

bool validateNewResultDirectory(const QString& path, QString* error)
{
    const QFileInfo info(path);
    if (info.exists() || info.isSymLink() || !info.absoluteDir().exists())
        return failParse(error, QString("Result directory '%1' must not exist and its parent must exist.").arg(path));
    return true;
}

QJsonObject integratedSurfacePowerJson(const RayTraceExecutorResult& result)
{
    QJsonArray surfaces;
    for (const auto& surface : result.surfacePower) {
        auto row = surfacePowerJson(result, surface.counts);
        row.insert("surface_url", surface.surfaceUrl);
        row.insert("side", surface.isFront ? QStringLiteral("front") : QStringLiteral("back"));
        surfaces.append(row);
    }
    QJsonObject json{
        {"schema_version", 2},
        {"input_power_w", result.inputPowerWatts()},
        {"power_per_ray_w", result.powerPerRay},
        {"surfaces", surfaces}
    };
    if (!result.scientificBackend.isEmpty()) json.insert("scientific_backend", result.scientificBackend);
    return json;
}

bool saveSurfacePowerResults(const QString& directory, const QString& scenePath,
                             ulong seed, bool updateTrackers, bool photonExport,
                             const RayTraceExecutorResult& result, QString* error,
                             bool liveScene, bool inMemoryScene, const QString& sourceSceneFile)
{
    if (!validateNewResultDirectory(directory, error))
        return false;
    if (!QDir().mkdir(directory))
        return failParse(error, QString("Cannot create result directory '%1'.").arg(directory));
    const QDir output(directory);
    QJsonObject document = integratedSurfacePowerJson(result);
    QJsonObject run{
        {"scene_file", inMemoryScene ? QJsonValue(QJsonValue::Null) : QJsonValue(scenePath)},
        {"execution_scene", liveScene ? "live" : "file"},
        {"rays_traced", QString::number(static_cast<qulonglong>(result.raysTraced))},
        {"seed", QString::number(static_cast<qulonglong>(seed))},
        {"update_trackers", updateTrackers}, {"photon_export", photonExport},
        {"elapsed_seconds", result.elapsedSeconds}, {"rays_per_second", result.raysPerSecond},
        {"worker_count", result.workerCount},
        {"chunk_count", QString::number(result.chunkCount)},
        {"chunk_size", QString::number(static_cast<qulonglong>(result.chunkSize))}
    };
    if (inMemoryScene) {
        run.insert("scene_source", "in_memory");
        run.insert("source_scene_file", sourceSceneFile.isEmpty()
            ? QJsonValue(QJsonValue::Null) : QJsonValue(sourceSceneFile));
        run.insert("cli_replayable", false);
    }
    document.insert("run", run);
    const QStringList fields{"incident_count", "absorbed_count", "reflected_count", "transmitted_count",
                             "incident_w", "absorbed_w", "reflected_w", "transmitted_w"};
    QString csv = QStringLiteral("surface_url,side,") + fields.join(QLatin1Char(','))
        + QStringLiteral(",input_power_w,power_per_ray_w,absorbed_fraction_of_input\n");
    for (const QJsonValue& value : document.value("surfaces").toArray()) {
        const QJsonObject row = value.toObject();
        csv += csvField(row.value("surface_url").toString()) + QLatin1Char(',') + row.value("side").toString();
        for (const QString& field : fields) {
            const QJsonValue cell = row.value(field);
            csv += QLatin1Char(',') + (cell.isString() ? cell.toString() : QString::number(cell.toDouble(), 'g', 17));
        }
        csv += QLatin1Char(',') + QString::number(result.inputPowerWatts(), 'g', 17);
        csv += QLatin1Char(',') + QString::number(result.powerPerRay, 'g', 17);
        csv += QLatin1Char(',');
        if (result.inputPowerWatts() > 0.)
            csv += QString::number(row.value("absorbed_w").toDouble() / result.inputPowerWatts(), 'g', 17);
        csv += QLatin1Char('\n');
    }
    // Archive the executed ISPA definition (a live-only descriptor when
    // the GUI has no suitable saved-file reference). Direct CLI
    // invocations may additionally export photons; the job describes only
    // the ISPA experiment, while the result metadata records photon export.
    Job job;
    job.sceneFile = scenePath;
    job.inMemoryScene = inMemoryScene;
    job.sourceSceneFile = sourceSceneFile;
    job.outputDirectory = directory;
    job.configuration.rays = result.raysTraced;
    job.configuration.masterSeed = seed;
    job.updateTrackers = updateTrackers;
    for (const auto& surface : result.surfacePower)
        job.configuration.surfacePowerTargets.emplace_back(surface.surfaceUrl, surface.isFront);

    // The authoritative scientific JSON is always published last.
    const QString jobPath = output.filePath("job.json");
    const QString csvPath = output.filePath("surface-power.csv");
    if (!saveResultFile(jobPath, QJsonDocument(jobJson(job)).toJson(QJsonDocument::Indented), error))
        return false;
    if (!saveResultFile(csvPath, csv.toUtf8(), error)) {
        QFile::remove(jobPath);
        return false;
    }
    if (!saveResultFile(output.filePath("surface-power.json"),
                        QJsonDocument(document).toJson(QJsonDocument::Indented), error)) {
        QFile::remove(csvPath);
        QFile::remove(jobPath);
        return false;
    }
    return true;
}
}
