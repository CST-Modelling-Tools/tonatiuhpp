#pragma once

#include <QByteArray>
#include <QDebug>
#include <QString>

// Append one serialized block transactionally: advance the caller's photon
// accounting only after the entire block has been written and flushed.
namespace photon_data
{
template<class File>
bool append(File& file, const QByteArray& bytes, const QString& path)
{
    const qint64 start = file.pos();
    const bool written = file.write(bytes) == bytes.size();
    if (written && file.flush())
        return true;
    const char* operation = written ? "flush" : "write";
    qWarning() << "Could not" << operation << "photon output file" << path << file.errorString();
    if (start >= 0 && (!file.resize(start) || !file.seek(start)))
        qWarning() << "Could not restore photon output file after failed" << operation << path << file.errorString();
    return false;
}
}
