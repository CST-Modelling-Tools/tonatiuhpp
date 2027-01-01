#include "HeadlessScriptHost.h"
#include "NativeScriptScene.h"
#include "libraries/sun/sunpos.h"
#undef rad
#include <array>
#include <typeinfo>
#include "core/NativeFluxCapture.h"
#include "run/FluxAnalysisTsvWriter.h"
#include "libraries/geometry/ProfileGeometry.h"
#include <QDate>
#include <QRandomGenerator>
#include <QTime>
#include <QSaveFile>

#include <cmath>
#include <exception>
#include <vector>
#include <cstdio>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif
#include <limits>
#include <memory>
#include <functional>
#include <utility>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJSEngine>
#include <QTextStream>

#include "benchmark/BenchmarkRunner.h"
#include "script/ScriptHost.h"
#include "core/NativeScientificSession.h"
#include "libraries/project/NativeProjectEditor.h"
#include "core/SurfacePowerFiles.h"
#include <QJsonObject>
#include <QJSValueIterator>
#include <QVariantMap>

namespace
{

QString absoluteFilePath(const QString& fileName)
{
    return QFileInfo(fileName).absoluteFilePath();
}

QString scriptLineAt(const QString& source, int lineNumber)
{
    if (lineNumber <= 0)
        return QString();

    const QStringList lines = source.split('\n');
    if (lineNumber > lines.size())
        return QString();

    return lines.at(lineNumber - 1).trimmed();
}

bool failIntegerOption(QString* errorMessage, const QString& message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}

bool readIntegerOption(const QJSValue& value, const QString& name, bool allowZero, ulong* parsed, QString* errorMessage)
{
    if (!parsed)
        return failIntegerOption(errorMessage, QString("%1 parser target is not available.").arg(name));
    if (!value.isNumber())
        return failIntegerOption(errorMessage, QString("%1 must be an integer.").arg(name));

    const double number = value.toNumber();
    if (!std::isfinite(number) || std::floor(number) != number)
        return failIntegerOption(errorMessage, QString("%1 must be an integer.").arg(name));
    if (number < 0.)
        return failIntegerOption(errorMessage, QString("%1 must not be negative.").arg(name));
    if (!allowZero && number == 0.)
        return failIntegerOption(errorMessage, QString("%1 must be greater than zero.").arg(name));

    constexpr double kMaxSafeInteger = 9007199254740991.;
    const double platformMax = static_cast<double>(std::numeric_limits<ulong>::max());
    const double maxValue = platformMax < kMaxSafeInteger ? platformMax : kMaxSafeInteger;
    if (number > maxValue)
        return failIntegerOption(errorMessage, QString("%1 is outside the supported range.").arg(name));

    *parsed = static_cast<ulong>(number);
    return true;
}

QJSValue failStartTrace(QJSEngine* engine, const QString& reason)
{
    if (engine)
        engine->throwError(QStringLiteral("tn.startTrace failed: ") + reason);
    return QJSValue();
}

QJSValue makeTraceSummary(QJSEngine* engine, const QString& sceneFilePath, ulong rays, ulong seed, const RayTraceExecutorResult& result)
{
    QJSValue summary = engine->newObject();
    summary.setProperty("scene_file", QJSValue(sceneFilePath));
    summary.setProperty("rays", QJSValue(static_cast<double>(rays)));
    summary.setProperty("seed", QJSValue(static_cast<double>(seed)));
    summary.setProperty("no_export", QJSValue(true));
    summary.setProperty("photon_export", QJSValue(false));
    summary.setProperty("export_path", QJSValue(QStringLiteral("none")));
    summary.setProperty("rays_traced", QJSValue(static_cast<double>(result.raysTraced)));
    summary.setProperty("elapsed_seconds", QJSValue(result.elapsedSeconds));
    summary.setProperty("rays_per_second", QJSValue(result.raysPerSecond));
    summary.setProperty("worker_count", QJSValue(result.workerCount));
    summary.setProperty("chunk_count", QJSValue(static_cast<double>(result.chunkCount)));
    summary.setProperty("chunk_size", QJSValue(static_cast<double>(result.chunkSize)));
    summary.setProperty("sun_aperture_area", QJSValue(result.sunApertureArea));
    summary.setProperty("irradiance", QJSValue(result.irradiance));
    summary.setProperty("power_per_ray", QJSValue(result.powerPerRay));
    if (!result.scientificBackend.isEmpty()) {
        summary.setProperty("scientific_backend", QJSValue(result.scientificBackend));
        if (sceneFilePath.isEmpty()) {
            summary.setProperty("scene_file", QJSValue(QJSValue::NullValue));
            summary.setProperty("scene_source", QJSValue(QStringLiteral("in_memory")));
            summary.setProperty("cli_replayable", QJSValue(false));
        }
        if (!result.photonExportPath.isEmpty()) {
            summary.setProperty("no_export", QJSValue(false));
            summary.setProperty("photon_export", QJSValue(true));
            summary.setProperty("export_path", QJSValue(result.photonExportPath));
        }
        summary.setProperty("surface_absorbed", QJSValue(static_cast<double>(result.energyBudget.surfaceAbsorbed)));
        summary.setProperty("air_absorbed", QJSValue(static_cast<double>(result.energyBudget.airAbsorbed)));
        summary.setProperty("escaped", QJSValue(static_cast<double>(result.energyBudget.escaped)));
    }
    return summary;
}
}

HeadlessScriptApi::HeadlessScriptApi(QJSEngine* engine, QObject* parent)
    : QObject(parent)
    , m_engine(engine)
{
}

HeadlessScriptApi::~HeadlessScriptApi() = default;

void HeadlessScriptApi::print(const QJSValue& value)
{
    QTextStream out(stdout);
    out << toDisplayString(value) << Qt::endl;
}

bool HeadlessScriptApi::writeJson(const QString& fileName, const QJSValue& value)
{
    if (fileName.trimmed().isEmpty()) {
        recordError("tn.writeJson failed: output path must not be empty.");
        return false;
    }

    QString errorMessage;
    const QString json = toJsonString(value, &errorMessage);
    if (!errorMessage.isEmpty()) {
        recordError(QString("tn.writeJson failed for %1: %2").arg(fileName, errorMessage));
        return false;
    }

    // Match DataObject's per-script path policy. A headless script can be
    // launched from any working directory without redirecting JSON output.
    QString resolvedPath = fileName;
    if (m_engine) {
        const QJSValue context = m_engine->globalObject().property("__tonatiuhppScriptHost");
        if (auto* host = qobject_cast<ScriptHost*>(context.toQObject()))
            resolvedPath = host->resolvePath(fileName);
    }
    QFileInfo info(resolvedPath);
    QDir parentDir = info.absoluteDir();
    if (!parentDir.exists() && !parentDir.mkpath(".")) {
        recordError(QString("tn.writeJson failed: cannot create output directory %1.").arg(parentDir.absolutePath()));
        return false;
    }

    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        recordError(QString("tn.writeJson failed: cannot open %1: %2").arg(info.absoluteFilePath(), file.errorString()));
        return false;
    }

    const QByteArray bytes = json.toUtf8();
    if (file.write(bytes) != bytes.size()) {
        recordError(QString("tn.writeJson failed: cannot write %1: %2").arg(info.absoluteFilePath(), file.errorString()));
        return false;
    }

    return true;
}

