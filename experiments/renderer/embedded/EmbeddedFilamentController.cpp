#include "EmbeddedFilamentController.h"
#include "ViewportPreference.h"
#include "../BridgeCamera.h"
#include "../native/SceneExtraction.h"
#include "../native/SnapshotExport.h"
#include "../native/RayOverlayExtraction.h"
#include "view/GraphicRoot.h"
#include <Inventor/nodes/SoSeparator.h>
#include "core/SceneInstanceBuilder.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/scene/TSceneKit.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TCameraKit.h"
#include "tree/SceneTreeModel.h"
#include "view/GraphicView.h"
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QFileInfo>
#include <QCoreApplication>
#include <QDir>
#include <QStringList>
#include <QFrame>
#include <QGuiApplication>
#include <QItemSelectionModel>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLayout>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPlatformSurfaceEvent>
#include <QSettings>
#include <QStatusBar>
#include <QWheelEvent>
#include <QWindow>
#include <QDebug>
#include <chrono>

namespace embedded_filament {
using namespace visualization;
namespace {
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
QString bridgePath()
{
    // An explicit developer override is never silently replaced by the packaged copy.
    const auto overridePath=qEnvironmentVariable("TONATIUHPP_FILAMENT_BRIDGE");
    if (!overridePath.isEmpty()) return overridePath;
#if defined(Q_OS_WIN)
    const auto name=QStringLiteral("tonatiuhpp-filament-bridge.dll");
#elif defined(Q_OS_MACOS)
    const auto name=QStringLiteral("libtonatiuhpp-filament-bridge.dylib");
#else
    const auto name=QStringLiteral("libtonatiuhpp-filament-bridge.so");
#endif
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("filament/")+name);
}
void checkMaterialFiles(const QDir& directory)
{
    const QStringList names={"heliostat.filamat","transparent.filamat","grid.filamat","mirror.filamat","hud.filamat"};
    for (const auto& name:names) {
        const QFileInfo file(directory.filePath(name));
        if (!file.isFile() || !file.isReadable() || file.size()==0)
            throw std::runtime_error(("Missing Filament material: "+file.absoluteFilePath()).toStdString());
    }
}
bool nativePlatformSupported()
{
    const auto name=QGuiApplication::platformName().toLower();
#if defined(Q_OS_WIN)
    return name=="windows";
#elif defined(Q_OS_MACOS)
    return name=="cocoa";
#elif defined(Q_OS_LINUX)
    return name=="xcb";
#else
    return false;
#endif
}
uint32_t requestedBackend()
{
    const auto name=qEnvironmentVariable("TONATIUHPP_FILAMENT_BACKEND").toLower();
    if (name.isEmpty() || name=="auto") return TPP_API_AUTO;
    if (name=="vulkan") return TPP_API_VULKAN;
    if (name=="opengl") return TPP_API_OPENGL;
    if (name=="metal") return TPP_API_METAL;
    throw std::invalid_argument("TONATIUHPP_FILAMENT_BACKEND must be auto, vulkan, opengl or metal");
}
}
class ViewportWindow final : public QWindow {
public:
    explicit ViewportWindow(Controller& controller): controller_(controller) {}
protected:
    bool event(QEvent* e) override {
        if (e->type()==QEvent::PlatformSurface &&
            static_cast<QPlatformSurfaceEvent*>(e)->surfaceEventType()==QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
            controller_.surfaceChanged();
        return QWindow::event(e);
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button()==Qt::RightButton) { controller_.contextMenu(e->globalPosition().toPoint()); e->accept(); }
        else if (e->button()==Qt::LeftButton) { controller_.press(e->position(),e->modifiers()); e->accept(); }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (e->buttons() & Qt::LeftButton) controller_.move(e->position());
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button()==Qt::LeftButton) controller_.release(e->position());
    }
    void wheelEvent(QWheelEvent* e) override {
        const auto delta=e->angleDelta();
        controller_.wheel(e->position(),(e->modifiers() & Qt::AltModifier && delta.x() ? delta.x() : delta.y())/120.,e->modifiers());
        e->accept();
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (static_cast<GraphicView*>(controller_.host_)->triggerViewportShortcut(e)) { e->accept(); return; }
        if (e->key()==Qt::Key_P && e->modifiers()==Qt::NoModifier) controller_.projection();
        else QWindow::keyPressEvent(e);
    }
private:
    Controller& controller_;
};

