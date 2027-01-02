#include "ScriptSceneDocument.h"

#include <Inventor/nodes/SoGroup.h>

#include <QFileInfo>

#include "kernel/scene/TSceneKit.h"
#include "core/TonatiuhCore.h"
#include "kernel/scene/TSeparatorKit.h"

namespace {
bool sceneDocumentFail(QString* errorMessage, const QString& message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}
} // namespace

ScriptSceneDocument::ScriptSceneDocument()
{
    TonatiuhCore::initializeCoin();
    TonatiuhCore::initializeCoreTypes();
    clear();
}

bool ScriptSceneDocument::clear(QString* errorMessage)
{
    if (errorMessage)
        errorMessage->clear();
    // LoadedScene::reset refs the new root and unreferences the old one.
    // Script NodeObject wrappers pin any previously exposed Coin nodes.
    m_scene.reset(new TSceneKit);
    return m_scene.get() != nullptr;
}

bool ScriptSceneDocument::insert(SoNode* node, QString* errorMessage)
{

    if (!node)
        return sceneDocumentFail(errorMessage, "Script document insertion requires a node.");
    TSceneKit* root = m_scene.get();
    TSeparatorKit* layout = root ? root->getLayout() : nullptr;
    if (!layout)
        return sceneDocumentFail(errorMessage, "Script document has no scene layout.");
    if (node == root || node == layout)
        return sceneDocumentFail(errorMessage, "Script document cannot insert its own scene root or layout.");
    auto* group = dynamic_cast<SoGroup*>(layout->getPart("group", true));
    if (!group)
        return sceneDocumentFail(errorMessage, "Script document layout has no child group.");

    // Match the GUI's root insertion when no scene-tree selection is active.
    // Coin's group takes a strong reference to the inserted node.
    group->addChild(node);
    root->updateParents(); // Establish tracker parent links, if present.
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool ScriptSceneDocument::load(const QString& fileName, QString* errorMessage)
{
    // Parse into a separate owner. A failed read must not clear or corrupt the
    // active in-memory scene (including wrappers pinning its old Coin nodes).
    LoadedScene replacement;
    if (!SceneLoader::readFile(fileName, &replacement, errorMessage))
        return false;

    // Mirror MainWindow::ChangeModelScene / openFileProject preparation.
    replacement.get()->updateParents();
    replacement.get()->updateTrackers();
    m_scene.reset(replacement.get()); // Both owners hold a reference until exit.
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool ScriptSceneDocument::save(const QString& fileName, QString* errorMessage) const
{
    return writeScene(m_scene.get(), fileName, errorMessage);
}

bool ScriptSceneDocument::writeScene(TSceneKit* scene, const QString& fileName,
                                     QString* errorMessage)
{
    if (QFileInfo(fileName).suffix().compare(QStringLiteral("tnhpp"), Qt::CaseInsensitive) != 0)
        return sceneDocumentFail(errorMessage, "Only .tnhpp scene files are supported by tn.saveScene.");
    return SceneLoader::writeFile(fileName, scene, false, true, errorMessage);
}