bool HeadlessScriptApi::validateScene(const QString& fileName)
{
    if (fileName.trimmed().isEmpty()) {
        recordError("tn.validateScene failed: scene path must not be empty.");
        return false;
    }

    QString errorMessage;
    auto* host = qobject_cast<ScriptHost*>(m_engine->globalObject().property("__tonatiuhppScriptHost").toQObject());
    if (!ScientificProjectReader::read(host ? host->resolvePath(fileName) : fileName, &errorMessage,
            ScientificProjectReader::TrackerPolicy::UseStoredPlacements)) {
        recordError(QString("tn.validateScene failed for %1: %2").arg(absoluteFilePath(fileName), errorMessage));
        return false;
    }
    return true;
}

int HeadlessScriptApi::runBenchmark(const QString& requestedConfigFileName)
{
    QString configFileName = requestedConfigFileName;
    auto* host = qobject_cast<ScriptHost*>(m_engine->globalObject().property("__tonatiuhppScriptHost").toQObject());
    if (host && !configFileName.trimmed().isEmpty()) configFileName = host->resolvePath(configFileName);
    if (configFileName.trimmed().isEmpty()) {
        recordError("tn.runBenchmark failed: benchmark config path must not be empty.");
        return 1;
    }

    BenchmarkRunner benchmarkRunner;
    QString errorMessage;
    const QString sceneFileName = benchmarkRunner.sceneFileName(configFileName, &errorMessage);
    if (sceneFileName.isEmpty()) {
        recordError(QString("tn.runBenchmark failed for %1: %2").arg(absoluteFilePath(configFileName), errorMessage));
        return 1;
    }

    const int result = benchmarkRunner.run(configFileName, &errorMessage);
    if (result != 0)
        recordError(QString("tn.runBenchmark failed for %1: %2").arg(absoluteFilePath(configFileName), errorMessage));

    return result;
}

QString HeadlessScriptApi::nativePath(const QString& path) const
{
    auto* host = qobject_cast<ScriptHost*>(m_engine->globalObject().property("__tonatiuhppScriptHost").toQObject());
    return host ? host->resolvePath(path) : absoluteFilePath(path);
}

