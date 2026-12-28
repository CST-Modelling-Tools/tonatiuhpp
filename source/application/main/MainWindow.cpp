#include "MainWindow.h"
#if defined(TONATIUHPP_LIVE_SNAPSHOT) || defined(TONATIUHPP_EMBEDDED_FILAMENT)
#include "LiveSnapshotPublisher.h"
#include <QApplication>
#endif
#ifdef TONATIUHPP_EMBEDDED_FILAMENT
#include "EmbeddedFilamentController.h"
#endif
#include "libraries/ConstructionTiming.h"
#include "script/ScriptPhotonExportConfig.h"
#include "script/ScriptRunRequest.h"
#include "ui_MainWindow.h"

#include <iostream>
#include <memory>
#include <utility>

#include <QAction>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFuture>
#include <QFutureWatcher>
#include <QMessageBox>
#include <QPluginLoader>
#include <QProgressDialog>
#include <QSettings>
#include <QScopedValueRollback>
#include <QScreen>
#include <QGuiApplication>
#include <QStandardPaths>
#include "core/ApplicationDataPaths.h"
#include <QStringList>
#include <QTimer>
#include <QTime>
#include <QUndoStack>
#include <QUndoView>
#include "CustomSplashScreen.h"
#include <QElapsedTimer>
#include <QPushButton>
#include <QDebug>
#include <QShortcut>
#include <QUrl>

#include <Inventor/nodes/SoPerspectiveCamera.h>
#include <Inventor/actions/SoGetBoundingBoxAction.h>
#include <Inventor/actions/SoSearchAction.h>
#include <Inventor/actions/SoWriteAction.h>
#include <Inventor/draggers/SoDragger.h>
#include <Inventor/manips/SoCenterballManip.h>
#include <Inventor/manips/SoHandleBoxManip.h>
#include <Inventor/manips/SoJackManip.h>
#include <Inventor/manips/SoTabBoxManip.h>
#include <Inventor/manips/SoTrackballManip.h>
#include <Inventor/manips/SoTransformBoxManip.h>
#include <Inventor/manips/SoTransformerManip.h>
#include <Inventor/nodes/SoCamera.h>
#include <Inventor/nodes/SoCoordinate3.h>
#include <Inventor/nodes/SoLineSet.h>
#include <Inventor/nodes/SoSelection.h>
#include <Inventor/SoPath.h>
#include <Inventor/nodes/SoSeparator.h>
#include <Inventor/nodes/SoTransform.h>
#include <Inventor/nodekits/SoSceneKit.h>

#include "libraries/math/gcf.h"
#include "libraries/math/3D/Ray.h"
#include "libraries/math/3D/Transform.h"

#include "calculator/SunCalculatorDialog.h"
#include "commands/ActionInsert.h"
#include "commands/CmdRename.h"
#include "commands/CmdCopy.h"
#include "commands/CmdCut.h"
#include "commands/CmdDelete.h"
#include "commands/CmdInsertNode.h"
#include "commands/CmdSetFieldNode.h"
#include "commands/CmdSetFieldText.h"
#include "commands/CmdPaste.h"
#include "core/NativeTraceSignature.h"
#include "core/NativeRayHistorySignature.h"
#include "core/RayTraceExecutor.h"
#include "core/SimulationSession.h"
#include "core/PhotonExportFileService.h"
#include "core/GuiTraceCompletion.h"
#include "core/GuiTraceRunInputs.h"
#include "core/GuiTraceSessionExecution.h"
#include "script/ScriptFluxAnalysisRequest.h"
#include "core/SimulationConfig.h"
#include "core/SceneInstanceBuilder.h"
#include "core/SceneLoader.h"
#include "core/TracePreparation.h"
#include "core/TonatiuhCore.h"

#include "PluginManager.h"
#include "kernel/node/TonatiuhFunctions.h"
#include "kernel/air/AirVacuum.h"
#include "kernel/air/AirKit.h"
#include "kernel/component/ComponentFactory.h"
#include "kernel/material/MaterialRT.h"
#include "kernel/photons/PhotonsBuffer.h"
#include "kernel/photons/PhotonsAbstract.h"
#include "kernel/photons/PhotonsSettings.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/profiles/ProfileRT.h"
#include "kernel/scene/TSceneKit.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/scene/TArrayKit.h"
#include "kernel/shape/ShapeRT.h"
#include "kernel/sun/SunAperture.h"
#include "kernel/sun/SunShape.h"
#include "kernel/sun/SunPosition.h"
#include "kernel/sun/SunKit.h"
#include "kernel/sun/SunKit.h"
#include "kernel/trackers/TrackerKit.h"
#include "kernel/trackers/TrackerArmature.h"
#include "view/trf.h"
#include "main/Document.h"
#include "run/FluxAnalysis.h"
#include "run/FluxAnalysisDialog.h"
#include "run/SurfacePowerDialog.h"
#include "run/GuiTraceSeed.h"
#include "run/RayTracingDialog.h"
#include "script/ScriptWindow.h"
#include "tree/SceneTreeModel.h"
#include "view/GraphicRoot.h"
#include "view/GraphicView.h"
#include "widgets/AboutDialog.h"
#include "widgets/AirDialog.h"
#include "widgets/NetworkConnectionsDialog.h"
#include "widgets/SunDialog.h"
#include "UndoView.h"
#include "kernel/scene/GridNode.h"
#include "updater/IfwUpdateService.h"
#include "updater/UpdateDialog.h"

namespace {
// Use logical coordinates and each screen's working area, not the bounding
// rectangle of the virtual desktop (which may contain gaps).
QRect visibleStartupGeometry(QRect saved)
{
    QScreen* target = QGuiApplication::primaryScreen();
    qint64 bestOverlap = 0;
    for (QScreen* screen : QGuiApplication::screens()) {
        const QRect area = screen->availableGeometry();
        if (!area.isValid())
            continue;
        const QRect overlap = saved.intersected(area);
        const qint64 pixels = overlap.isValid()
            ? qint64(overlap.width()) * overlap.height() : 0;
        if (!target || !target->availableGeometry().isValid() || pixels > bestOverlap) {
            target = screen;
            bestOverlap = pixels;
        }
    }
    if (!target || !target->availableGeometry().isValid())
        return saved; // No usable display reported by the platform.

    const QRect area = target->availableGeometry();
    // Reserve room for native window decorations before the hidden window
    // has a reliable frame geometry.
    QRect usable = area.adjusted(8, 40, -8, -8);
    if (!usable.isValid())
        usable = area;
    if (usable.contains(saved) && saved.isValid())
        return saved;

    const QSize size = (saved.isValid() ? saved.size() : QSize(800, 600))
        .boundedTo(usable.size());
    QRect result(saved.topLeft(), size);
    if (bestOverlap == 0 || !saved.isValid()) {
        result.moveCenter(usable.center());
    } else {
        result.moveLeft(qBound(usable.left(), result.left(),
                               usable.right() - result.width() + 1));
        result.moveTop(qBound(usable.top(), result.top(),
                              usable.bottom() - result.height() + 1));
    }
    return result;
}

std::uint64_t resolvedGuiMasterSeed()
{
    return static_cast<std::uint64_t>(QTime::currentTime().msec());
}

struct NativeTraceHitObserver
{
    NativeTraceSignature* signature;

    void operator()(const RayTracerHit& hit) const
    {
        signature->add(hit);
    }
};

struct NativeTraceHistoryObserver
{
    NativeRayHistorySignature* signature;

    void operator()(const RayTracerHistory& ray) const
    {
        signature->add(ray);
    }
};

struct GuiTraceProgressAdapter
{
    QFutureWatcher<void>* watcher;
    QProgressDialog* dialog;

    void operator()(const QFuture<void>& future) const
    {
        watcher->setFuture(future);
        dialog->exec();
    }
};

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
                              const QString& filter,
                              const QString& defaultSuffix = QString())
{
    QFileDialog dialog(parent, title);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilter(filter);
    if (!defaultSuffix.isEmpty())
        dialog.setDefaultSuffix(defaultSuffix);
    dialog.setDirectory(existingDirectoryOrFallback(initialDirectory));
#ifdef Q_OS_MACOS
    dialog.setOption(QFileDialog::DontUseNativeDialog, true);
#endif
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return QString();
    return dialog.selectedFiles().first();
}

QString projectSaveFileNameWithDefaultSuffix(const QString& fileName)
{
    QFileInfo info(fileName);
    if (!fileName.isEmpty() && info.suffix().isEmpty())
        return fileName + ".tnhpp";
    return fileName;
}

bool isSupportedProjectSaveFileName(const QString& fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    return suffix == "tnhpp" || suffix == "tnh" || suffix == "tnhd";
}

bool samePhotonSettings(const PhotonsSettings* current, const PhotonsSettings& next)
{
    if (!current)
        return false;

    return current->name == next.name &&
        current->saveCoordinates == next.saveCoordinates &&
        current->saveCoordinatesGlobal == next.saveCoordinatesGlobal &&
        current->saveSurfaceID == next.saveSurfaceID &&
        current->saveSurfaceSide == next.saveSurfaceSide &&
        current->savePhotonsID == next.savePhotonsID &&
        current->surfaces == next.surfaces &&
        current->parameters == next.parameters;
}
}

void startManipulator(void* data, SoDragger* dragger)
{
    MainWindow* w = static_cast<MainWindow*>(data);
    w->StartManipulation(dragger);
}

void finishManipulator(void* data, SoDragger* /*dragger*/)
{
    MainWindow* w = static_cast<MainWindow*>(data);
    w->FinishManipulation();
}

