#include "ScriptWindow.h"
#include "libraries/ConstructionTiming.h"
#include "view/GuiEventTiming.h"
#include "ui_ScriptWindow.h"

#include <iostream>

#include <QDateTime>
#include <QElapsedTimer>
#include <QJSEngine>
#include <QDir>
#include <QMessageBox>
#include <QSettings>
#include <QFileDialog>
#include <QStandardPaths>
#include "core/ApplicationDataPaths.h"
#include <QTextStream>

Q_DECLARE_METATYPE(QVector<QVariant>)

#include "NodeObject.h"
#include "DataObject.h"
#include "ScriptHost.h"
#include "GuiScriptSceneAdapter.h"
#include "headless/HeadlessScriptHost.h"
#include "main/MainWindow.h"
#include "kernel/scene/TSceneKit.h"
#include "main/PluginManager.h"
#include "SyntaxHighlighter.h"
#include "ScriptRayTracer.h"
#include "tonatiuh_script.h"
#include "AboutScriptDialog.h"

//Q_SCRIPT_DECLARE_QMETAOBJECT(NodeObject, QObject*)
//Q_SCRIPT_DECLARE_QMETAOBJECT(DataObject, QObject*)
#include <QQmlEngine>
#include <QDebug>

namespace {
QString appBundleDataPath(const QString& relativePath)
{
    return TonatiuhppAppDataPaths::findDataDirectory(relativePath);
}

QString existingDirectoryOrFallback(const QString& preferredPath, const QString& fallbackPath = QString())
{
    QFileInfo preferredInfo(preferredPath);
    if (preferredInfo.exists()) {
        if (preferredInfo.isDir()) return preferredInfo.absoluteFilePath();
        return preferredInfo.absolutePath();
    }

    QFileInfo fallbackInfo(fallbackPath);
    if (fallbackInfo.exists()) {
        if (fallbackInfo.isDir()) return fallbackInfo.absoluteFilePath();
        return fallbackInfo.absolutePath();
    }

    QString docsDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (!docsDir.isEmpty() && QDir(docsDir).exists())
        return docsDir;

    return QDir::homePath();
}

QString openFileWithDirectory(QWidget* parent,
                              const QString& title,
                              const QString& initialDirectory,
                              const QString& filter)
{
    QFileDialog dialog(parent, title);
    dialog.setAcceptMode(QFileDialog::AcceptOpen);
    dialog.setFileMode(QFileDialog::ExistingFile);
    dialog.setNameFilter(filter);
    dialog.setDirectory(existingDirectoryOrFallback(initialDirectory));
#ifdef Q_OS_MACOS
    dialog.setOption(QFileDialog::DontUseNativeDialog, true);
#endif
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return QString();
    return dialog.selectedFiles().first();
}

QString saveFileWithDirectory(QWidget* parent,
                              const QString& title,
                              const QString& initialDirectory,
                              const QString& filter)
{
    QFileDialog dialog(parent, title);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilter(filter);
    dialog.setDirectory(existingDirectoryOrFallback(initialDirectory));
#ifdef Q_OS_MACOS
    dialog.setOption(QFileDialog::DontUseNativeDialog, true);
#endif
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return QString();
    return dialog.selectedFiles().first();
}
}

QString timeString()
{
    return QString("[%1] ").arg(QDateTime::currentDateTime().toString("hh:mm:ss"));
}