namespace {
using Reader = ScientificProjectReader;
QByteArray partType(const QByteArray& text) { return text.left(text.indexOf('{')).trimmed(); }
bool readPart(const QByteArray& text,QMap<QByteArray,QByteArray>& fields,QString* error)
{
    QMap<QByteArray,QByteArray> authored;
    return Reader::componentFields(text,Reader::authoredSchema(partType(text)),authored,error,&fields);
}
bool editNested(QByteArray& text,const QList<QByteArray>& path,int index,const QByteArray& field,
                const QByteArray& value,QString* error)
{
    if (index==path.size())
        return Reader::changeComponentFields(text,Reader::authoredSchema(partType(text)),{{field,value}},error);
    QMap<QByteArray,QByteArray> fields;
    if (!readPart(text,fields,error)) return false;
    auto nested=fields.value(path[index]);
    if (nested.isEmpty() || !nested.contains('{')) { *error="Unknown component part."; return false; }
    if (!editNested(nested,path,index+1,field,value,error)) return false;
    return Reader::changeComponentFields(text,Reader::authoredSchema(partType(text)),{{path[index],nested}},error);
}
}
bool HeadlessScriptApi::scriptFailure(const QString& error)
{
    m_engine->throwError(error);
    return false;
}
bool HeadlessScriptApi::scriptClear()
{
    if (m_pendingTrace) return scriptFailure("Cannot clear during an active trace.");
    auto editor=std::make_unique<NativeProjectEditor>();
    QString error;
    if (!editor->loadBytes("#Inventor V2.1 ascii\nTSceneKit { version \"2020\" group DEF Node TSeparatorKit { group Group {} } }\n",
            &error,QFileInfo(nativePath("Untitled.tnhpp")).absolutePath()))
        return scriptFailure(error);
    m_editor=std::move(editor);
    return true;
}
QJSValue HeadlessScriptApi::scriptDefaults(const QString& type)
{
    auto result=m_engine->newObject();
    const auto defaults=Reader::authoredDefaults(type.toUtf8());
    for (auto it=defaults.cbegin();it!=defaults.cend();++it)
        result.setProperty(QString::fromUtf8(it.key()),QString::fromUtf8(it.value()));
    return result;
}
QString HeadlessScriptApi::scriptProfile(const QString& type)
{
    return QString::fromUtf8(Reader::defaultProfile(type.toUtf8()));
}
bool HeadlessScriptApi::scriptInsert(const QString& parent,const QString& name,const QString& type,const QString& body)
{
    if (!m_editor || m_pendingTrace) return scriptFailure("Insertion requires an idle document.");
    QString error;
    return m_editor->appendChild(parent,name,type.toUtf8(),body.toUtf8(),&error) || scriptFailure(error);
}
bool HeadlessScriptApi::scriptRename(const QString& occurrence,const QString& name)
{
    if (!m_editor || m_pendingTrace) return scriptFailure("Renaming requires an idle document.");
    QString error;
    return m_editor->renameNode(occurrence,name,&error) || scriptFailure(error);
}
QString HeadlessScriptApi::scriptPart(const QString& occurrence,const QString& owner,const QString& path)
{
    if (!m_editor) { scriptFailure("No current document."); return {}; }
    const auto parts=path.toUtf8().split('.');
    QString error;
    QByteArray text;
    if (path.isEmpty()) {
        QByteArray type,body;
        if (!m_editor->copyNode(occurrence,type,body,&error)) { scriptFailure(error); return {}; }
        return QString::fromUtf8(type+" "+body);
    }
    if (!m_editor->componentText(occurrence,parts.front(),text,&error)) { scriptFailure(error); return {}; }
    if (text.isEmpty()) text=Reader::authoredDefaults(owner.toUtf8()).value(parts.front());
    for (qsizetype i=1;i<parts.size();++i) {
        QMap<QByteArray,QByteArray> fields;
        if (!readPart(text,fields,&error)) { scriptFailure(error); return {}; }
        text=fields.value(parts[i]);
    }
    if (text.isEmpty()) scriptFailure("Unknown component part: "+path);
    return QString::fromUtf8(text);
}
QJSValue HeadlessScriptApi::scriptReadFields(const QString& text)
{
    QString error;
    QMap<QByteArray,QByteArray> fields;
    if (!readPart(text.toUtf8(),fields,&error)) { scriptFailure(error); return {}; }
    auto result=m_engine->newObject();
    for (auto it=fields.cbegin();it!=fields.cend();++it)
        result.setProperty(QString::fromUtf8(it.key()),QString::fromUtf8(it.value()));
    return result;
}
QString HeadlessScriptApi::scriptValue(const QString& occurrence,const QString& owner,const QString& path,const QString& field)
{
    if (owner=="TrackerKit" && path=="target" && field=="angles" && m_editor) {
        QString error; auto snapshot=m_editor->snapshot(true,&error,true);
        if (!snapshot) { scriptFailure(error); return {}; }
        const auto& layout=snapshot->layout();
        std::optional<std::size_t> match;
        for (std::size_t i=0;i<layout.size();++i) if (layout.node(i).path==occurrence) {
            if (match) { scriptFailure("Ambiguous tracker occurrence."); return {}; }
            match=i;
        }
        if (match) if (const auto angles=snapshot->trackerAngles(*match))
            return QString::number(angles->x,'g',17)+" "+QString::number(angles->y,'g',17);
    }
    const auto text=scriptPart(occurrence,owner,path);
    if (text.isEmpty()) return {};
    QString error; QMap<QByteArray,QByteArray> fields;
    if (!readPart(text.toUtf8(),fields,&error)) { scriptFailure(error); return {}; }
    if (!fields.contains(field.toUtf8())) { scriptFailure("Unknown field: "+field); return {}; }
    return QString::fromUtf8(fields.value(field.toUtf8()));
}
bool HeadlessScriptApi::scriptReplacePart(const QString& occurrence,const QString& owner,const QString& path,const QString& field,const QString& text)
{
    if (!m_editor || m_pendingTrace) return scriptFailure("Editing requires an idle document.");
    if (!path.isEmpty()) return scriptChange(occurrence,owner,path,field,text);
    QString error;
    return m_editor->replaceComponent(occurrence,field.toUtf8(),text.toUtf8(),&error) || scriptFailure(error);
}
bool HeadlessScriptApi::scriptReplaceShape(const QString& occurrence,const QString& type,const QString& profile)
{
    if (!m_editor || m_pendingTrace) return scriptFailure("Editing requires an idle document.");
    QByteArray oldType,body;
    QString error;
    if (!m_editor->copyNode(occurrence,oldType,body,&error) || oldType!="TShapeKit")
        return scriptFailure(error.isEmpty()?QStringLiteral("Geometry requires a surface."):error);
    QByteArray full=oldType+" "+body;
    if (!Reader::changeComponentFields(full,Reader::authoredSchema(oldType),
            {{"shapeRT",type.toUtf8()+" {}"},{"profileRT",profile.toUtf8()}},&error))
        return scriptFailure(error);
    return m_editor->replaceNodeBody(occurrence,full.mid(full.indexOf('{')),&error) || scriptFailure(error);
}
bool HeadlessScriptApi::scriptChange(const QString& occurrence,const QString& owner,const QString& path,
                                    const QString& field,const QString& value)
{
    if (!m_editor || m_pendingTrace) return scriptFailure("Editing requires an idle document.");
    QString error;
    if (path.isEmpty()) {
        QByteArray type,body;
        if (!m_editor->copyNode(occurrence,type,body,&error)) return scriptFailure(error);
        QByteArray full=type+" "+body;
        if (!editNested(full,{},0,field.toUtf8(),value.toUtf8(),&error)) return scriptFailure(error);
        return m_editor->replaceNodeBody(occurrence,full.mid(full.indexOf('{')),&error) || scriptFailure(error);
    }
    const auto parts=path.toUtf8().split('.');
    QByteArray top;
    if (!m_editor->componentText(occurrence,parts.front(),top,&error)) return scriptFailure(error);
    if (top.isEmpty()) top=Reader::authoredDefaults(owner.toUtf8()).value(parts.front());
    if (!editNested(top,parts,1,field.toUtf8(),value.toUtf8(),&error)) return scriptFailure(error);
    return m_editor->replaceComponent(occurrence,parts.front(),top,&error) || scriptFailure(error);
}
bool HeadlessScriptApi::scriptRays(const QJSValue& rays)
{
    QString error;
    ulong n=0;
    if (!readIntegerOption(rays,"rays",false,&n,&error) || n>std::numeric_limits<uint>::max())
        return scriptFailure(error.isEmpty()?QStringLiteral("Run ray count exceeds uint32 range."):error);
    m_scriptConfig.rays=n;
    return true;
}
bool HeadlessScriptApi::scriptGrid(const QJSValue& width,const QJSValue& height)
{
    QString error; ulong w=0,h=0;
    if (!readIntegerOption(width,"width",false,&w,&error) || !readIntegerOption(height,"height",false,&h,&error) ||
        w>std::numeric_limits<int>::max() || h>std::numeric_limits<int>::max())
        return scriptFailure(error.isEmpty()?QStringLiteral("Grid dimensions out of range."):error);
    m_scriptConfig.sunWidthDivisions=int(w); m_scriptConfig.sunHeightDivisions=int(h); return true;
}
QJSValue HeadlessScriptApi::scriptInterception(const QString& surface,const QJSValue& rays,bool show)
{
    if (show) { scriptFailure("FindInterception(show=true) requires ray presentation, which is not yet supported by the native script host."); return {}; }
    if (!m_editor || m_pendingTrace) { scriptFailure("Interception requires an idle document."); return {}; }
    QString error;
    SimulationConfig config=m_scriptConfig;
    if (!readIntegerOption(rays,"rays",false,&config.rays,&error)) { scriptFailure(error); return {}; }
    config.surfacePowerTargets={{surface,true}};
    NativeScientificSession session;
    auto document=m_editor->snapshot(true,&error);
    if (!document || !session.prepare(std::move(document),config,&error) || !session.start(&error) ||
        !session.waitForFinished(&error)) { scriptFailure(error); return {}; }
    const auto& result=session.result();
    if (result.surfacePower.size()!=1) { scriptFailure("Interception target not found."); return {}; }
    return QJSValue(result.powerWatts(result.surfacePower.front().counts).incident);
}
QJSValue HeadlessScriptApi::scriptSun(const QJSValue& args)
{
    if (!m_editor || m_pendingTrace) { scriptFailure("Sun position requires an idle document."); return {}; }
    const int count=args.property("length").toInt();
    std::array<double,8> values{};
    if (count!=2 && count!=8) { scriptFailure("ChangeSunPosition requires two or eight arguments."); return {}; }
    for (int i=0;i<count;++i) {
        const auto value=args.property(quint32(i));
        if (!value.isNumber() || !std::isfinite(value.toNumber())) {
            scriptFailure("ChangeSunPosition requires finite numbers."); return {};
        }
        values[i]=value.toNumber();
    }
    double azimuth=values[0], elevation=values[1];
    if (count==8) {
        if (values[0]<1 || values[0]>9999 || values[1]<1 || values[1]>12 || values[2]<1 || values[2]>31 ||
            std::floor(values[0])!=values[0] || std::floor(values[1])!=values[1] || std::floor(values[2])!=values[2] ||
            !QDate(int(values[0]),int(values[1]),int(values[2])).isValid() ||
            values[3]<0 || values[3]>23 || values[4]<0 || values[4]>59 || values[5]<0 || values[5]>59 ||
            std::abs(values[6])>90 || std::abs(values[7])>180) { scriptFailure("Invalid UTC date or location."); return {}; }
        cTime time{int(values[0]),int(values[1]),int(values[2]),values[3],values[4],values[5]};
        cLocation location{values[7],values[6]};
        cSunCoordinates coordinates{};
        sunpos(time,location,&coordinates);
        azimuth=coordinates.dAzimuth; elevation=90.-coordinates.dZenithAngle;
    }
    if (!std::isfinite(azimuth) || !std::isfinite(elevation)) { scriptFailure("Invalid solar coordinates."); return {}; }
    QString error; QByteArray top;
    if (!m_editor->componentText({},"sun",top,&error)) { scriptFailure(error); return {}; }
    if (top.isEmpty()) top="SunKit {}";
    if (!editNested(top,{"sun","position"},1,"azimuth",QByteArray::number(azimuth,'g',17),&error) ||
        !editNested(top,{"sun","position"},1,"elevation",QByteArray::number(elevation,'g',17),&error) ||
        !m_editor->replaceComponent({},"sun",top,&error)) { scriptFailure(error); return {}; }
    return {};
}
QJSValue HeadlessScriptApi::scriptFlux(const QJSValue& args)
{
    if (!m_editor || m_pendingTrace) { scriptFailure("Flux analysis requires an idle document."); return {}; }
    const auto count=args.property("length").toInt();
    const auto url=args.property(0u), side=args.property(1u), file=args.property(5u), coords=args.property(6u);
    QString error;
    auto config=m_scriptConfig;
    ulong h=0,w=0,seed=0;
    if ((count!=7 && count!=8) || !url.isString() || url.toString().isEmpty() ||
        !side.isString() || (side.toString()!="front" && side.toString()!="back") ||
        !file.isString() || file.toString().isEmpty() || !coords.isBool() ||
        !readIntegerOption(args.property(2u),"rays",false,&config.rays,&error) ||
        !readIntegerOption(args.property(3u),"height",false,&h,&error) ||
        !readIntegerOption(args.property(4u),"width",false,&w,&error) || h<2 || w<2 ||
        h>std::numeric_limits<int>::max() || w>std::numeric_limits<int>::max() ||
        (count==8 && (!readIntegerOption(args.property(7u),"seed",true,&seed,&error) || seed>std::numeric_limits<std::uint32_t>::max()))) {
        scriptFailure(error.isEmpty()?QStringLiteral("Invalid RunFluxAnalysis arguments."):error); return {};
    }
    const auto output=nativePath(file.toString());
    if (QFileInfo(output).isSymLink() || (count==8 && QFileInfo::exists(output))) {
        scriptFailure("Flux output must be a new regular file for a fixed seed."); return {};
    }
    config.masterSeed=count==8?seed:QRandomGenerator::global()->generate();
    config.surfacePowerTargets={{url.toString(),side.toString()=="front"}};
    auto document=m_editor->snapshot(true,&error);
    if (!document) { scriptFailure(error); return {}; }
    auto& layout=document->layout();
    std::vector<std::size_t> leaves;
    try {
        // Tracker interpretation may leave placements unresolved when there
        // are no active trackers. Flux needs world-space bounds and transforms
        // before the scientific session prepares its acceleration structure.
        layout.resolvePlacements(Transform::Identity);
        leaves=layout.traceLeaves();
    } catch (const std::exception& e) {
        scriptFailure(QString::fromUtf8(e.what()));
        return {};
    }
    auto capture=std::make_shared<NativeFluxCapture>();
    for (std::size_t k=0;k<leaves.size();++k) {
        const auto& node=layout.node(leaves[k]);
        if (node.path!=url.toString()) continue;
        if (capture->id!=NoOccurrence) { scriptFailure("Ambiguous flux surface."); return {}; }
        const bool analytic=node.shape && (typeid(*node.shape)==typeid(SurfaceGeometry) ||
            dynamic_cast<const ParabolicSurfaceGeometry*>(node.shape.get()) ||
            dynamic_cast<const EllipticSurfaceGeometry*>(node.shape.get()) ||
            dynamic_cast<const HyperbolicSurfaceGeometry*>(node.shape.get()));
        if (!analytic || !node.profile || !node.material ||
            (!dynamic_cast<const BoxProfileGeometry*>(node.profile.get()) &&
             !dynamic_cast<const RectangularProfileGeometry*>(node.profile.get()))) {
            scriptFailure("Flux analysis requires an analytical surface with a rectangular profile."); return {};
        }
        capture->id=static_cast<OccurrenceId>(k)+2;
        capture->front=side.toString()=="front";
        capture->shape=node.shape;
        if (!capture->grid.initialize(*node.shape,node.profile->getBox(),node.worldTransform,int(h),int(w),&error)) {
            scriptFailure(error); return {};
        }
    }
    if (capture->id==NoOccurrence) { scriptFailure("Flux surface is not traceable."); return {}; }
    NativeScientificSession session;
    if (!session.prepare(std::move(document),config,&error,CaptureFluxHit{capture}) ||
        !session.start(&error) || !session.waitForFinished(&error)) { scriptFailure(error); return {}; }
    const auto& result=session.result();
    FluxGridComputationResult grid;
    if (!capture->error.isEmpty() || result.surfacePower.size()!=1 ||
        result.surfacePower.front().counts.incident()!=qulonglong(capture->grid.hits()) ||
        !capture->grid.finish(result.powerPerRay,&grid,&error) ||
        !FluxAnalysisTsvWriter::write(output,grid.binsFlux,grid.box,coords.toBool(),&error)) {
        scriptFailure(!capture->error.isEmpty()?capture->error:!error.isEmpty()?error:QStringLiteral("Flux incident count mismatch."));
    }
    return {};
}
bool HeadlessScriptApi::scriptExport(const QString& operation,const QJSValue& args)
{
    using Change=ScriptPhotonExportChange;
    using Kind=Change::Kind;
    if (m_pendingTrace) return scriptFailure("Cannot change export during an active trace.");
    const auto a=args.property(0u), b=args.property(1u);
    Change change{Kind::AllSurfaces};
    if (operation=="SetExportAllPhotonMap") {}
    else if (operation=="SetExportPhotonMapType") {
        if (!a.isString() || (a.toString()!="File" && a.toString()!="No export"))
            return scriptFailure("Native exporter must be File or No export.");
        change.kind=Kind::MapType; change.name=a.toString();
    } else if (operation=="SetExportTypeParameterValue") {
        if (!a.isString() || !b.isString() || !PhotonFileWriter::getParameterNames().contains(a.toString()))
            return scriptFailure("Unknown File exporter parameter.");
        change.kind=Kind::Parameter; change.name=a.toString(); change.value=b.toString();
    } else if (operation=="AddExportSurfaceURL") {
        if (!a.isString() || a.toString().isEmpty()) return scriptFailure("Invalid export surface URL.");
        change.kind=Kind::AddSurface; change.name=a.toString();
    } else if (operation=="SetPhotonBufferSize") {
        ulong size=0; QString error;
        if (!readIntegerOption(a,"buffer size",false,&size,&error) || size>std::numeric_limits<std::uint32_t>::max())
            return scriptFailure("Invalid photon buffer size.");
        // The native executor streams complete ray chunks without retaining a
        // GUI photon buffer. An explicit size is not a scientific parameter.
        change.kind=Kind::BufferSize; change.count=uint(size);
        QTextStream(stderr) << "SetPhotonBufferSize: native execution streams complete ray chunks; the legacy GUI buffer size does not control scientific execution." << Qt::endl;
    } else {
        if (!a.isBool()) return scriptFailure("Export setting requires a boolean.");
        change.flag=a.toBool();
        if (operation=="SetExportCoordinates") {
            if (!b.isBool()) return scriptFailure("Coordinates requires two booleans.");
            change.kind=Kind::Coordinates; change.aux=b.toBool();
        } else if (operation=="SetExportIntersectionSurface") change.kind=Kind::SurfaceID;
        else if (operation=="SetExportIntersectionSurfaceSide") change.kind=Kind::SurfaceSide;
        else if (operation=="SetExportPreviousNextPhotonID") {
            if (change.flag) return scriptFailure("Previous/next photon IDs require completed native path-link export; not yet supported.");
            change.kind=Kind::PhotonsID;
        } else if (operation=="SetPhotonBufferAppend") {
            if (change.flag) return scriptFailure("Appending an existing photon export is not yet supported by the native session.");
            change.kind=Kind::BufferAppend;
        } else return scriptFailure("Unknown export setting.");
    }
    if (!m_scriptExport.settingsPresent && change.kind!=Kind::MapType &&
        change.kind!=Kind::BufferSize && change.kind!=Kind::BufferAppend) return true;
    m_scriptExport.apply(change);
    return true;
}
QJSValue HeadlessScriptApi::scriptRun(const QJSValue& seed)
{
    if (!m_editor || m_pendingTrace) { scriptFailure("Run requires an idle document."); return {}; }
    QString error; ulong value=0;
    if (!seed.isUndefined() && (!readIntegerOption(seed,"seed",true,&value,&error) || value>std::numeric_limits<std::uint32_t>::max())) {
        scriptFailure("Run seed must be uint32."); return {};
    }
    auto config=m_scriptConfig;
    if (!config.rays) config.rays=10000;
    config.masterSeed=seed.isUndefined()?QRandomGenerator::global()->generate():value;
    NativePhotonExportOptions photons;
    if (m_scriptExport.exporterName.value_or("No export")=="File") {
        const auto& parameters=m_scriptExport.parameters;
        if (parameters.value("ExportDirectory").isEmpty()) { scriptFailure("File export requires ExportDirectory."); return {}; }
        photons.directory=nativePath(parameters.value("ExportDirectory"));
        photons.basename=parameters.value("ExportFile","PhotonMap");
        photons.fileSize=parameters.value("FileSize","-1");
        photons.surfaceUrls=m_scriptExport.surfaces;
        photons.fields.coordinates=m_scriptExport.saveCoordinates.value_or(true);
        photons.fields.globalCoordinates=m_scriptExport.saveCoordinatesGlobal.value_or(true);
        photons.fields.surfaceID=m_scriptExport.saveSurfaceID.value_or(true);
        photons.fields.surfaceSide=m_scriptExport.saveSurfaceSide.value_or(true);
    }
    NativeScientificSession session;
    auto document=m_editor->snapshot(true,&error);
    if (!document || !session.prepare(std::move(document),config,&error,{},photons) || !session.start(&error) ||
        !session.waitForFinished(&error)) { scriptFailure(error); return {}; }
    return {};
}
bool HeadlessScriptApi::importScene(const QString& path,const QString& base,QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { *error=file.errorString(); return false; }
    const auto bytes=file.readAll();
    if (file.error()!=QFileDevice::NoError) { *error=file.errorString(); return false; }
    auto editor=std::make_unique<NativeProjectEditor>();
    if (!editor->loadBytes(bytes,error,base)) return false;
    m_editor=std::move(editor);
    return true;
}
bool HeadlessScriptApi::exportScene(const QString& path,QString* error) const
{
    if (!m_editor) return true;
    QSaveFile file(path);
    const auto& bytes=m_editor->project().bytes();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit()) {
        *error=file.errorString(); return false;
    }
    QSaveFile base(path+".base");
    const auto directory=(m_editor->project().assetDirectory().isEmpty()?QDir::currentPath():m_editor->project().assetDirectory()).toUtf8();
    if (!base.open(QIODevice::WriteOnly) || base.write(directory)!=directory.size() || !base.commit()) {
        *error=base.errorString(); return false;
    }
    return true;
}
bool HeadlessScriptApi::loadScene(const QString& path)
{
    QString error;
    if (m_pendingTrace || path.trimmed().isEmpty() ||
        QFileInfo(path).suffix().compare("tnhpp",Qt::CaseInsensitive) != 0) {
        recordError("tn.loadScene requires a project path and no active trace.");
        return false;
    }
    auto editor = std::make_unique<NativeProjectEditor>();
    if (!editor->load(nativePath(path), &error)) {
        recordError("tn.loadScene: " + error);
        return false;
    }
    m_editor = std::move(editor);
    return true;
}
bool HeadlessScriptApi::saveScene(const QString& path)
{
    QString error;
    if (m_pendingTrace || !m_editor || path.trimmed().isEmpty() ||
        QFileInfo(path).suffix().compare("tnhpp",Qt::CaseInsensitive) != 0) {
        recordError("tn.saveScene requires a loaded project, output path and no active trace.");
        return false;
    }
    if (!m_editor->save(nativePath(path), &error)) {
        recordError("tn.saveScene: " + error);
        return false;
    }
    return true;
}
QJSValue HeadlessScriptApi::SetValue(const QJSValue& occurrence, const QJSValue& field, const QJSValue& value)
{
    QString error;
    if (!m_editor || m_pendingTrace || !occurrence.isString() || !field.isString() ||
        (!value.isNumber() && !value.isString())) {
        m_engine->throwError(QStringLiteral("tn.SetValue requires a loaded project, group URL, transform field and numeric value."));
        return {};
    }
    if (!m_editor->setTransformField(occurrence.toString(), field.toString(), value.toString(), &error))
        m_engine->throwError("tn.SetValue: " + error);
    return {};
}
bool HeadlessScriptApi::replaceNodeBody(const QString& occurrence, const QString& body)
{
    QString error;
    if (!m_editor || m_pendingTrace) {
        m_engine->throwError(QStringLiteral("tn.replaceNodeBody requires a loaded project and no active trace."));
        return false;
    }
    if (!m_editor->replaceNodeBody(occurrence, body.toUtf8(), &error)) {
        m_engine->throwError("tn.replaceNodeBody: " + error);
        return false;
    }
    return true;
}
QJSValue HeadlessScriptApi::listSceneNodes()
{
    if (!m_editor) {
        m_engine->throwError(QStringLiteral("tn.listSceneNodes requires a loaded project."));
        return {};
    }
    const auto& layout = m_editor->scientific()->layout();
    QJSValue nodes = m_engine->newArray(static_cast<uint>(layout.size()));
    for (std::size_t i = 0; i < layout.size(); ++i) {
        const auto& node = layout.node(i);
        auto row = m_engine->newObject();
        row.setProperty("url", QJSValue(node.path));
        const QString kind = node.kind == ScientificLayout::Kind::Group ? "group" :
            node.kind == ScientificLayout::Kind::Surface ? "surface" : "other";
        row.setProperty("kind", QJSValue(kind));
        nodes.setProperty(static_cast<quint32>(i), row);
    }
    return nodes;
}
bool HeadlessScriptApi::prepareNative(NativeScientificSession& session, const QJSValue& options,
    const SimulationConfig& config, bool allowExport, QString* file, QString* error)
{
    const auto scene = options.property("scene");
    const auto update = options.property("updateTrackers");
    const auto noExport = options.property("noExport");
    const auto directory = options.property("photonExportDir");
    if ((!update.isUndefined() && !update.isBool()) ||
        (!scene.isUndefined() && (!scene.isString() || scene.toString().trimmed().isEmpty())) ||
        !noExport.isBool() ||
        (noExport.toBool() && !directory.isUndefined()) ||
        (!noExport.toBool() && (!allowExport || !directory.isString() || directory.toString().trimmed().isEmpty()))) {
        *error = "Invalid native trace options; use noExport:true or synchronous noExport:false with photonExportDir.";
        return false;
    }
    NativePhotonExportOptions photons;
    if (!noExport.toBool()) {
        photons.directory = nativePath(directory.toString());
        const auto name = options.property("photonFileName");
        const auto size = options.property("photonFileSize");
        const auto targets = options.property("photonSurfaces");
        if ((!name.isUndefined() && !name.isString()) ||
            (!size.isUndefined() && !size.isNumber() && !size.isString()) ||
            (!targets.isUndefined() && !targets.isArray())) {
            *error = "Invalid File photon export options.";
            return false;
        }
        if (!name.isUndefined()) photons.basename = name.toString();
        if (!size.isUndefined()) photons.fileSize = size.toString();
        if (targets.isArray()) {
            for (quint32 i = 0; i < targets.property("length").toUInt(); ++i) {
                const auto target = targets.property(i);
                if (!target.isString() || target.toString().isEmpty() ||
                    photons.surfaceUrls.contains(target.toString())) {
                    *error = "Invalid or duplicate photon export target.";
                    return false;
                }
                photons.surfaceUrls.append(target.toString());
            }
        }
    } else if (!options.property("photonFileName").isUndefined() ||
               !options.property("photonFileSize").isUndefined() ||
               !options.property("photonSurfaces").isUndefined()) {
        *error = "File photon options require an export directory.";
        return false;
    }
    if (!scene.isUndefined()) {
        *file = nativePath(scene.toString());
        return session.prepare(*file, config, update.toBool(), error, {}, photons);
    }
    file->clear();
    if (!m_editor) {
        *error = "Load a project or specify options.scene before tracing.";
        return false;
    }
    auto document = m_editor->snapshot(update.toBool(), error);
    return document && session.prepare(std::move(document), config, error, {}, photons);
}

