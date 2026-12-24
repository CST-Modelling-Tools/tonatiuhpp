#include "IfwUpdateService.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>
#include <QRegularExpression>
#include <QXmlStreamReader>

namespace
{
QStringList maintenanceToolNames()
{
#if defined(Q_OS_WIN)
    return { "MaintenanceTool.exe", "maintenancetool.exe" };
#elif defined(Q_OS_MACOS)
    return {
        "MaintenanceTool.app/Contents/MacOS/MaintenanceTool",
        "maintenancetool.app/Contents/MacOS/maintenancetool",
        "MaintenanceTool",
        "maintenancetool"
    };
#else
    return { "MaintenanceTool", "maintenancetool", "MaintenanceTool.run", "maintenancetool.run" };
#endif
}

bool isRunnableFile(const QString& path)
{
    QFileInfo info(path);
    return info.exists() && info.isFile() && info.isExecutable();
}

QString normalizedProcessText(const QByteArray& output, const QByteArray& errorOutput)
{
    QString text = QString::fromLocal8Bit(output);
    QString errorText = QString::fromLocal8Bit(errorOutput);
    if (!errorText.trimmed().isEmpty()) {
        if (!text.trimmed().isEmpty())
            text += "\n";
        text += errorText;
    }
    return text.trimmed();
}

enum class UpdateResponse { Available, None, Unrecognized };

bool isIfwDiagnostic(const QString& line)
{
    static const QRegularExpression timestamp(R"(^\[\d+\]\s+)");
    return timestamp.match(line).hasMatch();
}

UpdateResponse parseUpdatesXml(const QString& xml)
{
    QXmlStreamReader reader(xml);
    int depth = 0;
    int count = 0;
    bool rootSeen = false;
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::StartElement) {
            if (!reader.namespaceUri().isEmpty())
                return UpdateResponse::Unrecognized;
            if (depth == 0) {
                if (rootSeen || reader.name() != QStringLiteral("updates"))
                    return UpdateResponse::Unrecognized;
                rootSeen = true;
            } else if (depth == 1) {
                if (reader.name() != QStringLiteral("update") ||
                    reader.attributes().value(QStringLiteral("id")).trimmed().isEmpty() ||
                    reader.attributes().value(QStringLiteral("version")).trimmed().isEmpty())
                    return UpdateResponse::Unrecognized;
                ++count;
            } else {
                return UpdateResponse::Unrecognized;
            }
            ++depth;
        } else if (token == QXmlStreamReader::EndElement) {
            --depth;
        } else if (token == QXmlStreamReader::DTD ||
                   token == QXmlStreamReader::EntityReference ||
                   (token == QXmlStreamReader::Characters && !reader.isWhitespace())) {
            return UpdateResponse::Unrecognized;
        }
    }
    if (reader.hasError() || !rootSeen || depth != 0)
        return UpdateResponse::Unrecognized;
    return count > 0 ? UpdateResponse::Available : UpdateResponse::None;
}

UpdateResponse classifyUpdateResponse(const QString& output)
{
    QStringList lines = output.split('\n');
    // IFW may print timestamped diagnostics before the XML on stdout, or
    // on stderr (which normalizedProcessText appends after stdout).
    for (qsizetype i = 0; i < lines.size(); ++i) {
        QString line = lines[i].trimmed();
        if (line.startsWith(QChar(0xfeff)))
            line.remove(0, 1);
        if (!line.startsWith('<'))
            continue;

        lines[i] = line;
        qsizetype end = lines.size();
        while (end > i + 1 &&
               (lines[end - 1].trimmed().isEmpty() ||
                isIfwDiagnostic(lines[end - 1].trimmed())))
            --end;
        // An XML response is authoritative, even if preceding logs mention
        // updates. Malformed XML is a failure, never a prose fallback.
        return parseUpdatesXml(lines.mid(i, end - i).join('\n'));
    }

    // IFW may emit a plain-text status instead (notably for no updates).
    static const QRegularExpression timestamp(R"(^\[\d+\]\s+)");
    bool available = false;
    bool none = false;
    for (QString line : lines) {
        line = line.trimmed().toLower();
        line.remove(timestamp);
        // IFW 4.7 emits its no-update status via qCWarning, with an
        // optional source-location suffix in builds with log context.
        if (line.startsWith("warning: ")) {
            line.remove(0, 9);
            static const QRegularExpression sourceLocation(R"( \(.*:\d+, .*\)$)");
            line.remove(sourceLocation);
        }
        if (line.endsWith('.'))
            line.chop(1);
        if (line == "updates available" || line == "update available" ||
            line == "available updates" || line == "available update" ||
            line == "there are updates available")
            available = true;
        if (line == "no updates" || line == "no update available" ||
            line == "no updates available" || line == "there are no updates available" ||
            line == "there are currently no updates available")
            none = true;
    }
    if (available == none)
        return UpdateResponse::Unrecognized;
    return available ? UpdateResponse::Available : UpdateResponse::None;
}

