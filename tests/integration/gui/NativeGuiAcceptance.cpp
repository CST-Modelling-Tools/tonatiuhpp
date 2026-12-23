// M5: real Qt-widget presenter acceptance. Compiled into the GUI only while
// BUILD_TESTING is true, and inert without an explicit test-mode environment.
// No changes to the scientific kernel, plugins, ray propagation or RNG.
#include "NativeGuiAcceptance.h"
#include "NativeSceneUndoRegression.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <utility>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QMessageBox>
#include <QMenu>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QKeyEvent>
#include <QWindow>
#include <QUndoStack>
#include <QTabWidget>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QScreen>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QtTest/QTest>
#include <QTableWidget>
#include <QTableView>
#include <QStringList>
#include <QMetaType>
#include "run/SurfacePowerResultsModel.h"
#include <QTreeView>
#include <QItemSelectionModel>
#include <QSet>
#include <Inventor/actions/SoSearchAction.h>
#include <Inventor/actions/SoGLRenderAction.h>
#include <Inventor/elements/SoCacheElement.h>
#include <Inventor/nodes/SoCallback.h>
#include <Inventor/nodes/SoSeparator.h>
#include <Inventor/nodes/SoSelection.h>
#include <Inventor/SoPath.h>
#include <Inventor/nodes/SoCamera.h>
#include <Inventor/nodes/SoPerspectiveCamera.h>
#include <Inventor/nodes/SoOrthographicCamera.h>
#include "kernel/scene/TCameraKit.h"
#include "view/SkyNode3D.h"
#include "tree/SceneTreeModel.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/scene/TSceneKit.h"
#include "view/GraphicRoot.h"
#include "view/GraphicView.h"
#include <QWidget>
#ifdef TONATIUHPP_GUI_BENCHMARK
#include <Inventor/SbViewportRegion.h>
#include <Inventor/annex/FXViz/nodes/SoShadowGroup.h>
#include <Inventor/nodes/SoDrawStyle.h>
#include "view/GraphicsRenderDiagnostics.h"
#include "GraphicsInstancingProbe.h"
#endif

#include "main/MainWindow.h"
#include "libraries/QCustomPlot/qcustomplot.h"

namespace {

// Test-only observation of real GL traversal. Attach to the presentation
// root, not the authored layout or the selectable subtree.
class SelectionRenderProbe final
{
public:
    explicit SelectionRenderProbe(GraphicRoot* graphics)
        : m_root(graphics->getRoot()), m_selection(graphics->getSelection()),
          m_callback(new SoCallback)
    {
        m_root->ref();
        m_callback->setCallback(observe, this);
        m_root->addChild(m_callback);
    }

    ~SelectionRenderProbe()
    {
        m_root->removeChild(m_callback);
        m_root->unref();
    }

    SelectionRenderProbe(const SelectionRenderProbe&) = delete;
    SelectionRenderProbe& operator=(const SelectionRenderProbe&) = delete;

    int traversals = 0;
    int lastHighlightCount = -1;
#ifdef TONATIUHPP_GUI_BENCHMARK
    SbVec2s viewportPixels = SbVec2s(0, 0);
#endif

private:
    static void observe(void* data, SoAction* action)
    {
        if (!action->isOfType(SoGLRenderAction::getClassTypeId()))
            return;
        // A cached traversal can bypass the callback. Invalidate only the
        // cache containing this test probe; leave the production renderer alone.
        SoCacheElement::invalidate(action->getState());
        auto* probe = static_cast<SelectionRenderProbe*>(data);
        ++probe->traversals;
        probe->lastHighlightCount = probe->m_selection->getNumSelected();
#ifdef TONATIUHPP_GUI_BENCHMARK
        probe->viewportPixels = static_cast<SoGLRenderAction*>(action)
            ->getViewportRegion().getViewportSizePixels();
#endif
    }

    SoSeparator* m_root;
    SoSelection* m_selection;
    SoCallback* m_callback;
};

class InteractiveAcceptance final
{
public:
    explicit InteractiveAcceptance(MainWindow* window, QString mode, QString report,
                                   QString outputDir, QString scriptFile)
        : m_main(window), m_mode(std::move(mode)), m_report(std::move(report)),
          m_outputDir(std::move(outputDir)), m_scriptFile(std::move(scriptFile))
    {
        m_stageClock.start();
        m_data.insert("schema", "tonatiuhpp.native-gui-acceptance.v1");
        m_data.insert("mode", m_mode);
        m_data.insert("status", "RUNNING");
        m_data.insert("gui_backend", "QApplication/MainWindow/actual Qt dialogs");
        writeReport();
    }

    void start()
    {
        // Deliberately bounded; fail rather than leaving a modal test running
        // indefinitely. The caller can inspect the preserved report.
        int watchdogMs = m_mode == "surface-power-large-selection" ? 110000 : 120000;
#ifdef Q_OS_MACOS
        // Hosted Cocoa spent ~97 s just constructing the large scene.
        // Keep this test bounded, but leave time for all native gestures.
        if (m_mode == "surface-power-large-selection")
            watchdogMs = 585000; // 15 s before the Python process deadline.
#endif
#ifdef TONATIUHPP_GUI_BENCHMARK
        // The external runner enforces the configurable process timeout,
        // including synchronous scene creation and GL rendering.
        if (m_mode == "graphics-benchmark") watchdogMs = 0;
#endif
        m_data.insert("watchdog_ms", watchdogMs);
        if (watchdogMs > 0) QTimer::singleShot(watchdogMs, [this] {
            if (!m_finished) fail("Timed out while exercising real GUI widgets");
        });
        if (!m_main || !m_main->isVisible()) {
            fail("MainWindow not visible after GUI initialization");
            return;
        }
        // The real GUI and all test modes must use the disposable settings
        // directory, never the maintainer's native registry/preferences.
        QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
        const QString settingsDir = qEnvironmentVariable("TONATIUHPP_NATIVE_GUI_SETTINGS_DIR");
        const QString expectedSettings = QDir(settingsDir).absoluteFilePath("Tonatiuh/Cyprus.ini");
        const QString actualSettings = QFileInfo(settings.fileName()).absoluteFilePath();
        m_data.insert("settings_file", actualSettings);
        if (settingsDir.isEmpty() || settings.format() != QSettings::IniFormat ||
            QDir::cleanPath(actualSettings) != QDir::cleanPath(expectedSettings)) {
            fail("Native GUI settings are not isolated in the acceptance directory");
            return;
        }
        m_data.insert("isolated_settings_verified", true);
#ifdef TONATIUHPP_GUI_BENCHMARK
        if (m_mode == "graphics-benchmark") {
            m_main->showNormal();
            m_main->resize(1200, 700);
            QTimer::singleShot(250, [this] { runEditorScript(); });
            return;
        }
#endif
        if (m_mode == "window-placement") {
            verifyWindowPlacement();
        } else if (m_mode == "interactive-file") {
            runRayDialog(true, 0, [this] { verifyInteractiveFile(); });
        } else if (m_mode == "seeded-interception") {
            runRayDialog(false, 0, [this] { runEditorScript(); });
        } else if (m_mode == "scene-undo-redo") {
            // Execute the full Fresnel scene script in the real Qt editor.
            runEditorScript();
        } else if (m_mode == "interactive-surface-power" || m_mode == "surface-power-reopen") {
            runSurfacePowerDialog();
        } else if (m_mode == "surface-power-modified") {
            // Double every cylinder dimension in the open GUI document,
            // without altering the startup scene file.
            m_main->SetValue("//Node", "scale", "0.4 0.4 0.4");
            runSurfacePowerDialog();
        } else if (m_mode == "surface-power-live" || m_mode == "surface-power-large-selection" ||
                   m_mode == "surface-power-3d-selection") {
            // The real Script Editor replaces the startup scene with an
            // unsaved absorber. No scene save or file-backed trace is used.
            runEditorScript([this] { runSurfacePowerDialog(); });
        } else if (m_mode == "interactive-flux") {
            // A one-ray no-export GUI Run configures the same seed used later
            // by the *actual* interactive Flux Analysis QDialog.
            runRayDialog(false, 123456789, [this] {
                runEditorScript([this] { runFluxDialog(); });
            });
        } else {
            fail("Unknown test-only GUI acceptance mode");
        }
    }

private:
    bool verifyCameraContract()
    {
        auto* graphics = m_main->getSceneKit()->m_graphicRoot;
        auto* view = m_main->findChild<GraphicView*>();
        auto* kit = graphics ? graphics->getCameraKit() : nullptr;
        if (!view || !kit || !view->getCamera()) return false;
        const SbVec3f savedPosition = kit->position.getValue();
        const SbVec2f savedRotation = kit->rotation.getValue();
        const double savedAngle = kit->angle.getValue();
        const double savedHeight = kit->orthographicHeight.getValue();
        const bool savedPerspective = kit->perspective.getValue();
        const double radians = std::acos(-1.)/180.;
        const auto skyMatches = [graphics, view, radians](double angle) {
            const auto* sky = graphics->getSkyNode()->skyCamera();
            const auto* camera = view->getCamera();
            if (!sky || !camera) return false;
            SbVec3f skyForward, sceneForward;
            sky->orientation.getValue().multVec(SbVec3f(0, 0, -1), skyForward);
            camera->orientation.getValue().multVec(SbVec3f(0, 0, -1), sceneForward);
            return (skyForward - sceneForward).length() < 1.e-5f &&
                sky->position.getValue() == SbVec3f(0, 0, 0) &&
                sky->nearDistance.getValue() > 0.f &&
                sky->farDistance.getValue() > 500.f &&
                std::abs(sky->heightAngle.getValue() - angle*radians) < 1.e-5;
        };
        // Direct authored edits, without navigating through an intermediate
        // camera location or waiting for the ordinary viewer sensor queue.
        kit->perspective = TRUE;
        kit->angle = 42.;
        kit->position.setValue(0., -1800., 0.);
        kit->rotation.setValue(0., 0.);
        auto* perspectiveCamera = dynamic_cast<SoPerspectiveCamera*>(view->getCamera());
        SbVec3f forward(0, 0, 0);
        if (perspectiveCamera)
            perspectiveCamera->orientation.getValue().multVec(SbVec3f(0, 0, -1), forward);
        const bool north = perspectiveCamera &&
            perspectiveCamera->position.getValue() == SbVec3f(0, -1800, 0) &&
            (forward - SbVec3f(0, 1, 0)).length() < 1.e-5f &&
            std::abs(perspectiveCamera->heightAngle.getValue() - 42.*radians) < 1.e-5 &&
            skyMatches(42.);
        view->render();
        // Exercise the resize handler without altering main-window geometry
        // used by the independent window-placement test.
        const QSize originalSize = view->size();
        const QSize changedSize = originalSize + QSize(40, 30);
        QResizeEvent enlarged(changedSize, originalSize);
        QCoreApplication::sendEvent(view, &enlarged);
        const bool resized = perspectiveCamera &&
            std::abs(perspectiveCamera->heightAngle.getValue() - 42.*radians) < 1.e-5 &&
            skyMatches(42.);
        QResizeEvent restored(originalSize, changedSize);
        QCoreApplication::sendEvent(view, &restored);
        kit->position.setValue(100., -1800., 50.);
        kit->rotation.setValue(35., -12.);
        const bool moved = skyMatches(42.);
        kit->position.setValue(0., -1800., 0.);
        kit->rotation.setValue(0., 0.);
        const bool returned = skyMatches(42.);
        kit->orthographicHeight = 4000.;
        kit->perspective = FALSE;
        auto* orthographicCamera = dynamic_cast<SoOrthographicCamera*>(view->getCamera());
        const bool parallel = orthographicCamera &&
            orthographicCamera->position.getValue() == SbVec3f(0, -1800, 0) &&
            std::abs(orthographicCamera->height.getValue() - 4000.) < 1.e-5 &&
            skyMatches(42.);
        view->render();
        kit->orthographicHeight = -1.;
        kit->angle = 0.;
        const bool invalidNormalized = orthographicCamera &&
            kit->orthographicHeight.getValue() == 1000. &&
            kit->angle.getValue() == 30. &&
            orthographicCamera->height.getValue() == 1000.f && skyMatches(30.);
        kit->angle = 42.;
        kit->perspective = TRUE;
        perspectiveCamera = dynamic_cast<SoPerspectiveCamera*>(view->getCamera());
        const bool back = perspectiveCamera &&
            perspectiveCamera->position.getValue() == SbVec3f(0, -1800, 0) &&
            std::abs(perspectiveCamera->heightAngle.getValue() - 42.*radians) < 1.e-5 &&
            skyMatches(42.);
        // Restore scene camera fields before exercising normal close.
        kit->position = savedPosition;
        kit->rotation = savedRotation;
        kit->angle = savedAngle;
        kit->orthographicHeight = savedHeight;
        kit->perspective = savedPerspective;
        m_data.insert("camera_direct_north_verified", north);
        m_data.insert("sky_camera_verified", north && moved && returned);
        m_data.insert("camera_projection_verified", parallel && back && resized);
        m_data.insert("camera_invalid_parameters_verified", invalidNormalized);
        return north && moved && returned && parallel && back && resized && invalidNormalized;
    }

