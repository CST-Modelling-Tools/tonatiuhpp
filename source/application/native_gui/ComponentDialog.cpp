#include "ComponentDialog.h"
#include "libraries/project/ScientificProjectReader.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QTextDocument>
#include <QTreeWidgetItem>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QInputDialog>
#include <algorithm>
#include <vector>

namespace {
struct Field {
    QByteArray key;
    int arity;
    QString label;
    QStringList choices={};
};
using Form=std::vector<Field>;
QStringList shapeTypes() { return {"ShapePlanar","ShapeParabolic","ShapeSphere","ShapeCylinder","ShapeCone","ShapeCube","ShapeElliptic","ShapeHyperbolic","ShapeMesh","ShapeFunctionXYZ","ShapeFunctionZ","ShapeMapN"}; }
QStringList profileTypes() { return {"ProfileBox","ProfileRectangular","ProfileCircular","ProfileRegular","ProfileTriangle","ProfilePolygon"}; }
QStringList materialTypes() { return {"MaterialAbsorber","MaterialSpecular","MaterialFresnelUnpolarized","MaterialRough","MaterialVirtual","MaterialTransparent"}; }
QStringList armatureTypes() { return {"TrackerArmature1A","TrackerArmature2A","TrackerArmature2AwD"}; }
QStringList sunTypes() { return {"SunShapePillbox","SunGaussian","SunBuie"}; }
QStringList airTypes() { return {"AirVacuum","AirExponential","AirMirval","AirPolynomial"}; }
QStringList boolean() { return {"TRUE","FALSE"}; }

Form fields(const QByteArray& type) {
    if (type=="TTransform") return {{"translation",3,"Translation X Y Z (m)"},{"rotation",4,"Rotation axis X Y Z and angle (deg)"},{"scale",3,"Scale X Y Z"}};
    if (type=="ShapeCylinder") return {{"caps",1,"Caps",{"none","bottom","top","both"}}};
    if (type=="ShapeCone") return {{"dr",1,"Radius variation (dr)"}};
    if (type=="ShapeParabolic") return {{"fX",1,"Focal length X (m)"},{"fY",1,"Focal length Y (m)"}};
    if (type=="ShapeElliptic" || type=="ShapeHyperbolic") return {{"aX",1,"Semi-axis X (m)"},{"aY",1,"Semi-axis Y (m)"},{"aZ",1,"Semi-axis Z (m)"}};
    if (type=="ShapeMesh") return {{"file",1,"OBJ file (quoted path)"},{"group",1,"OBJ group (quoted)"}};
    if (type=="ShapeFunctionXYZ") return {{"functionX",1,"X(u,v) (quoted expression)"},{"functionY",1,"Y(u,v) (quoted expression)"},{"functionZ",1,"Z(u,v) (quoted expression)"},{"dims",2,"Sampling dimensions"}};
    if (type=="ShapeFunctionZ") return {{"functionZ",1,"Z(x,y) (quoted expression)"},{"dims",2,"Sampling dimensions"}};
    if (type=="ShapeMapN") return {{"dims",2,"Normal grid dimensions"},{"xLimits",2,"X limits"},{"yLimits",2,"Y limits"},{"normals",-2,"Normal vectors (bracketed list)"}};
    if (type=="ProfileBox") return {{"uSize",1,"U size"},{"vSize",1,"V size"}};
    if (type=="ProfileRectangular") return {{"uMin",1,"U minimum"},{"uMax",1,"U maximum"},{"vMin",1,"V minimum"},{"vMax",1,"V maximum"}};
    if (type=="ProfileCircular") return {{"rMin",1,"Inner radius (m)"},{"rMax",1,"Outer radius (m)"},{"phiMin",1,"Start angle (rad or d suffix)"},{"phiMax",1,"End angle (rad or d suffix)"}};
    if (type=="ProfileRegular") return {{"r",1,"Radius (m)"},{"n",1,"Number of sides"}};
    if (type=="ProfileTriangle") return {{"a",2,"Vertex A"},{"b",2,"Vertex B"},{"c",2,"Vertex C"}};
    if (type=="ProfilePolygon") return {{"points",-2,"Vertices (bracketed list)"}};
    if (type=="MaterialSpecular") return {{"reflectivity",1,"Reflectivity (0–1)"},{"distribution",1,"Slope distribution",{"Gaussian","pillbox"}},{"slope",1,"Slope error (rad)"}};
    if (type=="MaterialFresnelUnpolarized") return {{"nFront",1,"Front refractive index"},{"nBack",1,"Back refractive index"},{"distribution",1,"Slope distribution",{"Gaussian","pillbox"}},{"slope",1,"Slope error (rad)"}};
    if (type=="MaterialRough") return {{"specular",1,"Specular probability"},{"diffuse",1,"Diffuse probability"},{"distribution",1,"Distribution",{"Beckmann","Trowbridge"}},{"roughness",1,"Roughness"}};
    if (type=="MaterialGL") return {{"diffuseColor",3,"Diffuse RGB (0–1)"},{"ambientColor",3,"Ambient RGB (0–1)"},{"specularColor",3,"Specular RGB (0–1)"},{"emissiveColor",3,"Emissive RGB (0–1)"},{"shininess",1,"Shininess"},{"transparency",1,"Transparency (0–1)"},{"reverseNormals",1,"Reverse visual normals",boolean()}};
    if (type=="TrackerTarget") return {{"aimingType",1,"Aiming coordinates",{"global","local"}},{"aimingPoint",3,"Aim point X Y Z (m)"},{"angles",2,"Stored angles (deg)"}};
    if (armatureTypes().contains(QString::fromUtf8(type))) {
        Form f={{"primaryShift",3,"Primary joint position (m)"},{"primaryAxis",3,"Primary joint axis"},{"primaryAngles",2,"Primary limits (deg)"},{"facetShift",3,"Facet offset (m)"},{"facetNormal",3,"Facet normal"}};
        if (type=="TrackerArmature1A") f.push_back({"angleDefault",1,"Default angle (deg)"});
        else {
            f.push_back({"secondaryShift",3,"Secondary joint position (m)"});
            f.push_back({"secondaryAxis",3,"Secondary joint axis"});
            f.push_back({"secondaryAngles",2,"Secondary limits (deg)"});
            f.push_back({"anglesDefault",2,"Default angles (deg)"});
        }
        if (type=="TrackerArmature2AwD") {
            f.push_back({"drivePrimaryR",3,"Primary drive R (m)"});
            f.push_back({"drivePrimaryP",3,"Primary drive P (m)"});
            f.push_back({"driveSecondaryP",3,"Secondary drive P (m)"});
            f.push_back({"driveSecondaryS",3,"Secondary drive S (m)"});
        }
        return f;
    }
    if (type=="SunKit") return {{"position",-1,"Sun position",{"SunPosition"}},{"shape",-1,"Sunshape",sunTypes()},{"aperture",-1,"Aperture",{"SunAperture"}}};
    if (type=="SunPosition") return {{"azimuth",1,"Azimuth (deg)"},{"elevation",1,"Elevation (deg)"},{"irradiance",1,"Direct normal irradiance (W/m²)"},{"trackable",1,"Enable tracker aiming",boolean()}};
    if (type=="SunAperture") return {{"disabledNodes",1,"Excluded paths (quoted, separated by ;)"}};
    if (type=="SunShapePillbox") return {{"thetaMax",1,"Angular radius (rad)"}};
    if (type=="SunGaussian") return {{"sigma",1,"Angular sigma (rad)"}};
    if (type=="SunBuie") return {{"csr",1,"Circumsolar ratio"}};
    if (type=="AirKit") return {{"transmission",-1,"Transmission model",airTypes()}};
    if (type=="AirExponential") return {{"constant",1,"Extinction coefficient (1/m)"}};
    if (type=="AirPolynomial") return {{"coefficients",1,"Coefficients",{"Custom"}},{"a0",1,"a0"},{"a1",1,"a1"},{"a2",1,"a2"},{"a3",1,"a3"}};
    if (type=="LocationNode") return {{"name",1,"Location name (quoted)"},{"longitude",1,"Longitude (deg)"},{"latitude",1,"Latitude (deg)"}};
    if (type=="TerrainKit") return {{"grid",-1,"Terrain grid",{"GridNode"}}};
    if (type=="GridNode") return {{"min",3,"Minimum X Y Z (m)"},{"max",3,"Maximum X Y Z (m)"},{"steps",3,"Grid spacing (m)"},{"divisions",3,"Grid divisions"},{"file",1,"Terrain file (quoted)"},{"fill",1,"Show terrain",boolean()},{"grid",1,"Show grid",boolean()}};
    if (type=="TCameraKit") return {{"position",3,"Position X Y Z (m)"},{"rotation",2,"Azimuth and elevation (deg)"},{"perspective",1,"Perspective",boolean()},{"angle",1,"Field of view (deg)"},{"orthographicHeight",1,"Orthographic height (m)"}};
    return {};
}
QByteArray typeOf(const QByteArray& text) {
    const auto t=text.trimmed();
    qsizetype i=0;
    while (i<t.size() && t[i]!=' ' && t[i]!='\t' && t[i]!='\n' && t[i]!='\r' && t[i]!='{') ++i;
    return t.left(i);
}
class NestedButton final: public QPushButton {
public:
    NestedButton(QWidget* parent,const Field& field,const QByteArray& text):
        QPushButton(parent),field_(field),value_(text) {
        updateLabel();
        connect(this,&QPushButton::clicked,this,&NestedButton::edit);
    }
    const QByteArray& value() const { return value_; }
private:
    void edit() {
        auto next=value_;
        if (next.isEmpty()) next=field_.choices.first().toUtf8()+" {}";
        if (editNativeComponent(this,field_.label,next,field_.choices)) { value_=next; updateLabel(); }
    }
    void updateLabel() { setText((value_.isEmpty()?QStringLiteral("Default"):QString::fromUtf8(typeOf(value_)))+" — Edit..."); }
    Field field_;
    QByteArray value_;
};
class Dialog final: public QDialog {
public:
    Dialog(QWidget* parent,const QString& title,const QByteArray& original,const QStringList& types):
        QDialog(parent),original_(original),working_(original) {
        setWindowTitle(title); resize(570,450);
        auto* layout=new QVBoxLayout(this);
        type_=new QComboBox(this);
        type_->addItems(types);
        const auto current=QString::fromUtf8(typeOf(original));
        if (type_->findText(current)<0) type_->addItem(current);
        type_->setCurrentText(current);
        layout->addWidget(type_);
        auto* hint=new QLabel("Blank fields use the component's existing defaults. Change only the values you need; changing type replaces that component.",this);
        hint->setWordWrap(true); layout->addWidget(hint);
        auto* scroll=new QScrollArea(this); scroll->setWidgetResizable(true);
        auto* content=new QWidget(scroll); form_=new QFormLayout(content);
        scroll->setWidget(content); layout->addWidget(scroll);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this);
        layout->addWidget(buttons);
        auto* advanced=buttons->addButton("Advanced text...",QDialogButtonBox::ActionRole);
        connect(advanced,&QPushButton::clicked,this,&Dialog::advanced);
        connect(buttons,&QDialogButtonBox::accepted,this,&Dialog::apply);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        connect(type_,&QComboBox::currentTextChanged,this,&Dialog::changeType);
        populate();
    }
    QByteArray result() const { return working_; }
private:
    struct Row { Field field; QWidget* editor; QByteArray original; };
    void changeType(const QString& type) {
        working_=type.toUtf8()==typeOf(original_)?original_:type.toUtf8()+" {}";
        populate();
    }
    void populate() {
        rows_.clear(); schema_.clear();
        while (form_->rowCount()) form_->removeRow(0);
        const auto specifications=fields(typeOf(working_));
        for (const auto& f:specifications) schema_.insert(f.key,f.arity);
        QMap<QByteArray,QByteArray> values;
        valid_=ScientificProjectReader::componentFields(working_,schema_,values,&error_);
        if (!valid_) {
            auto* message=new QLabel(error_+" Use Advanced text to edit this component.",this);
            message->setWordWrap(true); form_->addRow(message); return;
        }
        if (specifications.empty()) form_->addRow(new QLabel("No parameters for this component.",this));
        for (const auto& f:specifications) {
            QWidget* widget=nullptr;
            const auto v=values.value(f.key);
            if (f.arity==-1) widget=new NestedButton(this,f,v);
            else if (f.arity==-2) {
                auto* edit=new QPlainTextEdit(QString::fromUtf8(v),this);
                edit->setMaximumHeight(110); edit->document()->setModified(false); widget=edit;
            } else if (!f.choices.empty()) {
                auto* combo=new QComboBox(this); combo->addItem("Default",QString()); combo->addItems(f.choices);
                if (!v.isEmpty() && combo->findText(QString::fromUtf8(v))<0) combo->addItem(QString::fromUtf8(v));
                if (!v.isEmpty()) combo->setCurrentText(QString::fromUtf8(v));
                widget=combo;
            } else {
                auto* line=new QLineEdit(QString::fromUtf8(v),this); line->setPlaceholderText("Default"); line->setModified(false);
                widget=line;
            }
            rows_.push_back({f,widget,v});
            form_->addRow(f.label,widget);
        }
    }
    bool collect(QByteArray& next) {
        if (!valid_) { QMessageBox::warning(this,"Component",error_); return false; }
        QMap<QByteArray,QByteArray> changes;
        for (const auto& row:rows_) {
            QByteArray value=row.original;
            if (row.field.arity==-1) value=static_cast<NestedButton*>(row.editor)->value();
            else if (row.field.arity==-2) {
                auto* edit=static_cast<QPlainTextEdit*>(row.editor);
                if (edit->document()->isModified()) value=edit->toPlainText().toUtf8();
            } else if (!row.field.choices.empty()) {
                auto* combo=static_cast<QComboBox*>(row.editor);
                value=combo->currentIndex()==0?QByteArray{}:combo->currentText().toUtf8();
            } else {
                auto* edit=static_cast<QLineEdit*>(row.editor);
                if (edit->isModified()) value=edit->text().toUtf8();
            }
            if (value==row.original) continue;
            if (value.trimmed().isEmpty()) {
                QMessageBox::warning(this,"Component","To remove an authored field and restore its default, use Advanced text."); return false;
            }
            changes.insert(row.field.key,value);
        }
        next=working_;
        QString error;
        if (!changes.isEmpty() && !ScientificProjectReader::changeComponentFields(next,schema_,changes,&error)) {
            QMessageBox::warning(this,"Component",error); return false;
        }
        return true;
    }
    void apply() {
        QByteArray next;
        if (collect(next)) { working_=next; accept(); }
    }
    void advanced() {
        QByteArray next=working_;
        if (valid_ && !collect(next)) {
            if (QMessageBox::question(this,"Advanced text",
                "Open original component text without the unaccepted form changes?")!=QMessageBox::Yes) return;
            next=working_;
        }
        bool ok=false;
        const auto text=QInputDialog::getMultiLineText(this,windowTitle(),"Complete authored component:",QString::fromUtf8(next),&ok);
        if (ok) { working_=text.toUtf8(); accept(); }
    }
    QByteArray original_,working_;
    QComboBox* type_=nullptr;
    QFormLayout* form_=nullptr;
    QMap<QByteArray,int> schema_;
    std::vector<Row> rows_;
    QString error_;
    bool valid_=false;
};
}
QStringList nativeComponentTypes(const QByteArray& part) {
    if (part=="shapeRT") return shapeTypes();
    if (part=="profileRT") return profileTypes();
    if (part=="materialRT") return materialTypes();
    if (part=="armature") return armatureTypes();
    if (part=="target") return {"TrackerTarget"};
    if (part=="transform") return {"TTransform"};
    if (part=="material") return {"MaterialGL"};
    if (part=="sun") return {"SunKit"};
    if (part=="air") return {"AirKit"};
    if (part=="location") return {"LocationNode"};
    if (part=="terrain") return {"TerrainKit"};
    if (part=="camera") return {"TCameraKit"};
    return {};
}
bool editNativeComponent(QWidget* parent,const QString& title,QByteArray& component,const QStringList& types) {
    if (types.isEmpty()) return false;
    if (component.isEmpty()) component=types.first().toUtf8()+" {}";
    Dialog dialog(parent,title,component,types);
    if (dialog.exec()!=QDialog::Accepted) return false;
    component=dialog.result();
    return true;
}

