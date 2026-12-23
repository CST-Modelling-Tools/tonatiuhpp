#include "ScriptSceneServices.h"
#include "libraries/ConstructionTiming.h"

#include <QJSEngine>
#include <QJSValueIterator>
#include <QJsonArray>
#include <QJsonObject>
#include <QFileInfo>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "script/ScriptInterceptionService.h"
#include "script/ScriptHost.h"

#include "script/NodeObject.h"
#include "core/SceneInstanceBuilder.h"
#include "core/SimulationSession.h"
#include "core/SurfacePowerFiles.h"
#include "kernel/air/AirTransmission.h"
#include "kernel/run/InstanceNode.h"

#include <Inventor/fields/SoField.h>
#include <Inventor/fields/SoSFString.h>
#include <Inventor/nodes/SoNode.h>
#include "kernel/scene/TSceneKit.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/sun/SunPosition.h"
#include "libraries/sun/sunpos.h"

namespace
{
constexpr auto kSceneServicesProperty = "__tonatiuhppSceneServices";
constexpr auto kSceneApiProperty = "__tonatiuhppSceneApi";

bool scriptFiniteNumber(const QJSValue& value, double* result)
{
    if (!result || (!value.isNumber() && !value.isString()))
        return false;
    if (value.isString() && value.toString().trimmed().isEmpty())
        return false;
    const double number = value.toNumber();
    if (!std::isfinite(number))
        return false;
    *result = number;
    return true;
}
void findScriptSceneNode(const InstanceNode* instance, const QString& url,
                         int& matches, SoNode*& target)
{
    if (!instance)
        return;
    if (instance->getURL() == url && instance->getNode()) {
        ++matches;
        target = instance->getNode();
    }
    for (const InstanceNode* child : instance->children())
        findScriptSceneNode(child, url, matches, target);
}

bool scriptIntegralInRange(const QJSValue& value, double minimum, double maximum)
{
    if (!value.isNumber())
        return false;
    const double number = value.toNumber();
    return std::isfinite(number) && std::floor(number) == number
        && number >= minimum && number <= maximum;
}

bool scriptIntegerField(double value)
{
    return value == std::floor(value)
        && value >= static_cast<double>(std::numeric_limits<int>::min())
        && value <= static_cast<double>(std::numeric_limits<int>::max());
}
}

ScriptSceneServices* ScriptSceneServices::forObject(QObject* object)
{
    QJSEngine* engine = object ? qjsEngine(object) : nullptr;
    if (!engine)
        return nullptr;
    return qobject_cast<ScriptSceneServices*>(
        engine->globalObject().property(kSceneServicesProperty).toQObject());
}

QJSValue ScriptSceneServices::fail(const QString& message) const
{
    if (auto* engine = qjsEngine(this))
        engine->throwError(message);
    return QJSValue();
}