Controller::Controller(QMainWindow* owner,QFrame* view,SceneTreeModel* model,
                       QItemSelectionModel* selection,GraphicRoot* graphics,Ready ready,Pick pick)
    : QObject(owner),owner_(owner),host_(view),model_(model),selection_(selection),graphics_(graphics),
      ready_(std::move(ready)),pick_(std::move(pick)),
      layout_(notified,this),sun_(notified,this),terrain_(notified,this),overlaySensor_(overlayNotified,this)
{
    setObjectName(QString::fromLatin1(controllerName));
    auto* menu=owner_->menuBar()->addMenu(tr("View"));
    auto* rendererMenu=menu->addMenu(tr("Renderer"));
    auto* renderers=new QActionGroup(rendererMenu);
    renderers->setExclusive(true);
    action_=rendererMenu->addAction(tr("Filament"));
    action_->setCheckable(true);
    coinAction_=rendererMenu->addAction(tr("Coin3D (compatibility)"));
    coinAction_->setCheckable(true);
    renderers->addAction(action_);
    renderers->addAction(coinAction_);
    coinAction_->setChecked(true);
    coinAction_->setToolTip(tr("Use and remember the compatibility viewport"));
    auto* graphicView=static_cast<GraphicView*>(host_);
    skyAction_=menu->addAction(tr("Daylight sky"));
    skyAction_->setCheckable(true);
    skyAction_->setChecked(true);
    skyAction_->setEnabled(false);
    skyAction_->setToolTip(tr("Show the Sun-aligned sky background (Filament only)"));
    hazeAction_=menu->addAction(tr("Atmospheric haze"));
    hazeAction_->setCheckable(true);
    hazeAction_->setChecked(true);
    hazeAction_->setEnabled(false);
    hazeAction_->setToolTip(tr("Illustrative distance-dependent haze; does not change scientific air transmission"));
    menu->addSeparator();
    menu->addAction(graphicView->rayDisplayAction());
    menu->addAction(graphicView->photonDisplayAction());
    action_->setToolTip(tr("Switch the primary viewport between Coin3D and Filament"));
    connect(action_,&QAction::triggered,this,&Controller::preferFilament);
    connect(coinAction_,&QAction::triggered,this,&Controller::preferCoin);
    sessionOverride_=!qEnvironmentVariable("TONATIUHPP_VIEWPORT").trimmed().isEmpty();
    // Immediate notification merely invalidates the pick map. Expensive
    // capture is coalesced on the GUI timer after the edit has completed.
    layout_.setPriority(0); sun_.setPriority(0); terrain_.setPriority(0); overlaySensor_.setPriority(0);
    connect(model_,&QAbstractItemModel::modelAboutToBeReset,this,&Controller::invalidate);
    connect(model_,&QAbstractItemModel::rowsAboutToBeInserted,this,&Controller::invalidate);
    connect(model_,&QAbstractItemModel::rowsAboutToBeRemoved,this,&Controller::invalidate);
    connect(model_,&QAbstractItemModel::rowsAboutToBeMoved,this,&Controller::invalidate);
    connect(model_,&QAbstractItemModel::layoutAboutToBeChanged,this,&Controller::invalidate);
    connect(model_,&QAbstractItemModel::dataChanged,this,&Controller::invalidate);
    connect(selection_,&QItemSelectionModel::selectionChanged,this,&Controller::selectionChanged);
    timer_.setInterval(16);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_,&QTimer::timeout,this,&Controller::tick);
    // Defer all GPU work until the normal document/window is ready.
    QTimer::singleShot(0,this,&Controller::startPreferred);
}