ScriptWindow::ScriptWindow(MainWindow* mw, QWidget* parent):
    QMainWindow(parent),
    ui(new Ui::ScriptWindow)
{
    ui->setupUi(this);

    int q = fontMetrics().height();
    resize(64*q, 48*q);

    int h = height();
    ui->splitter->setSizes({ int(0.8*h), int(0.2*h) });

    ui->logWidget->setFont(ui->codeEditor->font());

    m_syntax = new SyntaxHighlighter(ui->codeEditor->document());

    // The same evaluation host is used by GUI and both CLI launchers.
    m_host = new ScriptHost(this);
    m_engine = m_host->engine();
//    qScriptRegisterSequenceMetaType<QVector<QVariant>>(m_engine);

    // objects
    QJSValue tonatiuhObject = m_engine->newQObject(mw);
//    qDebug() << QQmlEngine::objectOwnership(tonatiuhObject.toQObject());
    QQmlEngine::setObjectOwnership(tonatiuhObject.toQObject(), QQmlEngine::CppOwnership); // important
    m_engine->globalObject().setProperty("tonatiuh", tonatiuhObject);
    m_engine->globalObject().setProperty("tn", tonatiuhObject);

    QJSValue consoleObject = m_engine->newQObject(ui->logWidget);
    m_engine->globalObject().setProperty("console", consoleObject);

    QObject* rayTracer = new ScriptRayTracer;
    QJSValue rayTracerObject = m_engine->newQObject(rayTracer);
    m_engine->globalObject().setProperty("rayTracer", rayTracerObject);

    // GUI-only scene and factory access is installed as a per-host adapter.
    installGuiScriptSceneAdapter(m_host, mw);

    // DataObject is registered by ScriptHost and uses its owning JS engine.

    // functions
    //    QString pluginsDirectory = QApplication::applicationDirPath() + QDir::separator() + "plugins";
    //    QCoreApplication::addLibraryPath(pluginsDirectory);
    //    QCoreApplication::addLibraryPath(QApplication::applicationDirPath());
//    QJSValue importFunction = m_engine->newFunction(ScriptWindow::ImportExtension);
//    m_engine->globalObject().setProperty("Import", importFunction, QJSValue::ReadOnly);

    QJSValue myExt = m_engine->newQObject(this);
    QQmlEngine::setObjectOwnership(myExt.toQObject(), QQmlEngine::CppOwnership); // important


//    QJSValue printFunction = m_engine->newFunction(ScriptWindow::print);
    m_engine->globalObject().setProperty("print", myExt.property("print"));

//    QJSValue timeFunction = m_engine->newFunction(ScriptWindow::printTimed);
    m_engine->globalObject().setProperty("printTimed", myExt.property("printTimed"));

    connect(mw, SIGNAL(Abort(QString)), this, SLOT(abortScript(QString)) );

    connect(ui->actionFileNew, SIGNAL(triggered()), this, SLOT(fileNew()) );
    connect(ui->actionFileOpen, SIGNAL(triggered()), this, SLOT(fileOpen()) );
    connect(ui->actionFileReopen, SIGNAL(triggered()), this, SLOT(fileReopen()) );
    connect(ui->actionFileSave, SIGNAL(triggered()), this, SLOT(fileSave()) );
    connect(ui->actionFileSaveAs, SIGNAL(triggered()), this, SLOT(fileSaveAs()) );
    connect(ui->actionRunScript, SIGNAL(triggered()), this, SLOT(runScript()) );
}

ScriptWindow::~ScriptWindow()
{
    // Release JS wrappers before destroying the editor/log widgets.
    delete m_host;
    m_host = nullptr;
    m_engine = nullptr;
    delete ui;
}

void ScriptWindow::runScript(QString fileName)
{
    if (fileName.isEmpty()) return;
    fileOpen(fileName);
    runScript();
    close();
}

bool ScriptWindow::isReady()
{
    if (!ui->codeEditor->document()->isModified())
        return true;

    QMessageBox::StandardButton answer = QMessageBox::warning(
        this, "Tonatiuh",
        "The document was modified.\n"
        "Do you want to save changes?",
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
        QMessageBox::Yes
    );

    if (answer == QMessageBox::Yes)
        return fileSave();
    if (answer == QMessageBox::No)
        return true;
    return false;
}

void ScriptWindow::fileOpen(QString fileName)
{
    if (!isReady()) return;

    if (fileName.isEmpty())
    {
        QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
        QString dirName = settings.value("dirProjects", "").toString();

        fileName = openFileWithDirectory(
            this, "Open File", dirName,
            "Tonatiuh script file (*.tnhpps)"
        );
        if (fileName.isEmpty()) return;

        QFileInfo fileInfo(fileName);
        settings.setValue("dirProjects", fileInfo.path());
    }

    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        QMessageBox::warning(
            this, "Tonatiuh",
            tr("Cannot open file %1.").arg(fileName)
        );
        return;
    }

    QTextDocument* document = ui->codeEditor->document();
    document->clear();
    document->setPlainText(file.readAll());
    document->setModified(false);

    setTitle(fileName);
}

void ScriptWindow::fileReopen()
{
    fileOpen(m_fileName);
}

void ScriptWindow::fileNew()
{
    if (!isReady()) return;

    QTextDocument* document = ui->codeEditor->document();
    document->clear();
    document->setModified(false);

    setTitle("");
}

