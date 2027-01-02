#pragma once

#include <memory>
#include "ProjectDocument.h"
#include "ScientificProjectReader.h"

// One authored byte document plus its validated, derived scientific revision.
// Changes commit together. No graphics object or legacy node is authoritative.
class TONATIUH_LIBRARIES NativeProjectEditor
{
public:
    bool load(const QString& path, QString* error);
    bool loadBytes(const QByteArray& bytes, QString* error, const QString& assetDirectory = {});
    bool restoreRevision(const QByteArray& bytes, QString* error);
    const ProjectDocument& project() const { return m_project; }
    std::unique_ptr<NativeProjectEditor> clone() const;
    bool save(const QString& path, QString* error);
    bool setTransformField(const QString& occurrence, const QString& field,
                           const QString& value, QString* error);
    bool replaceNodeBody(const QString& occurrence, const QByteArray& body, QString* error);
    bool appendChild(const QString& parent,const QString& name,const QByteArray& type,const QByteArray& body,QString* error);
    bool appendPlanarHeliostatField(const QString& parent,const QString& name,const std::vector<vec3d>& positions,
        double width,double height,double pivot,double reflectivity,double slopeRadians,const vec3d& globalAim,QString* error);
    bool unlinkSurface(const QString& path,const QString& name,QString* error);
    bool linkSurface(const QString& source,const QString& parent,QString* error);
    bool removeNode(const QString& path,QString* error);
    bool copyNode(const QString& path,QByteArray& type,QByteArray& body,QString* error,bool* hasRelativeAssets=nullptr) const;
    bool renameNode(const QString& path,const QString& name,QString* error);
    bool moveNode(const QString& path,const QString& parent,const QString& before,QString* error);
    bool importComponent(const QString& parent,const QString& name,const QString& file,QString* error);
    bool exportComponent(const QString& path,const QString& file,QString* error) const;
    bool componentText(const QString& path,const QByteArray& part,QByteArray& text,QString* error) const;
    bool replaceComponent(const QString& path,const QByteArray& part,const QByteArray& text,QString* error);
    bool setWorldCamera(const QByteArray& body,QString* error);
    std::unique_ptr<ScientificDocument> snapshot(bool updateTrackers, QString* error,bool recordTrackerAngles = false) const;
    bool isValid() const { return bool(m_scientific); }
    const QString& sourcePath() const { return m_sourcePath; }
    const ScientificDocument* scientific() const { return m_scientific.get(); }
private:
    ProjectDocument m_project;
    std::unique_ptr<ScientificDocument> m_scientific;
    QString m_sourcePath;
};
