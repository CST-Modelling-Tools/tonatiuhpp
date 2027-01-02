#pragma once

#include <QMainWindow>
#include <QByteArray>
#include <QMap>
#include <QList>
#include <memory>
#include <QVariant>
#include <QJSValue>

#include <cstdint>
#include <optional>

class QItemSelectionModel;
class QSplitter;
class CustomSplashScreen;

#include <Inventor/SbVec3f.h>
#include <Inventor/SoPath.h>

class Document;
class GraphicRoot;
class GraphicView;
class IfwUpdateService;
class InstanceNode;
class PhotonsAbstract;
class PluginManager;
class QDir;
class QUndoStack;
class QUndoView;
class Random;
class SoDragger;
class SoSelection;
class SoSeparator;
class SoTransform;
class ComponentFactory;
class SunAperture;
class MaterialFactory;
class PhotonsBuffer;
class PhotonToMemory;
class ShapeFactory;
class SunShape;
class TrackerFactory;
class AirTransmission;
class SoCamera;
class SoGroup;
class SceneTreeModel;
struct PhotonsSettings;
class ProfileFactory;
class UndoView;
class NodeObject;
class TFactory;
class SoBaseKit;
class TNode;
class QTreeWidgetItem;
class TSceneKit;
class SurfacePowerDialog;
struct SimulationConfig;
class SoNode;
struct ScriptPhotonExportChange;
struct ScriptPhotonExportState;
struct ScriptRunRequest;
struct ScriptFluxAnalysisRequest;

namespace Ui {
class MainWindow;
}

// Short-lived view of the current GUI document; never retained while the
// scene is editable. The caller must not keep these pointers across events.
struct SurfacePowerSceneContext
{
    TSceneKit* scene = nullptr;
    InstanceNode* layoutRoot = nullptr;
    QString sceneFile;
    bool modified = false;
};

class MainWindow;
double findInterception(QString surface, uint rays, MainWindow* mw);

class MainWindow: public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QString tonatiuhFile = "", CustomSplashScreen* splash = 0, QWidget* parent = 0, Qt::WindowFlags flags = Qt::WindowFlags());
    ~MainWindow();

    PluginManager* getPlugins() {return m_pluginManager;}
    TSceneKit* getSceneKit();
    SurfacePowerSceneContext surfacePowerSceneContext() const;
    QList<InstanceNode*> surfacePowerSelection() const;
    // Phase 3B2A adapter: update historical GUI exporter state only after a
    // validated domain option request. No exporter or trace is started here.
    bool scriptHasPhotonExportSettings() const { return m_photonsSettings != nullptr; }
    // Widget-free tn.Run() gets only effective policy inputs from this adapter.
    // Interactive MainWindow::Run() remains the GUI's own presentation route.
    ScriptPhotonExportState scriptPhotonExportSnapshot() const;
    uint scriptRunEffectiveRays() const { return static_cast<uint>(m_raysNumber); }
    int scriptRunEffectiveGridWidth() const { return m_raysGridWidth; }
    int scriptRunEffectiveGridHeight() const { return m_raysGridHeight; }
    std::uint64_t scriptRunMasterSeed() const;
    // Historical GUI-only C++ compatibility path; scripts use the shared runner.
    bool runScriptFluxAnalysisFromFacade(const ScriptFluxAnalysisRequest& request,
                                             QString* error);
    bool applyScriptPhotonExportChange(const ScriptPhotonExportChange& change,
                                       QString* error);
    // Script field edit presentation adapter: retain historical undo lifecycle.
    bool setScriptFieldValue(SoNode* node, const QString& field,
                             const QString& value, QString* error);
    // Scientific input policy for the shared scripted-interception service.
    SimulationConfig scriptInterceptionConfiguration(ulong rays) const;
    // Legacy seven-argument GUI flux JS seed: automatic time-millisecond
    // policy, independent of the optional fixed GUI Run seed.
    std::uint64_t scriptFluxLegacySeed() const;
    // GUI presentation side effect only. Does not supply scientific power.
    bool displayScriptInterceptionRays(const QString& surface, uint rays,
                                       std::uint64_t seed, QString* error);
    // Preserve GUI scene selection, undo and model refresh for script insertion.
    bool insertScriptNode(SoNode* node);
    // Load through the existing GUI document/tree lifecycle without file dialogs.
    bool loadSceneForScript(const QString& fileName, QString* errorMessage);
    void openFileScript(QString fileName);

    void StartManipulation(SoDragger* dragger);
    void FinishManipulation();

    //    void ExecuteScriptFile(QString fileName); // del?
