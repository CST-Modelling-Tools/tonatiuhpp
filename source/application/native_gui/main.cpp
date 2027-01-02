#include "NativePresentation.h"
#include "ComponentDialog.h"
#include "main/CustomSplashScreen.h"
#include <QPixmap>
#include "FluxDialog.h"
#include "PowerDialog.h"
#include "WorldDialogs.h"
#include "SceneSelection.h"
#include "libraries/geometry/ProfileGeometry.h"
#include "ScriptEditorDialog.h"
#include "run/SurfacePowerResultsModel.h"
#include "NativeRayTracingDialog.h"
#include "run/GuiTraceSeed.h"
#include <QProgressDialog>
#include <QTableView>
#include <QAbstractItemView>
#include <QClipboard>
#include <QJsonArray>
#include <QSettings>
#include <QSet>
#include <QHash>
#include <QItemSelectionModel>
#include <QTabWidget>
#include <QScreen>
#include <QScrollBar>
#include <QTreeWidgetItemIterator>
#include <QListWidget>
#include <QHeaderView>
#include <QToolButton>
#include <QHBoxLayout>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QDateTimeEdit>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QRegularExpression>
#include "libraries/sun/sunpos.h"
#undef rad
#include <QDialog>
#include <algorithm>
#include <deque>
#include <cstdlib>
#include <utility>
#include <functional>
#include <limits>
#include <cmath>
#include "BridgeCamera.h"
#include "embedded/Navigation.h"
#include <QLineEdit>
#include <QColorDialog>
#include <QProcess>
#include <QPointer>
#include <QDockWidget>
#include <QSignalBlocker>
#include <QDateTime>
#include "core/SurfacePowerFiles.h"
#include "core/NativeScientificSession.h"
#include "core/ApplicationDataPaths.h"
#include "desktop/DesktopFileOpenRequests.h"
#include "widgets/AboutDialog.h"
#include "updater/IfwUpdateService.h"
#include "updater/UpdateDialog.h"
#include <QDesktopServices>
#include <QUrl>
#include <QApplication>
#include <QAction>
#include <QIcon>
#include <QKeySequence>
#include <QKeyEvent>
#include <QCursor>
#include <QLabel>
#include <QMenu>
#include <QStyle>
#include <QShortcut>
#include <QActionGroup>
#include <QPushButton>
#include <QToolBar>
#include <QVBoxLayout>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLibrary>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPlatformSurfaceEvent>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QTreeWidget>
#include <QVariant>
#include <QWindow>

namespace {
class DesktopApplication final : public QApplication
{
public:
    DesktopApplication(int& argc, char** argv) : QApplication(argc, argv) {}

    QStringList takeFileOpenRequests() { return m_requests.takePending(); }

    void openIndependentDocuments(const QStringList& files)
    {
        for (const QString& file : files) {
            // A Finder open during processEvents() in a running trace or
            // script must not replace the live scene. Match Windows/Linux
            // shell opening: start an independent GUI with a positional file.
            if (!QProcess::startDetached(applicationFilePath(), QStringList{file}))
                qWarning("Cannot start Tonatiuh++ to open %s", qPrintable(file));
        }
    }

    void enableDesktopFileOpening()
    {
        m_ready = true;
        scheduleFileOpenDispatch();
    }


protected:
    bool event(QEvent* event) override
    {
        if (event->type() == QEvent::FileOpen &&
            m_requests.enqueue(*static_cast<QFileOpenEvent*>(event))) {
            if (m_ready)
                scheduleFileOpenDispatch();
            event->accept();
            return true;
        }
        return QApplication::event(event);
    }

private:
    void scheduleFileOpenDispatch()
    {
        if (m_dispatchScheduled)
            return;
        m_dispatchScheduled = true;
        QTimer::singleShot(0, this, &DesktopApplication::dispatchFileOpenRequests);
    }

    void dispatchFileOpenRequests()
    {
        m_dispatchScheduled = false;
        openIndependentDocuments(takeFileOpenRequests());
    }

    DesktopFileOpenRequests m_requests;
    bool m_ready = false;
    bool m_dispatchScheduled = false;
};

using namespace visualization;
// Rendering-only bounded sample of actual propagated rays. Only the first
// worker chunk records histories; no scientific coordinates are recomputed
// except the already sampled air-absorption endpoint.
struct DisplayHistory {
    explicit DisplayHistory(int limit): rayLimit(static_cast<std::uint64_t>(limit)) {}
    std::uint64_t rayLimit;
    std::vector<TppOverlayPoint> points;
    std::vector<uint32_t> lengths;
    void append(const vec3d& p) { points.push_back({p.x,p.y,p.z}); }
    void add(const ScientificRayHistory& h) {
        if (h.rayIndex>=rayLimit || points.size()+h.steps.size()+2>65536) return;
        const auto start=points.size();
        append(h.sunOrigin);
        for (const auto& step:h.steps) append(step.position);
        if (h.termination==RayHistoryTermination::Air)
            append(h.terminalOrigin+h.terminalDirection*h.terminalDistance);
        lengths.push_back(uint32_t(points.size()-start));
    }
};
struct CaptureDisplayHistory {
    std::shared_ptr<DisplayHistory> sample;
    void operator()(const ScientificRayHistory& h) const { sample->add(h); }
};
class NativeWindow;
class SceneTree final : public QTreeWidget {
public:
    SceneTree(NativeWindow* owner,QWidget* parent):QTreeWidget(parent),owner_(owner) {
        setDragEnabled(true); setAcceptDrops(true); setDropIndicatorShown(true);
        setDragDropMode(QAbstractItemView::InternalMove);
    }
protected:
    void dropEvent(QDropEvent* event) override;
private:
    static std::size_t occurrenceId(QTreeWidgetItem* item) { return std::size_t(item->data(0,Qt::UserRole).toULongLong()); }
    NativeWindow* owner_;
};
class ViewportWindow final : public QWindow
{
public:
    explicit ViewportWindow(NativeWindow* owner): owner_(owner) {}
    void detach() { owner_=nullptr; }
protected:
    bool event(QEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
private:
    void cancelGesture();
    NativeWindow* owner_;
    QPointF start_;
    Qt::MouseButton button_=Qt::NoButton;
    Qt::KeyboardModifiers modifiers_=Qt::NoModifier;
    bool dragging_=false;
};
class NativeWindow final : public QMainWindow
{
    struct HistoryRevision { QByteArray bytes; QString operation; };
public:
    NativeWindow()
    {
        resize(1280,800);
        QSettings settings("Tonatiuh++","NativeGUI");
        if (!restoreGeometry(settings.value("nativeWindow/geometry").toByteArray())) {
            if (const auto* target=screen()) {
                const auto area=target->availableGeometry();
                resize(size().boundedTo(area.size()));
                move(area.center()-rect().center());
            }
        }
    }
    void initializeWindow()
    {
        setAcceptDrops(true);
        auto* splitter=new QSplitter(this); split_=splitter;
        window_=new ViewportWindow(this);
        splitter->addWidget(QWidget::createWindowContainer(window_,splitter));
        auto* inspector=new QSplitter(Qt::Vertical,splitter); inspector_=inspector;
        auto* tabs=new QTabWidget(inspector); tabs_=tabs;
        auto* scenePage=new QWidget(tabs);
        auto* sceneLayout=new QVBoxLayout(scenePage); sceneLayout->setContentsMargins(2,2,2,2);
        search_=new QLineEdit(scenePage); search_->setPlaceholderText("Search scene");
        auto* sceneTools=new QHBoxLayout;
        sceneTools->setSpacing(2);
        addSceneTool(sceneTools,"Insert group",":/images/scene/nodeGroup.png",&NativeWindow::insertGroup);
        addSceneTool(sceneTools,"Insert surface",":/images/scene/nodeShape.png",&NativeWindow::insertSurface);
        addSceneTool(sceneTools,"Insert tracker",":/images/scene/nodeTracker.png",&NativeWindow::insertTracker);
        addSceneTool(sceneTools,"Import component",":/images/scene/nodeImport.png",&NativeWindow::importComponent);
        addSceneTool(sceneTools,"Export component",":/images/scene/nodeExport.png",&NativeWindow::exportComponent);
        sceneTools->addWidget(search_,1);
        sceneLayout->addLayout(sceneTools);
        tree_=new SceneTree(this,scenePage); sceneLayout->addWidget(tree_);
        tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        tree_->setSelectionBehavior(QAbstractItemView::SelectRows);
        auto* worldPage=new QWidget(tabs);
        auto* worldLayout=new QVBoxLayout(worldPage); worldLayout->setContentsMargins(3,3,3,3);
        worldList_=new QListWidget(worldPage);
        const QStringList worldNames={"Location","Sun and sunshape","Air","Terrain","Camera"};
        const QStringList worldIcons={"nodeLocation","nodeSun","nodeAir","nodeTerrain","nodeCamera"};
        for (qsizetype k=0;k<worldNames.size();++k)
            worldList_->addItem(new QListWidgetItem(QIcon(":/images/scene/"+worldIcons[k]+".png"),worldNames[k]));
        worldList_->setCurrentRow(0);
        worldLayout->addWidget(worldList_);
        auto* worldEdit=new QPushButton("Edit world properties...",worldPage);
        worldLayout->addWidget(worldEdit);
        resources_=new QTreeWidget(tabs); resources_->setHeaderLabels({"Geometry","Occurrences"});
        resources_->setRootIsDecorated(false);
        tabs->addTab(worldPage,"World"); tabs->addTab(resources_,"Resources"); tabs->addTab(scenePage,"Scene"); tabs->setCurrentWidget(scenePage);
        connect(tabs,&QTabWidget::currentChanged,this,&NativeWindow::refreshProperties);
        connect(worldList_,&QListWidget::currentRowChanged,this,&NativeWindow::refreshProperties);
        connect(worldList_,&QListWidget::itemActivated,this,&NativeWindow::editWorldSelection);
        connect(worldEdit,&QPushButton::clicked,this,&NativeWindow::editWorldSelection);
        connect(search_,&QLineEdit::textChanged,this,&NativeWindow::queueSearch);
        searchTimer_.setSingleShot(true); searchTimer_.setInterval(160);
        connect(&searchTimer_,&QTimer::timeout,this,&NativeWindow::filterScene);
        tree_->setEditTriggers(QAbstractItemView::DoubleClicked);
        tree_->setExpandsOnDoubleClick(false);
        connect(tree_,&QTreeWidget::itemChanged,this,&NativeWindow::queueRename);
        tree_->setHeaderLabel("Scene");
        tree_->setIconSize(QSize(20,20));
        tree_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tree_,&QTreeWidget::customContextMenuRequested,this,&NativeWindow::showSceneMenu);
        auto* properties=new QWidget(inspector);
        auto* panel=new QVBoxLayout(properties);
        panel->setContentsMargins(6,6,6,6);
        propertyTitle_=new QLabel("Properties",properties); panel->addWidget(propertyTitle_);
        properties_=new QTreeWidget(properties);
        properties_->setHeaderLabels({"Parameter","Value"});
        properties_->setAlternatingRowColors(true);
        properties_->setItemDelegate(new NativePropertyDelegate(properties_));
        properties_->setEditTriggers(QAbstractItemView::EditKeyPressed);
        properties_->setIconSize(QSize(22,22));
        connect(properties_,&QTreeWidget::itemClicked,this,&NativeWindow::clickProperty);
        connect(properties_,&QTreeWidget::itemExpanded,this,&NativeWindow::rememberPropertyExpansion);
        connect(properties_,&QTreeWidget::itemCollapsed,this,&NativeWindow::rememberPropertyExpansion);
        connect(properties_,&QTreeWidget::itemChanged,this,&NativeWindow::queuePropertyEdit);
        properties_->header()->setSectionResizeMode(0,QHeaderView::Interactive);
        properties_->header()->setStretchLastSection(true);
        properties_->header()->resizeSection(0,170);
        panel->addWidget(properties_);
        connect(properties_,&QTreeWidget::itemDoubleClicked,this,&NativeWindow::editProperty);
        propertiesButton_=new QPushButton("Edit properties...",properties);
        propertiesButton_->setEnabled(false);
        connect(propertiesButton_,&QPushButton::clicked,this,&NativeWindow::editCurrentProperties);
        panel->addWidget(propertiesButton_);
        inspector->addWidget(tabs); inspector->addWidget(properties);
        groupIcon_=QIcon(":/images/scene/nodeGroup.png");
        surfaceIcon_=QIcon(":/images/scene/nodeShape.png");
        trackerIcon_=QIcon(":/images/scene/nodeTracker.png");
        setWindowIcon(QIcon(":/images/about/Tonatiuh.ico"));
        splitter->addWidget(inspector); splitter->setStretchFactor(0,5); splitter->setStretchFactor(1,2);
        setCentralWidget(splitter);
        auto* toolbar=addToolBar("Project and scene");
        toolbar->setObjectName("ProjectSceneToolbar");
        toolbar->setMovable(false);
        toolbar->setIconSize(QSize(22,22));
        auto* file=menuBar()->addMenu("&File");
        command(file,toolbar,"&New",":/images/file/new.png",&NativeWindow::newProject,QKeySequence::New);
        file->addSeparator();
        command(file,toolbar,"&Open...",":/images/file/fileOpen.png",&NativeWindow::open,QKeySequence::Open);
        recentMenu_=file->addMenu(QIcon(":/images/file/fileOpenRecent.png"),"O&pen Recent");
        recentMenu_->setToolTipsVisible(true);
        recentMenu_->menuAction()->setIconVisibleInMenu(true);
        connect(recentMenu_,&QMenu::triggered,this,&NativeWindow::openRecent);
        connect(recentMenu_,&QMenu::aboutToShow,this,&NativeWindow::refreshRecent);
        auto* recentShortcut=new QShortcut(QKeySequence("Ctrl+Shift+O"),this);
        connect(recentShortcut,&QShortcut::activated,this,&NativeWindow::showRecentMenu);
        recentMenu_->menuAction()->setToolTip("Open a recently used project (Ctrl+Shift+O)");
        refreshRecent();
        file->addSeparator();
        command(file,toolbar,"&Save",":/images/file/save.png",&NativeWindow::save,QKeySequence::Save);
        command(file,nullptr,"Save &As...",":/images/file/saveas.png",&NativeWindow::saveAs)
            ->setShortcut(QKeySequence("Ctrl+Alt+S"));
        file->addSeparator();
        auto* exitAction=file->addAction(style()->standardIcon(QStyle::SP_DialogCloseButton),"E&xit",this,&QWidget::close);
        exitAction->setShortcuts(QKeySequence::Quit);
        exitAction->setIconVisibleInMenu(true);
        exitAction->setMenuRole(QAction::QuitRole);

        auto* edit=menuBar()->addMenu("&Edit");
        undoAction_=command(edit,nullptr,"&Undo",":/images/edit/undo.png",&NativeWindow::undo,QKeySequence::Undo);
        redoAction_=command(edit,nullptr,"&Redo",":/images/edit/redo.png",&NativeWindow::redo,QKeySequence::Redo);
        historyAction_=command(edit,nullptr,"&History...",":/images/edit/undoHistory.png",&NativeWindow::showHistory);
        historyAction_->setShortcut(QKeySequence("Ctrl+Alt+Z"));
        edit->addSeparator();
        auto* cut=command(edit,nullptr,"Cu&t",":/images/edit/cut.png",&NativeWindow::cutNode,QKeySequence::Cut);
        auto* copy=command(edit,nullptr,"&Copy",":/images/edit/copy.png",&NativeWindow::copyNode,QKeySequence::Copy);
        pasteAction_=command(edit,nullptr,"&Paste",":/images/edit/paste.png",&NativeWindow::pasteNode,QKeySequence::Paste);
        pasteLinkAction_=command(edit,nullptr,"Paste Surface Link",":/images/edit/paste.png",&NativeWindow::pasteLink);
        auto* remove=command(edit,nullptr,"&Delete",":/images/edit/delete.png",&NativeWindow::deleteNode,QKeySequence::Delete);
        childActions_={cut,copy,remove};