MainWindow::MainWindow(QString fileName, CustomSplashScreen* splash, QWidget* parent, Qt::WindowFlags flags):
    QMainWindow(parent, flags),
    ui(new Ui::MainWindow),
    m_pluginManager(0),
    m_updateService(0),
    m_document(0),
    m_graphicsRoot(0),
    m_modelScene(0),
    m_modelSelection(0),
    m_lastExportFileName(""),
    m_lastExportSurfaceUrl(""),
    m_lastExportInGlobal(true),
    m_clipboardNodes(0),

    m_raysNumber(10'000),
    m_raysScreen(1'000),
    m_raysGridWidth(SimulationConfig::kDefaultSunGridDivisions),
    m_raysGridHeight(SimulationConfig::kDefaultSunGridDivisions),

    m_raysTracedTotal(0),

    m_photonsBuffer(0),
    m_photonBufferSize(1'000'000),
    m_photonBufferAppend(false),
    m_photonsSettings(0),

    m_graphicView(0),
    m_focusView(0)
{
    ui->setupUi(this);

    if (splash) splash->setMessage("Loading plugins");
    m_pluginManager = new PluginManager;
    // Installed application roots retain priority. Uninstalled multi-config
    // CMake builds discover the same plugin root as headless execution.
    const QStringList pluginRoots =
        TonatiuhCore::pluginSearchPaths(qApp->applicationDirPath());
    m_pluginManager->load(pluginRoots);

    const QString resourcesDirectory = appBundleDataPath("resources");
    if (!resourcesDirectory.isEmpty())
        QDir::setSearchPaths("resources", {resourcesDirectory});

    if (splash) splash->setMessage("Creating views");
    SetupDocument();
    SetupViews();
    SetupTriggers();
    readSettings();

    if (splash) splash->setMessage("Opening file");
    QFileInfo fileInfo(fileName);
    if (!fileName.isEmpty() && fileInfo.suffix().compare("tnhpps", Qt::CaseInsensitive) != 0) {
        openFileProject(fileName);
    } else {
        TonatiuhCore::setProjectSearchPaths("");
        SetCurrentFile("");
        m_graphicView[0]->onViewHome();
    }
    ui->parametersTabs->setNode(0);

//    Select("//Node");
//    m_graphicsRoot->deselectAll();

//    qDebug() << "counter " << m_document->getSceneKit()->getRefCount();
//    qDebug() << "layout " << m_modelScene->getInstance(m_modelScene->indexFromUrl("//Layout"))->getNode()->getRefCount();

//    ui->toolbarFile->hide();
    ui->toolbarEdit->hide();

    ui->centralWidget->setFocus();

    setAcceptDrops(true);

    m_updateService = new IfwUpdateService(this);
    connect(m_updateService, &IfwUpdateService::statusChanged,
            this, &MainWindow::onUpdateStatusChanged);
    updateUpdatesAction();
    QTimer::singleShot(1500, m_updateService, &IfwUpdateService::checkForUpdates);
#ifdef TONATIUHPP_LIVE_SNAPSHOT
    const auto livePath=qEnvironmentVariable("TONATIUHPP_LIVE_SNAPSHOT");
    if (!livePath.isEmpty())
        (new native_extraction::LiveSnapshotPublisher(
            this,std::bind(&MainWindow::getSceneKit,this),livePath,true,
            std::bind(&MainWindow::liveSnapshotMayPublish,this)))->setObjectName(
                QStringLiteral("tonatiuhppExperimentalLiveSnapshot"));
#endif
#ifdef TONATIUHPP_EMBEDDED_FILAMENT
    new embedded_filament::Controller(this,m_graphicView[0],m_modelScene,m_modelSelection,m_graphicsRoot,
        std::bind(&MainWindow::liveSnapshotMayPublish,this),
        std::bind(&MainWindow::applyScenePick,this,std::placeholders::_1,std::placeholders::_2));
#endif
}

MainWindow::~MainWindow()
{
#ifdef TONATIUHPP_EMBEDDED_FILAMENT
    delete findChild<QObject*>(QString::fromLatin1(embedded_filament::Controller::controllerName),Qt::FindDirectChildrenOnly);
#endif
#ifdef TONATIUHPP_LIVE_SNAPSHOT
    // Detach sensors before destroying the scene. The object is GUI-owned.
    delete findChild<QObject*>(QStringLiteral("tonatiuhppExperimentalLiveSnapshot"),Qt::FindDirectChildrenOnly);
#endif
    delete m_surfacePowerDialog;
    m_surfacePowerDialog = nullptr;
    // Finish borrowed-buffer lifetime before releasing its exporter; both
    // must die before the plugin factory or model scene is destroyed.
    delete ui;
    delete m_photonsBuffer;
    m_photonsBuffer = nullptr;
    m_guiPhotonExporter.reset();
    delete m_photonsSettings;
    m_photonsSettings = nullptr;
    delete m_modelScene;
    delete m_document;
    // Release scene/plugin consumers before unloading plugin factories.
    delete m_pluginManager;
}

#if defined(TONATIUHPP_LIVE_SNAPSHOT) || defined(TONATIUHPP_EMBEDDED_FILAMENT)
bool MainWindow::liveSnapshotMayPublish() const
{
    // Do not inspect Coin display geometry during modal operations or
    // while the modeless scientific analysis owns the active scene.
    return isEnabled() && !QApplication::activeModalWidget() &&
        property("tonatiuhppExperimentalSceneReadPauses").toUInt()==0 &&
        (!m_surfacePowerDialog || !m_surfacePowerDialog->isBusy());
}
#endif

TSceneKit* MainWindow::getSceneKit()
{
    return m_document->getSceneKit();
}

bool MainWindow::loadSceneForScript(const QString& fileName, QString* errorMessage)
{
    // Check input without GUI prompts before invoking the normal document,
    // scene-tree, view and tracker replacement lifecycle.
    {
        LoadedScene parsed;
        if (!SceneLoader::readFile(fileName, &parsed, errorMessage))
            return false;
    }
    if (!openFileProject(fileName)) {
        if (errorMessage)
            *errorMessage = QString("GUI scene could not be loaded: %1").arg(fileName);
        return false;
    }
    if (errorMessage)
        errorMessage->clear();
    return true;
}

void MainWindow::openFileScript(QString fileName)
{
    // refactor
    QStringList searchPaths = QDir::searchPaths("project");

    QFileInfo info(fileName);
    if (info.exists()) {
        searchPaths << info.absolutePath();
//        searchPaths << QDir::currentPath();
//        searchPaths << QCoreApplication::applicationDirPath();
    }
    QDir::setSearchPaths("project", searchPaths);

    ScriptWindow* window = new ScriptWindow(this, 0);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    window->fileOpen(fileName);
}

void MainWindow::SetupDocument()
{
    m_document = new Document;
    connect(
        m_document, SIGNAL(Warning(QString)),
        this, SLOT(showWarning(QString))
    );

    // graphic root
    m_graphicsRoot = new GraphicRoot;
    m_graphicsRoot->setDocument(m_document);

    connect(
        m_graphicsRoot, SIGNAL(selectionChanged(SoSelection*)),
        this, SLOT(SelectionFinish(SoSelection*))
    );

    // models
    m_modelScene = new SceneTreeModel;
    m_modelScene->setDocument(m_document);

    m_modelSelection = new QItemSelectionModel(m_modelScene);
}

void MainWindow::SetupViews()
{
    // undo
    m_undoStack = new QUndoStack(this);
    m_undoStack->setUndoLimit(10);

    connect(m_undoStack, SIGNAL(canRedoChanged(bool)),
            ui->actionEditRedo, SLOT(setEnabled(bool)) );
    connect(m_undoStack, SIGNAL(canUndoChanged(bool)),
            ui->actionEditUndo, SLOT(setEnabled(bool)) );
    connect(m_undoStack, SIGNAL(indexChanged(int)),
            this, SLOT(onUndoStack()));

    m_undoView = new UndoView(m_undoStack, this);

    // graphic
    SetupGraphicView();

    // tree
    SetupTreeView();
}

void MainWindow::SetupGraphicView()
{
    m_graphicView << ui->widgetView3D;
    m_graphicView[0]->setSceneGraph(m_graphicsRoot);
//    m_graphicView[0]->m_window = this;

//    QList<int> sizes = {500, 200};
//    int q = 50*fontMetrics().xHeight();
//    QList<int> sizes = {width() - q, q};
//    ui->splitterH->setSizes(sizes);

//    ui->splitterH->setStretchFactor(0, 1);

    connect(m_graphicView[0], &GraphicView::scenePicked,
            this, &MainWindow::onScenePicked);

    m_focusView = 0;

//    delete splitter->widget(0);
//    splitter->insertWidget(0, m_graphicView[0]);

//    int q = 100*fontMetrics().xHeight();
//    QList<int> sizes = {ui->splitterH->width() - q, q};
//    ui->splitterH->setSizes(sizes);

/*
    QSplitter* splitter = ui->splitterH;

    QSplitter* splitterV = new QSplitter();
    splitterV->setObjectName("graphicSplitterV");
    splitterV->setOrientation(Qt::Vertical);

//    delete splitter->replaceWidget(0, splitterV);
    delete splitter->widget(0);
    splitter->insertWidget(0, splitterV);

    QList<int> sizes;
    sizes << 700 << 200;
    splitter->setSizes(sizes);

    QSplitter* splitterH1 = new QSplitter(splitterV);
    splitterH1->setObjectName("graphicSplitterH1");
    splitterH1->setOrientation(Qt::Horizontal);

    QSplitter* splitterH2 = new QSplitter(splitterV);
    splitterH2->setObjectName("graphicSplitterH2");
    splitterH2->setOrientation(Qt::Horizontal);

    m_graphicView << new GraphicView(splitterH1);
    m_graphicView << new GraphicView(splitterH1);
    m_graphicView << new GraphicView(splitterH2);
    m_graphicView << new GraphicView(splitterH2);

    for (int n = 0; n < 4; n++){
        m_graphicView[n]->setSceneGraph(m_graphicsRoot);
        m_graphicView[n]->setModel(m_modelScene);
        m_graphicView[n]->setSelectionModel(m_modelSelection);
        if (n > 0) m_graphicView[n]->showDecoration(false);
    }

    m_focusView = 1;
    on_actionViewY_triggered();

    m_focusView = 2;
    on_actionViewX_triggered();

    m_focusView = 3;
    on_actionLookWest_triggered();

    // 0 splitterH1 1              tree
    //   splitterV      splitter
    // 2 spliter H2 3              parameters
    on_actionQuadView_toggled();*/

}

void MainWindow::SetupTreeView()
{
    // tree
    ui->sceneView->setModel(m_modelScene);
    ui->sceneView->setSelectionModel(m_modelSelection);
//    ui->sceneView->setRootIndex(m_modelScene->indexFromUrl("//Layout")); // also in ChangeModelScene
//    ui->sceneView->setRootIsDecorated(false);

    connect(
        ui->sceneView, SIGNAL(nodeRenamed(const QModelIndex&,const QString&)),
        this, SLOT(ChangeNodeName(const QModelIndex&,const QString&))
    );
    connect(
        ui->sceneView, SIGNAL(dragAndDrop(const QModelIndex&,const QModelIndex&, bool)),
        this, SLOT(onNodeDragAndDrop(const QModelIndex&,const QModelIndex&, bool))
    );
    connect(
        ui->sceneView, SIGNAL(showMenu(const QModelIndex&)),
        this, SLOT(ShowMenu(const QModelIndex&))
    );

    // tree world
    ui->treeWorldWidget->setCurrentItem(ui->treeWorldWidget->invisibleRootItem()->child(1)); // select sun
    connect(
        ui->treeWorldWidget, SIGNAL(itemClicked(QTreeWidgetItem*, int)),
        this, SLOT(treeWorldClicked(QTreeWidgetItem*, int))
    );
    connect(
        ui->treeWorldWidget, SIGNAL(itemDoubleClicked(QTreeWidgetItem*, int)),
        this, SLOT(treeWorldDoubleClicked(QTreeWidgetItem*, int))
    );
    connect(
        ui->tabWidget, SIGNAL(currentChanged(int)),
        this, SLOT(tabChanged(int))
    );

    // parameters
    ui->parametersTabs->removeTab(1);
    ui->parametersTabs->getView()->getModel()->setMain(this);

    connect(
        ui->parametersTabs->getView()->getModel(), SIGNAL(fieldTextModified(SoNode*, QString, QString)),
        this, SLOT(onInteractiveFieldTextModified(SoNode*, QString, QString))
    );
    connect(
        ui->parametersTabs->getView()->getModel(), SIGNAL(fieldNodeModified(SoNode*, QString, SoNode*)),
        this, SLOT(onInteractiveFieldNodeModified(SoNode*, QString, SoNode*))
    );

    connect(m_modelSelection, &QItemSelectionModel::selectionChanged,
            this, &MainWindow::refreshSceneSelection);
    connect(m_modelScene, &QAbstractItemModel::modelReset,
            this, &MainWindow::refreshSceneSelection);
    refreshSceneSelection();
}

/*!
 * Defines slots function for main window signals.
 */
void MainWindow::SetupTriggers()
{
    QMenu* menu = ui->menuComponent;
    for (ComponentFactory* f : m_pluginManager->getComponentFactories())
    {
        ActionInsert* a = new ActionInsert(f, this);
        menu->addAction(a);
        connect(
            a, SIGNAL(InsertComponent(ComponentFactory*)),
            this, SLOT(CreateComponent(ComponentFactory*))
        );
    }

    connect(this, SIGNAL(Abort(QString)), this, SLOT(onAbort(QString)));

    // file
    connect(ui->actionFileNew, SIGNAL(triggered()), this, SLOT(fileNew()) );
    connect(ui->actionFileOpen, SIGNAL(triggered()), this, SLOT(fileOpen()) );
    connect(ui->actionFileReopen, SIGNAL(triggered()), this, SLOT(fileReopen()) );
    connect(ui->actionFileSave, SIGNAL(triggered()), this, SLOT(fileSave()) );
    connect(ui->actionFileSaveAs, SIGNAL(triggered()), this, SLOT(fileSaveAs()) );
    connect(ui->actionFileExit, SIGNAL(triggered()), this, SLOT(close()) );

//    ui->menuFileRecent->menuAction()->setShortcut(QKeySequence("Ctrl+Shift+O"));
//    connect(ui->menuFileRecent->menuAction(), SIGNAL(triggered()), this, SLOT(showOpenRecent()));
    QShortcut* fileshortcut = new QShortcut(QKeySequence("Ctrl+Shift+O"), this);
    connect(fileshortcut, SIGNAL(activated()), this, SLOT(showOpenRecent()));

    // edit
    connect(ui->actionEditUndo, SIGNAL(triggered()), m_undoStack, SLOT(undo()) );
    connect(ui->actionEditRedo, SIGNAL(triggered()), m_undoStack, SLOT(redo()) );
    connect(ui->actionEditUndoView, SIGNAL(triggered()), m_undoView, SLOT(show()) );
    connect(ui->actionEditCut, SIGNAL(triggered()), this, SLOT(Cut()) );
    connect(ui->actionEditCopy, SIGNAL(triggered()), this, SLOT(Copy()) );
    connect(ui->actionEditPaste, SIGNAL(triggered()), this, SLOT(PasteCopy()) );
    connect(ui->actionEditPasteLink, SIGNAL(triggered()), this, SLOT(PasteLink()) );
    connect(ui->actionEditDelete, SIGNAL(triggered()), this, SLOT(Delete()) );

    // run
    connect(ui->actionRun, SIGNAL(triggered()), this, SLOT(RunCompleteRayTracer()) );
    connect(ui->actionRunFlux, SIGNAL(triggered()), this, SLOT(RunFluxAnalysisDialog()) );
    connect(ui->actionRunSurfacePower, &QAction::triggered, this, &MainWindow::RunSurfacePowerDialog);

    // layout
    connect(ui->buttonInsertNode, SIGNAL(pressed()), this, SLOT(InsertNode()) );
    connect(ui->buttonInsertShape, SIGNAL(pressed()), this, SLOT(InsertShape()) );
    connect(ui->buttonInsertTracker, SIGNAL(pressed()), this, SLOT(InsertTracker()) );
    connect(ui->buttonInsertArray, SIGNAL(pressed()), this, SLOT(InsertArray()) );
    connect(ui->buttonNodeExport, SIGNAL(pressed()), this, SLOT(nodeExport()) );
    connect(ui->buttonNodeImport, SIGNAL(pressed()), this, SLOT(nodeImport()) );
}

/*!
 * Finish the manipulation of the current selected node.
 */
void MainWindow::FinishManipulation()
{
    if (!singleSelectedIndex().isValid()) return;
    QModelIndex currentIndex = singleSelectedIndex();
    SoBaseKit* coinNode = static_cast<SoBaseKit*>(m_modelScene->getInstance(currentIndex)->getNode() );

    SoTransform* nodeTransform = static_cast<SoTransform*>(coinNode->getPart("transform", true) );

    QUndoCommand* command = new QUndoCommand();

    QString translationValue = QString("%1 %2 %3").arg(
        QString::number(nodeTransform->translation.getValue()[0]),
        QString::number(nodeTransform->translation.getValue()[1]),
        QString::number(nodeTransform->translation.getValue()[2])
    );
    new CmdSetFieldText(nodeTransform, "translation", translationValue, command);
    m_undoStack->push(command);

    UpdateLightSize();
    setDocumentModified(true);
}

void MainWindow::onAbort(QString error)
{
    showInStatusBar(error);
}

void MainWindow::showWarning(QString message)
{
    QMessageBox::warning(this, "Tonatiuh", message);
}

void MainWindow::showInStatusBar(QString message, int time)
{
    statusBar()->showMessage(message, time);
}

void MainWindow::onUndoStack()
{
    // Qt indexes can outlive their InstanceNode after a scene edit.
    const QModelIndex current = m_modelSelection->currentIndex();
    if (current.isValid() && !m_modelScene->getInstance(current))
        m_modelSelection->clear();
    refreshSceneSelection();
    //    UpdateLightSize();
}

/*!
 * Starts manipulating current selected node with \a dragger.
 */
void MainWindow::StartManipulation(SoDragger* dragger)
{
    if (multipleSceneSelection()) return;
    SoSearchAction coinSearch;
    coinSearch.setNode(dragger);
    coinSearch.setInterest(SoSearchAction::FIRST);

    coinSearch.apply(m_graphicsRoot->getRoot() );

    SoPath* coinScenePath = coinSearch.getPath();
    if (!coinScenePath) gcf::SevereError("PathFromIndex Null coinScenePath.");

    SoNodeKitPath* nodePath = static_cast<SoNodeKitPath*> (coinScenePath);
    if (!nodePath) gcf::SevereError("PathFromIndex Null nodePath.");


    nodePath->truncate(nodePath->getLength() - 1);
    SoBaseKit* coinNode = static_cast<SoBaseKit*> (nodePath->getTail() );

    QModelIndex nodeIndex = m_modelScene->indexFromPath(*nodePath);
    m_modelSelection->setCurrentIndex(nodeIndex, QItemSelectionModel::ClearAndSelect);

    SoNode* manipulator = coinNode->getPart("transform", true);
    QStringList m_manipulators_Buffer;

    SoFieldList fieldList;
    int totalFields = manipulator->getFields(fieldList);

    SoField* pField = 0;
    SbString fieldValue = "null";

    for (int index = 0; index < totalFields; ++index)
    {
        pField = fieldList.get(index);
        if (pField)
        {
            pField->get(fieldValue);
            m_manipulators_Buffer << fieldValue.getString();
        }
    }
}

void MainWindow::onSunDialog()
{
    SunDialog dialog(m_modelScene, this);
    if (!dialog.exec()) return;
    setFieldNode(m_document->getSceneKit()->getPart("world", false), "sun", dialog.getSun());
}

void MainWindow::onAirDialog()
{
    AirDialog dialog(m_document->getSceneKit(), this);
    if (!dialog.exec()) return;
    setFieldNode(m_document->getSceneKit()->getPart("world", false), "air", dialog.getAir());
}

/*!
 * Moves the scene node with index \a node to the parent with index \a newParent.
 */
void MainWindow::onNodeDragAndDrop(const QModelIndex& indexParent, const QModelIndex& index, bool isMove)
{
    if (!index.isValid() || index != singleSelectedIndex() ||
        !indexParent.isValid() || !m_modelScene->getInstance(indexParent)) return;
    InstanceNode* instance = m_modelScene->getInstance(index);
    SoNode* node = instance->getNode();

    QUndoCommand* cmd = new QUndoCommand;
    if (isMove)
        cmd->setText("Drag and Drop: move node");
    else
        cmd->setText("Drag and Drop: copy node");

    new CmdCut(index, m_clipboardNodes, m_modelScene, cmd);
    new CmdPaste(!isMove, indexParent, node, m_modelScene, cmd);

    m_undoStack->push(cmd);

    UpdateLightSize();
    setDocumentModified(true);
}

void MainWindow::fileOpen()
{
    if (!OkToContinue()) return;

    // HKEY_CURRENT_USER\Software\Tonatiuh\Cyprus
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
    QString dirName = settings.value("dirProjects", "").toString();

    QString fileName = openFileWithDirectory(
        this, "Open File", dirName,
        "All files (*);;"
        "Tonatiuh++ projects (*.tnhpp);;"
        "Tonatiuh++ scripts (*.tnhpps)"
    );
    //"Tonatiuh++ files (*.tnhpp *.tnhpps);;"
    if (fileName.isEmpty()) return;

    QFileInfo info(fileName);
    settings.setValue("dirProjects", info.path());

    fileOpen(fileName);
}

void MainWindow::on_actionHelpExamples_triggered()
{
//    if (!OkToContinue()) return;

//    QDir dir = QCoreApplication::applicationDirPath();
//    QString fileName = QFileDialog::getOpenFileName(
//        this, "Open File", dir.filePath("../examples"),
//        "Tonatiuh files (*.tnhpp);; All files (*)"
//    );
//    if (fileName.isEmpty()) return;

//    openFileProject(fileName);

    if (!OkToContinue()) return;

    const QString examplesDirectory = appBundleDataPath("examples");
    if (examplesDirectory.isEmpty()) {
        QMessageBox::warning(this, tr("Examples not found"),
            tr("The Tonatiuh++ examples folder could not be located. "
               "Check that examples/ exists in the source checkout or installed application."));
        return;
    }

    QString fileName = openFileWithDirectory(
        this, "Open File", examplesDirectory,
        "All files (*);;"
        "Tonatiuh++ projects (*.tnhpp);;"
        "Tonatiuh++ scripts (*.tnhpps)"
    );
//    "Tonatiuh++ files (*.tnhpp *.tnhpps);;"
    if (fileName.isEmpty()) return;

    setFocus();
    fileOpen(fileName);
}

void MainWindow::on_actionHelpScripts_triggered()
{
    const QString scriptsDirectory = appBundleDataPath("examples/scripts");
    if (scriptsDirectory.isEmpty()) {
        QMessageBox::warning(this, tr("Example scripts not found"),
            tr("The Tonatiuh++ example scripts folder could not be located. "
               "Check that examples/scripts/ exists in the source checkout or installed application."));
        return;
    }

    QString fileName = openFileWithDirectory(
        this, "Open File", scriptsDirectory,
        "Tonatiuh script files (*.tnhpps);; All files (*)"
    );
    if (fileName.isEmpty()) return;

//    QFileDialog dialog(this);
//    dialog.setAcceptMode(QFileDialog::AcceptOpen);
//    dialog.setWindowTitle("Open File");
//    dialog.setDirectory(dir.filePath("../examples/scripts"));
//    dialog.setNameFilter("Tonatiuh script files (*.tnhs)");
//    dialog.setOption(QFileDialog::DontUseNativeDialog);
//    dialog.exec();

//    if (dialog.selectedFiles().isEmpty()) return;
//    QString fileName = dialog.selectedFiles().first();

    openFileScript(fileName);
}

void MainWindow::fileOpenRecent()
{
    if (!OkToContinue()) return;

    QAction* action = qobject_cast<QAction*>(sender());
    if (!action) return;
    QString fileName = action->data().toString();

    openFileProject(fileName);
}

void MainWindow::showOpenRecent()
{
//    ui->menuFile->show();
//    ui->menuFileRecent->popup(QPoint(0, 0));
//    ui->menuFileRecent->show();

//    ui->menubar->setActiveAction(ui->menuFile->menuAction());
//    ui->menuFile->setActiveAction(ui->menuFileRecent->menuAction());
//    QPoint p = ui->menuFileRecent->pos();
//    ui->menuFileRecent->hide();
//    ui->menuFile->setActiveAction(ui->actionFileNew);
//    ui->menuFile->setActiveAction(ui->actionFileOpen);

    ui->menuFileRecent->popup(mapToGlobal(ui->menubar->geometry().bottomLeft()));
//    ui->menubar->setActiveAction(ui->menuFileRecent->menuAction());

//    ui->menubar->setActiveAction(ui->menuFileRecent->menuAction());
}


void MainWindow::fileReopen()
{
    if (!OkToContinue()) return;
    openFileProject(m_fileName);
}

/*!
 * Runs complete ray tracer. First defines export settings if they are not defined and then runs ray tracer.
 */
void MainWindow::RunCompleteRayTracer()
{
    InstanceNode* instanceRoot = 0;
    InstanceNode instanceSun(0);
    AirTransmission* air = 0;

//    QElapsedTimer timer;
//    timer.start();

    if (!ReadyForRaytracing(instanceRoot, &instanceSun, air) ) // ? 2 times
        return;

//    std::cout << "Elapsed time (ReadyForRaytracing): " << timer.elapsed() << std::endl;


    QVector<PhotonsFactory*> exportFactories = m_pluginManager->getExportFactories();
    RayTracingDialog dialog;
    dialog.setParameters(m_raysNumber, m_raysScreen,
                         m_raysGridWidth, m_raysGridHeight,
                         m_photonBufferSize, m_photonBufferAppend);
    dialog.setFixedSeed(m_fixedGuiMasterSeed);
    dialog.setPhotonSettings(m_modelScene, exportFactories, m_photonsSettings);
    if (!dialog.exec()) return;

    ulong photonBufferSize = dialog.photonBufferSize();
    bool photonBufferAppend = dialog.photonBufferAppend();
    PhotonsSettings photonSettings = dialog.getPhotonSettings();
    bool photonSettingsChanged = !samePhotonSettings(m_photonsSettings, photonSettings);
    bool photonBufferChanged = m_photonBufferSize != photonBufferSize || m_photonBufferAppend != photonBufferAppend;
    if ((photonSettingsChanged || photonBufferChanged) && !ResetPhotonExporter())
        return;

    SetRaysNumber(dialog.raysNumber());
    SetRaysScreen(dialog.raysScreen());
    SetRaysGrid(dialog.raysGridWidth(), dialog.raysGridHeight());
    m_fixedGuiMasterSeed = dialog.fixedSeed();
    m_photonBufferSize = photonBufferSize;
    m_photonBufferAppend = photonBufferAppend;

    if (m_photonsSettings) delete m_photonsSettings;
    m_photonsSettings = new PhotonsSettings;
    *m_photonsSettings = photonSettings;

    Run();
}

SurfacePowerSceneContext MainWindow::surfacePowerSceneContext() const
{
    SurfacePowerSceneContext context;
    if (!m_document || !m_modelScene)
        return context;
    context.scene = m_document->getSceneKit();
    InstanceNode* sceneRoot = m_modelScene->getInstance(QModelIndex());
    context.layoutRoot = sceneRoot && sceneRoot->childCount() > 0 ? sceneRoot->childAt(0) : nullptr;
    context.sceneFile = m_fileName;
    context.modified = m_document->isModified();
    return context;
}

QList<InstanceNode*> MainWindow::surfacePowerSelection() const
{
    QList<InstanceNode*> roots;
    if (!m_modelSelection || !m_modelScene)
        return roots;
    // The symbolic scene view and 3D picking already share this model.
    // Do not infer a selection from the current index after deselection.
    for (const QModelIndex& index : m_modelSelection->selectedRows(0)) {
        if (InstanceNode* node = m_modelScene->getInstance(index))
            roots.append(node);
    }
    return roots;
}

void MainWindow::RunSurfacePowerDialog()
{
    const auto context = surfacePowerSceneContext();
    if (!context.scene || !context.layoutRoot) {
        showWarning(tr("No scene is available for Integrated Surface Power Analysis."));
        return;
    }
    if (!m_surfacePowerDialog)
        m_surfacePowerDialog = new SurfacePowerDialog(this);
    m_surfacePowerDialog->refreshSceneInformation();
    m_surfacePowerDialog->show();
    m_surfacePowerDialog->raise();
    m_surfacePowerDialog->activateWindow();
}

/*!
 * Runs the ray tracer for the analysis of the surface. A dialog will be opened to set the surface and flux calculation parameters.
 */
void MainWindow::RunFluxAnalysisDialog()
{
    TSceneKit* sceneKit = m_document->getSceneKit();
    if (!sceneKit) return;

    // Honor the existing opt-in GUI fixed seed for Flux Analysis as well as
    // ordinary tracing. The automatic seed policy remains the default.
    const std::uint64_t fluxSeed = GuiTraceSeed::resolve(
        m_fixedGuiMasterSeed, resolvedGuiMasterSeed);
    FluxAnalysisDialog dialog(sceneKit, m_modelScene, m_raysGridWidth, m_raysGridHeight, fluxSeed, this);
    dialog.exec();
}

/*!
 * Returns \a true if the tonatiuh model is correctly saved in the current file. Otherwise, returns \a false.
 *
 * If a current file is not defined, it calls to SaveAs funtios.
 *
 * \sa SaveAs, SaveFile.
 */
bool MainWindow::fileSave()
{
    if (m_fileName.isEmpty())
        return fileSaveAs();
    else
        return fileSave(m_fileName);
}

/*!
 * Returns \a true if the tonatiuh model is correctly saved. Otherwise, returns \a false. A file dialog is created to select a file.
 *
 * \sa Save, SaveFile.
 */
bool MainWindow::fileSaveAs()
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
    QString dirName = settings.value("dirProjects", "").toString();

    QString fileName = saveFileWithDirectory(
        this, "Save", dirName,
        "Tonatiuh files (*.tnhpp);;Tonatiuh debug (*.tnhd)",
        "tnhpp"
    );
    if (fileName.isEmpty()) return false;
    fileName = projectSaveFileNameWithDefaultSuffix(fileName);
    if (!isSupportedProjectSaveFileName(fileName)) {
        showWarning(tr("Unsupported save file extension:\n%1").arg(fileName));
        showInStatusBar("Saving canceled");
        return false;
    }

    QFileInfo info(fileName);
    settings.setValue("dirProjects", info.path());

    return fileSave(fileName);
}

void MainWindow::nodeExport(QString fileName)
{
    const QModelIndex index = singleSelectedIndex();
    if (!index.isValid()) return;
    SoNode* node = m_modelScene->getInstance(index)->getNode();
    if (!node->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId()))
    {
        showWarning("Exported node shoud be TSeparatorKit");
        return;
    }
    TSeparatorKit* kit = dynamic_cast< TSeparatorKit*>(node);
    if (!kit) return;

    // file
    if (fileName.isEmpty()) {
        QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
        QString dirName = settings.value("dirProjects", "").toString();

        fileName = saveFileWithDirectory(
            this, "Export Node", dirName,
            "Tonatiuh component (*.tcmp)"
        );
        if (fileName.isEmpty()) return;

        QFileInfo info(fileName);
        settings.setValue("dirProjects", info.path());
    }

    // do
    SoWriteAction action;
    if (!action.getOutput()->openFile(fileName.toLatin1().constData()))
    {
        showWarning(tr("Cannot open file %1.").arg(fileName));
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    action.getOutput()->setBinary(false);
    action.apply(kit);
    action.getOutput()->closeFile();
    QApplication::restoreOverrideCursor();
}

void MainWindow::nodeImport(QString fileName)
{
    QModelIndex index = singleSelectedIndex();
    if (!index.isValid()) return;

    SoNode* node = m_modelScene->getInstance(index)->getNode();
    if (!node->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId()))
    {
        emit Abort(tr("Parent node should be TSeparatorKit"));
        return;
    }

    // file
    if (fileName.isEmpty()) {
        QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
        QString dirName = settings.value("dirProjects", "").toString();

        fileName = openFileWithDirectory(
            this, "Import Node", dirName,
            "Tonatiuh component (*.tcmp)"
        );
        if (fileName.isEmpty()) return;

        QFileInfo info(fileName);
        settings.setValue("dirProjects", info.path());
    }

    // do
    SoInput input;
    if (!input.openFile(fileName.toLatin1().constData()))
    {
        emit Abort(tr("Cannot open file:\n%1.").arg(fileName));
        return;
    }
    SoSeparator* separator = SoDB::readAll(&input);
    input.closeFile();

    if (!separator)
    {
        emit Abort(tr("Error reading file: \n%1.").arg(fileName));
        return;
    }
    SoNode* nodeImported = separator->getChild(0);

    CmdInsertNode* cmd = new CmdInsertNode(nodeImported, index);
    cmd->setText("Insert Node from file");
    m_undoStack->push(cmd);

    UpdateLightSize();
    setDocumentModified(true);
}

