#include "WorldDialogs.h"
#include <QByteArray>
#include <QDateTime>
#include <utility>
#include "ComponentDialog.h"
#include "CurvePlot.h"
#include "SurfaceSelector.h"
#include <QListWidget>
#include <QHBoxLayout>
#include <QMap>
#include "calculator/WorldMap.h"
#undef rad
#include "libraries/project/NativeProjectEditor.h"
#include <QDateTimeEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPainter>
#include <QTabWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>
#include <algorithm>

namespace {
// These plots consume the already-computed solar coordinates. They never
// recalculate ephemerides or feed a different position to the optical model.
class SolarCoordinatePlot final : public QWidget {
public:
    SolarCoordinatePlot(bool horizontal,QWidget* parent):QWidget(parent),horizontal_(horizontal) {}
    void setCoordinates(const cSunCoordinates& position,bool valid) { position_=position; valid_=valid; update(); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),palette().base());
        p.setPen(palette().text().color());
        if (!valid_) { p.drawText(rect(),Qt::AlignCenter,"No valid solar position"); return; }
        constexpr double pi=3.14159265358979323846;
        const QColor sun(230,155,20);
        if (horizontal_) {
            const QPointF center(width()/2.,height()/2.);
            const double radius=std::max(1.,std::min(width(),height())/2.-45.);
            for (int angle=30;angle<=90;angle+=30) {
                const double r=radius*angle/90.;
                p.drawEllipse(center,r,r);
                p.drawText(center+QPointF(5,-r+15),QString::number(90-angle)+"°");
            }
            p.drawLine(center+QPointF(-radius,0),center+QPointF(radius,0));
            p.drawLine(center+QPointF(0,-radius),center+QPointF(0,radius));
            p.drawText(QRectF(center.x()-20,center.y()-radius-28,40,25),Qt::AlignCenter,"N");
            p.drawText(QRectF(center.x()-20,center.y()+radius+3,40,25),Qt::AlignCenter,"S");
            p.drawText(QRectF(center.x()-radius-28,center.y()-12,25,24),Qt::AlignCenter,"W");
            p.drawText(QRectF(center.x()+radius+3,center.y()-12,25,24),Qt::AlignCenter,"E");
            if (position_.dZenithAngle<=90. && position_.dZenithAngle>=0.) {
                const double a=position_.dAzimuth*pi/180.,r=radius*position_.dZenithAngle/90.;
                p.setBrush(sun); p.setPen(Qt::NoPen);
                p.drawEllipse(center+QPointF(r*std::sin(a),-r*std::cos(a)),6.,6.);
            } else {
                p.drawText(QRectF(0,height()-25,width(),25),Qt::AlignCenter,"Sun below horizon");
            }
        } else {
            const QRectF plot(55,20,std::max(1,width()-80),std::max(1,height()-75));
            p.drawRect(plot);
            for (int h=0;h<=24;h+=6) {
                const double x=plot.left()+plot.width()*h/24.;
                p.drawLine(QPointF(x,plot.top()),QPointF(x,plot.bottom()));
                p.drawText(QRectF(x-20,plot.bottom()+5,40,20),Qt::AlignCenter,QString::number(h)+"h");
            }
            for (int d=-90;d<=90;d+=30) {
                const double y=plot.top()+plot.height()*(90-d)/180.;
                p.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
                p.drawText(QRectF(0,y-10,50,20),Qt::AlignRight|Qt::AlignVCenter,QString::number(d)+"°");
            }
            p.drawText(QRectF(plot.left(),plot.bottom()+26,plot.width(),26),Qt::AlignCenter,"Right ascension");
            p.setBrush(sun); p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(plot.left()+plot.width()*position_.dRightAscension/(2*pi),
                plot.top()+plot.height()*(.5-position_.dDeclination/pi)),6.,6.);
        }
    }
