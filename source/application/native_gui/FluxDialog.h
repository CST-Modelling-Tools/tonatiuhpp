#pragma once
#include <QDialog>
#include <QStringList>
#include "core/NativeFluxCapture.h"
#include "core/SimulationConfig.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QGraphicsView;
class QGraphicsScene;
class QGraphicsLineItem;
class NativeCurvePlot;

// The selection, run and results stay in the same window, allowing the
// user to adjust analysis parameters without reopening a series of prompts.
class NativeFluxDialog final : public QDialog {
    Q_OBJECT
public:
    explicit NativeFluxDialog(QWidget* parent);
    void setContext(const QStringList& paths,const QString& selected,bool reset);
    void setBusy(bool busy);
    void invalidateAppend();
    void completed(FluxGridComputationResult grid,const QString& path,bool front,qulonglong rays,qulonglong usedSeed,const QString& uUnit,const QString& vUnit);
    void failed(const QString& error);
signals:
    void runRequested(const SimulationConfig& configuration,const QString& path,bool front,int nu,int nv,bool append);
private:
    void selectSurface();
    void updateAppendAvailability();
    void run();
    void exportGrid();
    void updateSlices();
    void fitMap();
    QStringList paths_;
    QString path_,resultPath_;
    bool busy_=false,resultFront_=true,hasResult_=false,appendValid_=false;
    FluxGridComputationResult result_;
    QWidget* controls_=nullptr;
    QLineEdit *target_=nullptr,*rays_=nullptr,*seed_=nullptr;
    QComboBox* side_=nullptr;
    QSpinBox *nu_=nullptr,*nv_=nullptr,*sliceU_=nullptr,*sliceV_=nullptr;
    QLabel *summary_=nullptr,*status_=nullptr;
    QPushButton* export_=nullptr;
    QCheckBox *coordinates_=nullptr,*append_=nullptr;
    QString uUnit_="m",vUnit_="m";
    QGraphicsView* map_=nullptr;
    QGraphicsScene* scene_=nullptr;
    QGraphicsLineItem *uLine_=nullptr,*vLine_=nullptr;
    NativeCurvePlot *uPlot_=nullptr,*vPlot_=nullptr;
};