    void verifyWindowPlacement()
    {
        QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
        const QRect input = settings.value("windowGeometry").toRect();
        const bool maximize = settings.value("windowMaximized").toBool();
        const QRect frame = m_main->frameGeometry();
        const QRect normal = m_main->normalGeometry();
        bool reachable = false;
        bool normalReachable = false;
        bool inputReachable = false;
        for (QScreen* screen : QGuiApplication::screens()) {
            const QRect work = screen->availableGeometry();
            // The top center must be accessible even if a small display
            // cannot accommodate the window's minimum layout size.
            reachable |= work.contains(QPoint(frame.center().x(),
                                               frame.top() + qMin(16, frame.height() - 1)));
            normalReachable |= work.contains(normal.topLeft());
            inputReachable |= work.intersects(input);
        }
        const bool reopen = qEnvironmentVariable("TONATIUHPP_TEST_WINDOW_REOPEN") == "1";
        const auto rectJson = [](const QRect& rect) {
            return QJsonObject{{"x", rect.x()}, {"y", rect.y()},
                               {"width", rect.width()}, {"height", rect.height()}};
        };
        QJsonArray screens;
        for (QScreen* screen : QGuiApplication::screens()) {
            screens.append(QJsonObject{{"name", screen->name()},
                                       {"work_area", rectJson(screen->availableGeometry())}});
        }
        m_data.insert("startup_geometry", QJsonObject{
            {"saved", rectJson(input)}, {"frame", rectJson(frame)},
            {"normal", rectJson(normal)}, {"screens", screens},
            {"input_reachable", inputReachable}, {"frame_reachable", reachable},
            {"normal_reachable", normalReachable}, {"expected_maximized", maximize},
            {"actual_maximized", m_main->isMaximized()}, {"minimized", m_main->isMinimized()},
            {"reopen", reopen}});
        if (!reopen && input != QRect(900000, 900000, 800, 600)) {
            fail("Off-screen startup fixture was not read from the isolated settings");
            return;
        }
        if (!input.isValid() || inputReachable != reopen ||
            m_main->isMaximized() != maximize || m_main->isMinimized() ||
            !reachable || !normal.isValid() || !normalReachable) {
            fail("Startup window did not recover to a reachable display with the requested state");
            return;
        }
        if (reopen && normal.topLeft() != input.topLeft()) {
            fail("A valid saved window position was not preserved on reopening");
            return;
        }
        if (!verifyCameraContract()) {
            fail("Camera contract: heading, sky alignment or projection parameters failed");
            return;
        }
        // Exercise the real close path, including settings persistence.
        if (!m_main->close()) {
            fail("Main window did not close normally");
            return;
        }
        settings.sync();
        const QRect persistedNormal = settings.value("windowGeometry").toRect();
        const bool persistedMaximized = settings.value("windowMaximized").toBool();
        m_data.insert("persisted_geometry", rectJson(persistedNormal));
        m_data.insert("persisted_maximized", persistedMaximized);
        if (settings.status() != QSettings::NoError || persistedNormal != normal ||
            persistedMaximized != maximize) {
            fail("Closing did not persist the normal geometry and maximized preference");
            return;
        }
        m_data.insert("window_placement_verified", true);
        m_data.insert("maximized", maximize);
        m_data.insert("reopened_valid_position", reopen);
        pass("Reachable startup window and normal geometry persistence verified");
    }

    template<class T>
    T* required(QWidget* parent, const char* objectName)
    {
        T* child = parent ? parent->findChild<T*>(objectName) : nullptr;
        if (!child) fail(QString("Missing real Qt widget: %1").arg(objectName));
        return child;
    }

    void writeReport()
    {
        QSaveFile output(m_report);
        if (!output.open(QIODevice::WriteOnly)) return;
        const QByteArray json = QJsonDocument(m_data).toJson(QJsonDocument::Indented);
        if (output.write(json) != json.size() || !output.commit()) {
            qWarning("Native GUI acceptance could not write its report");
        }
    }

    // Keep progress evidence even if the Python driver has to terminate a
    // stalled large-scene process before finish() can write its final report.
    void largeCheckpoint(const QString& stage)
    {
        if ((m_mode != "surface-power-large-selection" && m_mode != "surface-power-3d-selection") || m_finished) return;
        const qint64 elapsed = m_stageClock.elapsed();
        m_stageHistory.append(QJsonObject{{"stage", stage}, {"elapsed_ms", elapsed}});
        m_data.insert("stage", stage);
        m_data.insert("elapsed_ms", elapsed);
        m_data.insert("stage_history", m_stageHistory);
        writeReport();
    }

    void finish(const QString& state, const QString& message, int exitCode)
    {
        if (m_finished) return;
        m_finished = true;
        m_data.insert("status", state);
        m_data.insert("message", message);
        writeReport();
        fprintf(exitCode == 0 ? stdout : stderr, "Native GUI %s: %s\n",
                state.toUtf8().constData(), message.toUtf8().constData());
        fflush(exitCode == 0 ? stdout : stderr);
        QTimer::singleShot(0, [exitCode] { QCoreApplication::exit(exitCode); });
    }

    void fail(const QString& why) { finish("FAIL", why, 3); }
    void pass(const QString& what) { finish("PASS", what, 0); }

    QDialog* modal(const QString& expected, int tries)
    {
        if (m_finished) return nullptr;
        auto* current = QApplication::activeModalWidget();
        if (auto* warning = qobject_cast<QMessageBox*>(current)) {
            fail(QString("GUI displayed unexpected QMessageBox: %1").arg(warning->text()));
            warning->reject();
            return nullptr;
        }
        if (current && current->objectName() == expected)
            return qobject_cast<QDialog*>(current);
        if (tries >= 75)
            fail(QString("Actual GUI modal '%1' not visible").arg(expected));
        return nullptr;
    }

    void runRayDialog(bool exportFile, unsigned seed, std::function<void()> done)
    {
        if (m_finished || !m_main) return;
        m_afterRay = std::move(done);
        m_rayExport = exportFile;
        m_seed = seed;
        m_rayDialogConfigured = false;
        QAction* action = m_main->findChild<QAction*>("actionRun");
        if (!action) { fail("Real GUI Ray Tracing QAction unavailable"); return; }
        QTimer::singleShot(100, [this] { configureRayDialog(0); });
        action->trigger(); // Enters actual RayTracingDialog::exec and GUI Run().
        if (m_finished) return;
        if (!m_rayDialogConfigured) {
            fail("Ray Tracing dialog did not accept the test inputs");
            return;
        }
        if (m_afterRay) m_afterRay();
    }

    void configureRayDialog(int tries)
    {
        if (m_finished) return;
        QDialog* dialog = modal("RayTracingDialog", tries);
        if (!dialog) {
            if (!m_finished) QTimer::singleShot(100, [this, tries] { configureRayDialog(tries + 1); });
            return;
        }
        auto* rays = required<QSpinBox>(dialog, "raysNumberSpin");
        auto* gridW = required<QSpinBox>(dialog, "raysPlaneWidthSpin");
        auto* gridH = required<QSpinBox>(dialog, "raysPlaneHeightSpin");
        auto* checkSeed = required<QCheckBox>(dialog, "fixedSeedCheck");
        auto* editSeed = required<QLineEdit>(dialog, "fixedSeedEdit");
        auto* exportType = required<QComboBox>(dialog, "storeTypeCombo");
        auto* buttons = required<QDialogButtonBox>(dialog, "buttonBox");
        if (m_finished) return;
        rays->setValue(m_rayExport ? 2048 : 1);
        gridW->setValue(m_rayExport ? 200 : (m_mode == "interactive-flux" ? 64 : 200));
        gridH->setValue(m_rayExport ? 200 : (m_mode == "interactive-flux" ? 48 : 200));
        checkSeed->setChecked(true);
        editSeed->setText(QString::number(m_seed));
        const int selected = exportType->findText(m_rayExport ? "File" : "No export");
        if (selected < 0) {
            fail("Real GUI plugin factory missing File or No export entry");
            return;
        }
        exportType->setCurrentIndex(selected);

        if (m_rayExport) {
            auto* directory = required<QLineEdit>(dialog, "directoryEdit");
            auto* file = required<QLineEdit>(dialog, "fileEdit");
            auto* segmented = required<QCheckBox>(dialog, "photonsCheck");
            auto* coords = required<QCheckBox>(dialog, "saveCoordinatesCheck");
            auto* global = required<QAbstractButton>(dialog, "saveGlobalRadio");
            auto* surface = required<QCheckBox>(dialog, "saveSurfaceCheck");
            auto* side = required<QCheckBox>(dialog, "saveSideCheck");
            auto* photonIds = required<QCheckBox>(dialog, "savePhotonsCheck");
            auto* all = required<QAbstractButton>(dialog, "surfaceAllRadio");
            auto* append = required<QAbstractButton>(dialog, "photonBufferAppendRadio");
            if (m_finished) return;
            directory->setText(m_outputDir);
            file->setText("PhotonMap");
            segmented->setChecked(false); // Established unsegmented output.
            coords->setChecked(true);
            global->setChecked(true);
            surface->setChecked(true);
            side->setChecked(true);
            photonIds->setChecked(false);
            all->setChecked(true);
            append->setChecked(false);
            if (!QFileInfo(m_outputDir).isDir()) {
                fail("The disposable File-export output directory does not exist");
                return;
            }
            m_data.insert("export_dir", m_outputDir);
        }
        if (m_finished) return;
        auto* ok = buttons->button(QDialogButtonBox::Ok);
        if (!ok || !ok->isEnabled()) { fail("Real GUI Ray Tracing OK disabled"); return; }
        m_rayDialogConfigured = true;
        m_data.insert("ray_dialog_accepted", true);
        m_data.insert("fixed_seed", static_cast<qint64>(m_seed));
        writeReport();
        ok->click(); // Full GUI Run follows after this dialog exits.
    }

    void verifyInteractiveFile()
    {
        if (m_finished) return;
        const QFileInfo data(m_outputDir + "/PhotonMap.dat");
        const QFileInfo parameters(m_outputDir + "/PhotonMap_parameters.txt");
        if (!data.isFile() || !parameters.isFile() || data.size() < 48 || parameters.size() <= 0) {
            fail("Interactive GUI File exporter did not produce valid nonempty output files");
            return;
        }
        m_data.insert("photon_bytes", static_cast<qint64>(data.size()));
        m_data.insert("parameters_bytes", static_cast<qint64>(parameters.size()));
        m_data.insert("photon_records", static_cast<qint64>(data.size() / 48));
        pass("Actual RayTracingDialog configured File plugin and completed bounded GUI export");
    }

