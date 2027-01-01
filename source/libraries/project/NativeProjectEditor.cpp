#include "NativeProjectEditor.h"
#include <QFileInfo>
#include <QDir>
#include <utility>
#include <QSet>
#include <cmath>

namespace {
bool fail(QString* error, const QString& message)
{
    if (error) *error = message;
    return false;
}
}

bool NativeProjectEditor::load(const QString& path, QString* error)
{
    ProjectDocument candidate;
    if (!candidate.read(path, error)) return false;
    auto revision = ScientificProjectReader::interpret(candidate, error,
        ScientificProjectReader::TrackerPolicy::UseStoredPlacements);
    if (!revision) return false;
    m_project = std::move(candidate);
    m_scientific = std::move(revision);
    m_sourcePath = QFileInfo(path).absoluteFilePath();
    return true;
}
bool NativeProjectEditor::save(const QString& path, QString* error)
{
    if (!isValid()) return fail(error, "No authored project loaded.");
    // Match existing script save semantics: atomically replace an intentional
    // output path. Never overwrite an unrelated file through a symlink.
    if (QFileInfo(path).isSymLink()) return fail(error, "Refusing symbolic-link project destination.");
    const auto destination=QFileInfo(path).absolutePath();
    if (destination!=m_project.assetDirectory() && ScientificProjectReader::usesRelativeAssets(m_project))
        return fail(error, "Save relative-asset projects in their original directory, or use absolute asset paths.");
    if (!m_project.write(path, true, error)) return false;
    m_project.setAssetDirectory(destination);
    m_sourcePath = QFileInfo(path).absoluteFilePath();
    return true;
}
bool NativeProjectEditor::setTransformField(const QString& occurrence,
    const QString& field, const QString& value, QString* error)
{
    auto updated = ScientificProjectReader::setTransformField(m_project, occurrence, field, value, error);
    if (!updated) return false;
    m_scientific = std::move(updated);
    return true;
}
bool NativeProjectEditor::replaceNodeBody(const QString& occurrence,
    const QByteArray& body, QString* error)
{
    auto updated = ScientificProjectReader::replaceNodeBody(m_project, occurrence, body, error);
    if (!updated) return false;
    m_scientific = std::move(updated);
    return true;
}
std::unique_ptr<ScientificDocument> NativeProjectEditor::snapshot(bool updateTrackers, QString* error,bool recordTrackerAngles) const
{
    if (!m_scientific) {
        fail(error, "No authored project loaded.");
        return {};
    }
    if (updateTrackers)
        return ScientificProjectReader::interpret(m_project, error,
            ScientificProjectReader::TrackerPolicy::UpdateTrackers,recordTrackerAngles);
    if (error) error->clear();
    return std::make_unique<ScientificDocument>(*m_scientific);
}

bool NativeProjectEditor::loadBytes(const QByteArray& bytes, QString* error, const QString& assetDirectory)
{
    ProjectDocument candidate;
    if (!candidate.parse(bytes, error)) return false;
    candidate.setAssetDirectory(assetDirectory);
    auto revision = ScientificProjectReader::interpret(candidate, error,
        ScientificProjectReader::TrackerPolicy::UseStoredPlacements);
    if (!revision) return false;
    m_project = std::move(candidate);
    m_scientific = std::move(revision);
    m_sourcePath.clear();
    return true;
}
bool NativeProjectEditor::restoreRevision(const QByteArray& bytes,QString* error)
{
    ProjectDocument candidate;
    if (!candidate.parse(bytes,error)) return false;
    candidate.setAssetDirectory(m_project.assetDirectory());
    auto revision=ScientificProjectReader::interpret(candidate,error,
        ScientificProjectReader::TrackerPolicy::UseStoredPlacements);
    if (!revision) return false;
    m_project=std::move(candidate);
    m_scientific=std::move(revision);
    return true;
}
std::unique_ptr<NativeProjectEditor> NativeProjectEditor::clone() const
{
    auto result = std::make_unique<NativeProjectEditor>();
    result->m_project = m_project;
    result->m_sourcePath = m_sourcePath;
    if (m_scientific) result->m_scientific = std::make_unique<ScientificDocument>(*m_scientific);
    return result;
}