friend double findInterception(QString surface, uint rays, MainWindow *mw);

public slots:
    void fileNew();
    void Clear();
    void fileOpen(QString fileName);
    bool fileSave();
    void fileSaveAs(QString fileName);

    void Copy();
    void Copy(QString url);
    void Cut();
    void Cut(QString url);
    void Delete();
    void Delete(QString url);
    void Paste(QString url, QString pasteType = "Shared");
    void PasteCopy();
    void PasteLink();

    void InsertNode();
    void InsertShape();
    void InsertTracker();
    void InsertArray();
    void nodeExport(QString fileName = "");
    void nodeImport(QString fileName = "");

    void InsertShapeSurface(QString shapeType, int numberOfParameters, QVector<QVariant> parametersList);
    void CreateComponentNode(QString componentType, QString nodeName, int numberofParameters, QVector<QVariant> parametersList);
    void InsertScene(QJSValue v);
    QJSValue getScene();

    QJSValue FindInterception(QJSValue surface, QJSValue rays,  QJSValue show = false);
    void Screenshot(QJSValue filename);

//    QJSValue getSceneKit()
    Q_INVOKABLE QJSValue print(QString text);
    Q_INVOKABLE QJSValue printTimed(QString text);
    QJSValue render();

    void Select(QString url);
    void SetName(QString name);
    void SetValue(QString url, QString parameter, QString value);

    void ChangeSunPosition(double azimuth, double elevation);
    void ChangeSunPosition(int year, int month, int day, double hours, double minutes, double seconds, double latitude, double longitude);

    void Run();
    void RunFluxAnalysis(QString nodeURL, QString surfaceSide, uint nOfRays, int heightDivisions, int widthDivisions, QString fileName, bool saveCoords);
    void SetExportAllPhotonMap();
    void SetExportCoordinates(bool enabled, bool global);
    void SetExportIntersectionSurface(bool enabled);
    void SetExportIntersectionSurfaceSide(bool enabled);
    void SetExportPhotonMapType(QString name);
    void SetExportPreviousNextPhotonID(bool enabled);
    void SetExportTypeParameterValue(QString parameterName, QString value);
    void AddExportSurfaceURL(QString nodeURL);
    void SetRaysNumber(uint rays) {m_raysNumber = rays;}
    void SetRaysScreen(uint rays) {m_raysScreen = rays;}
    void SetRaysGrid(int width, int height);
    void SetPhotonBufferSize(uint size);
    void SetPhotonBufferAppend(bool on);

private slots:
    void fileOpen();
    void fileOpenRecent();
    void showOpenRecent();
    void fileReopen();
    bool fileSaveAs();

    void ChangeNodeName(const QModelIndex& index, const QString& name);
    void ChangeSelection(const QModelIndex& index);
    void CreateComponent(ComponentFactory* factory);

//    void InsertShapeSurface(TFactory* f);
    void InsertShapeSurface(ShapeFactory* factory, int numberOfParameters, QVector<QVariant> parametersList);

    void onNodeDragAndDrop(const QModelIndex& indexParent, const QModelIndex& index, bool isMove = true);

    void onUndoStack();

    void RunCompleteRayTracer();
    void RunFluxAnalysisDialog();
    void RunSurfacePowerDialog();

    void SelectionFinish(SoSelection* selection);
    void onScenePicked(const SoPath* path, bool toggle);
    void refreshSceneSelection();
    void onInteractiveFieldTextModified(SoNode* node, QString field, QString value);
    void onInteractiveFieldNodeModified(SoNode* node, QString field, SoNode* value);

    void setFieldText(SoNode* node, QString field, QString value);
    void setFieldNode(SoNode* node, QString field, SoNode* value);

    void ShowMenu(const QModelIndex& index);

    void onAbort(QString error);
    void showWarning(QString message);
    void showInStatusBar(QString message, int time = 2000);

    // manipulators actions
    void SoTransform_to_SoCenterballManip(); // move to view
    void SoTransform_to_SoJackManip();
    void SoTransform_to_SoHandleBoxManip();
    void SoTransform_to_SoTabBoxManip();
    void SoTransform_to_SoTrackballManip();
    void SoTransform_to_SoTransformBoxManip();
    void SoTransform_to_SoTransformerManip();
    void SoManip_to_SoTransform();

    // view actions
    void on_actionQuadView_toggled();
    void on_actionRunScript_triggered();

    // help actions
    void on_actionHelpDocumentation_triggered();
    void on_actionHelpExamples_triggered();
    void on_actionHelpScripts_triggered();
    void on_actionHelpAbout_triggered();