    void runEditorScript(std::function<void()> after = {})
    {
        if (m_finished || !m_main) return;
        if (m_scriptFile.isEmpty() || !QFileInfo::exists(m_scriptFile)) {
            fail("Original bounded script fixture missing from disposable folder");
            return;
        }
        m_main->openFileScript(m_scriptFile); // Actual native GUI Script Editor.
        QWidget* editor = nullptr;
        for (QWidget* candidate : QApplication::topLevelWidgets()) {
            if (candidate && candidate->isVisible() &&
                candidate->inherits("ScriptWindow") &&
                candidate->windowTitle().contains(QFileInfo(m_scriptFile).fileName())) {
                editor = candidate;
                break;
            }
        }
        if (!editor) { fail("Actual GUI Script Editor window not visible"); return; }
        QAction* run = editor->findChild<QAction*>("actionRunScript");
        if (!run) { fail("Actual GUI Script Editor Run action missing"); return; }
        largeCheckpoint("executing actual Script Editor fixture");
#ifdef TONATIUHPP_GUI_BENCHMARK
        QElapsedTimer construction;
        if (m_mode == "graphics-benchmark") {
            m_data.insert("stage", "constructing scripted field");
            writeReport();
            construction.start();
        }
#endif
        run->trigger(); // ScriptWindow::runScript(), not headless evaluation.
        if (m_finished) return;
#ifdef TONATIUHPP_GUI_BENCHMARK
        if (m_mode == "graphics-benchmark") {
            m_data.insert("script_execution_ns", construction.nsecsElapsed());
            const auto* log = editor->findChild<QPlainTextEdit*>("logWidget");
            if (!log || !log->toPlainText().contains("GRAPHICS BENCHMARK FIXTURE PASS")) {
                fail("Graphics benchmark script did not complete"); return;
            }
            editor->close();
            m_main->raise();
            m_main->activateWindow();
            QTimer::singleShot(250, [this] { runGraphicsBenchmark(); });
            return;
        }
#endif
        if (m_mode == "scene-undo-redo") {
            editor->close();
            QJsonObject regression;
            QString failureReason;
            if (!runNativeSceneUndoRegression(m_main.data(), &regression, &failureReason)) {
                fail(QString("Fresnel GUI Undo/Redo failed: %1").arg(failureReason));
                return;
            }
            m_data.insert("scene_undo", regression);
            pass("Actual Fresnel Script Editor and GUI Undo/Redo passed 3 complete cycles");
            return;
        }
        if (m_mode == "surface-power-live" || m_mode == "surface-power-large-selection" ||
                   m_mode == "surface-power-3d-selection") {
            if (m_mode == "surface-power-live") {
                const auto* log = editor->findChild<QPlainTextEdit*>("logWidget");
                if (!log || !log->toPlainText().contains("ISPA SCRIPT PASS") ||
                    !QFileInfo::exists(QFileInfo(m_scriptFile).absolutePath() + "/script-ispa-result/surface-power.json")) {
                    fail("Script Editor did not finish ISPA assertions and deliver the result");
                    return;
                }
            }
            largeCheckpoint("script completed; closing editor");
            editor->close();
            if (after) QTimer::singleShot(0, [after] { after(); });
            return;
        }
        const QString scriptDir = QFileInfo(m_scriptFile).absolutePath();
        if (m_mode == "seeded-interception") {
            if (!QFileInfo::exists(scriptDir + "/script_interception_result.csv")) {
                fail("Seed-zero GUI editor did not generate M3.3 interception CSV");
                return;
            }
            editor->close();
            pass("Actual GUI Script Editor ran original M3.3 interception with fixed master seed 0");
        } else {
            if (!QFileInfo::exists(scriptDir + "/script_flux_front.txt") ||
                !QFileInfo::exists(scriptDir + "/script_flux_back.txt")) {
                fail("GUI Editor failed fixed-seed front/back Flux script setup");
                return;
            }
            editor->close();
            if (after) QTimer::singleShot(0, [after] { after(); });
        }
    }

#ifdef TONATIUHPP_GUI_BENCHMARK
    void runGraphicsBenchmark()
    {
        bool countOk = false, framesOk = false;
        const int count = qEnvironmentVariableIntValue("TONATIUHPP_GRAPHICS_COUNT", &countOk);
        const int frames = qEnvironmentVariableIntValue("TONATIUHPP_GRAPHICS_FRAMES", &framesOk);
        const QString shadows = qEnvironmentVariable("TONATIUHPP_GRAPHICS_SHADOWS");
        auto* view = m_main->findChild<GraphicView*>("widgetView3D");
        auto* tree = m_main->findChild<QTreeView*>("sceneView");
        auto* model = tree ? qobject_cast<SceneTreeModel*>(tree->model()) : nullptr;
        auto* graphics = m_main->getSceneKit()->m_graphicRoot;
        if (!countOk || count < 1 || count > 100000 || !framesOk || frames < 8 ||
            frames > 1000 || (shadows != "on" && shadows != "off") ||
            !view || !model || !graphics || !graphics->getCameraKit()) {
            fail("Invalid graphics benchmark configuration"); return;
        }
        const QModelIndex field = model->indexFromUrl("//Node/GraphicsBenchmark/Field");
        if (!field.isValid() || model->rowCount(field) != count ||
            !model->indexFromUrl("//Node/GraphicsBenchmark/Field/H0/Shape").isValid() ||
            !model->indexFromUrl(QString("//Node/GraphicsBenchmark/Field/H%1/Shape").arg(count-1)).isValid()) {
            fail("Graphics benchmark scene occurrence verification failed"); return;
        }
        SoSearchAction search;
        search.setType(SoShadowGroup::getClassTypeId());
        search.setInterest(SoSearchAction::FIRST);
        search.apply(graphics->getRoot());
        if (!search.getPath()) {
            fail("Graphics benchmark shadow group missing"); return;
        }
        auto* shadowGroup = static_cast<SoShadowGroup*>(search.getPath()->getTail());
        shadowGroup->isActive = shadows == "on";
        auto* kit = graphics->getCameraKit();
        kit->perspective = TRUE;
        kit->angle = 45.;
        const double pi = std::acos(-1.);
        const double radius = std::max(30., 8.*std::ceil(std::sqrt(double(count)))*1.5);
        // Full orbit, looking at the centre, fixed field-relative altitude
        // and lens. Same positions for both shadow cases and every revision.
        const auto placeCamera = [&](int frame, bool away = false) {
            const double a = 2.*pi*frame/frames;
            kit->position.setValue(radius*std::sin(a), -radius*std::cos(a), .7*radius);
            kit->rotation.setValue((away ? 180. : 0.) - a*180./pi,
                                   (away ? 1. : -1.)*std::atan(.7)*180./pi);
        };
        m_data.insert("mirror_count", count);
        m_data.insert("shadows", shadows);
        m_data.insert("shadow_group_active", bool(shadowGroup->isActive.getValue()));
        m_data.insert("frames", frames);
        m_data.insert("orbit_radius_m", radius);
        m_data.insert("stage", "first explicit frame");
        writeReport();
        placeCamera(0);
        QElapsedTimer clock;
        clock.start();
        view->render();
        m_data.insert("first_explicit_frame_ns", clock.nsecsElapsed());
        // Untimed traversal check. Do not retain the cache-invalidating
        // acceptance probe while timing, and warm the real caches afterward.
        SbVec2s pixels(0, 0);
        {
            SelectionRenderProbe probe(graphics);
            view->render();
            if (probe.traversals == 0) {
                fail("Graphics benchmark did not reach actual GL traversal"); return;
            }
            pixels = probe.viewportPixels;
        }
        // GraphicView::getViewportRegion() currently returns a default
        // region. Read the actual render action instead, and independently
        // record the dimensions of the Qt native rendering surface.
        QObject* target = view->selectionInputTarget();
        auto* window = qobject_cast<QWindow*>(target);
        auto* widget = qobject_cast<QWidget*>(target);
        const QSize logicalSize = window ? window->size() : (widget ? widget->size() : QSize());
        const double dpr = window ? window->devicePixelRatio() :
            (widget ? widget->devicePixelRatioF() : 1.);
        m_data.insert("viewport_width_px", int(pixels[0]));
        m_data.insert("viewport_height_px", int(pixels[1]));
        m_data.insert("viewport_source", "SoGLRenderAction");
        m_data.insert("native_surface_width_logical", logicalSize.width());
        m_data.insert("native_surface_height_logical", logicalSize.height());
        m_data.insert("device_pixel_ratio", dpr);
        const auto dimensionsMatch = [&](double scale) {
            return std::abs(pixels[0] - logicalSize.width()*scale) <= 4. &&
                std::abs(pixels[1] - logicalSize.height()*scale) <= 4.;
        };
        if (pixels[0] < 320 || pixels[1] < 240 ||
            (!dimensionsMatch(1.) && !dimensionsMatch(dpr))) {
            fail("Graphics benchmark render viewport disagrees with native surface"); return;
        }
        m_data.insert("gl_traversal_verified", true);
        m_data.insert("stage", "warming renderer");
        writeReport();
        for (int i = 0; i < 8; ++i) {
            placeCamera(i % frames);
            view->render();
        }
        m_data.insert("stage", "measuring orbit");
        writeReport();
        QJsonArray samples;
        for (int i = 0; i < frames; ++i) {
            clock.start();
            placeCamera(i);
            view->render();
            const qint64 ns = clock.nsecsElapsed();
            samples.append(double(ns));
        }
        // The second probe is also outside the timed interval.
        {
            SelectionRenderProbe probe(graphics);
            view->render();
            if (probe.traversals == 0 || probe.viewportPixels != pixels) {
                fail("Graphics benchmark render viewport changed during orbit"); return;
            }
        }
        m_data.insert("frame_ns", samples);
        if (qEnvironmentVariableIntValue("TONATIUHPP_GRAPHICS_RENDER_DIAGNOSTICS") == 1) {
            // These are additional diagnostic passes, not the ordinary
            // benchmark samples. All changes are to the test presentation.
            auto* selection = graphics->getSelection();
            SoDrawStyle* drawStyle = nullptr;
            for (int child = 0; child < shadowGroup->getNumChildren(); ++child) {
                if (auto* style = dynamic_cast<SoDrawStyle*>(shadowGroup->getChild(child))) {
                    drawStyle = style;
                    break;
                }
            }
            if (!selection || !drawStyle || drawStyle->style.getValue() != SoDrawStyle::FILLED) {
                fail("Expected filled benchmark scene presentation"); return;
            }
            const int initialCulling = selection->renderCulling.getValue();
            const int initialStyle = drawStyle->style.getValue();
            const SbBool initialOverride = drawStyle->isOverride();
            struct RestorePresentation {
                SoSelection* selection;
                SoDrawStyle* style;
                int culling;
                int draw;
                SbBool overrideStyle;
                ~RestorePresentation() {
                    selection->renderCulling.setValue(culling);
                    style->style.setValue(draw);
                    style->setOverride(overrideStyle);
                }
            } restore{selection, drawStyle, initialCulling, initialStyle, initialOverride};

            struct DiagnosticMode {
                const char* name;
                bool synchronize;
                bool away;
                bool culling;
                bool invisible;
            };
            const DiagnosticMode modes[] = {
                {"full_async", false, false, false, false},
                {"full_sync", true, false, false, false},
                {"away_sync", true, true, false, false},
                {"full_culling_sync", true, false, true, false},
                {"away_culling_sync", true, true, true, false},
                {"invisible_sync", true, false, false, true}
            };
            QJsonArray diagnosticModes;
            for (const auto& mode : modes) {
                // Forcing selection culling or invisible geometry inside a
                // shadow pass would change shadow casters. Test only off.
                if (shadows == "on" && (mode.culling || mode.invisible))
                    continue;
                selection->renderCulling.setValue(mode.culling ? SoSeparator::ON : initialCulling);
                drawStyle->style.setValue(mode.invisible ? SoDrawStyle::INVISIBLE : initialStyle);
                drawStyle->setOverride(mode.invisible ? TRUE : initialOverride);
                // Opposite direction at the same camera position for away cases.
                m_data.insert("stage", QString("render diagnostic: %1").arg(mode.name));
                writeReport();
                for (int i = 0; i < 8; ++i) {
                    placeCamera(i % frames, mode.away);
                    view->render();
                }
                QJsonArray measured;
                QString vendor, renderer, version;
                for (int i = 0; i < frames; ++i) {
                    clock.start();
                    placeCamera(i, mode.away);
                    const qint64 cameraNs = clock.nsecsElapsed();
                    TonatiuhGraphicsDiagnostics::Sample sample;
                    sample.synchronize = mode.synchronize;
                    clock.start();
                    {
                        TonatiuhGraphicsDiagnostics::Capture capture(sample);
                        view->render();
                    }
                    const qint64 renderNs = clock.nsecsElapsed();
                    if (!sample.valid || sample.calls == 0 || sample.actionNs <= 0 ||
                        sample.actionNs + sample.preWaitNs + sample.postWaitNs > renderNs) {
                        fail(QString("Render diagnostic did not capture a valid GL action: %1").arg(mode.name));
                        return;
                    }
                    if (i == 0) {
                        vendor = sample.vendor;
                        renderer = sample.renderer;
                        version = sample.version;
                    } else if (vendor != sample.vendor || renderer != sample.renderer ||
                               version != sample.version) {
                        fail("OpenGL implementation changed during diagnostic"); return;
                    }
                    measured.append(QJsonObject{
                        {"camera_ns", double(cameraNs)},
                        {"render_ns", double(renderNs)},
                        {"action_ns", double(sample.actionNs)},
                        {"pre_wait_ns", double(sample.preWaitNs)},
                        {"post_wait_ns", double(sample.postWaitNs)},
                        {"action_calls", int(sample.calls)}
                    });
                }
                diagnosticModes.append(QJsonObject{
                    {"mode", QString::fromLatin1(mode.name)},
                    {"synchronized", mode.synchronize},
                    {"selection_culling", selection->renderCulling.getValue()},
                    {"draw_style", drawStyle->style.getValue()},
                    {"gl_vendor", vendor}, {"gl_renderer", renderer}, {"gl_version", version},
                    {"samples", measured}
                });
                m_data.insert("render_diagnostics", diagnosticModes);
                writeReport();
            }
            placeCamera(0);
        }
        if (qEnvironmentVariableIntValue("TONATIUHPP_GRAPHICS_INSTANCING_PROBE") == 1) {
            if (shadows != "off") {
                fail("Instancing probe requires shadows off"); return;
            }
            const QString surface = qEnvironmentVariable("TONATIUHPP_GRAPHICS_PROBE_SURFACE");
            if (surface != "planar" && surface != "parabolic") {
                fail("Invalid instancing probe surface"); return;
            }
            m_data.insert("stage", "isolated OpenGL instancing probe");
            writeReport();
            const QJsonObject probe = TonatiuhInstancingProbe::run(
                m_main->screen(), count, frames, pixels[0], pixels[1], surface == "parabolic");
            m_data.insert("instancing_probe", probe);
            writeReport();
            if (probe.value("status").toString() == "FAIL") {
                fail("Instancing probe failed: " + probe.value("reason").toString()); return;
            }
            // Verify that the original renderer still traverses after the probe,
            // including the capability-unavailable path.
            {
                SelectionRenderProbe check(graphics);
                view->render();
                if (check.traversals == 0 || check.viewportPixels != pixels) {
                    fail("Coin renderer unavailable after instancing probe"); return;
                }
            }
            m_data.insert("coin_after_instancing_probe", true);
        }
        pass("Measured native synchronous viewer orbit");
    }
#endif