Controller::~Controller() { stop(); }
void Controller::rememberPreference(const char* value)
{
    if (sessionOverride_) return;
    QSettings settings(QSettings::defaultFormat(),QSettings::UserScope,"Tonatiuh","Cyprus");
    settings.setValue("graphics/viewport",QString::fromLatin1(value));
}
void Controller::startPreferred()
{
    if (!startupPending_) return;
    if (!owner_->isVisible() || (ready_ && !ready_())) {
        QTimer::singleShot(100,this,&Controller::startPreferred);
        return;
    }
    startupPending_=false;
    QSettings settings(QSettings::defaultFormat(),QSettings::UserScope,"Tonatiuh","Cyprus");
    const auto value=(sessionOverride_ ? qEnvironmentVariable("TONATIUHPP_VIEWPORT") :
                      settings.value("graphics/viewport","auto").toString()).trimmed().toLower().toStdString();
    const auto choice=viewportPreference(value);
    if (!choice) {
        stop(tr("Invalid viewport preference; using Coin3D (use auto, filament or coin)"));
        return;
    }
    const QFileInfo file(bridgePath());
    if (!attemptFilament(*choice,nativePlatformSupported(),file.isAbsolute() && file.isFile() && file.isReadable()))
        return;
    action_->setChecked(true);
    toggle(true);
}
void Controller::preferFilament()
{
    startupPending_=false;
    rememberFilament_=!sessionOverride_;
    // A user can explicitly remember a renderer already displaying frames.
    if (displayedCamera_) {
        if (rememberFilament_) rememberPreference("filament");
        rememberFilament_=false;
        return;
    }
    toggle(true);
}
void Controller::preferCoin()
{
    startupPending_=false;
    rememberFilament_=false;
    rememberPreference("coin");
    toggle(false);
}
void Controller::toggle(bool enabled)
{
    if (!enabled) { stop(tr("Coin3D viewport restored")); return; }
    if (container_) return;
    try {
        require(nativePlatformSupported(),"Filament requires Windows, Cocoa or Linux xcb native graphics");
        const QFileInfo file(bridgePath());
        if (!file.isAbsolute() || !file.isFile() || !file.isReadable())
            throw std::runtime_error(("Filament bridge not found: "+file.filePath()).toStdString());
        checkMaterialFiles(file.absoluteDir());
        requestedApi_=requestedBackend();
        // Keep the module resident until process exit, but destroy all
        // engine/swapchain resources before the native child is removed.
        if (!library_.isLoaded()) {
            library_.setFileName(file.absoluteFilePath());
            library_.setLoadHints(QLibrary::PreventUnloadHint);
            if (!library_.load()) throw std::runtime_error(library_.errorString().toStdString());
        } else {
            require(library_.fileName()==file.absoluteFilePath(),"Restart to change the loaded bridge library");
        }
        const auto entry=reinterpret_cast<TppFilamentBridgeEntryV5>(library_.resolve("tpp_filament_bridge_v5"));
        require(entry!=nullptr,"Missing bridge ABI entry point");
        api_=entry();
        require(api_ && api_->version==TPP_FILAMENT_BRIDGE_VERSION &&
                api_->struct_size==sizeof(TppFilamentBridgeV5) &&
                api_->create && api_->destroy && api_->render && api_->select && api_->overlay && api_->style && api_->resolved_api && api_->replace_scene && api_->atmosphere,
                "Incompatible Filament bridge ABI");
        materialPath_=file.absolutePath().toUtf8();
        require(host_->layout() && host_->layout()->count()==1,"Unexpected Coin viewport layout");
        coin_=host_->layout()->itemAt(0)->widget();
        require(coin_!=nullptr,"Missing Coin viewport widget");
        window_=new ViewportWindow(*this);
        container_=QWidget::createWindowContainer(window_,host_);
        container_->setFocusPolicy(Qt::StrongFocus);
        host_->layout()->addWidget(container_);
        // The Coin viewer (and camera bridge) stays alive. Only its widget is hidden.
        coin_->hide();
        container_->show();
        static_cast<GraphicView*>(host_)->setAlternateCameraCommands(
            [this]{fitAll();},[this](double a,double e,bool anchor){orient(a,e,anchor);},
            [this](double x,double y,double z){aim(x,y,z);});
        dirty_=true;
        selectionDirty_=true;
        sinceRefresh_.invalidate();
        timer_.start();
        skyAction_->setEnabled(true);
        hazeAction_->setEnabled(true);
        owner_->statusBar()->showMessage(tr("Initializing Filament viewport..."));
    } catch (const std::exception& e) {
        stop(tr("Filament unavailable; Coin3D retained: %1").arg(QString::fromUtf8(e.what())));
    }
}
void Controller::releaseSurface() noexcept
{
    if (session_ && api_) api_->destroy(session_);
    session_=nullptr;
    displayedCamera_.reset();
    displayedViewport_={0,0};
    highlighted_.clear();
    overlayDirty_=true;
    overlayBounds_.reset();
    lastMode_=99;
    lastAtmosphere_=99;
}
void Controller::surfaceChanged()
{
    releaseSurface();
    invalidate();
}
void Controller::stop(const QString& message)
{
    timer_.stop();
    rememberFilament_=false;
    skyAction_->setEnabled(false);
    hazeAction_->setEnabled(false);
    pendingStale_=true;
    pendingMapping_.clear();
    // The worker owns only immutable presentation values. Never wait here
    // for serialization when switching back to Coin.
    static_cast<GraphicView*>(host_)->setAlternateCameraCommands({},{},{});
    releaseSurface();
    if (layout_.getAttachedNode()) layout_.detach();
    if (sun_.getAttachedNode()) sun_.detach();
    if (terrain_.getAttachedNode()) terrain_.detach();
    if (overlaySensor_.getAttachedNode()) overlaySensor_.detach();
    lastScene_=nullptr;
    mapping_.clear();
    presentation_.reset();
    snapshot_.reset();
    gesture_.reset();
    if (container_) {
        auto* old=container_;
        container_=nullptr;
        window_=nullptr;
        host_->layout()->removeWidget(old);
        delete old; // module resources were released while its native surface was alive
    }
    if (coin_) { coin_->show(); static_cast<GraphicView*>(host_)->requestSelectionRedraw(); }
    coin_=nullptr;
    // The checked item always reflects the currently active renderer.
    // Triggering the already checked Coin item can remember safe mode.
    if (coinAction_) coinAction_->setChecked(true);
    if (!message.isEmpty()) {
        qInfo().noquote() << message;
        owner_->statusBar()->showMessage(message,12000);
    }
}
void Controller::invalidate() {
    dirty_=true; selectionDirty_=true; pendingStale_=true; gesture_.reset();
}
void Controller::selectionChanged() { selectionDirty_=true; }
void Controller::notified(void* data,SoSensor*) { static_cast<Controller*>(data)->invalidate(); }
void Controller::overlayNotified(void* data,SoSensor*) { static_cast<Controller*>(data)->overlayDirty_=true; }
bool Controller::attach(SoNodeSensor& sensor,SoNode* node)
{
    if (sensor.getAttachedNode()==node) return false;
    if (sensor.getAttachedNode()) sensor.detach();
    if (node) sensor.attach(node);
    return true;
}
QModelIndex Controller::root() const { return model_->index(0,0); }
Viewport Controller::viewport() const
{
    if (!window_) return {0,0};
    return {uint32_t(std::max(0,qRound(window_->width()*window_->devicePixelRatio()))),
            uint32_t(std::max(0,qRound(window_->height()*window_->devicePixelRatio())))};
}
std::optional<SavedCamera> Controller::camera() const
{
    auto* scene=model_->getSceneKit();
    return scene ? native_extraction::readCamera(*scene) : std::nullopt;
}
void Controller::refreshScene()
{
    auto* scene=model_->getSceneKit();
    require(scene!=nullptr,"No active scientific scene");
    auto tree=SceneInstanceBuilder::build(scene);
    require(tree.layoutRoot!=nullptr,"No native layout");
    native_extraction::validateLayout(*tree.layoutRoot);
    // Exactly the accepted private occurrence preparation; no tracker solve.
    tree.layoutRoot->updateTree(Transform::Identity);
    auto extracted=native_extraction::extract(*tree.layoutRoot,true);
    const auto world=native_extraction::readWorldPresentation(*scene);
    require(world.camera.has_value(),"Native camera unavailable");
    require(extracted.occurrences.size()==extracted.snapshot.instances().size(),"Incorrect occurrence count");
    std::vector<OccurrenceMapping> mappings;
    mappings.reserve(extracted.occurrences.size());
    const auto modelRoot=root();
    require(modelRoot.isValid() && model_->getInstance(modelRoot) &&
            model_->getInstance(modelRoot)->getNode()==tree.layoutRoot->getNode(),
            "Native scene tree root mismatch");
    for (const auto& occurrence:extracted.occurrences) {
        // Check the actual Coin node as well as row path, never resolve by
        // URL (shared occurrences can have the same names or node pointer).
        const auto index=atRows(*model_,modelRoot,occurrence.childRows);
        const auto* instance=model_->getInstance(index);
        auto* source=tree.layoutRoot;
        for (int row:occurrence.childRows) source=source ? source->childAt(row) : nullptr;
        require(index.isValid() && instance && source && instance->getNode()==source->getNode() &&
                occurrence.id==mappings.size(),"Occurrence/model path mismatch");
        mappings.push_back({occurrence.childRows,QPersistentModelIndex(index)});
    }

    // Qt/Coin objects and persistent indexes never cross this thread boundary.
    // The extracted value graph and copied World are immutable, with no live
    // scene pointers. Keep one task at most; discard obsolete results.
    pendingMapping_=std::move(mappings);
    pendingStale_=false;
    pendingRevision_=std::async(std::launch::async,
        [extracted=std::move(extracted),world]() {
            PreparedRevision revision;
            revision.bytes=QJsonDocument(native_extraction::snapshotJson(extracted,world)).toJson(QJsonDocument::Compact);
            revision.snapshot=std::make_unique<SnapshotFile>(parseSnapshot(revision.bytes,true));
            const auto emptyBounds=revision.snapshot->editorBounds();
            revision.presentation=std::make_unique<SnapshotView>(revision.snapshot->scene,
                revision.snapshot->authoredCount,&emptyBounds);
            return revision;
        });
    owner_->statusBar()->showMessage(tr("Preparing Filament scene..."));
}
bool Controller::finishRefresh()
{
    if (!pendingRevision_.valid()) return true;
    if (pendingRevision_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return false;
    auto mappings=std::move(pendingMapping_);
    if (pendingStale_) {
        // Ignore failures from an obsolete revision, not the current one.
        try { (void)pendingRevision_.get(); } catch (...) {}
        return true;
    }
    publishRevision(pendingRevision_.get(),std::move(mappings));
    return true;
}
void Controller::publishRevision(PreparedRevision revision,std::vector<OccurrenceMapping> mappings)
{
    auto& bytes=revision.bytes;
    auto& next=revision.snapshot;
    auto& nextView=revision.presentation;
    require(mappings.size()==next->authoredCount,"Incorrect prepared occurrence count");
    // Only the validated presentation is sent through the C ABI, in memory.
    // Camera-only updates never execute this upload path.
    if (!session_ || !snapshot_ || snapshot_->nonCameraDigest!=next->nonCameraDigest) {
        char error[1024]{};
        const char* revision="initial";
        if (!session_) {
            session_=api_->create(reinterpret_cast<void*>(window_->winId()),materialPath_.constData(),
                                  bytes.constData(),uint64_t(bytes.size()),requestedApi_,error,sizeof(error));
            if (!session_) throw std::runtime_error(error[0] ? error : "Bridge initialization failed");
            resolvedApi_=api_->resolved_api(session_);
            if (resolvedApi_==TPP_API_AUTO || (requestedApi_!=TPP_API_AUTO && resolvedApi_!=requestedApi_))
                throw std::runtime_error("Bridge selected an unexpected backend");
        } else {
            const auto result=api_->replace_scene(session_,bytes.constData(),uint64_t(bytes.size()),error,sizeof(error));
            if (result!=TPP_REVISION_INCREMENTAL && result!=TPP_REVISION_REBUILT)
                throw std::runtime_error(error[0] ? error : "Bridge replacement failed");
            revision=result==TPP_REVISION_INCREMENTAL ? "incremental" : "scene-rebuild";
        }
        // IDs are revision-local; republish native selection, style and
        // overlay. No old mapping may be used for a newly submitted frame.
        highlighted_.clear();
        overlayDirty_=true;
        overlayBounds_.reset();
        lastMode_=99;
        lastAtmosphere_=99;
        qInfo().noquote() << "Embedded Filament revision:" << revision << backendName()
                         << "surfaces:" << qulonglong(next->authoredCount);
    }
    presentation_.reset();
    snapshot_=std::move(next);
    presentation_=std::move(nextView);
    mapping_=std::move(mappings);
    dirty_=false;
    selectionDirty_=true;
    displayedCamera_.reset(); // no picks until new geometry/camera have been submitted
    sinceRefresh_.restart();
}
QString Controller::backendName() const
{
    if (resolvedApi_==TPP_API_OPENGL) return "OpenGL";
    if (resolvedApi_==TPP_API_VULKAN) return "Vulkan";
    if (resolvedApi_==TPP_API_METAL) return "Metal";
    return "unknown";
}
void Controller::applySelection()
{
    std::set<Rows> paths;
    const auto modelRoot=root();
    for (const auto& index:selection_->selectedRows(0))
        if (auto rows=rowsFromRoot(index,modelRoot)) paths.insert(std::move(*rows));
    std::vector<uint64_t> next;
    if (!paths.empty()) {
        for (std::size_t k=0;k<mapping_.size();++k) {
            if (selectedByAncestor(mapping_[k].rows,paths)) {
                if (!mapping_[k].stillMatches(*model_,modelRoot)) { invalidate(); return; }
                const auto& instance=snapshot_->scene.instances()[k];
                if (instance.selectable && snapshot_->scene.appearances()[instance.appearance].rgba[3]>0)
                    next.push_back(instance.id);
            }
        }
    }
    if (next!=highlighted_) {
        char error[1024]{};
        if (!api_->select(session_,next.data(),uint64_t(next.size()),error,sizeof(error)))
            throw std::runtime_error(error[0] ? error : "Bridge selection failed");
        highlighted_=std::move(next);
    }
    selectionDirty_=false;
}
void Controller::applyRayOverlay()
{
    const auto result=native_extraction::readRayOverlay(*graphics_->rays());
    std::vector<TppOverlayPoint> points;
    points.reserve(result.points.size());
    for (auto p:result.points) points.push_back({p.x,p.y,p.z});
    const uint32_t flags=(result.rays ? TPP_SHOW_RAYS : 0u) | (result.photons ? TPP_SHOW_PHOTONS : 0u);
    char error[1024]{};
    if (!api_->overlay(session_,points.data(),uint64_t(points.size()),result.lengths.data(),
                       uint64_t(result.lengths.size()),flags,error,sizeof(error)))
        throw std::runtime_error(error[0] ? error : "Bridge ray overlay failed");
    overlayBounds_.reset();
    if (flags && !result.points.empty()) {
        overlayBounds_.emplace();
        for (auto p:result.points) overlayBounds_->add(p);
    }
    // Share the original Coin display actions. Reflect actual visibility
    // after a script has explicitly requested rays. setChecked does not
    // emit the triggered signal used by the original visibility slots.
    if (graphics_->rays()->getNumChildren()) {
        auto* view=static_cast<GraphicView*>(host_);
        view->rayDisplayAction()->setChecked(result.rays);
        view->photonDisplayAction()->setChecked(result.photons);
    }
    overlayDirty_=false;
}
void Controller::tick()
{
    if (!window_ || !window_->isExposed() || (ready_ && !ready_())) return;
    const auto size=viewport();
    if (!size.width || !size.height) return;
    try {
        auto* scene=model_->getSceneKit();
        if (attach(overlaySensor_,graphics_->rays())) overlayDirty_=true;
        const bool changedLayout=attach(layout_,scene ? scene->getLayout() : nullptr);
        const bool changedSun=attach(sun_,scene ? scene->getPart("world.sun",false) : nullptr);
        const bool changedTerrain=attach(terrain_,scene ? scene->getPart("world.terrain",false) : nullptr);
        if (scene!=lastScene_ || changedLayout || changedSun || changedTerrain) {
            lastScene_=scene;
            invalidate();
        }
        if (!finishRefresh()) return;
        if (dirty_ || !session_) {
            if (session_ && sinceRefresh_.isValid() && sinceRefresh_.elapsed()<200) return;
            refreshScene();
            return; // worker completes on a later timer tick
        }
        if (selectionDirty_) applySelection();
        if (dirty_) return;
        if (overlayDirty_) applyRayOverlay();
        syncStyle();
        syncAtmosphere();
        const auto saved=camera();
        require(saved.has_value(),"Native camera unavailable");
        const auto current=presentation_->savedCamera(*saved,size,overlayBounds_ ? &*overlayBounds_ : nullptr);
        char error[1024]{};
        const auto data=bridgeCamera(current);
        const auto result=api_->render(session_,&data,size.width,size.height,error,sizeof(error));
        if (result==TPP_FRAME_ERROR) throw std::runtime_error(error[0] ? error : "Bridge rendering failed");
        if (result==TPP_FRAME_SUBMITTED) {
            if (rememberFilament_) {
                rememberPreference("filament");
                rememberFilament_=false;
            }
            if (!displayedCamera_) owner_->statusBar()->showMessage(tr("Filament %1 viewport active").arg(backendName()),5000);
            displayedCamera_=current;
            displayedViewport_=size;
        }
    } catch (const std::exception& e) {
        stop(tr("Filament stopped; Coin3D restored: %1").arg(QString::fromUtf8(e.what())));
    }
}
bool Controller::canUseCameraCommands() const
{
    // Menu commands access the current camera and validated bounds, not
    // the last rendered frame. A deferred frame or resize is not a reason
    // to discard a keyboard/menu camera command.
    if (!window_ || !presentation_ || dirty_ || (ready_ && !ready_())) return false;
    const auto size=viewport();
    return size.width && size.height;
}
bool Controller::canInteract() const
{
    if (!canUseCameraCommands() || !session_ || !displayedCamera_) return false;
    const auto size=viewport();
    return size.width==displayedViewport_.width && size.height==displayedViewport_.height;
}
void Controller::writeCamera(const SavedCamera& next)
{
    auto* scene=model_->getSceneKit();
    auto* kit=scene ? dynamic_cast<TCameraKit*>(scene->getPart("world.camera",false)) : nullptr;
    if (!kit) return;
    next.validate();
    // Only the existing presentation camera fields are written. Its normal
    // sensor bridge updates the hidden Coin camera for a seamless return.
    const auto p=next.position;
    if (std::max({std::abs(p.x),std::abs(p.y),std::abs(p.z)})>std::numeric_limits<float>::max()) return;
    const SbVec3f position{float(p.x),float(p.y),float(p.z)};
    const SbVec2f rotation{float(next.azimuth),float(next.elevation)};
    if (kit->position.getValue()!=position) kit->position.setValue(position);
    if (kit->rotation.getValue()!=rotation) kit->rotation.setValue(rotation);
    if (kit->orthographicHeight.getValue()!=next.orthographicHeight)
        kit->orthographicHeight.setValue(next.orthographicHeight);
    if (bool(kit->perspective.getValue())!=next.perspective) kit->perspective.setValue(next.perspective);
}
void Controller::press(const QPointF& point,Qt::KeyboardModifiers modifiers)
{
    gesture_.reset();
    if (!canInteract()) return;
    try { gesture_=camera(); } catch (...) { return; }
    pressed_=point;
    modifiers_=modifiers;
    gestureAnchor_.reset(); cursorAnchor_.reset(); rotationRay_.reset();
    try {
        const auto size=viewport();
        const auto scale=window_->devicePixelRatio();
        const bool pan=modifiers & Qt::ShiftModifier && !(modifiers & (Qt::AltModifier|Qt::ControlModifier));
        gestureAnchor_=navigationAnchor(*presentation_,*displayedCamera_,size,
            pan ? point.x()*scale : size.width/2.,pan ? point.y()*scale : size.height/2.);
        if (gesture_->perspective && (modifiers & Qt::ShiftModifier)) {
            if (modifiers & Qt::AltModifier)
                cursorAnchor_=navigationAnchor(*presentation_,*displayedCamera_,size,point.x()*scale,point.y()*scale);
            else if (modifiers & Qt::ControlModifier)
                rotationRay_=cameraPickRay(*displayedCamera_,size,point.x()*scale,point.y()*scale).direction;
        }
    } catch (...) {}
    dragged_=false;
}
void Controller::move(const QPointF& point)
{
    if (!gesture_ || !canInteract()) return;
    const auto delta=point-pressed_;
    if (!dragged_ && delta.manhattanLength()<QApplication::startDragDistance()) return;
    dragged_=true;
    const auto mode=modifiers_ & Qt::AltModifier ? DragMode::Orbit :
                    modifiers_ & Qt::ControlModifier ? DragMode::Rotate :
                    modifiers_ & Qt::ShiftModifier ? DragMode::Pan : DragMode::Orbit;
    try {
        const auto scale=window_->devicePixelRatio();
        const auto size=viewport();
        const double x=point.x()*scale,y=point.y()*scale;
        if (mode==DragMode::Pan && gestureAnchor_)
            writeCamera(panAnchor(*gesture_,*gestureAnchor_,size,x,y));
        else if (mode==DragMode::Orbit && gestureAnchor_ && cursorAnchor_) {
            if (auto c=orbitAnchor(*gesture_,*gestureAnchor_,*cursorAnchor_,size,x,y)) writeCamera(*c);
        } else if (mode==DragMode::Rotate && rotationRay_) {
            if (auto c=alignRay(*gesture_,localRay(*gesture_,size,x,y),*rotationRay_)) writeCamera(*c);
        } else
            writeCamera(dragCamera(*gesture_,gestureAnchor_.value_or(presentation_->center()),size,
                        delta.x()*scale,delta.y()*scale,mode));
    } catch (const std::exception& e) { qWarning() << "Filament navigation rejected:" << e.what(); }
}
void Controller::release(const QPointF& point)
{
    const bool pick=gesture_.has_value() && !dragged_ &&
        !(modifiers_ & (Qt::AltModifier|Qt::ShiftModifier)) &&
        (point-pressed_).manhattanLength()<QApplication::startDragDistance() && canInteract();
    gesture_.reset();
    if (!pick) return;
    try {
        // Use the last submitted camera and exact device-pixel viewport,
        // never the latest unpresented parameters or a stale occurrence map.
        const auto& c=*displayedCamera_;
        const auto scale=window_->devicePixelRatio();
        const auto ray=cameraPickRay(c,displayedViewport_,point.x()*scale,point.y()*scale);
        const auto forward=normalized(c.target-c.eye);
        const double cosine=dot(ray.direction,forward);
        const auto id=presentation_->pick(ray,c.nearPlane/cosine,c.farPlane/cosine);
        QModelIndex index;
        if (id) {
            if (*id>=mapping_.size() || !mapping_[std::size_t(*id)].stillMatches(*model_,root())) {
                invalidate(); return;
            }
            index=mapping_[std::size_t(*id)].index;
        }
        pick_(index,bool(modifiers_ & Qt::ControlModifier));
    } catch (const std::exception& e) { qWarning() << "Filament pick rejected:" << e.what(); }
}
void Controller::wheel(const QPointF& point,double steps,Qt::KeyboardModifiers modifiers)
{
    if (!canInteract() || steps==0) return;
    try {
        if (auto saved=camera()) {
            const auto size=viewport();
            const auto scale=window_->devicePixelRatio();
            const bool center=modifiers & (Qt::ControlModifier|Qt::AltModifier);
            const double x=center ? size.width/2. : point.x()*scale;
            const double y=center ? size.height/2. : point.y()*scale;
            const auto current=presentation_->savedCamera(*saved,size);
            const auto anchor=navigationAnchor(*presentation_,current,size,x,y);
            if (anchor || !saved->perspective)
                writeCamera(zoomAt(*saved,anchor.value_or(presentation_->center()),size,x,y,steps,
                                   bool(modifiers & Qt::ShiftModifier)));
        }
    } catch (const std::exception& e) { qWarning() << "Filament zoom rejected:" << e.what(); }
}
void Controller::fitAll()
{
    if (!canUseCameraCommands()) return;
    try { if (auto saved=camera()) writeCamera(viewAllCamera(*saved,presentation_->bounds(),viewport())); }
    catch (const std::exception& e) { qWarning() << "Filament fit rejected:" << e.what(); }
}
void Controller::aim(double x,double y,double z)
{
    if (!canUseCameraCommands()) return;
    try { if (auto saved=camera()) writeCamera(aimCamera(*saved,{x,y,z},presentation_->bounds(),viewport())); }
    catch (const std::exception& e) { qWarning() << "Filament selected view rejected:" << e.what(); }
}
void Controller::orient(double az,double el,bool anchored)
{
    if (!canUseCameraCommands()) return;
    try {
        if (auto saved=camera()) {
            const auto next=directionView(*saved,az,el,anchored,*presentation_,viewport());
            writeCamera(next);
            if (next.forward().z>1e-12)
                owner_->statusBar()->showMessage(tr("Looking upward; Camera > All returns to the plant"),8000);
        }
    } catch (const std::exception& e) { qWarning() << "Filament direction rejected:" << e.what(); }
}
void Controller::contextMenu(const QPoint& global)
{
    static_cast<GraphicView*>(host_)->showContextMenu(host_->mapFromGlobal(global));
}
void Controller::syncStyle()
{
    const auto mode=static_cast<GraphicView*>(host_)->viewportDrawMode();
    aim_=window_->isActive() && bool(QApplication::keyboardModifiers() &
        (Qt::AltModifier|Qt::ShiftModifier|Qt::ControlModifier));
    if (lastMode_==mode && lastAim_==aim_) return;
    char error[1024]{};
    if (!api_->style(session_,mode,aim_ ? 1u : 0u,error,sizeof(error)))
        throw std::runtime_error(error[0] ? error : "Bridge display style failed");
    lastMode_=mode; lastAim_=aim_;
}
void Controller::syncAtmosphere()
{
    const uint32_t sky=skyAction_->isChecked() ? 1u : 0u;
    const uint32_t haze=hazeAction_->isChecked() ? 1u : 0u;
    const uint32_t flags=sky | (haze<<1);
    if (lastAtmosphere_==flags) return;
    char error[1024]{};
    if (!api_->atmosphere(session_,sky,haze,error,sizeof(error)))
        throw std::runtime_error(error[0] ? error : "Bridge atmosphere update failed");
    lastAtmosphere_=flags;
}
void Controller::projection()
{
    if (!canUseCameraCommands()) return;
    try { if (auto saved=camera()) { saved->perspective=!saved->perspective; writeCamera(*saved); } }
    catch (const std::exception& e) { qWarning() << "Filament projection rejected:" << e.what(); }
}
}