/*!
 * Changes the selected elements to the nodes into \a selection.
 */
QModelIndex MainWindow::singleSelectedIndex() const
{
    const auto rows = m_modelSelection->selectedRows(0);
    if (rows.size() != 1 || !m_modelScene->getInstance(rows.front()))
        return {};
    return rows.front();
}

bool MainWindow::multipleSceneSelection() const
{
    return m_modelSelection->selectedRows(0).size() > 1;
}

void MainWindow::refreshSceneSelection()
{
    if (m_syncingSelection) return;
    QScopedValueRollback<bool> syncing(m_syncingSelection, true);
    const auto rows = m_modelSelection->selectedRows(0);
    const QModelIndex single = singleSelectedIndex();
    const bool multiple = rows.size() > 1;
    const bool one = single.isValid();

    // The selected set, not currentIndex(), is authoritative. The current
    // index may refer to a deselected row after Ctrl-click.
    ui->actionEditCut->setEnabled(one);
    ui->actionEditCopy->setEnabled(one);
    ui->actionEditDelete->setEnabled(one);
    ui->actionEditPaste->setEnabled(one);
    ui->actionEditPasteLink->setEnabled(one);
    ui->menuComponent->setEnabled(one);
    ui->buttonInsertNode->setEnabled(one);
    ui->buttonInsertShape->setEnabled(one);
    ui->buttonInsertTracker->setEnabled(one);
    ui->buttonInsertArray->setEnabled(one);
    ui->buttonNodeImport->setEnabled(one);
    ui->buttonNodeExport->setEnabled(one);
    ui->sceneView->setDragEnabled(one);
    ui->sceneView->setEditTriggers(one ? QAbstractItemView::DoubleClicked
                                       : QAbstractItemView::NoEditTriggers);
    m_graphicView[0]->setMultipleSceneSelection(multiple);
    ChangeSelection(single);

    // Rebuild the 3D highlight once per selection update, not once per row.
    // Programmatic Coin selection must not feed back into the Qt model.
    if (rows.isEmpty() && m_graphicsRoot->getSelection()->getNumSelected() == 0)
        return;
    m_graphicsRoot->deselectAll();
    for (const QModelIndex& index : rows) {
        InstanceNode* instance = m_modelScene->getInstance(index);
        if (!instance || !instance->getNode() ||
            !instance->getNode()->getTypeId().isDerivedFrom(SoBaseKit::getClassTypeId()))
            continue;
        SoPath* path = m_modelScene->pathFromIndex(index);
        if (path) {
            m_graphicsRoot->select(path);
            path->unref();
        }
    }
    // Selection and editing state are already synchronized. Do not block
    // this input event on an expensive full-scene OpenGL traversal.
    m_graphicView[0]->requestSelectionRedraw();
}

void MainWindow::SelectionFinish(SoSelection* selection)
{
    if (m_syncingSelection) return;
    QItemSelection selected;
    QModelIndex last;
    for (int i = 0; i < selection->getNumSelected(); ++i) {
        SoPath* path = selection->getPath(i);
        if (!path || !path->containsNode(m_document->getSceneKit())) continue;
        const QModelIndex index = m_modelScene->indexFromPath(*static_cast<SoNodeKitPath*>(path));
        if (index.isValid()) {
            selected.select(index, index);
            last = index;
        }
    }
    {
        QScopedValueRollback<bool> syncing(m_syncingSelection, true);
        m_modelSelection->select(selected, QItemSelectionModel::ClearAndSelect);
        m_modelSelection->setCurrentIndex(last, QItemSelectionModel::NoUpdate);
    }
    refreshSceneSelection();
}

void MainWindow::onScenePicked(const SoPath* path, bool toggle)
{
    if (m_syncingSelection) return;
    QModelIndex index;
    if (path && path->containsNode(m_document->getSceneKit()))
        index = m_modelScene->indexFromPath(*static_cast<const SoNodeKitPath*>(path));
    applyScenePick(index,toggle);
}

void MainWindow::applyScenePick(const QModelIndex& index,bool toggle)
{
    if (m_syncingSelection) return;
    {
        QScopedValueRollback<bool> syncing(m_syncingSelection, true);
        if (index.isValid()) {
            m_modelSelection->select(index, toggle ? QItemSelectionModel::Toggle
                                                  : QItemSelectionModel::ClearAndSelect);
            m_modelSelection->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
        } else if (!toggle) {
            m_modelSelection->clear();
        }
    }
    refreshSceneSelection();
}

void MainWindow::onInteractiveFieldTextModified(SoNode* node, QString field, QString value)
{
    if (ui->tabWidget->currentIndex() != 0 && !singleSelectedIndex().isValid()) return;
    setFieldText(node, field, value);
}

void MainWindow::onInteractiveFieldNodeModified(SoNode* node, QString field, SoNode* value)
{
    if (ui->tabWidget->currentIndex() != 0 && !singleSelectedIndex().isValid()) return;
    setFieldNode(node, field, value);
}

void MainWindow::setFieldText(SoNode* node, QString field, QString value)
{
    CmdSetFieldText* cmd = new CmdSetFieldText(node, field, value);
    m_undoStack->push(cmd);
    setDocumentModified(true);
}

void MainWindow::setFieldNode(SoNode* node, QString field, SoNode* value)
{
    CmdSetFieldNode* cmd = new CmdSetFieldNode(node, field, value);
    m_undoStack->push(cmd);
    setDocumentModified(true);
}

/*!
 * Shows selected node right menu.
 */
void MainWindow::ShowMenu(const QModelIndex& index)
{
    if (!index.isValid()) return;
    if (multipleSceneSelection()) {
        QMenu popupmenu(this);
        popupmenu.addAction(ui->actionEditCut);
        popupmenu.addAction(ui->actionEditCopy);
        popupmenu.addAction(ui->actionEditPaste);
        popupmenu.addAction(ui->actionEditPasteLink);
        popupmenu.addAction(ui->actionEditDelete);
        popupmenu.addAction("Collapse all", ui->sceneView, SLOT(collapseAll()));
        popupmenu.exec(QCursor::pos());
        return;
    }
    m_modelSelection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);

    InstanceNode* instanceNode = m_modelScene->getInstance(index);
    SoNode* coinNode = instanceNode->getNode();
    SoType type = coinNode->getTypeId();

    QMenu popupmenu(this);

    if (instanceNode->getParent() && instanceNode->getParent()->getNode()->getTypeId().isDerivedFrom(SoBaseKit::getClassTypeId() ) )
    {
        popupmenu.addAction(ui->actionEditCut);
        popupmenu.addAction(ui->actionEditCopy);
        popupmenu.addAction(ui->actionEditPaste);
        popupmenu.addAction(ui->actionEditPasteLink);
        popupmenu.addAction(ui->actionEditDelete);
        popupmenu.addAction("Collapse all", ui->sceneView, SLOT(collapseAll()));
    }

    if (type.isDerivedFrom(TSeparatorKit::getClassTypeId() ) )
    {
        QMenu* transformMenu = popupmenu.addMenu("Convert to");
        TSeparatorKit* coinKit = dynamic_cast<TSeparatorKit*> (coinNode);
        SoTransform* transform = static_cast<SoTransform*>(coinKit->getPart("transform", true));
        SoType transformType = transform->getTypeId();

        if (!transformType.isDerivedFrom(SoCenterballManip::getClassTypeId()) )
            transformMenu->addAction("SoCenterballManip", this, SLOT(SoTransform_to_SoCenterballManip()));
        if (!transformType.isDerivedFrom(SoHandleBoxManip::getClassTypeId()) )
            transformMenu->addAction("SoHandleBoxManip", this, SLOT(SoTransform_to_SoHandleBoxManip()));
        if (!transformType.isDerivedFrom(SoJackManip::getClassTypeId()) )
            transformMenu->addAction("SoJackManip", this, SLOT(SoTransform_to_SoJackManip()));
        if (!transformType.isDerivedFrom(SoTabBoxManip::getClassTypeId()) )
            transformMenu->addAction("SoTabBoxManip", this, SLOT(SoTransform_to_SoTabBoxManip()));
        if (!transformType.isDerivedFrom(SoTrackballManip::getClassTypeId()) )
            transformMenu->addAction("SoTrackballManip", this, SLOT(SoTransform_to_SoTrackballManip()));
        if (!transformType.isDerivedFrom(SoTransformBoxManip::getClassTypeId()) )
            transformMenu->addAction("SoTransformBoxManip", this, SLOT(SoTransform_to_SoTransformBoxManip()));
        if (!transformType.isDerivedFrom(SoTransformerManip::getClassTypeId()) )
            transformMenu->addAction("SoTransformerManip", this, SLOT(SoTransform_to_SoTransformerManip()));
        if (transformType.isDerivedFrom(SoTransformManip::getClassTypeId()) )
            transformMenu->addAction("SoTransform", this, SLOT(SoManip_to_SoTransform()) );
    }

    popupmenu.exec(QCursor::pos());
}

//View menu actions
//void MainWindow::on_actionViewAxes_toggled()
//{
//    m_graphicView[0]->showAxes(ui->actionViewAxes->isChecked());
//    m_graphicView[1]->showAxes(ui->actionViewAxes->isChecked());
//    m_graphicView[2]->showAxes(ui->actionViewAxes->isChecked());
//    m_graphicView[3]->showAxes(ui->actionViewAxes->isChecked());
//}

void MainWindow::on_actionQuadView_toggled()
{
    // use SoQtPlaneViewer
    if (!ui->actionQuadView->isChecked()) {
        m_graphicView[1]->hide();
        m_graphicView[2]->hide();
        m_graphicView[3]->hide();
        m_focusView = 0;
        QSplitter* splitter = findChild<QSplitter*>("graphicSplitterH2");
        splitter->hide();
    } else {       
        m_graphicView[1]->show();
        m_graphicView[2]->show();
        m_graphicView[3]->show();
        QSplitter* splitter = findChild<QSplitter*>("graphicSplitterH2");
        splitter->show();
    }
}