QJSValue HeadlessScriptApi::runSurfacePowerAnalysis(const QJSValue& options)
{
    const QString prefix = "tn.runSurfacePowerAnalysis: ";
    if (m_pendingTrace || !options.isObject() || options.isArray() || options.isCallable()) {
        recordError(prefix + "Expected an options object and no active trace.");
        return {};
    }
    const QStringList keys{"scene", "rays", "seed", "updateTrackers", "surfaces", "outputDir"};
    QJSValueIterator fields(options);
    while (fields.hasNext()) {
        fields.next();
        if (!keys.contains(fields.name())) {
            recordError(prefix + "Unknown option: " + fields.name());
            return {};
        }
    }
    const auto scene = options.property("scene");
    const auto output = options.property("outputDir");
    const bool live = scene.isUndefined();
    if ((!live && (!scene.isString() || scene.toString().trimmed().isEmpty())) ||
        (live && !m_editor) ||
        (!output.isUndefined() && (!output.isString() || output.toString().trimmed().isEmpty()))) {
        recordError(prefix + "Load a project or specify a saved scene path; optionally specify a new output directory.");
        return {};
    }
    auto* host = qobject_cast<ScriptHost*>(m_engine->globalObject().property("__tonatiuhppScriptHost").toQObject());
    const QString path = live ? QString() : nativePath(scene.toString());
    const QString directory = output.isUndefined() ? QString() :
        (host ? host->resolvePath(output.toString()) : absoluteFilePath(output.toString()));
    QJsonObject parameters = QJsonObject::fromVariantMap(options.toVariant().toMap());
    parameters.remove("scene");
    parameters.remove("outputDir");
    if (parameters.contains("updateTrackers"))
        parameters.insert("update_trackers", parameters.take("updateTrackers"));
    SimulationConfig config;
    bool updateTrackers = false;
    QString error;
    NativeScientificSession session;
    if (!SurfacePowerFiles::parseAnalysisParameters(parameters, &config, &updateTrackers, &error) ||
        (!directory.isEmpty() && !SurfacePowerFiles::validateNewResultDirectory(directory, &error)) ||
        !(live ? session.prepare(m_editor->snapshot(updateTrackers, &error), config, &error) :
                  session.prepare(path, config, updateTrackers, &error)) ||
        !session.start(&error) || !session.waitForFinished(&error) ||
        (!directory.isEmpty() && !SurfacePowerFiles::saveSurfacePowerResults(directory, path,
            static_cast<ulong>(config.masterSeed), updateTrackers, false, session.result(), &error,
            live, live, live ? m_editor->sourcePath() : QString()))) {
        recordError(prefix + error);
        return {};
    }
    return m_engine->toScriptValue(SurfacePowerFiles::integratedSurfacePowerJson(session.result()).toVariantMap());
}