    void runFluxDialog()
    {
        if (m_finished || !m_main) return;
        QAction* action = m_main->findChild<QAction*>("actionRunFlux");
        if (!action) { fail("Real GUI Flux Analysis QAction unavailable"); return; }
        QTimer::singleShot(100, [this] { configureFluxDialog(0); });
        action->trigger(); // Actual FluxAnalysisDialog::exec() and run().
        if (!m_finished) fail("Flux Analysis dialog returned without scientific acceptance");
    }

    void configureFluxDialog(int tries)
    {
        if (m_finished) return;
        QDialog* dialog = modal("FluxAnalysisDialog", tries);
        if (!dialog) {
            if (!m_finished) QTimer::singleShot(100, [this, tries] { configureFluxDialog(tries + 1); });
            return;
        }
        auto* target = required<QLineEdit>(dialog, "surfaceEdit");
        auto* side = required<QComboBox>(dialog, "surfaceSideCombo");
        auto* rays = required<QSpinBox>(dialog, "raysSpin");
        auto* cellsX = required<QSpinBox>(dialog, "surfaceXSpin");
        auto* cellsY = required<QSpinBox>(dialog, "surfaceYSpin");
        auto* run = required<QPushButton>(dialog, "raysButton");
        if (m_finished) return;
        target->setText("//Node/ScriptFlux/Receiver/Shape");
        if (!QMetaObject::invokeMethod(dialog, "SurfaceChanged", Qt::DirectConnection)) {
            fail("Actual Qt Flux Analysis surface selection slot failed");
            return;
        }
        const int front = side->findText("front");
        if (front < 0) { fail("Front side unavailable from real Flux GUI"); return; }
        side->setCurrentIndex(front);
        rays->setValue(4096);
        cellsX->setValue(8);
        cellsY->setValue(8);
        if (!run->isEnabled()) { fail("Flux Analysis GUI Run button disabled"); return; }
        run->click(); // Actual interactive FluxAnalysis::run + plot rendering.
        if (m_finished) return;
        auto* power = required<QLabel>(dialog, "powerTotal");
        auto* maximum = required<QLabel>(dialog, "fluxMax");
        auto* minimum = required<QLabel>(dialog, "fluxMin");
        auto* average = required<QLabel>(dialog, "fluxAverage");
        auto* plot = required<QCustomPlot>(dialog, "plotFxy");
        if (m_finished) return;
        bool okPower = false, okMax = false;
        const double p = power->text().toDouble(&okPower);
        const double m = maximum->text().toDouble(&okMax);
        if (!okPower || !okMax || !std::isfinite(p) || !std::isfinite(m) || p <= 0 || m <= 0) {
            fail(QString("Interactive Flux Analysis did not produce finite positive power/peak: %1 / %2")
                 .arg(power->text(), maximum->text()));
            dialog->reject();
            return;
        }
        QCPColorMap* colorMap = nullptr;
        for (int i = 0; i < plot->plottableCount(); ++i) {
            colorMap = dynamic_cast<QCPColorMap*>(plot->plottable(i));
            if (colorMap) break;
        }
        if (!colorMap || !colorMap->data() ||
            colorMap->data()->keySize() != 8 || colorMap->data()->valueSize() != 8) {
            fail("The actual Qt Flux Analysis plot has no populated 8x8 color map");
            dialog->reject();
            return;
        }
        QJsonArray rows;
        double cellsSum = 0, cellsMax = 0;
        double cellsMin = std::numeric_limits<double>::infinity();
        for (int y = 0; y < 8; ++y) {
            QJsonArray row;
            for (int x = 0; x < 8; ++x) {
                double value = colorMap->data()->cell(x, y);
                if (!std::isfinite(value) || value < 0) {
                    fail("Real Qt flux plot contains nonfinite/negative cells");
                    dialog->reject();
                    return;
                }
                cellsSum += value;
                cellsMax = std::max(cellsMax, value);
                cellsMin = std::min(cellsMin, value);
                row.append(value);
            }
            rows.append(row);
        }
        if (cellsSum <= 0 || cellsMax <= 0) {
            fail("Real Qt Flux plot contains no positive scientific signal");
            dialog->reject();
            return;
        }
        bool okMin = false, okMean = false;
        const double displayedMin = minimum->text().toDouble(&okMin);
        const double displayedMean = average->text().toDouble(&okMean);
        // This fixture is planar with equal-area cells. The printed labels
        // use QString's six significant digits; compare within that rounding.
        const auto labelMatches = [](double label, double exact) {
            return std::isfinite(label) &&
                   std::abs(label - exact) <= 5e-6 * std::max(1., std::abs(exact));
        };
        if (!okMin || !okMean || !labelMatches(displayedMin, cellsMin)
            || !labelMatches(displayedMean, cellsSum / 64.) || !labelMatches(m, cellsMax)) {
            fail("Interactive flux summary differs from its plotted planar cells");
            dialog->reject();
            return;
        }
        m_data.insert("displayed_minimum_flux", displayedMin);
        m_data.insert("displayed_average_flux", displayedMean);
        m_data.insert("plot_cells_yx", rows);
        m_data.insert("plot_sum", cellsSum);
        m_data.insert("plot_max", cellsMax);
        m_data.insert("displayed_power_w", p);
        m_data.insert("displayed_peak_flux", m);
        const QString png = QFileInfo(m_report).dir().filePath("interactive_flux_plot.png");
        if (!plot->savePng(png, 960, 600)) {
            fail("Actual interactive flux plot could not be saved as PNG evidence");
            dialog->reject();
            return;
        }
        m_data.insert("plot_png", png);
        dialog->accept();
        pass("Actual FluxAnalysisDialog Run computed 8x8 positive Qt color map and statistics");
    }

    void runSurfacePowerDialog()
    {
        // Only the test process uses Qt's own file pickers so the native
        // acceptance driver can select paths without OS-specific automation.
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        auto* action = m_main->findChild<QAction*>("actionRunSurfacePower");
        auto* menu = m_main->findChild<QMenu*>("menuRun");
        auto* toolbar = m_main->findChild<QToolBar*>("runToolBar");
        auto* button = action && toolbar ? qobject_cast<QToolButton*>(toolbar->widgetForAction(action)) : nullptr;
        if (!action || !menu || !menu->actions().contains(action) || !toolbar ||
            !toolbar->actions().contains(action) || !button || button->defaultAction() != action ||
            action->icon().isNull() || action->icon().pixmap(QSize(24, 24)).isNull() ||
            action->toolTip().isEmpty()) {
            fail("ISPA Run menu and toolbar do not expose the same illustrated action"); return;
        }
        m_data.insert("ispa_menu_toolbar_action_verified", true);
        largeCheckpoint("opening modeless ISPA dialog");
        // Exercise both entry points across the existing native scenarios.
        if (m_mode == "surface-power-reopen")
            action->trigger();
        else
            button->click(); // Modeless configuration returns immediately.
        QTimer::singleShot(100, [this] { configureSurfacePowerDialog(0); });
    }

    void acceptFilePicker(QPushButton* button, const QString& path)
    {
        // QFileDialog's filesystem model populates asynchronously. On Windows,
        // selectFile() alone can leave an existing-file picker's filename empty.
        // Drive the actual non-native dialog, including its normal validation,
        // and retry only while that same modal is open. The timer belongs to
        // this synchronous button click and cannot affect a later dialog.
        QTimer timer;
        timer.setInterval(100);
        QPointer<QFileDialog> picker;
        const QString expected = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        const QString pickerStage = QString("file picker %1: %2")
            .arg(button->objectName(), QFileInfo(path).fileName());
        largeCheckpoint(pickerStage + ": opening");
        int attempts = 0;
        bool accepted = false;
        QObject::connect(&timer, &QTimer::timeout, &timer, [&] {
            if (m_finished) {
                timer.stop();
                if (picker) picker->reject();
                return;
            }
            QWidget* modalWidget = QApplication::activeModalWidget();
            if (++attempts > 50) {
                timer.stop();
                fail(QString("File picker did not accept '%1'; directory: %2; selected files: %3")
                    .arg(expected,
                        picker ? picker->directory().absolutePath() : QStringLiteral("<no picker>"),
                        picker ? picker->selectedFiles().join("; ") : QStringLiteral("<no picker>")));
                if (picker) picker->reject();
                else if (auto* warning = qobject_cast<QDialog*>(modalWidget))
                    warning->reject();
                return;
            }
            if (!picker) {
                picker = qobject_cast<QFileDialog*>(modalWidget);
                if (!picker) return; // Give the real modal time to open.
                picker->setDirectory(picker->fileMode() == QFileDialog::Directory
                    ? expected : QFileInfo(expected).absolutePath());
            }
            if (modalWidget != picker.data()) {
                // Unexpected secondary modal (e.g. validation error). Do not
                // suppress it or allow the test to succeed with a wrong path.
                if (auto* warning = qobject_cast<QMessageBox*>(modalWidget)) {
                    timer.stop();
                    fail("File picker displayed a warning: " + warning->text());
                    warning->reject();
                    if (picker) picker->reject();
                }
                return;
            }
            // Avoid selectFile() in directory mode as well: selecting the
            // absolute directory through the model can navigate to its parent
            // and leave that parent selected while the model is populating.
            // Enter the exact folder path or the file basename in the actual
            // filename editor, then let QFileDialog perform normal validation.
            auto* name = picker->findChild<QLineEdit*>("fileNameEdit");
            if (!name) {
                timer.stop();
                fail("Actual Qt file picker has no filename editor");
                picker->reject();
                return;
            }
            name->setText(picker->fileMode() == QFileDialog::Directory
                ? expected : QFileInfo(expected).fileName());
            const QStringList selected = picker->selectedFiles();
            if (selected.size() != 1 ||
                QDir::cleanPath(QFileInfo(selected.front()).absoluteFilePath()) != expected)
                return;
            largeCheckpoint(pickerStage + ": accepting requested path");
            if (!QMetaObject::invokeMethod(picker.data(), "accept", Qt::DirectConnection)) {
                timer.stop();
                fail("File picker could not invoke normal acceptance for: " + expected);
                picker->reject();
                return;
            }
            if (picker && picker->result() == QDialog::Accepted && !picker->isVisible()) {
                accepted = true;
                largeCheckpoint(pickerStage + ": accepted");
                timer.stop();
            }
        });
        timer.start();
        button->click();
        timer.stop();
        largeCheckpoint(pickerStage + ": action returned");
        if (!m_finished && !accepted)
            fail("File picker closed without automatically accepting: " + expected);
    }

    QStringList resultDirectories() const
    {
        return QDir(m_outputDir).entryList({"surface-power-*"}, QDir::Dirs | QDir::NoDotAndDotDot);
    }

    QString newResultDirectory(const QStringList& previous) const
    {
        QStringList added = resultDirectories();
        for (const QString& name : previous)
            added.removeAll(name);
        if (added.size() != 1)
            return {};
        const QString path = QDir(m_outputDir).filePath(added.front());
        if (!QFileInfo::exists(QDir(path).filePath("job.json")) ||
            !QFileInfo::exists(QDir(path).filePath("surface-power.json")) ||
            !QFileInfo::exists(QDir(path).filePath("surface-power.csv")))
            return {};
        return path;
    }

    bool selectSymbolic(const QString& url)
    {
        auto* tree = m_main->findChild<QTreeView*>("sceneView");
        auto* model = tree ? qobject_cast<SceneTreeModel*>(tree->model()) : nullptr;
        if (!model || !tree->selectionModel()) {
            fail("Existing symbolic scene tree or selection model missing");
            return false;
        }
        const QModelIndex index = model->indexFromUrl(url);
        if (!index.isValid()) {
            fail("Cannot select symbolic scene occurrence: " + url);
            return false;
        }
        tree->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
        return true;
    }