private:
    bool horizontal_,valid_=false;
    cSunCoordinates position_{};
};
class SolarCalculator final : public QDialog {
public:
    SolarCalculator(QWidget* parent,double latitude,double longitude):QDialog(parent) {
        setWindowTitle("Solar Position Calculator"); resize(700,600);
        auto* layout=new QVBoxLayout(this);
        auto* form=new QFormLayout;
        latitude_=new QDoubleSpinBox(this); latitude_->setRange(-90,90); latitude_->setDecimals(8); latitude_->setValue(latitude);
        longitude_=new QDoubleSpinBox(this); longitude_->setRange(-180,180); longitude_->setDecimals(8); longitude_->setValue(longitude);
        auto now=QDateTime::currentDateTimeUtc();
        date_=new QDateEdit(now.date(),this); date_->setCalendarPopup(true); date_->setDisplayFormat("yyyy-MM-dd");
        time_=new QTimeEdit(now.time(),this); time_->setDisplayFormat("HH:mm:ss");
        offset_=new QDoubleSpinBox(this); offset_->setRange(-14,14); offset_->setDecimals(2); offset_->setSingleStep(.25);
        form->addRow("Latitude (° north)",latitude_); form->addRow("Longitude (° east)",longitude_);
        form->addRow("Date",date_); form->addRow("Time",time_); form->addRow("UTC offset (hours)",offset_);
        layout->addLayout(form);
        auto* tabs=new QTabWidget(this);
        map_=new WorldMap(tabs); map_->setMinimumHeight(260); tabs->addTab(map_,"World Map");
        horizontal_=new SolarCoordinatePlot(true,tabs); tabs->addTab(horizontal_,"Horizontal");
        celestial_=new SolarCoordinatePlot(false,tabs); tabs->addTab(celestial_,"Equatorial");
        layout->addWidget(tabs,1);
        summary_=new QLabel(this); summary_->setWordWrap(true); layout->addWidget(summary_);
        buttons_=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this); layout->addWidget(buttons_);
        connect(latitude_,&QDoubleSpinBox::valueChanged,this,&SolarCalculator::calculate);
        connect(longitude_,&QDoubleSpinBox::valueChanged,this,&SolarCalculator::calculate);
        connect(offset_,&QDoubleSpinBox::valueChanged,this,&SolarCalculator::calculate);
        connect(date_,&QDateEdit::dateChanged,this,&SolarCalculator::calculate);
        connect(time_,&QTimeEdit::timeChanged,this,&SolarCalculator::calculate);
        connect(buttons_,&QDialogButtonBox::accepted,this,&QDialog::accept);
        connect(buttons_,&QDialogButtonBox::rejected,this,&QDialog::reject);
        calculate();
    }
    cSunCoordinates result() const { return result_; }
private:
    void calculate() {
        const auto utc=QDateTime(date_->date(),time_->time(),Qt::UTC).addSecs(-qRound64(offset_->value()*3600.));
        const auto d=utc.date(); const auto t=utc.time();
        cTime time{d.year(),d.month(),d.day(),double(t.hour()),double(t.minute()),double(t.second())};
        cLocation location{longitude_->value(),latitude_->value()};
        sunpos(time,location,&result_);
        bool valid=utc.isValid() && std::isfinite(result_.dAzimuth) && std::isfinite(result_.dZenithAngle) &&
            std::isfinite(result_.dRightAscension) && std::isfinite(result_.dDeclination) && std::isfinite(result_.dHourAngle);
        buttons_->button(QDialogButtonBox::Ok)->setEnabled(valid);
        horizontal_->setCoordinates(result_,valid); celestial_->setCoordinates(result_,valid);
        if (!valid) { summary_->setText("Invalid solar position."); return; }
        map_->LatitudeChanged(location.dLatitude); map_->LongitudeChanged(location.dLongitude); map_->SunChanged(result_);
        summary_->setText(QString("UTC: %1\nAzimuth: %2° | Elevation: %3° | Zenith: %4°")
            .arg(utc.toString("yyyy-MM-dd HH:mm:ss")).arg(result_.dAzimuth,0,'f',6)
            .arg(90.-result_.dZenithAngle,0,'f',6).arg(result_.dZenithAngle,0,'f',6));
    }
    QDoubleSpinBox *latitude_=nullptr,*longitude_=nullptr,*offset_=nullptr;
    QDateEdit* date_=nullptr;
    QTimeEdit* time_=nullptr;
    WorldMap* map_=nullptr;
    SolarCoordinatePlot *horizontal_=nullptr,*celestial_=nullptr;
    QLabel* summary_=nullptr;
    QDialogButtonBox* buttons_=nullptr;
    cSunCoordinates result_{};
};

