#pragma once
#include "kernel/TonatiuhKernel.h"

#include <Inventor/nodes/SoCamera.h>
#include <Inventor/nodes/SoPerspectiveCamera.h>
#include <QPointF>
#include "libraries/math/3D/vec3d.h"
#include <QPoint>
#include <QSize>

class SoQtExaminerViewer;
class SoCamera;
class SbViewportRegion;
using TonatiuhViewerCameraGetter = SoCamera* (*)(SoQtExaminerViewer*);
using TonatiuhViewerViewportGetter = const SbViewportRegion& (*)(SoQtExaminerViewer*);
// UI adapters install callouts without the kernel ever importing SoQt.
TONATIUH_KERNEL void tonatiuhSetCameraViewerBridge(
    TonatiuhViewerCameraGetter, TonatiuhViewerViewportGetter);
class TSeparatorKit;

class TONATIUH_KERNEL TPerspectiveCamera
{
public:
    TPerspectiveCamera();

    SoCamera* camera() const {return m_camera;}
    void setCamera(SoCamera* camera);
    // Per-view GUI adapters; the kernel never depends on SoQt.
    using ProjectionChanger = SoCamera* (*)(void*, bool);
    using PresentationChanged = void (*)(void*);
    void setPresentationBridge(void* context, ProjectionChanger projection,
                               PresentationChanged changed);
    void applyProjection(bool perspective, double angleDegrees, double orthoHeight);
    bool isPerspective() const;
    double angleDegrees() const { return m_angleDegrees; }
    double orthographicHeight() const;
    bool zoomOrthographic(QPointF pos, double zoom);
    vec3d orthographicRayOffset(QPointF pos) const;

    vec3d m_position;
    vec3d m_rotation; // {azimuth, elevation, 0}

    void saveTransform();
    void updateTransform();

    void shift(vec3d s);
    void rotate(double dAz, double dEl);
    void setRotation(double az, double el);
    void setRotationAt(vec3d aim);
    void orbit(double dAz, double dEl);
    void setOrbit(double az, double el, vec3d anchor);

    vec3d findRayGlobal0();
    vec3d findRayGlobal(SoQtExaminerViewer* viewer, QPointF pos);
    vec3d findRayLocal(SoQtExaminerViewer* viewer, QPoint pos);
    bool findAnchor(SoQtExaminerViewer* viewer, QPointF pos, SoNode* root, vec3d& anchor);
    bool findAnchor0(SoQtExaminerViewer* viewer, SoNode* root, vec3d& anchor);

    void findMoveAnchor(SoQtExaminerViewer* viewer, QPointF pos, SoNode* root);
    void moveShiftAnchor(SoQtExaminerViewer* viewer, QPointF pos, double zoom = 0.);
    void movePanAnchor(SoQtExaminerViewer* viewer, QPoint pos, double zoom = 0.);

    void findRotationAnchor(SoQtExaminerViewer* viewer, QPoint pos);
    void moveRotationAnchor(SoQtExaminerViewer* viewer, QPoint pos);

    void findOrbitAnchor(SoQtExaminerViewer* viewer, QPoint pos, SoNode* root);
    void moveOrbitAnchor(SoQtExaminerViewer* viewer, QPoint pos);

    void zoomCenter(SoQtExaminerViewer* viewer, SoNode* root, double zoom = 0.);
    void moveCameraPlane(SoQtExaminerViewer* viewer, QPointF pos, SoNode* root, double zoom);

    void setWindowSize(QSize s) {m_size = s;}

protected:
    SoCamera* m_camera = nullptr;
    void* m_presentationContext = nullptr;
    ProjectionChanger m_projectionChanger = nullptr;
    PresentationChanged m_presentationChanged = nullptr;
    double m_angleDegrees = 30.;
    double m_orthographicHeight = 1000.;

    QSize m_size;
    vec3d m_position0;
    vec3d m_rotation0;

    vec3d m_anchor;
    bool m_isAnchored = false;

    vec3d m_rotationAnchor; // direction

    vec3d m_orbitAnchor;
    bool m_isOrbitAnchored = false;
    bool m_useNear = false;
};

