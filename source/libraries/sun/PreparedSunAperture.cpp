#include "PreparedSunAperture.h"

#include <QImage>
#include <QPainter>
#include <QBrush>
#include <QPen>
#include <QPolygonF>

#include "libraries/math/gcf.h"

double PreparedSunAperture::getArea() const
{
    double dx = (m_xMax - m_xMin)/m_xCells;
    double dy = (m_yMax - m_yMin)/m_yCells;
    return dx*dy*m_cells.size();
}

/*!
 * Returns the indexes of the valid areas to the ray tracer.
 */
vec3d PreparedSunAperture::Sample(double u, double v, int w, int h) const //? w <> h
{
    if (u < 0. || u > 1. || v < 0. || v > 1.)
        gcf::SevereError("Function SunAperture::GetPoint3D called with invalid parameters");

    double xWidth = (m_xMax - m_xMin)/m_xCells;
    double yWidth = (m_yMax - m_yMin)/m_yCells;

    double x = m_xMin + (w + u)*xWidth;
    double y = m_yMin + (h + v)*yWidth;

    return vec3d(x, y, 0.);
}

void PreparedSunAperture::setSize(double xMin, double xMax, double yMin, double yMax, double delta)
{
    m_xMin = xMin - delta;
    m_xMax = xMax + delta;
    m_yMin = yMin - delta;
    m_yMax = yMax + delta;
    m_delta = delta;
}

void PreparedSunAperture::findTexture(int xPixels, int yPixels, const QVector<ApertureSurface>& surfaces)
{
    double xWidth = m_xMax - m_xMin;
    double yWidth = m_yMax - m_yMin;

    while (xWidth / xPixels < m_delta) xPixels--;
    double xStep = xWidth/xPixels;

    while (yWidth / yPixels < m_delta) yPixels--;
    double yStep = yWidth/yPixels;

    // The painter is destroyed before its stack-owned paint device. Keep
    // the same raster format, draw sequence and pixel sampling.
    QImage image(xPixels, yPixels, QImage::Format_Grayscale8);
    image.fill(Qt::black);

    QPainter painter(&image);

    QBrush brush(Qt::white);
    painter.setBrush(brush);

    QPen pen(Qt::white);
    painter.setPen(pen);

    painter.setRenderHint(QPainter::Antialiasing, false);

    for (const ApertureSurface& s : surfaces)
    {
        const vec3d& vA = s.localBox.min();
        const vec3d& vB = s.localBox.max();
        QVector<vec3d> ps;
        ps << vec3d(vA.x, vA.y, vA.z);
        ps << vec3d(vA.x, vA.y, vB.z);
        ps << vec3d(vA.x, vB.y, vA.z);
        ps << vec3d(vA.x, vB.y, vB.z);
        ps << vec3d(vB.x, vA.y, vA.z);
        ps << vec3d(vB.x, vA.y, vB.z);
        ps << vec3d(vB.x, vB.y, vA.z);
        ps << vec3d(vB.x, vB.y, vB.z);

        QVector<QPointF> qps;
        for (vec3d& p : ps) {
            p = s.toSun.transformPoint(p);
            QPointF q((p.x - m_xMin)/xStep, (p.y - m_yMin)/yStep);
            qps << q;
            painter.drawPoint(q); // for polygons smaller than pixel
        }

        painter.drawPolygon(QPolygonF({qps[0], qps[1], qps[3], qps[2]})); // -x
        painter.drawPolygon(QPolygonF({qps[4], qps[5], qps[7], qps[6]})); // +x
        painter.drawPolygon(QPolygonF({qps[0], qps[4], qps[5], qps[1]})); // -y
        painter.drawPolygon(QPolygonF({qps[2], qps[6], qps[7], qps[3]})); // +y
        painter.drawPolygon(QPolygonF({qps[0], qps[4], qps[6], qps[2]})); // -z
        painter.drawPolygon(QPolygonF({qps[5], qps[1], qps[3], qps[7]})); // +z
    }

    QVector<uchar> bmp;
    bmp.resize(xPixels*yPixels);

    QRgb black = qRgb(0, 0, 0);
    for (int i = 0; i < xPixels; ++i)
    {
        for (int j = 0; j < yPixels; ++j)
        {
            int v = 0;
            for (int qi = i - 1; qi <= i + 1; ++qi)
                for (int qj = j - 1; qj <= j + 1; ++qj)
                {
                    if (qi < 0 || qi >= xPixels) continue;
                    if (qj < 0 || qj >= yPixels) continue;
                    v += image.pixel(qi, qj) == black ? 0 : 1;
                }
            bmp[i*yPixels + j] = v > 0 ? 255 : 0;
        }
    }

    m_xCells = xPixels;
    m_yCells = yPixels;

    m_cells.clear();

    for (int i = 0; i < m_xCells; ++i)
        for (int j = 0; j < m_yCells; ++j)
            if (bmp[i*m_yCells + j] > 0)
                m_cells.push_back(QPair<int, int>(i, j));
}
