#pragma once

#include <QAbstractItemView>
#include <functional>
#include <utility>
#include <Inventor/SoPath.h>

class GraphicRoot;
class QModelIndex;
class SbViewportRegion;
class SoCamera;
class SoQtExaminerViewer;
//class ConstrainedViewer;
class TSeparatorKit;
class SoPerspectiveCamera;
class SoNodeSensor;
class SoSensor;
//!  GraphicView class implements a 3D representation of items from a model.
class QActionGroup;
class TPerspectiveCamera;
class QPushButton;


class GraphicView: public QFrame
{
    Q_OBJECT

public:
    GraphicView(QWidget* parent = 0);
    ~GraphicView();

    void setSceneGraph(GraphicRoot* sceneGraphRoot);

    SbViewportRegion getViewportRegion() const;
    SoCamera* getCamera() const;
    void showRays();
    // Optional presentation-only callbacks. Empty in the normal Coin viewer.
    void setAlternateCameraCommands(std::function<void()> fit,
        std::function<void(double,double,bool)> orient,
        std::function<void(double,double,double)> aim) {
        alternateFit_=std::move(fit); alternateOrient_=std::move(orient); alternateAim_=std::move(aim);
    }
    unsigned viewportDrawMode() const;
    bool triggerViewportShortcut(QKeyEvent* event);
    QAction* rayDisplayAction() const { return actionShowRays; }
    QAction* photonDisplayAction() const { return actionShowPhotons; }
    void render();
    void requestSelectionRedraw();
    void syncSkyCamera();
    void setMultipleSceneSelection(bool multiple);
    QObject* selectionInputTarget() const;

signals:
    void scenePicked(const SoPath* path, bool toggle);

public slots:
    void showContextMenu(QPoint);

    void onViewHome();
    void onViewSelected();
    void onViewAll();

    void on_actionViewX_triggered();
    void on_actionViewY_triggered();
    void on_actionViewZ_triggered();

    void on_actionViewSun_triggered();
    void on_actionViewSunFrom_triggered();
    void on_actionViewSunAnchoredTo_triggered();
    void on_actionViewSunAnchoredFrom_triggered();

    void on_actionViewGroup_triggered(QAction* action);
    void on_actionDrawSwitch_triggered();
    void onShowRays(bool on);
    void onShowPhotons(bool on);
    void hideMenu();

public:
    QObject* m_filter;

protected:
    void mousePressEvent(QMouseEvent* event);
    void mouseReleaseEvent(QMouseEvent* event);
    void mouseMoveEvent(QMouseEvent* event);
    void wheelEvent(QWheelEvent* event);

    void keyPressEvent(QKeyEvent* event);
    void keyReleaseEvent(QKeyEvent* event);

    void focusInEvent(QFocusEvent* event);
    void focusOutEvent(QFocusEvent* event);
    void resizeEvent(QResizeEvent* event);

//    void paintEvent(QPaintEvent* event);
    bool eventFilter(QObject *obj, QEvent *event);


    void initCursors();
    void initContextMenu();
    void setCameraView(double azimuth, double elevation, bool shift = false, bool alt = false);
    void setCameraViewTemp(double azimuth, double elevation);

private:
    static void onViewerCameraChanged(void* data, SoSensor*);
    static SoCamera* changeProjection(void* data, bool perspective);
    static void cameraPresentationChanged(void* data);
    void attachViewerCameraSensor(SoCamera* camera);
    void pickScene(const QPointF& point, const QSize& viewport, bool toggle);

    std::function<void()> alternateFit_;
    std::function<void(double,double,bool)> alternateOrient_;
    std::function<void(double,double,double)> alternateAim_;
    GraphicRoot* m_graphicRoot;
    SoQtExaminerViewer* m_viewer;
    SoNodeSensor* m_viewerCameraSensor;

    QPoint m_mousePressed;
    bool m_multipleSceneSelection = false;
    bool m_manualSelectionGesture = false;
    bool m_selectionDragged = false;
    Qt::KeyboardModifiers m_modifiersPressed;
    Qt::KeyboardModifiers m_modifiersKeys;
    TPerspectiveCamera* m_camera;
    QMap<QString, QCursor> m_cursors;

    QMenu* m_menu;

    QAction* m_actionViewHome;
    QAction* m_actionViewSelected;
    QAction* m_actionViewAll;

    QAction* actionViewX;
    QAction* actionViewY;
    QAction* actionViewZ;
    QAction* actionViewSun;
    QAction* actionViewSunFrom;
    QAction* actionViewSunAnchoredTo;
    QAction* actionViewSunAnchoredFrom;

    QActionGroup* actionViewGroup;
    QAction* actionDrawMaterial;
    QAction* actionDrawMaterialMesh;
    QAction* actionDrawMesh;
    QAction* actionDrawSwitch;

    QAction* actionShowRays;
    QAction* actionShowPhotons;
};
