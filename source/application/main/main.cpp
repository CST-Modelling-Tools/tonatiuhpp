#include <QApplication>
#ifdef TONATIUHPP_CONSTRUCTION_TIMING
#include <QEvent>
#include "view/GuiEventTiming.h"
#endif
#include <QCoreApplication>
#include <QStyleFactory>
#include <QCommandLineParser>
#include <QSettings>
#include "CustomSplashScreen.h"

#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QMessageBox>
#include <QStringList>
#include <QTextStream>

#include <Inventor/Qt/SoQt.h>
#include "script/ScriptHost.h"
#include "script/GuiScriptSceneAdapter.h"
#include "MainWindow.h"
#ifdef TONATIUHPP_NATIVE_GUI_TEST
#include "NativeGuiAcceptance.h"
#endif
#include "core/TonatiuhCore.h"
#include "kernel/scene/TPerspectiveCamera.h"
#include "kernel/node/TonatiuhDiagnostics.h"
#include "kernel/photons/PhotonsWidget.h"
#include "kernel/photons/PhotonsAbstract.h"
#include "libraries/Coin3D/MFVec2.h"
#include "libraries/Coin3D/ContainerEditorMFVec2.h"
#include "plugins/photons/PhotonsFile/PhotonsFileWidget.h"
#include <Inventor/Qt/viewers/SoQtExaminerViewer.h>


QTextStream cerr(stderr);

/*!
   \mainpage
   The Tonatiuh project aims to create an open source, cutting-edge, accurate, and easy to use Monte Carlo ray tracer for the optical simulation of solar concentrating systems. It intends to advance the state-of-the-art of the simulation tools available for the design and analysis of solar concentrating systems, and to make those tools freely available to anyone interested in using and improving them. Some of the most relevant design goals of Tonatiuh are:
   <ol>
   <li>To develop a robust theoretical foundation that will facilitate the optical simulation of almost any type of solar concentrating systems.</li>
   <li>To exhibit a clean and flexible software architecture, that will allow the user to adapt, expand, increase, and modify its functionalities with ease.</li>
   <li>To achieve operating system independence at source level, and run on all major platforms with none, or minor, modifications to its source code.</li>
   <li>To provide the users with an advanced and easy-of-use Graphic User Interface (GUI).</li>
   </ol>
 */

#include "script/NodeObject.h"
#include "script/DataObject.h"
//Q_SCRIPT_DECLARE_QMETAOBJECT(NodeObject, QObject*)
//Q_SCRIPT_DECLARE_QMETAOBJECT(DataObject, QObject*)
#include <QQmlEngine>

namespace
{
#ifdef TONATIUHPP_CONSTRUCTION_TIMING
TonatiuhGuiEventTiming::Kind eventKind(QEvent::Type type)
{
    using Kind = TonatiuhGuiEventTiming::Kind;
    switch (type) {
    case QEvent::Paint: return Kind::Paint;
    case QEvent::UpdateRequest:
    case QEvent::UpdateLater: return Kind::Update;
    case QEvent::Expose: return Kind::Expose;
    case QEvent::Timer: return Kind::Timer;
    case QEvent::DeferredDelete: return Kind::DeferredDelete;
    case QEvent::MetaCall: return Kind::MetaCall;
    case QEvent::LayoutRequest: return Kind::Layout;
    case QEvent::Polish:
    case QEvent::PolishRequest: return Kind::Polish;
    case QEvent::Resize:
    case QEvent::Move: return Kind::Geometry;
    case QEvent::Show:
    case QEvent::Hide: return Kind::Visibility;
    case QEvent::ChildAdded:
    case QEvent::ChildRemoved:
    case QEvent::ChildPolished: return Kind::Child;
    default: return Kind::Other;
    }
}

class DiagnosticApplication final : public QApplication
{
public:
    DiagnosticApplication(int& argc, char** argv) : QApplication(argc, argv) {}
    bool notify(QObject* receiver, QEvent* event) override
    {
        if (!TonatiuhGuiEventTiming::active || !receiver || !event)
            return QApplication::notify(receiver, event);
        TonatiuhGuiEventTiming::EventSample sample(eventKind(event->type()),
            static_cast<int>(event->type()), receiver->metaObject()->className());
        return QApplication::notify(receiver, event);
    }
};
#endif

SoCamera* guiCameraForViewer(SoQtExaminerViewer* viewer)
{ return viewer->getCamera(); }
const SbViewportRegion& guiViewportForViewer(SoQtExaminerViewer* viewer)
{ return viewer->getViewportRegion(); }
FieldEditor* guiMFVec2Editor(const QStringList& titles)
{
    auto* editor = new ContainerEditorMFVec2;
    editor->SetTitles(titles);
    return editor;
}
PhotonsWidget* guiPhotonsWidget(const QString& name)
{
    if (name == QStringLiteral("File")) return new PhotonsFileWidget;
    return nullptr;
}
void guiWarningPresenter(const QString& title, const QString& message)
{
    QMessageBox::warning(nullptr, title, message);
}
void initializePresentationBridges()
{
    tonatiuhSetCameraViewerBridge(guiCameraForViewer, guiViewportForViewer);
    tonatiuhSetMFVec2EditorCreator(guiMFVec2Editor);
    tonatiuhSetPhotonsWidgetCreator(guiPhotonsWidget);
    tonatiuhSetWarningPresenter(guiWarningPresenter);
}

QString startupFileFromPositionalArguments(const QStringList& arguments, QString* warningMessage)
{
    QStringList startupFiles;
    for (const QString& argument : arguments) {
        const QString suffix = QFileInfo(argument).suffix();
        if (suffix.compare("tnhpp", Qt::CaseInsensitive) == 0 ||
            suffix.compare("tnhpps", Qt::CaseInsensitive) == 0)
            startupFiles.append(argument);
    }

    if (startupFiles.isEmpty())
        return QString();

    if (startupFiles.size() > 1 && warningMessage) {
        *warningMessage = QString(
            "Multiple Tonatiuh++ files were provided.\n"
            "Opening the first file and ignoring the rest:\n%1"
        ).arg(startupFiles.first());
    }

    return startupFiles.first();
}
}

