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
#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QFont>
#include <QIcon>
#include <QApplication>
#include <QStyle>
#include <QPainter>
#include <QTimer>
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

// Original factory display names and artwork; canonical type IDs remain
// separate from translated/friendly UI labels and authored project bytes.
struct ComponentAppearance { const char* type; const char* label; const char* icon; };
constexpr ComponentAppearance appearances[]={
    {"ShapePlanar","Planar",":/component-icons/ShapePlanar.png"},
    {"ShapeParabolic","Parabolic",":/component-icons/ShapeParabolic.png"},
    {"ShapeSphere","Sphere",":/component-icons/ShapeSphere.png"},
    {"ShapeCylinder","Cylinder",":/component-icons/ShapeCylinder.png"},
    {"ShapeCone","Cone",":/component-icons/ShapeCone.png"},
    {"ShapeCube","Cube",":/component-icons/ShapeCube.png"},
    {"ShapeElliptic","Elliptic",":/component-icons/ShapeElliptic.png"},
    {"ShapeHyperbolic","Hyperbolic",":/component-icons/ShapeHyperbolic.png"},
    {"ShapeMesh","Mesh",":/component-icons/ShapeMesh.png"},
    {"ShapeFunctionXYZ","FunctionXYZ",":/component-icons/ShapeFunctionXYZ.png"},
    {"ShapeFunctionZ","FunctionZ",":/component-icons/ShapeFunctionZ.png"},
    {"ShapeMapN","MapN",":/component-icons/ShapeMapN.png"},
    {"ProfileBox","Box",":/component-icons/ProfileBox.png"},
    {"ProfileRectangular","Rectangular",":/component-icons/ProfileRectangular.png"},
    {"ProfileCircular","Circular",":/component-icons/ProfileCircular.png"},
    {"ProfileRegular","Regular",":/component-icons/ProfileRegular.png"},
    {"ProfileTriangle","Triangle",":/component-icons/ProfileTriangle.png"},
    {"ProfilePolygon","Polygon",":/component-icons/ProfilePolygon.png"},
    {"MaterialAbsorber","Absorber",":/component-icons/MaterialAbsorber.png"},
    {"MaterialFresnelUnpolarized","Fresnel (unpolarized)",":/component-icons/MaterialFresnelUnpolarized.png"},
    {"MaterialRough","Rough",":/component-icons/MaterialRough.png"},
    {"MaterialVirtual","Virtual",":/component-icons/MaterialVirtual.png"},
    {"MaterialTransparent","Transparent",":/component-icons/MaterialTransparent.png"},
    {"MaterialSpecular","Specular",":/component-icons/MaterialSpecular.png"},
    {"TrackerArmature1A","one-axis",":/component-icons/TrackerArmature1A.png"},
    {"TrackerArmature2A","two-axes",":/component-icons/TrackerArmature2A.png"},
    {"TrackerArmature2AwD","two-axes with drives",":/component-icons/TrackerArmature2AwD.png"},
    {"SunShapePillbox","Pillbox",":/component-icons/SunShapePillbox.png"},
    {"SunGaussian","Gaussian",":/component-icons/SunGaussian.png"},
    {"SunBuie","Buie",":/component-icons/SunBuie.png"},
    {"AirVacuum","Vacuum",":/component-icons/AirVacuum.png"},
    {"AirExponential","Exponential",":/component-icons/AirExponential.png"},
    {"AirPolynomial","Polynomial",":/component-icons/AirPolynomial.png"},
    {"AirMirval","Mirval",":/component-icons/AirMirval.png"},
};
const ComponentAppearance* appearance(const QByteArray& type)
{
    for (const auto& entry:appearances) if (type==entry.type) return &entry;
    return nullptr;
}
void addComponentChoice(QComboBox* combo,const QByteArray& type)
{
    combo->addItem(nativeComponentIcon(type),nativeComponentLabel(type),QString::fromUtf8(type));
}
void fillComponentChoices(QComboBox* combo,const QStringList& types)
{
    combo->setIconSize(QSize(24,24));
    combo->setMaxVisibleItems(16);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToContentsOnFirstShow);
    for (const auto& type:types) addComponentChoice(combo,type.toUtf8());
    combo->view()->setMinimumWidth(combo->sizeHint().width());
}
void selectComponentChoice(QComboBox* combo,const QByteArray& type)
{
    const auto id=QString::fromUtf8(type);
    int i=combo->findData(id);
    if (i<0) { addComponentChoice(combo,type); i=combo->count()-1; }
    combo->setCurrentIndex(i);
}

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
    NestedButton(QWidget* parent,const Field& field,const QByteArray& text,const QByteArray& effective):
        QPushButton(parent),field_(field),value_(text),effective_(effective) {
        updateLabel();
        connect(this,&QPushButton::clicked,this,&NestedButton::edit);
    }
    const QByteArray& value() const { return value_; }
