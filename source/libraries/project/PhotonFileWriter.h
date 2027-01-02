#pragma once

#include <functional>
#include <vector>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtGlobal>
#include "libraries/TonatiuhLibraries.h"
#include "libraries/math/3D/Transform.h"

class QFile;

// The existing PhotonsFile format, independent of Coin node identities.
// Identity is scoped to the pinned export session. Zero is the air/no-surface ID.
struct FilePhotonRecord
{
    int id;
    vec3d pos;
    quintptr surface;
    bool isFront;
};
struct FilePhotonSurface
{
    QString url;
    Transform worldToObject;
};
struct FilePhotonFields
{
    bool coordinates = true;
    bool globalCoordinates = true;
    bool surfaceID = true;
    bool surfaceSide = true;
    bool previousNextID = false;
};
class TONATIUH_LIBRARIES PhotonFileWriter
{
public:
    using ResolveSurface = std::function<FilePhotonSurface(quintptr)>;
    PhotonFileWriter();
    ~PhotonFileWriter();
    PhotonFileWriter(const PhotonFileWriter&) = delete;
    PhotonFileWriter& operator=(const PhotonFileWriter&) = delete;
    void setParameter(QString name, QString value);
    static QStringList getParameterNames() {return {"ExportDirectory", "ExportFile", "FileSize"};}
    void setFields(FilePhotonFields fields) { m_fields = fields; }
    bool startExport();
    ulong savePhotons(const std::vector<FilePhotonRecord>& photons, const ResolveSurface& resolve);
    void setPhotonPower(double p) { m_photonPower = p; }
    bool endExport();
    bool hasExportError() const { return m_exportFailed; }
private:
    bool prepareDirectory();
    bool closeCurrentFile();
    bool openOutputFile(QString fileName);
    ulong writePhotons(const std::vector<FilePhotonRecord>& photons, ulong nBegin, ulong nEnd,
                       const ResolveSurface& resolve);
    FilePhotonFields m_fields;
    QString m_dirName;
    QString m_fileName;
    QFile* m_file;
    QString m_filePath;
    bool m_exportFailed;
    bool m_oneFile;
    ulong m_nPhotonsPerFile;
    quint64 m_fileCurrent;
    quint64 m_exportedPhotons;
    double m_photonPower;
    QVector<quintptr> m_surfaces;
    QStringList m_surfaceUrls;
    QVector<Transform> m_surfaceWorldToObject;
};
