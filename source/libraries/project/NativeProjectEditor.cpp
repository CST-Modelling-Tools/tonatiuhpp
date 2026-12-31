#include "NativeProjectEditor.h"
#include <QFileInfo>
#include <QDir>
#include <utility>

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
std::unique_ptr<ScientificDocument> NativeProjectEditor::snapshot(bool updateTrackers, QString* error) const
{
    if (!m_scientific) {
        fail(error, "No authored project loaded.");
        return {};
    }
    if (updateTrackers)
        return ScientificProjectReader::interpret(m_project, error,
            ScientificProjectReader::TrackerPolicy::UpdateTrackers);
    if (error) error->clear();
    return std::make_unique<ScientificDocument>(*m_scientific);
}

bool NativeProjectEditor::loadBytes(const QByteArray& bytes, QString* error)
{
    ProjectDocument candidate;
    if (!candidate.parse(bytes, error)) return false;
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
bool NativeProjectEditor::removeNode(const QString& path,QString* error)
{
    auto updated=ScientificProjectReader::removeNode(m_project,path,error);
    if (!updated) return false;
    m_scientific=std::move(updated);
    return true;
}
bool NativeProjectEditor::copyNode(const QString& path,QByteArray& type,QByteArray& body,QString* error) const
{
    return ScientificProjectReader::copyNode(m_project,path,type,body,error);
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