QJSValue ScriptSceneServices::runSurfacePowerAnalysis(const QJSValue& options)
{
    const QString prefix = QStringLiteral("tn.runSurfacePowerAnalysis: ");
    if (!options.isObject() || options.isArray() || options.isCallable())
        return fail(prefix + "Expected an options object.");
    QJsonObject parameters;
    QString outputDirectory;
    QJSValueIterator fields(options);
    while (fields.hasNext()) {
        fields.next();
        const QString name = fields.name();
        const QJSValue value = fields.value();
        if (name == "rays" || name == "seed") {
            if (value.isNumber())
                parameters.insert(name, value.toNumber());
            else if (value.isString())
                parameters.insert(name, value.toString());
            else
                return fail(prefix + name + " must be an integer or decimal string.");
        } else if (name == "updateTrackers") {
            if (!value.isBool())
                return fail(prefix + "updateTrackers must be a boolean.");
            parameters.insert("update_trackers", value.toBool());
        } else if (name == "outputDir") {
            auto* host = qobject_cast<ScriptHost*>(parent());
            if (!host || !value.isString() || value.toString().trimmed().isEmpty())
                return fail(prefix + "outputDir must be a non-empty path.");
            outputDirectory = host->resolvePath(value.toString());
        } else if (name == "surfaces") {
            if (!value.isArray())
                return fail(prefix + "surfaces must be an array.");
            QJsonArray rows;
            const quint32 count = value.property("length").toUInt();
            for (quint32 i = 0; i < count; ++i) {
                const QJSValue row = value.property(i);
                if (!row.isObject() || row.isArray() || row.isCallable())
                    return fail(prefix + "Each surface must be an object.");
                QJsonObject target;
                QJSValueIterator rowFields(row);
                while (rowFields.hasNext()) {
                    rowFields.next();
                    const QString key = rowFields.name();
                    if ((key != "surface_url" && key != "side") || !rowFields.value().isString())
                        return fail(prefix + "Each surface requires only surface_url and side strings.");
                    target.insert(key, rowFields.value().toString());
                }
                rows.append(target);
            }
            parameters.insert("surfaces", rows);
        } else {
            return fail(prefix + "Unknown option '" + name + "'.");
        }
    }

    SimulationConfig configuration;
    bool updateTrackers = false;
    QString error;
    if (!SurfacePowerFiles::parseAnalysisParameters(parameters, &configuration, &updateTrackers, &error))
        return fail(prefix + error);
    if (!outputDirectory.isEmpty() && !SurfacePowerFiles::validateNewResultDirectory(outputDirectory, &error))
        return fail(prefix + error);
    TSceneKit* activeScene = scene();
    auto* engine = qjsEngine(this);
    if (!activeScene || !engine)
        return fail(prefix + "Active scene is unavailable.");

    // A script call is synchronous; no event-loop reentry, scene snapshot,
    // photon export, or modifications to the host's normal Run settings.
    InstanceNode sunInstance(nullptr);
    SimulationSession session;
    if (m_layout) {
        GuiTracePreparationInput input;
        input.scene = activeScene;
        input.layoutRoot = m_layout();
        if (!input.layoutRoot)
            return fail(prefix + "Active scene layout is unavailable.");
        if (updateTrackers) {
            activeScene->updateParents();
            activeScene->updateTrackers();
        }
        input.sunInstance = &sunInstance;
        input.configuration = configuration;
        input.tracingAir = TracePreparation::effectiveTracingAir(static_cast<AirTransmission*>(
            activeScene->getPart("world.air.transmission", false)));
        if (!session.prepareGui(input, &error))
            return fail(prefix + error);
    } else {
        HeadlessTracePreparationInput input;
        input.scene = activeScene;
        input.configuration = configuration;
        input.updateTrackers = updateTrackers;
        if (!session.prepareHeadless(input, &error))
            return fail(prefix + error);
    }
    if (!session.start(&error) || !session.waitForFinished(&error) ||
        session.state() != SimulationSession::State::Completed)
        return fail(prefix + (error.isEmpty() ? QStringLiteral("Trace did not complete.") : error));

    const auto& result = session.result();
    if (!outputDirectory.isEmpty() &&
        !SurfacePowerFiles::saveSurfacePowerResults(outputDirectory, QString(),
            static_cast<ulong>(configuration.masterSeed), updateTrackers, false, result, &error,
            true, true))
        return fail(prefix + error);
    return engine->toScriptValue(SurfacePowerFiles::integratedSurfacePowerJson(result).toVariantMap());
}

QJSValue ScriptSceneServices::getScene()
{
    auto* engine = qjsEngine(this);
    TSceneKit* activeScene = scene();
    if (!engine || !activeScene)
        return fail("tn.getScene requires an active scene document.");
    auto* wrapper = new NodeObject(activeScene);
    QJSEngine::setObjectOwnership(wrapper, QJSEngine::JavaScriptOwnership);
    return engine->newQObject(wrapper);
}

QJSValue ScriptSceneServices::Clear()
{
    TONATIUHPP_CONSTRUCTION_SCOPE(timing, "script_clear_document");
    QString error;
    if (!m_clear || !m_clear(&error))
        return fail(error.isEmpty() ? "tn.Clear: scene document is unavailable." : error);
    return QJSValue();
}

