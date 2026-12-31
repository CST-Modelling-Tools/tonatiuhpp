#include "FluxDialog.h"
#include "run/FluxAnalysisTsvWriter.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QLabel>
#include <QImage>
#include <QPixmap>
#include <QColor>
#include <QPushButton>
#include <QFileDialog>
#include <QMessageBox>
#include <algorithm>

namespace {
class FluxDialog final: public QDialog {
public:
    FluxDialog(QWidget* parent,const FluxGridComputationResult& result,const QString& path,bool front):
        QDialog(parent),result_(result) {
        setWindowTitle("Incident solar flux");
        auto* layout=new QVBoxLayout(this);
        auto* summary=new QLabel(QString("%1 (%2 side)\nIncident power: %3 W | Average: %4 W/m² | Maximum: %5 W/m²\nGrid area: %6 m² | Minimum: %7 W/m²")
            .arg(path,front?"front":"back").arg(result.powerTotal,0,'g',12).arg(result.averageFlux,0,'g',10)
            .arg(result.maximumFlux,0,'g',10).arg(result.gridArea,0,'g',10).arg(result.minimumFlux,0,'g',10),this);
        summary->setWordWrap(true); summary->setTextFormat(Qt::PlainText); layout->addWidget(summary);
        // U increases to the right, V increases upward. Color is linear in
        // the computed incident flux; no smoothing or altered cell values.
        const int nu=result.binsFlux.rows(),nv=result.binsFlux.cols();
        QImage cells(nu,nv,QImage::Format_RGB32);
        for (int u=0;u<nu;++u) for (int v=0;v<nv;++v) {
            const double t=result.maximumFlux>0?result.binsFlux(u,v)/result.maximumFlux:0.;
            cells.setPixelColor(u,nv-v-1,color(t));
        }
        auto* graph=new QLabel(this); graph->setAlignment(Qt::AlignCenter);
        graph->setPixmap(QPixmap::fromImage(cells).scaled(520,440,Qt::KeepAspectRatio,Qt::FastTransformation));
        layout->addWidget(graph);
        auto* coordinates=new QLabel(QString("U: %1 to %2  |  V: %3 to %4   (%5 × %6 cells)")
            .arg(result.box.min().x,0,'g',8).arg(result.box.max().x,0,'g',8)
            .arg(result.box.min().y,0,'g',8).arg(result.box.max().y,0,'g',8).arg(nu).arg(nv),this);
        layout->addWidget(coordinates);
        QImage legend(256,14,QImage::Format_RGB32);
        for (int x=0;x<legend.width();++x) for (int y=0;y<legend.height();++y)
            legend.setPixelColor(x,y,color(double(x)/(legend.width()-1)));
        auto* scale=new QLabel(this); scale->setPixmap(QPixmap::fromImage(legend).scaled(440,14)); layout->addWidget(scale,0,Qt::AlignHCenter);
        auto* label=new QLabel(QString("0 — %1 W/m² (linear scale)").arg(result.maximumFlux,0,'g',10),this);
        label->setAlignment(Qt::AlignCenter); layout->addWidget(label);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Close,this);
        auto* save=buttons->addButton("Export TSV...",QDialogButtonBox::ActionRole);
        connect(save,&QPushButton::clicked,this,&FluxDialog::save);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        layout->addWidget(buttons);
    }
private:
    static QColor color(double t) {
        if (t<=0.) return QColor(12,21,39);
        return QColor::fromHsvF((1.-std::clamp(t,0.,1.))*0.66,0.87,0.95);
    }
    void save() {
        const auto path=QFileDialog::getSaveFileName(this,"Export flux grid",{},"Tab-separated values (*.tsv)");
        if (path.isEmpty()) return;
        // The matrix export is valid for arbitrary supported UV units; the
        // historical coordinate header labels all coordinates as metres.
        QString error;
        if (!FluxAnalysisTsvWriter::write(path,result_.binsFlux,result_.box,false,&error))
            QMessageBox::warning(this,"Flux export",error);
    }
    const FluxGridComputationResult& result_;
};
}
void showNativeFlux(QWidget* parent,const FluxGridComputationResult& result,const QString& path,bool front)
{
    FluxDialog dialog(parent,result,path,front);
    dialog.exec();
}