        // Use the symbolic tree and inspector for node-specific commands,
        // rather than exposing every component field in the global Edit menu.
        sceneMenu_=new QMenu(tree_);
        sceneMenu_->addAction(cut); sceneMenu_->addAction(copy);
        sceneMenu_->addAction(pasteAction_); sceneMenu_->addAction(pasteLinkAction_); sceneMenu_->addAction(remove);
        sceneMenu_->addSeparator();
        groupActions_.append(command(sceneMenu_,nullptr,"Insert Node",":/images/scene/nodeGroup.png",&NativeWindow::insertGroup));
        groupActions_.append(command(sceneMenu_,nullptr,"Insert Shape",":/images/scene/nodeShape.png",&NativeWindow::insertSurface));
        insertTrackerAction_=command(sceneMenu_,nullptr,"Insert Tracker",":/images/scene/nodeTracker.png",&NativeWindow::insertTracker);
        groupActions_.append(command(sceneMenu_,nullptr,"Create Optical Array from Copy...",":/images/scene/nodeGroup.png",&NativeWindow::insertArray));
        groupActions_.append(command(sceneMenu_,nullptr,"Create Heliostat Field...",":/images/scene/nodeGroup.png",&NativeWindow::insertHeliostatField));
        groupActions_.append(command(sceneMenu_,nullptr,"Import Component...",":/images/scene/nodeImport.png",&NativeWindow::importComponent));
        childActions_.append(command(sceneMenu_,nullptr,"Export Component...",":/images/scene/nodeExport.png",&NativeWindow::exportComponent));
        sceneMenu_->addSeparator();
        auto* renameAction=sceneMenu_->addAction(style()->standardIcon(QStyle::SP_FileDialogDetailedView),"Rename",this,&NativeWindow::renameNode);
        renameAction->setShortcut(QKeySequence("F2"));
        renameAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        tree_->addAction(renameAction); childActions_.append(renameAction);
        childActions_.append(sceneMenu_->addAction(style()->standardIcon(QStyle::SP_DirOpenIcon),"Move to Group...",this,&NativeWindow::moveToGroup));
        surfaceActions_.append(sceneMenu_->addAction("Make Linked Surface Independent...",this,&NativeWindow::unlinkSurface));
        childActions_.append(sceneMenu_->addAction(style()->standardIcon(QStyle::SP_ArrowUp),"Move Up",this,&NativeWindow::moveUp));
        childActions_.append(sceneMenu_->addAction(style()->standardIcon(QStyle::SP_ArrowDown),"Move Down",this,&NativeWindow::moveDown));
        surfaceActions_.append(command(sceneMenu_,nullptr,"Change Display Colour...",":/images/scene/nodeMaterialGL.png",&NativeWindow::editColour));
        bodyAction_=sceneMenu_->addAction(style()->standardIcon(QStyle::SP_FileDialogContentsView),"Edit Node Text...",this,&NativeWindow::editBody);
        sceneMenu_->addSeparator();
        sceneMenu_->addAction(style()->standardIcon(QStyle::SP_ArrowUp),"Collapse All",tree_,&QTreeWidget::collapseAll);
        sceneMenu_->addAction(style()->standardIcon(QStyle::SP_ArrowDown),"Expand One Level",this,&NativeWindow::expandScene);
        syncUndo();

        toolbar->addSeparator();
        auto* run=menuBar()->addMenu("&Run");
        command(run,toolbar,"&Ray Tracing...",":/images/run/runRayTracing.png",&NativeWindow::trace)->setShortcut(QKeySequence("Ctrl+R"));
        fluxAction_=command(run,toolbar,"&Flux Analysis...",":/images/run/runFluxAnalysis.png",&NativeWindow::traceFlux);
        fluxAction_->setShortcut(QKeySequence("Ctrl+Alt+R"));
        powerAction_=command(run,toolbar,"Integrated Surface Power Analysis...",":/images/run/runSurfacePower.png",&NativeWindow::tracePower);
        command(run,toolbar,"&Script...",":/images/run/runScript.png",&NativeWindow::editScript)->setShortcut(QKeySequence("Ctrl+Shift+R"));
        run->addSeparator();
        command(run,nullptr,"Sun Position...",":/images/run/runCalendar.png",&NativeWindow::calculateSun);
        run->addSeparator();
        auto* scripts=run->addMenu(QIcon(":/images/run/runScript.png"),"Script Tools");
        command(scripts,nullptr,"Run Script File...",":/images/run/runScript.png",&NativeWindow::runScript);
        scripts->addAction(style()->standardIcon(QStyle::SP_DialogCancelButton),"Cancel Script",this,&NativeWindow::cancelScript);
        run->addAction(style()->standardIcon(QStyle::SP_DialogCancelButton),"Cancel Ray Tracing",this,&NativeWindow::cancel);

        auto* help=menuBar()->addMenu("&Help");
        command(help,nullptr,"&Documentation...",":/images/about/docs.png",&NativeWindow::documentation)->setShortcut(QKeySequence("Ctrl+F1"));
        command(help,nullptr,"&Examples...",":/images/about/Tonatiuh.ico",&NativeWindow::examples)->setShortcut(QKeySequence("Ctrl+F2"));
        command(help,nullptr,"&About...",":/images/about/info.png",&NativeWindow::about);
        command(help,nullptr,"&Updates...",":/images/about/update.png",&NativeWindow::checkUpdates);