QJSValue HeadlessScriptApi::traceScene(const QJSValue& optionsValue)
{
    if (m_pendingTrace) {
        recordError("tn.traceScene failed: finish the active script trace first.");
        return QJSValue();
    }
    if (!m_engine) {
        recordError("tn.traceScene failed: script engine is not available.");
        return QJSValue();
    }
    if (!optionsValue.isObject()) {
        recordError("tn.traceScene failed: options must be an object.");
        return QJSValue();
    }

    const QJSValue sceneValue = optionsValue.property("scene");
    ulong rays = 0;
    QString errorMessage;
    const QJSValue raysValue = optionsValue.property("rays");
    if (raysValue.isUndefined() || !readIntegerOption(raysValue, "options.rays", false, &rays, &errorMessage)) {
        recordError(QString("tn.traceScene failed: %1").arg(errorMessage.isEmpty() ? QStringLiteral("options.rays is required.") : errorMessage));
        return QJSValue();
    }

    ulong seed = 0;
    const QJSValue seedValue = optionsValue.property("seed");
    if (!seedValue.isUndefined() && !readIntegerOption(seedValue, "options.seed", true, &seed, &errorMessage)) {
        recordError(QString("tn.traceScene failed: %1").arg(errorMessage));
        return QJSValue();
    }

    QString sceneFileName = sceneValue.toString();
    NativeScientificSession session;
    SimulationConfig config;
    config.rays = rays;
    config.masterSeed = seed;
    if (!prepareNative(session, optionsValue, config, true, &sceneFileName, &errorMessage)
        || !session.start(&errorMessage)
        || !session.waitForFinished(&errorMessage)) {
        recordError(QString("tn.traceScene failed for %1: %2").arg(absoluteFilePath(sceneFileName), errorMessage));
        return QJSValue();
    }

    return makeTraceSummary(m_engine, sceneFileName.isEmpty() ? QString() : absoluteFilePath(sceneFileName), rays, seed, session.result());
}

