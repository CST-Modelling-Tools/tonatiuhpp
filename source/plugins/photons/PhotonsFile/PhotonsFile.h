#pragma once

#include <QMap>
#include <QString>
#include <QtGlobal>

#include "kernel/photons/PhotonsAbstract.h"
#include "libraries/project/PhotonFileWriter.h"

class QFile;
class Photon;

class PhotonsFile: public PhotonsAbstract
{

public:
    PhotonsFile();
    ~PhotonsFile();

    static QStringList getParameterNames() {return PhotonFileWriter::getParameterNames();}
    void setParameter(QString name, QString value);

    bool startExport();
    ulong savePhotons(const std::vector<Photon>& photons);
    void setPhotonPower(double p) {m_writer.setPhotonPower(p);}
    bool endExport();
    bool hasExportError() const {return m_writer.hasExportError();}

    NAME_ICON_FUNCTIONS("File", ":/PhotonsFile.png")

private:
    PhotonFileWriter m_writer;
};




class PhotonsFileFactory:
    public QObject,
    public PhotonsFactory
{
    Q_OBJECT
    Q_INTERFACES(PhotonsFactory)
    Q_PLUGIN_METADATA(IID "tonatiuh.PhotonsFactory" FILE "../../tonatiuhpp-headless-plugin.json")
public:
    QString name() const override { return PhotonsFile::getClassName(); }
    QIcon icon() const override { return QIcon(PhotonsFile::getClassIcon()); }
    PhotonsAbstract* create(int) const override { return new PhotonsFile; }
    PhotonsWidget* createWidget() const override
    { return tonatiuhCreatePhotonsWidget(QStringLiteral("File")); }
};