        // Retain a discoverable View menu and the same commands in the
        // viewport context menu. Group less frequent operations.
        auto* view=menuBar()->addMenu("&View");
        viewMenu_=view;
        view->addAction(style()->standardIcon(QStyle::SP_TitleBarMaxButton),"Fit All",this,&NativeWindow::fit)->setShortcut(QKeySequence("Ctrl+/"));
        view->addAction(style()->standardIcon(QStyle::SP_DialogResetButton),"Default View",this,&NativeWindow::defaultView)->setShortcut(QKeySequence("Ctrl+,"));
        aimSelectedAction_=command(view,nullptr,"Aim at Selection",":/images/scene/nodeAim.png",&NativeWindow::aimSelected);
        aimSelectedAction_->setShortcut(QKeySequence("Ctrl+."));
        auto* direction=view->addMenu(QIcon(":/images/view/viewTop.png"),"Direction");
        command(direction,nullptr,"Top View",":/images/view/viewTop.png",&NativeWindow::topView);
        command(direction,nullptr,"Look North",":/images/view/viewY.png",&NativeWindow::northView)->setShortcut(QKeySequence("Ctrl+7"));
        command(direction,nullptr,"Look South",":/images/view/viewY.png",&NativeWindow::southView)->setShortcut(QKeySequence("Ctrl+Shift+7"));
        command(direction,nullptr,"Look East",":/images/view/viewX.png",&NativeWindow::eastView)->setShortcut(QKeySequence("Ctrl+3"));
        command(direction,nullptr,"Look West",":/images/view/viewX.png",&NativeWindow::westView)->setShortcut(QKeySequence("Ctrl+Shift+3"));
        command(direction,nullptr,"Look at Zenith",":/images/view/viewZ.png",&NativeWindow::zenithView)->setShortcut(QKeySequence("Ctrl+1"));
        command(direction,nullptr,"Look at Nadir",":/images/view/viewTop.png",&NativeWindow::topView)->setShortcut(QKeySequence("Ctrl+Shift+1"));
        command(direction,nullptr,"Look Toward Sun",":/images/view/viewSun.png",&NativeWindow::sunView)->setShortcut(QKeySequence("Ctrl+9"));
        command(direction,nullptr,"Look from Sun",":/images/view/viewSunFrom.png",&NativeWindow::sunFromView)->setShortcut(QKeySequence("Ctrl+Shift+9"));
        projectionAction_=view->addAction("Orthographic Projection",this,&NativeWindow::changeProjection);
        projectionAction_->setCheckable(true);
        auto* camera=view->addMenu(QIcon(":/images/scene/nodeCamera.png"),"Camera");
        command(camera,nullptr,"Saved Camera",":/images/scene/nodeCamera.png",&NativeWindow::savedCamera);
        command(camera,nullptr,"Store Current Camera",":/images/file/save.png",&NativeWindow::storeCamera);
        view->addSeparator();
        auto* drawing=view->addMenu(QIcon(":/images/view/viewGrid.png"),"Drawing Mode");
        auto* drawingGroup=new QActionGroup(this);
        drawingGroup->setExclusive(true);
        drawMaterialAction_=drawing->addAction("Surface Material",this,&NativeWindow::drawMaterial);
        drawMeshAction_=drawing->addAction("Surface Mesh",this,&NativeWindow::drawMesh);
        drawBothAction_=drawing->addAction("Material and Mesh",this,&NativeWindow::drawBoth);
        for (auto* a:{drawMaterialAction_,drawMeshAction_,drawBothAction_}) { a->setCheckable(true); drawingGroup->addAction(a); }
        drawMaterialAction_->setChecked(true);
        drawing->addSeparator();
        drawing->addAction("Switch Drawing Mode",this,&NativeWindow::cycleStyle)->setShortcut(QKeySequence("Ctrl+Tab"));
        auto* overlays=view->addMenu("Overlays");
        aimAction_=overlays->addAction("Tracker Aim Marks",this,&NativeWindow::changeStyle);
        aimAction_->setCheckable(true);
        raysAction_=overlays->addAction("Show Sampled Rays",this,&NativeWindow::changeOverlay);
        raysAction_->setCheckable(true);
        photonsAction_=overlays->addAction("Show Sampled Photons",this,&NativeWindow::changeOverlay);
        photonsAction_->setCheckable(true);
        auto* atmosphereMenu=view->addMenu(QIcon(":/images/scene/nodeAir.png"),"Atmosphere");
        skyAction_=atmosphereMenu->addAction("Daylight Sky",this,&NativeWindow::atmosphere);
        skyAction_->setCheckable(true); skyAction_->setChecked(true);
        hazeAction_=atmosphereMenu->addAction("Illustrative Haze",this,&NativeWindow::atmosphere);
        hazeAction_->setCheckable(true);
        view->addSeparator();
        view->addAction(style()->standardIcon(QStyle::SP_DialogHelpButton),"Navigation Controls...",this,&NativeWindow::navigationHelp);
        view->addAction(style()->standardIcon(QStyle::SP_BrowserReload),"Retry Renderer",this,&NativeWindow::retryRenderer);
        updateService_=new IfwUpdateService(this);
        auto* logDock=new QDockWidget("Script output",this);
        scriptLog_=new QPlainTextEdit(logDock);
        scriptLog_->setReadOnly(true); scriptLog_->setMaximumBlockCount(10000);
        logDock->setWidget(scriptLog_); addDockWidget(Qt::BottomDockWidgetArea,logDock); logDock->hide();
        scriptDock_=logDock;
        connect(&scriptProcess_,&QProcess::readyReadStandardOutput,this,&NativeWindow::scriptOutput);
        connect(&scriptProcess_,&QProcess::readyReadStandardError,this,&NativeWindow::scriptOutput);
        connect(&scriptProcess_,&QProcess::finished,this,&NativeWindow::scriptFinished);
        connect(&scriptProcess_,&QProcess::errorOccurred,this,&NativeWindow::scriptError);
        connect(tree_,&QTreeWidget::itemSelectionChanged,this,&NativeWindow::selection);
        connect(&timer_,&QTimer::timeout,this,&NativeWindow::tick);
        timer_.start(16);
        QSettings settings("Tonatiuh++","NativeGUI");
        split_->restoreState(settings.value("nativeWindow/split").toByteArray());
        inspector_->restoreState(settings.value("nativeWindow/inspector").toByteArray());
        newProject();
    }
    ~NativeWindow() override
    {
        timer_.stop();
        delete scriptEditor_.data();
        if (scriptProcess_.state()!=QProcess::NotRunning) { scriptProcess_.kill(); scriptProcess_.waitForFinished(); }
        if (trace_.isRunning()) { trace_.cancel(); QString error; trace_.waitForFinished(&error); }
        release();
        window_->detach();
    }
    void release() {
        if (session_) { api_->destroy(session_); session_=nullptr; }
        displayed_=false;
    }
    void openPath(QString path)
    {
        const auto suffix=QFileInfo(path).suffix();
        if (suffix.compare("tnhpps",Qt::CaseInsensitive)==0) {
            openScriptEditor(path);
            return;
        }
        if (suffix.compare("tnhpp",Qt::CaseInsensitive)!=0) {
            warn("Unsupported Tonatiuh++ file format: "+path);
            return;
        }
        if (!canDiscard()) return;
        auto candidate=std::make_unique<NativeProjectEditor>();
        QString error;
        if (!candidate->load(path,&error)) { warn(error); return; }
        if (publish(std::move(candidate),false,true)) rememberRecent(path);
    }
    void beginGesture(QPointF point,Qt::MouseButton button,Qt::KeyboardModifiers modifiers)
    {
        gesture_.reset();
        if (!view_) return;
        try {
            using namespace embedded_filament;
            const auto size=viewport();
            const auto current=view_->savedCamera(saved_,size);
            Gesture g{saved_,point,size};
            g.glide=button==Qt::MiddleButton && modifiers.testFlag(Qt::ShiftModifier);
            g.mode=button==Qt::MiddleButton ? DragMode::Pan :
                modifiers.testFlag(Qt::AltModifier) ? DragMode::Orbit :
                modifiers.testFlag(Qt::ControlModifier) ? DragMode::Rotate :
                modifiers.testFlag(Qt::ShiftModifier) ? DragMode::Pan : DragMode::Orbit;
            const bool pan=g.mode==DragMode::Pan;
            g.anchor=navigationAnchor(*view_,current,size,pan?point.x():size.width/2.,pan?point.y():size.height/2.);
            if (saved_.perspective && modifiers.testFlag(Qt::ShiftModifier)) {
                if (g.mode==DragMode::Orbit)
                    g.cursorAnchor=navigationAnchor(*view_,current,size,point.x(),point.y());
                else if (g.mode==DragMode::Rotate)
                    g.rotationRay=cameraPickRay(current,size,point.x(),point.y()).direction;
            }
            gesture_=std::move(g);
        } catch (const std::exception& e) { statusBar()->showMessage(QString::fromUtf8(e.what()),4000); }
    }
    void endGesture() { gesture_.reset(); }
    void drag(QPointF point)
    {
        if (!view_ || !gesture_) return;
        const auto size=viewport();
        const auto& g=*gesture_;
        if (size.width!=g.size.width || size.height!=g.size.height) { endGesture(); return; }
        try {
            using namespace embedded_filament;
            const auto delta=point-g.pressed;
            if (g.glide && g.anchor)
                saved_=glideAnchor(g.start,*g.anchor,size,point.x(),point.y());
            else if (g.mode==DragMode::Pan && g.anchor)
                saved_=panAnchor(g.start,*g.anchor,size,point.x(),point.y());
            else if (g.mode==DragMode::Orbit && g.anchor && g.cursorAnchor) {
                if (auto c=orbitAnchor(g.start,*g.anchor,*g.cursorAnchor,size,point.x(),point.y())) saved_=*c;
                else return;
            } else if (g.mode==DragMode::Rotate && g.rotationRay) {
                if (auto c=alignRay(g.start,localRay(g.start,size,point.x(),point.y()),*g.rotationRay)) saved_=*c;
                else return;
            } else {
                saved_=dragCamera(g.start,g.anchor.value_or(view_->center()),size,delta.x(),delta.y(),g.mode);
                if (g.glide && g.start.perspective) saved_.position.z=g.start.position.z;
            }
            displayed_=false;
        } catch (const std::exception& e) { statusBar()->showMessage(QString::fromUtf8(e.what()),4000); }
    }
    void zoom(QPointF point,double steps,Qt::KeyboardModifiers modifiers) {
        if (!view_ || steps==0) return;
        endGesture();
        try {
            using namespace embedded_filament;
            const auto size=viewport();
            const bool center=modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::AltModifier);
            const bool recenter=!center && modifiers.testFlag(Qt::ShiftModifier);
            const double x=center?size.width/2.:point.x(),y=center?size.height/2.:point.y();
            const auto current=view_->savedCamera(saved_,size);
            const auto anchor=navigationAnchor(*view_,current,size,x,y);
            if (anchor || !saved_.perspective) {
                saved_=zoomAt(saved_,anchor.value_or(view_->center()),size,x,y,steps,recenter);
                if (recenter && anchor && !saved_.perspective)
                    saved_=panAnchor(saved_,*anchor,size,size.width/2.,size.height/2.);
            } else saved_=zoomCamera(saved_,view_->center(),steps);
            displayed_=false;
        } catch (const std::exception& e) { statusBar()->showMessage(QString::fromUtf8(e.what()),4000); }
    }
    void queueTreeMove(std::size_t source,std::size_t destination,std::optional<std::size_t> before) {
        if (!editor_ || trace_.isRunning() || scriptRunning()) return;
        const auto& layout=editor_->scientific()->layout();
        if (!source || source>=layout.size() || destination>=layout.size() ||
            (before && *before>=layout.size())) return;
        treeMoveSource_=layout.node(source).path; treeMoveParent_=layout.node(destination).path;
        treeMoveBefore_=before?layout.node(*before).path:QString{};
        treeMoveRevision_=editor_->project().bytes();
        QTimer::singleShot(0,this,&NativeWindow::applyTreeMove);
    }
    void viewportMenu(const QPoint& global) { if (viewMenu_) viewMenu_->popup(global); }
    bool viewportShortcut(QKeyEvent* event)
    {
        const auto mods=event->modifiers() & (Qt::ControlModifier|Qt::AltModifier|Qt::ShiftModifier|Qt::MetaModifier);
        const auto key=event->key();
        if (mods==Qt::NoModifier && key==Qt::Key_P) {
            projectionAction_->setChecked(saved_.perspective); changeProjection(); return true;
        }
        if (mods==Qt::ControlModifier) {
            switch (key) {
            case Qt::Key_Comma: defaultView(); return true;
            case Qt::Key_Period: aimSelected(); return true;
            case Qt::Key_Slash: fit(); return true;
            case Qt::Key_Tab: cycleStyle(); return true;
            default: break;
            }
        }
        if (!mods.testFlag(Qt::ControlModifier) || mods.testFlag(Qt::MetaModifier)) return false;
        const bool reverse=mods.testFlag(Qt::ShiftModifier),anchor=mods.testFlag(Qt::AltModifier);
        double az=0,el=0;
        switch (key) {
        case Qt::Key_1: az=180; el=90; break;
        case Qt::Key_3: az=90; break;
        case Qt::Key_7: az=0; break;
        case Qt::Key_9:
            if (!presentation_) return true;
            az=presentation_->snapshot.world.azimuth;
            el=presentation_->snapshot.world.elevation;
            break;
        default: return false;
        }
        if (reverse) { az-=180; el=-el; }
        orient(az,el,anchor);
        return true;
    }
    void pick(QPointF p,bool toggle)
    {
        if (!view_ || !displayed_ || displayedWidth_!=window_->width() || displayedHeight_!=window_->height()) return;
        const Viewport viewport{uint32_t(window_->width()),uint32_t(window_->height())};
        if (!viewport.width || !viewport.height) return;
        try {
            const auto ray=cameraPickRay(camera_,viewport,p.x(),p.y());
            const auto id=view_->pick(ray);
            if (id && *id<items_.size()) {
                tabs_->setCurrentIndex(2);
                if (items_[*id]->isHidden()) { search_->clear(); filterScene(); }
                for (auto* p=items_[*id]->parent();p;p=p->parent()) p->setExpanded(true);
                {
                    const QSignalBlocker block(tree_);
                    auto* item=items_[*id];
                    tree_->setCurrentItem(item,0,QItemSelectionModel::NoUpdate);
                    if (toggle) item->setSelected(!item->isSelected());
                    else { tree_->clearSelection(); item->setSelected(true); }
                    tree_->scrollToItem(item);
                }
                selection();
            }
            else if (!toggle) { tree_->clearSelection(); }
        } catch (const std::exception& e) { warn(QString::fromUtf8(e.what())); }
    }
protected:
    void closeEvent(QCloseEvent* e) override {
        if (!canDiscard() || (scriptEditor_ && !scriptEditor_->close())) { e->ignore(); return; }
        QSettings settings("Tonatiuh++","NativeGUI");
        settings.setValue("nativeWindow/geometry",saveGeometry());
        settings.setValue("nativeWindow/split",split_->saveState());
        settings.setValue("nativeWindow/inspector",inspector_->saveState());
        e->accept();
    }
    void dragEnterEvent(QDragEnterEvent* e) override {
        const auto urls=e->mimeData()->urls();
        if (urls.size()==1 && urls.front().isLocalFile() &&
            (DesktopFileOpenRequests::isProject(urls.front().toLocalFile()) ||
             DesktopFileOpenRequests::isScript(urls.front().toLocalFile())))
            e->acceptProposedAction();
    }
    void dropEvent(QDropEvent* e) override {
        const auto urls=e->mimeData()->urls();
        if (urls.size()!=1 || !urls.front().isLocalFile()) return;
        const auto file=urls.front().toLocalFile();
        if (!DesktopFileOpenRequests::isProject(file) && !DesktopFileOpenRequests::isScript(file)) return;
        e->acceptProposedAction();
        openPath(file);
    }
private:
    void about() { AboutDialog dialog(this); dialog.exec(); }
    void documentation() {
        const auto path=TonatiuhppAppDataPaths::findDataFile("help/html/index.html");
        if (path.isEmpty()) { warn("Local documentation is missing. In a source checkout run scripts/build_runtime_help.py."); return; }
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) warn("Could not open the local documentation.");
    }
    void examples() {
        const auto directory=TonatiuhppAppDataPaths::findDataDirectory("examples");
        if (directory.isEmpty()) { warn("The Tonatiuh++ examples directory could not be located."); return; }
        chooseFile("Open Example",directory);
    }
    void checkUpdates() {
        // Reuse the installed MaintenanceTool service and its existing
        // dialog. Checking never installs anything by itself.
        UpdateDialog dialog(updateService_,this);
        dialog.checkUpdates();
        if (dialog.exec()!=QDialog::Accepted || !dialog.updateRequested() || !updateService_->updateAvailable()) return;
        if (QMessageBox::question(this,"Install updates","Start the MaintenanceTool and close Tonatiuh++? Restart the application manually once the update completes.",
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes) return;
        if (!canDiscard() || (scriptEditor_ && !scriptEditor_->close())) return;
        QString error;
        if (!updateService_->startUpdater(&error)) { warn(error); return; }
        dirty_=false; // user has explicitly saved or discarded the project
        QApplication::quit();
    }
    void warn(const QString& error) { QMessageBox::warning(this,"Tonatiuh++ native GUI",error); }
    bool canDiscard() {
        if (trace_.isRunning() || scriptRunning()) { warn("Cancel or finish the running calculation or script first."); return false; }
        if (!dirty_) return true;
        const auto choice=QMessageBox::question(this,"Unsaved project","Save changes?",
            QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel);
        if (choice==QMessageBox::Cancel) return false;
        if (choice==QMessageBox::Save) save();
        return choice==QMessageBox::Discard || !dirty_;
    }
    void newProject() {
        if (!canDiscard()) return;
        auto candidate=std::make_unique<NativeProjectEditor>();
        QString error;
        if (!candidate->loadBytes("#Inventor V2.1 ascii\nTSceneKit { version \"2020\" group DEF Node TSeparatorKit { group Group {} } }\n",&error))
            { warn(error); return; }
        publish(std::move(candidate),false,true);
    }
    void chooseFile(const QString& title,const QString& directory={}) {
        const auto path=QFileDialog::getOpenFileName(this,title,directory,
            "Tonatiuh++ Files (*.tnhpp *.tnhpps);;Tonatiuh++ Projects (*.tnhpp);;Tonatiuh++ Scripts (*.tnhpps);;All Files (*)");
        if (!path.isEmpty()) openPath(path);
    }
    void open() { chooseFile("Open File"); }
    void save() { if (editor_ && !trace_.isRunning()) { if (editor_->sourcePath().isEmpty()) saveAs(); else saveTo(editor_->sourcePath()); } }
    void saveAs() {
        if (!editor_ || trace_.isRunning()) return;
        const auto path=QFileDialog::getSaveFileName(this,"Save project",editor_->sourcePath(),"Tonatiuh++ (*.tnhpp)");
        if (!path.isEmpty()) saveTo(path);
    }
    void saveTo(const QString& path) {
        const auto previousDirectory=editor_->project().assetDirectory();
        QString error;
        if (!editor_->save(path,&error)) { warn(error); return; }
        dirty_=false; savedBytes_=editor_->project().bytes();
        if (previousDirectory!=editor_->project().assetDirectory()) { undo_.clear(); redo_.clear(); }
        syncUndo(); title(); rememberRecent(path); refreshAnalysisContext(false);
    }
    void title() {
        const auto name=editor_ && !editor_->sourcePath().isEmpty()?QFileInfo(editor_->sourcePath()).fileName():QStringLiteral("Untitled");
        setWindowTitle(name+(dirty_?"*":"")+" - Tonatiuh++ | Native scientific GUI");
    }
    void refreshRecent() {
        QSettings settings("Tonatiuh++","NativeGUI");
        const auto stored=settings.value("recentFiles").toStringList();
        QStringList recent;
        for (const auto& path:stored) if (QFileInfo(path).isFile()) recent.append(path);
        if (recent!=stored) settings.setValue("recentFiles",recent);
        recentMenu_->clear();
        for (qsizetype i=0;i<recent.size();++i) {
            const auto& path=recent.at(i);
            auto name=QFileInfo(path).fileName();
            name.replace("&","&&");
            auto* action=recentMenu_->addAction(QIcon(":/images/about/Tonatiuh.ico"),
                QString("&%1  %2").arg(i+1).arg(name));
            action->setToolTip(path); action->setStatusTip(path); action->setData(path);
            action->setIconVisibleInMenu(true);
        }
        if (recent.isEmpty()) recentMenu_->addAction("No Recent Projects")->setEnabled(false);
    }
    void showRecentMenu() {
        recentMenu_->popup(menuBar()->mapToGlobal(QPoint(0,menuBar()->height())));
    }
    void rememberRecent(const QString& path) {
        QSettings settings("Tonatiuh++","NativeGUI");
        auto recent=settings.value("recentFiles").toStringList();
        const auto absolute=QFileInfo(path).absoluteFilePath();
        recent.removeAll(absolute); recent.prepend(absolute);
        while (recent.size()>10) recent.removeLast();
        settings.setValue("recentFiles",recent); refreshRecent();
    }
    void openRecent(QAction* action) {
        if (action && action->data().isValid()) openPath(action->data().toString());
    }
    void showSceneMenu(const QPoint& pos) {
        auto* item=tree_->itemAt(pos);
        if (!item) return;
        if (selectedIndices().size()<=1 && !item->isSelected())
            tree_->setCurrentItem(item,0,QItemSelectionModel::ClearAndSelect);
        sceneMenu_->popup(tree_->viewport()->mapToGlobal(pos));
    }
    void addSceneTool(QHBoxLayout* layout,const QString& label,const char* icon,void (NativeWindow::*slot)()) {
        auto* tool=new QToolButton(this); tool->setIcon(QIcon(QString::fromLatin1(icon))); tool->setToolTip(label);
        connect(tool,&QToolButton::clicked,this,slot); layout->addWidget(tool); singleTools_.append(tool);
    }
    QAction* command(QMenu* menu,QToolBar* toolbar,const QString& text,const char* icon,
                     void (NativeWindow::*slot)(),QKeySequence::StandardKey shortcut=QKeySequence::UnknownKey) {
        auto* action=menu->addAction(QIcon(QString::fromLatin1(icon)),text,this,slot);
        if (shortcut!=QKeySequence::UnknownKey) action->setShortcuts(shortcut);
        action->setIconVisibleInMenu(true);
        if (toolbar) toolbar->addAction(action);
        return action;
    }
    void addTree(std::size_t i,QTreeWidgetItem* parent) {
        const auto& n=editor_->scientific()->layout().node(i);
        auto* item=parent?new QTreeWidgetItem(parent):new QTreeWidgetItem(tree_);
        items_[i]=item;
        item->setText(0,n.path.section('/',-1));
        switch (n.kind) {
        case ScientificLayout::Kind::Group: item->setIcon(0,groupIcon_); break;
        case ScientificLayout::Kind::Surface: item->setIcon(0,surfaceIcon_); break;
        case ScientificLayout::Kind::Other: item->setIcon(0,trackerIcon_); break;
        }
        item->setToolTip(0,n.path);
        item->setData(0,Qt::UserRole,QVariant::fromValue(qulonglong(i)));
        auto flags=item->flags();
        if (i!=0) flags|=Qt::ItemIsEditable|Qt::ItemIsDragEnabled;
        else flags&=~Qt::ItemIsDragEnabled;
        if (n.kind==ScientificLayout::Kind::Group) flags|=Qt::ItemIsDropEnabled;
        else flags&=~Qt::ItemIsDropEnabled;
        item->setFlags(flags);
        for (auto child:n.children) addTree(child,item);
    }
    bool publish(std::unique_ptr<NativeProjectEditor> candidate,bool dirty,bool resetCamera,bool storeUndo=true,const QString& selectPath={},const QString& operation="Edit Project") {
        if (trace_.isRunning()) { warn("Finish the running calculation before changing the project."); return false; }
        try {
            QSet<QString> retainedPaths,expandedPaths;
            if (!resetCamera && editor_) {
                const auto& layout=editor_->scientific()->layout();
                for (std::size_t k=0;k<layout.size();++k)
                    if (items_[k]->isExpanded()) expandedPaths.insert(layout.node(k).path);
            }
            if (!selectPath.isEmpty()) retainedPaths.insert(selectPath);
            else if (!resetCamera && editor_) {
                for (const auto i:selectedIndices()) retainedPaths.insert(editor_->scientific()->layout().node(i).path);
            }
            auto next=std::make_unique<NativePresentation>(makeNativePresentation(*candidate));
            const auto bounds=next->snapshot.editorBounds();
            auto view=std::make_unique<SnapshotView>(next->snapshot.scene,next->snapshot.authoredCount,&bounds);
            if (session_) {
                char error[1024]{};
                if (!api_->replace_scene(session_,next->bytes.constData(),uint64_t(next->bytes.size()),error,sizeof(error))) {
                    release(); throw std::runtime_error(error[0]?error:"Renderer rejected revision.");
                }
            }
            if (resetCamera) {
                copiedSourcePath_.clear(); copiedRevision_.clear();
                undo_.clear(); redo_.clear(); savedBytes_=candidate->project().bytes();
            } else if (storeUndo && editor_ && editor_->project().bytes()!=candidate->project().bytes()) {
                remember(undo_,editor_->project().bytes(),operation);
                redo_.clear();
            }
            endGesture();
            editor_=std::move(candidate); view_=std::move(view); presentation_=std::move(next);
            dirty_=dirty; displayed_=false; atmosphereDirty_=true; styleDirty_=true; overlayDirty_=true;
            history_.reset(); historySeeds_.clear(); fluxSeries_.reset(); fluxSeeds_.clear();
            if (fluxDialog_) fluxDialog_->invalidateAppend();
            tree_->blockSignals(true); tree_->clear(); items_.assign(editor_->scientific()->layout().size(),nullptr);
            addTree(0,nullptr);
            if (resetCamera) {
                items_[0]->setExpanded(true);
                retainedPaths.insert(editor_->scientific()->layout().node(0).path);
            } else {
                const auto& layout=editor_->scientific()->layout();
                for (std::size_t k=0;k<layout.size();++k)
                    if (expandedPaths.contains(layout.node(k).path)) items_[k]->setExpanded(true);
            }
            if (!retainedPaths.isEmpty()) {
                const auto& layout=editor_->scientific()->layout();
                QHash<QString,int> matches;
                for (std::size_t k=0;k<layout.size();++k)
                    if (retainedPaths.contains(layout.node(k).path)) ++matches[layout.node(k).path];
                QTreeWidgetItem* first=nullptr;
                for (std::size_t k=0;k<layout.size();++k) {
                    if (matches.value(layout.node(k).path)!=1) continue;
                    for (auto* parent=items_[k]->parent();parent;parent=parent->parent()) parent->setExpanded(true);
                    items_[k]->setSelected(true);
                    if (!first) first=items_[k];
                }
                if (first) { tree_->setCurrentItem(first,0,QItemSelectionModel::NoUpdate); tree_->scrollToItem(first); }
            }
            tree_->blockSignals(false);
            refreshResources(); filterScene(); syncUndo(); title();
            if (resetCamera) { saved_={{0,-10,10},45,-35,true,30,1000}; fit(); if (presentation_->snapshot.world.camera) savedCamera(); }
            syncProjection();
            refreshAnalysisContext(resetCamera);
            return true;
        } catch (const std::exception& e) { warn(QString::fromUtf8(e.what())); return false; }
    }
    std::vector<std::size_t> selectedIndices() const {
        std::vector<std::size_t> result;
        const auto rows=tree_->selectionModel()->selectedRows(0);
        result.reserve(rows.size());
        for (const auto& row:rows) result.push_back(std::size_t(row.data(Qt::UserRole).toULongLong()));
        return result;
    }
    std::optional<std::size_t> selected() const {
        const auto rows=tree_->selectionModel()->selectedRows(0);
        if (rows.size()!=1) return {};
        return std::size_t(rows.front().data(Qt::UserRole).toULongLong());
    }
    QByteArray selectedBody(std::size_t i) const {
        const auto& info=presentation_->metadata.occurrences.at(i);
        return editor_->project().bytes().mid(info.begin,info.end-info.begin);
    }
    void selection() {
        if (!editor_) return;
        const auto roots=selectedIndices();
        const auto surfaces=selectedSurfaceOccurrences(editor_->scientific()->layout(),roots);
        ids_.assign(surfaces.begin(),surfaces.end());
        const bool one=roots.size()==1;
        const bool group=one && editor_->scientific()->layout().node(roots.front()).kind==ScientificLayout::Kind::Group;
        const bool surface=one && editor_->scientific()->layout().node(roots.front()).kind==ScientificLayout::Kind::Surface;
        const bool child=one && roots.front()!=0;
        tree_->setEditTriggers(child?QAbstractItemView::DoubleClicked:QAbstractItemView::NoEditTriggers);
        bool tracker=group;
        if (group) for (const auto i:editor_->scientific()->layout().node(roots.front()).children)
            if (editor_->scientific()->layout().node(i).kind==ScientificLayout::Kind::Other) tracker=false;
        if (singleTools_.size()==5) {
            singleTools_[0]->setEnabled(group); singleTools_[1]->setEnabled(group);
            singleTools_[2]->setEnabled(tracker); singleTools_[3]->setEnabled(group);
            singleTools_[4]->setEnabled(child);
        }
        for (auto* a:groupActions_) { a->setEnabled(group); a->setVisible(group); }
        for (auto* a:childActions_) a->setEnabled(child);
        for (auto* a:surfaceActions_) { a->setEnabled(surface); a->setVisible(surface); }
        insertTrackerAction_->setEnabled(tracker); insertTrackerAction_->setVisible(group);
        pasteAction_->setEnabled(group && !copiedType_.isEmpty());
        pasteLinkAction_->setEnabled(group && copiedType_=="TShapeKit" && !copiedSourcePath_.isEmpty() && copiedRevision_==editor_->project().bytes() &&
            QDir(copiedAssetDirectory_)==QDir(editor_->project().assetDirectory()));
        bodyAction_->setEnabled(one); bodyAction_->setVisible(one);
        aimSelectedAction_->setEnabled(roots.size()==1);
        fluxAction_->setEnabled(true);
        powerAction_->setEnabled(true);
        selectionDirty_=true;
        refreshProperties();
    }
    void refreshResources() {
        resources_->clear();
        QMap<QString,qulonglong> counts;
        for (const auto& entry:presentation_->metadata.occurrences)
            if (!entry.shapeType.isEmpty()) ++counts[entry.shapeType];
        for (auto it=counts.cbegin();it!=counts.cend();++it) {
            auto* item=new QTreeWidgetItem(resources_,QStringList{nativeComponentLabel(it.key().toUtf8()),QString::number(it.value())});
            const auto icon=nativeComponentIcon(it.key().toUtf8());
            item->setIcon(0,icon.isNull()?surfaceIcon_:icon);
            item->setToolTip(0,it.key());
        }
    }
    QByteArray worldPart() const {
        const QByteArray parts[]={"location","sun","air","terrain","camera"};
        const int row=worldList_->currentRow();
        return row>=0 && row<5?parts[row]:QByteArray{};
    }
    QByteArray defaultComponent(const QByteArray& part) const {
        const auto types=nativeComponentTypes(part);
        if (types.isEmpty()) return {};
        if (part=="armature") return "TrackerArmature2A {}";
        return types.first().toUtf8()+" {}";
    }
    void propertyComponent(const QByteArray& part,const QString& label,const QByteArray& authored,bool world) {
        const auto text=authored.isEmpty()?defaultComponent(part):authored;
        const auto type=nativeComponentType(text);
        auto* item=new QTreeWidgetItem(properties_,QStringList{label,QString::fromUtf8(type)});
        item->setData(0,Qt::UserRole,part); item->setData(0,Qt::UserRole+1,world);
        if (!world) {
            if (const auto i=selected()) item->setData(0,PropertyOwnerPath,editor_->scientific()->layout().node(*i).path);
        }
        if (authored.isEmpty()) item->setToolTip(1,part=="camera"?"No saved camera. Values below apply when a camera is authored.":"Implicit model component.");
        if (part=="shapeRT") item->setIcon(0,QIcon(":/images/scene/nodeShape.png"));
        else if (part=="profileRT") item->setIcon(0,QIcon(":/images/scene/nodeProfile.png"));
        else if (part=="materialRT") item->setIcon(0,QIcon(":/images/scene/nodeMaterial.png"));
        else if (part=="material") item->setIcon(0,QIcon(":/images/scene/nodeMaterialGL.png"));
        else if (part=="armature") item->setIcon(0,trackerIcon_);
        else if (part=="target") item->setIcon(0,QIcon(":/images/scene/nodeAim.png"));
        setNativeTypeChoice(item,nativeComponentTypes(part),type);
        appendNativeComponentProperties(item,text);
    }
    QString propertyKey(const QTreeWidgetItem* item) const {
        if (!item) return {};
        QStringList path;
        while (item->parent()) { path.prepend(item->text(0)); item=item->parent(); }
        path.prepend(QString::fromUtf8(item->data(0,Qt::UserRole).toByteArray()));
        return path.join('/');
    }
    void rememberPropertyExpansion(QTreeWidgetItem* item) {
        if (item && item->childCount()) propertyExpansion_.insert(propertyKey(item),item->isExpanded());
    }
    void clickProperty(QTreeWidgetItem* item,int column) {
        if (!item || column!=1 || trace_.isRunning()) return;
        if (!item->data(1,PropertyFieldPath).toStringList().isEmpty() || item->data(1,PropertyTypeChoice).toBool())
            properties_->editItem(item,1);
        else if (item->data(0,Qt::UserRole).toByteArray()=="trackerEnabled") toggleTracker();
    }
    void refreshProperties() {
        if (!editor_ || !presentation_ || !properties_) return;
        const QSignalBlocker blocker(properties_);
        QString owner;
        if (tabs_->currentIndex()==0) owner="world/"+QString::fromUtf8(worldPart());
        else if (tabs_->currentIndex()==2) {
            if (const auto i=selected()) owner=editor_->scientific()->layout().node(*i).path;
        }
        const bool sameOwner=!owner.isEmpty() && owner==propertyOwner_;
        const QString current=sameOwner?propertyKey(properties_->currentItem()):QString{};
        const int scroll=sameOwner?properties_->verticalScrollBar()->value():0;
        propertyOwner_=owner;
        properties_->clear(); propertiesButton_->setEnabled(false);
        const auto& bytes=editor_->project().bytes();
        propertyTitle_->setText("Properties"); propertyTitle_->setToolTip({});
        if (tabs_->currentIndex()==0) {
            const auto part=worldPart();
            if (part.isEmpty()) return;
            propertyTitle_->setText(worldList_->currentItem()->text());
            propertyComponent(part,worldList_->currentItem()->text(),presentation_->metadata.worldComponents.value(part).text(bytes),true);
        } else if (tabs_->currentIndex()==2) {
            const auto i=selected();
            if (!i) {
                const auto count=tree_->selectionModel()->selectedRows(0).size();
                if (count>1) {
                    propertyTitle_->setText(QString("%1 objects selected").arg(count));
                    new QTreeWidgetItem(properties_,QStringList{"Selected surfaces",QString::number(qulonglong(ids_.size()))});
                }
                return;
            }
            const auto& node=editor_->scientific()->layout().node(*i);
            const auto& m=presentation_->metadata.occurrences.at(*i);
            propertyTitle_->setText(node.path.section('/',-1)); propertyTitle_->setToolTip(node.path);
            if (node.kind==ScientificLayout::Kind::Group)
                propertyComponent("transform","Transform",m.components[0].text(bytes),false);
            else if (node.kind==ScientificLayout::Kind::Surface) {
                propertyComponent("shapeRT","Geometry",m.components[0].text(bytes),false);
                propertyComponent("profileRT","Profile",m.components[1].text(bytes),false);
                propertyComponent("materialRT","Optical material",m.components[2].text(bytes),false);
                propertyComponent("material","Display material",m.components[3].text(bytes),false);
            } else {
                auto* enabled=new QTreeWidgetItem(properties_,QStringList{"Enabled",m.trackerEnabled?"TRUE":"FALSE"});
                enabled->setData(0,Qt::UserRole,QByteArray("trackerEnabled"));
                propertyComponent("armature","Armature",m.components[0].text(bytes),false);
                propertyComponent("target","Target",m.components[1].text(bytes),false);
            }
        } else return;
        // Preserve the expanded/collapsed state and the active field, as in
        // the earlier symbolic editor. Show the selectable component rows
        // together by default rather than auto-expanding every material.
        QTreeWidgetItem* active=nullptr;
        for (QTreeWidgetItemIterator it(properties_); *it; ++it) {
            auto* item=*it;
            const auto key=propertyKey(item);
            if (item->childCount()) {
                const bool defaultExpanded=key=="transform" ||
                    (tabs_->currentIndex()==0 && (!item->parent() || key=="sun/Sun position"));
                item->setExpanded(propertyExpansion_.value(key,defaultExpanded));
            }
            if (!current.isEmpty() && key==current) active=item;
        }
        if (active) properties_->setCurrentItem(active,1);
        properties_->verticalScrollBar()->setValue(scroll);
        propertiesButton_->setText("Edit component...");
        propertiesButton_->setEnabled(true);
    }
    void editCurrentProperties() {
        if (auto* item=properties_->currentItem()) {
            while (item->parent()) item=item->parent();
            const auto part=item->data(0,Qt::UserRole).toByteArray();
            if (part=="trackerEnabled") toggleTracker();
            else if (!part.isEmpty()) editComponent(part,item->text(0),defaultComponent(part),item->data(0,Qt::UserRole+1).toBool());
            return;
        }
        if (tabs_->currentIndex()==0) editWorldSelection();
        else if (tabs_->currentIndex()==2) editSelectedProperties();
    }
    void editProperty(QTreeWidgetItem* item,int column) {
        if (column!=1 || trace_.isRunning()) return;
        if (item && (!item->data(1,PropertyFieldPath).toStringList().isEmpty() || item->data(1,PropertyTypeChoice).toBool())) {
            return;
        }
        while (item && item->parent()) item=item->parent();
        if (!item) return;
        const auto part=item->data(0,Qt::UserRole).toByteArray();
        if (part=="trackerEnabled") return;
        if (part.isEmpty()) return;
        editComponent(part,item->text(0),defaultComponent(part),item->data(0,Qt::UserRole+1).toBool());
    }
    struct PendingProperty {
        QByteArray revision,part,value;
        QString occurrence;
        QStringList fields;
        bool typeChoice=false;
    };
    void queuePropertyEdit(QTreeWidgetItem* item,int column) {
        if (!item || column!=1 || !editor_) return;
        const auto value=item->data(1,PropertyPendingValue);
        if (!value.isValid()) return;
        const auto fields=item->data(1,PropertyFieldPath).toStringList();
        const bool typeChoice=item->data(1,PropertyTypeChoice).toBool();
        if ((fields.isEmpty() && !typeChoice) || trace_.isRunning()) return;
        auto* top=item;
        while (top->parent()) top=top->parent();
        const auto part=top->data(0,Qt::UserRole).toByteArray();
        if (part.isEmpty()) return;
        const auto path=top->data(0,PropertyOwnerPath).toString();
        if (!top->data(0,Qt::UserRole+1).toBool() && path.isEmpty()) return;
        // Commit after the delegate has returned; publishing a revision
        // rebuilds the scene and property tree and invalidates their items.
        pendingProperty_=PendingProperty{editor_->project().bytes(),part,value.toString().toUtf8(),path,fields,typeChoice};
        QTimer::singleShot(0,this,&NativeWindow::applyPendingProperty);
    }
    void applyPendingProperty() {
        if (!pendingProperty_) return;
        const auto request=std::move(*pendingProperty_);
        pendingProperty_.reset();
        if (!editor_ || trace_.isRunning() || editor_->project().bytes()!=request.revision) {
            refreshProperties(); return;
        }
        QByteArray component;
        QString error;
        if (!editor_->componentText(request.occurrence,request.part,component,&error)) { warn(error); refreshProperties(); return; }
        if (component.isEmpty()) component=defaultComponent(request.part);
        const auto before=component;
        if (request.typeChoice && request.fields.isEmpty()) {
            if (!nativeComponentTypes(request.part).contains(QString::fromUtf8(request.value))) { refreshProperties(); return; }
            if (nativeComponentType(component)==request.value) return;
            component=request.value+" {}";
            if (request.part=="profileRT") {
                component=profileWithPreviousBounds(request.occurrence,request.value);
                if (component.isEmpty()) { warn("No valid previous profile bounds."); refreshProperties(); return; }
            }
            if (request.part=="shapeRT" && (request.value=="ShapeMesh" || request.value=="ShapeMapN"))
                if (!editNativeComponent(this,"Geometry",component,{QString::fromUtf8(request.value)})) { refreshProperties(); return; }
        } else if (!changeNativeProperty(component,request.fields,request.value,&error,request.typeChoice)) { warn(error); refreshProperties(); return; }
        if (before==component) { refreshProperties(); return; }
        auto candidate=editor_->clone();
        if (!replaceInspectedComponent(*candidate,request.occurrence,request.part,before,component,&error)) { warn(error); refreshProperties(); return; }
        if (request.typeChoice && request.fields.isEmpty())
            propertyExpansion_.insert(QString::fromUtf8(request.part),true);
        if (publish(std::move(candidate),true,false,true,{}, "Edit "+QString::fromUtf8(request.part)) && request.part=="camera") savedCamera();
    }
    void expandScene() { tree_->expandToDepth(1); }
    void queueSearch() { searchTimer_.start(); }
    bool filterItem(QTreeWidgetItem* item,const QString& query) {
        const bool self=query.isEmpty() || item->text(0).contains(query,Qt::CaseInsensitive);
        bool match=self;
        for (int k=0;k<item->childCount();++k)
            if (filterItem(item->child(k),self?QString{}:query)) match=true;
        item->setHidden(!match);
        if (!query.isEmpty() && match && !self) item->setExpanded(true);
        return match;
    }
    void filterScene() {
        const QSignalBlocker block(tree_);
        for (int k=0;k<tree_->topLevelItemCount();++k) filterItem(tree_->topLevelItem(k),search_->text().trimmed());
        // Hidden selections should not survive as invisible editing targets.
        for (const auto i:selectedIndices()) if (items_.at(i)->isHidden()) items_.at(i)->setSelected(false);
        selection();
    }
    void editWorldSelection() {
        switch (worldList_->currentRow()) {
        case 0: editLocation(); break;
        case 1: editSun(); break;
        case 2: editAir(); break;
        case 3: editTerrain(); break;
        case 4: editCamera(); break;
        default: break;
        }
    }
    void editSelectedProperties() {
        if (!editor_) return;
        const auto i=selected();
        if (!i) return;
        switch (editor_->scientific()->layout().node(*i).kind) {
        case ScientificLayout::Kind::Group: editTransform(); break;
        case ScientificLayout::Kind::Surface: {
            bool ok=false;
            const auto part=QInputDialog::getItem(this,"Surface properties","Component",
                {"Geometry","Profile","Optical material","Display material"},0,false,&ok);
            if (!ok) return;
            if (part=="Geometry") editShape();
            else if (part=="Profile") editProfile();
            else if (part=="Optical material") editOptical();
            else editDisplay();
            break;
        }
        case ScientificLayout::Kind::Other: {
            bool ok=false;
            const auto part=QInputDialog::getItem(this,"Tracker properties","Component",{"Armature","Target"},0,false,&ok);
            if (ok) { if (part=="Armature") editArmature(); else editTarget(); }
            break;
        }
        }
    }
    void editBody() {
        const auto i=selected();
        if (!i || !editor_ || trace_.isRunning()) return;
        const auto& meta=presentation_->metadata.occurrences.at(*i);
        if (meta.end-meta.begin>256000) { warn("Select a smaller subtree."); return; }
        bool ok=false;
        const auto value=QInputDialog::getMultiLineText(this,"Edit authored node body","Complete brace-delimited body:",QString::fromUtf8(selectedBody(*i)),&ok);
        if (!ok) return;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->replaceNodeBody(editor_->scientific()->layout().node(*i).path,value.toUtf8(),&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,{},"Edit Node Text");
    }
    void translate() {
        const auto i=selected();
        if (!i || !editor_ || trace_.isRunning()) return;
        const auto& n=editor_->scientific()->layout().node(*i);
        if (n.kind!=ScientificLayout::Kind::Group) { warn("Select a transform group."); return; }
        const auto p=n.localTransform.value_or(Transform::Identity).transformPoint({0,0,0});
        bool ok=false;
        const auto value=QInputDialog::getText(this,"Translation","Local X Y Z (metres)",QLineEdit::Normal,
            QString("%1 %2 %3").arg(p.x,0,'g',17).arg(p.y,0,'g',17).arg(p.z,0,'g',17),&ok);
        if (!ok) return;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->setTransformField(n.path,"translation",value,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,{},"Edit Translation");
    }
    QByteArray profileWithPreviousBounds(const QString& path,const QByteArray& type) const {
        const auto& layout=editor_->scientific()->layout();
        for (std::size_t k=0;k<layout.size();++k) {
            const auto& node=layout.node(k);
            if (node.path!=path || !node.profile) continue;
            const auto b=node.profile->getBox();
            if (!b.isValid()) return {};
            const auto a=b.min(),z=b.max();
            const auto hs=vec2d::max(a.abs(),z.abs());
            const auto x=QByteArray::number(a.x,'g',17), y=QByteArray::number(a.y,'g',17);
            const auto X=QByteArray::number(z.x,'g',17), Y=QByteArray::number(z.y,'g',17);
            const auto r=QByteArray::number(hs.min(),'g',17);
            if (type=="ProfileBox") return type+" { uSize "+QByteArray::number(2*hs.x,'g',17)+" vSize "+QByteArray::number(2*hs.y,'g',17)+" }";
            if (type=="ProfileRectangular") return type+" { uMin "+x+" uMax "+X+" vMin "+y+" vMax "+Y+" }";
            if (type=="ProfileCircular") return type+" { rMin 0 rMax "+r+" phiMin -180d phiMax 180d }";
            if (type=="ProfileRegular") return type+" { r "+r+" }";
            if (type=="ProfileTriangle") return type+" { a "+X+" "+y+" b "+x+" "+Y+" c "+x+" "+y+" }";
            if (type=="ProfilePolygon") return type+" { points [ "+X+" "+Y+", "+x+" "+Y+", "+x+" "+y+", "+X+" "+y+" ] }";
            return {};
        }
        return {};
    }
    bool replaceInspectedComponent(NativeProjectEditor& candidate,const QString& path,const QByteArray& part,
                                   const QByteArray& before,const QByteArray& value,QString* error) {
        const auto type=nativeComponentType(value);
        if (part!="shapeRT" || type==nativeComponentType(before))
            return candidate.replaceComponent(path,part,value,error);
        // As in the original inspector, changing geometry changes the
        // parameter domain. Update its default profile in the SAME revision.
        const auto profile=defaultSceneProfile(type);
        QByteArray kit,body;
        if (!candidate.copyNode(path,kit,body,error)) return false;
        QByteArray surface=kit+" "+body;
        if (!ScientificProjectReader::changeComponentFields(surface,{{"shapeRT",-1},{"profileRT",-1},{"materialRT",-1},{"material",-1}},
                {{"shapeRT",value},{"profileRT",profile}},error)) return false;
        return candidate.replaceNodeBody(path,surface.mid(surface.indexOf('{')),error);
    }
    void editComponent(const QByteArray& part,const QString& title,const QByteArray& fallback,bool world=false) {
        if (!editor_ || trace_.isRunning()) return;
        QString path;
        if (!world) {
            const auto i=selected();
            if (!i) { warn("Select the node to edit."); return; }
            path=editor_->scientific()->layout().node(*i).path;
        }
        QByteArray value;
        QString error;
        if (!editor_->componentText(path,part,value,&error)) { warn(error); return; }
        if (value.isEmpty()) value=fallback;
        const auto initial=value;
        if (!editNativeComponent(this,title,value,nativeComponentTypes(part)) || value==initial) return;
        auto candidate=editor_->clone();
        if (!replaceInspectedComponent(*candidate,path,part,initial,value,&error)) { warn(error); return; }
        if (publish(std::move(candidate),true,false,true,{}, "Edit "+title) && part=="camera") savedCamera();
    }
    void editTransform() { editComponent("transform","Transform (translation, rotation, scale)","TTransform { translation 0 0 0 rotation 0 0 1 0 scale 1 1 1 }"); }
    void editShape() { editComponent("shapeRT","Optical surface geometry","ShapePlanar {}"); }
    void editProfile() { editComponent("profileRT","Surface profile","ProfileBox { uSize 1 vSize 1 }"); }
    void editOptical() { editComponent("materialRT","Optical material","MaterialAbsorber {}"); }
    void editDisplay() { editComponent("material","Display material (does not change optics)","MaterialGL { diffuseColor 0.3 0.3 0.3 }"); }
    void editArmature() { editComponent("armature","Tracker armature","TrackerArmature2A {}"); }
    void toggleTracker() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || editor_->scientific()->layout().node(*i).kind!=ScientificLayout::Kind::Other) return;
        const bool current=presentation_->metadata.occurrences.at(*i).trackerEnabled;
        bool ok=false;
        const auto choice=QInputDialog::getItem(this,"Tracker","Enable tracker",{"TRUE","FALSE"},current?0:1,false,&ok);
        if (!ok || (choice=="TRUE")==current) return;
        QByteArray component="TrackerKit "+selectedBody(*i);
        QString error;
        if (!ScientificProjectReader::changeComponentFields(component,{{"armature",-1},{"target",-1},{"enabled",1},{"shape",1}},
            {{"enabled",choice.toUtf8()}},&error)) { warn(error); return; }
        auto candidate=editor_->clone();
        if (!candidate->replaceNodeBody(editor_->scientific()->layout().node(*i).path,component.mid(component.indexOf('{')),&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,{},"Change Tracker State");
    }
    void editTarget() { editComponent("target","Tracker target","TrackerTarget {}"); }
    void editWorldModel(const QByteArray& part,const QString& title) {
        if (!editor_ || trace_.isRunning() || scriptRunning()) return;
        QString error;
        auto candidate=editNativeWorldModel(this,*editor_,part,&error);
        if (candidate) publish(std::move(candidate),true,false,true,{},title);
        else if (!error.isEmpty()) warn(error);
    }
    void editSun() { editWorldModel("sun","Edit Sun"); }
    void calculateSun() {
        if (!editor_ || trace_.isRunning()) return;
        const auto& bytes=editor_->project().bytes();
        auto location=presentation_->metadata.worldComponents.value("location").text(bytes);
        if (location.isEmpty()) location="LocationNode {}";
        QMap<QByteArray,QByteArray> values,effective;
        QString error;
        if (!ScientificProjectReader::componentFields(location,{{"name",1},{"latitude",1},{"longitude",1}},values,&error,&effective)) { warn(error); return; }
        cSunCoordinates result{};
        if (!calculateNativeSun(this,effective.value("latitude").toDouble(),effective.value("longitude").toDouble(),&result)) return;
        const double elevation=90.-result.dZenithAngle;
        if (!std::isfinite(result.dAzimuth) || !std::isfinite(elevation)) { warn("Invalid solar position."); return; }
        if (QMessageBox::question(this,"Apply solar position",QString("Azimuth: %1°\nElevation: %2°\nApply to the authored sun? Location metadata will not be changed.")
            .arg(result.dAzimuth,0,'g',12).arg(elevation,0,'g',12))!=QMessageBox::Yes) return;
        auto sun=presentation_->metadata.worldComponents.value("sun").text(bytes);
        if (sun.isEmpty()) sun="SunKit {}";
        const QMap<QByteArray,int> sunSchema{{"position",-1},{"shape",-1},{"aperture",-1}};
        QMap<QByteArray,QByteArray> parts;
        if (!ScientificProjectReader::componentFields(sun,sunSchema,parts,&error)) { warn(error); return; }
        auto position=parts.value("position","SunPosition {}");
        if (!ScientificProjectReader::changeComponentFields(position,{{"azimuth",1},{"elevation",1},{"irradiance",1},{"trackable",1}},
            {{"azimuth",QByteArray::number(result.dAzimuth,'g',17)},{"elevation",QByteArray::number(elevation,'g',17)}},&error) ||
            !ScientificProjectReader::changeComponentFields(sun,sunSchema,{{"position",position}},&error)) { warn(error); return; }
        auto candidate=editor_->clone();
        if (!candidate->replaceComponent({},"sun",sun,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,{},"Set Sun Position");
    }
    void editAir() { editWorldModel("air","Edit Air"); }
    void editLocation() { editComponent("location","Geographic location","LocationNode {}",true); }
    void editTerrain() { editComponent("terrain","Terrain and grid","TerrainKit { grid GridNode { min -10 -10 0 max 10 10 0 } }",true); }
    void editCamera() { editComponent("camera","Saved camera","TCameraKit {}",true); }
    void editColour() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || editor_->scientific()->layout().node(*i).kind!=ScientificLayout::Kind::Surface) { warn("Select a surface."); return; }
        const auto& m=presentation_->metadata.occurrences.at(*i);
        const auto colour=QColorDialog::getColor(QColor::fromRgbF(m.diffuse.x,m.diffuse.y,m.diffuse.z),this,"Display colour");
        if (!colour.isValid()) return;
        const auto body=QStringLiteral("MaterialGL { diffuseColor %1 %2 %3 ambientColor %4 %5 %6 specularColor %7 %8 %9 emissiveColor %10 %11 %12 shininess %13 transparency %14 reverseNormals %15 }")
            .arg(colour.redF(),0,'g',9).arg(colour.greenF(),0,'g',9).arg(colour.blueF(),0,'g',9)
            .arg(m.ambient.x,0,'g',9).arg(m.ambient.y,0,'g',9).arg(m.ambient.z,0,'g',9)
            .arg(m.specular.x,0,'g',9).arg(m.specular.y,0,'g',9).arg(m.specular.z,0,'g',9)
            .arg(m.emissive.x,0,'g',9).arg(m.emissive.y,0,'g',9).arg(m.emissive.z,0,'g',9)
            .arg(m.shininess,0,'g',9).arg(m.transparency,0,'g',9).arg(m.reverseNormals?"TRUE":"FALSE");
        QString error;
        auto candidate=editor_->clone();
        if (!candidate->replaceComponent(editor_->scientific()->layout().node(*i).path,"material",body.toUtf8(),&error))
            { warn(error); return; }
        publish(std::move(candidate),true,false,true,{},"Change Display Colour");
    }
    void syncProjection() { const QSignalBlocker blocked(projectionAction_); projectionAction_->setChecked(!saved_.perspective); }
    void changeProjection() {
        if (!view_) return;
        endGesture();
        try {
            const bool perspective=!projectionAction_->isChecked();
            if (perspective==saved_.perspective) return;
            const double depth=embedded_filament::anchorDepth(saved_,view_->center());
            constexpr double rad=3.14159265358979323846/180;
            const double tangent=std::tan(saved_.angle*rad/2);
            auto next=saved_;
            if (!perspective)
                next.orthographicHeight=std::clamp(2*depth*tangent,0.001,1e9);
            else
                next.position=next.position+next.forward()*(depth-std::max(0.01,next.orthographicHeight/(2*tangent)));
            next.perspective=perspective; next.validate(); saved_=next; displayed_=false;
        } catch (const std::exception& e) { syncProjection(); statusBar()->showMessage(QString::fromUtf8(e.what()),4000); }
    }
    void orient(double azimuth,double elevation,bool anchor=false) {
        if (!view_) return;
        endGesture();
        try {
            saved_=embedded_filament::directionView(saved_,azimuth,elevation,anchor,*view_,viewport());
            displayed_=false;
        } catch (const std::exception& e) { statusBar()->showMessage(QString::fromUtf8(e.what()),4000); }
    }
    void topView() { orient(0,-90,true); }
    void northView() { orient(0,0); }
    void southView() { orient(180,0); }
    void eastView() { orient(90,0); }
    void westView() { orient(-90,0); }
    void zenithView() { orient(180,90); }
    void sunView() { if (presentation_) orient(presentation_->snapshot.world.azimuth,presentation_->snapshot.world.elevation); }
    void sunFromView() { if (presentation_) orient(presentation_->snapshot.world.azimuth-180,-presentation_->snapshot.world.elevation); }
    void defaultView() { saved_.azimuth=45; saved_.elevation=-35; fit(); }
    void aimSelected() {
        if (!editor_ || !view_) return;
        const auto i=selected();
        if (!i) return;
        const auto p=editor_->scientific()->layout().node(*i).worldTransform.transformPoint({0,0,0});
        endGesture();
        try { saved_=embedded_filament::aimCamera(saved_,{p.x,p.y,p.z},view_->bounds(),viewport()); displayed_=false; }
        catch (const std::exception& e) { statusBar()->showMessage(QString::fromUtf8(e.what()),4000); }
    }
    void navigationHelp() {
        QMessageBox::information(this,"Viewport navigation",
            "Left drag or Alt + left drag: orbit\nShift + left drag or middle drag: pan\n"
            "Ctrl + left drag: rotate in place\nAlt + Shift + left drag: anchored orbit\n"
            "Ctrl + Shift + left drag: anchored rotation\nShift + middle drag: horizontal movement\n"
            "Wheel: zoom at cursor; Ctrl/Alt + wheel: zoom at center\nShift + wheel: recenter and zoom\n"
            "Click: select; Ctrl + click: toggle selection\nCtrl/Shift in Scene tree: multiple selection\n"
            "Right click: view commands\nP: projection; Ctrl+Tab: drawing style\n"
            "Ctrl+/: fit all; Ctrl+.: aim at selection; Ctrl+,: default view");
    }
    void cycleStyle() { drawMode_=(drawMode_+1)%3; changeStyle(); }
    void drawMaterial() { drawMode_=TPP_DRAW_MATERIAL; changeStyle(); }
    void drawMesh() { drawMode_=TPP_DRAW_MESH; changeStyle(); }
    void drawBoth() { drawMode_=TPP_DRAW_BOTH; changeStyle(); }
    void changeStyle() {
        if (drawMaterialAction_) drawMaterialAction_->setChecked(drawMode_==TPP_DRAW_MATERIAL);
        if (drawMeshAction_) drawMeshAction_->setChecked(drawMode_==TPP_DRAW_MESH);
        if (drawBothAction_) drawBothAction_->setChecked(drawMode_==TPP_DRAW_BOTH);
        styleDirty_=true;
    }
    void changeOverlay() { overlayDirty_=true; }
    void runScript() {
        if (trace_.isRunning() || scriptRunning()) { warn("Finish the current operation first."); return; }
        const auto file=QFileDialog::getOpenFileName(this,"Run a script file",{},"Tonatiuh++ scripts (*.tnhpps);;All files (*)");
        if (file.isEmpty()) return;
        runScriptFile(file);
    }
    void editScript() { openScriptEditor({}); }
    std::pair<QByteArray,QString> scriptCurrentScene() const {
        return {editor_->project().bytes(),editor_->project().assetDirectory()};
    }
    bool acceptScriptScene(const QByteArray& bytes,const QString& base) {
        auto candidate=editor_->clone();
        QString error;
        if (base==editor_->project().assetDirectory()) {
            if (!candidate->restoreRevision(bytes,&error)) { warn(error); return false; }
        } else if (!candidate->loadBytes(bytes,&error,base)) { warn(error); return false; }
        const bool changedBase=base!=editor_->project().assetDirectory();
        if (!publish(std::move(candidate),true,changedBase,true,{},"Run Script")) return false;
        if (!changedBase) {
            if (presentation_->snapshot.world.camera) savedCamera(); else fit();
        }
        return true;
    }
    bool scriptRunning() const {
        return scriptProcess_.state()!=QProcess::NotRunning || (scriptEditor_ && scriptEditor_->isRunning());
    }
    bool canStartEditorScript() const {
        return !trace_.isRunning() && scriptProcess_.state()==QProcess::NotRunning;
    }
    void openScriptEditor(const QString& path) {
        if (scriptEditor_) {
            if (!path.isEmpty()) {
                if (scriptEditor_->isRunning()) { warn("Finish the current script first."); return; }
                if (!scriptEditor_->loadFile(path)) return;
            }
        } else {
            auto* dialog=new ScriptEditorDialog(this,scriptCliProgram(),std::bind_front(&NativeWindow::scriptCurrentScene,this),
                std::bind_front(&NativeWindow::acceptScriptScene,this),std::bind_front(&NativeWindow::canStartEditorScript,this));
            if (!path.isEmpty() && !dialog->loadFile(path)) { delete dialog; return; }
            scriptEditor_=dialog;
        }
        if (scriptEditor_->isMinimized()) scriptEditor_->showNormal();
        else scriptEditor_->show();
        scriptEditor_->raise();
        scriptEditor_->activateWindow();
    }
    static QString scriptCliProgram() {
#ifdef Q_OS_WIN
        const QString binary="tonatiuhpp-cli.exe";
#else
        const QString binary="tonatiuhpp-cli";
#endif
        const QDir application(QCoreApplication::applicationDirPath());
        for (const auto& relative:{binary,QStringLiteral("../../../")+binary,QStringLiteral("../../../bin/")+binary}) {
            const auto candidate=application.absoluteFilePath(relative);
            if (QFileInfo(candidate).isFile()) return candidate;
        }
        return {};
    }
    void runScriptFile(const QString& file) {
        if (trace_.isRunning() || scriptRunning()) { warn("Finish the current operation first."); return; }
        const auto program=scriptCliProgram();
        if (program.isEmpty()) { warn("Native CLI executable not found."); return; }
        scriptLog_->clear(); scriptDock_->show();
        scriptProcess_.setWorkingDirectory(QFileInfo(file).absolutePath());
        QStringList arguments{"run-script",file};
        QString error;
        const auto [bytes,base]=scriptCurrentScene();
        if (!scriptTransfer_.prepare(bytes,base,arguments,error)) { warn(error); return; }
        scriptProcess_.start(program,arguments);
    }
    void scriptOutput() {
        scriptLog_->appendPlainText(QString::fromLocal8Bit(scriptProcess_.readAllStandardOutput()));
        scriptLog_->appendPlainText(QString::fromLocal8Bit(scriptProcess_.readAllStandardError()));
    }
    void scriptFinished(int code,QProcess::ExitStatus status) {
        scriptOutput();
        scriptLog_->appendPlainText(QString("Script exit code: %1").arg(code));
        if (status!=QProcess::NormalExit || code!=0) return;
        QByteArray bytes; QString base,error;
        if (!scriptTransfer_.read(bytes,base,error)) { warn(error); return; }
        if (!scriptTransfer_.changed(bytes,base)) return;
        if (scriptCurrentScene()!=std::make_pair(scriptTransfer_.original(),scriptTransfer_.originalBase())) {
            warn("The open project changed while the script ran; its revision was not applied."); return;
        }
        acceptScriptScene(bytes,base);
    }
    void scriptError(QProcess::ProcessError) { scriptLog_->appendPlainText(scriptProcess_.errorString()); }
    void cancelScript() {
        if (scriptProcess_.state()!=QProcess::NotRunning) scriptProcess_.kill();
        if (scriptEditor_) scriptEditor_->stop();
    }
    void insertChild(const QByteArray& type,const QByteArray& body,const QString& base={}) {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i) return;
        const auto& parent=editor_->scientific()->layout().node(*i);
        if (parent.kind!=ScientificLayout::Kind::Group) { warn("Select a parent group."); return; }
        const auto name=uniqueSceneChildName(editor_->scientific()->layout(),*i,base.isEmpty()?QString(type=="TSeparatorKit"?"Node":type=="TrackerKit"?"Tracker":"Shape"):base);
        const auto parentPath=parent.path;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->appendChild(parentPath,name,type,body,&error)) { warn(error); return; }
        if (publish(std::move(candidate),true,false,true,parentPath,"Insert "+name)) {
            if (const auto current=selected()) items_[*current]->setExpanded(true);
            statusBar()->showMessage("Added "+name,3000);
        }
    }
    void insertGroup() { insertChild("TSeparatorKit","{ group Group {} }"); }
    void insertTracker() { insertChild("TrackerKit","{ enabled FALSE armature TrackerArmature2A {} target TrackerTarget {} }"); }
    void insertSurface() { insertChild("TShapeKit","{ shapeRT ShapePlanar {} profileRT ProfileBox {} materialRT MaterialAbsorber {} }"); }
    void insertArray() {
        if (!editor_ || trace_.isRunning() || scriptRunning()) return;
        if (copiedType_!="TSeparatorKit" && copiedType_!="TShapeKit") { warn("Copy an independent group or surface first."); return; }
        if (copiedRelative_ && QDir(copiedAssetDirectory_)!=QDir(editor_->project().assetDirectory())) {
            warn("Relative mesh assets require source and destination projects to share a directory."); return;
        }
        QDialog dialog(this); dialog.setWindowTitle("Create Optical Array");
        auto* form=new QFormLayout(&dialog);
        form->addRow(new QLabel("Copies the node into translated cells in the selected parent's local coordinates.",&dialog));
        QSpinBox* count[3]; QDoubleSpinBox* step[3];
        const char* axes[]={"X","Y","Z"};
        for (int k=0;k<3;++k) {
            count[k]=new QSpinBox(&dialog); count[k]->setRange(1,1000); count[k]->setValue(k==0?2:1);
            step[k]=new QDoubleSpinBox(&dialog); step[k]->setRange(-1e6,1e6); step[k]->setDecimals(6); step[k]->setValue(10.);
            form->addRow(QString(axes[k])+" copies",count[k]); form->addRow(QString(axes[k])+" spacing (m)",step[k]);
        }
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog); form->addRow(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if (dialog.exec()!=QDialog::Accepted) return;
        const qint64 total=qint64(count[0]->value())*count[1]->value()*count[2]->value();
        if (total>10000 || qint64(copiedBody_.size())*total>64*1024*1024) { warn("Array exceeds 10,000 copies or 64 MiB authored data."); return; }
        for (int k=0;k<3;++k)
            if (count[k]->value()>1 && step[k]->value()==0.) { warn("Repeated cells need nonzero spacing."); return; }
        QByteArray body="{ group Group {\n";
        int serial=0;
        for (int z=0;z<count[2]->value();++z) for (int y=0;y<count[1]->value();++y) for (int x=0;x<count[0]->value();++x) {
            const auto xyz=QByteArray::number(x*step[0]->value(),'g',17)+" "+QByteArray::number(y*step[1]->value(),'g',17)+" "+QByteArray::number(z*step[2]->value(),'g',17);
            body+="DEF Cell_"+QByteArray::number(++serial)+" TSeparatorKit { transform TTransform { translation "+xyz+
                " } group Group { DEF "+copiedName_.toUtf8()+" "+copiedType_+" "+copiedBody_+" } }\n";
        }
        body+="} }";
        insertChild("TSeparatorKit",body,"Array");
    }
    void insertHeliostatField() {
        if (!editor_ || trace_.isRunning() || scriptRunning()) return;
        const auto i=selected();
        if (!i || editor_->scientific()->layout().node(*i).kind!=ScientificLayout::Kind::Group) return;
        QDialog dialog(this); dialog.setWindowTitle("Create Heliostat Field"); dialog.resize(640,560);
        auto* form=new QFormLayout(&dialog);
        auto* positions=new QPlainTextEdit(&dialog);
        positions->setPlaceholderText("10 20 0\n20 20 0\n30 20 0");
        form->addRow("Local X Y Z (m), one row per heliostat",positions);
        QDoubleSpinBox* number[7];
        const char* labels[]={"Mirror width (m)","Mirror height (m)","Pivot height (m)","Reflectivity","Aim X (global m)","Aim Y (global m)","Aim Z (global m)"};
        const double values[]={6,4,3,.95,0,0,100};
        for (int k=0;k<7;++k) {
            number[k]=new QDoubleSpinBox(&dialog); number[k]->setDecimals(6);
            number[k]->setRange(k<3?.001:k==3?0.:-1e8,k==3?1.:1e8); number[k]->setValue(values[k]);
            form->addRow(labels[k],number[k]);
        }
        auto* slope=new QDoubleSpinBox(&dialog); slope->setRange(0,1000); slope->setDecimals(5); slope->setValue(2.);
        form->addRow("Slope error (mrad)",slope);
        auto* info=new QLabel("Creates planar, two-axis tracked optical surfaces. Enabled trackers follow the sun and aim point automatically.",&dialog);
        info->setWordWrap(true); form->addRow(info);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog); form->addRow(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if (dialog.exec()!=QDialog::Accepted) return;
        const QStringList lines=positions->toPlainText().split(QRegularExpression("[\r\n]+"),Qt::SkipEmptyParts);
        if (lines.isEmpty() || lines.size()>70000) { warn("Enter between 1 and 70,000 positions."); return; }
        std::vector<vec3d> coordinates;
        coordinates.reserve(std::size_t(lines.size()));
        int row=0;
        for (const auto& line:lines) {
            ++row;
            const auto fields=line.trimmed().split(QRegularExpression("[,;\\s]+"),Qt::SkipEmptyParts);
            if (fields.size()!=3) { warn(QString("Expected X Y Z on row %1.").arg(row)); return; }
            double xyz[3];
            for (int k=0;k<3;++k) {
                bool ok=false; xyz[k]=fields[k].toDouble(&ok);
                if (!ok || !std::isfinite(xyz[k]) || std::abs(xyz[k])>1e8) { warn(QString("Invalid coordinate on row %1.").arg(row)); return; }
            }
            coordinates.emplace_back(xyz[0],xyz[1],xyz[2]);
        }
        const auto parent=editor_->scientific()->layout().node(*i).path;
        const auto name=uniqueSceneChildName(editor_->scientific()->layout(),*i,"HeliostatField");
        auto candidate=editor_->clone(); QString error;
        if (!candidate->appendPlanarHeliostatField(parent,name,coordinates,number[0]->value(),number[1]->value(),
            number[2]->value(),number[3]->value(),slope->value()/1000.,
            {number[4]->value(),number[5]->value(),number[6]->value()},&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,parent+"/"+name,"Create Heliostat Field");
    }
    void renameNode() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (i && *i!=0) tree_->editItem(items_[*i],0);
    }
    void queueRename(QTreeWidgetItem* item,int column) {
        if (!item || column!=0 || !editor_) return;
        const auto i=std::size_t(item->data(0,Qt::UserRole).toULongLong());
        if (i==0 || i>=editor_->scientific()->layout().size()) return;
        const auto path=editor_->scientific()->layout().node(i).path;
        const auto old=path.section('/',-1),name=item->text(0);
        if (old==name) return;
        const QSignalBlocker blocker(tree_);
        item->setText(0,old);
        if (trace_.isRunning() || selected()!=i) return;
        renameRevision_=editor_->project().bytes();
        renamePath_=path; renameValue_=name;
        QTimer::singleShot(0,this,&NativeWindow::applyRename);
    }
    void applyRename() {
        const auto path=std::exchange(renamePath_,QString{});
        if (path.isEmpty() || !editor_ || trace_.isRunning() || editor_->project().bytes()!=renameRevision_) return;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->renameNode(path,renameValue_,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,path.left(path.lastIndexOf('/'))+"/"+renameValue_,"Rename "+path.section('/',-1));
    }
    void applyTreeMove() {
        if (!editor_ || trace_.isRunning() || scriptRunning() || editor_->project().bytes()!=treeMoveRevision_ ||
            treeMoveSource_.isEmpty() || treeMoveSource_==treeMoveBefore_) return;
        moveOccurrence(treeMoveSource_,treeMoveParent_,treeMoveBefore_);
    }
    void moveOccurrence(const QString& path,const QString& parent,const QString& before) {
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->moveNode(path,parent,before,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,parent+"/"+path.section('/',-1),"Move "+path.section('/',-1));
    }
    void moveToGroup() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        const auto& layout=editor_->scientific()->layout();
        const auto path=layout.node(*i).path;
        QStringList groups;
        for (std::size_t k=0;k<layout.size();++k) {
            const auto& node=layout.node(k);
            if (node.kind==ScientificLayout::Kind::Group && node.path!=path &&
                !node.path.startsWith(path+"/") && node.path!=path.left(path.lastIndexOf('/')))
                groups.append(node.path);
        }
        groups.removeDuplicates();
        if (groups.isEmpty()) { warn("No other destination group."); return; }
        bool ok=false;
        const auto parent=QInputDialog::getItem(this,"Move node","Destination group (local transform is retained; world placement may change)",
            groups,0,false,&ok);
        if (ok) moveOccurrence(path,parent,{});
    }
    void reorderSelected(bool up) {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        const auto& layout=editor_->scientific()->layout();
        auto* item=items_.at(*i);
        auto* parentItem=item->parent();
        if (!parentItem) return;
        const int row=parentItem->indexOfChild(item), count=parentItem->childCount();
        if ((up && row==0) || (!up && row+1>=count)) return;
        const auto path=layout.node(*i).path;
        const auto parent=path.left(path.lastIndexOf('/'));
        const int beforeRow=up?row-1:row+2;
        QString before;
        if (beforeRow<count) {
            const auto id=std::size_t(parentItem->child(beforeRow)->data(0,Qt::UserRole).toULongLong());
            before=layout.node(id).path;
        }
        moveOccurrence(path,parent,before);
    }
    void moveUp() { reorderSelected(true); }
    void moveDown() { reorderSelected(false); }
    void importComponent() {
        if (!editor_ || trace_.isRunning() || selectedIndices().size()>1) return;
        const auto& parent=editor_->scientific()->layout().node(selected().value_or(0));
        if (parent.kind!=ScientificLayout::Kind::Group) { warn("Select the destination group."); return; }
        const auto file=QFileDialog::getOpenFileName(this,"Import component",editor_->project().assetDirectory(),"Tonatiuh components (*.tcmp)");
        if (file.isEmpty()) return;
        bool ok=false;
        const auto name=QInputDialog::getText(this,"Import component","Unique child name",QLineEdit::Normal,QFileInfo(file).completeBaseName(),&ok);
        if (!ok) return;
        const auto parentPath=parent.path;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->importComponent(parentPath,name,file,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,parentPath+"/"+name,"Import "+name);
    }
    void exportComponent() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        const auto path=editor_->scientific()->layout().node(*i).path;
        auto file=QFileDialog::getSaveFileName(this,"Export component",QDir(editor_->project().assetDirectory()).filePath(path.section('/',-1)+".tcmp"),
            "Tonatiuh components (*.tcmp)");
        if (file.isEmpty()) return;
        if (QFileInfo(file).suffix().isEmpty()) file+=".tcmp";
        if (QFileInfo(file).suffix().compare("tcmp",Qt::CaseInsensitive)!=0) { warn("Choose a .tcmp file."); return; }
        // The native save dialog may have checked an extensionless name before
        // we appended the suffix, so confirm the actual destination.
        if (QFileInfo::exists(file) && QMessageBox::question(this,"Replace component","Replace the existing component file?")!=QMessageBox::Yes) return;
        QString error;
        if (!editor_->exportComponent(path,file,&error)) { warn(error); return; }
        statusBar()->showMessage("Component exported",3000);
    }
    void copyNode() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        QString error;
        QByteArray type,body;
        bool relative=false;
        if (!editor_->copyNode(editor_->scientific()->layout().node(*i).path,type,body,&error,&relative)) { warn(error); return; }
        copiedSourcePath_=editor_->scientific()->layout().node(*i).path;
        copiedRevision_=editor_->project().bytes();
        copiedName_=copiedSourcePath_.section('/',-1);
        copiedType_=std::move(type); copiedBody_=std::move(body);
        copiedRelative_=relative; copiedAssetDirectory_=editor_->project().assetDirectory();
        selection();
    }
    void cutNode() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        const auto path=editor_->scientific()->layout().node(*i).path;
        QByteArray type,body;
        QString error;
        bool relative=false;
        if (!editor_->copyNode(path,type,body,&error,&relative)) { warn(error); return; }
        auto candidate=editor_->clone();
        if (!candidate->removeNode(path,&error)) { warn(error); return; }
        if (publish(std::move(candidate),true,false,true,path.left(path.lastIndexOf('/')),"Cut "+path.section('/',-1))) {
            copiedSourcePath_.clear(); copiedRevision_.clear();
            copiedName_=path.section('/',-1);
            copiedType_=std::move(type); copiedBody_=std::move(body);
            copiedRelative_=relative; copiedAssetDirectory_=editor_->project().assetDirectory();
            selection();
        }
    }
    void pasteLink() {
        if (!editor_ || trace_.isRunning() || copiedType_!="TShapeKit" || copiedSourcePath_.isEmpty() ||
            (copiedRevision_!=editor_->project().bytes() || QDir(copiedAssetDirectory_)!=QDir(editor_->project().assetDirectory()))) { warn("Copy a named surface in the current revision first."); return; }
        const auto i=selected();
        if (!i) return;
        const auto parent=editor_->scientific()->layout().node(*i).path;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->linkSurface(copiedSourcePath_,parent,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,parent+"/"+copiedName_,"Paste Surface Link");
    }
    void unlinkSurface() {
        if (!editor_ || trace_.isRunning() || scriptRunning()) return;
        const auto i=selected(); if (!i) return;
        const auto path=editor_->scientific()->layout().node(*i).path;
        bool ok=false;
        const auto name=QInputDialog::getText(this,"Make Linked Surface Independent","New surface name",QLineEdit::Normal,
            path.section('/',-1)+"_Copy",&ok).trimmed();
        if (!ok) return;
        auto candidate=editor_->clone(); QString error;
        if (!candidate->unlinkSurface(path,name,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,path.left(path.lastIndexOf('/'))+"/"+name,"Make Surface Independent");
    }
    void pasteNode() {
        if (!editor_ || trace_.isRunning()) return;
        if (copiedType_.isEmpty()) { warn("Copy a node first."); return; }
        if (copiedRelative_ && QDir(copiedAssetDirectory_)!=QDir(editor_->project().assetDirectory())) {
            warn("Relative mesh assets require source and destination projects to share a directory."); return;
        }
        insertChild(copiedType_,copiedBody_,copiedName_);
    }
    void deleteNode() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        if (QMessageBox::question(this,"Delete node","Delete the selected occurrence and its children?")!=QMessageBox::Yes) return;
        auto candidate=editor_->clone();
        QString error;
        const auto path=editor_->scientific()->layout().node(*i).path;
        if (!candidate->removeNode(path,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,path.left(path.lastIndexOf('/')),"Delete "+path.section('/',-1));
    }
    void storeCamera() {
        if (!editor_ || trace_.isRunning() || !view_) return;
        const auto body=QStringLiteral("{ position %1 %2 %3 rotation %4 %5 perspective %6 angle %7 orthographicHeight %8 }")
            .arg(saved_.position.x,0,'g',17).arg(saved_.position.y,0,'g',17).arg(saved_.position.z,0,'g',17)
            .arg(saved_.azimuth,0,'g',17).arg(saved_.elevation,0,'g',17)
            .arg(saved_.perspective?"TRUE":"FALSE").arg(saved_.angle,0,'g',17).arg(saved_.orthographicHeight,0,'g',17);
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->setWorldCamera(body.toUtf8(),&error)) { warn(error); return; }
        publish(std::move(candidate),true,false,true,{},"Store Camera");
    }
    void syncUndo() {
        if (undoAction_) {
            undoAction_->setEnabled(!undo_.empty());
            undoAction_->setToolTip(undo_.empty()?"Undo":"Undo "+undo_.back().operation);
        }
        if (redoAction_) {
            redoAction_->setEnabled(!redo_.empty());
            redoAction_->setToolTip(redo_.empty()?"Redo":"Redo "+redo_.back().operation);
        }
        if (historyAction_) historyAction_->setEnabled(!undo_.empty() || !redo_.empty());
    }
    static void remember(std::deque<HistoryRevision>& history,const QByteArray& bytes,const QString& operation) {
        history.push_back({bytes,operation});
        qsizetype size=0;
        for (const auto& entry:history) size+=entry.bytes.size();
        while (history.size()>1 && (history.size()>32 || size>64*1024*1024)) {
            size-=history.front().bytes.size(); history.pop_front();
        }
    }
    void restoreHistory(int steps) {
        if (!editor_ || trace_.isRunning() || !steps) return;
        auto undo=undo_,redo=redo_;
        auto& from=steps<0?undo:redo;
        auto& to=steps<0?redo:undo;
        auto next=editor_->project().bytes();
        const int distance=std::abs(steps);
        if (std::size_t(distance)>from.size()) return;
        for (int i=0;i<distance;++i) {
            remember(to,next,from.back().operation);
            next=from.back().bytes;
            from.pop_back();
        }
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->restoreRevision(next,&error)) { warn(error); return; }
        if (!publish(std::move(candidate),next!=savedBytes_,false,false)) return;
        undo_=std::move(undo); redo_=std::move(redo); syncUndo();
    }
    void undo() { restoreHistory(-1); }
    void redo() { restoreHistory(1); }
    void clearHistory() {
        undo_.clear(); redo_.clear(); syncUndo();
    }
    void showHistory() {
        if (!editor_ || trace_.isRunning() || (undo_.empty() && redo_.empty())) return;
        QDialog dialog(this);
        dialog.setWindowTitle("Edit History"); dialog.resize(420,420);
        auto* layout=new QVBoxLayout(&dialog);
        auto* list=new QListWidget(&dialog);
        for (const auto& entry:undo_) list->addItem("Before "+entry.operation);
        const int current=int(undo_.size());
        auto* currentItem=new QListWidgetItem("Current Project",list);
        currentItem->setIcon(QIcon(":/images/about/Tonatiuh.ico"));
        for (auto it=redo_.crbegin();it!=redo_.crend();++it) list->addItem("After "+it->operation);
        list->setCurrentRow(current); layout->addWidget(list);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
        buttons->button(QDialogButtonBox::Ok)->setText("Restore");
        auto* clear=buttons->addButton("Clear History",QDialogButtonBox::DestructiveRole);
        connect(clear,&QPushButton::clicked,this,&NativeWindow::clearHistory);
        connect(clear,&QPushButton::clicked,&dialog,&QDialog::reject);
        layout->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if (dialog.exec()==QDialog::Accepted && list->currentRow()>=0)
            restoreHistory(list->currentRow()-current);
    }
    Viewport viewport() const {
        return {uint32_t(std::max(1,window_->width())),uint32_t(std::max(1,window_->height()))};
    }
    void fit() {
        if (!view_) return;
        try {
            endGesture();
            saved_=embedded_filament::viewAllCamera(saved_,view_->bounds(),viewport());
            displayed_=false;
        } catch (const std::exception& e) { warn(QString::fromUtf8(e.what())); }
    }
    void savedCamera() {
        if (!view_ || !presentation_->snapshot.world.camera) return;
        endGesture();
        saved_=*presentation_->snapshot.world.camera; syncProjection();
        displayed_=false;
    }
    QString bridgePath() const {
        const auto path=qEnvironmentVariable("TONATIUHPP_FILAMENT_BRIDGE");
        if (!path.isEmpty()) return path;
#if defined(Q_OS_WIN)
        const QString name="tonatiuhpp-filament-bridge.dll";
#elif defined(Q_OS_MACOS)
        const QString name="libtonatiuhpp-filament-bridge.dylib";
#else
        const QString name="libtonatiuhpp-filament-bridge.so";
#endif
        return QDir(QCoreApplication::applicationDirPath()).filePath("filament/"+name);
    }
    void initialize() {
        const auto platform=QGuiApplication::platformName();
        if (platform!="windows" && platform!="cocoa" && platform!="xcb") throw std::runtime_error("Native Filament window requires Windows, Cocoa or X11/xcb.");
        const QFileInfo file(bridgePath());
        if (!file.isFile()) throw std::runtime_error(("Missing Filament bridge: "+file.absoluteFilePath()).toStdString());
        if (!library_.isLoaded()) {
            library_.setFileName(file.absoluteFilePath()); library_.setLoadHints(QLibrary::PreventUnloadHint);
            if (!library_.load()) throw std::runtime_error(library_.errorString().toStdString());
        }
        const auto entry=reinterpret_cast<TppFilamentBridgeEntryV5>(library_.resolve("tpp_filament_bridge_v5"));
        api_=entry?entry():nullptr;
        if (!api_ || api_->version!=TPP_FILAMENT_BRIDGE_VERSION || api_->struct_size!=sizeof(TppFilamentBridgeV5) ||
            !api_->create || !api_->destroy || !api_->render || !api_->select || !api_->replace_scene || !api_->resolved_api || !api_->atmosphere)
            throw std::runtime_error("Incompatible Filament bridge.");
        const auto backend=qEnvironmentVariable("TONATIUHPP_FILAMENT_BACKEND").toLower();
        uint32_t requested=TPP_API_AUTO;
        if (backend=="opengl") requested=TPP_API_OPENGL;
        else if (backend=="vulkan") requested=TPP_API_VULKAN;
        else if (backend=="metal") requested=TPP_API_METAL;
        else if (!backend.isEmpty() && backend!="auto") throw std::runtime_error("Unsupported Filament backend request.");
        char error[1024]{};
        session_=api_->create(reinterpret_cast<void*>(window_->winId()),file.absolutePath().toUtf8().constData(),
            presentation_->bytes.constData(),uint64_t(presentation_->bytes.size()),requested,error,sizeof(error));
        if (!session_) throw std::runtime_error(error[0]?error:"Filament initialization failed.");
        const auto resolved=api_->resolved_api(session_);
        if (!resolved || (requested && requested!=resolved)) throw std::runtime_error("Unexpected Filament backend.");
        selectionDirty_=true; atmosphereDirty_=true; styleDirty_=true; overlayDirty_=true;
        statusBar()->showMessage(QString("Filament %1 | %2 authored surfaces | saved placements")
            .arg(resolved==TPP_API_VULKAN?"Vulkan":resolved==TPP_API_OPENGL?"OpenGL":"Metal").arg(qulonglong(presentation_->snapshot.authoredCount)));
    }
    void retryRenderer() { release(); failed_=false; }
    void atmosphere() { atmosphereDirty_=true; }
    bool canTrace() {
        if (!editor_ || trace_.isRunning() || scriptRunning()) {
            warn("Finish the current operation first."); return false;
        }
        return true;
    }
    bool fluxEligible(std::size_t i) const {
        const auto& node=presentation_->document->layout().node(i);
        const auto type=presentation_->metadata.occurrences.at(i).shapeType;
        if (node.shape && node.profile && (type=="ShapeSphere" || type=="ShapeCylinder")) {
            const auto box=node.profile->getBox();
            constexpr double pi=3.14159265358979323846, tolerance=1e-6;
            if (box.min().x < -pi-tolerance || box.max().x > pi+tolerance ||
                (type=="ShapeSphere" && (box.min().y < -pi/2-tolerance || box.max().y > pi/2+tolerance)))
                return false;
        }
        return node.kind==ScientificLayout::Kind::Surface && node.shape && node.profile && node.material &&
            (type=="ShapePlanar" || type=="ShapeParabolic" || type=="ShapeElliptic" || type=="ShapeHyperbolic" ||
             type=="ShapeSphere" || (dynamic_cast<const CylinderSurfaceGeometry*>(node.shape.get()) &&
                 static_cast<const CylinderSurfaceGeometry*>(node.shape.get())->capMask()==CylinderSurfaceGeometry::none)) &&
            (dynamic_cast<const BoxProfileGeometry*>(node.profile.get()) ||
             dynamic_cast<const RectangularProfileGeometry*>(node.profile.get()));
    }
    void refreshAnalysisContext(bool reset,bool useSelection=false) {
        if (!presentation_ || (!powerDialog_ && !fluxDialog_)) return;
        const auto& layout=presentation_->document->layout();
        QMap<QString,int> catalog;
        QStringList fluxPaths;
        try {
            const auto counts=NativeScientificSession::catalog(layout);
            for (auto i:layout.traceLeaves()) {
                const auto& path=layout.node(i).path;
                catalog[path]=counts.value(path);
                if (counts.value(path)==1 && fluxEligible(i)) fluxPaths.append(path);
            }
        } catch (const std::exception&) { catalog.clear(); fluxPaths.clear(); }
        if (powerDialog_) powerDialog_->setContext(editor_->sourcePath(),dirty_ || editor_->sourcePath().isEmpty(),
            catalog,reset);
        QString path;
        if (useSelection) if (const auto i=selected()) path=layout.node(*i).path;
        if (fluxDialog_) fluxDialog_->setContext(fluxPaths,path,reset);
    }
    void trace() {
        if (!canTrace()) return;
        QStringList available,selectedPaths;
        const auto& layout=presentation_->document->layout();
        const auto surfaces=selectedSurfaceOccurrences(layout,selectedIndices());
        try {
            const auto counts=NativeScientificSession::catalog(layout);
            for (auto i:layout.traceLeaves()) {
                const auto& path=layout.node(i).path;
                if (counts.value(path)!=1) continue;
                available.append(path);
                if (std::binary_search(surfaces.begin(),surfaces.end(),i)) selectedPaths.append(path);
            }
        } catch (const std::exception& e) { warn(QString::fromUtf8(e.what())); return; }
        NativeRayTracingDialog options(this,"Ray tracing",true,true,available,selectedPaths,history_ && !history_->lengths.empty());
        if (options.exec()!=QDialog::Accepted) return;
        const auto config=options.config();
        const bool append=options.appendScreen();
        if (append && (historySeeds_.contains(qulonglong(config.masterSeed)) || options.screenRays()==0)) {
            warn("Append requires an unused seed and a positive screen ray count."); return;
        }
        if (append && history_->points.size()>=65536) {
            warn("Screen sample is full. Select New to replace it."); return;
        }
        pendingScreenAppend_=append;
        startTrace(std::make_unique<ScientificDocument>(*presentation_->document),config,
            options.photons(),{},options.screenRays(),false,{});
    }
    void traceFlux() {
        if (!fluxDialog_) {
            fluxDialog_=new NativeFluxDialog(this);
            connect(fluxDialog_,&NativeFluxDialog::runRequested,this,&NativeWindow::startFlux);
        }
        refreshAnalysisContext(false,true);
        fluxDialog_->show(); fluxDialog_->raise(); fluxDialog_->activateWindow();
    }
    void tracePower() {
        bool first=!powerDialog_;
        if (first) {
            powerDialog_=new NativePowerDialog(this);
            connect(powerDialog_,&NativePowerDialog::runRequested,this,&NativeWindow::startPower);
            connect(powerDialog_,&NativePowerDialog::addSelectedRequested,this,&NativeWindow::addPowerTargets);
        }
        refreshAnalysisContext(first);
        powerDialog_->show(); powerDialog_->raise(); powerDialog_->activateWindow();
    }
    void addPowerTargets(bool front) {
        refreshAnalysisContext(false);
        QStringList paths;
        const auto& layout=presentation_->document->layout();
        const auto surfaces=selectedSurfaceOccurrences(layout,selectedIndices());
        try {
            for (auto i:layout.traceLeaves())
                if (std::binary_search(surfaces.begin(),surfaces.end(),i)) paths.append(layout.node(i).path);
        } catch (const std::exception& e) { powerDialog_->failed(QString::fromUtf8(e.what())); return; }
        powerDialog_->appendSelected(paths,front);
    }
    void startPower(const SimulationConfig& config,const QString& output) {
        if (!canTrace()) return;
        QString error;
        if (!SurfacePowerFiles::validateNewResultDirectory(output,&error)) { powerDialog_->failed(error); return; }
        auto document=std::make_unique<ScientificDocument>(*presentation_->document);
        if (startTrace(std::move(document),config,{}, {},0,true,output)) powerDialog_->setBusy(true);
    }
    void startFlux(const SimulationConfig& config,const QString& path,bool front,int nu,int nv,bool append) {
        if (!canTrace()) return;
        if (append && (!fluxSeries_ || fluxSeries_->path!=path || fluxSeries_->front!=front ||
            fluxNu_!=nu || fluxNv_!=nv || fluxSunWidth_!=config.sunWidthDivisions ||
            fluxSunHeight_!=config.sunHeightDivisions)) {
            fluxDialog_->failed("Append requires an unchanged scene, target, side and grids. Uncheck Append to start a new analysis."); return;
        }
        auto runConfig=config;
        if (append) {
            const auto seed=GuiTraceSeed::nextUnused(config.masterSeed,fluxSeeds_);
            if (!seed) { fluxDialog_->failed("No unused seed is available. Start a new analysis."); return; }
            runConfig.masterSeed=*seed;
        }
        auto document=std::make_unique<ScientificDocument>(*presentation_->document);
        const auto& layout=document->layout();
        try {
            const auto counts=NativeScientificSession::catalog(layout);
            if (counts.value(path)!=1) { fluxDialog_->failed("Missing or ambiguous target."); return; }
            const auto leaves=layout.traceLeaves();
            for (std::size_t k=0;k<leaves.size();++k) {
                const auto i=leaves[k];
                const auto& node=layout.node(i);
                if (node.path!=path || !fluxEligible(i)) continue;
                auto capture=std::make_shared<NativeFluxCapture>();
                capture->id=static_cast<::OccurrenceId>(k)+2;
                capture->front=front; capture->path=path; capture->shape=node.shape;
                QString error;
                const auto domain=node.profile->getBox().size();
                const bool sphere=dynamic_cast<const SphereSurfaceGeometry*>(node.shape.get());
                const bool cylinder=dynamic_cast<const CylinderSurfaceGeometry*>(node.shape.get());
                constexpr double thirtyDegrees=3.14159265358979323846/6.;
                if (((sphere || cylinder) && domain.x/nu>thirtyDegrees+1e-7) ||
                    (sphere && domain.y/nv>thirtyDegrees+1e-7)) {
                    fluxDialog_->failed("Angular cells must span at most 30 degrees. Increase grid resolution."); return;
                }
                if (!capture->grid.initialize(*node.shape,node.profile->getBox(),node.worldTransform,nu,nv,&error)) {
                    fluxDialog_->failed(error); return;
                }
                pendingFluxAppend_=append; pendingFluxNu_=nu; pendingFluxNv_=nv;
                pendingFluxSunWidth_=config.sunWidthDivisions; pendingFluxSunHeight_=config.sunHeightDivisions;
                if (startTrace(std::move(document),runConfig,{},capture,0,false,{}))
                    fluxDialog_->setBusy(true);
                return;
            }
        } catch (const std::exception& e) { fluxDialog_->failed(QString::fromUtf8(e.what())); return; }
        fluxDialog_->failed("Target is not an eligible traceable surface.");
    }
    bool startTrace(std::unique_ptr<ScientificDocument> document,const SimulationConfig& config,
                    const NativePhotonExportOptions& photons,std::shared_ptr<NativeFluxCapture> fluxCapture,
                    int screenRays,bool integrated,const QString& output) {
        QString error;
        pendingHistory_.reset(); pendingFlux_=fluxCapture;
        ScientificRayTracer::HistoryCallback capture;
        if (screenRays>0) {
            pendingHistory_=std::make_shared<DisplayHistory>(screenRays);
            capture=CaptureDisplayHistory{pendingHistory_};
        }
        traceSource_=editor_->sourcePath(); traceInMemory_=dirty_ || traceSource_.isEmpty();
        traceSeed_=config.masterSeed;
        pendingIntegrated_=integrated; pendingPowerOutput_=output;
        ScientificRayTracer::HitCallback hit;
        if (fluxCapture) hit=CaptureFluxHit{fluxCapture};
        if (!trace_.prepare(std::move(document),config,&error,std::move(hit),photons,std::move(capture)) || !trace_.start(&error)) {
            pendingFlux_.reset(); pendingHistory_.reset();
            if (integrated) powerDialog_->failed(error);
            else if (fluxCapture) fluxDialog_->failed(error);
            else warn(error);
            return false;
        }
        // Retain prior display until the new run succeeds.
        progress_=new QProgressDialog("Tracing rays...", "Cancel",0,trace_.progressMaximum(),this);
        progress_->setWindowTitle("Ray tracing"); progress_->setWindowModality(Qt::NonModal);
        progress_->setAutoClose(false); progress_->setAutoReset(false); progress_->setMinimumDuration(0);
        connect(progress_,&QProgressDialog::canceled,this,&NativeWindow::cancel);
        progress_->show();
        statusBar()->showMessage("Scientific ray tracing...");
        return true;
    }
    void cancel() {
        if (trace_.isRunning()) {
            trace_.cancel();
            statusBar()->showMessage("Cancelling ray tracing...");
        }
    }
    void completeFlux(const std::shared_ptr<NativeFluxCapture>& flux,const RayTraceExecutorResult& r) {
        QString error;
        qulonglong rays=r.raysTraced;
        const double input=r.inputPowerWatts();
        if (!rays || !std::isfinite(input) || input<0.) { fluxDialog_->failed("Invalid completed illumination."); return; }
        if (pendingFluxAppend_) {
            if (!fluxSeries_ || input!=fluxInputPower_ || rays>std::numeric_limits<qulonglong>::max()-fluxRays_ ||
                !flux->grid.merge(fluxSeries_->grid,&error)) {
                fluxDialog_->failed(error.isEmpty()?QString("Cannot combine different illumination or overflowing ray counts."):error); return;
            }
            rays+=fluxRays_;
        }
        // Keep counts for the next run; only finish a separate copy.
        auto normalized=flux->grid;
        FluxGridComputationResult grid;
        const double power=pendingFluxAppend_?input/double(rays):r.powerPerRay;
        if (!normalized.finish(power,&grid,&error)) { fluxDialog_->failed(error); return; }
        if (!pendingFluxAppend_) fluxSeeds_.clear();
        fluxSeeds_.insert(qulonglong(traceSeed_)); fluxSeries_=flux;
        fluxRays_=rays; fluxInputPower_=input;
        fluxNu_=pendingFluxNu_; fluxNv_=pendingFluxNv_;
        fluxSunWidth_=pendingFluxSunWidth_; fluxSunHeight_=pendingFluxSunHeight_;
        const bool sphere=dynamic_cast<const SphereSurfaceGeometry*>(flux->shape.get())!=nullptr;
        const bool angular=sphere || dynamic_cast<const CylinderSurfaceGeometry*>(flux->shape.get());
        fluxDialog_->completed(std::move(grid),flux->path,flux->front,rays,qulonglong(traceSeed_),angular?"rad":"m",sphere?"rad":"m");
    }
    void tick() {
        if (trace_.isRunning() && progress_ && !progress_->wasCanceled())
            progress_->setValue(trace_.progressValue());
        if (trace_.isRunning() && trace_.hasFinished()) {
            QString error;
            const bool completed=trace_.waitForFinished(&error);
            if (progress_) { progress_->hide(); progress_->deleteLater(); progress_=nullptr; }
            if (!completed) {
                if (pendingIntegrated_) powerDialog_->failed(error);
                else if (pendingFlux_) fluxDialog_->failed(error);
                else if (trace_.state()!=NativeScientificSession::State::Cancelled) warn(error);
                pendingHistory_.reset(); pendingFlux_.reset(); statusBar()->showMessage(error);
            }
            else {
                const auto& r=trace_.result();
                if (!pendingIntegrated_ && !pendingFlux_) {
                    if (pendingScreenAppend_ && history_ && pendingHistory_) {
                        std::size_t offset=0;
                        for (const auto length:pendingHistory_->lengths) {
                            if (history_->points.size()+length>65536) break;
                            history_->points.insert(history_->points.end(),pendingHistory_->points.begin()+offset,
                                pendingHistory_->points.begin()+offset+length);
                            history_->lengths.push_back(length); offset+=length;
                        }
                    } else { history_=std::move(pendingHistory_); historySeeds_.clear(); }
                    historySeeds_.insert(qulonglong(traceSeed_)); pendingHistory_.reset(); overlayDirty_=true;
                }
                if (!pendingIntegrated_ && !pendingFlux_ && history_ && !history_->lengths.empty())
                    raysAction_->setChecked(true);
                statusBar()->showMessage(QString("Ray tracing complete | %1 rays | %2 s | %3 sampled ray histories | Input solar power: %4 W")
                    .arg(r.raysTraced).arg(r.elapsedSeconds,0,'g',9)
                    .arg(qulonglong(!pendingIntegrated_ && !pendingFlux_ && history_?history_->lengths.size():0)).arg(r.inputPowerWatts(),0,'g',12));
                if (auto flux=std::move(pendingFlux_)) {
                    bool counted=false;
                    for (const auto& target:r.surfacePower)
                        if (target.surfaceUrl==flux->path && target.isFront==flux->front)
                            counted=target.counts.incident()==qulonglong(flux->grid.hits());
                    if (!flux->error.isEmpty()) fluxDialog_->failed(flux->error);
                    else if (!counted) fluxDialog_->failed("Flux hit tally differs from the scientific incident count; no grid published.");
                    else completeFlux(flux,r);

                } else if (pendingIntegrated_) {
                    const bool saved=SurfacePowerFiles::saveSurfacePowerResults(pendingPowerOutput_,traceSource_,
                        traceSeed_,true,false,r,&error,true,traceInMemory_,traceSource_);
                    powerDialog_->completed(r,saved?pendingPowerOutput_:QString{},error);
                }
            }
        }
        if (failed_ || !view_ || !window_->isExposed()) return;
        try {
            if (!session_) initialize();
            char error[1024]{};
            if (selectionDirty_) {
                if (!api_->select(session_,ids_.data(),uint64_t(ids_.size()),error,sizeof(error)))
                    throw std::runtime_error(error[0]?error:"Selection failed.");
                selectionDirty_=false;
            }
            if (atmosphereDirty_) {
                if (!api_->atmosphere(session_,skyAction_->isChecked(),hazeAction_->isChecked(),error,sizeof(error)))
                    throw std::runtime_error(error[0]?error:"Atmosphere display update failed.");
                atmosphereDirty_=false;
            }
            if (overlayDirty_) {
                const uint32_t flags=(raysAction_->isChecked()?TPP_SHOW_RAYS:0)|(photonsAction_->isChecked()?TPP_SHOW_PHOTONS:0);
                if (!api_->overlay(session_,history_?history_->points.data():nullptr,history_?history_->points.size():0,
                    history_?history_->lengths.data():nullptr,history_?history_->lengths.size():0,flags,error,sizeof(error)))
                    throw std::runtime_error(error[0]?error:"Ray display update failed.");
                overlayDirty_=false;
            }
            if (styleDirty_) {
                if (!api_->style(session_,drawMode_,aimAction_->isChecked(),error,sizeof(error))) throw std::runtime_error(error[0]?error:"Display style failed.");
                styleDirty_=false;
            }
            const auto nextCamera=view_->savedCamera(saved_,viewport());
            const auto camera=bridgeCamera(nextCamera);
            const auto width=uint32_t(std::max(1,qRound(window_->width()*window_->devicePixelRatio())));
            const auto height=uint32_t(std::max(1,qRound(window_->height()*window_->devicePixelRatio())));
            const auto result=api_->render(session_,&camera,width,height,error,sizeof(error));
            if (result==TPP_FRAME_ERROR) throw std::runtime_error(error[0]?error:"Filament render failed.");
            if (result==TPP_FRAME_SUBMITTED) { camera_=nextCamera; displayedWidth_=window_->width(); displayedHeight_=window_->height(); displayed_=true; }
        } catch (const std::exception& e) {
            release(); failed_=true;
            statusBar()->showMessage(QString("Filament unavailable: %1").arg(QString::fromUtf8(e.what())));
        }
    }
    std::optional<PendingProperty> pendingProperty_;
    QByteArray copiedType_,copiedBody_,copiedRevision_;
    QString copiedSourcePath_;
    QString copiedName_;
    QByteArray renameRevision_,treeMoveRevision_;
    QString treeMoveSource_,treeMoveParent_,treeMoveBefore_;
    QString renamePath_,renameValue_;
    QString copiedAssetDirectory_;
    bool copiedRelative_=false;
    QSplitter *split_=nullptr,*inspector_=nullptr;
    QAction *projectionAction_=nullptr,*aimAction_=nullptr;
    uint32_t drawMode_=TPP_DRAW_MATERIAL;
    bool styleDirty_=true,overlayDirty_=true;
    QAction *raysAction_=nullptr,*photonsAction_=nullptr;
    std::shared_ptr<DisplayHistory> pendingHistory_,history_;
    QSet<qulonglong> historySeeds_;
    bool pendingScreenAppend_=false;
    QProgressDialog* progress_=nullptr;
    bool pendingIntegrated_=false;
    std::shared_ptr<NativeFluxCapture> pendingFlux_,fluxSeries_;
    QSet<qulonglong> fluxSeeds_;
    qulonglong fluxRays_=0;
    double fluxInputPower_=0.;
    bool pendingFluxAppend_=false;
    int fluxNu_=0,fluxNv_=0,fluxSunWidth_=0,fluxSunHeight_=0;
    int pendingFluxNu_=0,pendingFluxNv_=0,pendingFluxSunWidth_=0,pendingFluxSunHeight_=0;
    QString traceSource_;
    std::uint64_t traceSeed_=0;
    bool traceInMemory_=false;
    QString pendingPowerOutput_;
    NativeFluxDialog* fluxDialog_=nullptr;
    NativePowerDialog* powerDialog_=nullptr;
    QPointer<ScriptEditorDialog> scriptEditor_;
    ScriptSceneTransfer scriptTransfer_;
    QProcess scriptProcess_;
    QPlainTextEdit* scriptLog_=nullptr;
    QDockWidget* scriptDock_=nullptr;
    QAction* skyAction_=nullptr;
    QAction* hazeAction_=nullptr;
    bool atmosphereDirty_=true;
    struct Gesture {
        SavedCamera start;
        QPointF pressed;
        Viewport size;
        embedded_filament::DragMode mode=embedded_filament::DragMode::Orbit;
        bool glide=false;
        std::optional<Vec3> anchor,cursorAnchor,rotationRay;
    };
    std::optional<Gesture> gesture_;
    QMenu* viewMenu_=nullptr,*recentMenu_=nullptr,*sceneMenu_=nullptr;
    QAction *aimSelectedAction_=nullptr,*fluxAction_=nullptr,*powerAction_=nullptr;
    QAction *pasteAction_=nullptr,*pasteLinkAction_=nullptr,*insertTrackerAction_=nullptr,*bodyAction_=nullptr;
    QAction *drawMaterialAction_=nullptr,*drawMeshAction_=nullptr,*drawBothAction_=nullptr;
    QList<QAction*> groupActions_,childActions_,surfaceActions_;
    QList<QToolButton*> singleTools_;
    QTreeWidget* tree_=nullptr;
    QIcon groupIcon_,surfaceIcon_,trackerIcon_;
    IfwUpdateService* updateService_=nullptr;
    QPushButton* propertiesButton_=nullptr;
    QTreeWidget* properties_=nullptr,*resources_=nullptr;
    QHash<QString,bool> propertyExpansion_;
    QString propertyOwner_;
    QTabWidget* tabs_=nullptr;
    QLabel* propertyTitle_=nullptr;
    ViewportWindow* window_=nullptr;
    QTimer timer_;
    QLibrary library_;
    const TppFilamentBridgeV5* api_=nullptr;
    void* session_=nullptr;
    std::unique_ptr<NativeProjectEditor> editor_;
    std::deque<HistoryRevision> undo_,redo_;
    QByteArray savedBytes_;
    QAction *undoAction_=nullptr,*redoAction_=nullptr,*historyAction_=nullptr;
    QLineEdit* search_=nullptr;
    QListWidget* worldList_=nullptr;
    QTimer searchTimer_;
    std::unique_ptr<NativePresentation> presentation_;
    std::unique_ptr<SnapshotView> view_;
    std::vector<QTreeWidgetItem*> items_;
    std::vector<uint64_t> ids_;
    CameraState camera_{};
    int displayedWidth_=0, displayedHeight_=0;
    SavedCamera saved_{{0,-10,10},45,-35,true,30,1000};
    bool dirty_=false,selectionDirty_=true,failed_=false,displayed_=false;
    NativeScientificSession trace_;
};
void SceneTree::dropEvent(QDropEvent* event)
{
    const auto selected=selectedItems();
    auto* target=itemAt(event->position().toPoint());
    if (event->source()!=this || selected.size()!=1 || !target || target==selected.front()) {
        event->ignore(); return;
    }
    const auto position=dropIndicatorPosition();
    QTreeWidgetItem* parent=nullptr;
    QTreeWidgetItem* before=nullptr;
    if (position==OnItem && (target->flags()&Qt::ItemIsDropEnabled)) parent=target;
    else if (position==AboveItem || position==BelowItem) {
        parent=target->parent();
        if (parent) {
            const int row=parent->indexOfChild(target)+(position==BelowItem?1:0);
            if (row<parent->childCount()) before=parent->child(row);
        }
    }
    if (!parent) { event->ignore(); return; }
    owner_->queueTreeMove(occurrenceId(selected.front()),occurrenceId(parent),before?std::optional<std::size_t>(occurrenceId(before)):std::nullopt);
    // Qt must not perform an independent move or remove the dragged item.
    event->ignore();
}