QJSValue HeadlessScriptApi::startTrace(const QJSValue& options)
{
    if (!m_engine)
        return QJSValue();
    if (m_pendingTrace)
        return failStartTrace(m_engine, "a script trace is already active; call tn.finishTrace first.");
    if (!options.isObject())
        return failStartTrace(m_engine, "options must be an object.");

    const QJSValue sceneValue = options.property("scene");
    ulong rays = 0;
    QString error;
    const QJSValue raysValue = options.property("rays");
    if (raysValue.isUndefined()
        || !readIntegerOption(raysValue, "options.rays", false, &rays, &error))
        return failStartTrace(m_engine, error.isEmpty() ? QStringLiteral("options.rays is required.") : error);

    ulong seed = 0;
    const QJSValue seedValue = options.property("seed");
    if (!seedValue.isUndefined()
        && !readIntegerOption(seedValue, "options.seed", true, &seed, &error))
        return failStartTrace(m_engine, error);
    QString path;
    auto session = std::make_unique<HeadlessTraceSession>();
    SimulationConfig config;
    config.rays = rays;
    config.masterSeed = seed;
    if (!prepareNative(*session, options, config, false, &path, &error) || !session->start(&error))
        return failStartTrace(m_engine, QString("cannot start %1: %2").arg(path, error));
    m_pendingTrace = std::move(session);
    m_pendingSceneFile = path.isEmpty() ? QString() : absoluteFilePath(path);
    m_pendingRays = rays;
    m_pendingSeed = seed;
    QJSValue started = m_engine->newObject();
    started.setProperty("status", QJSValue(QStringLiteral("running")));
    started.setProperty("rays_requested", QJSValue(static_cast<double>(rays)));
    started.setProperty("seed", QJSValue(static_cast<double>(seed)));
    started.setProperty("scene_file", m_pendingSceneFile.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(m_pendingSceneFile));
    return started;
}