int main(int argc, char** argv)
{  
    // The GUI never becomes a CLI or initializes a headless physics process.
    // Reject stale scripts before QtWidgets/SoQt initialization to fail fast.
    for (int i = 1; i < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--headless")) {
            QTextStream err(stderr);
            err << "The GUI does not support --headless. Use tonatiuhpp-cli."
                << Qt::endl;
            return 2;
        }
    }

    // application
#ifdef TONATIUHPP_CONSTRUCTION_TIMING
    DiagnosticApplication app(argc, argv);
#else
    QApplication app(argc, argv);
#endif
#ifdef TONATIUHPP_NATIVE_GUI_TEST
    // The automated native-GUI harness must not write to a maintainer's
    // real registry/preferences. All Tonatiuh/Cyprus settings constructors
    // explicitly use defaultFormat(); the two-argument overload ignores it.
    // This setting is inert in production builds.
    const QString acceptanceSettings = qEnvironmentVariable("TONATIUHPP_NATIVE_GUI_SETTINGS_DIR");
    if (!acceptanceSettings.isEmpty()) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, acceptanceSettings);
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, acceptanceSettings);
    }
#endif
    TonatiuhCore::setHeadlessPluginMode(false);
    initializePresentationBridges();
    app.setApplicationName("Tonatiuh");
    app.setApplicationVersion(APP_VERSION);

    //    QApplication::setColorSpec(QApplication::CustomColor);
    //    QApplication::setAttribute(Qt::AA_DisableHighDpiScaling);
    //    qDebug() << QStyleFactory::keys();
    //    app.setStyle(QStyleFactory::create("Fusion"));

    // parser
    QCommandLineParser parser;
    parser.setApplicationDescription("Description");
    parser.addHelpOption(); // -h
    parser.addVersionOption(); // -v

    // options
    QCommandLineOption optionInput( // -i=input.xml
        "i", "File with input parameters", // option name and description
        "file", "" // value type and default
    );
    parser.addOption(optionInput);

    QCommandLineOption optionTest( // -t
        "t", "Test mode"
    );
    parser.addOption(optionTest);

    QCommandLineOption optionWindow( // -w
        "w", "Window mode"
    );
    parser.addOption(optionWindow);
    parser.addPositionalArgument(
        "project",
        "Tonatiuh++ project or script file to open.",
        "[file.tnhpp|file.tnhpps]"
    );

    // processing
    parser.process(app);
