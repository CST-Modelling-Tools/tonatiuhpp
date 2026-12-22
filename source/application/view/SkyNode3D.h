#pragma once

#include <Inventor/nodes/SoSubNode.h>

class SoCamera;
class SoPerspectiveCamera;
class SoSeparator;
class SoGLRenderAction;

// Render-only background, excluded from layout bounds and picking.
class SkyNode3D : public SoNode
{
    SO_NODE_HEADER(SkyNode3D);

public:
    static void initClass();
    SkyNode3D();
    SoSeparator* getRoot() { return m_root; }
    const SoPerspectiveCamera* skyCamera() const { return m_camera; }
    void updateSkyCamera(SoCamera* camera, double angleDegrees);
    void GLRender(SoGLRenderAction* action) override;

protected:
    ~SkyNode3D() override;

private:
    SoSeparator* makeSky();
    SoSeparator* makeLabels();
    SoSeparator* m_root = nullptr;
    SoPerspectiveCamera* m_camera = nullptr;
};