QJSValue HeadlessScriptApi::cancelTrace()
{
    if (!m_pendingTrace || !m_pendingTrace->isRunning()) {
        if (m_engine)
            m_engine->throwError(QStringLiteral("tn.cancelTrace failed: no active script trace; call tn.startTrace first."));
        return QJSValue();
    }
    // This only requests cancellation. finishTrace() always joins workers.
    m_pendingTrace->cancel();
    return QJSValue(true);
}

QJSValue HeadlessScriptApi::finishTrace()
{
    if (!m_pendingTrace) {
        if (m_engine)
            m_engine->throwError(QStringLiteral("tn.finishTrace failed: no active script trace."));
        return QJSValue();
    }

    // Releasing the owning pointer here also makes the host reusable after
    // a cancelled or failed run, with all worker/resource joins complete.
    std::unique_ptr<HeadlessTraceSession> finished = std::move(m_pendingTrace);
    QString error;
    const bool success = finished->waitForFinished(&error);
    if (!success && finished->state() != HeadlessTraceSession::State::Cancelled) {
        if (m_engine)
            m_engine->throwError(QStringLiteral("tn.finishTrace failed: ") + error);
        return QJSValue();
    }

    QJSValue result;
    if (success && finished->state() == HeadlessTraceSession::State::Completed) {
        result = makeTraceSummary(m_engine, m_pendingSceneFile,
                                  m_pendingRays, m_pendingSeed, finished->result());
        result.setProperty("status", QJSValue(QStringLiteral("completed")));
        result.setProperty("accepted", QJSValue(true));
        result.setProperty("rays_requested", QJSValue(static_cast<double>(m_pendingRays)));
    } else {
        // Cancellation is NOT a successful trace. Return counters only; do
        // not supply final area, irradiance, or power that could be mistaken
        // for scientifically accepted results.
        result = m_engine->newObject();
        result.setProperty("status", QJSValue(QStringLiteral("cancelled")));
        result.setProperty("accepted", QJSValue(false));
        result.setProperty("no_export", QJSValue(true));
        result.setProperty("photon_export", QJSValue(false));
        result.setProperty("export_failed", QJSValue(finished->exportFailed()));
        result.setProperty("rays_requested", QJSValue(static_cast<double>(m_pendingRays)));
        result.setProperty("rays_traced", QJSValue(static_cast<double>(finished->fullyCompletedRays())));
        result.setProperty("chunks_completed", QJSValue(static_cast<double>(finished->fullyCompletedChunks())));
        result.setProperty("elapsed_seconds", QJSValue(finished->result().elapsedSeconds));
    }
    return result;
}

bool HeadlessScriptApi::abandonTrace()
{
    if (!m_pendingTrace)
        return false;
    std::unique_ptr<HeadlessTraceSession> abandoned = std::move(m_pendingTrace);
    if (abandoned->isRunning()) {
        abandoned->cancel();
        QString ignoredError;
        abandoned->waitForFinished(&ignoredError);
    }
    return true;
}


void HeadlessScriptApi::recordError(const QString& message)
{
    m_errors << message;
    QTextStream err(stderr);
    err << message << Qt::endl;
}

QString HeadlessScriptApi::toDisplayString(const QJSValue& value) const
{
    if (value.isUndefined())
        return "undefined";
    if (value.isNull())
        return "null";
    if (value.isString() || value.isNumber() || value.isBool())
        return value.toString();

    QString errorMessage;
    const QString json = toJsonString(value, &errorMessage);
    if (errorMessage.isEmpty())
        return json.trimmed();

    return value.toString();
}

QString HeadlessScriptApi::toJsonString(const QJSValue& value, QString* errorMessage) const
{
    if (errorMessage)
        errorMessage->clear();

    if (!m_engine) {
        if (errorMessage)
            *errorMessage = "script engine is not available.";
        return QString();
    }

    QJSValue stringify = m_engine->evaluate("(function(value) { return JSON.stringify(value, null, 2); })",
        QStringLiteral("<headless-json>"));
    if (stringify.isError()) {
        if (errorMessage)
            *errorMessage = stringify.toString();
        return QString();
    }

    QJSValueList arguments;
    arguments << value;
    QJSValue serialized = stringify.call(arguments);
    if (serialized.isError()) {
        if (errorMessage)
            *errorMessage = serialized.toString();
        return QString();
    }
    if (serialized.isUndefined()) {
        if (errorMessage)
            *errorMessage = "value is not JSON serializable.";
        return QString();
    }

    return serialized.toString() + "\n";
}