//    bool isTest = parser.isSet(optionTest);

    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
    QString theme = settings.value("theme", "").toString();

    QString fileIcon;
    QString filePixmap;
    if (theme == "") {
        fileIcon = ":/images/about/Tonatiuh.ico";
        filePixmap = ":/images/about/SplashScreen.png";
    } else {
        fileIcon = ":/images/about/Tonatiuh.ico";
        filePixmap = ":/images/about/SplashScreen.png";
    }
    app.setWindowIcon(QIcon(fileIcon));

//    QString fileName = parser.positionalArguments()[0];
    QString fileName = parser.value(optionInput);
    QString startupWarning;
    bool fileFromPositionalArgument = false;
    if (fileName.isEmpty()) {
        fileName = startupFileFromPositionalArguments(parser.positionalArguments(), &startupWarning);
        fileFromPositionalArgument = !fileName.isEmpty();
    }

    QFileInfo fileInfo(fileName);
    const bool isScriptFile = fileInfo.suffix().compare("tnhpps", Qt::CaseInsensitive) == 0;
    const bool openScriptWindow = isScriptFile && (fileFromPositionalArgument || parser.isSet(optionWindow));
    if (!isScriptFile || openScriptWindow)
    {
        QPixmap pixmap(filePixmap);
//        pixmap.setDevicePixelRatio(qApp->devicePixelRatio());
        CustomSplashScreen splash(pixmap);
        splash.setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        splash.show();

        splash.setMessage("Launching Coin3D");
        SoQt::init((QWidget*) NULL);

        splash.setMessage("Creating window");

        MainWindow mw(fileName, &splash);
        mw.show();
#ifdef TONATIUHPP_NATIVE_GUI_TEST
        installNativeGuiAcceptance(&mw);
#endif
        splash.setFinishWindow();
        if (!startupWarning.isEmpty())
            QMessageBox::warning(&mw, "Tonatiuh", startupWarning);
        if (isScriptFile)
            mw.openFileScript(fileName);

        int code = app.exec();
        return code;
    }
    else
    {
        SoQt::init((QWidget*) 0);

        MainWindow mw;
        // The legacy CLI wraps a stack-owned window in the script engine.
        // Keep ownership in C++ so engine cleanup cannot delete the stack object.
        QQmlEngine::setObjectOwnership(&mw, QQmlEngine::CppOwnership);
        ScriptHost host;
        QJSEngine* engine = host.engine();
//        qScriptRegisterSequenceMetaType<QVector<QVariant>>(engine);

        QJSValue tonatiuh = engine->newQObject(&mw);
        engine->globalObject().setProperty("tonatiuh", tonatiuh);
        engine->globalObject().setProperty("tn", tonatiuh);

        // Per-host scene/factory interface; no process-global NodeObject pointers.
        installGuiScriptSceneAdapter(&host, &mw);
//        QJSValue nodeObjectClass = engine->scriptValueFromQMetaObject<NodeObject>();
        // NodeObject is registered by installGuiScriptSceneAdapter().

        //https://doc.qt.io/qt-5/qjsengine.html???
//        QJSValue jsMetaObject = engine->newQMetaObject(&NodeObject::staticMetaObject);??
//        engine.globalObject().setProperty("MyObject", jsMetaObject);

//        QJSValue fileObjectClass = engine->scriptValueFromQMetaObject<DataObject>();
        // DataObject registration and per-host context belong to ScriptHost.

        // The shared ScriptHost already provides print and printTimed.

        QFile file(fileName);
        if (!file.open(QIODevice::ReadOnly))
        {
            QString text = QString("Cannot open file %1.\n%2")
                .arg(fileName)
                .arg(file.errorString());
            cerr << text << Qt::endl;
            return 1;
        }
        QTextStream in(&file);
        QString program = in.readAll();
        if (in.status() != QTextStream::Ok)
        {
            QString text = QString("Cannot read file %1.").arg(fileName);
            cerr << text << Qt::endl;
            return 1;
        }
        file.close();

//        QScriptSyntaxCheckResult check = engine->checkSyntax(program);
//        if (check.state() != QScriptSyntaxCheckResult::Valid)
//        {
//            QString text = QString("Syntax error in line %1.\n%2")
//                .arg(check.errorLineNumber())
//                .arg(check.errorMessage());
//            cerr << text << endl;
//            return -1;
//        }

        QJSValue result = host.evaluate(program, QFileInfo(fileName).absoluteFilePath());
        if (result.isError())
        {
            cerr << "Script execution failed: "
                 << ScriptHost::formatError(result, QFileInfo(fileName).absoluteFilePath())
                 << Qt::endl;
            return 1;
        }

        return 0;
    }
}