#if defined(Q_OS_LINUX)
// The Linux launcher sets the bundled Qt runtime environment before starting
// Tonatiuh++. MaintenanceTool is launched as a detached child process, so make
// the same runtime paths explicit here; otherwise IFW may resolve system Qt
// plugins such as /usr/lib/.../qt6/plugins/platforms/xcb instead of the
// bundled plugins.
QProcessEnvironment maintenanceToolEnvironment(const QFileInfo& toolInfo)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QDir searchDir(toolInfo.absoluteDir());

    while (!searchDir.isRoot()) {
        if (searchDir.exists("bin/platforms") && searchDir.exists("lib"))
            break;
        if (!searchDir.cdUp())
            break;
    }

    const QString libDir = searchDir.absoluteFilePath("lib");
    if (QDir(libDir).exists()) {
        QString ldLibraryPath = libDir;
        const QString existing = env.value("LD_LIBRARY_PATH");
        if (!existing.isEmpty())
            ldLibraryPath += QDir::listSeparator() + existing;
        env.insert("LD_LIBRARY_PATH", ldLibraryPath);
    }

    const QString binDir = searchDir.absoluteFilePath("bin");
    if (QDir(binDir).exists()) {
        env.insert("QT_PLUGIN_PATH", binDir);
        env.insert("QT_QPA_PLATFORM_PLUGIN_PATH", QDir(binDir).absoluteFilePath("platforms"));
    }

    return env;
}
#endif
}

IfwUpdateService::IfwUpdateService(QObject* parent):
    IfwUpdateService(locateMaintenanceTool(), parent)
{
}

IfwUpdateService::IfwUpdateService(const QString& maintenanceToolPath, QObject* parent):
    QObject(parent),
    m_process(nullptr),
    m_status(Idle),
    m_maintenanceToolPath(maintenanceToolPath),
    m_statusMessage("Update status has not been checked yet.")
{
}

IfwUpdateService::~IfwUpdateService()
{
    if (!m_process)
        return;

    m_process->disconnect(this);
    if (m_process->state() != QProcess::NotRunning)
        m_process->kill();
}

void IfwUpdateService::checkForUpdates()
{
    if (m_process && m_process->state() != QProcess::NotRunning)
        return;

    if (m_maintenanceToolPath.isEmpty())
        m_maintenanceToolPath = locateMaintenanceTool();

    if (m_maintenanceToolPath.isEmpty()) {
        setStatus(
            MaintenanceToolMissing,
            "Update checks require the Qt Installer Framework MaintenanceTool.",
            "MaintenanceTool was not found next to this Tonatiuh++ installation."
        );
        return;
    }

    if (!m_process) {
        m_process = new QProcess(this);
        connect(
            m_process,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this,
            &IfwUpdateService::onProcessFinished
        );
        connect(
            m_process,
            &QProcess::errorOccurred,
            this,
            &IfwUpdateService::onProcessError
        );
    }

    setStatus(Checking, "Checking for updates...");
    QFileInfo toolInfo(m_maintenanceToolPath);
#if defined(Q_OS_LINUX)
    m_process->setProcessEnvironment(maintenanceToolEnvironment(toolInfo));
#endif
    m_process->setProgram(toolInfo.absoluteFilePath());
    m_process->setArguments({ "check-updates" });
    m_process->setWorkingDirectory(toolInfo.absolutePath());
    m_process->start();
}