bool ScriptWindow::fileSaveAs(QString fileName)
{
    if (fileName.isEmpty())
    {
        QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
        QString dirName = settings.value("dirProjects", "").toString();

        fileName = saveFileWithDirectory(
            this, "Save File", dirName,
            "Tonatiuh script file (*.tnhpps)"
        );
        if (fileName.isEmpty()) return false;

        QFileInfo fileInfo(fileName);
        settings.setValue("dirProjects", fileInfo.path());
    }

    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QMessageBox::warning(
            this, "Tonatiuh",
            tr("Cannot open file %1.").arg(fileName)
        );
        return false;
    }
    QTextStream out(&file); //? without stream

    QTextDocument* document = ui->codeEditor->document();
    out << document->toPlainText();
    document->setModified(false);

    setTitle(fileName);
    return true;
}

bool ScriptWindow::fileSave()
{
    return fileSaveAs(m_fileName);
}

// ScriptRayTracer is less general than MainWindow
// its functions are added by tonatiuh_script::init
// todo: why not to use as NodeObject?
// better make a class interface as NodeObject on top of ScriptRayTracer
// instead of global functions

void ScriptWindow::runScript()
{
    QStringList searchPaths = QDir::searchPaths("project");
    QFileInfo info(m_fileName);
    if (info.exists()) {
        QStringList temp;
        temp << info.absolutePath() << searchPaths;
        QDir::setSearchPaths("project", temp);
    }

    try {
//        int initialized = tonatiuh_script::init(m_engine);
//        if (!initialized)
//            throw timeString() + "Script engine could not start.";

        QJSValue rayTracerObject = m_engine->globalObject().property("rayTracer");
        ScriptRayTracer* rayTracer = (ScriptRayTracer*) rayTracerObject.toQObject();
        QFileInfo fileInfo(m_fileName);
        rayTracer->setDir(fileInfo.absoluteDir().absolutePath());

        QTextDocument* document = ui->codeEditor->document();
//        QString program = document->toPlainText();

//        QScriptSyntaxCheckResult check = m_engine->checkSyntax(program);
//        if (check.state() != QScriptSyntaxCheckResult::Valid)
//            throw timeString() + QString("Syntax error in line %1.\n%2")
//                .arg(check.errorLineNumber())
//                .arg(check.errorMessage());

        QElapsedTimer timer;
        timer.start();
        writeMessage(timeString() + "Script started.");

        const QString scriptName = m_fileName.isEmpty()
            ? QStringLiteral("<gui-editor>") : QFileInfo(m_fileName).absoluteFilePath();
        // Legacy synchronous tn.traceScene records errors instead of throwing.
        // Snapshot this editor host's error count so only THIS invocation is
        // treated as failed; older controlled errors must not poison recovery.
        const QJSValue traceValue = m_engine->globalObject().property("__tonatiuhppTraceApi");
        auto* traceApi = qobject_cast<HeadlessScriptApi*>(traceValue.toQObject());
        const qsizetype traceErrorsBefore = traceApi ? traceApi->errors().size() : 0;
        QJSValue result = m_host->evaluate(document->toPlainText(), scriptName);
        // An uncaught exception or an omitted finishTrace must not leave
        // workers running in the GUI background after the editor reports done.
        const bool unfinishedTrace = traceApi && traceApi->abandonTrace();
        if (result.isError())
            throw timeString() + QString("Script error: %1")
                .arg(ScriptHost::formatError(result, scriptName));
        if (unfinishedTrace)
            throw timeString() + QStringLiteral(
                "Script error: unfinished trace cancelled and joined; call tn.finishTrace() before returning.");
        if (traceApi && traceApi->errors().size() > traceErrorsBefore)
            throw timeString() + QString("Script error: %1")
                .arg(traceApi->errors().at(traceErrorsBefore));

        QString msg = timeString() + QString("Script finished in %1 s.")
                .arg(timer.elapsed()/1000., 0, 'f', 3);
        writeMessage(msg);

        TONATIUHPP_CONSTRUCTION_SCOPE(gcTiming, "gui_explicit_gc");
        m_engine->collectGarbage();
        TONATIUHPP_CONSTRUCTION_END(gcTiming);
    }
    catch (QString msg)
    {
        writeMessage(msg);
        std::cerr << msg.toStdString() << std::endl;
    }

    QDir::setSearchPaths("project", searchPaths);
}

void ScriptWindow::setTitle(QString fileName)
{
    m_fileName = fileName;

    QFileInfo fileInfo(fileName);
    QString title = "Untitled";
    if (!fileName.isEmpty())
        title = fileInfo.fileName();
    setWindowTitle(tr("%1[*] - Tonatiuh").arg(title));
}

