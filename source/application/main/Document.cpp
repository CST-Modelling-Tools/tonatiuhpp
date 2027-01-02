#include <Inventor/SoNodeKitPath.h>
#include <Inventor/actions/SoWriteAction.h>
#include <Inventor/fields/SoSFString.h>
#include <Inventor/nodes/SoSeparator.h>
#include <Inventor/nodes/SoSelection.h>
#include <Inventor/VRMLnodes/SoVRMLBackground.h>

#include <QApplication>
#include <QFileInfo>
#include <QString>

#include "Document.h"
#include "application/core/SceneLoader.h"
#include "kernel/scene/TSceneKit.h"
#include "application/view/GraphicRoot.h"

/*!
 * Creates a new document object.
 */
Document::Document():
    m_scene(0)
{
    New();
}

/*!
 * Initializes the document with a empty scene.
 */
void Document::New()
{
    if (m_scene) ClearScene();
    m_scene = new TSceneKit;
    m_scene->ref();
    m_isModified = false;
}

/*!
 * Sets the scene form \a fileName to the document.
 */
bool Document::ReadFile(const QString& fileName)
{
    LoadedScene loadedScene;
    QString message;
    if (!SceneLoader::readFile(fileName, &loadedScene, &message)) {
        emit Warning(message);
        return false;
    }

    if (m_scene) ClearScene();
    m_scene = loadedScene.release();
    m_isModified = false;
    return true;
}

/*!
 * Writes the document scene to a file with the given \a fileName.
 *
 * Returns true if the scene was successfully written; otherwise returns false.
 */
bool Document::WriteFile(const QString& fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    const bool writeScene = suffix == "tnh" || suffix == "tnhpp";
    const bool writeDebugScene = suffix == "tnhd";
    if (!writeScene && !writeDebugScene)
    {
        QString message = QString("Unsupported save file extension for %1.").arg(fileName);
        emit Warning(message);
        return false;
    }

    if (writeScene) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QString message;
        const bool ok = SceneLoader::writeFile(fileName, m_scene, true, false, &message);
        QApplication::restoreOverrideCursor();
        if (!ok) {
            emit Warning(message);
            return false;
        }
        m_isModified = false;
        return true;
    }

    SoWriteAction action;
    if (!action.getOutput()->openFile(fileName.toLatin1().constData() ) )
    {
        QString message = QString("Cannot open file %1.").arg(fileName);
        emit Warning(message);
        return false;
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    action.getOutput()->setBinary(false);
    action.getOutput()->setFloatPrecision(6);
    // by default %.8g for floats and %.16lg for double

    action.apply(m_scene->m_graphicRoot->getRoot());

    action.getOutput()->closeFile();
    QApplication::restoreOverrideCursor();

    m_isModified = false;
    return true;
}

/*!
 * Clears the scene of the document.
 */
void Document::ClearScene()
{
    if (!m_scene)
        return;
    // The document owns only one Coin reference. The GUI view and any
    // script wrappers release their own references independently.
    m_scene->unref();
    m_scene = nullptr;
}

