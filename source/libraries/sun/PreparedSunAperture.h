#pragma once

#include <vector>
#include <QPair>
#include <QVector>

#include "libraries/TonatiuhLibraries.h"
#include "libraries/math/3D/Box3D.h"
#include "libraries/math/3D/Transform.h"

// Local analytical bounds and the pre-resolved placement in the sun frame.
// No display mesh, graphics node, material or Coin object is involved.
struct ApertureSurface
{
    Box3D localBox;
    Transform toSun;
};

// Value-owned numerical aperture. Preparation mutates this value; workers
// receive a const reference to a completed copy owned by the trace context.
class TONATIUH_LIBRARIES PreparedSunAperture
{
public:
    double getArea() const;
    const std::vector<QPair<int, int>>& getCells() const { return m_cells; }
    vec3d Sample(double u, double v, int w, int h) const;
    void setSize(double xMin, double xMax, double yMin, double yMax, double delta);
    void findTexture(int xPixels, int yPixels, const QVector<ApertureSurface>& surfaces);

    double xMin() const { return m_xMin; }
    double xMax() const { return m_xMax; }
    double yMin() const { return m_yMin; }
    double yMax() const { return m_yMax; }

private:
    double m_xMin = -0.5;
    double m_xMax = 0.5;
    double m_yMin = -0.5;
    double m_yMax = 0.5;
    double m_delta = 100.;
    int m_xCells = 0;
    int m_yCells = 0;
    std::vector<QPair<int, int>> m_cells;
};