    bool selectViaPickingCallback(const QString& url)
    {
        auto* tree = m_main->findChild<QTreeView*>("sceneView");
        auto* model = tree ? qobject_cast<SceneTreeModel*>(tree->model()) : nullptr;
        const QModelIndex index = model ? model->indexFromUrl(url) : QModelIndex();
        InstanceNode* instance = index.isValid() ? model->getInstance(index) : nullptr;
        if (!instance || !instance->getNode()) {
            fail("Cannot resolve an actual scene occurrence for 3D selection callback");
            return false;
        }
        // Exercise the real Coin-to-symbolic picking adapter without a
        // display-coordinate-dependent mouse click. Use the actual scene
        // node/path, not a synthetic ISPA selection.
        tree->selectionModel()->clearSelection();
        auto* selection = new SoSelection;
        selection->ref();
        selection->addChild(m_main->getSceneKit());
        SoSearchAction search;
        search.setNode(instance->getNode());
        search.setInterest(SoSearchAction::FIRST);
        search.apply(selection);
        if (search.getPath())
            selection->select(search.getPath());
        const bool picked = selection->getNumSelected() == 1;
        // SelectionFinish is a private Qt slot, also reached by the real
        // GraphicRoot selectionChanged signal. Preserve its visibility.
        const bool invoked = picked && QMetaObject::invokeMethod(
            m_main.data(), "SelectionFinish", Qt::DirectConnection,
            Q_ARG(SoSelection*, selection));
        selection->unref();
        if (!invoked || !tree->selectionModel()->hasSelection()) {
            fail("3D picking callback did not populate the shared selection model");
            return false;
        }
        return true;
    }