class WorldModelDialog final : public QDialog {
public:
    WorldModelDialog(QWidget* parent,const NativeProjectEditor& editor,const QByteArray& part,const QByteArray& component)
        :QDialog(parent),candidate_(editor.clone()),part_(part),component_(component) {
        setWindowTitle(part_=="sun"?"Sun and Sunshape":"Atmospheric Transmission"); resize(620,430);
        auto* layout=new QVBoxLayout(this);
        auto* edit=new QPushButton("Edit model parameters...",this);
        layout->addWidget(edit);
        plot_=new NativeCurvePlot(this); layout->addWidget(plot_,1);
        distance_=new QDoubleSpinBox(this); distance_->setRange(1,10000000); distance_->setValue(10000); distance_->setSuffix(" m");
        if (part_=="air") {
            auto* form=new QFormLayout; form->addRow("Maximum distance",distance_); layout->addLayout(form);
        } else {
            distance_->hide();
            layout->addWidget(new QLabel("Exclude objects from the solar aperture",this));
            exclusions_=new QListWidget(this); exclusions_->setSelectionMode(QAbstractItemView::ExtendedSelection);
            layout->addWidget(exclusions_);
            auto* actions=new QHBoxLayout;
            auto* add=new QPushButton("Add...",this); auto* remove=new QPushButton("Remove",this);
            actions->addWidget(add); actions->addWidget(remove); actions->addStretch(); layout->addLayout(actions);
            connect(add,&QPushButton::clicked,this,&WorldModelDialog::addExclusion);
            connect(remove,&QPushButton::clicked,this,&WorldModelDialog::removeExclusions);
        }
        status_=new QLabel(this); status_->setWordWrap(true); status_->setTextFormat(Qt::PlainText); layout->addWidget(status_);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this); layout->addWidget(buttons);
        connect(edit,&QPushButton::clicked,this,&WorldModelDialog::edit);
        connect(distance_,&QDoubleSpinBox::valueChanged,this,&WorldModelDialog::refresh);
        connect(buttons,&QDialogButtonBox::accepted,this,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        refresh();
    }
    std::unique_ptr<NativeProjectEditor> take() { return changed_?std::move(candidate_):nullptr; }
private:
    void edit() {
        auto updated=component_;
        if (!editNativeComponent(this,windowTitle(),updated,nativeComponentTypes(part_)) || updated==component_) return;
        auto next=candidate_->clone();
        QString error;
        if (!next->replaceComponent({},part_,updated,&error)) { status_->setText(error); return; }
        candidate_=std::move(next); component_=updated; changed_=true; refresh();
    }
    void setExclusions(const QStringList& paths) {
        auto updated=component_;
        QMap<QByteArray,QByteArray> parts;
        const QMap<QByteArray,int> schema{{"position",-1},{"shape",-1},{"aperture",-1}};
        QString error;
        if (!ScientificProjectReader::componentFields(updated,schema,parts,&error)) { status_->setText(error); return; }
        auto aperture=parts.value("aperture","SunAperture {}");
        auto encoded=paths.join(';').toUtf8();
        encoded.replace("\\","\\\\"); encoded.replace("\"","\\\"");
        if (!ScientificProjectReader::changeComponentFields(aperture,{{"disabledNodes",1}},{{"disabledNodes","\""+encoded+"\""}},&error) ||
            !ScientificProjectReader::changeComponentFields(updated,schema,{{"aperture",aperture}},&error)) {
            status_->setText(error); return;
        }
        auto next=candidate_->clone();
        if (!next->replaceComponent({},part_,updated,&error)) { status_->setText(error); return; }
        candidate_=std::move(next); component_=updated; changed_=true; refresh();
    }
    void addExclusion() {
        QStringList paths;
        const auto& layout=candidate_->scientific()->layout();
        QMap<QString,int> counts;
        for (std::size_t k=0;k<layout.size();++k) ++counts[layout.node(k).path];
        for (std::size_t k=1;k<layout.size();++k) {
            const auto& node=layout.node(k);
            if ((node.kind==ScientificLayout::Kind::Group || node.kind==ScientificLayout::Kind::Surface) &&
                counts.value(node.path)==1 && !node.path.contains(';')) paths.append(node.path);
        }
        const auto path=selectNativeSurface(this,paths,{},"Select aperture exclusion",true);
        if (path.isEmpty()) return;
        auto next=candidate_->scientific()->world().disabledPaths;
        if (!next.contains(path)) { next.append(path); setExclusions(next); }
    }
    void removeExclusions() {
        auto next=candidate_->scientific()->world().disabledPaths;
        for (auto* item:exclusions_->selectedItems()) next.removeAll(item->text());
        if (next!=candidate_->scientific()->world().disabledPaths) setExclusions(next);
    }
    void refresh() {
        const auto& world=candidate_->scientific()->world();
        QVector<QPointF> points;
        if (part_=="sun") {
            exclusions_->clear(); exclusions_->addItems(world.disabledPaths);
            if (!world.solar) { status_->setText("No valid sunshape."); return; }
            const double extent=world.solar->getThetaMax();
            for (int i=0;i<=300;++i) {
                const double theta=extent*i/300.;
                points.append(QPointF(theta*1000.,world.solar->shape(theta)));
            }
            plot_->setCurve(std::move(points),"Angle (mrad)","Relative sunshape");
        } else {
            for (int i=0;i<=300;++i) {
                const double d=distance_->value()*i/300.;
                points.append(QPointF(d,100.*(world.air?world.air->transmission(d):1.)));
            }
            plot_->setCurve(std::move(points),"Distance (m)","Transmission (%)");
        }
        status_->setText(changed_?"Preview of proposed model. Apply with OK.":"Current scientific model.");
    }
    std::unique_ptr<NativeProjectEditor> candidate_;
    QByteArray part_,component_;
    bool changed_=false;
    NativeCurvePlot* plot_=nullptr;
    QDoubleSpinBox* distance_=nullptr;
    QLabel* status_=nullptr;
    QListWidget* exclusions_=nullptr;
};
}

bool calculateNativeSun(QWidget* parent,double latitude,double longitude,cSunCoordinates* result)
{
    SolarCalculator dialog(parent,latitude,longitude);
    if (dialog.exec()!=QDialog::Accepted) return false;
    *result=dialog.result(); return true;
}
std::unique_ptr<NativeProjectEditor> editNativeWorldModel(QWidget* parent,const NativeProjectEditor& editor,
    const QByteArray& part,QString* error)
{
    error->clear();
    QByteArray text;
    if (!editor.componentText({},part,text,error)) return {};
    if (text.isEmpty()) text=part=="sun"?"SunKit {}":"AirKit {}";
    WorldModelDialog dialog(parent,editor,part,text);
    if (dialog.exec()!=QDialog::Accepted) return {};
    return dialog.take();
}