void MainWindow::on_actionRunScript_triggered()
{
//    m_undoStack->setActive(false);
//    m_undoStack->beginMacro("Script");
    ScriptWindow* window = new ScriptWindow(this, 0);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
//    m_undoStack->setActive(true);
//    m_undoStack->endMacro();
}

void MainWindow::on_actionHelpAbout_triggered()
{
    AboutDialog dialog;
    dialog.exec();
}

void MainWindow::treeWorldClicked(QTreeWidgetItem* item, int /*column*/)
{
    TSceneKit* sceneKit = m_document->getSceneKit();
    SoNode* node = 0;
    QString name = item->text(0);
    if (name == "Location")
        node = sceneKit->getPart("world.location", false);
    else if (name == "Sun")
        node = sceneKit->getPart("world.sun", false);
    else if (name == "Air")
        node = sceneKit->getPart("world.air", false);
    else if (name == "Terrain")
        node = sceneKit->getPart("world.terrain", false);
    else if (name == "Camera")
        node = sceneKit->getPart("world.camera", false);
//    else if (name == "SoCamera")
//        node = m_graphicView[m_focusView]->getCamera();

    if (node)
        ui->parametersTabs->setNode(node);
}

void MainWindow::treeWorldDoubleClicked(QTreeWidgetItem* item, int /*column*/)
{
    QString name = item->text(0);
    if (name == "Sun")
        onSunDialog();
    else if (name == "Air")
        onAirDialog();
}

void MainWindow::tabChanged(int tab)
{
    if (tab == 2) { // Layout
        ChangeSelection(singleSelectedIndex());
        m_graphicsRoot->enableSelection(true);
    } else if (tab == 0) { // World
        ui->parametersTabs->setEnabled(true);
        treeWorldClicked(ui->treeWorldWidget->currentItem(), 0); // redo
        m_graphicsRoot->enableSelection(false);
    }
}

void MainWindow::ChangeNodeName(const QModelIndex& index, const QString& name)
{
    if (!index.isValid() || index != singleSelectedIndex()) return;

    InstanceNode* instance = m_modelScene->getInstance(index);
    if (!instance) return;
    if (!instance->getNode()) return;

    CmdRename* cmd = new CmdRename(index, name, m_modelScene);
    m_undoStack->push(cmd);

    setDocumentModified(true);
}

/*!
 * Adds a surface to the export sufaces list.
 */
void MainWindow::AddExportSurfaceURL(QString nodeURL)
{
    if (!m_photonsSettings) return;
    if (!ResetPhotonExporter())
        return;
    m_photonsSettings->surfaces << nodeURL;
}

/*!
 * Changes the light position to the position defined by \a azimuth and \a elevation.
 * The parameters are defined in degree.
 */
void MainWindow::ChangeSunPosition(double azimuth, double elevation)
{
    TSceneKit* scene = m_document->getSceneKit();
    SunKit* sk = (SunKit*) scene->getPart("world.sun", false);
    SunPosition* sp = (SunPosition*) sk->getPart("position", false);
    sp->azimuth = azimuth;
    sp->elevation = elevation;

//    TSceneKit* sceneKit = m_document->getSceneKit();
//    SunKit* sunKit = (SunKit*) sceneKit->getPart("lightList[0]", false);
//    if (!sunKit)
//    {
//        QMessageBox::warning(this, "Tonatiuh warning", tr("ChangeSunPosition:: Sun not defined in scene") );
//        return;
//    }

//    CmdLightPositionModified* command = new CmdLightPositionModified(sunKit, azimuth*gcf::degree, elevation*gcf::degree);
//    m_undoStack->push(command);

//    //UpdateLightDimensions();
//    sceneKit->updateTrackers();
//    UpdateLightSize();
//    setDocumentModified(true);

//    ui->actionViewRays->setEnabled(false);
//    ui->actionViewRays->setChecked(false);
}

/*!
 * Sets the sun position for the location given by \a latitude and \a longitude coordinates in degrees.
 * Latitude is positive for North and positive longitude for east.
 * The time  defined by \a year, \a month and \a day, \a hours, \a minustes and \a seconds is ut time.
 */
void MainWindow::ChangeSunPosition(int year, int month, int day, double hours, double minutes, double seconds, double latitude, double longitude)
{
    if ( month < 0 || month > 12 ||
         day < 0 || day > 31 ||
         hours < 0 || hours > 23 ||
         minutes < 0 || minutes > 59 ||
         seconds < 0 || seconds > 59 ||
         longitude < -180. || longitude > 180. ||
         latitude < -90. || latitude > 90. )
    {
        showWarning("ChangeSunPosition:: Not valid value define to new sun position.");
        return;
    }

    cTime myTime = {year, month, day, hours, minutes, seconds};
    cLocation myLocation = {longitude, latitude};
    cSunCoordinates results;
    sunpos(myTime, myLocation, &results);
    ChangeSunPosition(results.dAzimuth, (90 - results.dZenithAngle) );

//    ui->actionViewRays->setEnabled(false);
//    ui->actionViewRays->setChecked(false);
}


/*!
 * Copies current node to the clipboard.
 * The current node cannot be the model root node or concentrator node.
 */
void MainWindow::Copy()
{
    const QModelIndex index = singleSelectedIndex();
    if (!index.isValid())
    {
        emit Abort(tr("Copy: No node seleted to copy.") );
        return;
    }
    if (index == ui->sceneView->rootIndex() )
    {
        emit Abort(tr("Copy: The root node can not bee copied.") );
        return;
    }
    if (index.parent() == ui->sceneView->rootIndex() )
    {
        emit Abort(tr("Copy: The root node can not bee copied.") );
        return;
    }

    CmdCopy* cmd = new CmdCopy(index, m_clipboardNodes, m_modelScene);
    m_undoStack->push(cmd);

    setDocumentModified(true);
}

/*!
 * Copies the node defined with the \a nodeURL to the clipboard.
 *
 * The current node cannot be the model root node or concentrator node.
 */
void MainWindow::Copy(QString url)
{
    QModelIndex nodeIndex = m_modelScene->indexFromUrl(url);

    if (!nodeIndex.isValid() )
    {
        emit Abort(tr("Copy: There is no node with defined url.") );
        return;
    }
    if (nodeIndex == ui->sceneView->rootIndex() || nodeIndex.parent() == ui->sceneView->rootIndex() )
    {
        emit Abort(tr("Copy: The root node can not bee copied.") );
        return;
    }

    CmdCopy* command = new CmdCopy(nodeIndex, m_clipboardNodes, m_modelScene);
    m_undoStack->push(command);

    setDocumentModified(true);
}

/*!
 * If there is a node selected and this node is not the root node, cuts current selected node from the model. Otherwise, nothing is done.
 */
void MainWindow::Cut()
{
    const QModelIndex index = singleSelectedIndex();
    bool isValid = true;
    if (!index.isValid())
        isValid = false;
    if (index == ui->sceneView->rootIndex())
        isValid = false;
    if (index.parent() == ui->sceneView->rootIndex())
        isValid = false;

    if (!isValid)
    {
        emit Abort("Cut: No valid node selected to cut.");
        return;
    }

    CmdCut* cmd = new CmdCut(index, m_clipboardNodes, m_modelScene);
    m_undoStack->push(cmd);

    UpdateLightSize();
    setDocumentModified(true);
}

/*!
 * If there \a nodeURL is a valid node url and this node is not the root node, cuts current selected node from the model. Otherwise, nothing is done.
 */
void MainWindow::Cut(QString url)
{
    if (url.isEmpty() )
    {
        emit Abort(tr("Cut: There is no node with defined url.") );
        return;
    }

    QModelIndex nodeIndex = m_modelScene->indexFromUrl(url);

    if (!nodeIndex.isValid() )
    {
        emit Abort(tr("Cut: There is no node with defined url.") );
        return;
    }

    if (nodeIndex == ui->sceneView->rootIndex() )
    {
        emit Abort(tr("Cut: Selected node is not valid node to cut.") );
        return;
    }
    if (nodeIndex.parent() == ui->sceneView->rootIndex() )
    {
        emit Abort(tr("Cut: Selected node is not valid node to cut.") );
        return;
    }

    CmdCut* command = new CmdCut(nodeIndex, m_clipboardNodes, m_modelScene);
    m_undoStack->push(command);

    UpdateLightSize();
    setDocumentModified(true);
}

/*!
 * * Deletes selected node if there is a valid node to delete.
 */
void MainWindow::Delete()
{
    if (!singleSelectedIndex().isValid())
    {
        emit Abort("Delete: There is no node selected to delete");
        return;
    }
    QModelIndex index = singleSelectedIndex();
    if (!index.isValid()) return;
    if (index == ui->sceneView->rootIndex()) return;
    if (index.parent() == ui->sceneView->rootIndex()) return;

    m_modelSelection->clearSelection();
    if (index.parent() != ui->sceneView->rootIndex() ) {
        InstanceNode* instance = m_modelScene->getInstance(index);
        m_modelSelection->setCurrentIndex(m_modelScene->indexFromUrl(instance->getParent()->getURL()), QItemSelectionModel::ClearAndSelect);
    }

    Delete(index);
}

/*!
 * Creates a new delete command, where the node with the \a nodeURL was deleted.
 *
 * If \a nodeURL is not a valid node url, nothing is done.
 */
void MainWindow::Delete(QString url)
{
    QModelIndex index = m_modelScene->indexFromUrl(url);
    if (!index.isValid())
    {
        emit Abort(tr("Delete: There is no node with defined url.") );
        return;
    }

    if (m_modelSelection->isSelected(index))
        m_modelSelection->select(index, QItemSelectionModel::Deselect);
    Delete(index);
}

/*!
 * Creates a new delete command, where the \a index node was deleted.
 *
 * Returns \a true if the node was successfully deleted, otherwise returns \a false.
 */
bool MainWindow::Delete(QModelIndex index)
{
    CmdDelete* cmd = new CmdDelete(index, m_modelScene);
    m_undoStack->push(cmd);

//    UpdateLightSize();
    setDocumentModified(true);
    return true;
}

/*!
 * Inserts a new node as a \a nodeURL node child. The new node is a copy to node saved into the clipboard.
 * The \a pasteType take "Shared" or "Copied" values.
 */
void MainWindow::Paste(QString url, QString pasteType)
{
    if (!m_clipboardNodes)
    {
        emit Abort(tr("Paste: There is not node copied.") );
        return;
    }

    QModelIndex nodeIndex = m_modelScene->indexFromUrl(url);
    if (!nodeIndex.isValid() )
    {
        emit Abort(tr("Paste: The node url is not valid.") );
        return;
    }

    Paste(nodeIndex, pasteType == "Shared");
}

/*!
 * Inserts a new node as a current node child. The new node is a copy to node saved into the clipboard.
 */
void MainWindow::PasteCopy()
{
    if (!singleSelectedIndex().isValid())
    {
        emit Abort("PasteCopy: There is not node copied.");
        return;
    }
    Paste(singleSelectedIndex(), false);
}

/*!
 * Inserts a new node as a current node child. The new node is a link to node saved into the clipboard.
 */
void MainWindow::PasteLink()
{
    if (!singleSelectedIndex().isValid())
    {
        emit Abort("PasteCopy: There is not node copied.");
        return;
    }
    Paste(singleSelectedIndex(), true);
}

/*!
 * Creates a new group node as a selected node child.
 */
void MainWindow::InsertNode()
{
    QModelIndex index = singleSelectedIndex();
    if (!index.isValid()) return;
    ui->sceneView->expand(index);

    InstanceNode* instance = m_modelScene->getInstance(index);
    if (!instance) {
        emit Abort("InsertNode: Error creating new group node.");
        return;
    }
    SoNode* node = instance->getNode();
    if (!node) {
        emit Abort("InsertNode: Error creating new group node.");
        return;
    }
    if (node->getTypeId() != TSeparatorKit::getClassTypeId()) {
        showInStatusBar("Parent must be a Group node");
        return;
    }

    TSeparatorKit* kit = new TSeparatorKit;
//    qDebug() << "InsertNode: refs " << kit->getRefCount();
    CmdInsertNode* cmd = new CmdInsertNode(kit, index);
    m_undoStack->push(cmd);
//    qDebug() << "InsertNode: refs " << kit->getRefCount();

    m_modelScene->setNodeNameUnique(kit, "Node");
    setDocumentModified(true);
}

void MainWindow::InsertShape()
{
    QModelIndex index = singleSelectedIndex();
    if (!index.isValid()) return;
    ui->sceneView->expand(index);

    InstanceNode* instance = m_modelScene->getInstance(index);
    if (!instance) return;
    SoNode* node = instance->getNode();
    if (!node) return;
    if (node->getTypeId() != TSeparatorKit::getClassTypeId()) {
        showInStatusBar("Parent must be a Group node");
        return;
    }

    TShapeKit* kit = new TShapeKit;
    CmdInsertNode* cmd = new CmdInsertNode(kit, index);
    m_undoStack->push(cmd);

    m_modelScene->setNodeNameUnique(kit, "Shape");
    setDocumentModified(true);
}

void MainWindow::InsertTracker()
{
    QModelIndex index = singleSelectedIndex();
    if (!index.isValid()) return;
    ui->sceneView->expand(index);

    InstanceNode* instance = m_modelScene->getInstance(index);
    SoNode* node = instance->getNode();
    if (node->getTypeId() != TSeparatorKit::getClassTypeId()) {
        showInStatusBar("Parent must be a Group node");
        return;
    }

    TSeparatorKit* parent = (TSeparatorKit*) node;
    if (m_modelScene->hasChild(TrackerKit::getClassTypeId(), parent)) {
        showInStatusBar("Parent already has a Tracker node");
        return;
    }

    TrackerKit* kit = new TrackerKit;
    kit->m_parent = parent;
    CmdInsertNode* cmd = new CmdInsertNode(kit, index);
    m_undoStack->push(cmd);

    m_modelScene->setNodeNameUnique(kit, "Tracker");
    setDocumentModified(true);
}

void MainWindow::InsertArray()
{
    QModelIndex index = singleSelectedIndex();
    if (!index.isValid()) return;
    ui->sceneView->expand(index);

    InstanceNode* instance = m_modelScene->getInstance(index);
    SoNode* node = instance->getNode();
    if (node->getTypeId() != TSeparatorKit::getClassTypeId()) {
        showInStatusBar("Parent must be a Group node");
        return;
    }

    TArrayKit* kit = new TArrayKit;
    CmdInsertNode* cmd = new CmdInsertNode(kit, index);
    m_undoStack->push(cmd);
    kit->m_parent = (TSeparatorKit*) node;

    m_modelScene->setNodeName(kit, "Array");
    setDocumentModified(true);
}

/*!
 * Creates a \a shapeType shape node from the as current selected node child with the parameters defined in \a parametersList. \a numberOfParameters is the
 * number of parametners in the vector \a numberOfParameters
 *
 * If the current node is not a valid parent node or \a shapeType is not a valid type, the shape node will not be created.
 *
 */
void MainWindow::InsertShapeSurface(QString name, int numberOfParameters, QVector<QVariant> parametersList)
{
    ShapeFactory* f = m_pluginManager->getShapeMap().value(name, 0);
    if (f)
        InsertShapeSurface(f, numberOfParameters, parametersList);
    else
        emit Abort("CreateShape: Selected shape type is not valid.");
}

/*!
 * Creates a \a componentType component node with the name \a nodeName.
 */
void MainWindow::CreateComponentNode(QString componentType, QString nodeName, int numberofParameters, QVector<QVariant> parametersList)
{
    if (!singleSelectedIndex().isValid()) return;
    QModelIndex parentIndex = singleSelectedIndex();
    if (!parentIndex.isValid()) return;

    InstanceNode* parentInstance = m_modelScene->getInstance(parentIndex);
    SoNode* parentNode = parentInstance->getNode();
    if (!parentNode->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId() ) ) return;

    QVector<ComponentFactory*> factoryList = m_pluginManager->getComponentFactories();
    if (factoryList.size() == 0) return;

    QVector<QString> componentNames;
    for (int i = 0; i < factoryList.size(); i++)
        componentNames << factoryList[i]->name();

    int selectedCompoent = componentNames.indexOf(componentType);
    if (selectedCompoent < 0)
    {
        emit Abort(tr("CreateComponentNode: Selected component type is not valid.") );
        return;
    }
    setDocumentModified(true);

    ComponentFactory* pComponentFactory = factoryList[selectedCompoent];
    if (!pComponentFactory) return;

    //CreateComponent( pComponentFactory );

    TSeparatorKit* componentLayout = pComponentFactory->create(m_pluginManager, numberofParameters, parametersList);
    if (!componentLayout) return;

//    QString typeName = pComponentFactory->name();
    componentLayout->setName(nodeName.toStdString().c_str() );

    CmdInsertNode* cmd = new CmdInsertNode(componentLayout, parentIndex);
    QString commandText = QString("Create Component: %1").arg(pComponentFactory->name().toLatin1().constData() );
    cmd->setText(commandText);
    m_undoStack->push(cmd);

    UpdateLightSize();
    setDocumentModified(true);
}



#include "script/NodeObject.h"
#include <QQmlEngine>
void MainWindow::InsertScene(QJSValue v)
{
    // Legacy C++ slot remains callable; the shared script facade passes the
    // underlying node to insertScriptNode directly.
    auto* nodeObject = qobject_cast<NodeObject*>(v.toQObject());
    if (!nodeObject || !nodeObject->getNode()) {
        emit Abort("InsertScene: expected a valid NodeObject.");
        return;
    }
    insertScriptNode(nodeObject->getNode());
}