QJSValue ScriptSceneServices::InsertScene(const QJSValue& value)
{
    TONATIUHPP_CONSTRUCTION_SCOPE(timing, "script_insert_document");
    auto* wrapper = qobject_cast<NodeObject*>(value.toQObject());
    if (!wrapper || !wrapper->getNode() || qjsEngine(wrapper) != qjsEngine(this))
        return fail("tn.InsertScene requires a NodeObject from this script host.");
    TSceneKit* active = scene();
    if (active && (wrapper->getNode() == active || wrapper->getNode() == active->getLayout()))
        return fail("tn.InsertScene cannot insert the active scene or its layout into itself.");
    QString error;
    if (!m_insert || !m_insert(wrapper->getNode(), &error))
        return fail(error.isEmpty() ? "tn.InsertScene: scene insertion failed." : error);
    return QJSValue();
}

QJSValue ScriptSceneServices::saveScene(const QJSValue& path)
{
    if (!path.isString() || path.toString().trimmed().isEmpty())
        return fail("tn.saveScene requires a non-empty scene file path.");
    auto* host = qobject_cast<ScriptHost*>(parent());
    if (!host || !m_save)
        return fail("tn.saveScene: scene document is unavailable.");
    const QString resolved = host->resolvePath(path.toString());
    if (QFileInfo(resolved).suffix().compare(QStringLiteral("tnhpp"), Qt::CaseInsensitive) != 0)
        return fail("tn.saveScene requires a .tnhpp file path.");
    QString error;
    if (!m_save(resolved, &error))
        return fail(QString("tn.saveScene failed: %1").arg(error));
    return QJSValue(true);
}

QJSValue ScriptSceneServices::loadScene(const QJSValue& path)
{
    if (!path.isString() || path.toString().trimmed().isEmpty())
        return fail("tn.loadScene requires a non-empty scene file path.");
    auto* host = qobject_cast<ScriptHost*>(parent());
    if (!host || !m_load)
        return fail("tn.loadScene: scene document is unavailable.");
    const QString resolved = host->resolvePath(path.toString());
    if (QFileInfo(resolved).suffix().compare(QStringLiteral("tnhpp"), Qt::CaseInsensitive) != 0)
        return fail("tn.loadScene requires a .tnhpp file path.");
    QString error;
    if (!m_load(resolved, &error))
        return fail(QString("tn.loadScene failed: %1").arg(error));
    return QJSValue(true);
}

QJSValue ScriptSceneServices::SetValue(const QJSValue& nodeUrl,
                                        const QJSValue& fieldName,
                                        const QJSValue& value)
{
    if (!nodeUrl.isString() || nodeUrl.toString().trimmed().isEmpty()
        || !fieldName.isString() || fieldName.toString().trimmed().isEmpty()
        || value.isNull() || value.isUndefined()
        || (!value.isString() && !value.isNumber() && !value.isBool())
        || value.toString().isEmpty())
        return fail("tn.SetValue requires a scene URL, field name, and non-empty field value.");

    TSceneKit* active = scene();
    if (!active)
        return fail("tn.SetValue requires an active scene.");
    const QString url = nodeUrl.toString();
    const QString fieldNameText = fieldName.toString();
    const QString fieldValue = value.toString();

    // Resolve instance URLs through the same nonvisual tree as scripted
    // interception, not the GUI SceneTreeModel. A shared Coin node can appear
    // in several locations; reject ambiguous URL names instead of guessing.
    SceneInstanceTree tree = SceneInstanceBuilder::build(active);
    int matches = 0;
    SoNode* target = nullptr;
    findScriptSceneNode(tree.sceneRoot.get(), url, matches, target);
    if (matches == 0)
        return fail(QString("tn.SetValue: no scene node at '%1'.").arg(url));
    if (matches != 1)
        return fail(QString("tn.SetValue: ambiguous scene URL '%1'.").arg(url));

    // Historical tn.SetValue edits separator TRANSFORM fields, not fields on
    // the separator kit; retain this convention in both script modes.
    if (auto* separator = dynamic_cast<TSeparatorKit*>(target))
        target = separator->getPart("transform", true);
    SoField* field = target ? target->getField(fieldNameText.toLatin1().constData()) : nullptr;
    if (!field)
        return fail(QString("tn.SetValue: unknown field '%1'.").arg(fieldNameText));

    QString error;
    if (m_writeField) {
        if (!m_writeField(target, fieldNameText, fieldValue, &error))
            return fail(error.isEmpty() ? "tn.SetValue: host rejected the field edit." : error);
    } else if (field->getTypeId() == SoSFString::getClassTypeId()) {
        static_cast<SoSFString*>(field)->setValue(fieldValue.toUtf8().constData());
    } else if (!field->set(fieldValue.toUtf8().constData())) {
        return fail(QString("tn.SetValue: invalid value for field '%1'.").arg(fieldNameText));
    }
    return QJSValue(); // Existing GUI void slot returned undefined.
}