bool NativeProjectEditor::appendChild(const QString& parent,const QString& name,const QByteArray& type,const QByteArray& body,QString* error)
{
    auto updated=ScientificProjectReader::appendChild(m_project,parent,name,type,body,error);
    if (!updated) return false;
    m_scientific=std::move(updated);
    return true;
}
namespace {
bool validCoordinate(double v) { return std::isfinite(v) && std::abs(v)<=1e8; }
bool validPosition(const vec3d& p) { return validCoordinate(p.x) && validCoordinate(p.y) && validCoordinate(p.z); }
// TTransform and TrackerTarget are persisted in the existing float-authored
// field format. Detect position aliases at that actual precision.
QByteArray fieldCoordinate(double v) { return QByteArray::number(v==0.?0.:double(float(v)),'g',17); }
QByteArray fieldPosition(const vec3d& p) {
    return fieldCoordinate(p.x)+" "+fieldCoordinate(p.y)+" "+fieldCoordinate(p.z);
}
}
bool NativeProjectEditor::appendPlanarHeliostatField(const QString& parent,const QString& name,
    const std::vector<vec3d>& positions,double width,double height,double pivotHeight,double reflectivity,
    double slopeRadians,const vec3d& globalAim,QString* error)
{
    if (positions.empty() || positions.size()>70000 || !validPosition(globalAim) ||
        !validCoordinate(width) || !validCoordinate(height) || !validCoordinate(pivotHeight) ||
        width<=0. || height<=0. || pivotHeight<=0. ||
        !std::isfinite(reflectivity) || reflectivity<0. || reflectivity>1. ||
        !std::isfinite(slopeRadians) || slopeRadians<0. || slopeRadians>1.)
        return fail(error,"Invalid heliostat field dimensions, optics, aim point or position count.");
    QByteArray body="{ group Group {\n";
    const auto pivot=fieldCoordinate(pivotHeight);
    const auto aim=fieldPosition(globalAim);
    const QByteArray mirror="DEF Shape TShapeKit { shapeRT ShapePlanar {} profileRT ProfileBox { uSize "+
        fieldCoordinate(width)+" vSize "+fieldCoordinate(height)+
        " } materialRT MaterialSpecular { reflectivity "+fieldCoordinate(reflectivity)+" slope "+
        fieldCoordinate(slopeRadians)+" } }";
    QSet<QByteArray> seen;
    int row=0;
    for (const auto& position:positions) {
        ++row;
        if (!validPosition(position)) return fail(error,QString("Invalid position on row %1.").arg(row));
        const auto xyz=fieldPosition(position);
        if (seen.contains(xyz)) return fail(error,QString("Duplicate authored position on row %1.").arg(row));
        seen.insert(xyz);
        body+="DEF H_"+QByteArray::number(row)+" TSeparatorKit { transform TTransform { translation "+xyz+
            " } group Group { DEF Tracker TrackerKit { armature TrackerArmature2A { primaryShift 0 0 "+pivot+
            " primaryAngles -180 180 secondaryAngles -90 90 } target TrackerTarget { aimingType global aimingPoint "+aim+
            " } } DEF primary TSeparatorKit { transform TTransform { translation 0 0 "+pivot+
            " } group Group { DEF secondary TSeparatorKit { group Group { "+mirror+" } } } } } }\n";
    }
    body+="} }";
    return appendChild(parent,name,"TSeparatorKit",body,error);
}
bool NativeProjectEditor::linkSurface(const QString& source,const QString& parent,QString* error)
{
    auto updated=ScientificProjectReader::linkSurface(m_project,source,parent,error);
    if (!updated) return false;
    m_scientific=std::move(updated);
    return true;
}
bool NativeProjectEditor::unlinkSurface(const QString& path,const QString& name,QString* error)
{
    auto updated=ScientificProjectReader::unlinkSurface(m_project,path,name,error);
    if (!updated) return false;
    m_scientific=std::move(updated);
    return true;
}
bool NativeProjectEditor::removeNode(const QString& path,QString* error)
{
    auto updated=ScientificProjectReader::removeNode(m_project,path,error);
    if (!updated) return false;
    m_scientific=std::move(updated);
    return true;
}
bool NativeProjectEditor::copyNode(const QString& path,QByteArray& type,QByteArray& body,QString* error,bool* hasRelativeAssets) const
{
    return ScientificProjectReader::copyNode(m_project,path,type,body,error,hasRelativeAssets);
}
bool NativeProjectEditor::renameNode(const QString& path,const QString& name,QString* error)
{
    auto updated=ScientificProjectReader::renameNode(m_project,path,name,error);
    if (!updated) return false;
    m_scientific=std::move(updated);
    return true;
}
bool NativeProjectEditor::moveNode(const QString& path,const QString& parent,const QString& before,QString* error)
{
    auto updated=ScientificProjectReader::moveNode(m_project,path,parent,before,error);
    if (!updated) return false;
    m_scientific=std::move(updated);
    return true;
}
bool NativeProjectEditor::importComponent(const QString& parent,const QString& name,const QString& file,QString* error)
{
    if (QFileInfo(file).suffix().compare("tcmp",Qt::CaseInsensitive)!=0) return fail(error,"Expected a .tcmp component file.");
    ProjectDocument component;
    QByteArray type,body;
    bool relative=false;
    if (!component.read(file,error) || !ScientificProjectReader::readComponent(component,type,body,relative,error)) return false;
    if (relative && QDir(component.assetDirectory())!=QDir(m_project.assetDirectory()))
        return fail(error,"Relative mesh assets require the component and project to be in the same directory.");
    return appendChild(parent,name,type,body,error);
}
bool NativeProjectEditor::exportComponent(const QString& path,const QString& file,QString* error) const
{
    const QFileInfo target(file);
    if (target.suffix().compare("tcmp",Qt::CaseInsensitive)!=0 || target.isSymLink())
        return fail(error,"Choose a regular .tcmp destination file.");
    QByteArray type,body;
    bool relative=false;
    if (!copyNode(path,type,body,error,&relative)) return false;
    if (relative && QDir(QFileInfo(file).absolutePath())!=QDir(m_project.assetDirectory()))
        return fail(error,"Export next to the project to preserve relative mesh assets.");
    ProjectDocument component;
    if (!component.parse("#Inventor V2.1 ascii\n"+type+" "+body,error)) return false;
    return component.write(file,true,error);
}
bool NativeProjectEditor::setWorldCamera(const QByteArray& body,QString* error)
{
    auto updated=ScientificProjectReader::setWorldCamera(m_project,body,error);
    if (!updated) return false;
    m_scientific=std::move(updated);
    return true;
}

bool NativeProjectEditor::componentText(const QString& path,const QByteArray& part,QByteArray& text,QString* error) const
{
    return ScientificProjectReader::componentText(m_project,path,part,text,error);
}
bool NativeProjectEditor::replaceComponent(const QString& path,const QByteArray& part,const QByteArray& text,QString* error)
{
    auto updated=ScientificProjectReader::replaceComponent(m_project,path,part,text,error);
    if (!updated) return false;
    m_scientific=std::move(updated);
    return true;
}
