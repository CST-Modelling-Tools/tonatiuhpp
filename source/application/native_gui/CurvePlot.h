#pragma once
#include <QWidget>
#include <QVector>
#include <QPointF>

// Presentation of sampled numerical values only. Sample creation remains
// in the caller, which owns the physical model or completed grid.
class NativeCurvePlot final : public QWidget {
public:
    explicit NativeCurvePlot(QWidget* parent=nullptr);
    void setCurve(QVector<QPointF> points,const QString& xLabel,const QString& yLabel);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QVector<QPointF> points_;
    QString xLabel_,yLabel_;
};
