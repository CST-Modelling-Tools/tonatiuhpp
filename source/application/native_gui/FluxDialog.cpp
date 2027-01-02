#include "FluxDialog.h"
#include <QPen>
#include <QPixmap>
#include <utility>
#include "CurvePlot.h"
#include "SurfaceSelector.h"
#include "run/FluxAnalysisTsvWriter.h"
#include "run/GuiTraceSeed.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGraphicsLineItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSettings>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <limits>

namespace {
class FluxMapView final : public QGraphicsView {
public:
    using QGraphicsView::QGraphicsView;
protected:
    void wheelEvent(QWheelEvent* event) override {
        const auto factor=event->angleDelta().y()>0?1.15:1./1.15;
        const double next=transform().m11()*factor;
        if (next>.05 && next<100.) scale(factor,factor);
        event->accept();
    }
};
QColor color(double t) {
    if (t<=0.) return QColor(12,21,39);
    return QColor::fromHsvF((1.-std::clamp(t,0.,1.))*0.66,0.87,0.95);
}
}
NativeFluxDialog::NativeFluxDialog(QWidget* parent):QDialog(parent)
{
    setWindowTitle("Flux Analysis"); setWindowModality(Qt::NonModal); resize(1000,800);
    auto* layout=new QVBoxLayout(this);
    controls_=new QWidget(this); auto* form=new QFormLayout(controls_);
    auto* row=new QWidget(controls_); auto* rowLayout=new QHBoxLayout(row); rowLayout->setContentsMargins(0,0,0,0);
    target_=new QLineEdit(row); target_->setReadOnly(true);
    auto* select=new QPushButton("Select...",row); rowLayout->addWidget(target_,1); rowLayout->addWidget(select);
    form->addRow("Surface",row);
    side_=new QComboBox(controls_); side_->addItems({"Front","Back"}); form->addRow("Incident side",side_);
    rays_=new QLineEdit("100000",controls_); seed_=new QLineEdit("123456789",controls_);
    form->addRow("Rays per run",rays_); form->addRow("Next seed",seed_);
    seed_->setToolTip("The first run uses this seed. Append advances past any seeds already used in this analysis.");
    nu_=new QSpinBox(controls_); nv_=new QSpinBox(controls_);
    for (auto* bin:{nu_,nv_}) { bin->setRange(2,1000); bin->setValue(100); }
    form->addRow("U divisions",nu_); form->addRow("V divisions",nv_);
    append_=new QCheckBox("Append independent rays to previous analysis",controls_);
    append_->setEnabled(false);
    append_->setToolTip("Checked by default after a successful run. Uncheck to replace the previous analysis.");
    form->addRow(append_);
    auto* runButton=new QPushButton("Run",controls_); form->addRow(runButton);
    layout->addWidget(controls_);
    summary_=new QLabel("No completed analysis.",this); summary_->setWordWrap(true); summary_->setTextFormat(Qt::PlainText);
    layout->addWidget(summary_);
    scene_=new QGraphicsScene(this);
    map_=new FluxMapView(scene_,this); map_->setDragMode(QGraphicsView::ScrollHandDrag);
    map_->setTransformationAnchor(QGraphicsView::AnchorUnderMouse); map_->setMinimumHeight(190);
    layout->addWidget(map_,2);
    auto* slices=new QHBoxLayout;
    sliceU_=new QSpinBox(this); sliceV_=new QSpinBox(this);
    sliceU_->setRange(0,0); sliceV_->setRange(0,0);
    slices->addWidget(new QLabel("U column",this)); slices->addWidget(sliceU_);
    slices->addWidget(new QLabel("V row",this)); slices->addWidget(sliceV_);
    auto* fit=new QPushButton("Fit map",this); slices->addWidget(fit); slices->addStretch();
    layout->addLayout(slices);
    auto* plots=new QHBoxLayout; uPlot_=new NativeCurvePlot(this); vPlot_=new NativeCurvePlot(this);
    plots->addWidget(uPlot_); plots->addWidget(vPlot_); layout->addLayout(plots,1);
    auto* actions=new QHBoxLayout;
    export_=new QPushButton("Export TSV...",this); export_->setEnabled(false);
    coordinates_=new QCheckBox("Include cell coordinates (m)",this);
    auto* closeButton=new QPushButton("Close",this);
    actions->addWidget(export_); actions->addWidget(coordinates_); actions->addStretch(); actions->addWidget(closeButton);
    layout->addLayout(actions);
    status_=new QLabel(this); status_->setWordWrap(true); status_->setTextFormat(Qt::PlainText); layout->addWidget(status_);
    connect(select,&QPushButton::clicked,this,&NativeFluxDialog::selectSurface);
    connect(runButton,&QPushButton::clicked,this,&NativeFluxDialog::run);
    connect(side_,&QComboBox::currentIndexChanged,this,&NativeFluxDialog::updateAppendAvailability);
    connect(nu_,&QSpinBox::valueChanged,this,&NativeFluxDialog::updateAppendAvailability);
    connect(nv_,&QSpinBox::valueChanged,this,&NativeFluxDialog::updateAppendAvailability);
    connect(fit,&QPushButton::clicked,this,&NativeFluxDialog::fitMap);
    connect(sliceU_,&QSpinBox::valueChanged,this,&NativeFluxDialog::updateSlices);
    connect(sliceV_,&QSpinBox::valueChanged,this,&NativeFluxDialog::updateSlices);
    connect(export_,&QPushButton::clicked,this,&NativeFluxDialog::exportGrid);
    connect(closeButton,&QPushButton::clicked,this,&QDialog::close);
}
void NativeFluxDialog::setContext(const QStringList& paths,const QString& selected,bool reset)
{
    paths_=paths;
    if (reset) {
        append_->setChecked(false); append_->setEnabled(false); hasResult_=false; appendValid_=false; result_={}; resultPath_.clear();
        scene_->clear(); uLine_=nullptr; vLine_=nullptr;
        summary_->setText("No completed analysis for this project."); status_->clear();
        export_->setEnabled(false);
        uPlot_->setCurve({},"U (m)","Flux (W/m²)"); vPlot_->setCurve({},"V (m)","Flux (W/m²)");
        sliceU_->setRange(0,0); sliceV_->setRange(0,0);
    }
    if (reset || !paths_.contains(path_)) path_.clear();
    if (paths_.contains(selected)) path_=selected;
    target_->setText(path_);
    updateAppendAvailability();
}
void NativeFluxDialog::selectSurface()
{
    const auto selected=selectNativeSurface(this,paths_,path_);
    if (!selected.isEmpty()) { path_=selected; target_->setText(path_); updateAppendAvailability(); }
}
void NativeFluxDialog::updateAppendAvailability()
{
    const bool compatible=appendValid_ && path_==resultPath_ && (side_->currentIndex()==0)==resultFront_ &&
        nu_->value()==result_.binsPhotons.rows() && nv_->value()==result_.binsPhotons.cols();
    if (!compatible) {
        if (append_->isChecked()) status_->setText("Target, side or grid changed. The next run will start a new analysis.");
        append_->setChecked(false);
    }
    append_->setEnabled(compatible);
}
void NativeFluxDialog::run()
{
    if (busy_) return;
    if (!paths_.contains(path_)) { failed("Select an eligible optical surface."); return; }
    SimulationConfig config; bool ok=false;
    const auto rays=rays_->text().trimmed().toULongLong(&ok);
    if (!ok || !rays || rays>std::numeric_limits<ulong>::max() || !GuiTraceSeed::parseFixedSeed(seed_->text(),&config.masterSeed)) {
        failed("Enter a positive ray count and a valid unsigned 32-bit seed."); return;
    }
    config.rays=static_cast<ulong>(rays);
    QSettings settings("Tonatiuh++","NativeGUI");
    config.sunWidthDivisions=std::clamp(settings.value("rayTracing/gridWidth",200).toInt(),1,4096);
    config.sunHeightDivisions=std::clamp(settings.value("rayTracing/gridHeight",200).toInt(),1,4096);
    config.surfacePowerTargets.emplace_back(path_,side_->currentIndex()==0);
    emit runRequested(config,path_,side_->currentIndex()==0,nu_->value(),nv_->value(),append_->isChecked());
}
void NativeFluxDialog::setBusy(bool busy)
{
    busy_=busy; controls_->setEnabled(!busy);
    if (busy) status_->setText("Tracing current scene...");
}
void NativeFluxDialog::failed(const QString& error) { setBusy(false); status_->setText(error); }
void NativeFluxDialog::invalidateAppend()
{
    appendValid_=false;
    append_->setChecked(false); append_->setEnabled(false);
    if (hasResult_) status_->setText("Previous revision result; start a new analysis to append.");
}
void NativeFluxDialog::completed(FluxGridComputationResult grid,const QString& path,bool front,qulonglong rays,qulonglong usedSeed,const QString& uUnit,const QString& vUnit)
{
    setBusy(false);
    uUnit_=uUnit; vUnit_=vUnit;
    coordinates_->setText(QString("Include cell coordinates (U: %1, V: %2)").arg(uUnit_,vUnit_));
    result_=std::move(grid); resultPath_=path; resultFront_=front; hasResult_=true; appendValid_=true;
    updateAppendAvailability();
    append_->setChecked(append_->isEnabled());
    seed_->setText(QString::number(qulonglong(static_cast<std::uint32_t>(usedSeed+1))));
    const int nu=result_.binsFlux.rows(),nv=result_.binsFlux.cols();
    const double u=result_.box.min().x+result_.box.size().x/nu*(result_.maximumFluxPos.x+.5);
    const double v=result_.box.min().y+result_.box.size().y/nv*(result_.maximumFluxPos.y+.5);
    summary_->setText(QString("%1 (%2 side) | Incident power: %3 W | Grid area: %4 m²\n"
        "Minimum: %5 | Average: %6 | Maximum: %7 W/m² | Maximum cell center: (%8, %9) | %10 primary rays; U %11, V %12")
        .arg(resultPath_,resultFront_?"front":"back").arg(result_.powerTotal,0,'g',12).arg(result_.gridArea,0,'g',10)
        .arg(result_.minimumFlux,0,'g',10).arg(result_.averageFlux,0,'g',10).arg(result_.maximumFlux,0,'g',10)
        .arg(u,0,'g',8).arg(v,0,'g',8).arg(rays).arg(uUnit_,vUnit_));
    QImage cells(nu,nv,QImage::Format_RGB32);
    for (int i=0;i<nu;++i) for (int j=0;j<nv;++j)
        cells.setPixelColor(i,nv-j-1,color(result_.maximumFlux>0?result_.binsFlux(i,j)/result_.maximumFlux:0.));
    scene_->clear(); scene_->addPixmap(QPixmap::fromImage(cells));
    uLine_=scene_->addLine(0,0,0,nv,QPen(Qt::white,0));
    vLine_=scene_->addLine(0,0,nu,0,QPen(Qt::white,0));
    scene_->setSceneRect(0,0,nu,nv); fitMap();
    sliceU_->blockSignals(true); sliceV_->blockSignals(true);
    sliceU_->setRange(0,nu-1); sliceV_->setRange(0,nv-1);
    sliceU_->setValue(result_.maximumFluxPos.x); sliceV_->setValue(result_.maximumFluxPos.y);
    sliceU_->blockSignals(false); sliceV_->blockSignals(false);
    updateSlices();
    qulonglong incident=0;
    for (const int count:result_.binsPhotons.data()) incident+=qulonglong(count);
    export_->setEnabled(true); status_->setText(QString("Analysis complete | %1 total primary rays | %2 incident hits | Last seed: %3 | Heatmap: 0 to %4 W/m².")
        .arg(rays).arg(incident).arg(usedSeed).arg(result_.maximumFlux,0,'g',10));
}
void NativeFluxDialog::fitMap() { if (hasResult_) map_->fitInView(scene_->sceneRect(),Qt::KeepAspectRatio); }
void NativeFluxDialog::updateSlices()
{
    if (!hasResult_) return;
    const int nu=result_.binsFlux.rows(),nv=result_.binsFlux.cols();
    const int u=sliceU_->value(),v=sliceV_->value();
    uLine_->setLine(u+.5,0,u+.5,nv); vLine_->setLine(0,nv-v-.5,nu,nv-v-.5);
    QVector<QPointF> x,y; x.reserve(nu); y.reserve(nv);
    for (int i=0;i<nu;++i) x.append(QPointF(result_.box.min().x+result_.box.size().x/nu*(i+.5),result_.binsFlux(i,v)));
    for (int j=0;j<nv;++j) y.append(QPointF(result_.box.min().y+result_.box.size().y/nv*(j+.5),result_.binsFlux(u,j)));
    uPlot_->setCurve(std::move(x),QString("U (%1)").arg(uUnit_),"Flux (W/m²)");
    vPlot_->setCurve(std::move(y),QString("V (%1)").arg(vUnit_),"Flux (W/m²)");
}
void NativeFluxDialog::exportGrid()
{
    if (!hasResult_) return;
    const auto path=QFileDialog::getSaveFileName(this,"Export flux grid",{},"Tab-separated values (*.tsv)");
    if (path.isEmpty()) return;
    QString error;
    if (!FluxAnalysisTsvWriter::write(path,result_.binsFlux,result_.box,coordinates_->isChecked(),&error,uUnit_,vUnit_)) status_->setText(error);
}