// Phase 3B2A export control plane. No file is written and no trace is started.
QJSValue ScriptSceneServices::applyPhotonExportChange(
    const ScriptPhotonExportChange& change, const QString& method)
{
    // The historical GUI ignores most export settings until a map type is
    // selected. Preserve this initial no-op behavior in both script hosts.
    if (!m_exportState.settingsPresent &&
        change.kind != ScriptPhotonExportChange::Kind::MapType &&
        change.kind != ScriptPhotonExportChange::Kind::BufferSize &&
        change.kind != ScriptPhotonExportChange::Kind::BufferAppend)
        return QJSValue();

    QString error;
    if (m_writePhotonExport && !m_writePhotonExport(change, &error))
        return fail(error.isEmpty()
            ? QString("tn.%1: host rejected photon export setting.").arg(method) : error);
    m_exportState.apply(change); // Atomic after GUI adapter acceptance.
    return QJSValue(); // Historical GUI void setters return undefined.
}

QJSValue ScriptSceneServices::SetExportAllPhotonMap()
{
    return applyPhotonExportChange({ScriptPhotonExportChange::Kind::AllSurfaces},
                                   "SetExportAllPhotonMap");
}

QJSValue ScriptSceneServices::SetExportCoordinates(const QJSValue& enabled,
                                                   const QJSValue& global)
{
    if (!enabled.isBool() || !global.isBool())
        return fail("tn.SetExportCoordinates requires two boolean values.");
    ScriptPhotonExportChange change{ScriptPhotonExportChange::Kind::Coordinates};
    change.flag = enabled.toBool();
    change.aux = global.toBool();
    return applyPhotonExportChange(change, "SetExportCoordinates");
}

QJSValue ScriptSceneServices::SetExportIntersectionSurface(const QJSValue& enabled)
{
    if (!enabled.isBool())
        return fail("tn.SetExportIntersectionSurface requires a boolean value.");
    ScriptPhotonExportChange change{ScriptPhotonExportChange::Kind::SurfaceID};
    change.flag = enabled.toBool();
    return applyPhotonExportChange(change, "SetExportIntersectionSurface");
}

QJSValue ScriptSceneServices::SetExportIntersectionSurfaceSide(const QJSValue& enabled)
{
    if (!enabled.isBool())
        return fail("tn.SetExportIntersectionSurfaceSide requires a boolean value.");
    ScriptPhotonExportChange change{ScriptPhotonExportChange::Kind::SurfaceSide};
    change.flag = enabled.toBool();
    return applyPhotonExportChange(change, "SetExportIntersectionSurfaceSide");
}

QJSValue ScriptSceneServices::SetExportPhotonMapType(const QJSValue& name)
{
    if (!name.isString() || name.toString().trimmed().isEmpty())
        return fail("tn.SetExportPhotonMapType requires a non-empty exporter name.");
    ScriptPhotonExportChange change{ScriptPhotonExportChange::Kind::MapType};
    change.name = name.toString();
    // The GUI adapter checks plugin availability immediately; a headless
    // script stores the request for a future nonvisual exporter backend.
    return applyPhotonExportChange(change, "SetExportPhotonMapType");
}

QJSValue ScriptSceneServices::SetExportPreviousNextPhotonID(const QJSValue& enabled)
{
    if (!enabled.isBool())
        return fail("tn.SetExportPreviousNextPhotonID requires a boolean value.");
    ScriptPhotonExportChange change{ScriptPhotonExportChange::Kind::PhotonsID};
    change.flag = enabled.toBool();
    return applyPhotonExportChange(change, "SetExportPreviousNextPhotonID");
}

