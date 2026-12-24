#ifndef TONATIUHPP_DESKTOP_FILE_OPEN_REQUESTS_H
#define TONATIUHPP_DESKTOP_FILE_OPEN_REQUESTS_H

#include <QFileInfo>
#include <QFileOpenEvent>
#include <QStringList>
#include <QUrl>
#include <utility>

// Desktop documents always open in the GUI. Only the explicit legacy -i
// command-line mode may execute scripts automatically.
class DesktopFileOpenRequests
{
public:
    static bool isProject(const QString& path)
    {
        return QFileInfo(path).suffix().compare(QStringLiteral("tnhpp"), Qt::CaseInsensitive) == 0;
    }

    static bool isScript(const QString& path)
    {
        return QFileInfo(path).suffix().compare(QStringLiteral("tnhpps"), Qt::CaseInsensitive) == 0;
    }

    bool enqueue(const QFileOpenEvent& event)
    {
        const QUrl url = event.url();
        if (!url.isEmpty() && !url.isLocalFile())
            return false;
        const QString file = url.isLocalFile() ? url.toLocalFile() : event.file();
        if (!isProject(file) && !isScript(file))
            return false;
        const QString path = QFileInfo(file).absoluteFilePath();
        if (!m_pending.contains(path))
            m_pending.append(path);
        return true;
    }

    QStringList takePending()
    {
        return std::exchange(m_pending, QStringList());
    }

private:
    QStringList m_pending;
};

#endif