void ViewportWindow::cancelGesture() {
    button_=Qt::NoButton; dragging_=false; unsetCursor();
    if (owner_) owner_->endGesture();
}
bool ViewportWindow::event(QEvent* e) {
    if (e->type()==QEvent::FocusOut || e->type()==QEvent::UngrabMouse) cancelGesture();
    if (owner_ && e->type()==QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent*>(e)->surfaceEventType()==QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
        cancelGesture(); owner_->release();
    }
    return QWindow::event(e);
}
void ViewportWindow::mousePressEvent(QMouseEvent* e) {
    if (!owner_) return;
    if (e->button()==Qt::RightButton) { cancelGesture(); owner_->viewportMenu(e->globalPosition().toPoint()); e->accept(); return; }
    if (e->button()!=Qt::LeftButton && e->button()!=Qt::MiddleButton) { QWindow::mousePressEvent(e); return; }
    if (button_!=Qt::NoButton) return;
    requestActivate();
    button_=e->button(); modifiers_=e->modifiers(); start_=e->position(); dragging_=false;
    owner_->beginGesture(start_,button_,modifiers_);
    e->accept();
}
void ViewportWindow::mouseMoveEvent(QMouseEvent* e) {
    if (!owner_ || button_==Qt::NoButton) return;
    if (!e->buttons().testFlag(button_)) { cancelGesture(); return; }
    if (!dragging_ && (e->position()-start_).manhattanLength()<QApplication::startDragDistance()) return;
    if (!dragging_) {
        dragging_=true;
        setCursor(QCursor(button_==Qt::MiddleButton || modifiers_.testFlag(Qt::ShiftModifier)
                          ? Qt::ClosedHandCursor : Qt::SizeAllCursor));
    }
    owner_->drag(e->position()); e->accept();
}
void ViewportWindow::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button()!=button_) return;
    const bool pick=button_==Qt::LeftButton && !dragging_ &&
        !(modifiers_ & (Qt::AltModifier|Qt::ShiftModifier)) &&
        (e->position()-start_).manhattanLength()<QApplication::startDragDistance();
    const bool toggle=modifiers_.testFlag(Qt::ControlModifier);
    cancelGesture();
    if (pick && owner_) owner_->pick(e->position(),toggle);
    e->accept();
}
void ViewportWindow::wheelEvent(QWheelEvent* e) {
    if (!owner_) return;
    const auto delta=e->angleDelta();
    const auto pixels=e->pixelDelta();
    const bool horizontal=e->modifiers().testFlag(Qt::AltModifier) && delta.x()!=0;
    const double steps=horizontal?delta.x()/120.:delta.y()?delta.y()/120.:pixels.y()/120.;
    if (steps!=0.) { cancelGesture(); owner_->zoom(e->position(),steps,e->modifiers()); }
    e->accept();
}
void ViewportWindow::keyPressEvent(QKeyEvent* e) {
    if (e->key()==Qt::Key_Escape && button_!=Qt::NoButton) { cancelGesture(); e->accept(); return; }
    if (owner_ && owner_->viewportShortcut(e)) { e->accept(); return; }
    QWindow::keyPressEvent(e);
}
}