int HeadlessScriptHost::runScript(const QString& fileName, bool fromStdin, const QString& sceneInput,
                                 const QString& sceneBase,const QString& sceneOutput) const
{
    QTextStream err(stderr);

    if (fileName.trimmed().isEmpty()) {
        err << "run-script requires a script file path." << Qt::endl;
        return 2;
    }

    QFileInfo scriptInfo(fileName);
    if (!fromStdin && (!scriptInfo.exists() || !scriptInfo.isFile())) {
        err << "Script file not found: " << scriptInfo.absoluteFilePath() << Qt::endl;
        return 1;
    }

    QByteArray scriptBytes;
    if (fromStdin) {
        // Read a redirected stream through the C runtime rather than QFile's
        // file engine, which can report normal Windows pipe closure as an error.
#ifdef Q_OS_WIN
        // Preserve the editor's UTF-8 bytes, including CR and control-Z.
        if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
            err << "Cannot set standard input to binary mode." << Qt::endl;
            return 1;
        }
#endif
        char buffer[8192];
        for (;;) {
            const auto count = std::fread(buffer, 1, sizeof(buffer), stdin);
            if (count != 0)
                scriptBytes.append(buffer, static_cast<qsizetype>(count));
            if (count < sizeof(buffer)) {
                if (std::ferror(stdin) || !std::feof(stdin)) {
                    err << "Cannot read script source from standard input." << Qt::endl;
                    return 1;
                }
                break;
            }
        }
    } else {
        QFile scriptFile(scriptInfo.absoluteFilePath());
        if (!scriptFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            err << "Cannot open script file " << scriptInfo.absoluteFilePath() << ": " << scriptFile.errorString() << Qt::endl;
            return 1;
        }
        scriptBytes = scriptFile.readAll();
        if (scriptFile.error() != QFileDevice::NoError) {
            err << "Cannot read script file " << scriptInfo.absoluteFilePath() << ": " << scriptFile.errorString() << Qt::endl;
            return 1;
        }
    }

    const QString source = QString::fromUtf8(scriptBytes);

    // This script owns its in-memory document and factory registry; neither
    // depends on widgets, a MainWindow, or a process-global scene pointer.
    ScriptHost host;
    QJSEngine& engine = *host.engine();
    HeadlessScriptApi api(&engine);
    QJSEngine::setObjectOwnership(&api, QJSEngine::CppOwnership);
    engine.globalObject().setProperty("__tonatiuhppHeadlessApi", engine.newQObject(&api));

    QString sceneError;
    if (!sceneInput.isEmpty() && !api.importScene(sceneInput,sceneBase,&sceneError)) {
        err << "Cannot initialize script document: " << sceneError << Qt::endl;
        return 1;
    }
    const auto nativeBootstrap=host.evaluate(QString::fromUtf8(NativeScriptSceneBootstrap),QStringLiteral("<native-scene-api>"));
    if (nativeBootstrap.isError()) { err << nativeBootstrap.toString() << Qt::endl; return 1; }

    const QString bootstrap = QStringLiteral(R"JS(
(function(global) {
  const api = global.__tonatiuhppHeadlessApi;
  const sceneApi = global.__tonatiuhppSceneApi || {};
  global.print = function(value) {
    return api.print(value);
  };

  function requirePath(apiName, path) {
    if (path === undefined || path === null || String(path).trim() === "") {
      throw new Error(apiName + " requires a non-empty path.");
    }
    return String(path);
  }

  const tnApi = {
    // Forward bound QObject methods rather than adding a JavaScript call frame.
    // Native errors should identify the caller in the user script.
    getScene: sceneApi.getScene,
    Clear: sceneApi.Clear,
    InsertScene: sceneApi.InsertScene,
    saveScene: sceneApi.saveScene || api.saveScene,
    loadScene: sceneApi.loadScene || api.loadScene,
    FindInterception: sceneApi.FindInterception,
    ChangeSunPosition: sceneApi.ChangeSunPosition,
    SetValue: sceneApi.SetValue || api.SetValue,
    replaceNodeBody: api.replaceNodeBody,
    listSceneNodes: api.listSceneNodes,
    SetRaysGrid: sceneApi.SetRaysGrid,
    SetRaysNumber: sceneApi.SetRaysNumber,
    SetExportAllPhotonMap: sceneApi.SetExportAllPhotonMap,
    SetExportCoordinates: sceneApi.SetExportCoordinates,
    SetExportIntersectionSurface: sceneApi.SetExportIntersectionSurface,
    SetExportIntersectionSurfaceSide: sceneApi.SetExportIntersectionSurfaceSide,
    SetExportPhotonMapType: sceneApi.SetExportPhotonMapType,
    SetExportPreviousNextPhotonID: sceneApi.SetExportPreviousNextPhotonID,
    SetExportTypeParameterValue: sceneApi.SetExportTypeParameterValue,
    AddExportSurfaceURL: sceneApi.AddExportSurfaceURL,
    SetPhotonBufferSize: sceneApi.SetPhotonBufferSize,
    SetPhotonBufferAppend: sceneApi.SetPhotonBufferAppend,
    Run: sceneApi.Run,
    RunFluxAnalysis: sceneApi.RunFluxAnalysis,
    runSurfacePowerAnalysis: sceneApi.runSurfacePowerAnalysis || api.runSurfacePowerAnalysis,
    writeJson: function(path, value) {
      return api.writeJson(requirePath("tn.writeJson", path), value);
    },
    validateScene: function(path) {
      return api.validateScene(requirePath("tn.validateScene", path));
    },
    runBenchmark: function(path) {
      return api.runBenchmark(requirePath("tn.runBenchmark", path));
    },
    traceScene: function(options) {
      return api.traceScene(options);
    },
    // Forward the bound native functions for accurate user-source lines.
    startTrace: api.startTrace,
    cancelTrace: api.cancelTrace,
    finishTrace: api.finishTrace
  };

  if (typeof Proxy === "function") {
    global.tn = new Proxy(tnApi, {
      get: function(target, property) {
        if (property in target && target[property] !== undefined) {
          return target[property];
        }
        if (String(property) === "then") {
          return undefined;
        }
        return function() {
          throw new Error("Headless script API does not support '" + String(property) + "'. Available APIs: print, " + Object.keys(tnApi).filter(function(key) { return typeof tnApi[key] === "function"; }).join(", "));
        };
      }
    });
  } else {
    global.tn = tnApi;
  }

  global.tonatiuh = global.tn;
})(this);
)JS");

    QJSValue bootstrapResult = host.evaluate(bootstrap, QStringLiteral("<headless-bootstrap>"));
    if (bootstrapResult.isError()) {
        err << "Cannot initialize headless script host: " << bootstrapResult.toString() << Qt::endl;
        return 1;
    }

    QJSValue result = host.evaluate(source, scriptInfo.absoluteFilePath(), 1);
    const bool unfinishedTrace = api.abandonTrace(); // Joins even on JS errors.
    if (result.isError()) {
        printScriptError(result, scriptInfo.absoluteFilePath(), source);
        return 1;
    }

    if (unfinishedTrace) {
        err << "Script ended without tn.finishTrace: unfinished trace was cancelled and joined." << Qt::endl;
        return 1;
    }
    if (api.hasErrors()) {
        err << "Headless script completed with " << api.errors().size() << " API error(s)." << Qt::endl;
        return 1;
    }

    if (!sceneOutput.isEmpty() && !api.exportScene(sceneOutput,&sceneError)) { err << sceneError << Qt::endl; return 1; }
    return 0;
}

void HeadlessScriptHost::printScriptError(const QJSValue& error, const QString& fileName, const QString& source) const
{
    QTextStream err(stderr);

    const int lineNumber = error.property("lineNumber").toInt();
    err << "Script execution failed: "
        << ScriptHost::formatError(error, fileName) << Qt::endl;

    const QString context = scriptLineAt(source, lineNumber);
    if (!context.isEmpty())
        err << "  " << lineNumber << " | " << context << Qt::endl;

    const QString stack = error.property("stack").toString();
    if (!stack.isEmpty())
        err << "Stack:" << Qt::endl << stack << Qt::endl;
}
