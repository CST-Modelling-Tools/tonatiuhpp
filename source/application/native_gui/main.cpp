#include "NativePresentation.h"
#include "ComponentDialog.h"
#include "FluxDialog.h"
#include "SceneSelection.h"
#include "ScriptEditorDialog.h"
#include "run/SurfacePowerResultsModel.h"
#include "run/GuiTraceSeed.h"
#include <QTableView>
#include <QClipboard>
#include <QJsonArray>
#include <QSettings>
#include <QSet>
#include <QHash>
#include <QItemSelectionModel>
#include <QTabWidget>
#include <QListWidget>
#include <QHeaderView>
#include <QToolButton>
#include <QHBoxLayout>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QDateTimeEdit>
#include <QDoubleSpinBox>
#include "libraries/sun/sunpos.h"
#undef rad
#include <QDialog>
#include <algorithm>
#include <deque>
#include "BridgeCamera.h"
#include "embedded/Navigation.h"
#include <QLineEdit>
#include <QColorDialog>
#include <QProcess>
#include <QDockWidget>
#include <QSignalBlocker>
#include <QDateTime>
#include "core/SurfacePowerFiles.h"
#include "core/NativeScientificSession.h"
#include "core/ApplicationDataPaths.h"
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
using namespace visualization;
struct CopyPowerRows {
    QTableView* table;
    void operator()() const {
        const auto text=SurfacePowerPresentation::selectedRowsTsv(*table->selectionModel());
        if (!text.isEmpty()) QApplication::clipboard()->setText(text);
    }
};
// Rendering-only bounded sample of actual propagated rays. Only the first
// worker chunk records histories; no scientific coordinates are recomputed
// except the already sampled air-absorption endpoint.
struct DisplayHistory {
    std::vector<TppOverlayPoint> points;
    std::vector<uint32_t> lengths;
    void append(const vec3d& p) { points.push_back({p.x,p.y,p.z}); }
    void add(const ScientificRayHistory& h) {
        if (h.rayIndex>=256 || points.size()+h.steps.size()+2>65536) return;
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
public:
    NativeWindow()
    {
        resize(1280,800);
        auto* splitter=new QSplitter(this);
        window_=new ViewportWindow(this);
        splitter->addWidget(QWidget::createWindowContainer(window_,splitter));
        auto* inspector=new QSplitter(Qt::Vertical,splitter);
        auto* tabs=new QTabWidget(inspector); tabs_=tabs;
        auto* scenePage=new QWidget(tabs);
        auto* sceneLayout=new QVBoxLayout(scenePage); sceneLayout->setContentsMargins(2,2,2,2);
        search_=new QLineEdit(scenePage); search_->setPlaceholderText("Search scene");
        auto* sceneTools=new QHBoxLayout;
        sceneTools->setSpacing(2);
        addSceneTool(sceneTools,"Insert group",":/images/scene/nodeGroup.png",&NativeWindow::insertGroup);
        addSceneTool(sceneTools,"Insert surface",":/images/scene/nodeShape.png",&NativeWindow::insertSurface);
        addSceneTool(sceneTools,"Insert tracker",":/images/scene/nodeTracker.png",&NativeWindow::insertTracker);
        addSceneTool(sceneTools,"Copy",":/images/edit/copy.png",&NativeWindow::copyNode);
        addSceneTool(sceneTools,"Paste",":/images/edit/paste.png",&NativeWindow::pasteNode);
        addSceneTool(sceneTools,"Delete",":/images/edit/delete.png",&NativeWindow::deleteNode);
        sceneTools->addWidget(search_,1);
        sceneLayout->addLayout(sceneTools);
        tree_=new QTreeWidget(scenePage); sceneLayout->addWidget(tree_);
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
        connect(tree_,&QTreeWidget::itemDoubleClicked,this,&NativeWindow::editSelectedProperties);
        tree_->setHeaderLabel("Scene");
        tree_->setIconSize(QSize(20,20));
        tree_->setContextMenuPolicy(Qt::ActionsContextMenu);
        auto* properties=new QWidget(inspector);
        auto* panel=new QVBoxLayout(properties);
        panel->setContentsMargins(6,6,6,6);
        propertyTitle_=new QLabel("Properties",properties); panel->addWidget(propertyTitle_);
        properties_=new QTreeWidget(properties);
        properties_->setHeaderLabels({"Parameter","Value"});
        properties_->setAlternatingRowColors(true);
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
        command(file,toolbar,"&Open...",":/images/file/open.png",&NativeWindow::open,QKeySequence::Open);
        command(file,toolbar,"&Save",":/images/file/save.png",&NativeWindow::save,QKeySequence::Save);
        toolbar->addSeparator();
        recentMenu_=file->addMenu("Open recent");
        connect(recentMenu_,&QMenu::triggered,this,&NativeWindow::openRecent);
        reopenAction_=file->addAction("Reopen current project",this,&NativeWindow::reopen);
        reopenAction_->setShortcut(QKeySequence("Ctrl+Alt+O"));
        refreshRecent();
        file->addAction("Save &As...",this,&NativeWindow::saveAs)->setShortcut(QKeySequence("Ctrl+Alt+S"));
        file->addSeparator();
        file->addAction("&Quit",this,&QWidget::close)->setShortcuts(QKeySequence::Quit);
        auto* edit=menuBar()->addMenu("&Edit");
        edit->addAction("Edit node body...",this,&NativeWindow::editBody);
        edit->addAction("Edit translation...",this,&NativeWindow::translate);
        edit->addAction("Edit transform...",this,&NativeWindow::editTransform);
        edit->addAction("Edit shape...",this,&NativeWindow::editShape);
        edit->addAction("Edit profile...",this,&NativeWindow::editProfile);
        edit->addAction("Edit optical material...",this,&NativeWindow::editOptical);
        edit->addAction("Edit display material...",this,&NativeWindow::editDisplay);
        edit->addAction("Change display colour...",this,&NativeWindow::editColour);
        edit->addAction("Edit tracker armature...",this,&NativeWindow::editArmature);
        edit->addAction("Edit tracker target...",this,&NativeWindow::editTarget);
        tree_->addAction(command(edit,toolbar,"Insert group...",":/images/scene/nodeGroup.png",&NativeWindow::insertGroup));
        tree_->addAction(command(edit,toolbar,"Insert surface...",":/images/scene/nodeShape.png",&NativeWindow::insertSurface));
        tree_->addAction(edit->addAction(QIcon(":/images/scene/nodeTracker.png"),"Insert tracker...",this,&NativeWindow::insertTracker));
        tree_->addAction(command(edit,toolbar,"Cut node",":/images/edit/cut.png",&NativeWindow::cutNode,QKeySequence::Cut));
        tree_->addAction(command(edit,toolbar,"Copy node",":/images/edit/copy.png",&NativeWindow::copyNode,QKeySequence::Copy));
        tree_->addAction(command(edit,toolbar,"Paste node...",":/images/edit/paste.png",&NativeWindow::pasteNode,QKeySequence::Paste));
        tree_->addAction(command(edit,toolbar,"Delete node",":/images/edit/delete.png",&NativeWindow::deleteNode,QKeySequence::Delete));
        // These commands operate on precisely one occurrence in the old GUI.
        singleActions_=edit->actions();
        tree_->addAction(new QAction("Collapse all",tree_));
        connect(tree_->actions().last(),&QAction::triggered,tree_,&QTreeWidget::collapseAll);
        auto* expand=new QAction("Expand one level",tree_);
        tree_->addAction(expand);
        connect(expand,&QAction::triggered,this,&NativeWindow::expandScene);
        undoAction_=command(edit,toolbar,"Undo",":/images/edit/undo.png",&NativeWindow::undo,QKeySequence::Undo);
        redoAction_=command(edit,toolbar,"Redo",":/images/edit/redo.png",&NativeWindow::redo,QKeySequence::Redo);
        syncUndo();

        toolbar->addSeparator();
        auto* world=menuBar()->addMenu("&World");
        command(world,toolbar,"Sun and sunshape...",":/images/scene/nodeSun.png",&NativeWindow::editSun);
        world->addAction("Solar position calculator...",this,&NativeWindow::calculateSun);
        world->addAction("Atmospheric transmission...",this,&NativeWindow::editAir);
        world->addAction("Location...",this,&NativeWindow::editLocation);
        world->addAction("Terrain and grid...",this,&NativeWindow::editTerrain);
        world->addAction("Camera properties...",this,&NativeWindow::editCamera);
        auto* view=menuBar()->addMenu("&View");
        viewMenu_=view;
        view->addAction("Fit all",this,&NativeWindow::fit)->setShortcut(QKeySequence("Ctrl+/"));
        view->addAction("Default view",this,&NativeWindow::defaultView)->setShortcut(QKeySequence("Ctrl+,"));
        aimSelectedAction_=view->addAction("Aim at selected object",this,&NativeWindow::aimSelected);
        aimSelectedAction_->setShortcut(QKeySequence("Ctrl+."));
        view->addAction("Saved camera",this,&NativeWindow::savedCamera);
        view->addAction("Store current camera",this,&NativeWindow::storeCamera);
        view->addAction("Retry renderer",this,&NativeWindow::retryRenderer);
        command(view,toolbar,"Top view",":/images/view/viewTop.png",&NativeWindow::topView);
        view->addAction("Look north",this,&NativeWindow::northView)->setShortcut(QKeySequence("Ctrl+7"));
        view->addAction("Look south",this,&NativeWindow::southView)->setShortcut(QKeySequence("Ctrl+Shift+7"));
        view->addAction("Look east",this,&NativeWindow::eastView)->setShortcut(QKeySequence("Ctrl+3"));
        view->addAction("Look west",this,&NativeWindow::westView)->setShortcut(QKeySequence("Ctrl+Shift+3"));
        view->addAction("Look at zenith",this,&NativeWindow::zenithView)->setShortcut(QKeySequence("Ctrl+1"));
        view->addAction("Look at nadir",this,&NativeWindow::topView)->setShortcut(QKeySequence("Ctrl+Shift+1"));
        view->addAction("Look toward Sun",this,&NativeWindow::sunView)->setShortcut(QKeySequence("Ctrl+9"));
        view->addAction("Look from Sun",this,&NativeWindow::sunFromView)->setShortcut(QKeySequence("Ctrl+Shift+9"));
        projectionAction_=view->addAction("Orthographic projection",this,&NativeWindow::changeProjection);
        projectionAction_->setCheckable(true);
        view->addAction("Surface material",this,&NativeWindow::drawMaterial);
        view->addAction("Surface mesh",this,&NativeWindow::drawMesh);
        view->addAction("Material and mesh",this,&NativeWindow::drawBoth);
        view->addAction("Switch drawing mode",this,&NativeWindow::cycleStyle)->setShortcut(QKeySequence("Ctrl+Tab"));
        view->addAction("Navigation controls...",this,&NativeWindow::navigationHelp);
        aimAction_=view->addAction("Tracker aim marks",this,&NativeWindow::changeStyle);
        aimAction_->setCheckable(true);
        raysAction_=view->addAction("Show sampled rays",this,&NativeWindow::changeOverlay);
        raysAction_->setCheckable(true);
        photonsAction_=view->addAction("Show sampled photons",this,&NativeWindow::changeOverlay);
        photonsAction_->setCheckable(true);
        skyAction_=view->addAction("Daylight sky",this,&NativeWindow::atmosphere);
        skyAction_->setCheckable(true); skyAction_->setChecked(true);
        hazeAction_=view->addAction("Illustrative haze",this,&NativeWindow::atmosphere);
        hazeAction_->setCheckable(true);
        auto* run=menuBar()->addMenu("&Run");
        trackerAction_=run->addAction("Update trackers for display and trace",this,&NativeWindow::updateTrackers);
        trackerAction_->setCheckable(true);
        toolbar->addSeparator();
        command(run,toolbar,"Trace...",":/images/run/runRayTracing.png",&NativeWindow::trace)->setShortcut(QKeySequence("Ctrl+R"));
        run->addAction("Trace and export photons...",this,&NativeWindow::traceWithExport);
        fluxAction_=run->addAction("Flux analysis...",this,&NativeWindow::traceFlux);
        fluxAction_->setShortcut(QKeySequence("Ctrl+Alt+R"));
        powerAction_=run->addAction("Integrated Surface Power Analysis...",this,&NativeWindow::tracePower);
        run->addAction("Show last surface power results...",this,&NativeWindow::showPower);
        run->addAction("Cancel trace",this,&NativeWindow::cancel);
        run->addAction("Save surface power results...",this,&NativeWindow::savePower);
        command(run,toolbar,"Script editor...",":/images/run/runScript.png",&NativeWindow::editScript,QKeySequence::UnknownKey)
            ->setShortcut(QKeySequence("Ctrl+Shift+R"));
        run->addAction("Run script file...",this,&NativeWindow::runScript);
        run->addAction("Cancel script",this,&NativeWindow::cancelScript);
        auto* help=menuBar()->addMenu("&Help");
        help->addAction(QIcon(":/images/about/docs.png"),"Documentation",this,&NativeWindow::documentation);
        help->addAction("Examples...",this,&NativeWindow::examples);
        help->addSeparator();
        help->addAction(QIcon(":/images/about/info.png"),"About Tonatiuh++",this,&NativeWindow::about);
        help->addAction(QIcon(":/images/about/update.png"),"Check for updates...",this,&NativeWindow::checkUpdates);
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
        newProject();
    }
    ~NativeWindow() override
    {
        timer_.stop();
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
    void closeEvent(QCloseEvent* e) override { if (canDiscard()) e->accept(); else e->ignore(); }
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
        const auto file=QFileDialog::getOpenFileName(this,"Open example",directory,"Tonatiuh++ projects (*.tnhpp)");
        if (!file.isEmpty()) openPath(file);
    }
    void checkUpdates() {
        // Reuse the installed MaintenanceTool service and its existing
        // dialog. Checking never installs anything by itself.
        UpdateDialog dialog(updateService_,this);
        dialog.checkUpdates();
        if (dialog.exec()!=QDialog::Accepted || !dialog.updateRequested() || !updateService_->updateAvailable()) return;
        if (QMessageBox::question(this,"Install updates","Start the MaintenanceTool and close Tonatiuh++? Restart the application manually once the update completes.",
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes) return;
        if (!canDiscard()) return;
        QString error;
        if (!updateService_->startUpdater(&error)) { warn(error); return; }
        dirty_=false; // user has explicitly saved or discarded the project
        QApplication::quit();
    }
    void warn(const QString& error) { QMessageBox::warning(this,"Tonatiuh++ native GUI",error); }
    bool canDiscard() {
        if (trace_.isRunning() || scriptProcess_.state()!=QProcess::NotRunning) { warn("Cancel or finish the running calculation or script first."); return false; }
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
    void open() {
        const auto path=QFileDialog::getOpenFileName(this,"Open project",{},"Tonatiuh++ (*.tnhpp)");
        if (!path.isEmpty()) openPath(path);
    }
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
        syncUndo(); title(); rememberRecent(path);
    }
    void title() {
        const auto name=editor_ && !editor_->sourcePath().isEmpty()?QFileInfo(editor_->sourcePath()).fileName():QStringLiteral("Untitled");
        setWindowTitle(name+(dirty_?"*":"")+" - Tonatiuh++ | Native scientific GUI");
        if (reopenAction_) reopenAction_->setEnabled(editor_ && !editor_->sourcePath().isEmpty());
    }
    void refreshRecent() {
        QSettings settings("Tonatiuh++","NativeGUI");
        const auto recent=settings.value("recentFiles").toStringList();
        recentMenu_->clear();
        for (const auto& path:recent) {
            auto* action=recentMenu_->addAction(QFileInfo(path).fileName()+" — "+QFileInfo(path).absolutePath());
            action->setToolTip(path); action->setData(path);
        }
        recentMenu_->setEnabled(!recent.isEmpty());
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
        if (action) openPath(action->data().toString());
    }
    void reopen() {
        if (editor_ && !editor_->sourcePath().isEmpty()) openPath(editor_->sourcePath());
    }
    void addSceneTool(QHBoxLayout* layout,const QString& label,const char* icon,void (NativeWindow::*slot)()) {
        auto* tool=new QToolButton(this); tool->setIcon(QIcon(QString::fromLatin1(icon))); tool->setToolTip(label);
        connect(tool,&QToolButton::clicked,this,slot); layout->addWidget(tool); singleTools_.append(tool);
    }
    QAction* command(QMenu* menu,QToolBar* toolbar,const QString& text,const char* icon,
                     void (NativeWindow::*slot)(),QKeySequence::StandardKey shortcut=QKeySequence::UnknownKey) {
        auto* action=menu->addAction(QIcon(QString::fromLatin1(icon)),text,this,slot);
        if (shortcut!=QKeySequence::UnknownKey) action->setShortcuts(shortcut);
        toolbar->addAction(action);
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
        for (auto child:n.children) addTree(child,item);
    }
    bool publish(std::unique_ptr<NativeProjectEditor> candidate,bool dirty,bool resetCamera,bool storeUndo=true) {
        try {
            QSet<QString> retainedPaths;
            if (!resetCamera && editor_) {
                for (const auto i:selectedIndices()) retainedPaths.insert(editor_->scientific()->layout().node(i).path);
            }
            auto next=std::make_unique<NativePresentation>(makeNativePresentation(*candidate,trackerAction_->isChecked()));
            const auto bounds=next->snapshot.editorBounds();
            auto view=std::make_unique<SnapshotView>(next->snapshot.scene,next->snapshot.authoredCount,&bounds);
            if (session_) {
                char error[1024]{};
                if (!api_->replace_scene(session_,next->bytes.constData(),uint64_t(next->bytes.size()),error,sizeof(error))) {
                    release(); throw std::runtime_error(error[0]?error:"Renderer rejected revision.");
                }
            }
            if (resetCamera) {
                undo_.clear(); redo_.clear(); savedBytes_=candidate->project().bytes();
            } else if (storeUndo && editor_ && editor_->project().bytes()!=candidate->project().bytes()) {
                remember(undo_,editor_->project().bytes());
                redo_.clear();
            }
            endGesture();
            editor_=std::move(candidate); view_=std::move(view); presentation_=std::move(next);
            dirty_=dirty; displayed_=false; atmosphereDirty_=true; styleDirty_=true; overlayDirty_=true;
            history_.reset(); powerAvailable_=false;
            tree_->blockSignals(true); tree_->clear(); items_.assign(editor_->scientific()->layout().size(),nullptr);
            addTree(0,nullptr); tree_->expandToDepth(1);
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
        const bool multiple=roots.size()>1;
        for (auto* action:singleActions_) action->setEnabled(!multiple);
        for (auto* tool:singleTools_) tool->setEnabled(!multiple);
        aimSelectedAction_->setEnabled(roots.size()==1);
        fluxAction_->setEnabled(roots.size()==1 && editor_->scientific()->layout().node(roots.front()).kind==ScientificLayout::Kind::Surface);
        powerAction_->setEnabled(!surfaces.empty());
        selectionDirty_=true;
        refreshProperties();
    }
    void refreshResources() {
        resources_->clear();
        QMap<QString,qulonglong> counts;
        for (const auto& entry:presentation_->metadata.occurrences)
            if (!entry.shapeType.isEmpty()) ++counts[entry.shapeType];
        for (auto it=counts.cbegin();it!=counts.cend();++it) {
            auto* item=new QTreeWidgetItem(resources_,QStringList{it.key(),QString::number(it.value())});
            item->setIcon(0,surfaceIcon_);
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
        const auto type=text.left(text.indexOf(' '));
        auto* item=new QTreeWidgetItem(properties_,QStringList{label,QString::fromUtf8(type)});
        item->setData(0,Qt::UserRole,part); item->setData(0,Qt::UserRole+1,world);
        appendNativeComponentProperties(item,text); item->setExpanded(true);
    }
    void refreshProperties() {
        if (!editor_ || !presentation_ || !properties_) return;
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
        propertiesButton_->setText("Edit properties...");
        propertiesButton_->setEnabled(true);
    }
    void editCurrentProperties() {
        if (auto* item=properties_->currentItem()) { editProperty(item,1); return; }
        if (tabs_->currentIndex()==0) editWorldSelection();
        else if (tabs_->currentIndex()==2) editSelectedProperties();
    }
    void editProperty(QTreeWidgetItem* item,int) {
        while (item && item->parent()) item=item->parent();
        if (!item) return;
        const auto part=item->data(0,Qt::UserRole).toByteArray();
        if (part=="trackerEnabled") { toggleTracker(); return; }
        if (part.isEmpty()) return;
        editComponent(part,item->text(0),defaultComponent(part),item->data(0,Qt::UserRole+1).toBool());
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
        publish(std::move(candidate),true,false);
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
        publish(std::move(candidate),true,false);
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
        if (!candidate->replaceComponent(path,part,value,&error)) { warn(error); return; }
        if (publish(std::move(candidate),true,false) && part=="camera") savedCamera();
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
        publish(std::move(candidate),true,false);
    }
    void editTarget() { editComponent("target","Tracker target","TrackerTarget {}"); }
    void editSun() { editComponent("sun","Sun and sunshape","SunKit { position SunPosition { azimuth 0 elevation 90 irradiance 1000 } }",true); }
    void calculateSun() {
        if (!editor_ || trace_.isRunning()) return;
        const auto& bytes=editor_->project().bytes();
        auto location=presentation_->metadata.worldComponents.value("location").text(bytes);
        if (location.isEmpty()) location="LocationNode {}";
        QMap<QByteArray,QByteArray> values;
        QString error;
        if (!ScientificProjectReader::componentFields(location,{{"name",1},{"latitude",1},{"longitude",1}},values,&error)) { warn(error); return; }
        QDialog dialog(this); dialog.setWindowTitle("Solar position calculator");
        auto* form=new QFormLayout(&dialog);
        auto* lat=new QDoubleSpinBox(&dialog); lat->setRange(-90,90); lat->setDecimals(8); lat->setValue(values.value("latitude").toDouble());
        auto* lon=new QDoubleSpinBox(&dialog); lon->setRange(-180,180); lon->setDecimals(8); lon->setValue(values.value("longitude").toDouble());
        const auto now=QDateTime::currentDateTimeUtc();
        auto* date=new QDateEdit(now.date(),&dialog); date->setCalendarPopup(true); date->setDisplayFormat("yyyy-MM-dd");
        auto* time=new QTimeEdit(now.time(),&dialog); time->setDisplayFormat("HH:mm:ss");
        form->addRow("Latitude (degrees north)",lat); form->addRow("Longitude (degrees east)",lon);
        form->addRow("Date (UTC)",date); form->addRow("Time (UTC)",time);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
        form->addRow(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if (dialog.exec()!=QDialog::Accepted) return;
        const auto d=date->date(); const auto t=time->time();
        cTime utc{d.year(),d.month(),d.day(),double(t.hour()),double(t.minute()),double(t.second())};
        cLocation coordinates{lon->value(),lat->value()};
        cSunCoordinates result{};
        sunpos(utc,coordinates,&result);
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
        publish(std::move(candidate),true,false);
    }
    void editAir() { editComponent("air","Atmospheric transmission","AirKit {}",true); }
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
        publish(std::move(candidate),true,false);
    }
    void updateTrackers() {
        if (!editor_ || trace_.isRunning() || !publish(editor_->clone(),dirty_,false,false)) {
            const QSignalBlocker blocked(trackerAction_);
            trackerAction_->setChecked(!trackerAction_->isChecked());
        }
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
    void changeStyle() { styleDirty_=true; }
    void changeOverlay() { overlayDirty_=true; }
    void savePower() {
        if (!powerAvailable_ || trace_.isRunning()) { warn("Trace a selected surface first."); return; }
        bool ok=false;
        const QString path=QInputDialog::getText(this,"Save surface power","New result directory",QLineEdit::Normal,
            QDir::home().filePath("TonatiuhPP-Power-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss")),&ok);
        if (!ok) return;
        QString error;
        if (!SurfacePowerFiles::saveSurfacePowerResults(QFileInfo(path).absoluteFilePath(),traceSource_,
            traceSeed_,traceUpdated_,traceExported_,trace_.result(),&error,true,traceInMemory_,traceSource_)) { warn(error); return; }
        statusBar()->showMessage("Surface power results saved.");
    }
    void showPower() {
        if (!powerAvailable_ || trace_.isRunning()) { warn("No completed surface power analysis."); return; }
        QDialog dialog(this); dialog.setWindowTitle("Integrated surface power"); dialog.resize(950,520);
        auto* layout=new QVBoxLayout(&dialog);
        const auto& result=trace_.result();
        layout->addWidget(new QLabel(QString("Rays: %1 | Time: %2 s | Input solar power: %3 W")
            .arg(result.raysTraced).arg(result.elapsedSeconds,0,'g',9).arg(result.inputPowerWatts(),0,'g',12),&dialog));
        auto* filter=new QLineEdit(&dialog); filter->setPlaceholderText("Filter surface or side"); layout->addWidget(filter);
        auto* model=new SurfacePowerResultsModel(&dialog);
        model->setResults(SurfacePowerFiles::integratedSurfacePowerJson(result).value("surfaces").toArray());
        auto* proxy=new SurfacePowerResultsProxy(&dialog); proxy->setSourceModel(model);
        connect(filter,&QLineEdit::textChanged,proxy,&QSortFilterProxyModel::setFilterFixedString);
        auto* table=new QTableView(&dialog); table->setModel(proxy); table->setSortingEnabled(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows); table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        table->horizontalHeader()->resizeSection(0,350); table->horizontalHeader()->setStretchLastSection(true);
        layout->addWidget(table);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Close,&dialog);
        auto* copy=buttons->addButton("Copy selected rows",QDialogButtonBox::ActionRole);
        connect(copy,&QPushButton::clicked,&dialog,CopyPowerRows{table});
        auto* save=buttons->addButton("Save results...",QDialogButtonBox::ActionRole);
        connect(save,&QPushButton::clicked,this,&NativeWindow::savePower);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        layout->addWidget(buttons); dialog.exec();
    }
    void runScript() {
        if (trace_.isRunning() || scriptProcess_.state()!=QProcess::NotRunning) { warn("Finish the current operation first."); return; }
        const auto file=QFileDialog::getOpenFileName(this,"Run a script file (independent of unsaved GUI edits)",{},"Tonatiuh++ scripts (*.tnhpps);;All files (*)");
        if (file.isEmpty()) return;
        runScriptFile(file);
    }
    void editScript() {
        if (trace_.isRunning() || scriptProcess_.state()!=QProcess::NotRunning) { warn("Finish the current operation first."); return; }
        ScriptEditorDialog dialog(this);
        if (dialog.exec()==QDialog::Accepted) runScriptFile(dialog.runFile());
    }
    void runScriptFile(const QString& file) {
#ifdef Q_OS_WIN
        const QString binary="tonatiuhpp-cli.exe";
#else
        const QString binary="tonatiuhpp-cli";
#endif
        const QDir application(QCoreApplication::applicationDirPath());
        QString program;
        for (const auto& relative:{binary,QStringLiteral("../../../")+binary,QStringLiteral("../../../bin/")+binary}) {
            const auto candidate=application.absoluteFilePath(relative);
            if (QFileInfo(candidate).isFile()) { program=candidate; break; }
        }
        if (program.isEmpty()) { warn("Native CLI executable not found."); return; }
        scriptLog_->clear(); scriptDock_->show();
        scriptProcess_.setWorkingDirectory(QFileInfo(file).absolutePath());
        scriptProcess_.start(program,{"run-script",file});
    }
    void scriptOutput() {
        scriptLog_->appendPlainText(QString::fromLocal8Bit(scriptProcess_.readAllStandardOutput()));
        scriptLog_->appendPlainText(QString::fromLocal8Bit(scriptProcess_.readAllStandardError()));
    }
    void scriptFinished(int code,QProcess::ExitStatus) { scriptOutput(); scriptLog_->appendPlainText(QString("Script exit code: %1").arg(code)); }
    void scriptError(QProcess::ProcessError) { scriptLog_->appendPlainText(scriptProcess_.errorString()); }
    void cancelScript() { if (scriptProcess_.state()!=QProcess::NotRunning) scriptProcess_.kill(); }
    void insertChild(const QByteArray& type,const QByteArray& body) {
        if (!editor_ || trace_.isRunning() || tree_->selectionModel()->selectedRows(0).size()>1) return;
        const auto i=selected().value_or(0);
        const auto& parent=editor_->scientific()->layout().node(i);
        if (parent.kind!=ScientificLayout::Kind::Group) { warn("Select a parent group."); return; }
        bool ok=false;
        const auto name=QInputDialog::getText(this,"Insert node","Unique child name",QLineEdit::Normal,
            type=="TSeparatorKit"?"Group":type=="TrackerKit"?"Tracker":"Shape",&ok);
        if (!ok) return;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->appendChild(parent.path,name,type,body,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false);
    }
    void insertGroup() { insertChild("TSeparatorKit","{ group Group {} }"); }
    void insertTracker() {
        bool ok=false;
        const auto type=QInputDialog::getItem(this,"Insert tracker","Armature (initially disabled; configure joint groups and target before enabling)",
            nativeComponentTypes("armature"),1,false,&ok);
        if (!ok) return;
        insertChild("TrackerKit","{ enabled FALSE armature "+type.toUtf8()+" {} target TrackerTarget {} }");
    }
    void insertSurface() {
        bool ok=false;
        const QString shape=QInputDialog::getItem(this,"Insert surface","Shape",
            nativeComponentTypes("shapeRT"),0,false,&ok);
        if (!ok) return;
        QByteArray profile="ProfileBox { uSize 1 vSize 1 }";
        if (shape=="ShapeSphere") profile="ProfileRectangular { uMin -180d uMax 180d vMin -89d vMax 89d }";
        else if (shape=="ShapeCylinder" || shape=="ShapeCone") profile="ProfileRectangular { uMin -180d uMax 180d vMin 0 vMax 0.9 }";
        QByteArray geometry=shape.toUtf8()+" {}";
        if (shape=="ShapeMesh" || shape=="ShapeFunctionXYZ" || shape=="ShapeFunctionZ" || shape=="ShapeMapN")
            if (!editNativeComponent(this,"Surface geometry",geometry,{shape})) return;
        insertChild("TShapeKit","{ shapeRT "+geometry+" profileRT "+profile+" materialRT MaterialAbsorber {} }");
    }
    void copyNode() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        QString error;
        QByteArray type,body;
        if (!editor_->copyNode(editor_->scientific()->layout().node(*i).path,type,body,&error)) { warn(error); return; }
        copiedType_=std::move(type); copiedBody_=std::move(body);
    }
    void cutNode() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        const auto path=editor_->scientific()->layout().node(*i).path;
        QByteArray type,body;
        QString error;
        if (!editor_->copyNode(path,type,body,&error)) { warn(error); return; }
        auto candidate=editor_->clone();
        if (!candidate->removeNode(path,&error)) { warn(error); return; }
        if (publish(std::move(candidate),true,false)) {
            copiedType_=std::move(type); copiedBody_=std::move(body);
        }
    }
    void pasteNode() {
        if (copiedType_.isEmpty()) { warn("Copy a node first."); return; }
        insertChild(copiedType_,copiedBody_);
    }
    void deleteNode() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        if (QMessageBox::question(this,"Delete node","Delete the selected occurrence and its children?")!=QMessageBox::Yes) return;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->removeNode(editor_->scientific()->layout().node(*i).path,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false);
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
        publish(std::move(candidate),true,false);
    }
    void syncUndo() {
        if (undoAction_) undoAction_->setEnabled(!undo_.empty());
        if (redoAction_) redoAction_->setEnabled(!redo_.empty());
    }
    static void remember(std::deque<QByteArray>& history,const QByteArray& bytes) {
        history.push_back(bytes);
        qsizetype size=0;
        for (const auto& entry:history) size+=entry.size();
        while (history.size()>1 && (history.size()>32 || size>64*1024*1024)) {
            size-=history.front().size(); history.pop_front();
        }
    }
    void restoreHistory(std::deque<QByteArray>& from,std::deque<QByteArray>& to) {
        if (!editor_ || trace_.isRunning() || from.empty()) return;
        const auto current=editor_->project().bytes(),next=from.back();
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->restoreRevision(next,&error)) { warn(error); return; }
        if (!publish(std::move(candidate),next!=savedBytes_,false,false)) return;
        from.pop_back(); remember(to,current); syncUndo();
    }
    void undo() { restoreHistory(undo_,redo_); }
    void redo() { restoreHistory(redo_,undo_); }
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
    void trace() { traceImpl(false); }
    void traceWithExport() { traceImpl(true); }
    void traceFlux() { traceImpl(false,true); }
    void tracePower() { traceImpl(false,false,true); }
    void traceImpl(bool exportPhotons,bool flux=false,bool integrated=false) {
        if (!editor_ || trace_.isRunning()) return;
        bool ok=false;
        SimulationConfig config;
        config.rays=QInputDialog::getInt(this,"Scientific ray tracing","Rays (displayed placements)",100000,1,1000000000,1,&ok);
        if (!ok) return;
        const auto seedText=QInputDialog::getText(this,"Scientific ray tracing",
            "Master seed (0–4294967295; leave empty for automatic seed)",QLineEdit::Normal,"12345",&ok);
        if (!ok) return;
        if (seedText.isEmpty()) config.masterSeed=std::uint64_t(QTime::currentTime().msec());
        else if (!GuiTraceSeed::parseFixedSeed(seedText,&config.masterSeed)) {
            warn("Enter an unsigned decimal seed from 0 to 4294967295, or leave empty."); return;
        }
        if (integrated) {
            const auto& layout=presentation_->document->layout();
            const auto surfaces=selectedSurfaceOccurrences(layout,selectedIndices());
            std::vector<std::size_t> leaves;
            try { leaves=layout.traceLeaves(); } catch (const std::exception& e) { warn(QString::fromUtf8(e.what())); return; }
            const auto side=QInputDialog::getItem(this,"Integrated surface power","Oriented sides",{"Both","Front","Back"},0,false,&ok);
            if (!ok) return;
            for (const auto i:leaves) {
                if (!std::binary_search(surfaces.begin(),surfaces.end(),i)) continue;
                const auto& path=layout.node(i).path;
                if (side!="Back") config.surfacePowerTargets.emplace_back(path,true);
                if (side!="Front") config.surfacePowerTargets.emplace_back(path,false);
            }
            if (config.surfacePowerTargets.empty()) { warn("Select traceable surfaces or groups first."); return; }
        } else if (auto i=selected(); i && editor_->scientific()->layout().node(*i).kind==ScientificLayout::Kind::Surface) {
            const auto path=editor_->scientific()->layout().node(*i).path;
            config.surfacePowerTargets.emplace_back(path,true);
            config.surfacePowerTargets.emplace_back(path,false);
        }
        std::shared_ptr<NativeFluxCapture> fluxCapture;
        if (flux) {
            const auto i=selected();
            if (!i) { warn("Select an optical receiver surface first."); return; }
            const auto& layout=presentation_->document->layout();
            const auto& node=layout.node(*i);
            const auto shapeType=presentation_->metadata.occurrences.at(*i).shapeType;
            if (node.kind!=ScientificLayout::Kind::Surface || !node.shape || !node.profile || !node.material ||
                (shapeType!="ShapePlanar" && shapeType!="ShapeParabolic" && shapeType!="ShapeElliptic" && shapeType!="ShapeHyperbolic") ||
                (!dynamic_cast<const BoxProfileGeometry*>(node.profile.get()) && !dynamic_cast<const RectangularProfileGeometry*>(node.profile.get()))) {
                warn("Flux analysis currently requires an analytical planar or curved surface with a rectangular profile and an optical material."); return;
            }
            const auto leaves=layout.traceLeaves();
            const auto it=std::find(leaves.begin(),leaves.end(),*i);
            if (it==leaves.end()) { warn("Selected surface is not traceable."); return; }
            const auto side=QInputDialog::getItem(this,"Flux analysis","Incident side",{"front","back"},0,false,&ok);
            if (!ok) return;
            const int nu=QInputDialog::getInt(this,"Flux analysis","U divisions",100,2,1000,1,&ok);
            if (!ok) return;
            const int nv=QInputDialog::getInt(this,"Flux analysis","V divisions",100,2,1000,1,&ok);
            if (!ok) return;
            fluxCapture=std::make_shared<NativeFluxCapture>();
            fluxCapture->id=static_cast<::OccurrenceId>(std::distance(leaves.begin(),it))+2;
            fluxCapture->front=side=="front"; fluxCapture->path=node.path; fluxCapture->shape=node.shape;
            QString error;
            if (!fluxCapture->grid.initialize(*node.shape,node.profile->getBox(),node.worldTransform,nu,nv,&error)) { warn(error); return; }
        }
        NativePhotonExportOptions photons;
        if (exportPhotons) {
            photons.directory=QFileDialog::getExistingDirectory(this,"Select an empty photon export directory");
            if (photons.directory.isEmpty()) return;
            const auto scope=QInputDialog::getItem(this,"Photon export","Export surfaces",
                {"All traceable surfaces","Selected surfaces and groups"},0,false,&ok);
            if (!ok) return;
            if (scope=="Selected surfaces and groups") {
                const auto& layout=presentation_->document->layout();
                const auto surfaces=selectedSurfaceOccurrences(layout,selectedIndices());
                try {
                    for (const auto i:layout.traceLeaves())
                        if (std::binary_search(surfaces.begin(),surfaces.end(),i))
                            photons.surfaceUrls.append(layout.node(i).path);
                } catch (const std::exception& e) { warn(QString::fromUtf8(e.what())); return; }
                if (photons.surfaceUrls.isEmpty()) { warn("Select traceable surfaces or groups first."); return; }
            }
        }
        QString error;
        auto document=std::make_unique<ScientificDocument>(*presentation_->document);
        powerAvailable_=false; history_.reset(); overlayDirty_=true;
        pendingHistory_.reset(); pendingFlux_=fluxCapture;
        ScientificRayTracer::HistoryCallback capture;
        if (raysAction_->isChecked() || photonsAction_->isChecked()) {
            pendingHistory_=std::make_shared<DisplayHistory>();
            capture=CaptureDisplayHistory{pendingHistory_};
        }
        traceSource_=editor_->sourcePath(); traceInMemory_=dirty_ || traceSource_.isEmpty();
        traceSeed_=config.masterSeed; traceUpdated_=trackerAction_->isChecked(); traceExported_=exportPhotons;
        ScientificRayTracer::HitCallback hit;
        if (fluxCapture) hit=CaptureFluxHit{fluxCapture};
        if (!trace_.prepare(std::move(document),config,&error,std::move(hit),photons,std::move(capture)) || !trace_.start(&error))
            { pendingFlux_.reset(); warn(error); return; }
        statusBar()->showMessage("Scientific ray tracing (displayed placements)...");
    }
    void cancel() { if (trace_.isRunning()) trace_.cancel(); }
    void tick() {
        if (trace_.isRunning() && trace_.hasFinished()) {
            QString error;
            if (!trace_.waitForFinished(&error)) { pendingHistory_.reset(); pendingFlux_.reset(); statusBar()->showMessage(error); }
            else {
                const auto& r=trace_.result();
                history_=std::move(pendingHistory_); overlayDirty_=true;
                powerAvailable_=!r.surfacePower.empty();
                QString summary=QString("Rays: %1\nTime: %2 s\nInput solar power: %3 W")
                    .arg(r.raysTraced).arg(r.elapsedSeconds,0,'g',9).arg(r.inputPowerWatts(),0,'g',16);
                if (auto flux=std::move(pendingFlux_)) {
                    FluxGridComputationResult grid;
                    bool counted=false;
                    for (const auto& target:r.surfacePower)
                        if (target.surfaceUrl==flux->path && target.isFront==flux->front)
                            counted=target.counts.incident()==qulonglong(flux->grid.hits());
                    if (!flux->error.isEmpty()) warn(flux->error);
                    else if (!counted) warn("Flux hit tally differs from the scientific incident count; no grid published.");
                    else if (!flux->grid.finish(r.powerPerRay,&grid,&error)) warn(error);
                    else showNativeFlux(this,grid,flux->path,flux->front);
                } else if (powerAvailable_) showPower();
                else QMessageBox::information(this,"Scientific trace completed",summary);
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
    QByteArray copiedType_,copiedBody_;
    QAction *trackerAction_=nullptr,*projectionAction_=nullptr,*aimAction_=nullptr;
    uint32_t drawMode_=TPP_DRAW_MATERIAL;
    bool styleDirty_=true,overlayDirty_=true,powerAvailable_=false;
    QAction *raysAction_=nullptr,*photonsAction_=nullptr;
    std::shared_ptr<DisplayHistory> pendingHistory_,history_;
    std::shared_ptr<NativeFluxCapture> pendingFlux_;
    QString traceSource_;
    ulong traceSeed_=0;
    bool traceInMemory_=false,traceUpdated_=false,traceExported_=false;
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
    QMenu* viewMenu_=nullptr,*recentMenu_=nullptr;
    QAction *aimSelectedAction_=nullptr,*fluxAction_=nullptr,*powerAction_=nullptr,*reopenAction_=nullptr;
    QList<QAction*> singleActions_;
    QList<QToolButton*> singleTools_;
    QTreeWidget* tree_=nullptr;
    QIcon groupIcon_,surfaceIcon_,trackerIcon_;
    IfwUpdateService* updateService_=nullptr;
    QPushButton* propertiesButton_=nullptr;
    QTreeWidget* properties_=nullptr,*resources_=nullptr;
    QTabWidget* tabs_=nullptr;
    QLabel* propertyTitle_=nullptr;
    ViewportWindow* window_=nullptr;
    QTimer timer_;
    QLibrary library_;
    const TppFilamentBridgeV5* api_=nullptr;
    void* session_=nullptr;
    std::unique_ptr<NativeProjectEditor> editor_;
    std::deque<QByteArray> undo_,redo_;
    QByteArray savedBytes_;
    QAction *undoAction_=nullptr,*redoAction_=nullptr;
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
    QApplication app(argc,argv);
    app.setApplicationName("Tonatiuh++");
    app.setApplicationVersion(QString::fromLatin1(APP_VERSION));
    app.setWindowIcon(QIcon(":/images/about/Tonatiuh.ico"));
    NativeWindow window;
    window.show();
    if (argc>1) window.openPath(QString::fromLocal8Bit(argv[1]));
    return app.exec();
}