private:
    void edit() {
        const auto initial=value_.isEmpty()?effective_:value_;
        auto next=initial;
        if (editNativeComponent(this,field_.label,next,field_.choices) && next!=initial) { value_=next; updateLabel(); }
    }
    void updateLabel() {
        const auto type=typeOf(value_.isEmpty()?effective_:value_);
        setText(nativeComponentLabel(type)+" — Edit...");
        setIcon(nativeComponentIcon(type));
    }
    Field field_;
    QByteArray value_,effective_;
};
class Dialog final: public QDialog {
public:
    Dialog(QWidget* parent,const QString& title,const QByteArray& original,const QStringList& types):
        QDialog(parent),original_(original),working_(original) {
        setWindowTitle(title); resize(570,450);
        auto* layout=new QVBoxLayout(this);
        type_=new QComboBox(this);
        fillComponentChoices(type_,types);
        selectComponentChoice(type_,typeOf(original));
        layout->addWidget(type_);
        auto* hint=new QLabel("Current values are shown, including omitted fields. Only edited values are written. Changing type replaces that component.",this);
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
        connect(type_,&QComboBox::currentIndexChanged,this,&Dialog::changeType);
        populate();
    }
    QByteArray result() const { return working_; }
private:
    struct Row { Field field; QWidget* editor; QByteArray original, effective; };
    void changeType(int index) {
        const auto type=type_->itemData(index).toString().toUtf8();
        working_=type==typeOf(original_)?original_:type+" {}";
        populate();
    }
    void populate() {
        rows_.clear(); schema_.clear();
        while (form_->rowCount()) form_->removeRow(0);
        const auto specifications=fields(typeOf(working_));
        for (const auto& f:specifications) schema_.insert(f.key,f.arity);
        QMap<QByteArray,QByteArray> values,effective;
        valid_=ScientificProjectReader::componentFields(working_,schema_,values,&error_,&effective);
        if (!valid_) {
            auto* message=new QLabel(error_+" Use Advanced text to edit this component.",this);
            message->setWordWrap(true); form_->addRow(message); return;
        }
        if (specifications.empty()) form_->addRow(new QLabel("No parameters for this component.",this));
        for (const auto& f:specifications) {
            QWidget* widget=nullptr;
            const auto v=values.value(f.key);
            const auto current=effective.value(f.key);
            if (f.arity==-1) widget=new NestedButton(this,f,v,current);
            else if (f.arity==-2) {
                auto* edit=new QPlainTextEdit(QString::fromUtf8(current),this);
                edit->setMaximumHeight(110); edit->document()->setModified(false); widget=edit;
            } else if (!f.choices.empty()) {
                auto* combo=new QComboBox(this); combo->addItems(f.choices);
                if (!current.isEmpty() && combo->findText(QString::fromUtf8(current))<0) combo->addItem(QString::fromUtf8(current));
                combo->setCurrentText(QString::fromUtf8(current));
                widget=combo;
            } else {
                auto* line=new QLineEdit(QString::fromUtf8(current),this); line->setModified(false);
                widget=line;
            }
            rows_.push_back({f,widget,v,current});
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
                value=combo->currentText().toUtf8();
            } else {
                auto* edit=static_cast<QLineEdit*>(row.editor);
                if (edit->isModified()) value=edit->text().toUtf8();
            }
            if (value==row.original || (row.original.isEmpty() && value==row.effective)) continue;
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

namespace {
void appendProperties(QTreeWidgetItem* parent,const QByteArray& component,const QStringList& prefix)
{
    if (component.size()>256000) {
        new QTreeWidgetItem(parent,QStringList{"Parameters","Large authored component"});
        return;
    }
    const auto specs=fields(typeOf(component));
    QMap<QByteArray,int> schema;
    for (const auto& f:specs) schema.insert(f.key,f.arity);
    QMap<QByteArray,QByteArray> authored,effective;
    QString error;
    if (!ScientificProjectReader::componentFields(component,schema,authored,&error,&effective)) {
        auto* item=new QTreeWidgetItem(parent,QStringList{"Parameters","Advanced text"});
        item->setToolTip(1,error);
        return;
    }
    for (const auto& f:specs) {
        const auto v=effective.value(f.key);
        auto path=prefix;
        path.append(QString::fromUtf8(f.key));
        if (f.arity==-1) {
            auto* item=new QTreeWidgetItem(parent,QStringList{f.label,QString::fromUtf8(typeOf(v))});
            setNativeTypeChoice(item,f.choices,typeOf(v),path);
            appendProperties(item,v,path);
            item->setExpanded(true);
        } else {
            auto display=QString::fromUtf8(v).simplified();
            if (display.size()>120) display=display.left(117)+"...";
            auto* item=new QTreeWidgetItem(parent,QStringList{f.label,display});
            item->setToolTip(1,QString::fromUtf8(v.left(4096))+
                (authored.contains(f.key)?"":"\nImplicit model value (not stored in project)."));
            if (f.arity!=-2 && !v.isEmpty()) {
                item->setData(1,PropertyFieldPath,path);
                item->setData(1,PropertyChoices,f.choices);
                item->setData(1,PropertyRawValue,QString::fromUtf8(v));
                item->setFlags(item->flags()|Qt::ItemIsEditable);
            }
        }
    }
}
bool changeProperty(QByteArray& component,const QStringList& path,qsizetype depth,const QByteArray& value,QString* error,bool typeChoice)
{
    if (depth>=path.size()) { if (error) *error="Missing property path."; return false; }
    QMap<QByteArray,int> schema;
    for (const auto& field:fields(typeOf(component))) schema.insert(field.key,field.arity);
    const auto key=path.at(depth).toUtf8();
    if (!schema.contains(key)) { if (error) *error="Invalid property path."; return false; }
    QMap<QByteArray,QByteArray> authored,effective;
    if (!ScientificProjectReader::componentFields(component,schema,authored,error,&effective)) return false;
    const auto previous=effective.value(key);
    QByteArray next=value;
    if (depth+1<path.size()) {
        if (schema.value(key)!=-1) { if (error) *error="Expected a nested component."; return false; }
        next=previous;
        if (!changeProperty(next,path,depth+1,value,error,typeChoice)) return false;
    } else if (typeChoice && schema.value(key)==-1) {
        bool allowed=false;
        for (const auto& field:fields(typeOf(component)))
            if (field.key==key && field.choices.contains(QString::fromUtf8(value))) allowed=true;
        if (!allowed) { if (error) *error="Unsupported component type."; return false; }
        if (typeOf(previous)==value) return true;
        next=value+" {}";
    } else if (schema.value(key)<1) {
        if (error) *error="Use the component form for list or component edits.";
        return false;
    }
    if (next==previous) return true;
    return ScientificProjectReader::changeComponentFields(component,schema,{{key,next}},error);
}
}
void appendNativeComponentProperties(QTreeWidgetItem* parent,const QByteArray& component)
{
    appendProperties(parent,component,{});
}
bool changeNativeProperty(QByteArray& component,const QStringList& path,const QByteArray& value,QString* error,bool typeChoice)
{
    auto next=component;
    if (!changeProperty(next,path,0,value,error,typeChoice)) return false;
    component=std::move(next);
    return true;
}

QByteArray nativeComponentType(const QByteArray& component) { return typeOf(component); }
QString nativeComponentLabel(const QByteArray& type)
{
    if (const auto* entry=appearance(type)) return QString::fromUtf8(entry->label);
    return QString::fromUtf8(type);
}
QIcon nativeComponentIcon(const QByteArray& type)
{
    if (const auto* entry=appearance(type)) return QIcon(QString::fromUtf8(entry->icon));
    if (type=="MaterialGL") return QIcon(":/images/scene/nodeMaterialGL.png");
    if (type=="TrackerTarget") return QIcon(":/images/scene/nodeAim.png");
    return {};
}
void setNativeTypeChoice(QTreeWidgetItem* item,const QStringList& choices,const QByteArray& type,const QStringList& path)
{
    item->setText(1,nativeComponentLabel(type));
    item->setIcon(1,nativeComponentIcon(type));
    if (choices.size()<2) return;
    item->setData(1,PropertyFieldPath,path);
    item->setData(1,PropertyChoices,choices);
    item->setData(1,PropertyRawValue,QString::fromUtf8(type));
    item->setData(1,PropertyTypeChoice,true);
    item->setFlags(item->flags()|Qt::ItemIsEditable);
    const auto old=item->toolTip(1);
    item->setToolTip(1,nativeComponentLabel(type)+" ("+QString::fromUtf8(type)+")\nClick to choose a component type."+
        (old.isEmpty()?QString{}:"\n"+old));
}

void NativePropertyDelegate::paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const
{
    if (index.column()!=1 || index.data(PropertyChoices).toStringList().isEmpty()) {
        QStyledItemDelegate::paint(painter,option,index);
        return;
    }
    const auto* style=option.widget?option.widget->style():QApplication::style();
    const int arrowWidth=style->pixelMetric(QStyle::PM_SmallIconSize,nullptr,option.widget)+6;
    if (option.rect.width()<arrowWidth+10) { QStyledItemDelegate::paint(painter,option,index); return; }
    auto content=option;
    content.rect.adjust(0,0,-arrowWidth,0);
    // Keep Qt's selection/background paint across the whole value cell.
    QStyleOptionViewItem background=option;
    initStyleOption(&background,index);
    background.text.clear();
    background.icon=QIcon();
    background.features.setFlag(QStyleOptionViewItem::HasDisplay,false);
    background.features.setFlag(QStyleOptionViewItem::HasDecoration,false);
    style->drawControl(QStyle::CE_ItemViewItem,&background,painter,option.widget);
    QStyledItemDelegate::paint(painter,content,index);
    QStyleOption arrow;
    arrow.rect=QRect(option.rect.right()-arrowWidth+2,option.rect.center().y()-6,arrowWidth-4,12);
    arrow.state=option.state;
    arrow.palette=option.palette;
    style->drawPrimitive(QStyle::PE_IndicatorArrowDown,&arrow,painter,option.widget);
}
QWidget* NativePropertyDelegate::createEditor(QWidget* parent,const QStyleOptionViewItem&,const QModelIndex& index) const
{
    if (index.column()!=1 || (index.data(PropertyFieldPath).toStringList().isEmpty() && !index.data(PropertyTypeChoice).toBool())) return nullptr;
    const auto choices=index.data(PropertyChoices).toStringList();
    if (choices.isEmpty()) return new QLineEdit(parent);
    auto* combo=new QComboBox(parent);
    if (index.data(PropertyTypeChoice).toBool()) fillComponentChoices(combo,choices);
    else combo->addItems(choices);
    connect(combo,&QComboBox::activated,const_cast<NativePropertyDelegate*>(this),&NativePropertyDelegate::commitCombo);
    // The original inspector opened the popup on the first click. Wait until
    // Qt has installed and positioned the editor, without synthesizing events.
    QTimer::singleShot(0,combo,&QComboBox::showPopup);
    return combo;
}
void NativePropertyDelegate::setEditorData(QWidget* editor,const QModelIndex& index) const
{
    const auto value=index.data(PropertyRawValue).toString();
    if (auto* combo=qobject_cast<QComboBox*>(editor)) {
        if (index.data(PropertyTypeChoice).toBool()) selectComponentChoice(combo,value.toUtf8());
        else { if (combo->findText(value)<0) combo->addItem(value); combo->setCurrentText(value); }
    } else if (auto* line=qobject_cast<QLineEdit*>(editor)) {
        line->setText(value);
        line->selectAll();
    }
}
void NativePropertyDelegate::setModelData(QWidget* editor,QAbstractItemModel* model,const QModelIndex& index) const
{
    QString value;
    if (auto* combo=qobject_cast<QComboBox*>(editor)) value=index.data(PropertyTypeChoice).toBool()?combo->currentData().toString():combo->currentText();
    else if (auto* line=qobject_cast<QLineEdit*>(editor)) value=line->text();
    else return;
    if (value!=index.data(PropertyRawValue).toString())
        model->setData(index,value,PropertyPendingValue);
}

void NativePropertyDelegate::commitCombo()
{
    if (auto* editor=qobject_cast<QComboBox*>(sender())) {
        emit commitData(editor);
        emit closeEditor(editor);
    }
}