void IfwUpdateService::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (exitStatus != QProcess::NormalExit) {
        failCheck("Update check failed.", "MaintenanceTool stopped unexpectedly.");
        return;
    }
    finishCheck(exitCode);
}

void IfwUpdateService::onProcessError(QProcess::ProcessError)
{
    failCheck("Update check failed.", m_process ? m_process->errorString() : QString());
}

bool IfwUpdateService::startUpdater(QString* errorMessage)
{
    if (errorMessage)
        errorMessage->clear();

    if (m_process && m_process->state() != QProcess::NotRunning) {
        if (errorMessage)
            *errorMessage = "The MaintenanceTool is still checking for updates.";
        return false;
    }

    if (m_maintenanceToolPath.isEmpty())
        m_maintenanceToolPath = locateMaintenanceTool();

    if (m_maintenanceToolPath.isEmpty()) {
        if (errorMessage)
            *errorMessage = "MaintenanceTool was not found next to this Tonatiuh++ installation.";
        return false;
    }

    QFileInfo toolInfo(m_maintenanceToolPath);
    QProcess updaterProcess;
    updaterProcess.setProgram(toolInfo.absoluteFilePath());
    updaterProcess.setArguments({ "--start-updater" });
    updaterProcess.setWorkingDirectory(toolInfo.absolutePath());
#if defined(Q_OS_LINUX)
    updaterProcess.setProcessEnvironment(maintenanceToolEnvironment(toolInfo));
#endif

    qint64 processId = 0;
    bool started = updaterProcess.startDetached(&processId);
    if (!started && errorMessage)
        *errorMessage = QString("Could not start MaintenanceTool:\n%1").arg(toolInfo.absoluteFilePath());

    return started;
}

void IfwUpdateService::setStatus(Status status, const QString& message, const QString& details)
{
    m_status = status;
    m_statusMessage = message;
    m_updateDetails = details.trimmed();
    emit statusChanged(m_status);
}

void IfwUpdateService::finishCheck(int exitCode)
{
    // A process error may already have failed this check.
    if (m_status != Checking)
        return;
    QByteArray standardOutput = m_process->readAllStandardOutput();
    QByteArray standardError = m_process->readAllStandardError();
    QString output = normalizedProcessText(standardOutput, standardError);

    if (exitCode != 0) {
        failCheck("Update check failed.", output.isEmpty()
            ? QString("MaintenanceTool returned exit code %1.").arg(exitCode) : output);
        return;
    }

    const UpdateResponse response = classifyUpdateResponse(output);
    if (response == UpdateResponse::None) {
        setStatus(UpToDate, "Tonatiuh++ is up to date.", output);
        return;
    }

    if (response == UpdateResponse::Available) {
        setStatus(UpdateAvailable, "Tonatiuh++ updates are available.", output);
        return;
    }

    failCheck("Update check returned an unrecognized response.", output);
}

void IfwUpdateService::failCheck(const QString& message, const QString& details)
{
    if (m_process && m_process->state() != QProcess::NotRunning)
        m_process->kill();
    setStatus(CheckFailed, message, details);
}

QString IfwUpdateService::locateMaintenanceTool()
{
    QStringList baseDirectories;
    QDir dir(QCoreApplication::applicationDirPath());
    for (int depth = 0; depth < 6; ++depth) {
        QString path = dir.absolutePath();
        if (!baseDirectories.contains(path))
            baseDirectories << path;
        if (!dir.cdUp())
            break;
    }

    const QStringList names = maintenanceToolNames();
    for (const QString& baseDirectory : baseDirectories) {
        QDir base(baseDirectory);
        for (const QString& name : names) {
            QString candidate = base.absoluteFilePath(name);
            if (isRunnableFile(candidate))
                return QFileInfo(candidate).absoluteFilePath();
        }
    }

    return QString();
}