    bool clickSymbolic(QTreeView* tree, const QModelIndex& index, Qt::KeyboardModifiers modifiers)
    {
        if (!index.isValid()) return false;
        tree->scrollTo(index);
        const QRect rect = tree->visualRect(index);
        if (!rect.isValid() || !tree->viewport()->rect().contains(rect.center()))
            return false;
        const QPoint pos = rect.center();
        // A visible rectangle alone does not guarantee that the point
        // actually addresses the requested row in the current layout.
        if (tree->indexAt(pos) != index) {
            m_data.insert("symbolic_click_wrong_index", QJsonObject{
                {"requested_row", index.row()}, {"hit_row", tree->indexAt(pos).row()},
                {"point_x", pos.x()}, {"point_y", pos.y()}});
            return false;
        }
        const QString step = QString("symbolic row %1 modifier %2")
            .arg(index.row()).arg(static_cast<int>(modifiers));
        // Preserve the deterministic viewport target used by the earlier
        // Ctrl-click checks. Only the Shift range needs application-wide
        // modifier state (Qt consults it in currentChanged). Use a non-shown
        // test window for the key events, so the modeless dialog and Coin
        // viewer do not receive unrelated input or change mouse focus.
        QWindow modifierWindow;
        if (modifiers == Qt::ShiftModifier) {
            largeCheckpoint(step + ": key press");
            QTest::keyPress(&modifierWindow, Qt::Key_Shift, Qt::ShiftModifier);
            if (!(QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)) {
                QTest::keyRelease(&modifierWindow, Qt::Key_Shift);
                return false;
            }
        }
        const QPoint global = tree->viewport()->mapToGlobal(pos);
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(pos), QPointF(global),
                          Qt::LeftButton, Qt::LeftButton, modifiers);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(pos), QPointF(global),
                            Qt::LeftButton, Qt::NoButton, modifiers);
        largeCheckpoint(step + ": mouse press");
        QApplication::sendEvent(tree->viewport(), &press);
        largeCheckpoint(step + ": mouse release");
        QApplication::sendEvent(tree->viewport(), &release);
        if (modifiers == Qt::ShiftModifier) {
            largeCheckpoint(step + ": key release");
            QTest::keyRelease(&modifierWindow, Qt::Key_Shift);
            if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)
                return false;
        }
        largeCheckpoint(step + ": complete");
        return true;
    }

    bool pickOccurrence(SceneTreeModel* model, const QModelIndex& index, bool toggle)
    {
        // The real ray-pick adapter receives Coin occurrence paths. This
        // tests its selection semantics independently of camera coordinates.
        SoPath* path = model->pathFromIndex(index);
        if (!path) return false;
        const SoPath* picked = path;
        const bool invoked = QMetaObject::invokeMethod(m_main.data(), "onScenePicked",
            Qt::DirectConnection, Q_ARG(const SoPath*, picked), Q_ARG(bool, toggle));
        path->unref();
        return invoked;
    }

    bool click3D(GraphicView* view, Qt::KeyboardModifiers modifiers)
    {
        QObject* receiver = view->selectionInputTarget();
        auto* window = qobject_cast<QWindow*>(receiver);
        auto* widget = qobject_cast<QWidget*>(receiver);
        const QSize size = window ? window->size() : (widget ? widget->size() : QSize());
        if (!size.isValid() || size.width() == 0 || size.height() == 0) return false;
        const QPoint pos(size.width() / 2, size.height() / 2);
        const QPoint global = window ? window->mapToGlobal(pos) : widget->mapToGlobal(pos);
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(pos), QPointF(global),
                          Qt::LeftButton, Qt::LeftButton, modifiers);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(pos), QPointF(global),
                            Qt::LeftButton, Qt::NoButton, modifiers);
        QApplication::sendEvent(receiver, &press);
        QApplication::sendEvent(receiver, &release);
        if (modifiers == Qt::ControlModifier) {
            QKeyEvent keyRelease(QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier);
            QApplication::sendEvent(receiver, &keyRelease);
        }
        return true;
    }

    bool verify3DControlClick(const QString& fieldUrl)
    {
        auto* view = m_main->findChild<GraphicView*>("widgetView3D");
        SoCamera* camera = view ? view->getCamera() : nullptr;
        if (!camera) {
            fail("3D picking viewer or camera missing"); return false;
        }

        // The small picking fixture contains only two shapes. Position the
        // actual camera above each one to make the center hit deterministic
        // without repeatedly rendering the overlapping stress scene.
        largeCheckpoint("separating 3D fixture shapes");
        m_main->SetValue(fieldUrl + "/H0", "translation", "-3 0 0");
        m_main->SetValue(fieldUrl + "/H1", "translation", "3 0 0");
        auto aim = [camera, view](float x) {
            camera->position.setValue(x, 0.0f, 10.0f);
            camera->pointAt(SbVec3f(x, 0.0f, 0.0f), SbVec3f(0.0f, 1.0f, 0.0f));
            camera->nearDistance.setValue(0.1f);
            camera->farDistance.setValue(100.0f);
            view->render();
        };
        auto selectedBranches = [this, &fieldUrl] {
            QSet<QString> branches;
            for (const InstanceNode* node : m_main->surfacePowerSelection()) {
                const QString url = node->getURL();
                if (url == fieldUrl + "/H0" || url.startsWith(fieldUrl + "/H0/"))
                    branches.insert("H0");
                else if (url == fieldUrl + "/H1" || url.startsWith(fieldUrl + "/H1/"))
                    branches.insert("H1");
                else
                    branches.insert("unexpected:" + url);
            }
            return branches;
        };
        largeCheckpoint("aiming camera at first shape");
        aim(-3.0f);
        largeCheckpoint("clicking first shape");
        if (!click3D(view, Qt::ControlModifier) || selectedBranches() != QSet<QString>{"H0"}) {
            fail("Actual 3D Ctrl-click failed to select the first separated shape"); return false;
        }
        largeCheckpoint("aiming camera at second shape");
        aim(3.0f);
        largeCheckpoint("clicking second shape");
        if (!click3D(view, Qt::ControlModifier) || selectedBranches() != QSet<QString>{"H0", "H1"} ||
            m_main->getSceneKit()->m_graphicRoot->getSelection()->getNumSelected() != 2) {
            fail("Actual 3D Ctrl-click failed to add the second separated shape"); return false;
        }
        if (!click3D(view, Qt::ControlModifier) || selectedBranches() != QSet<QString>{"H0"}) {
            fail("Actual 3D Ctrl-click failed to deselect the second shape"); return false;
        }
        if (!click3D(view, Qt::ControlModifier) || selectedBranches() != QSet<QString>{"H0", "H1"}) {
            fail("Actual 3D Ctrl-click failed to re-add the second shape"); return false;
        }
        // The midpoint between the two absorbers is empty. A Ctrl-click
        // there must leave the highlighted objects intact.
        largeCheckpoint("checking empty 3D space");
        aim(0.0f);
        if (!click3D(view, Qt::ControlModifier) ||
            selectedBranches() != QSet<QString>{"H0", "H1"} ||
            m_main->getSceneKit()->m_graphicRoot->getSelection()->getNumSelected() != 2) {
            fail("Actual Ctrl-click in empty 3D space changed the selection"); return false;
        }
        // Plain center click replaces the two selections without allowing
        // a multi-object transform gesture to reach Coin.
        aim(3.0f);
        if (!click3D(view, Qt::NoModifier) || selectedBranches() != QSet<QString>{"H1"}) {
            fail("Actual plain 3D click failed to return to a single selection"); return false;
        }
        aim(0.0f);
        if (!click3D(view, Qt::NoModifier) || !selectedBranches().isEmpty() ||
            m_main->getSceneKit()->m_graphicRoot->getSelection()->getNumSelected() != 0) {
            fail("Actual plain click in empty 3D space did not clear selection"); return false;
        }
        m_data.insert("actual_3d_background_click", true);
        m_data.insert("actual_3d_ctrl_click", true);
        largeCheckpoint("actual 3D click checks passed");
        return true;
    }

    bool verifyDeferredSelectionRedraw(QTreeView* tree, const QString& fieldUrl)
    {
        auto* view = m_main->findChild<GraphicView*>("widgetView3D");
        auto* model = qobject_cast<SceneTreeModel*>(tree->model());
        auto* selection = tree->selectionModel();
        auto* graphics = m_main->getSceneKit()->m_graphicRoot;
        auto* deleteAction = m_main->findChild<QAction*>("actionEditDelete");
        if (!view || !model || !selection || !graphics || !deleteAction) {
            fail("Selection redraw test controls missing"); return false;
        }
        const QModelIndex first = model->indexFromUrl(fieldUrl + "/H0");
        const QModelIndex second = model->indexFromUrl(fieldUrl + "/H1");
        if (!first.isValid() || !second.isValid()) {
            fail("Selection redraw fixture rows missing"); return false;
        }

        SelectionRenderProbe probe(graphics);
        // Positive control: the probe must actually see a render, and the
        // explicit API must not be made asynchronous by this change.
        view->render();
        if (probe.traversals == 0) {
            fail("Explicit render did not reach the GL traversal probe"); return false;
        }
        const int before = probe.traversals;
        QElapsedTimer burst;
        burst.start();
        // Eight real model updates without pumping Qt events. All selection
        // and guard changes must be committed before any deferred redraw.
        for (int i = 0; i < 3; ++i) {
            selection->select(first, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            if (selection->selectedRows(0).size() != 1 ||
                graphics->getSelection()->getNumSelected() != 1 ||
                !deleteAction->isEnabled()) {
                fail("Single selection or edit guard was deferred with redraw"); return false;
            }
            selection->select(second, QItemSelectionModel::Select | QItemSelectionModel::Rows);
            if (selection->selectedRows(0).size() != 2 ||
                graphics->getSelection()->getNumSelected() != 2 ||
                deleteAction->isEnabled()) {
                fail("Multiple selection or edit guard was deferred with redraw"); return false;
            }
            if (i != 2) {
                selection->clearSelection();
                if (!selection->selectedRows(0).isEmpty() ||
                    graphics->getSelection()->getNumSelected() != 0 ||
                    deleteAction->isEnabled()) {
                    fail("Deselection or edit guard was deferred with redraw"); return false;
                }
            }
        }
        const double burstMs = double(burst.nsecsElapsed()) / 1000000.0;
        const int synchronousTraversals = probe.traversals - before;
        m_data.insert("selection_burst_updates", 8);
        m_data.insert("selection_burst_ms", burstMs);
        m_data.insert("selection_burst_synchronous_gl_traversals", synchronousTraversals);
        if (synchronousTraversals != 0) {
            fail("Selection burst forced synchronous GL traversals"); return false;
        }

        // Let the real SoQt/Qt event loop deliver the redraw. Do not equate
        // a GL traversal count with frame count: render passes can vary.
        QElapsedTimer wait;
        wait.start();
        while (probe.traversals == before && wait.elapsed() < 10000 && !m_finished)
            QTest::qWait(20);
        if (m_finished) return false;
        if (probe.traversals == before || probe.lastHighlightCount != 2) {
            fail("Deferred redraw did not render the final highlighted selection"); return false;
        }
        m_data.insert("selection_deferred_gl_traversals", probe.traversals - before);
        m_data.insert("selection_deferred_redraw_wait_ms", double(wait.elapsed()));

        // With a redraw still requested after deselection, explicit render
        // must immediately show the cleared selection (screenshot contract).
        const int beforeClear = probe.traversals;
        selection->clearSelection();
        if (probe.traversals != beforeClear ||
            graphics->getSelection()->getNumSelected() != 0) {
            fail("Clearing selection forced synchronous render or left stale highlights"); return false;
        }
        view->render();
        if (probe.traversals == beforeClear || probe.lastHighlightCount != 0) {
            fail("Explicit render did not synchronously reflect deselection"); return false;
        }
        m_data.insert("selection_deferred_redraw_verified", true);
        return true;
    }

    bool verifyMultipleSelection(QTreeView* tree, QTableWidget* surfaces,
                                 QPushButton* addFront, QPushButton* addBack, QPushButton* removeAll)
    {
        auto* model = qobject_cast<SceneTreeModel*>(tree->model());
        auto* selection = tree->selectionModel();
        auto* undo = m_main->findChild<QUndoStack*>();
        auto* parameters = m_main->findChild<QWidget*>("parametersTabs");
        if (!model || !selection || !undo || !parameters ||
            tree->selectionMode() != QAbstractItemView::ExtendedSelection) {
            fail("Shared extended selection or editing controls missing"); return false;
        }
        const QString fieldUrl = "//Node/ISPAStress/Field";
        const QModelIndex field = model->indexFromUrl(fieldUrl);
        const QModelIndex first = model->indexFromUrl(fieldUrl + "/H0");
        const QModelIndex second = model->indexFromUrl(fieldUrl + "/H1");
        const QModelIndex third = model->indexFromUrl(fieldUrl + "/H2");
        if (!field.isValid() || !first.isValid() || !second.isValid() || !third.isValid()) {
            fail("Multi-selection fixture rows missing"); return false;
        }
        for (QModelIndex parent = field; parent.isValid(); parent = parent.parent())
            tree->expand(parent);
        tree->collapse(first);
        tree->collapse(second);
        tree->collapse(third);

        auto highlightCount = [this] {
            return m_main->getSceneKit()->m_graphicRoot->getSelection()->getNumSelected();
        };
        auto selectedCount = [selection] { return selection->selectedRows(0).size(); };
        if (!clickSymbolic(tree, first, Qt::NoModifier) ||
            !clickSymbolic(tree, third, Qt::ControlModifier) ||
            selectedCount() != 2 || !selection->isSelected(first) ||
            !selection->isSelected(third) || highlightCount() != 2) {
            fail("Symbolic Ctrl-click did not add two independent highlighted objects"); return false;
        }
        // Real UI actions and execution entry points must both be guarded.
        largeCheckpoint("Ctrl selection passed; checking edit guards");
        const QStringList editActions{"actionEditCopy", "actionEditCut", "actionEditDelete",
                                      "actionEditPaste", "actionEditPasteLink"};
        for (const QString& name : editActions) {
            auto* action = m_main->findChild<QAction*>(name);
            if (!action || action->isEnabled()) {
                fail("Single-object edit action remains enabled: " + name); return false;
            }
        }
        const QStringList editButtons{"buttonInsertNode", "buttonInsertShape", "buttonInsertTracker",
                                      "buttonInsertArray", "buttonNodeImport", "buttonNodeExport"};
        for (const QString& name : editButtons) {
            auto* button = m_main->findChild<QPushButton*>(name);
            if (!button || button->isEnabled()) {
                fail("Single-object edit button remains enabled: " + name); return false;
            }
        }
        if (parameters->isEnabled() || tree->dragEnabled() ||
            tree->editTriggers() != QAbstractItemView::NoEditTriggers) {
            fail("Parameter, rename or drag editing remains enabled for multi-selection"); return false;
        }
        const int undoIndex = undo->index();
        const int childCount = model->rowCount(field);
        m_main->Copy();
        m_main->Cut();
        m_main->Delete();
        m_main->PasteCopy();
        m_main->PasteLink();
        m_main->InsertNode();
        m_main->InsertShape();
        m_main->InsertTracker();
        m_main->InsertArray();
        m_main->SetName("MustNotRename");
        const bool manipInvoked = QMetaObject::invokeMethod(m_main.data(), "SoTransform_to_SoJackManip",
                                                             Qt::DirectConnection);
        if (!manipInvoked || undo->index() != undoIndex || model->rowCount(field) != childCount ||
            selectedCount() != 2 || !model->indexFromUrl(fieldUrl + "/H0").isValid() ||
            !model->indexFromUrl(fieldUrl + "/H2").isValid()) {
            fail("Direct single-object operation changed the scene or selection"); return false;
        }
        // An explicitly addressed script operation must still work while
        // several unrelated objects are selected.
        largeCheckpoint("checking explicit URL edit and undo");
        m_main->SetValue(fieldUrl + "/H1", "translation", "1 0 0");
        if (undo->index() != undoIndex + 1 || selectedCount() != 2) {
            fail("Explicit URL script edit was blocked by multi-selection"); return false;
        }
        undo->undo();

        largeCheckpoint("adding four oriented sides");
        addFront->click();
        addBack->click();
        if (surfaces->rowCount() != 4) {
            fail("ISPA did not add the two selected objects' independent sides"); return false;
        }
        QSet<QString> urls;
        for (int row = 0; row < surfaces->rowCount(); ++row)
            urls.insert(surfaces->item(row, 0)->text() + " " + surfaces->item(row, 1)->text());
        const QSet<QString> expected{fieldUrl + "/H0/Shape front", fieldUrl + "/H0/Shape back",
                                     fieldUrl + "/H2/Shape front", fieldUrl + "/H2/Shape back"};
        if (urls != expected) {
            fail("Multi-selection ISPA added incorrect oriented occurrences"); return false;
        }
        removeAll->click();

        // Toggling the current row off leaves another selected row. Editing
        // must reactivate for that actual row, not the stale current index.
        if (!clickSymbolic(tree, third, Qt::ControlModifier) || selectedCount() != 1 ||
            !selection->isSelected(first) || highlightCount() != 1 || !parameters->isEnabled()) {
            fail("Ctrl deselection did not recover single-object selection"); return false;
        }
        for (const QString& name : editActions)
            if (!m_main->findChild<QAction*>(name)->isEnabled()) {
                fail("Single-object edit did not reactivate: " + name); return false;
            }

        // Preserve the actual mouse sequence (plain click on the remaining
        // selection, then Shift-click). Capture each stage independently so
        // a native failure identifies the input, Qt range or Coin sync.
        auto shiftSnapshot = [&] {
            QJsonArray selectedUrls;
            for (const QModelIndex& idx : selection->selectedRows(0)) {
                if (const InstanceNode* node = model->getInstance(idx))
                    selectedUrls.append(node->getURL());
            }
            const QModelIndex current = selection->currentIndex();
            const auto* currentNode = current.isValid() ? model->getInstance(current) : nullptr;
            return QJsonObject{
                {"selected_urls", selectedUrls}, {"selected_count", selectedCount()},
                {"highlight_count", highlightCount()},
                {"current_url", currentNode ? currentNode->getURL() : QString()},
                {"first_row", first.row()}, {"second_row", second.row()}, {"third_row", third.row()},
                {"first_expanded", tree->isExpanded(first)}, {"second_expanded", tree->isExpanded(second)},
                {"third_expanded", tree->isExpanded(third)}, {"tree_has_focus", tree->hasFocus()}};
        };
        m_data.insert("shift_before", shiftSnapshot());
        const bool anchorClicked = clickSymbolic(tree, first, Qt::NoModifier);
        m_data.insert("shift_anchor_clicked", anchorClicked);
        m_data.insert("shift_after_anchor", shiftSnapshot());
        const bool rangeClicked = anchorClicked && clickSymbolic(tree, third, Qt::ShiftModifier);
        m_data.insert("shift_range_clicked", rangeClicked);
        m_data.insert("shift_after_range", shiftSnapshot());
        largeCheckpoint("Shift input completed; checking range");
        if (!rangeClicked || selectedCount() != 3 || !selection->isSelected(first) ||
            !selection->isSelected(second) || !selection->isSelected(third) || highlightCount() != 3) {
            fail(QString("Symbolic Shift-click range selection did not synchronize: anchor click=%1, "
                         "range click=%2, selected=%3, highlights=%4")
                     .arg(anchorClicked).arg(rangeClicked).arg(selectedCount()).arg(highlightCount()));
            return false;
        }

        // Test actual Coin picking paths in both directions. The normal
        // callback remains covered by the individual-cylinder acceptance.
        largeCheckpoint("Shift range passed; checking Coin path toggles");
        if (!pickOccurrence(model, second, true) || selectedCount() != 2 ||
            selection->isSelected(second) || highlightCount() != 2 ||
            !pickOccurrence(model, second, true) || selectedCount() != 3 ||
            !selection->isSelected(second) || highlightCount() != 3 ||
            !pickOccurrence(model, first, false) || selectedCount() != 1 ||
            !selection->isSelected(first) || highlightCount() != 1) {
            fail("3D picking adapter did not toggle or replace the shared selection"); return false;
        }
        const SoPath* noHit = nullptr;
        if (!QMetaObject::invokeMethod(m_main.data(), "onScenePicked", Qt::DirectConnection,
                                       Q_ARG(const SoPath*, noHit), Q_ARG(bool, false)) ||
            selectedCount() != 0 || highlightCount() != 0) {
            fail("3D background selection did not clear both views"); return false;
        }
        m_data.insert("multi_object_selection", true);
        m_data.insert("single_edit_guards", true);
        m_data.insert("explicit_url_edit_preserved", true);
        m_data.insert("multi_object_oriented_surfaces", 4);
        return true;
    }

    void configureSurfacePowerDialog(int tries)
    {
        if (m_finished) return;
        auto* dialog = m_main->findChild<QDialog*>("SurfacePowerDialog");
        if (!dialog || !dialog->isVisible()) {
            if (tries < 75)
                QTimer::singleShot(100, [this, tries] { configureSurfacePowerDialog(tries + 1); });
            else
                fail("Actual modeless surface power window not visible");
            return;
        }
        // Assert the compact size policy independently of the platform's
        // realized geometry, which can vary with the live scene's labels.
        QSize compactTarget(720, 500);
        QSize work;
        if (QScreen* display = m_main->screen()) {
            work = display->availableGeometry().size();
            if (work.isValid())
                compactTarget = compactTarget.boundedTo(QSize(work.width() * 3 / 4, work.height() * 4 / 5));
        }
        const QSize minimumHint = dialog->minimumSizeHint();
        const QSize minimum = dialog->minimumSize();
        const QSize limit = compactTarget.expandedTo(minimumHint).expandedTo(minimum);
        const QSize actual = dialog->size();
        const QSize preferred = dialog->sizeHint();
        const QSize frame = dialog->frameGeometry().size();
        // On a normal desktop the initial client must fit within 800x600
        // (80x100 logical pixels beyond the requested 720x500). Apply the
        // available working area to bound that outer envelope and respect
        // genuine widget minima on small screens or with large fonts.
        QSize usableEnvelope(800, 600);
        if (work.isValid())
            usableEnvelope = usableEnvelope.boundedTo(work);
        const QSize nativeLimit = usableEnvelope.expandedTo(limit);
        const auto dimensions = [](const QSize& size) {
            return QJsonObject{{"width", size.width()}, {"height", size.height()}};
        };
        m_data.insert("compact_dialog_geometry", QJsonObject{
            {"actual", dimensions(actual)}, {"target", dimensions(compactTarget)},
            {"minimum_hint", dimensions(minimumHint)}, {"minimum", dimensions(minimum)},
            {"limit", dimensions(limit)}, {"preferred", dimensions(preferred)},
            {"frame", dimensions(frame)}, {"native_limit", dimensions(nativeLimit)},
            {"screen_available", dimensions(work)}, {"device_pixel_ratio", dialog->devicePixelRatioF()}});
        if (preferred != limit ||
            actual.width() > nativeLimit.width() || actual.height() > nativeLimit.height()) {
            fail(QString("ISPA default dialog size is not compact: preferred %1x%2 (target %3x%4), "
                         "actual %5x%6 (native limit %7x%8)")
                     .arg(preferred.width()).arg(preferred.height()).arg(limit.width()).arg(limit.height())
                     .arg(actual.width()).arg(actual.height()).arg(nativeLimit.width()).arg(nativeLimit.height()));
            dialog->reject(); return;
        }
        m_data.insert("compact_dialog_verified", true);
        const QStringList footerNames{"surfacePowerLoadJob", "surfacePowerSaveJob",
                                      "surfacePowerRun", "surfacePowerClose"};
        for (const QString& name : footerNames) {
            const auto buttons = dialog->findChildren<QPushButton*>(name);
            if (buttons.size() != 1 || !buttons.front()->isVisible()) {
                fail("Expected exactly one visible permanent ISPA button: " + name);
                dialog->reject(); return;
            }
        }
        m_data.insert("unique_footer_buttons_verified", true);
        largeCheckpoint("compact size verified; configuring dialog");
        if (dialog->isModal() || QApplication::activeModalWidget()) {
            fail("ISPA configuration must allow selection in the main window");
            dialog->reject();
            return;
        }
        auto* output = required<QLineEdit>(dialog, "surfacePowerResultsParent");
        if (m_finished) { dialog->reject(); return; }
        if (!output->isReadOnly()) {
            fail("Results location should be a read-only parent path"); dialog->reject(); return;
        }
        if (m_mode == "surface-power-reopen") {
            if (QFileInfo(output->text()).canonicalFilePath() != QFileInfo(m_outputDir).canonicalFilePath()) {
                fail("Results parent was not remembered after application restart"); dialog->reject(); return;
            }
            m_data.insert("remembered_results_parent", output->text());
            dialog->accept();
            pass("Results parent restored in a fresh application process");
            return;
        }

        auto* surfaces = required<QTableWidget>(dialog, "surfacePowerSurfaces");
        auto* results = required<QTableView>(dialog, "surfacePowerResults");
        auto* rays = required<QLineEdit>(dialog, "surfacePowerRays");
        auto* seed = required<QLineEdit>(dialog, "surfacePowerSeed");
        auto* trackers = required<QCheckBox>(dialog, "surfacePowerTrackers");
        auto* browse = required<QPushButton>(dialog, "surfacePowerBrowseParent");
        auto* save = required<QPushButton>(dialog, "surfacePowerSaveJob");
        auto* load = required<QPushButton>(dialog, "surfacePowerLoadJob");
        auto* run = required<QPushButton>(dialog, "surfacePowerRun");
        auto* status = required<QLabel>(dialog, "surfacePowerStatus");
        auto* editSelection = required<QPushButton>(dialog, "surfacePowerEditSelection");
        auto* addFront = required<QPushButton>(dialog, "surfacePowerAddFront");
        auto* addBack = required<QPushButton>(dialog, "surfacePowerAddBack");
        auto* remove = required<QPushButton>(dialog, "surfacePowerRemoveSelected");
        auto* removeAll = required<QPushButton>(dialog, "surfacePowerRemoveAll");
        auto* openResults = required<QPushButton>(dialog, "surfacePowerOpenResults");
        auto* copyResults = required<QPushButton>(dialog, "surfacePowerCopyResults");
        auto* resetView = required<QPushButton>(dialog, "surfacePowerResetResults");
        auto* resultSummary = required<QLabel>(dialog, "surfacePowerResultSummary");
        auto* resultFilter = required<QLineEdit>(dialog, "surfacePowerResultFilter");
        auto* resultCount = required<QLabel>(dialog, "surfacePowerResultCount");
        auto* selectionCount = required<QLabel>(dialog, "surfacePowerSelectionCount");
        if (m_finished) { dialog->reject(); return; }

        const bool live = m_mode == "surface-power-live";
        const bool large = m_mode == "surface-power-large-selection";
        const bool picking = m_mode == "surface-power-3d-selection";
        const bool modified = m_mode == "surface-power-modified";
        auto* source = required<QLabel>(dialog, "surfacePowerSceneSource");
        if (m_finished) { dialog->reject(); return; }
        if ((live || large || picking) && !source->text().contains("unsaved")) {
            fail("Script-created scene was not recognized as unsaved"); dialog->reject(); return;
        }
        if (modified && !source->text().contains("unarchived state")) {
            fail("Modified saved scene was not recognized as unarchived"); dialog->reject(); return;
        }
        const QString target = live ? "//Node/ScriptISPA/Receiver/Shape" : "//Node/Shape";
        const QDir parent(m_outputDir);
        const QString jobPath = parent.filePath("experiment.json");
        rays->setText("20001");
        seed->setText("123456789");
        trackers->setChecked(false);
        largeCheckpoint("choosing results parent");
        acceptFilePicker(browse, m_outputDir);
        if (m_finished) { dialog->reject(); return; }
        if (QFileInfo(output->text()).canonicalFilePath() != QFileInfo(m_outputDir).canonicalFilePath()) {
            fail("Browse did not select the parent directory"); dialog->reject(); return;
        }
        if (openResults->isEnabled() || surfaces->rowCount() != 0) {
            fail("New ISPA window must contain no included surfaces or prior results"); dialog->reject(); return;
        }
        auto* symbolicTree = m_main->findChild<QTreeView*>("sceneView");
        if (!symbolicTree || !symbolicTree->selectionModel()) {
            fail("Existing symbolic selection model missing"); dialog->reject(); return;
        }
        symbolicTree->selectionModel()->clearSelection();
        addFront->click();
        if (surfaces->rowCount() != 0 || !status->text().contains("Select an object")) {
            fail("No scene selection should add no surfaces"); dialog->reject(); return;
        }
        if (picking) {
            largeCheckpoint("checking actual 3D Ctrl-click on two-object scene");
            if (!verify3DControlClick("//Node/ISPAStress/Field")) {
                dialog->reject(); return;
            }
            largeCheckpoint("checking deferred selection redraw");
            if (!verifyDeferredSelectionRedraw(symbolicTree, "//Node/ISPAStress/Field")) {
                dialog->reject(); return;
            }
            dialog->reject();
            pass("Actual 3D selection, deselection, background gestures and deferred redraw");
            return;
        }
        if (large) {
            largeCheckpoint("verifying multi-selection");
            if (!verifyMultipleSelection(symbolicTree, surfaces, addFront, addBack, removeAll)) {
                dialog->reject(); return;
            }
            largeCheckpoint("multi-selection passed; adding large group");
            if (!selectSymbolic("//Node/ISPAStress/Field")) { dialog->reject(); return; }
            addFront->click();
            if (surfaces->rowCount() != 1024) {
                fail("Large group did not add exactly 1024 front sides: " + status->text()); dialog->reject(); return;
            }
            addFront->click(); // Duplicate group addition must do nothing.
            if (surfaces->rowCount() != 1024) {
                fail("Duplicate group addition changed selection size"); dialog->reject(); return;
            }
            addBack->click();
            if (surfaces->rowCount() != 2048 || !selectionCount->text().contains("2,048")) {
                fail("Large group did not add 1024 independent back sides with a grouped count"); dialog->reject(); return;
            }
            QSet<QString> keys;
            for (int row = 0; row < surfaces->rowCount(); ++row) {
                const QString url = surfaces->item(row, 0)->text();
                const QString side = surfaces->item(row, 1)->text();
                if (!url.startsWith("//Node/ISPAStress/Field/") ||
                    (side != "front" && side != "back")) {
                    fail("Large group selection has a non-descendant or invalid side"); dialog->reject(); return;
                }
                keys.insert(url + " " + side);
            }
            if (keys.size() != 2048) {
                fail("Large group selection has repeated oriented surfaces"); dialog->reject(); return;
            }
            largeCheckpoint("saving 2048 oriented targets");
            acceptFilePicker(save, jobPath);
            if (m_finished || !QFileInfo::exists(jobPath)) {
                if (!m_finished) fail("Large group experiment could not be saved");
                dialog->reject(); return;
            }
            removeAll->click();
            largeCheckpoint("reloading 2048 oriented targets");
            acceptFilePicker(load, jobPath);
            if (m_finished || surfaces->rowCount() != 2048) {
                if (!m_finished) fail("Large group experiment round-trip lost targets");
                dialog->reject(); return;
            }
            largeCheckpoint("2048 targets reloaded successfully");
            // The main scene remains editable while configuring ISPA.
            // A renamed group must invalidate its old occurrence URLs before
            // any trace or result delivery, rather than silently tracing it.
            if (!selectSymbolic("//Node/ISPAStress/Field")) { dialog->reject(); return; }
            largeCheckpoint("checking stale targets after rename");
            m_main->SetName("RenamedField");
            run->click();
            if (!resultDirectories().isEmpty() || !status->text().contains("Missing or ambiguous surface URL")) {
                fail("Stale selected URLs were not rejected after a scene edit: " + status->text()); dialog->reject(); return;
            }
            m_data.insert("stale_selection_rejected", true);
            surfaces->selectAll();
            remove->click();
            if (surfaces->rowCount() != 0) {
                fail("Bulk removal left selected surfaces"); dialog->reject(); return;
            }
            m_data.insert("large_group_oriented_surfaces", 2048);
            m_data.insert("job_round_trip", true);
            // The modeless dialog must not retain old scene pointers or
            // experiment selections after a document replacement.
            QPointer<QDialog> old(dialog);
            m_main->Clear();
            if (old) {
                fail("Replacing current scene did not discard old ISPA window"); return;
            }
            m_data.insert("scene_replacement_discards_experiment", true);
            pass("Real symbolic group selection, duplicate prevention, bulk removal and scene replacement");
            return;
        }
        // Empty selection must not launch a save dialog or create a file.
        save->click();
        if (QFileInfo::exists(jobPath) || !status->text().contains("Select at least one")) {
            fail("GUI allowed an empty experiment"); dialog->reject(); return;
        }
        // Select a group via the actual symbolic view and one shape via
        // the existing Coin picking callback. Both feed the same model.
        const QString group = live ? "//Node/ScriptISPA/Receiver" : "//Node";
        if (!selectSymbolic(group)) { dialog->reject(); return; }
        addFront->click();
        addFront->click(); // Deduplicate repeated additions.
        if (surfaces->rowCount() != 1 || surfaces->item(0, 0)->text() != target ||
            surfaces->item(0, 1)->text() != "front") {
            fail("Symbolic group did not add only its unique front side"); dialog->reject(); return;
        }
        if (!selectViaPickingCallback(target)) { dialog->reject(); return; }
        addBack->click();
        if (surfaces->rowCount() != 2 || surfaces->item(1, 0)->text() != target ||
            surfaces->item(1, 1)->text() != "back") {
            fail("3D selection did not add the independent back side"); dialog->reject(); return;
        }
        m_data.insert("existing_selection_paths", true);
        // The ordinary ungrouped input above remains accepted. Reject bad
        // comma grouping, then save an explicitly grouped positive integer.
        rays->setText("20,01");
        save->click();
        if (QFileInfo::exists(jobPath) || !status->text().contains("positive integer")) {
            fail("Malformed grouped ray count was accepted"); dialog->reject(); return;
        }
        rays->setText("20,001");
        acceptFilePicker(save, jobPath);
        if (m_finished) { dialog->reject(); return; }
        if (!QFileInfo::exists(jobPath) || !resultDirectories().isEmpty()) {
            fail("Save experiment as failed or prematurely created results: " + status->text()); dialog->reject(); return;
        }
        // Reload through real controls rather than relying on defaults.
        rays->setText("1");
        seed->setText("0");
        trackers->setChecked(true);
        removeAll->click();
        acceptFilePicker(load, jobPath);
        if (m_finished) { dialog->reject(); return; }
        if (rays->text() != "20,001" || seed->text() != "123456789" || trackers->isChecked() ||
            QFileInfo(output->text()).canonicalFilePath() != QFileInfo(m_outputDir).canonicalFilePath()) {
            fail("Open experiment did not restore parameters and keep results parent: " + status->text());
            dialog->reject(); return;
        }
        run->click();
        if (m_finished) { dialog->reject(); return; }
        const QString resultPath = newResultDirectory({});
        if (results->model()->rowCount() != 2 || resultPath.isEmpty() || !openResults->isEnabled()) {
            fail("GUI did not deliver separate results and job: " + status->text()); dialog->reject(); return;
        }
        QJsonArray rows, exactRows;
        for (int row = 0; row < results->model()->rowCount(); ++row) {
            QJsonArray cells, exactCells;
            for (int col = 0; col < 6; ++col) {
                const QModelIndex cell = results->model()->index(row, col);
                if (!cell.isValid() || !cell.data(Qt::DisplayRole).isValid()) {
                    fail("GUI result table is incomplete"); dialog->reject(); return;
                }
                cells.append(cell.data(Qt::DisplayRole).toString());
                exactCells.append(cell.data(Qt::ToolTipRole).toString());
            }
            rows.append(cells);
            exactRows.append(exactCells);
        }
        m_data.insert("displayed_power_summary", resultSummary->text());
        m_data.insert("displayed_power_summary_exact", resultSummary->toolTip());
        QFile authoritative(QDir(resultPath).filePath("surface-power.json"));
        if (!authoritative.open(QIODevice::ReadOnly)) {
            fail("Cannot open GUI result"); dialog->reject(); return;
        }
        const auto before = authoritative.readAll();
        authoritative.close();

        // The real table must expose typed powers, while filtering affects
        // only presentation and leaves the completed experiment intact.
        const QJsonArray savedRows = QJsonDocument::fromJson(before).object()
            .value("surfaces").toArray();
        const QStringList fields{"incident_w", "absorbed_w", "reflected_w", "transmitted_w"};
        if (savedRows.size() != 2 || resultCount->text() != "2 of 2 sides") {
            fail("Missing ISPA result count"); dialog->reject(); return;
        }
        for (int row = 0; row < 2; ++row) {
            for (int col = 0; col < fields.size(); ++col) {
                const QVariant value = results->model()->index(row, col + 2)
                    .data(SurfacePowerResultsModel::SortRole);
                if (value.metaType().id() != QMetaType::Double || value.toDouble() != savedRows.at(row).toObject()
                    .value(fields.at(col)).toDouble()) {
                    fail("ISPA view does not retain exact numeric powers"); dialog->reject(); return;
                }
            }
        }
        if (copyResults->isEnabled() ||
            !SurfacePowerPresentation::selectedRowsTsv(*results->selectionModel()).isEmpty()) {
            fail("ISPA allows copying without selected result rows"); dialog->reject(); return;
        }
        QStringList headings;
        for (int col = 0; col < results->model()->columnCount(); ++col)
            headings.append(results->model()->headerData(col, Qt::Horizontal, Qt::DisplayRole).toString());
        QStringList exactFront, exactBack;
        for (const auto& cell : exactRows.at(0).toArray()) exactFront.append(cell.toString());
        for (const auto& cell : exactRows.at(1).toArray()) exactBack.append(cell.toString());
        const QString tsvHeader = headings.join('\t') + '\n';

        resultFilter->setText("BACK");
        if (results->model()->rowCount() != 1 || resultCount->text() != "1 of 2 sides" ||
            results->model()->index(0, 1).data().toString() != "back" ||
            surfaces->rowCount() != 2) {
            fail("ISPA filter changed selection or did not match the back side"); dialog->reject(); return;
        }
        results->selectRow(0);
        if (!copyResults->isEnabled() ||
            SurfacePowerPresentation::selectedRowsTsv(*results->selectionModel()) !=
                tsvHeader + exactBack.join('\t')) {
            fail("ISPA filtered-row copy did not preserve the exact selected side"); dialog->reject(); return;
        }
        resultFilter->setText("no such surface");
        if (results->model()->rowCount() != 0 || resultCount->text() != "0 of 2 sides" ||
            copyResults->isEnabled() ||
            !SurfacePowerPresentation::selectedRowsTsv(*results->selectionModel()).isEmpty()) {
            fail("ISPA no-match filter did not report zero rows"); dialog->reject(); return;
        }
        resultFilter->clear();
        results->sortByColumn(SurfacePowerResultsModel::Absorbed, Qt::AscendingOrder);
        const double low = results->model()->index(0, SurfacePowerResultsModel::Absorbed)
            .data(SurfacePowerResultsModel::SortRole).toDouble();
        const double high = results->model()->index(1, SurfacePowerResultsModel::Absorbed)
            .data(SurfacePowerResultsModel::SortRole).toDouble();
        if (low > high || resultCount->text() != "2 of 2 sides" ||
            !authoritative.open(QIODevice::ReadOnly) || authoritative.readAll() != before) {
            fail("ISPA sort/filter changed the archived result or row count"); dialog->reject(); return;
        }
        authoritative.close();

        // Copy multiple rows in visible order, independent of selection order.
        // Test the production serializer without overwriting the user's clipboard.
        results->sortByColumn(SurfacePowerResultsModel::Side, Qt::AscendingOrder);
        results->selectionModel()->select(results->model()->index(1, 0),
            QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        results->selectionModel()->select(results->model()->index(0, 0),
            QItemSelectionModel::Select | QItemSelectionModel::Rows);
        if (!copyResults->isEnabled() ||
            SurfacePowerPresentation::selectedRowsTsv(*results->selectionModel()) !=
                tsvHeader + exactBack.join('\t') + '\n' + exactFront.join('\t') ||
            SurfacePowerPresentation::tsvCell(QStringLiteral("a\tb\"c")) !=
                QStringLiteral("\"a\tb\"\"c\"")) {
            fail("ISPA multi-row TSV copy lost view order or precision"); dialog->reject(); return;
        }
        resultFilter->setText("back");
        resetView->click();
        if (!resultFilter->text().isEmpty() || resultCount->text() != "2 of 2 sides" ||
            results->model()->index(0, 1).data().toString() != "front" ||
            copyResults->isEnabled() || results->selectionModel()->hasSelection() ||
            surfaces->rowCount() != 2 ||
            !authoritative.open(QIODevice::ReadOnly) || authoritative.readAll() != before) {
            fail("ISPA Reset view changed experiment state or did not restore original order");
            dialog->reject(); return;
        }
        authoritative.close();
        m_data.insert("result_copy_and_reset_view_verified", true);

        if (m_mode == "interactive-surface-power") {
            // Exercise the same presentation model at scale without tracing
            // another scene. Values deliberately include rounded ties and
            // differing digit counts to catch formatted-string sorting.
            QJsonArray fixture;
            for (int i = 0; i < 2048; ++i) {
                const double watts = i == 0 ? 2.0 : i == 1 ? 10.0 :
                    i == 2 ? 10.001 : i == 3 ? 10.002 : 1000.0 + i;
                fixture.append(QJsonObject{
                    {"surface_url", i == 0 ? QString("//Node/Test/[H0]") :
                     QString("//Node/Test/H%1").arg(i)}, {"side", i % 2 ? "back" : "front"},
                    {"incident_w", watts}, {"absorbed_w", watts},
                    {"reflected_w", watts}, {"transmitted_w", watts}});
            }
            SurfacePowerResultsModel model;
            SurfacePowerResultsProxy proxy;
            proxy.setSourceModel(&model);
            model.setResults(fixture);
            for (int col = SurfacePowerResultsModel::Incident;
                 col < SurfacePowerResultsModel::ColumnCount; ++col) {
                proxy.sort(col, Qt::AscendingOrder);
                if (proxy.rowCount() != 2048 ||
                    proxy.index(0, col).data(SurfacePowerResultsModel::SortRole).toDouble() != 2.0 ||
                    proxy.index(1, col).data(SurfacePowerResultsModel::SortRole).toDouble() != 10.0 ||
                    proxy.index(2, col).data(SurfacePowerResultsModel::SortRole).toDouble() != 10.001 ||
                    proxy.index(3, col).data(SurfacePowerResultsModel::SortRole).toDouble() != 10.002 ||
                    proxy.index(2, col).data().toString() != proxy.index(3, col).data().toString()) {
                    fail("ISPA numeric sort failed across 2048 presentation rows"); dialog->reject(); return;
                }
                proxy.sort(col, Qt::DescendingOrder);
                if (proxy.index(0, col).data(SurfacePowerResultsModel::SortRole).toDouble() != 3047.0) {
                    fail("ISPA descending numeric sort failed"); dialog->reject(); return;
                }
            }
            proxy.setFilterFixedString("[h0]");
            if (proxy.rowCount() != 1 || proxy.index(0, 0).data().toString() != "//Node/Test/[H0]") {
                fail("ISPA filter did not treat the URL as literal text"); dialog->reject(); return;
            }
            proxy.setFilterFixedString("BACK");
            if (proxy.rowCount() != 1024 || model.rowCount() != 2048 ||
                model.index(0, 0).data().toString() != "//Node/Test/[H0]") {
                fail("ISPA presentation filter changed scientific source rows"); dialog->reject(); return;
            }
            proxy.setFilterFixedString("");
            proxy.sort(-1);
            if (proxy.rowCount() != 2048 || proxy.index(0, 0).data().toString() != "//Node/Test/[H0]" ||
                proxy.index(2047, 0).data().toString() != "//Node/Test/H2047") {
                fail("ISPA source order could not be restored"); dialog->reject(); return;
            }
            m_data.insert("typed_result_model_2048_rows", true);
        }
        m_data.insert("result_filter_and_numeric_sort", true);
        // Keep a filter active to verify a successful rerun resets the view.
        resultFilter->setText("back");
        // Re-run the same experiment without entering a different folder.
        auto previous = resultDirectories();
        run->click();
        if (m_finished) { dialog->reject(); return; }
        const QString repeatPath = newResultDirectory(previous);
        if (repeatPath.isEmpty() || repeatPath == resultPath || results->model()->rowCount() != 2 ||
            !resultFilter->text().isEmpty() || resultCount->text() != "2 of 2 sides" ||
            results->model()->index(0, 1).data().toString() != "front") {
            fail("Repeated analysis did not create an independent results folder"); dialog->reject(); return;
        }

        // Exercise post-run controls. Opening the archived job must restore
        // the experiment but never cause reuse of its completed directory.
        acceptFilePicker(load, QDir(resultPath).filePath("job.json"));
        if (m_finished) { dialog->reject(); return; }
        if (!surfaces->isVisible() ||
            QFileInfo(output->text()).canonicalFilePath() != QFileInfo(m_outputDir).canonicalFilePath()) {
            fail("Archived experiment did not reopen with the remembered parent"); dialog->reject(); return;
        }
        surfaces->selectRow(1);
        remove->click();
        if (surfaces->rowCount() != 1 || surfaces->item(0, 1)->text() != "front") {
            fail("Removing the back side did not retain the front side"); dialog->reject(); return;
        }
        if (!selectSymbolic(target)) { dialog->reject(); return; }
        addBack->click();
        if (surfaces->rowCount() != 2 || surfaces->item(1, 1)->text() != "back") {
            fail("Cannot re-add back after a run"); dialog->reject(); return;
        }
        surfaces->selectRow(1);
        remove->click();
        previous = resultDirectories();
        run->click();
        if (m_finished) { dialog->reject(); return; }
        const QString frontPath = newResultDirectory(previous);
        if (results->model()->rowCount() != 1 || frontPath.isEmpty()) {
            fail("Changed selection did not produce a new one-sided result: " + status->text()); dialog->reject(); return;
        }
        const QJsonArray firstFront = rows.at(0).toArray();
        const QJsonArray firstFrontExact = exactRows.at(0).toArray();
        for (int col = 0; col < 6; ++col) {
            const QModelIndex cell = results->model()->index(0, col);
            if (!cell.isValid() ||
                cell.data(Qt::DisplayRole).toString() != firstFront.at(col).toString() ||
                cell.data(Qt::ToolTipRole).toString() != firstFrontExact.at(col).toString()) {
                fail("Front-only rerun differs from first front result"); dialog->reject(); return;
            }
        }
        // Remove all affects only the next experiment, not completed files.
        editSelection->click();
        removeAll->click();
        if (surfaces->rowCount() != 0) {
            fail("Remove all left an oriented surface included"); dialog->reject(); return;
        }
        previous = resultDirectories();
        run->click();
        if (resultDirectories() != previous || results->model()->rowCount() != 1 ||
            !authoritative.open(QIODevice::ReadOnly) || authoritative.readAll() != before) {
            fail("Empty or changed selection damaged previous results"); dialog->reject(); return;
        }
        authoritative.close();
        m_data.insert("selection_reused_after_run", true);
        m_data.insert("unsaved_script_scene", live);
        m_data.insert("modified_saved_scene", modified);
        m_data.insert("displayed_surface_power_rows", rows);
        m_data.insert("displayed_surface_power_exact_rows", exactRows);
        m_data.insert("job_round_trip", true);
        m_data.insert("automatic_distinct_directories", true);
        m_data.insert("first_result_dir", resultPath);
        m_data.insert("repeat_result_dir", repeatPath);
        m_data.insert("front_result_dir", frontPath);
        dialog->accept();
        pass("Real surface power dialog saved, loaded and repeated experiments with distinct folders");
    }

    QPointer<MainWindow> m_main;
    QString m_mode, m_report, m_outputDir, m_scriptFile;
    QElapsedTimer m_stageClock;
    QJsonArray m_stageHistory;
    QJsonObject m_data;
    std::function<void()> m_afterRay;
    bool m_finished = false;
    bool m_rayDialogConfigured = false;
    bool m_rayExport = false;
    unsigned m_seed = 0;
};

} // namespace

void installNativeGuiAcceptance(MainWindow* mainWindow)
{
    const QString report = qEnvironmentVariable("TONATIUHPP_NATIVE_GUI_REPORT");
    if (report.isEmpty()) return; // No effect during normal operation.
    const QString mode = qEnvironmentVariable("TONATIUHPP_NATIVE_GUI_MODE");
    const QString outputDir = qEnvironmentVariable("TONATIUHPP_NATIVE_GUI_EXPORT_DIR");
    const QString script = qEnvironmentVariable("TONATIUHPP_NATIVE_GUI_SCRIPT");
    auto* test = new InteractiveAcceptance(mainWindow, mode, report, outputDir, script);
    QTimer::singleShot(200, [test] { test->start(); });
}