QJSValue ScriptSceneServices::SetExportTypeParameterValue(const QJSValue& name,
                                                          const QJSValue& value)
{
    if (!name.isString() || name.toString().trimmed().isEmpty() || !value.isString())
        return fail("tn.SetExportTypeParameterValue requires parameter name and string value.");
    ScriptPhotonExportChange change{ScriptPhotonExportChange::Kind::Parameter};
    change.name = name.toString();
    change.value = value.toString(); // Empty parameter values historically valid.
    return applyPhotonExportChange(change, "SetExportTypeParameterValue");
}

QJSValue ScriptSceneServices::AddExportSurfaceURL(const QJSValue& url)
{
    if (!url.isString() || url.toString().trimmed().isEmpty())
        return fail("tn.AddExportSurfaceURL requires a non-empty scene URL.");
    ScriptPhotonExportChange change{ScriptPhotonExportChange::Kind::AddSurface};
    change.name = url.toString();
    return applyPhotonExportChange(change, "AddExportSurfaceURL");
}

QJSValue ScriptSceneServices::SetPhotonBufferSize(const QJSValue& size)
{
    if (!size.isNumber())
        return fail("tn.SetPhotonBufferSize requires a positive integer size in range.");
    const double number = size.toNumber();
    if (!std::isfinite(number) || std::floor(number) != number || number < 1.
        || number > static_cast<double>(std::numeric_limits<uint>::max()))
        return fail("tn.SetPhotonBufferSize requires a positive integer size in range.");
    ScriptPhotonExportChange change{ScriptPhotonExportChange::Kind::BufferSize};
    change.count = static_cast<uint>(number);
    return applyPhotonExportChange(change, "SetPhotonBufferSize");
}

QJSValue ScriptSceneServices::SetPhotonBufferAppend(const QJSValue& enabled)
{
    if (!enabled.isBool())
        return fail("tn.SetPhotonBufferAppend requires a boolean value.");
    ScriptPhotonExportChange change{ScriptPhotonExportChange::Kind::BufferAppend};
    change.flag = enabled.toBool();
    return applyPhotonExportChange(change, "SetPhotonBufferAppend");
}

// Phase 3B2B1: share Run's script-facing request and error semantics.
// The GUI still owns its historical exporter/progress lifecycle; the headless
// adapter supports bounded one-shot File / No export, not append/retry yet.
QJSValue ScriptSceneServices::Run()
{
    return executeRun(std::nullopt);
}

QJSValue ScriptSceneServices::Run(const QJSValue& masterSeed)
{
    // Match the existing GUI seed parser and the Windows headless ulong range.
    // An explicit zero is significant. Reject JS coercion/truncation/NaN.
    if (!masterSeed.isNumber())
        return fail("tn.Run(seed) requires a uint32 integer master seed.");
    const double number = masterSeed.toNumber();
    if (!std::isfinite(number) || std::floor(number) != number ||
        number < 0. || number > static_cast<double>(std::numeric_limits<std::uint32_t>::max()))
        return fail("tn.Run(seed) requires a uint32 integer master seed.");
    return executeRun(static_cast<std::uint64_t>(number));
}

QJSValue ScriptSceneServices::executeRun(std::optional<std::uint64_t> masterSeed)
{
    if (!m_runExecutor)
        return fail("tn.Run: this script host has no run execution backend.");
    ScriptRunRequest request;
    request.scene = scene();
    if (!request.scene)
        return fail("tn.Run: active scene is unavailable.");
    request.explicitRays = m_scriptRunRays;
    request.rays = m_scriptRunRays.value_or(10000u);
    request.masterSeed = masterSeed;
    request.sunWidthDivisions = m_scriptGridWidth;
    request.sunHeightDivisions = m_scriptGridHeight;
    request.exportOptions = m_exportState;
    QString error;
    if (!m_runExecutor(request, &error))
        return fail(error.isEmpty() ? "tn.Run: execution was rejected or failed." : error);
    return QJSValue(); // Historical void Run returns undefined.
}