bool MainWindow::insertScriptNode(SoNode* insertedNode)
{
    TONATIUHPP_CONSTRUCTION_SCOPE(timing, "gui_insert_script_node");
    if (!insertedNode || !m_modelScene) {
        emit Abort("InsertScene: script node or scene model is missing.");
        return false;
    }
    if (multipleSceneSelection()) {
        emit Abort("InsertScene: select one parent group before insertion.");
        return false;
    }
    QModelIndex index = singleSelectedIndex();
    if (!index.isValid())
        index = m_modelScene->index(0, 0, ui->sceneView->rootIndex()); // root is invisible

    auto* instance = m_modelScene->getInstance(index);
    SoNode* selected = instance ? instance->getNode() : nullptr;
    if (!selected || !selected->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId())) {
        emit Abort("InsertFileComponent: Parent node is not valid node type.");
        return false;
    }
    auto* cmd = new CmdInsertNode(insertedNode, index);
    cmd->setText("Insert Node from script");
    TONATIUHPP_CONSTRUCTION_SCOPE(undoTiming, "gui_undo_insert_command");
    m_undoStack->push(cmd);
    TONATIUHPP_CONSTRUCTION_END(undoTiming);

    UpdateLightSize();
    setDocumentModified(true);
    return true;
}

QJSValue MainWindow::getScene()
{
    NodeObject* ans = new NodeObject(getSceneKit());
    return qjsEngine(this)->newQObject(ans);
}

QJSValue MainWindow::FindInterception(QJSValue surface, QJSValue rays, QJSValue show)
{
#if defined(TONATIUHPP_LIVE_SNAPSHOT) || defined(TONATIUHPP_EMBEDDED_FILAMENT)
    native_extraction::LiveSnapshotPause pause(this);
#endif
//    m_graphicView[0]->render();
//    double ans = findInterception(surface.toString(), rays.toUInt(), this);
//    return ans;

    const std::uint64_t interceptionSeed = GuiTraceSeed::resolve(
        m_fixedGuiMasterSeed, resolvedGuiMasterSeed);
    FluxAnalysis fa(m_document->getSceneKit(), m_modelScene, m_raysGridWidth, m_raysGridHeight, interceptionSeed);
    fa.run(surface.toString(), "front", rays.toUInt(), false, 5, 5, true);
    double ans = fa.powerTotal();

    if (show.toBool() == true) {
         trf::DrawRays(m_graphicsRoot->rays(), *fa.getPhotonsBuffer(), m_raysScreen);
        m_graphicsRoot->showRays(true);
//       m_graphicView[0]->render();
    }
    return ans;
}

void MainWindow::Screenshot(QJSValue filename)
{
    QScreen* screen = QGuiApplication::primaryScreen();
//    if (const QWindow *window = windowHandle())
//        screen = window->screen();
//    if (!screen) return;

    raise();
    repaint();
    m_graphicView[0]->render();

    QDir dir = QDir::searchPaths("project")[0];
    QString fn = dir.absoluteFilePath(filename.toString());
    QFileInfo fi(fn);
    dir.mkpath(fi.absolutePath());

    QPixmap pm = screen->grabWindow(winId());
    pm.save(fn);
}

QJSValue MainWindow::print(QString text)
{
    qDebug() << text;
    return true;
}

QJSValue MainWindow::printTimed(QString text)
{
    qDebug() << text;
    return true;
}

#include "application/view/GraphicView.h"
QJSValue MainWindow::render()
{
//    repaint();
    m_graphicView[0]->repaint();
    m_graphicView[0]->render();
    m_graphicView[0]->repaint();
    return true;
}

/*!
 * Changes selected node to the node with \a nodeUrl. If model does not contains a node with defined url,
 * the selection will be null.
 */
void MainWindow::Select(QString url)
{
    QModelIndex index = m_modelScene->indexFromUrl(url);
    if (index.isValid())
        m_modelSelection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    else
        m_modelSelection->clear();
}

/*!
 * Sets \a nodeName as the current node name.
 */
void MainWindow::SetName(QString name)
{
    if (!singleSelectedIndex().isValid())
    {
        emit Abort(tr("SetNodeName: No node selected.") );
        return;
    }

    if (singleSelectedIndex() == ui->sceneView->rootIndex())
    {
        emit Abort(tr("SetNodeName: Cannot change the name of the current selected node cannot.") );
        return;
    }

    ChangeNodeName(singleSelectedIndex(), name);
}

/*!
 * Sets to the \a parameter of the node \a nodeUrl the value defined at \a value.
 */
void MainWindow::SetValue(QString url, QString parameter, QString value)
{
    if (url.isEmpty() || parameter.isEmpty() || value.isEmpty() )
    {
        emit Abort(tr("SetValue: You must define a node url, a parameter name and a value.") );
        return;
    }

    QModelIndex nodeIndex = m_modelScene->indexFromUrl(url);
    if (!nodeIndex.isValid() )
    {
        emit Abort(tr("SetValue: Defined node url is not a valid url.") );
        return;
    }

    InstanceNode* nodeInstance = m_modelScene->getInstance(nodeIndex);
    if (!nodeInstance)
    {
        emit Abort(tr("SetValue: Defined node url is not a valid url.") );
        return;
    }

    SoNode* node = nodeInstance->getNode();
    if (!node) return;
    if (node->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId() ) )
    {
        TSeparatorKit* separatorNode = static_cast<TSeparatorKit*>(node);
        // TSeparatorKit's transform part is normally TTransform, not SoTransform.
        // Keep the real SoNode pointer (also valid for GUI manipulators).
        node = separatorNode->getPart("transform", true);
        if (!node)
        {
            emit Abort(tr("SetValue: Node transform is unavailable."));
            return;
        }
    }

    SoField* parameterField = node->getField(parameter.toStdString().c_str() );
    if (!parameterField)
    {
        showWarning(tr("Defined node does not contain the parameter %1.").arg(parameter));
        return;
    }

    setFieldText(node, parameter, value);
}

/*!
 * Starts new tonatiuh empty model.
 */
void MainWindow::fileNew()
{
    if (!OkToContinue())
    {
        emit Abort("Current Tonatiuh model cannot be closed.");
        return;
    }
    openFileProject("");
}

/*!
 * Clears current design in Tonatiuh without verify if the changes have been saved.
 */
void MainWindow::Clear()
{
    openFileProject("");
}


/*!
 * Opens \a fileName file is there is a valid tonatiuh file.
 */
void MainWindow::fileOpen(QString fileName)
{
    QFileInfo info(fileName);
    if (!info.exists() || !info.isFile())
    {
        QString text = tr("Open: Cannot open file:\n%1.").arg(fileName);
        showWarning(text);
        emit Abort(text);
        return;
    }

    if (info.suffix().compare("tnhpp", Qt::CaseInsensitive) == 0)
        openFileProject(fileName);
    else if (info.suffix().compare("tnhpps", Qt::CaseInsensitive) == 0)
        openFileScript(fileName);
    else {
        QString text = tr("Open: Unknown format:\n%1.").arg(fileName);
        showWarning(text);
        emit Abort(text);
        return;
    }
}

/*!
 * Runs ray tracer to defined model and paramenters.
 */