void ScriptWindow::closeEvent(QCloseEvent* event)
{
    if (isReady())
        event->accept();
    else
        event->ignore();
}

void ScriptWindow::writeMessage(QString message)
{
    TONATIUHPP_CONSTRUCTION_SCOPE(appendTiming, "gui_message_append");
    ui->logWidget->appendPlainText(message);
    TONATIUHPP_CONSTRUCTION_END(appendTiming);
//    ui->logWidget->repaint();
    TONATIUHPP_CONSTRUCTION_SCOPE(eventTiming, "gui_message_events");
    {
        TONATIUHPP_GUI_EVENT_WINDOW(eventWindow, "gui_message_events");
        QCoreApplication::processEvents();
    }
    TONATIUHPP_CONSTRUCTION_END(eventTiming);
}

void ScriptWindow::abortScript(QString /*error*/)
{
//    QScriptContext* context = m_engine->currentContext();
//    context->throwError(error);
}

//QJSValue ScriptWindow::ImportExtension(QScriptContext* context, QJSEngine* engine)
//{
//    if (context->argumentCount() != 1) return false;
//    if (!context->argument(0).isString()) return false;
//    QString name = context->argument(0).toString();

//    if (!engine->importExtension(name).isUndefined())
//    {
//        QString msg = QString("Warning! %1 not found!").arg(name);

//        //    writeMessage(msg); //?
//        QJSValue object = engine->globalObject().property("console");
//        QPlainTextEdit* console = (QPlainTextEdit*) object.toQObject();
//        if (!console) return false;
//        console->appendPlainText(msg);
//        return false;
//    }

//    return true;
//}

QJSValue ScriptWindow::print(QString msg)
{
//    if (context->argumentCount() < 1) return false;
//    if (!context->argument(0).isString()) return false;
//    QString msg = context->argument(0).toString();

    QJSValue object = m_engine->globalObject().property("console");
    QPlainTextEdit* console = (QPlainTextEdit*) object.toQObject();
    if (!console) return false;
    TONATIUHPP_CONSTRUCTION_SCOPE(appendTiming, "gui_print_append");
    console->appendPlainText(msg);
    TONATIUHPP_CONSTRUCTION_END(appendTiming);
//    console->repaint();
//    repaint();
    TONATIUHPP_CONSTRUCTION_SCOPE(eventTiming, "gui_print_events");
    {
        TONATIUHPP_GUI_EVENT_WINDOW(eventWindow, "gui_print_events");
        QCoreApplication::processEvents();
    }
    TONATIUHPP_CONSTRUCTION_END(eventTiming);
    return true;
}


QJSValue ScriptWindow::printTimed(QString msg)
{
//    if (context->argumentCount() < 1) return false;
//    if (!context->argument(0).isString()) return false;
//    QString msg = timeString() + context->argument(0).toString();

    QJSValue object = m_engine->globalObject().property("console");
    QPlainTextEdit* console = (QPlainTextEdit*) object.toQObject();
    if (!console) return false;
    TONATIUHPP_CONSTRUCTION_SCOPE(appendTiming, "gui_print_timed_append");
    console->appendPlainText(timeString() + msg);
    TONATIUHPP_CONSTRUCTION_END(appendTiming);
//    console->repaint();
//    repaint(); // force refresh
    TONATIUHPP_CONSTRUCTION_SCOPE(eventTiming, "gui_print_timed_events");
    {
        TONATIUHPP_GUI_EVENT_WINDOW(eventWindow, "gui_print_timed_events");
        QCoreApplication::processEvents();
    }
    TONATIUHPP_CONSTRUCTION_END(eventTiming);
    return true;
}

void ScriptWindow::on_actionExamples_triggered()
{
    if (!isReady()) return;

    const QString scriptsDirectory = appBundleDataPath("examples/scripts");
    if (scriptsDirectory.isEmpty()) {
        QMessageBox::warning(this, tr("Example scripts not found"),
            tr("The Tonatiuh++ example scripts folder could not be located. "
               "Check that examples/scripts/ exists in the source checkout or installed application."));
        return;
    }

    QString fileName = openFileWithDirectory(
        this, "Open File", scriptsDirectory,
        "Tonatiuh script file (*.tnhpps)"
    );
    if (fileName.isEmpty()) return;

    fileOpen(fileName);
}

void ScriptWindow::on_actionAbout_triggered()
{
    AboutScriptDialog dialog;
    dialog.exec();
}
