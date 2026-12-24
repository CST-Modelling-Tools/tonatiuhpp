#include "DesktopFileOpenRequests.h"
#include <QCoreApplication>
#include <QDir>
#include <QTextStream>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    DesktopFileOpenRequests requests;
    const QString project = QDir::current().absoluteFilePath("Test project.v2.TNHPP");
    const QString script = QDir::current().absoluteFilePath("Test script.v2.TNHPPs");
    QFileOpenEvent projectEvent(project);
    QFileOpenEvent scriptEvent(QUrl::fromLocalFile(script));
    QFileOpenEvent duplicateEvent(QUrl::fromLocalFile(project));
    QFileOpenEvent invalidEvent(QStringLiteral("not-a-document.txt"));
    QFileOpenEvent remoteEvent(QUrl("https://example.invalid/test.tnhpps"));

    if (!requests.enqueue(projectEvent) || !requests.enqueue(scriptEvent) ||
        !requests.enqueue(duplicateEvent) || requests.enqueue(invalidEvent) ||
        requests.enqueue(remoteEvent) ||
        requests.takePending() != QStringList{project, script} ||
        !requests.takePending().isEmpty() ||
        !requests.enqueue(projectEvent) || requests.takePending() != QStringList{project} ||
        !DesktopFileOpenRequests::isProject(project) ||
        !DesktopFileOpenRequests::isScript(script) ||
        DesktopFileOpenRequests::isProject(script) ||
        DesktopFileOpenRequests::isScript(project)) {
        QTextStream(stderr) << "FAIL: Desktop file-open queue\n";
        return 1;
    }
    QTextStream(stdout) << "PASS: local project/script events, case, dotted names, order, duplicate and remote rejection\n";
    return 0;
}