void MainWindow::Run()
{
#if defined(TONATIUHPP_LIVE_SNAPSHOT) || defined(TONATIUHPP_EMBEDDED_FILAMENT)
    native_extraction::LiveSnapshotPause pause(this);
#endif
    // Phase 3B2B1: an early return, cancellation or failed export is NEVER
    // reported to the shared script facade as a completed Run.
    m_scriptRunLastAccepted = false;
    const QString a0OutputFile = NativeTraceSignature::outputPathFromEnvironment();
    const QString historyFile = NativeRayHistorySignature::outputPathFromEnvironment();
    QString a0Error;
    if (!a0OutputFile.isEmpty() || !historyFile.isEmpty()) {
        if (!NativeTraceSignature::validateRayCount(m_raysNumber, &a0Error)) {
            std::cerr << "a0_native_gui_signature_error: "
                      << a0Error.toStdString() << std::endl;
            QMessageBox::warning(this, "Tonatiuh A0 diagnostic", a0Error);
            return;
        }
        // Independently loaded headless science can only be compared with
        // a saved, unmodified scene. Do not hash stale on-disk geometry.
        if (m_fileName.isEmpty() || m_document->isModified()) {
            a0Error = "Save the scene to a .tnhpp file before capturing "
                      "a native GUI/headless scientific signature.";
            std::cerr << "a0_native_gui_signature_error: "
                      << a0Error.toStdString() << std::endl;
            QMessageBox::warning(this, "Tonatiuh A0 diagnostic", a0Error);
            return;
        }
        std::cout << "a0_native_gui_capture: enabled" << std::endl;
    }

    InstanceNode* instanceLayout = 0;
    InstanceNode instanceSun(0);


    AirTransmission* air = 0;

    QElapsedTimer timer;
    timer.start();

    // TracePreparation recomputes the optical aperture from analytical
    // ray-tracing bounds. No preview-mesh sizing is needed before tracing.
    if (!ReadyForRaytracing(instanceLayout, &instanceSun, air) ) return;

    // The retained-exporter restart branch bypasses the fresh-export GUI
    // confirmation. Refuse append if there is no accepted checkpoint or if
    // ANY output entry was altered/added/removed since the previous run.
    if (m_photonBufferAppend && m_photonsBuffer->getExporter() &&
        m_photonsSettings && m_photonsSettings->name == QStringLiteral("File")) {
        const QString folder = m_photonsSettings->parameters.value("ExportDirectory");
        const QString basename = m_photonsSettings->parameters.value("ExportFile", "PhotonMap");
        QMap<QString, QByteArray> observed;
        bool hasPhotonData = false;
        QString checkpointError;
        if (!m_guiFileExportCheckpointValid ||
            folder != m_guiFileExportDirectory ||
            basename != m_guiFileExportBasename ||
            !PhotonExportFileService::captureOutputCheckpoint(
                folder, basename, &observed, &hasPhotonData, &checkpointError) ||
            !hasPhotonData || observed != m_guiFileExportDigests) {
            QMessageBox::warning(this, "Tonatiuh",
                tr("Cannot append File photons: the prior export is incomplete or "
                   "its output files changed. Preserve the existing directory "
                   "and select a NEW empty directory for a new export.") +
                (checkpointError.isEmpty() ? QString() : QStringLiteral("\n") + checkpointError));
            return;
        }
    }

    if (!m_photonsBuffer->getExporter() )
    {
//        if (!m_photonsSettings) return;
        if (!m_photonsSettings) {
            m_photonsSettings = new PhotonsSettings;
            PhotonsSettings& settings = *m_photonsSettings;
            settings.name = "No export";

            settings.saveCoordinates = true;
            settings.saveCoordinatesGlobal = true;
            settings.saveSurfaceID = true;
            settings.saveSurfaceSide = true;
            settings.savePhotonsID = true;
        }

        // M4 UI adapter: only the interactive GUI can authorize replacement
        // of legacy File outputs. The production File plugin never displays
        // dialogs, and CLI/scripts continue to reject nonempty directories.
        if (m_photonsSettings->name == QStringLiteral("File")) {
            const auto& params = m_photonsSettings->parameters;
            const QString basename = params.value("ExportFile", "PhotonMap");
            const QString fileSize = params.value("FileSize", "-1");
            QString fileError;
            if (!PhotonExportFileService::validateFileOptions(basename, fileSize, &fileError) ||
                !PhotonExportFileService::validateOutputDirectory(
                    params.value("ExportDirectory"), &fileError)) {
                QMessageBox::warning(this, "Tonatiuh", fileError);
                return;
            }
            QDir output(params.value("ExportDirectory"));
            const QString filter = fileSize == "-1"
                ? basename + ".dat" : basename + "_*.dat";
            QStringList existing = output.entryList(QStringList(filter),
                QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
            if (QFileInfo::exists(output.absoluteFilePath(basename + "_parameters.txt")))
                existing.append(basename + "_parameters.txt");
            if (!existing.isEmpty()) {
                const auto choice = QMessageBox::warning(this, "Tonatiuh",
                    tr("A new File export will replace %1 existing photon data file(s) in:\n%2\nContinue?")
                        .arg(existing.size()).arg(output.absolutePath()),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                if (choice != QMessageBox::Yes) return;
            }
        }
        m_guiFileExportCheckpointValid = false;
        m_guiFileExportDigests.clear();
        // Keep ownership even if startExport fails. The buffer borrows
        // this pointer and must be released first on reset/destruction.
        m_guiPhotonExporter.reset(CreatePhotonMapExport());
        if (!m_guiPhotonExporter) return;
        if (!m_photonsBuffer->setExporter(m_guiPhotonExporter.get())) {
            QMessageBox::warning(
                this,
                "Tonatiuh",
                "Photon export could not be started. Check that the output directory exists or can be created, and that it is writable."
            );
            return;
        }
    } else if (!m_photonsBuffer->getExporter()->startExport()) {
        QMessageBox::warning(
            this,
            "Tonatiuh",
            "Photon export could not be started. Check that the output directory exists or can be created, and that it is writable."
        );
        return;
    }

    QVector<InstanceNode*> exportSurfaceList;
    for (QString s : m_photonsSettings->surfaces)
    {
        m_modelScene->indexFromUrl(s);
        InstanceNode* node = m_modelScene->getInstance(m_modelScene->indexFromUrl(s));
        exportSurfaceList << node;
    }

    SunKit* sunKit = (SunKit*) instanceSun.getNode();
    SunPosition* sunPosition = (SunPosition*) sunKit->getPart("position", false);
    SunAperture* sunAperture = (SunAperture*) sunKit->getPart("aperture", false);

    // single thread for gprof
    //        QThreadPool::globalInstance()->setMaxThreadCount(1);
    // change ideal

    // Create a progress dialog.
    QProgressDialog dialog;
    dialog.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    dialog.setLabelText(QString("Progressing using %1 thread(s)...").arg(QThread::idealThreadCount() ) );

    QFutureWatcher<void> watcher;
    connect(&watcher, SIGNAL(finished()), &dialog, SLOT(reset()));
    connect(&dialog, SIGNAL(canceled()), &watcher, SLOT(cancel()));
    connect(&watcher, SIGNAL(progressRangeChanged(int, int)), &dialog, SLOT(setRange(int, int)));
    connect(&watcher, SIGNAL(progressValueChanged(int)), &dialog, SLOT(setValue(int)));

    std::cout << "QtConcurrent started: " << timer.elapsed() << std::endl;
    AirTransmission* airTemp = 0;
    if (air->getTypeId() != AirVacuum::getClassTypeId())
        airTemp = air;

    const std::uint64_t traceSeed = GuiTraceSeed::resolve(
        m_fixedGuiMasterSeed, resolvedGuiMasterSeed);
    GuiTracePreparationInput preparationInput = GuiTraceRunInputs::make(
        m_document->getSceneKit(), instanceLayout, &instanceSun,
        m_photonsBuffer, exportSurfaceList, airTemp, traceSeed,
        m_raysNumber, m_raysGridWidth, m_raysGridHeight);
    // Collect events only during the explicitly enabled diagnostic.
    // Normal photon recording, RNG and work scheduling remain unchanged.
    std::unique_ptr<NativeTraceSignature> a0Signature;
    if (!a0OutputFile.isEmpty()) {
        a0Signature = std::make_unique<NativeTraceSignature>();
        preparationInput.hitCallback = NativeTraceHitObserver{a0Signature.get()};
    }
    std::unique_ptr<NativeRayHistorySignature> history;
    if (!historyFile.isEmpty()) {
        history = std::make_unique<NativeRayHistorySignature>();
        preparationInput.historyCallback = NativeTraceHistoryObserver{history.get()};
    }
    SimulationSession session;
    QString preparationError;
    if (!session.prepareGui(preparationInput, &preparationError)) {
        emit Abort(preparationError.isEmpty() ? tr("There are no surfaces defined for ray tracing") : preparationError);
        ShowRaysIn3DView();
        return;
    }

    NativeTraceSignature::Inputs a0Inputs;
    if (a0Signature || history)
        a0Inputs = NativeTraceSignature::inputsForPreparedTrace(m_fileName, *session.preparedContext());

    std::cout << "gui_master_seed: " << traceSeed
              << (m_fixedGuiMasterSeed ? " (fixed)" : " (automatic)")
              << std::endl;
    const GuiTraceSessionExecution::Outcome execution =
        GuiTraceSessionExecution::runPrepared(
            session, GuiTraceProgressAdapter{&watcher, &dialog});
    if (!execution.started) {
        QMessageBox::warning(this, "Tonatiuh", execution.error);
        return;
    }
    const bool traceCompleted = execution.completed;
    const bool a0Cancelled = execution.cancelled;
    std::cout << "QtConcurrent finished: " << timer.elapsed() << std::endl;

    const bool tracingCancelledByExport = execution.exportFailed;
    if (traceCompleted && exportSurfaceList.empty())
        ShowRaysIn3DView(); // all photons must be stored
    else {
        //            ui->actionViewRays->setEnabled(false);
        //            ui->actionViewRays->setChecked(false);
    }

    // Keep GUI presentation here; cumulative normalization and the accepted
    // export decision are shared with nonvisual scientific tests.
    const GuiTraceCompletionResult completion = GuiTraceCompletion::finalize(
        *m_photonsBuffer, traceCompleted, tracingCancelledByExport,
        m_raysTracedTotal, execution.raysTraced,
        sunAperture->getArea(), sunPosition->irradiance.getValue());
    m_raysTracedTotal = completion.raysTracedTotal;
    const bool exportSucceeded = completion.exportSucceeded;
    m_scriptRunLastAccepted = completion.accepted;
    // On an interrupted/failed trace an append checkpoint is never accepted.
    // Partial disk output may exist and needs an explicit fresh-export decision.
    if (!completion.accepted)
        m_guiFileExportCheckpointValid = false;
    if (completion.accepted && m_photonsSettings &&
        m_photonsSettings->name == QStringLiteral("File")) {
        const QString folder = m_photonsSettings->parameters.value("ExportDirectory");
        const QString basename = m_photonsSettings->parameters.value("ExportFile", "PhotonMap");
        QMap<QString, QByteArray> digests;
        bool hasPhotonData = false;
        QString checkpointError;
        const bool captured = PhotonExportFileService::captureOutputCheckpoint(
            folder, basename, &digests, &hasPhotonData, &checkpointError);
        m_guiFileExportCheckpointValid = captured && hasPhotonData;
        if (m_guiFileExportCheckpointValid) {
            m_guiFileExportDigests = std::move(digests);
            m_guiFileExportDirectory = folder;
            m_guiFileExportBasename = basename;
        } else if (!captured) {
            QMessageBox::warning(this, "Tonatiuh",
                tr("The File export completed, but its output checkpoint could not "
                   "be verified; future appends are blocked.\n") + checkpointError);
        }
    }
    if (!traceCompleted)
        QMessageBox::warning(this, "Tonatiuh", execution.error);
    if (!exportSucceeded) {
        QMessageBox::warning(
            this,
            "Tonatiuh",
            "Photon export failed. Some photons were not written and remain buffered in memory. Check the output directory before starting a new export."
        );
    }
    if (history) {
        bool saved = false;
        if (!traceCompleted || a0Cancelled || tracingCancelledByExport || !exportSucceeded) {
            a0Error = "Tracing was cancelled or photon export failed; no ray history can be accepted.";
        } else {
            saved = history->write(historyFile, "native-gui", a0Inputs, &a0Error);
        }
        if (saved) {
            std::cout << "a0_native_gui_ray_history: " << historyFile.toStdString() << std::endl;
        } else {
            std::cerr << "a0_native_gui_ray_history_error: " << a0Error.toStdString() << std::endl;
            QMessageBox::warning(this, "Tonatiuh A0 diagnostic", a0Error);
        }
    }
    if (a0Signature) {
        bool saved = false;
        if (!traceCompleted || a0Cancelled || tracingCancelledByExport || !exportSucceeded) {
            a0Error = "Tracing was cancelled or photon export failed; "
                      "no scientific signature can be accepted.";
        } else {
            saved = a0Signature->write(a0OutputFile, "native-gui",
                                       a0Inputs, &a0Error);
        }
        if (saved) {
            std::cout << "a0_native_gui_signature: "
                      << a0OutputFile.toStdString() << std::endl;
        } else {
            std::cerr << "a0_native_gui_signature_error: "
                      << a0Error.toStdString() << std::endl;
            QMessageBox::warning(this, "Tonatiuh A0 diagnostic", a0Error);
        }
    }

    std::cout << "Elapsed time (Run): " << timer.elapsed() << std::endl;

    QString msg = QString("Timing: %1 s").arg(timer.elapsed()/1000., 0, 'f', 3);
    showInStatusBar(msg, 2000);
}

/*
 * Runs ray trace to calculate a flux distribution map in the surface of the node \a nodeURL related to the side \a surfaceSide.
 * The map will be calculated with the parameters \a nOfRays, \a heightDivisions and \a heightDivisions.
 * The results will save in a file \a directory \a QString fileName, the coordinates of the cells depending on the variable \a saveCoord.
 */
// Retained only for GUI C++ compatibility; scientific JS no longer calls this.
bool MainWindow::runScriptFluxAnalysisFromFacade(const ScriptFluxAnalysisRequest& request,
                                                 QString* error)
{
#if defined(TONATIUHPP_LIVE_SNAPSHOT) || defined(TONATIUHPP_EMBEDDED_FILAMENT)
    native_extraction::LiveSnapshotPause pause(this);
#endif
    TSceneKit* sceneKit = m_document ? m_document->getSceneKit() : nullptr;
    if (!sceneKit || !m_modelScene) {
        if (error) *error = "tn.RunFluxAnalysis: GUI scene is unavailable.";
        return false;
    }

    // Preserve the original script flux seed, grid, tracing and format policy.
    FluxAnalysis fa(sceneKit, m_modelScene, m_raysGridWidth, m_raysGridHeight,
                    resolvedGuiMasterSeed());
    if (!fa.run(request.surfaceURL, request.surfaceSide, request.rays,
                false, request.heightDivisions, request.widthDivisions)) {
        if (error) *error = "tn.RunFluxAnalysis: GUI flux tracing failed.";
        return false;
    }
    QString writeError;
    if (!fa.write(request.fileName, request.saveCoordinates, &writeError)) {
        if (error) *error = "tn.RunFluxAnalysis: " + writeError;
        return false;
    }
    if (error) error->clear();
    return true;
}

void MainWindow::RunFluxAnalysis(QString nodeURL, QString surfaceSide, uint nOfRays, int heightDivisions, int widthDivisions, QString fileName, bool saveCoords)
{
    ScriptFluxAnalysisRequest request;
    request.surfaceURL = nodeURL;
    request.surfaceSide = surfaceSide;
    request.rays = nOfRays;
    request.heightDivisions = heightDivisions;
    request.widthDivisions = widthDivisions;
    request.fileName = fileName;
    request.saveCoordinates = saveCoords;
    QString error;
    if (!runScriptFluxAnalysisFromFacade(request, &error))
        qWarning().noquote() << error;
}

/*!
 * Saves current tonatiuh model into \a fileName file.
 */
void MainWindow::fileSaveAs(QString fileName)
{
    fileName = projectSaveFileNameWithDefaultSuffix(fileName);
    if (fileName.isEmpty())
    {
        emit Abort(tr("SaveAs: There is no file defined."));
        return;
    }
    if (!isSupportedProjectSaveFileName(fileName))
    {
        emit Abort(tr("SaveAs: The file defined is not a supported Tonatiuh project file."));
        return;
    }
    fileSave(fileName);
}

/*!
 * Sets to export all surfaces photons.
 */
// Phase 3B2A. Preserve the current GUI exporter state machine while the
// nonvisual run/export backend remains an M3/M4 integration blocker.
// The GUI-only methods below are retained for interactive UI callers.
bool MainWindow::applyScriptPhotonExportChange(const ScriptPhotonExportChange& change,
                                               QString* error)
{
    using Kind = ScriptPhotonExportChange::Kind;
    if (error) error->clear();
    // The shared service retains the historical no-op semantics when no
    // photon settings exist. Buffer settings are independent of that state.
    if (!m_photonsSettings && change.kind != Kind::MapType &&
        change.kind != Kind::BufferSize && change.kind != Kind::BufferAppend)
        return true;

    if (change.kind == Kind::MapType &&
        !m_pluginManager->getExportMap().contains(change.name)) {
        if (error) *error = "tn.SetExportPhotonMapType: unknown photon exporter.";
        return false;
    }

    // A failed exporter with retained photons must never be reset merely to
    // change script settings. Check whether this operation is a true change
    // before invoking the legacy setter; all subsequent mutations are guarded.
    bool requiresReset = true;
    if (change.kind == Kind::BufferSize)
        requiresReset = m_photonBufferSize != change.count;
    else if (change.kind == Kind::BufferAppend)
        requiresReset = m_photonBufferAppend != change.flag;
    else if (m_photonsSettings) {
        switch (change.kind) {
        case Kind::AllSurfaces: requiresReset = !m_photonsSettings->surfaces.isEmpty(); break;
        case Kind::Coordinates: requiresReset = m_photonsSettings->saveCoordinates != change.flag ||
                m_photonsSettings->saveCoordinatesGlobal != change.aux; break;
        case Kind::SurfaceID: requiresReset = m_photonsSettings->saveSurfaceID != change.flag; break;
        case Kind::SurfaceSide: requiresReset = m_photonsSettings->saveSurfaceSide != change.flag; break;
        case Kind::MapType: requiresReset = m_photonsSettings->name != change.name; break;
        case Kind::PhotonsID: requiresReset = m_photonsSettings->savePhotonsID != change.flag; break;
        case Kind::Parameter: requiresReset = m_photonsSettings->parameters.value(change.name) != change.value; break;
        case Kind::AddSurface: break; // Always appends and resets exporter.
        case Kind::BufferSize: case Kind::BufferAppend: break;
        }
    }
    if (requiresReset && m_photonsBuffer && m_photonsBuffer->hasExportFailed() &&
        m_photonsBuffer->hasRetainedPhotons()) {
        if (error) *error = "tn.SetExport*: failed exporter retains unsaved photons; settings unchanged.";
        return false;
    }

    // MainWindow's normal Run() initializes these five flags when choosing
    // the default exporter. The historical MapType setter allocates an
    // uninitialized PhotonsSettings; do not read indeterminate booleans from
    // subsequent scripted flag setters. Match Run() defaults here.
    if (change.kind == Kind::MapType && !m_photonsSettings) {
        m_photonsSettings = new PhotonsSettings{};
        m_photonsSettings->name = "No export";
        m_photonsSettings->saveCoordinates = true;
        m_photonsSettings->saveCoordinatesGlobal = true;
        m_photonsSettings->saveSurfaceID = true;
        m_photonsSettings->saveSurfaceSide = true;
        m_photonsSettings->savePhotonsID = true;
    }
    const int previousSurfaceCount = m_photonsSettings
        ? m_photonsSettings->surfaces.size() : 0;
    switch (change.kind) {
    case Kind::AllSurfaces: SetExportAllPhotonMap(); break;
    case Kind::Coordinates: SetExportCoordinates(change.flag, change.aux); break;
    case Kind::SurfaceID: SetExportIntersectionSurface(change.flag); break;
    case Kind::SurfaceSide: SetExportIntersectionSurfaceSide(change.flag); break;
    case Kind::MapType: SetExportPhotonMapType(change.name); break;
    case Kind::PhotonsID: SetExportPreviousNextPhotonID(change.flag); break;
    case Kind::Parameter: SetExportTypeParameterValue(change.name, change.value); break;
    case Kind::AddSurface: AddExportSurfaceURL(change.name); break;
    case Kind::BufferSize: SetPhotonBufferSize(change.count); break;
    case Kind::BufferAppend: SetPhotonBufferAppend(change.flag); break;
    }

    // Verify postconditions, do not claim success on a silent legacy setter.
    bool accepted = false;
    switch (change.kind) {
    case Kind::AllSurfaces: accepted = m_photonsSettings && m_photonsSettings->surfaces.isEmpty(); break;
    case Kind::Coordinates: accepted = m_photonsSettings &&
        m_photonsSettings->saveCoordinates == change.flag &&
        m_photonsSettings->saveCoordinatesGlobal == change.aux; break;
    case Kind::SurfaceID: accepted = m_photonsSettings && m_photonsSettings->saveSurfaceID == change.flag; break;
    case Kind::SurfaceSide: accepted = m_photonsSettings && m_photonsSettings->saveSurfaceSide == change.flag; break;
    case Kind::MapType: accepted = m_photonsSettings && m_photonsSettings->name == change.name; break;
    case Kind::PhotonsID: accepted = m_photonsSettings && m_photonsSettings->savePhotonsID == change.flag; break;
    case Kind::Parameter: accepted = m_photonsSettings &&
        m_photonsSettings->parameters.value(change.name) == change.value; break;
    case Kind::AddSurface: accepted = m_photonsSettings &&
        m_photonsSettings->surfaces.size() == previousSurfaceCount + 1 &&
        m_photonsSettings->surfaces.last() == change.name; break;
    case Kind::BufferSize: accepted = m_photonBufferSize == change.count; break;
    case Kind::BufferAppend: accepted = m_photonBufferAppend == change.flag; break;
    }
    if (!accepted && error) *error = "tn.SetExport*: GUI exporter settings were not accepted.";
    return accepted;
}

void MainWindow::SetExportAllPhotonMap()
{
    if (!m_photonsSettings) return;
    if (m_photonsSettings->surfaces.empty())
        return;
    if (!ResetPhotonExporter())
        return;
    m_photonsSettings->surfaces.clear();
}

/*!
 * If \a enabled is true, sets to export photons coordinates. Otherwise, the photons will not be exported.
 * If \a global is true, the coordinates will be exported in global coordinate system. Otherwise, into local to surface.
 */
void MainWindow::SetExportCoordinates(bool enabled, bool global)
{
    if (!m_photonsSettings) return;
    if (m_photonsSettings->saveCoordinates == enabled && m_photonsSettings->saveCoordinatesGlobal == global)
        return;
    if (!ResetPhotonExporter())
        return;
    m_photonsSettings->saveCoordinates = enabled;
    m_photonsSettings->saveCoordinatesGlobal = global;
}

/*!
 * If \a enabled is true, sets to export intersection surface.
 * Otherwise, the intersection surface will not be exported.
 */
void MainWindow::SetExportIntersectionSurface(bool enabled)
{
    if (!m_photonsSettings) return;
    if (m_photonsSettings->saveSurfaceID == enabled)
        return;
    if (!ResetPhotonExporter())
        return;
    m_photonsSettings->saveSurfaceID = enabled;
}

/*!
 * If \a enabled is true, sets to export intersection surface side.
 * Otherwise, the intersection surface side will not be exported.
 */
void MainWindow::SetExportIntersectionSurfaceSide(bool enabled)
{
    if (!m_photonsSettings) return;
    if (m_photonsSettings->saveSurfaceSide == enabled)
        return;
    if (!ResetPhotonExporter())
        return;
    m_photonsSettings->saveSurfaceSide = enabled;
}

/*!
 * Sets the export photon mode type to \a exportModeType, for photon map.
 */
void MainWindow::SetExportPhotonMapType(QString name)
{
    QVector<PhotonsFactory*> factoryList = m_pluginManager->getExportFactories();
    if (factoryList.size() == 0) return;

    QVector<QString> exportPMModeNames;
    for (int i = 0; i < factoryList.size(); i++)
        exportPMModeNames << factoryList[i]->name();

    if (exportPMModeNames.indexOf(name) < 0)
    {
        emit Abort(tr("exportModeType: Defined export mode is not valid type."));
        return;
    }

    if (!m_photonsSettings)
        m_photonsSettings = new PhotonsSettings;

    if (m_photonsSettings->name == name)
        return;
    if (!ResetPhotonExporter())
        return;
    m_photonsSettings->name = name;
}

/*!
 * If \a enabled is true, sets to export for each photon the prevous and next photoan id.
 * Otherwise, this information will not be exported.
 */
void MainWindow::SetExportPreviousNextPhotonID(bool enabled)
{
    if (!m_photonsSettings) return;
    if (m_photonsSettings->savePhotonsID == enabled)
        return;
    if (!ResetPhotonExporter())
        return;
    m_photonsSettings->savePhotonsID = enabled;
}

/*!
 * Sets to selected export type parameter named \a parameterName the value \a parameterValue.
 */
void MainWindow::SetExportTypeParameterValue(QString name, QString value)
{
    if (!m_photonsSettings) return;
    if (m_photonsSettings->parameters.value(name) == value)
        return;
    if (!ResetPhotonExporter())
        return;
    m_photonsSettings->parameters.insert(name, value);
}

void MainWindow::SetPhotonBufferSize(uint size)
{
    if (m_photonBufferSize == size)
        return;
    if (!ResetPhotonExporter())
        return;
    m_photonBufferSize = size;
}

void MainWindow::SetPhotonBufferAppend(bool on)
{
    if (m_photonBufferAppend == on)
        return;
    if (!ResetPhotonExporter())
        return;
    m_photonBufferAppend = on;
}

/*!
 * Sets the ray casting surface grid elemets to \a widthDivisions x \a heightDivisions.
 */
void MainWindow::SetRaysGrid(int width, int height)
{
    m_raysGridWidth = width;
    m_raysGridHeight = height;
}

//Manipulators actions
void MainWindow::SoTransform_to_SoCenterballManip()
{
    if (!singleSelectedIndex().isValid()) return;
    //Transform to a SoCenterballManip manipulator
    QModelIndex currentIndex = singleSelectedIndex();

    InstanceNode* instanceNode = m_modelScene->getInstance(currentIndex);
    SoBaseKit* coinNode = static_cast<SoBaseKit*>(instanceNode->getNode() );
    SoTransform* transform = static_cast<SoTransform*>(coinNode->getPart("transform", false) );

    SoCenterballManip* manipulator = new SoCenterballManip;
    manipulator->rotation.setValue(transform->rotation.getValue());
    manipulator->translation.setValue(transform->translation.getValue());
    manipulator->scaleFactor.setValue(transform->scaleFactor.getValue());
    manipulator->scaleOrientation.setValue(transform->scaleOrientation.getValue());
    manipulator->center.setValue(transform->center.getValue());

    coinNode->setPart("transform", manipulator);
    ChangeSelection(currentIndex);

    SoDragger* dragger = manipulator->getDragger();
    dragger->addStartCallback (startManipulator, static_cast<void*>(this) );
    dragger->addFinishCallback(finishManipulator, static_cast<void*>(this) );

    setDocumentModified(true);
}

void MainWindow::SoTransform_to_SoJackManip()
{
    if (!singleSelectedIndex().isValid()) return;
    //Transform to a SoJackManip manipulator
    QModelIndex currentIndex = singleSelectedIndex();

    InstanceNode* instanceNode = m_modelScene->getInstance(currentIndex);
    SoBaseKit* coinNode = static_cast< SoBaseKit* >(instanceNode->getNode() );
    SoTransform* transform = static_cast< SoTransform* >(coinNode->getPart("transform", false) );

    SoJackManip* manipulator = new SoJackManip;
    manipulator->rotation.setValue(transform->rotation.getValue());
    manipulator->translation.setValue(transform->translation.getValue());
    manipulator->scaleFactor.setValue(transform->scaleFactor.getValue());
    manipulator->scaleOrientation.setValue(transform->scaleOrientation.getValue());
    manipulator->center.setValue(transform->center.getValue());

    coinNode->setPart("transform", manipulator);
    ChangeSelection(currentIndex);

    SoDragger* dragger = manipulator->getDragger();
    dragger->addStartCallback (startManipulator, static_cast< void*>(this) );
    dragger->addFinishCallback(finishManipulator, static_cast< void*>(this) );

    setDocumentModified(true);
}

void MainWindow::SoTransform_to_SoHandleBoxManip()
{
    if (!singleSelectedIndex().isValid()) return;
    //Transform to a SoHandleBoxManip manipulator
    QModelIndex currentIndex = singleSelectedIndex();

    InstanceNode* instanceNode = m_modelScene->getInstance(currentIndex);
    SoBaseKit* coinNode = static_cast< SoBaseKit* >(instanceNode->getNode() );
    SoTransform* transform = static_cast< SoTransform* >(coinNode->getPart("transform", false) );

    SoHandleBoxManip* manipulator = new SoHandleBoxManip;
    manipulator->rotation.setValue(transform->rotation.getValue());
    manipulator->translation.setValue(transform->translation.getValue());
    manipulator->scaleFactor.setValue(transform->scaleFactor.getValue());
    manipulator->scaleOrientation.setValue(transform->scaleOrientation.getValue());
    manipulator->center.setValue(transform->center.getValue());

    coinNode->setPart("transform", manipulator);
    ChangeSelection(currentIndex);

    SoDragger* dragger = manipulator->getDragger();
    dragger->addStartCallback (startManipulator, static_cast< void*>(this) );
    dragger->addFinishCallback(finishManipulator, static_cast< void*>(this) );

    setDocumentModified(true);
}

void MainWindow::SoTransform_to_SoTabBoxManip()
{
    if (!singleSelectedIndex().isValid()) return;
    //Transform to a SoTabBoxManip manipulator
    QModelIndex currentIndex = singleSelectedIndex();

    InstanceNode* instanceNode = m_modelScene->getInstance(currentIndex);
    SoBaseKit* coinNode = static_cast< SoBaseKit* >(instanceNode->getNode() );
    SoTransform* transform = static_cast< SoTransform* >(coinNode->getPart("transform", false) );

    SoTabBoxManip* manipulator = new SoTabBoxManip;
    manipulator->rotation.setValue(transform->rotation.getValue());
    manipulator->translation.setValue(transform->translation.getValue());
    manipulator->scaleFactor.setValue(transform->scaleFactor.getValue());
    manipulator->scaleOrientation.setValue(transform->scaleOrientation.getValue());
    manipulator->center.setValue(transform->center.getValue());

    coinNode->setPart("transform", manipulator);
    ChangeSelection(currentIndex);

    SoDragger* dragger = manipulator->getDragger();
    dragger->addStartCallback (startManipulator, static_cast< void*>(this) );
    dragger->addFinishCallback(finishManipulator, static_cast< void*>(this) );

    setDocumentModified(true);
}

void MainWindow::SoTransform_to_SoTrackballManip()
{
    if (!singleSelectedIndex().isValid()) return;
    //Transform to a SoTrackballManip manipulator
    QModelIndex currentIndex = singleSelectedIndex();

    InstanceNode* instanceNode = m_modelScene->getInstance(currentIndex);
    SoBaseKit* coinNode = static_cast< SoBaseKit* >(instanceNode->getNode() );
    SoTransform* transform = static_cast< SoTransform* >(coinNode->getPart("transform", false) );

    SoTrackballManip* manipulator = new SoTrackballManip;
    manipulator->rotation.setValue(transform->rotation.getValue());
    manipulator->translation.setValue(transform->translation.getValue());
    manipulator->scaleFactor.setValue(transform->scaleFactor.getValue());
    manipulator->scaleOrientation.setValue(transform->scaleOrientation.getValue());
    manipulator->center.setValue(transform->center.getValue());

    coinNode->setPart("transform", manipulator);
    ChangeSelection(currentIndex);

    SoDragger* dragger = manipulator->getDragger();
    dragger->addStartCallback (startManipulator, static_cast< void*>(this) );
    dragger->addFinishCallback(finishManipulator, static_cast< void*>(this) );

    setDocumentModified(true);
}

void MainWindow::SoTransform_to_SoTransformBoxManip()
{
    if (!singleSelectedIndex().isValid()) return;
    //Transform to a SoTransformBoxManip manipulator
    QModelIndex currentIndex = singleSelectedIndex();

    InstanceNode* instanceNode = m_modelScene->getInstance(currentIndex);
    SoBaseKit* coinNode = static_cast< SoBaseKit* >(instanceNode->getNode() );
    SoTransform* transform = static_cast< SoTransform* >(coinNode->getPart("transform", false) );

    SoTransformBoxManip* manipulator = new SoTransformBoxManip;
    manipulator->rotation.setValue(transform->rotation.getValue());
    manipulator->translation.setValue(transform->translation.getValue());
    manipulator->scaleFactor.setValue(transform->scaleFactor.getValue());
    manipulator->scaleOrientation.setValue(transform->scaleOrientation.getValue());
    manipulator->center.setValue(transform->center.getValue());

    coinNode->setPart("transform", manipulator);

    ChangeSelection(currentIndex);

    SoDragger* dragger = manipulator->getDragger();
    dragger->addStartCallback (startManipulator, static_cast< void*>(this) );
    dragger->addFinishCallback(finishManipulator, static_cast< void*>(this) );

    setDocumentModified(true);
}

void MainWindow::SoTransform_to_SoTransformerManip()
{
    if (!singleSelectedIndex().isValid()) return;
    //Transform to a SoTransformerManip manipulator
    QModelIndex currentIndex = singleSelectedIndex();

    InstanceNode* instanceNode = m_modelScene->getInstance(currentIndex);
    SoBaseKit* coinNode = static_cast< SoBaseKit* >(instanceNode->getNode() );
    SoTransform* transform = static_cast< SoTransform* >(coinNode->getPart("transform", false) );

    SoTransformerManip* manipulator = new SoTransformerManip;
    manipulator->rotation.setValue(transform->rotation.getValue());
    manipulator->translation.setValue(transform->translation.getValue());
    manipulator->scaleFactor.setValue(transform->scaleFactor.getValue());
    manipulator->scaleOrientation.setValue(transform->scaleOrientation.getValue());
    manipulator->center.setValue(transform->center.getValue());


    coinNode->setPart("transform", manipulator);
    ChangeSelection(currentIndex);

    SoDragger* dragger = manipulator->getDragger();
    dragger->addStartCallback (startManipulator, static_cast< void*>(this) );
    dragger->addFinishCallback(finishManipulator, static_cast< void*>(this) );

    setDocumentModified(true);
}

void MainWindow::SoManip_to_SoTransform()
{
    if (!singleSelectedIndex().isValid()) return;
    //Transform manipulator to a SoTransform
    QModelIndex currentIndex = singleSelectedIndex();

    InstanceNode* instanceNode = m_modelScene->getInstance(currentIndex);
    SoBaseKit* coinNode = static_cast< SoBaseKit* >(instanceNode->getNode() );
    SoTransformManip* manipulator = static_cast< SoTransformManip* >(coinNode->getPart("transform", false) );
    if (!manipulator) return;

    SoTransform* transform = new SoTransform;
    transform->rotation.setValue(manipulator->rotation.getValue());
    transform->translation.setValue(manipulator->translation.getValue());
    transform->scaleFactor.setValue(manipulator->scaleFactor.getValue());
    transform->scaleOrientation.setValue(manipulator->scaleOrientation.getValue());
    transform->center.setValue(manipulator->center.getValue());

    coinNode->setPart("transform", transform);
    ChangeSelection(currentIndex);

    setDocumentModified(true);
}

void MainWindow::ChangeSelection(const QModelIndex& index)
{
    if (ui->tabWidget->currentIndex() == 2) { // Layout
        ui->parametersTabs->setEnabled(!multipleSceneSelection());
        SoNode* node;
        if (!index.isValid())
            node = 0;
        else if (index == ui->sceneView->rootIndex())
            node = 0;
        else {
            InstanceNode* instance = m_modelScene->getInstance(index);
            node = instance ? instance->getNode() : nullptr;
        }
        ui->parametersTabs->setNode(node);
    } else if (ui->tabWidget->currentIndex() == 0) { // World
        ui->parametersTabs->setEnabled(true);
        treeWorldClicked(ui->treeWorldWidget->currentItem(), 0); // redo
    }
}

/*!
 * Creates a componet subtree from the \a pComponentFactory as current selected node child.
 *
 * If the current node is not a group type node, the component subtree will not be created.
 */
void MainWindow::CreateComponent(ComponentFactory* factory)
{
    QModelIndex index = singleSelectedIndex();
    if (!index.isValid()) return;

    SoNode* node = m_modelScene->getInstance(index)->getNode();
    if (!node->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId())) return;

    TSeparatorKit* nodeCreated = factory->create(m_pluginManager);
    if (!nodeCreated) return;
    nodeCreated->setName(factory->name().toLatin1().data());

    // cmd
    CmdInsertNode* cmd = new CmdInsertNode(nodeCreated, index);
    QString text = QString("Create Component: %1").arg(factory->name());
    cmd->setText(text);
    m_undoStack->push(cmd);

    UpdateLightSize();
    setDocumentModified(true);
}

/*!
 * Creates a shape node from the \a pShapeFactory as current selected node child.
 *
 * If the current node is not a surface type node, the shape node will not be created.
 */
void MainWindow::InsertShapeSurface(ShapeFactory* factory, int /*numberofParameters*/, QVector<QVariant> parametersList)
{
    const QModelIndex index = singleSelectedIndex();
    if (!index.isValid()) return;

    InstanceNode* instance = m_modelScene->getInstance(index);
    SoNode* node = instance->getNode();
    TShapeKit* kit = dynamic_cast<TShapeKit*>(node);
    if (!kit) return;

    /*ShapeRT* shape = */factory->create(parametersList);

//    CmdInsertSurface* cmd = new CmdInsertSurface(kit, shape);
//    m_undoStack->push(cmd);

//    UpdateLightSize();
    setDocumentModified(true);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (m_surfacePowerDialog && m_surfacePowerDialog->isBusy()) {
        event->ignore();
        return;
    }
    if (OkToContinue())
    {
        writeSettings();
        event->accept();
        qApp->quit(); // closes script windows
    }
    else
        event->ignore();
}

/*!
 * Receives mouse press event \a e, an sets as active 3D view the view that contains the mouse press position.
 */
//void MainWindow::mousePressEvent(QMouseEvent* e)
//{
//    QPoint pos = e->pos();
//    int x = pos.x();
//    int y = pos.y() - 64;

//    QSplitter* pSplitter = findChild<QSplitter*>("graphicSplitterV");
//    QRect mainViewRect = pSplitter->geometry();

//    if (mainViewRect.contains(x, y))
//    {
//        QSplitter* pvSplitter1 = findChild<QSplitter*>("graphicSplitterH1");
//        QSplitter* pvSplitter2 = findChild<QSplitter*>("graphicSplitterH1");
//        QRect vViewRect1 = pvSplitter1->geometry();
//        if (vViewRect1.contains(x,y))
//        {
//            QList<int> size(pvSplitter2->sizes());
//            if (x < size[0])
//                m_focusView = 0;
//            else
//                m_focusView = 1;
//        }
//        else
//        {
//            QList<int> size(pvSplitter1->sizes());
//            if (x < size[0])
//                m_focusView = 2;
//            else
//                m_focusView = 3;
//        }
//    }
//}

/*!
 * Set current document coin scene into Tonatiuh Models and views.
 */
void MainWindow::ChangeModelScene()
{
    m_graphicsRoot->setDocument(m_document);
    m_modelScene->setDocument(m_document);
    m_document->getSceneKit()->updateParents();
    m_graphicView[0]->setSceneGraph(m_graphicsRoot);

//    QModelIndex index = m_modelScene->indexFromUrl("//Layout");
//    ui->sceneView->setRootIndex(index);

//    InstanceNode* viewLayout = m_modelScene->getInstance(index);
//    InstanceNode* concentratorRoot = viewLayout->children[0];
//    m_modelSelection->setCurrentIndex(m_modelScene->indexFromUrl(concentratorRoot->getURL() ), QItemSelectionModel::ClearAndSelect);
}

/*!
 * Creates a export mode object form export mode settings.
 */
PhotonsAbstract* MainWindow::CreatePhotonMapExport() const
{
    PhotonsFactory* f = m_pluginManager->getExportMap().value(m_photonsSettings->name, 0);
    if (!f) return 0;
    PhotonsAbstract* photonExport = f->create(0);
    if (!photonExport) return 0;

    photonExport->setSceneModel(*m_modelScene);
    photonExport->setPhotonSettings(m_photonsSettings);
    return photonExport;
}

bool MainWindow::ResetPhotonExporter()
{
    if (!m_photonsBuffer)
        return true;

    if (m_photonsBuffer->hasExportFailed() && m_photonsBuffer->hasRetainedPhotons()) {
        QString message = tr("The photon export buffer cannot be reset because a failed export still has unsaved photons buffered. Check the output directory and resolve the export failure before changing export settings or starting a new non-append export.");
        showWarning(message);
        emit Abort(message);
        return false;
    }

    delete m_photonsBuffer;
    m_photonsBuffer = 0;
    m_guiPhotonExporter.reset();
    m_raysTracedTotal = 0;
    m_guiFileExportCheckpointValid = false;
    m_guiFileExportDigests.clear();
    m_guiFileExportDirectory.clear();
    m_guiFileExportBasename.clear();
    return true;
}

/*!
 * Returns \a true if the application is ready to start with other model. Otherwise,
 * returns \a false.
 */
bool MainWindow::OkToContinue()
{
    if (!m_document->isModified())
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

/*!
 * Creates a new \a type paste command. The clipboard node is inserted as \a nodeIndex node
 * child.
 *
 * Returns \a true if the node was successfully pasted, otherwise returns \a false.
 */
bool MainWindow::Paste(QModelIndex index, bool isShared)
{
    if (!index.isValid()) return false;
    if (!m_clipboardNodes) return false;

    InstanceNode* instance = m_modelScene->getInstance(index);
    SoNode* node = instance->getNode();

    if (!node->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId()))
        return false;
//    if (node->getTypeId().isDerivedFrom(TShapeKit::getClassTypeId()) &&
//         m_coinNode_Buffer->getTypeId().isDerivedFrom(SoBaseKit::getClassTypeId()))
//        return false;

    if (instance->getNode() == m_clipboardNodes) return false;

    while (instance->getParent()) {
        if (instance->getParent()->getNode() == m_clipboardNodes) return false;
        instance = instance->getParent();
    }

    CmdPaste* cmd = new CmdPaste(isShared, index, m_clipboardNodes, m_modelScene);
    m_undoStack->push(cmd);

    UpdateLightSize();
    setDocumentModified(true);
    return true;
}

void MainWindow::readSettings()
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");

    // Validate the legacy saved client rectangle before applying the
    // maximized state. Never restore minimized or active/focus flags.
    const QRect rect = settings.value("windowGeometry", QRect(200, 200, 400, 400)).toRect();
    setGeometry(visibleStartupGeometry(rect));
    if (settings.value("windowMaximized", true).toBool())
        setWindowState(Qt::WindowMaximized);
    else
        setWindowState(Qt::WindowNoState);

    // recent files
    for (int n = 0; n < m_filesRecentMax; ++n) {
        QAction* a = new QAction;
        connect(
            a, SIGNAL(triggered()),
            this, SLOT(fileOpenRecent())
        );
        ui->menuFileRecent->addAction(a);
    }
    m_filesRecent = settings.value("recentFiles").toStringList();
    updateRecentFiles();
}