void appendNativeComponentProperties(QTreeWidgetItem* parent,const QByteArray& component)
{
    if (component.size()>256000) {
        new QTreeWidgetItem(parent,QStringList{"Parameters","Large authored component"});
        return;
    }
    const auto type=typeOf(component);
    const auto specs=fields(type);
    QMap<QByteArray,int> schema;
    for (const auto& f:specs) schema.insert(f.key,f.arity);
    QMap<QByteArray,QByteArray> values;
    QString error;
    if (!ScientificProjectReader::componentFields(component,schema,values,&error)) {
        auto* item=new QTreeWidgetItem(parent,QStringList{"Parameters","Advanced text"});
        item->setToolTip(1,error);
        return;
    }
    for (const auto& f:specs) {
        const auto v=values.value(f.key);
        if (f.arity==-1) {
            const auto body=v.isEmpty()?f.choices.first().toUtf8()+" {}":v;
            auto* item=new QTreeWidgetItem(parent,QStringList{f.label,QString::fromUtf8(typeOf(body))});
            appendNativeComponentProperties(item,body);
        } else {
            auto display=v.isEmpty()?QStringLiteral("Default"):QString::fromUtf8(v).simplified();
            if (display.size()>120) display=display.left(117)+"...";
            auto* item=new QTreeWidgetItem(parent,QStringList{f.label,display});
            item->setToolTip(1,display);
        }
    }
}
