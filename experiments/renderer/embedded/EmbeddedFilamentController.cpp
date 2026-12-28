#include "EmbeddedFilamentController.h"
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
#include <QApplication>
#include <QFileInfo>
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
#include <QSignalBlocker>
#include <QStatusBar>
#include <QWheelEvent>
#include <QWindow>
#include <QDebug>

namespace embedded_filament {
using namespace visualization;
namespace {
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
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
        if (e->button()==Qt::LeftButton) { controller_.press(e->position(),e->modifiers()); e->accept(); }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (e->buttons() & Qt::LeftButton) controller_.move(e->position());
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button()==Qt::LeftButton) controller_.release(e->position());
    }
    void wheelEvent(QWheelEvent* e) override { controller_.wheel(e->angleDelta().y()/120.); }
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key()==Qt::Key_P) controller_.projection();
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
    action_=menu->addAction(tr("Filament viewport (experimental)"));
    action_->setCheckable(true);
    auto* graphicView=static_cast<GraphicView*>(host_);
    menu->addSeparator();
    menu->addAction(graphicView->rayDisplayAction());
    menu->addAction(graphicView->photonDisplayAction());
    action_->setToolTip(tr("Switch the primary viewport between Coin3D and Filament"));
    connect(action_,&QAction::toggled,this,&Controller::toggle);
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
}

Controller::~Controller() { stop(); }
void Controller::toggle(bool enabled)
{
    if (!enabled) { stop(tr("Coin3D viewport restored")); return; }
    if (container_) return;
    try {
#if defined(Q_OS_LINUX)
        require(QGuiApplication::platformName()=="xcb","Filament requires the xcb native platform on Linux");
#endif
        const auto path=qEnvironmentVariable("TONATIUHPP_FILAMENT_BRIDGE");
        const QFileInfo file(path);
        require(file.isAbsolute() && file.isFile(),"Set TONATIUHPP_FILAMENT_BRIDGE to the absolute bridge library path");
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
        const auto entry=reinterpret_cast<TppFilamentBridgeEntryV2>(library_.resolve("tpp_filament_bridge_v2"));
        require(entry!=nullptr,"Missing bridge ABI entry point");
        api_=entry();
        require(api_ && api_->version==TPP_FILAMENT_BRIDGE_VERSION &&
                api_->struct_size==sizeof(TppFilamentBridgeV2) &&
                api_->create && api_->destroy && api_->render && api_->select && api_->overlay && api_->resolved_api,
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
        dirty_=true;
        selectionDirty_=true;
        sinceRefresh_.invalidate();
        timer_.start();
        owner_->statusBar()->showMessage(tr("Initializing experimental Filament viewport..."));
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
}
void Controller::surfaceChanged()
{
    releaseSurface();
    dirty_=true;
    selectionDirty_=true;
}
void Controller::stop(const QString& message)
{
    timer_.stop();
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
    if (action_) {
        const QSignalBlocker blocker(action_);
        action_->setChecked(false);
    }
    if (!message.isEmpty()) {
        qInfo().noquote() << message;
        owner_->statusBar()->showMessage(message,12000);
    }
}
void Controller::invalidate() { dirty_=true; selectionDirty_=true; gesture_.reset(); }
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
    auto extracted=native_extraction::extract(*tree.layoutRoot);
    auto bytes=QJsonDocument(native_extraction::snapshotJson(extracted,*scene)).toJson(QJsonDocument::Compact);
    auto next=std::make_unique<SnapshotFile>(parseSnapshot(bytes));
    auto nextView=std::make_unique<SnapshotView>(next->scene,next->authoredCount);
    require(next->world.camera.has_value(),"Native camera unavailable");
    require(extracted.occurrences.size()==next->authoredCount,"Incorrect occurrence count");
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

    // Only the validated presentation is sent through the C ABI, in memory.
    // Camera-only updates never execute this upload path.
    if (!session_ || !snapshot_ || snapshot_->nonCameraDigest!=next->nonCameraDigest) {
        releaseSurface();
        char error[1024]{};
        session_=api_->create(reinterpret_cast<void*>(window_->winId()),materialPath_.constData(),
                              bytes.constData(),uint64_t(bytes.size()),requestedApi_,error,sizeof(error));
        if (!session_) throw std::runtime_error(error[0] ? error : "Bridge initialization failed");
        resolvedApi_=api_->resolved_api(session_);
        if (resolvedApi_==TPP_API_AUTO || (requestedApi_!=TPP_API_AUTO && resolvedApi_!=requestedApi_))
            throw std::runtime_error("Bridge selected an unexpected backend");
        qInfo() << "Embedded Filament:" << backendName() << "authored surfaces:" << qulonglong(next->authoredCount);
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
        if (dirty_ || !session_) {
            if (session_ && sinceRefresh_.isValid() && sinceRefresh_.elapsed()<200) return;
            refreshScene();
        }
        if (selectionDirty_) applySelection();
        if (dirty_) return;
        if (overlayDirty_) applyRayOverlay();
        const auto saved=camera();
        require(saved.has_value(),"Native camera unavailable");
        const auto current=presentation_->savedCamera(*saved,size,overlayBounds_ ? &*overlayBounds_ : nullptr);
        char error[1024]{};
        const auto data=bridgeCamera(current);
        const auto result=api_->render(session_,&data,size.width,size.height,error,sizeof(error));
        if (result==TPP_FRAME_ERROR) throw std::runtime_error(error[0] ? error : "Bridge rendering failed");
        if (result==TPP_FRAME_SUBMITTED) {
            if (!displayedCamera_) owner_->statusBar()->showMessage(tr("Filament %1 viewport active").arg(backendName()),5000);
            displayedCamera_=current;
            displayedViewport_=size;
        }
    } catch (const std::exception& e) {
        stop(tr("Filament stopped; Coin3D restored: %1").arg(QString::fromUtf8(e.what())));
    }
}
bool Controller::canInteract() const
{
    if (!window_ || !session_ || dirty_ || !displayedCamera_ || !presentation_ ||
        (ready_ && !ready_())) return false;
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
    dragged_=false;
}
void Controller::move(const QPointF& point)
{
    if (!gesture_ || !canInteract()) return;
    const auto delta=point-pressed_;
    if (!dragged_ && delta.manhattanLength()<QApplication::startDragDistance()) return;
    dragged_=true;
    const auto mode=modifiers_ & Qt::ShiftModifier ? DragMode::Pan :
                    modifiers_ & Qt::ControlModifier ? DragMode::Rotate : DragMode::Orbit;
    try {
        const auto scale=window_->devicePixelRatio();
        writeCamera(dragCamera(*gesture_,presentation_->center(),viewport(),
                    delta.x()*scale,delta.y()*scale,mode));
    } catch (const std::exception& e) { qWarning() << "Filament navigation rejected:" << e.what(); }
}
void Controller::release(const QPointF& point)
{
    const bool pick=gesture_.has_value() && !dragged_ &&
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
void Controller::wheel(double steps)
{
    if (!canInteract()) return;
    try { if (auto saved=camera()) writeCamera(zoomCamera(*saved,presentation_->center(),steps)); }
    catch (const std::exception& e) { qWarning() << "Filament zoom rejected:" << e.what(); }
}
void Controller::projection()
{
    if (!canInteract()) return;
    try { if (auto saved=camera()) { saved->perspective=!saved->perspective; writeCamera(*saved); } }
    catch (const std::exception& e) { qWarning() << "Filament projection rejected:" << e.what(); }
}
}