void MainWindow::writeSettings()
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");

    // Preserve the normal rectangle even when closing a maximized window.
    const QRect normal = normalGeometry();
    settings.setValue("windowGeometry", normal.isValid() ? normal : geometry());

    Qt::WindowStates ws = windowState();
    settings.setValue("windowNoState", ws.testFlag(Qt::WindowNoState));
//    settings.setValue("windowMinimized", ws.testFlag(Qt::WindowMinimized));
    settings.setValue("windowMaximized", ws.testFlag(Qt::WindowMaximized));
//    settings.setValue("windowFullScreen", ws.testFlag(Qt::WindowFullScreen));
    settings.setValue("windowActive", ws.testFlag(Qt::WindowActive));

    settings.setValue("recentFiles", m_filesRecent);
}

/*!
 * Updates the recently opened files actions list.
 */
void MainWindow::updateRecentFiles()
{
    QMutableStringListIterator iterator(m_filesRecent);
    while (iterator.hasNext())
        if (!QFile::exists(iterator.next()))
            iterator.remove();

    QIcon icon(":/images/about/Tonatiuh.ico");
    QList<QAction*> actions = ui->menuFileRecent->actions();
    for (int n = 0; n < m_filesRecentMax; ++n) {
        if (n < m_filesRecent.count()) {
            QString path = m_filesRecent[n];
            QString name = QFileInfo(path).fileName();
            QString text = tr("%2 \t&%1").arg(n + 1).arg(name);
//            QString text = tr("%1").arg(name);
            actions[n]->setText(text);
            actions[n]->setToolTip(path); // if enabled in menu
            actions[n]->setStatusTip(path);
            actions[n]->setData(path);
            actions[n]->setIcon(icon);
            actions[n]->setVisible(true);
        } else
            actions[n]->setVisible(false);
    }
}