// M3 integrated: one script-facing flux-analysis signature in both hosts.
// The optional seed selects the same nonvisual SimulationSession/flux
// computation in GUI and true-headless scripts; seven arguments remain valid.
QJSValue ScriptSceneServices::RunFluxAnalysis(const QJSValue& surfaceURL,
                                               const QJSValue& surfaceSide,
                                               const QJSValue& rays,
                                               const QJSValue& heightDivisions,
                                               const QJSValue& widthDivisions,
                                               const QJSValue& fileName,
                                               const QJSValue& saveCoords)
{
    return runFluxAnalysis(surfaceURL, surfaceSide, rays, heightDivisions,
                           widthDivisions, fileName, saveCoords, std::nullopt);
}

QJSValue ScriptSceneServices::RunFluxAnalysis(const QJSValue& surfaceURL,
                                               const QJSValue& surfaceSide,
                                               const QJSValue& rays,
                                               const QJSValue& heightDivisions,
                                               const QJSValue& widthDivisions,
                                               const QJSValue& fileName,
                                               const QJSValue& saveCoords,
                                               const QJSValue& fixedSeed)
{
    if (!fixedSeed.isNumber())
        return fail("tn.RunFluxAnalysis requires a fixed-seed integer in uint32 range.");
    const double value = fixedSeed.toNumber();
    if (!std::isfinite(value) || std::floor(value) != value || value < 0.
        || value > static_cast<double>(std::numeric_limits<std::uint32_t>::max()))
        return fail("tn.RunFluxAnalysis requires a fixed-seed integer in uint32 range.");
    return runFluxAnalysis(surfaceURL, surfaceSide, rays, heightDivisions,
                           widthDivisions, fileName, saveCoords,
                           static_cast<std::uint64_t>(value));
}

QJSValue ScriptSceneServices::runFluxAnalysis(const QJSValue& surfaceURL,
                                               const QJSValue& surfaceSide,
                                               const QJSValue& rays,
                                               const QJSValue& heightDivisions,
                                               const QJSValue& widthDivisions,
                                               const QJSValue& fileName,
                                               const QJSValue& saveCoords,
                                               std::optional<std::uint64_t> masterSeed)
{

    // The prior GUI path silently accepted invalid arguments and could reach
    // zero-sized flux bins. Reject them at the user script call site.
    if (!surfaceURL.isString() || surfaceURL.toString().trimmed().isEmpty()
        || !surfaceSide.isString()
        || (surfaceSide.toString() != "front" && surfaceSide.toString() != "back")
        || !scriptIntegralInRange(rays, 1., static_cast<double>(std::numeric_limits<uint>::max()))
        || !scriptIntegralInRange(heightDivisions, 2.,
                            static_cast<double>(std::numeric_limits<int>::max()))
        || !scriptIntegralInRange(widthDivisions, 2.,
                            static_cast<double>(std::numeric_limits<int>::max()))
        || !fileName.isString() || fileName.toString().trimmed().isEmpty()
        || !saveCoords.isBool())
        return fail("tn.RunFluxAnalysis requires a surface URL, 'front' or 'back', "
                    "positive integral ray count, bin dimensions at least 2, "
                    "a non-empty output path, and a boolean coordinate flag.");

    if (!m_fluxAnalysisExecutor)
        return fail("tn.RunFluxAnalysis: this host has no nonvisual flux-analysis backend.");
    if (!scene())
        return fail("tn.RunFluxAnalysis: active scene is unavailable.");

    ScriptFluxAnalysisRequest request;
    request.surfaceURL = surfaceURL.toString();
    request.surfaceSide = surfaceSide.toString();
    request.rays = static_cast<uint>(rays.toNumber());
    request.heightDivisions = static_cast<int>(heightDivisions.toNumber());
    request.widthDivisions = static_cast<int>(widthDivisions.toNumber());
    request.fileName = fileName.toString();
    request.saveCoordinates = saveCoords.toBool();
    request.sunWidthDivisions = m_scriptGridWidth;
    request.sunHeightDivisions = m_scriptGridHeight;
    request.masterSeed = masterSeed;
    request.replaceExistingOutput = !masterSeed.has_value();
    QString error;
    if (!m_fluxAnalysisExecutor(request, &error))
        return fail(error.isEmpty() ?
                    "tn.RunFluxAnalysis: the host rejected flux analysis." : error);
    return QJSValue(); // Legacy MainWindow void method returned undefined.
}

