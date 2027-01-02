#pragma once
#include "../FilamentBridge.h"
#include "../SnapshotView.h"
#include "../../filament/SnapshotFile.h"
#include "OccurrenceMapping.h"
#include "Navigation.h"
#include <QObject>
#include <QElapsedTimer>
#include <QLibrary>
#include <QTimer>
#include <QPointF>
#include <Inventor/sensors/SoNodeSensor.h>
#include <functional>
#include <future>
#include <memory>

class QMainWindow;
class QFrame;
class QWidget;
class QAction;
class QItemSelectionModel;
class QWindow;
class SceneTreeModel;
class TSceneKit;
class GraphicRoot;

namespace embedded_filament {
class ViewportWindow;
class Controller final : public QObject {
public:
    using Ready=std::function<bool()>;
    using Pick=std::function<void(const QModelIndex&,bool)>;
    Controller(QMainWindow* owner,QFrame* view,SceneTreeModel* model,QItemSelectionModel* selection,GraphicRoot* graphics,
               Ready ready,Pick pick);
    ~Controller() override;
    static constexpr const char* controllerName="tonatiuhppEmbeddedFilament";
private:
    friend class ViewportWindow;
    void startPreferred();
    void preferFilament();
    void preferCoin();
    void rememberPreference(const char* value);
    void toggle(bool checked);
    void stop(const QString& message={});
    void tick();
    void releaseSurface() noexcept;
    void invalidate();
    void selectionChanged();
    void refreshScene();
    bool finishRefresh();
    struct PreparedRevision {
        QByteArray bytes;
        std::unique_ptr<SnapshotFile> snapshot;
        std::unique_ptr<visualization::SnapshotView> presentation;
    };
    void publishRevision(PreparedRevision revision,std::vector<OccurrenceMapping> mappings);
    std::future<PreparedRevision> pendingRevision_;
    std::vector<OccurrenceMapping> pendingMapping_;
    bool pendingStale_=false;
    void applySelection();
    void applyRayOverlay();
    void surfaceChanged();
    bool canInteract() const;
    bool canUseCameraCommands() const;
    visualization::Viewport viewport() const;
    std::optional<visualization::SavedCamera> camera() const;
    void writeCamera(const visualization::SavedCamera& camera);
    void press(const QPointF& point,Qt::KeyboardModifiers modifiers);
    void move(const QPointF& point);
    void release(const QPointF& point);
    void wheel(const QPointF& point,double steps,Qt::KeyboardModifiers modifiers);
    void fitAll();
    void aim(double x,double y,double z);
    void orient(double azimuth,double elevation,bool anchored);
    void contextMenu(const QPoint& global);
    void syncStyle();
    void syncAtmosphere();
    void projection();
    QString backendName() const;
    static void notified(void* data,SoSensor*);
    static void overlayNotified(void* data,SoSensor*);
    static bool attach(SoNodeSensor& sensor,SoNode* node);

    QMainWindow* owner_;
    QFrame* host_;
    SceneTreeModel* model_;
    QItemSelectionModel* selection_;
    GraphicRoot* graphics_;
    Ready ready_;
    Pick pick_;
    QAction* action_=nullptr;
    QAction* coinAction_=nullptr;
    bool startupPending_=true,sessionOverride_=false,rememberFilament_=false;
    QAction* skyAction_=nullptr;
    QAction* hazeAction_=nullptr;
    uint32_t lastAtmosphere_=99;
    QWidget* coin_=nullptr;
    QWidget* container_=nullptr;
    ViewportWindow* window_=nullptr; // owned by container
    QLibrary library_;
    const TppFilamentBridgeV5* api_=nullptr;
    void* session_=nullptr;
    uint32_t requestedApi_=TPP_API_AUTO,resolvedApi_=TPP_API_AUTO;
    QByteArray materialPath_;
    QTimer timer_;
    QElapsedTimer sinceRefresh_;
    SoNodeSensor layout_,sun_,terrain_,overlaySensor_;
    bool overlayDirty_=true;
    std::optional<visualization::Bounds> overlayBounds_;
    TSceneKit* lastScene_=nullptr; // equality only; never dereferenced
    bool dirty_=true,selectionDirty_=true,dragged_=false;
    std::unique_ptr<SnapshotFile> snapshot_;
    std::unique_ptr<visualization::SnapshotView> presentation_;
    std::vector<OccurrenceMapping> mapping_;
    std::vector<uint64_t> highlighted_;
    QModelIndex root() const;
    QPointF pressed_;
    Qt::KeyboardModifiers modifiers_{};
    std::optional<visualization::SavedCamera> gesture_;
    std::optional<visualization::Vec3> gestureAnchor_,cursorAnchor_;
    std::optional<visualization::Vec3> rotationRay_;
    uint32_t lastMode_=99;
    bool aim_=false,lastAim_=false;
    std::optional<visualization::CameraState> displayedCamera_;
    visualization::Viewport displayedViewport_{0,0};
};
}