int main(int argc,char** argv)
{
#if defined(Q_OS_LINUX)
    // The Filament native window currently accepts X11 handles. On Wayland
    // desktops use the available XWayland display unless the user explicitly
    // selected a Qt platform. No scientific state depends on this choice.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && !qEnvironmentVariableIsEmpty("DISPLAY"))
        qputenv("QT_QPA_PLATFORM","xcb");
#endif
    DesktopApplication app(argc,argv);
    app.setApplicationName("Tonatiuh++");
    app.setApplicationVersion(QString::fromLatin1(APP_VERSION));
    app.setWindowIcon(QIcon(":/images/about/Tonatiuh.ico"));
    NativeWindow window;
    // The main window has already restored its saved placement, including
    // its window state. Choose the splash screen from that placement, not
    // unconditionally from the primary display.
    auto* splashScreen=QGuiApplication::screenAt(window.geometry().center());
    if (!splashScreen) splashScreen=window.screen();
    CustomSplashScreen splash(QPixmap(":/images/about/SplashScreen.png"),splashScreen);
    splash.setAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    const auto intended=window.isFullScreen() && splashScreen?splashScreen->geometry():
        window.isMaximized() && splashScreen?splashScreen->availableGeometry():window.frameGeometry();
    splash.move(intended.center()-splash.rect().center());
    splash.show();
    splash.setMessage("Creating window");
    app.processEvents();
    window.initializeWindow();
    window.show();
    splash.move(window.frameGeometry().center()-splash.rect().center());
    splash.raise();
    splash.setFinishWindow();
    // QApplication supplies Unicode command-line paths on Windows.
    // Finder can deliver FileOpen while the splash is processing events.
    QStringList files;
    const auto arguments=app.arguments();
    for (qsizetype i=1;i<arguments.size();++i) {
        const auto& path=arguments.at(i);
        if (!DesktopFileOpenRequests::isProject(path) && !DesktopFileOpenRequests::isScript(path)) continue;
        const auto absolute=QFileInfo(path).absoluteFilePath();
        if (!files.contains(absolute)) files.append(absolute);
    }
    for (const auto& file:app.takeFileOpenRequests())
        if (!files.contains(file)) files.append(file);
    if (!files.isEmpty()) window.openPath(files.takeFirst());
    app.openIndependentDocuments(files);
    app.enableDesktopFileOpening();
    return app.exec();
}