QJSValue ScriptSceneServices::SetRaysNumber(const QJSValue& count)
{
    // Historical GUI SetRaysNumber takes a uint. Reject truncation, signed
    // wraparound and fractional/NaN/Infinity inputs before calling the host.
    if (!count.isNumber())
        return fail("tn.SetRaysNumber requires a positive integer ray count in range.");
    const double number = count.toNumber();
    if (!std::isfinite(number) || std::floor(number) != number
        || number < 1. || number > static_cast<double>(std::numeric_limits<uint>::max()))
        return fail("tn.SetRaysNumber requires a positive integer ray count in range.");

    const uint requested = static_cast<uint>(number);
    QString error;
    if (m_writeRunRays && !m_writeRunRays(requested, &error))
        return fail(error.isEmpty() ? "tn.SetRaysNumber: host rejected the run ray count." : error);
    // Commit only after a successful GUI callback, so failed writes leave the
    // accepted per-script value untouched. No trace/export is started here.
    m_scriptRunRays = requested;
    return QJSValue(); // Historical GUI void slot returned undefined.
}

QJSValue ScriptSceneServices::SetRaysGrid(const QJSValue& width, const QJSValue& height)
{
    double w = 0.;
    double h = 0.;
    if (!scriptFiniteNumber(width, &w) || !scriptFiniteNumber(height, &h)
        || std::floor(w) != w || std::floor(h) != h
        || w < 1. || h < 1.
        || w > static_cast<double>(std::numeric_limits<int>::max())
        || h > static_cast<double>(std::numeric_limits<int>::max()))
        return fail("tn.SetRaysGrid requires positive integer grid dimensions.");

    const int columns = static_cast<int>(w);
    const int rows = static_cast<int>(h);
    QString error;
    if (m_writeGrid && !m_writeGrid(columns, rows, &error))
        return fail(error.isEmpty() ? "tn.SetRaysGrid: host rejected the grid." : error);
    // No partial state update when the GUI adapter rejects the operation.
    m_scriptGridWidth = columns;
    m_scriptGridHeight = rows;
    return QJSValue();
}

QJSValue ScriptSceneServices::FindInterception(const QJSValue& surface,
                                               const QJSValue& rays)
{
    return FindInterception(surface, rays, QJSValue(false));
}

QJSValue ScriptSceneServices::FindInterception(const QJSValue& surface,
                                               const QJSValue& rays,
                                               const QJSValue& show)
{
    if (!surface.isString() || surface.toString().trimmed().isEmpty())
        return fail("tn.FindInterception requires a non-empty surface URL.");
    if (!rays.isNumber())
        return fail("tn.FindInterception requires a positive integer ray count.");

    const double count = rays.toNumber();
    constexpr double kMaxSafeInteger = 9007199254740991.;
    const double maxCount = std::min(kMaxSafeInteger,
        static_cast<double>(std::numeric_limits<ulong>::max()));
    if (!std::isfinite(count) || std::floor(count) != count
        || count < 1. || count > maxCount)
        return fail("tn.FindInterception requires a positive integer ray count in range.");

    const ulong requestedRays = static_cast<ulong>(count);
    SimulationConfig configuration;
    configuration.rays = requestedRays;
    configuration.sunWidthDivisions = m_scriptGridWidth;
    configuration.sunHeightDivisions = m_scriptGridHeight;
    if (m_interceptionConfiguration)
        configuration = m_interceptionConfiguration(requestedRays);
    if (configuration.rays != requestedRays)
        return fail("tn.FindInterception: host cannot change the requested ray count.");

    // Only ray visualization is platform-specific; invalid GUI-only requests
    // are rejected BEFORE tracing, and no scientific values are fabricated.
    const bool drawRays = show.toBool();
    if (drawRays && !m_interceptionDisplay)
        return fail("tn.FindInterception(show=true) is GUI-only presentation.");
    if (drawRays && requestedRays > std::numeric_limits<uint>::max())
        return fail("tn.FindInterception(show=true) ray count exceeds GUI range.");

    QString error;
    double power = 0.;
    if (!ScriptInterceptionService::findPower(scene(), surface.toString(),
                                              configuration, &power, &error))
        return fail(error.isEmpty() ? "tn.FindInterception failed." : error);

    if (drawRays && !m_interceptionDisplay(surface.toString(),
                                            static_cast<uint>(requestedRays),
                                            configuration.masterSeed, &error))
        return fail(error.isEmpty() ? "tn.FindInterception: GUI ray display failed." : error);
    return QJSValue(power);
}