/*!
 * Checks whether a ray tracing can be started with the current light and model.
 */
bool MainWindow::ReadyForRaytracing(InstanceNode*& instanceLayout,
                                    InstanceNode* instanceSun,
                                    AirTransmission*& air)
{
    TSceneKit* sceneKit = m_document->getSceneKit();
    if (!sceneKit) return false;

    InstanceNode* instanceScene = m_modelScene->getInstance(QModelIndex());
    if (!instanceScene) return false;

    instanceLayout = instanceScene->childAt(0);
    if (!instanceLayout) return false;

    SunKit* sunKit = (SunKit*) sceneKit->getPart("world.sun", false);
    instanceSun->setNode(sunKit);
    instanceSun->setTransform(tgf::makeTransform(sunKit->m_transform));

    air = (AirTransmission*) sceneKit->getPart("world.air.transmission", false);

    if (!m_photonBufferAppend)
    {
        if (!ResetPhotonExporter())
            return false;
    }

    if (!m_photonsBuffer)
    {
        m_photonsBuffer = new PhotonsBuffer(m_photonBufferSize, m_photonBufferSize);
        m_raysTracedTotal = 0;
    }

    return true;
}

/*!
 * Returns \a true if the tonatiuh model is correctly saved into the the given \a fileName. Otherwise, returns \a false.
 *
 * \sa Save, SaveAs.
 */
bool MainWindow::fileSave(const QString& fileName)
{
    const QString saveFileName = projectSaveFileNameWithDefaultSuffix(fileName);
    if (!isSupportedProjectSaveFileName(saveFileName)) {
        showWarning(tr("Unsupported save file extension:\n%1").arg(saveFileName));
        showInStatusBar("Saving canceled");
        return false;
    }

    if (!m_document->WriteFile(saveFileName))
    {
        showInStatusBar("Saving canceled");
        return false;
    }

    SetCurrentFile(saveFileName);
    showInStatusBar("File saved");
    return true;
}

/*!
 * Sets \a fileName files as current file.
 */
void MainWindow::SetCurrentFile(const QString& filePath)
{
    m_fileName = filePath;
    setDocumentModified(false);

    QString title = "Untitled";
    if (!m_fileName.isEmpty())
    {
        title = QFileInfo(filePath).fileName();
        m_filesRecent.removeAll(m_fileName);
        m_filesRecent.prepend(m_fileName);
        updateRecentFiles();
    }

    setWindowTitle(tr("%1[*] - Tonatiuh").arg(title));
}

/*!
 * Shows the rays and photons stored at the photon map in the 3D view.
 */
void MainWindow::ShowRaysIn3DView()
{
//    if (true || ui->actionViewRays->isChecked() || ui->actionViewPhotons->isChecked())
//    {
        trf::DrawRays(m_graphicsRoot->rays(), *m_photonsBuffer, m_raysScreen);
        m_graphicView[0]->showRays();
//        m_graphicsRoot->showRays(ui->actionViewRays->isChecked());
//        m_graphicsRoot->showPhotons(ui->actionViewPhotons->isChecked());
//    } else {
//        m_graphicsRoot->rays()->removeAllChildren();
//    }
}

/*!
 * Returns to the start origin state and starts with a new model defined in \a fileName.
 * If the file name is not defined, it starts with an empty scene.
 */
bool MainWindow::openFileProject(const QString& fileName)
{
    if (m_surfacePowerDialog && m_surfacePowerDialog->isBusy())
        return false;
//    InstanceNode* sceneInstance = m_modelScene->getInstance(ui->sceneView->rootIndex() );

//    InstanceNode* concentratorRoot = sceneInstance->children[sceneInstance->children.size() - 1];
//    m_modelSelection->setCurrentIndex(m_modelScene->indexFromUrl(concentratorRoot->getURL() ), QItemSelectionModel::ClearAndSelect);

//    ui->actionViewRays->setEnabled(false);
//    ui->actionViewRays->setChecked(false);

    Document* loadedDocument = 0;
    QStringList previousProjectSearchPaths = QDir::searchPaths("project");
    if (!fileName.isEmpty()) {
        TonatiuhCore::setProjectSearchPaths(fileName);
        loadedDocument = new Document;
        connect(
            loadedDocument, SIGNAL(Warning(QString)),
            this, SLOT(showWarning(QString))
        );
        if (!loadedDocument->ReadFile(fileName)) {
            QDir::setSearchPaths("project", previousProjectSearchPaths);
            delete loadedDocument;
            showInStatusBar("Open canceled");
            return false;
        }
    }

    // A different document must not inherit the previous experiment's
    // selected occurrence URLs. Only do this after successful file loading.
    delete m_surfacePowerDialog;
    m_surfacePowerDialog = nullptr;
    m_modelSelection->clear();
    m_undoStack->clear();
    m_modelScene->clear();
    m_graphicsRoot->removeScene();
    ui->parametersTabs->setNode(0);

    Document* previousDocument = m_document;
    if (loadedDocument) {
        m_document = loadedDocument;
        showInStatusBar("File loaded");
        SetCurrentFile(fileName);
    }
    else
    {
        m_document->New();
        showInStatusBar("New file");
        SetCurrentFile("");
    }

    ChangeModelScene();
    if (loadedDocument)
        delete previousDocument;

    if (fileName.isEmpty()) {
        m_graphicView[0]->onViewHome();
    }
    ui->sceneView->expandToDepth(1);


    m_graphicsRoot->deselectAll();
    m_graphicView[0]->render();
    m_document->getSceneKit()->updateTrackers(); //todo

//    Select("//Node"); // ?
//    on_actionViewAll_triggered(); // discard sun

//    GridNode* node = (GridNode*) m_document->getSceneKit()->getPart("world.terrain.grid", true);
//    if (node) ui->actionViewGrid->setChecked(node->show.getValue());
    return true;
}

void MainWindow::setDocumentModified(bool value)
{
    m_document->setModified(value);
    setWindowModified(value);
    if (m_surfacePowerDialog && m_surfacePowerDialog->isVisible() &&
        !m_surfacePowerDialog->isBusy())
        m_surfacePowerDialog->refreshSceneInformation();
}

/*!
 * Computes the new light size to the scene current dimensions.
 */
void MainWindow::UpdateLightSize()
{
    TONATIUHPP_CONSTRUCTION_SCOPE(timing, "gui_light_preview_update");
    TSceneKit* sceneKit = m_document->getSceneKit();
    SunKit* sunKit = (SunKit*) sceneKit->getPart("world.sun", false);
    if (!sunKit) return;

    // GUI preview also uses the authoritative optical bounds. Rebuild the
    // temporary tree so scene edits cannot leave these bounds stale.
    SceneInstanceTree sceneTree = SceneInstanceBuilder::build(sceneKit);
    if (!sceneTree.layoutRoot) return;
    TONATIUHPP_CONSTRUCTION_SCOPE(boundsTiming, "gui_instance_bounds_update");
    sceneTree.layoutRoot->updateTree(Transform::Identity);
    TONATIUHPP_CONSTRUCTION_END(boundsTiming);
    const Box3D& box = sceneTree.layoutRoot->getBox();
    if (!box.isValid()) return;
    TONATIUHPP_CONSTRUCTION_SCOPE(sunTiming, "gui_sun_preview_box");
    sunKit->setBox(box);
    TONATIUHPP_CONSTRUCTION_END(sunTiming);
    TONATIUHPP_CONSTRUCTION_SCOPE(notifyTiming, "gui_light_model_notification");
    m_modelScene->UpdateSceneModel();
    TONATIUHPP_CONSTRUCTION_END(notifyTiming);
}
#include <QMimeData>

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    if (event->mimeData()->urls().isEmpty()) {
        event->ignore();
        return;
    }

    QString url = event->mimeData()->urls()[0].toLocalFile();
    if (url.isEmpty()) {
        event->ignore();
        return;
    }

    if (!OkToContinue()) {
        event->ignore();
        return;
    }

    fileOpen(url);
    event->acceptProposedAction();
}

bool MainWindow::setScriptFieldValue(SoNode* node, const QString& field,
                                     const QString& value, QString* error)
{
    // Resolution and field selection were already validated by the widget-free
    // ScriptSceneServices. Here we preserve GUI undo/document modification.
    if (!node || !m_undoStack || !node->getField(field.toLatin1().constData())) {
        if (error) *error = "tn.SetValue: GUI field editor is unavailable.";
        return false;
    }
    setFieldText(node, field, value);
    if (error) error->clear();
    return true;
}

std::uint64_t MainWindow::scriptFluxLegacySeed() const
{
    // Preserve the script FluxAnalysis automatic seed policy exactly:
    // MainWindow::runScriptFluxAnalysisFromFacade used this generator
    // even when the separate GUI Run seed setting was fixed.
    return resolvedGuiMasterSeed();
}

std::uint64_t MainWindow::scriptRunMasterSeed() const
{
    // GUI Run uses this same fixed-or-automatic choice. In contrast, the
    // historical seven-argument FluxAnalysis intentionally always auto-seeds.
    return GuiTraceSeed::resolve(
        m_fixedGuiMasterSeed, resolvedGuiMasterSeed);
}

ScriptPhotonExportState MainWindow::scriptPhotonExportSnapshot() const
{
    // Map the interactive GUI's effective exporter state to an immutable
    // shared-script request, without borrowing GUI-owned PhotonsSettings.
    ScriptPhotonExportState state;
    state.bufferSize = static_cast<uint>(m_photonBufferSize);
    state.bufferAppend = m_photonBufferAppend;
    if (!m_photonsSettings)
        return state;
    state.settingsPresent = true;
    state.exporterName = m_photonsSettings->name;
    state.saveCoordinates = m_photonsSettings->saveCoordinates;
    state.saveCoordinatesGlobal = m_photonsSettings->saveCoordinatesGlobal;
    state.saveSurfaceID = m_photonsSettings->saveSurfaceID;
    state.saveSurfaceSide = m_photonsSettings->saveSurfaceSide;
    state.savePhotonsID = m_photonsSettings->savePhotonsID;
    state.surfaces = m_photonsSettings->surfaces;
    state.parameters = m_photonsSettings->parameters;
    return state;
}

SimulationConfig MainWindow::scriptInterceptionConfiguration(ulong rays) const
{
    SimulationConfig configuration;
    configuration.rays = rays;
    configuration.masterSeed = GuiTraceSeed::resolve(
        m_fixedGuiMasterSeed, resolvedGuiMasterSeed);
    configuration.sunWidthDivisions = m_raysGridWidth;
    configuration.sunHeightDivisions = m_raysGridHeight;
    return configuration;
}

bool MainWindow::displayScriptInterceptionRays(const QString& surface, uint rays,
                                                std::uint64_t seed, QString* error)
{
#if defined(TONATIUHPP_LIVE_SNAPSHOT) || defined(TONATIUHPP_EMBEDDED_FILAMENT)
    native_extraction::LiveSnapshotPause pause(this);
#endif
    // Explicit presentation-only exception for the historical show=true call.
    // The scientific return value is always obtained from the shared service.
    // FluxAnalysis remains only to provide its existing photon-ray visualization
    // until M4 decouples recording/presentation from the legacy GUI analysis.
    if (!m_document || !m_modelScene || !m_graphicsRoot) {
        if (error) *error = "GUI scene/view unavailable for ray display.";
        return false;
    }
    FluxAnalysis fa(m_document->getSceneKit(), m_modelScene,
                    m_raysGridWidth, m_raysGridHeight, seed);
    if (!fa.run(surface, "front", rays, false, 5, 5, true)
        || !fa.getPhotonsBuffer()) {
        if (error) *error = "GUI interception ray visualization failed.";
        return false;
    }
    trf::DrawRays(m_graphicsRoot->rays(), *fa.getPhotonsBuffer(), m_raysScreen);
    m_graphicsRoot->showRays(true);
    if (error) error->clear();
    return true;
}

double findInterception(QString surface, uint rays, MainWindow* mw)
{
#if defined(TONATIUHPP_LIVE_SNAPSHOT) || defined(TONATIUHPP_EMBEDDED_FILAMENT)
    native_extraction::LiveSnapshotPause pause(mw);
#endif
    const std::uint64_t interceptionSeed = GuiTraceSeed::resolve(
        mw->m_fixedGuiMasterSeed, resolvedGuiMasterSeed);
    FluxAnalysis fa(mw->m_document->getSceneKit(), mw->m_modelScene, mw->m_raysGridWidth, mw->m_raysGridHeight, interceptionSeed);
    fa.run(surface, "front", rays, false, 5, 5, true);
    return fa.powerTotal();
}

//#include "widgets/HelpDialog.h"
#include <QDesktopServices>
void MainWindow::on_actionHelpDocumentation_triggered()
{
    const QString indexFile = TonatiuhppAppDataPaths::findDataFile(
        QStringLiteral("help/html/index.html"));
    if (indexFile.isEmpty()) {
        QMessageBox::warning(this, tr("Documentation not found"),
            tr("The Tonatiuh++ HTML documentation could not be found.\n\n"
               "For a source checkout, run 'py scripts/build_runtime_help.py' "
               "from the repository root. For an installed application, "
               "check that help/html/index.html was packaged."));
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(indexFile))) {
        QMessageBox::warning(this, tr("Cannot open documentation"),
            tr("Could not open the local documentation in a browser:\n%1")
                .arg(indexFile));
    }
}

void MainWindow::on_actionSunPosition_triggered()
{
    SunCalculatorDialog dialog(this);
//    connect(
//        &dialog, SIGNAL(changeSunLight(double, double)),
//        this, SLOT(setAzEl(double, double))
//    );
    dialog.exec();
}

void MainWindow::on_action_Updates_triggered()
{
    UpdateDialog dialog(m_updateService, this);
    if (dialog.exec() != QDialog::Accepted || !dialog.updateRequested())
        return;

    if (!m_updateService || !m_updateService->updateAvailable()) {
        QMessageBox::information(this, "Tonatiuh++ Updates", "No update is ready to install.");
        return;
    }

    QMessageBox confirm(this);
    confirm.setWindowTitle("Tonatiuh++ Updates");
    confirm.setIcon(QMessageBox::Information);
    confirm.setText("Start the Tonatiuh++ MaintenanceTool now?");
    confirm.setInformativeText(
        "Tonatiuh++ will close before the updater starts so installed files can be replaced safely.\n\n"
        "Automatic restart is not enabled yet. Please restart Tonatiuh++ manually after the update completes."
    );
    QPushButton* startButton = confirm.addButton("Start MaintenanceTool", QMessageBox::AcceptRole);
    confirm.addButton("Cancel", QMessageBox::RejectRole);
    confirm.setDefaultButton(startButton);
    confirm.exec();
    if (confirm.clickedButton() != startButton)
        return;

    if (!OkToContinue())
        return;

    QString errorMessage;
    if (!m_updateService->startUpdater(&errorMessage)) {
        QMessageBox::warning(
            this,
            "Tonatiuh++ Updates",
            errorMessage.isEmpty() ? "Could not start the MaintenanceTool." : errorMessage
        );
        return;
    }

    writeSettings();
    qApp->quit();
}

void MainWindow::onUpdateStatusChanged()
{
    updateUpdatesAction();

    if (!m_updateService)
        return;

    if (m_updateService->status() == IfwUpdateService::UpdateAvailable) {
        showInStatusBar("Tonatiuh++ updates are available.", 8000);
    } else if (m_updateService->status() == IfwUpdateService::MaintenanceToolMissing) {
        showInStatusBar("Update checks require an installer-based Tonatiuh++ installation.", 8000);
    } else if (m_updateService->status() == IfwUpdateService::CheckFailed) {
        showInStatusBar("Tonatiuh++ update check failed. Open Help > Updates for details.", 8000);
    }
}

void MainWindow::updateUpdatesAction()
{
    if (!m_updateService) {
        ui->action_Updates->setText("&Updates...");
        ui->action_Updates->setStatusTip("Check for Tonatiuh++ updates");
        return;
    }

    switch (m_updateService->status()) {
    case IfwUpdateService::Checking:
        ui->action_Updates->setText("&Updates... (Checking)");
        ui->action_Updates->setStatusTip("Checking for Tonatiuh++ updates");
        break;
    case IfwUpdateService::UpdateAvailable:
        ui->action_Updates->setText("&Updates... (Available)");
        ui->action_Updates->setStatusTip("Tonatiuh++ updates are available");
        break;
    case IfwUpdateService::UpToDate:
        ui->action_Updates->setText("&Updates...");
        ui->action_Updates->setStatusTip("Tonatiuh++ is up to date");
        break;
    case IfwUpdateService::MaintenanceToolMissing:
        ui->action_Updates->setText("&Updates...");
        ui->action_Updates->setStatusTip("MaintenanceTool was not found for this installation");
        break;
    case IfwUpdateService::CheckFailed:
        ui->action_Updates->setText("&Updates...");
        ui->action_Updates->setStatusTip("The update check failed");
        break;
    case IfwUpdateService::Idle:
    default:
        ui->action_Updates->setText("&Updates...");
        ui->action_Updates->setStatusTip("Check for Tonatiuh++ updates");
        break;
    }
}
