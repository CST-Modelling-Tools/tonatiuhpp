#pragma once

#include <memory>

#include <QObject>
#include <QJSValue>
#include <QString>
#include <QStringList>
#include "core/SimulationConfig.h"
#include "script/ScriptPhotonExportConfig.h"

class QJSEngine;
class NativeScientificSession;
class NativeProjectEditor;
struct SimulationConfig;
using HeadlessTraceSession = NativeScientificSession;

class HeadlessScriptApi : public QObject
{
    Q_OBJECT

public:
    explicit HeadlessScriptApi(QJSEngine* engine, QObject* parent = nullptr);
    ~HeadlessScriptApi() override;

    Q_INVOKABLE void print(const QJSValue& value);
    Q_INVOKABLE bool writeJson(const QString& fileName, const QJSValue& value);
    Q_INVOKABLE bool validateScene(const QString& fileName);
    Q_INVOKABLE int runBenchmark(const QString& configFileName);
    Q_INVOKABLE bool loadScene(const QString& path);
    Q_INVOKABLE bool saveScene(const QString& path);
    Q_INVOKABLE QJSValue SetValue(const QJSValue& occurrence, const QJSValue& field, const QJSValue& value);
    Q_INVOKABLE bool replaceNodeBody(const QString& occurrence, const QString& body);
    Q_INVOKABLE QJSValue listSceneNodes();
    Q_INVOKABLE QJSValue runSurfacePowerAnalysis(const QJSValue& options);
    Q_INVOKABLE QJSValue traceScene(const QJSValue& options);
    // No-export file-based async session: cancellation is explicit, and a
    // cancelled result never contains accepted scientific output fields.
    Q_INVOKABLE QJSValue startTrace(const QJSValue& options);
    Q_INVOKABLE QJSValue cancelTrace();
    Q_INVOKABLE QJSValue finishTrace();

    Q_INVOKABLE bool scriptClear();
    Q_INVOKABLE QJSValue scriptDefaults(const QString& type);
    Q_INVOKABLE QString scriptProfile(const QString& type);
    Q_INVOKABLE bool scriptInsert(const QString& parent,const QString& name,const QString& type,const QString& body);
    Q_INVOKABLE bool scriptRename(const QString& occurrence,const QString& name);
    Q_INVOKABLE QJSValue scriptReadFields(const QString& text);
    Q_INVOKABLE QString scriptValue(const QString& occurrence,const QString& owner,const QString& path,const QString& field);
    Q_INVOKABLE bool scriptReplacePart(const QString& occurrence,const QString& owner,const QString& path,const QString& field,const QString& text);
    Q_INVOKABLE bool scriptReplaceShape(const QString& occurrence,const QString& type,const QString& profile);
    Q_INVOKABLE QString scriptPart(const QString& occurrence,const QString& owner,const QString& path);
    Q_INVOKABLE bool scriptChange(const QString& occurrence,const QString& owner,const QString& path,const QString& field,const QString& value);
    Q_INVOKABLE QJSValue scriptInterception(const QString& surface,const QJSValue& rays,bool show);
    Q_INVOKABLE QJSValue scriptSun(const QJSValue& args);
    Q_INVOKABLE bool scriptRays(const QJSValue& rays);
    Q_INVOKABLE bool scriptGrid(const QJSValue& width,const QJSValue& height);
    Q_INVOKABLE QJSValue scriptFlux(const QJSValue& args);
    Q_INVOKABLE bool scriptExport(const QString& operation,const QJSValue& args);
    Q_INVOKABLE QJSValue scriptRun(const QJSValue& seed);
    Q_INVOKABLE bool scriptHasScene() const { return bool(m_editor); }
    bool importScene(const QString& path,const QString& base,QString* error);
    bool exportScene(const QString& path,QString* error) const;

    // Host end-of-evaluation cleanup: abort unfinished traces, join workers.
    // A script that omitted finishTrace is a failure, never accepted output.
    bool abandonTrace();

    bool hasErrors() const { return !m_errors.isEmpty(); }
    QStringList errors() const { return m_errors; }

private:
    QString nativePath(const QString& path) const;
    bool prepareNative(NativeScientificSession& session, const QJSValue& options,
                       const SimulationConfig& config, bool allowExport, QString* file, QString* error);
    bool scriptFailure(const QString& error);
    SimulationConfig m_scriptConfig;
    ScriptPhotonExportState m_scriptExport;
    std::unique_ptr<NativeProjectEditor> m_editor;
    void recordError(const QString& message);
    QString toDisplayString(const QJSValue& value) const;
    QString toJsonString(const QJSValue& value, QString* errorMessage) const;

    QJSEngine* m_engine = nullptr;
    QStringList m_errors;
    // A host can own at most one script-controlled trace at a time.
    // SimulationSession joins workers and releases scene/plugin pins on exit.
    std::unique_ptr<HeadlessTraceSession> m_pendingTrace;
    QString m_pendingSceneFile;
    ulong m_pendingRays = 0;
    ulong m_pendingSeed = 0;
};

class HeadlessScriptHost
{
public:
    int runScript(const QString& fileName, bool fromStdin = false, const QString& sceneInput = {},
                  const QString& sceneBase = {}, const QString& sceneOutput = {}) const;

private:
    void printScriptError(const QJSValue& error, const QString& fileName, const QString& source) const;
};