//    void on_actionViewAxes_toggled();

    void treeWorldClicked(QTreeWidgetItem* item, int column); // temporary
    void treeWorldDoubleClicked(QTreeWidgetItem* item, int column);
    void tabChanged(int);

    void on_actionSunPosition_triggered();

    void on_action_Updates_triggered();
    void onUpdateStatusChanged();

signals:
    void Abort(QString error);

protected:
    void closeEvent(QCloseEvent* event);
//    void mousePressEvent(QMouseEvent* e);

private:   
    void ChangeModelScene();
    PhotonsAbstract* CreatePhotonMapExport() const;
    bool ResetPhotonExporter();

    bool fileSave(const QString& fileName);
    void SetCurrentFile(const QString& filePath);
    bool OkToContinue();
    bool openFileProject(const QString& fileName);
    void setDocumentModified(bool value);

    bool Delete(QModelIndex index);
    bool Paste(QModelIndex index, bool isShared);

    bool ReadyForRaytracing(InstanceNode*& instanceLayout, InstanceNode* instanceSun, AirTransmission*& air);

    void SetupDocument();
    void SetupViews();
    void SetupGraphicView();
    void SetupTreeView();
    void SetupTriggers();
    QModelIndex singleSelectedIndex() const;
    bool multipleSceneSelection() const;

    void readSettings();
    void writeSettings();
    void updateRecentFiles();

    void onSunDialog();
    void onAirDialog();
    void updateUpdatesAction();

    void ShowRaysIn3DView();
    void UpdateLightSize();
    // Defined only in the opt-in renderer experiment build.
    bool liveSnapshotMayPublish() const;
    void applyScenePick(const QModelIndex& index,bool toggle);

private:
    Ui::MainWindow* ui;
    PluginManager* m_pluginManager;
    IfwUpdateService* m_updateService;

    QString m_fileName;
    static const int m_filesRecentMax = 8;
    QStringList m_filesRecent;

    QUndoStack* m_undoStack;
    UndoView* m_undoView;

    Document* m_document;
    GraphicRoot* m_graphicsRoot;
    SceneTreeModel* m_modelScene;
    QItemSelectionModel* m_modelSelection;
    SurfacePowerDialog* m_surfacePowerDialog = nullptr;
    bool m_syncingSelection = false;

    QString m_lastExportFileName;
    QString m_lastExportSurfaceUrl;
    bool m_lastExportInGlobal;

    SoNode* m_clipboardNodes;

    ulong m_raysNumber;
    ulong m_raysScreen;
    int m_raysGridWidth;
    int m_raysGridHeight;
    std::optional<std::uint64_t> m_fixedGuiMasterSeed;

    ulong m_raysTracedTotal;

    PhotonsBuffer* m_photonsBuffer;
    // MainWindow owns the exporter; PhotonsBuffer only borrows it.
    std::unique_ptr<PhotonsAbstract> m_guiPhotonExporter;
    ulong m_photonBufferSize;
    bool m_photonBufferAppend;
    bool m_scriptRunLastAccepted = false; // Result of last GUI Run, not a new backend.
    // Per-window checkpoint: an append is permitted only after a completed
    // File export and only when every output file still matches its hash.
    QMap<QString, QByteArray> m_guiFileExportDigests;
    QString m_guiFileExportDirectory;
    QString m_guiFileExportBasename;
    bool m_guiFileExportCheckpointValid = false;
    PhotonsSettings* m_photonsSettings;

    QVector<GraphicView*> m_graphicView;
    int m_focusView;
    bool m_saveCoordinates;
    bool m_saveSide;

    // QWidget interface
protected:
    void dragEnterEvent(QDragEnterEvent* event);
    void dropEvent(QDropEvent* event);
};