QJSValue ScriptSceneServices::ChangeSunPosition(const QJSValue& azimuth,
                                                     const QJSValue& elevation)
{
    double azimuthDegrees = 0.;
    double elevationDegrees = 0.;
    if (!scriptFiniteNumber(azimuth, &azimuthDegrees)
        || !scriptFiniteNumber(elevation, &elevationDegrees))
        return fail("tn.ChangeSunPosition requires two finite azimuth/elevation values in degrees.");

    TSceneKit* active = scene();
    auto* position = active ? dynamic_cast<SunPosition*>(
        active->getPart("world.sun.position", false)) : nullptr;
    if (!position)
        return fail("tn.ChangeSunPosition requires a scene with sun position.");

    // Preserve MainWindow's historical field semantics (degrees, no UI work).
    position->azimuth.setValue(azimuthDegrees);
    position->elevation.setValue(elevationDegrees);
    return QJSValue();
}

QJSValue ScriptSceneServices::ChangeSunPosition(const QJSValue& year,
                                                     const QJSValue& month,
                                                     const QJSValue& day,
                                                     const QJSValue& hours,
                                                     const QJSValue& minutes,
                                                     const QJSValue& seconds,
                                                     const QJSValue& latitude,
                                                     const QJSValue& longitude)
{
    const std::array<QJSValue, 8> inputs = {
        year, month, day, hours, minutes, seconds, latitude, longitude
    };
    std::array<double, 8> values{};
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        if (!scriptFiniteNumber(inputs[i], &values[i]))
            return fail("tn.ChangeSunPosition requires eight finite calendar/location values.");
    }

    if (!scriptIntegerField(values[0]) || !scriptIntegerField(values[1]) || !scriptIntegerField(values[2])
        || values[1] < 0 || values[1] > 12 || values[2] < 0 || values[2] > 31
        || values[3] < 0 || values[3] > 23 || values[4] < 0 || values[4] > 59
        || values[5] < 0 || values[5] > 59 || values[6] < -90 || values[6] > 90
        || values[7] < -180 || values[7] > 180)
        return fail("tn.ChangeSunPosition: calendar, UTC time or geographic position is out of range.");

    cTime time = {static_cast<int>(values[0]), static_cast<int>(values[1]),
                  static_cast<int>(values[2]), values[3], values[4], values[5]};
    // The historical GUI function takes latitude then longitude, but cLocation
    // stores longitude first. Preserve this ordering exactly.
    cLocation location = {values[7], values[6]};
    cSunCoordinates coordinates{};
    sunpos(time, location, &coordinates);
    const double computedElevation = 90. - coordinates.dZenithAngle;
    if (!std::isfinite(coordinates.dAzimuth) || !std::isfinite(computedElevation))
        return fail("tn.ChangeSunPosition: solar position calculation produced non-finite coordinates.");
    return ChangeSunPosition(QJSValue(coordinates.dAzimuth), QJSValue(computedElevation));
}

void registerScriptSceneServices(QJSEngine* engine, ScriptSceneServices* services)
{
    if (!engine || !services)
        return;
    QJSEngine::setObjectOwnership(services, QJSEngine::CppOwnership);
    const QJSValue facade = engine->newQObject(services);
    engine->globalObject().setProperty(kSceneServicesProperty, facade);
    engine->globalObject().setProperty(kSceneApiProperty, facade);
    engine->globalObject().setProperty("NodeObject", engine->newQMetaObject(&NodeObject::staticMetaObject));
}
