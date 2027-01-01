#include "CurvePlot.h"
#include <utility>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

NativeCurvePlot::NativeCurvePlot(QWidget* parent):QWidget(parent)
{
    setMinimumSize(240,150);
}
void NativeCurvePlot::setCurve(QVector<QPointF> points,const QString& xLabel,const QString& yLabel)
{
    points_=std::move(points); xLabel_=xLabel; yLabel_=yLabel; update();
}
void NativeCurvePlot::paintEvent(QPaintEvent*)
{
    QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(),palette().base());
    p.setPen(palette().text().color());
    const QRectF box=QRectF(rect()).adjusted(68,20,-18,-42);
    if (box.width()<=0 || box.height()<=0) return;
    p.drawText(QRectF(0,0,width(),20),Qt::AlignCenter,yLabel_);
    p.drawText(QRectF(box.left(),box.bottom()+20,box.width(),20),Qt::AlignCenter,xLabel_);
    if (points_.isEmpty()) return;
    double xmin=0,xmax=0,ymin=0,ymax=0;
    bool havePoint=false;
    for (const auto& v:points_) {
        if (!std::isfinite(v.x()) || !std::isfinite(v.y())) continue;
        if (!havePoint) { xmin=xmax=v.x(); havePoint=true; }
        xmin=std::min(xmin,v.x()); xmax=std::max(xmax,v.x());
        ymin=std::min(ymin,v.y()); ymax=std::max(ymax,v.y());
    }
    if (!havePoint) return;
    if (!(xmax>xmin)) xmax=xmin+1.;
    if (!(ymax>ymin)) ymax=ymin+1.;
    p.drawRect(box);
    for (int k=0;k<=4;++k) {
        const double t=k/4.;
        const double x=box.left()+t*box.width(),y=box.bottom()-t*box.height();
        p.drawText(QRectF(x-38,box.bottom(),76,20),Qt::AlignCenter,QString::number(xmin+t*(xmax-xmin),'g',4));
        p.drawText(QRectF(0,y-9,box.left()-6,18),Qt::AlignRight|Qt::AlignVCenter,QString::number(ymin+t*(ymax-ymin),'g',4));
    }
    QPainterPath line; bool first=true;
    for (const auto& v:points_) {
        if (!std::isfinite(v.x()) || !std::isfinite(v.y())) { first=true; continue; }
        const QPointF point(box.left()+(v.x()-xmin)/(xmax-xmin)*box.width(),
            box.bottom()-(v.y()-ymin)/(ymax-ymin)*box.height());
        if (first) line.moveTo(point); else line.lineTo(point);
        first=false;
    }
    p.setClipRect(box); p.setPen(QPen(QColor("#2676b9"),2)); p.drawPath(line);
}
