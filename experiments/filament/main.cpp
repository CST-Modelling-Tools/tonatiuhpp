#include "FieldScene.h"
#include "FilamentBackend.h"
#include "SnapshotFile.h"
#include "../renderer/SnapshotView.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPlatformSurfaceEvent>
#include <QQuaternion>
#include <QSaveFile>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace visualization;

namespace {

struct Settings {
    int count = 10000;
    bool shadows = true;
    bool fixture = false;
    bool stable = true;
    int mapSize = 2048;
    int cascades = 4;
    int frames = 60;
    int warmup = 30;
    GraphicsApi backend = GraphicsApi::Auto;
    QString output;
    QString snapshot;
    bool reflectiveMirrors=true;
    bool savedCamera=false;
    bool follow=false;
    QString aa = "none";
};

QString backendName(GraphicsApi api)
{
    switch (api) {
    case GraphicsApi::OpenGL: return "opengl";
    case GraphicsApi::Vulkan: return "vulkan";
    case GraphicsApi::Metal: return "metal";
    default: return "unsupported";
    }
}

Antialiasing aaMode(const QString& aa)
{
    if (aa=="msaa4") return Antialiasing::Msaa4;
    if (aa=="msaa8") return Antialiasing::Msaa8;
    if (aa=="post") return Antialiasing::Post;
    if (aa=="fxaa") return Antialiasing::Fxaa;
    if (aa=="taa") return Antialiasing::Taa;
    return Antialiasing::None;
}

class Viewer final : public QWindow
{
public:
    explicit Viewer(Settings settings)
        : options_(std::move(settings)),
          field_(options_.snapshot.isEmpty() ? std::optional<field_scene::FieldScene>(
              options_.fixture ? field_scene::FieldScene::fixture() : field_scene::FieldScene::grid(options_.count)) : std::nullopt),
          native_(options_.snapshot.isEmpty() ? nullptr : std::make_unique<SnapshotFile>(readSnapshot(options_.snapshot))),
          snapshotView_(native_ ? std::make_unique<SnapshotView>(native_->scene,native_->authoredCount) : nullptr),
          session_(std::make_unique<RendererSession>(field_ ? makeFilamentBackend(surface(),*field_) : makeFilamentBackend(surface(),snapshotView_->center(),native_->terrain,options_.reflectiveMirrors))),
          shadows_(options_.shadows), savedMode_(options_.savedCamera)
    {
        resize(1103,750);
        if (savedMode_ && (!native_ || !native_->world.camera))
            throw std::invalid_argument("Saved camera unavailable; use --camera orbit");
        if (options_.fixture) orbit_ = 25;
        updateTitle();
        startup_.start();
        if (options_.follow) {
            observedDigest_=native_->sourceDigest;
            followTimer_.setInterval(400);
            connect(&followTimer_,&QTimer::timeout,this,[this]{ pollSnapshot(); });
            followTimer_.start();
        }
    }

    ~Viewer() override { release(); }

protected:
    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::UpdateRequest) {
            if (isExposed() && !finished_) {
                try {
                    if (session_->state()==SessionState::Fresh) initialize(options_.backend);
                    render();
                    if (!finished_) requestUpdate();
                } catch (const std::exception& error) {
                    qCritical() << error.what();
                    abortRun();
                } catch (...) {
                    qCritical() << "Renderer reported an initialization/render error";
                    abortRun();
                }
            }
            return true;
        }
        if (e->type() == QEvent::PlatformSurface &&
            static_cast<QPlatformSurfaceEvent*>(e)->surfaceEventType() ==
                QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
            release(); // destroy native swapchain while native surface is alive
        }
        return QWindow::event(e);
    }

    void exposeEvent(QExposeEvent*) override
    {
        if (isExposed() && !finished_) requestUpdate();
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        if (benchmark() || e->button() != Qt::LeftButton) return;
        dragging_ = true;
        press_ = e->position();
        savedOrbit_ = orbit_;
        savedElevation_ = elevation_;
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (benchmark() || !dragging_ || savedMode_) return;
        const auto d = e->position()-press_;
        if (std::abs(d.x())+std::abs(d.y())>3) {
            orbit_ = savedOrbit_-d.x()*0.3;
            elevation_ = std::clamp(savedElevation_+d.y()*0.3,12.0,89.0);
        }
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (benchmark() || !dragging_ || e->button()!=Qt::LeftButton) return;
        dragging_ = false;
        const auto d = e->position()-press_;
        if (std::abs(d.x())+std::abs(d.y())<=3 && session_->state()==SessionState::Ready) {
            if (width() <= 0 || height() <= 0) return;
            try {
                // Match the native renderer's actual rounded device viewport.
                const auto w=std::uint32_t(snapshotView_ ? qRound(width()*devicePixelRatio()) : width());
                const auto h=std::uint32_t(snapshotView_ ? qRound(height()*devicePixelRatio()) : height());
                if (!w || !h) return;
                const auto camera=cameraState({w,h});
                const auto ray = cameraPickRay(camera,{w,h},
                    e->position().x()*w/width(),e->position().y()*h/height());
                if (snapshotView_) {
                    const auto cosAngle=dot(ray.direction,normalized(camera.target-camera.eye));
                    selected_=snapshotView_->pick(ray,camera.nearPlane/cosAngle,camera.farPlane/cosAngle);
                } else {
                    selected_ = field_->pick(field_scene::renderVector(ray.origin),
                                            field_scene::renderVector(ray.direction));
                }
                session_->setSelection(selected_);
                updateTitle();
            } catch (const std::exception& error) {
                qCritical() << error.what();
                abortRun();
            }
        }
    }

    void wheelEvent(QWheelEvent* e) override
    {
        if (!benchmark() && !savedMode_)
            zoom_ = std::clamp(zoom_*std::pow(0.85,e->angleDelta().y()/120.0),0.12,4.0);
    }

    void keyPressEvent(QKeyEvent* e) override
    {
        if (benchmark() || session_->state()!=SessionState::Ready) return;
        if (e->key()==Qt::Key_S) {
            shadows_ = !shadows_;
            try {
                session_->setShadows(shadows_);
                updateTitle();
            } catch (const std::exception& error) {
                qCritical() << error.what();
                abortRun();
            }
        } else if (native_ && e->key()==Qt::Key_C && !e->isAutoRepeat()) {
            if (savedMode_) {
                savedMode_=false;
                dragging_=false;
                updateTitle();
            } else if (!native_->world.camera) {
                qWarning() << "Saved camera unavailable; re-export a scene with camera values";
            } else {
                try {
                    (void)snapshotView_->savedCamera(*native_->world.camera,viewportForValidation());
                    savedMode_=true;
                    dragging_=false;
                    updateTitle();
                } catch (const std::exception& error) {
                    qWarning() << "Saved camera rejected:" << error.what();
                }
            }
        } else if (native_ && !savedMode_ && e->key()==Qt::Key_P && !e->isAutoRepeat()) {
            projection_=projection_==Projection::Perspective ? Projection::Orthographic : Projection::Perspective;
            updateTitle();
        } else if (native_ && e->key()==Qt::Key_L && !e->isAutoRepeat()) {
            reloadSnapshot();
        } else if (!savedMode_ && e->key()==Qt::Key_R) {
            orbit_ = options_.fixture ? 25 : 0;
            elevation_ = 55;
            zoom_ = 1;
        }
    }

private:
    FilamentSurface surface() {
        return {[this]{ return reinterpret_cast<void*>(winId()); },QCoreApplication::applicationDirPath()};
    }
    bool benchmark() const { return !options_.output.isEmpty(); }
    void updateTitle()
    {
        if (native_) {
            QString selection="No selection";
            if (selected_) {
                const auto* i=native_->scene.find(*selected_);
                if (i) selection=QString("#%1 %2").arg(qulonglong(*selected_))
                    .arg(native_->urls.at(qsizetype(i-native_->scene.instances().data())));
            }
            setTitle(QString("Tonatiuh++ | Native snapshot | %1 surfaces | visual shadows %2 | mirrors %3 | %4 %5 | %6 | rev %7%8 | C / S / R / P / L")
                .arg(qulonglong(native_->authoredCount)).arg(shadows_ ? "on" : "off")
                .arg(options_.reflectiveMirrors ? "reflective" : "matte")
                .arg(savedMode_ ? "saved" : "orbit")
                .arg((savedMode_ ? native_->world.camera->perspective :
                      projection_==Projection::Perspective) ? "perspective" : "orthographic")
                .arg(selection).arg(qulonglong(revision_))
                .arg(options_.follow ? (stale_ ? " | LIVE STALE" : " | LIVE") : ""));
            return;
        }
        setTitle(QString("Tonatiuh++ | Filament prototype | %1 mirrors | shadows %2 | AA %3 | %4 | drag / wheel / S / R")
             .arg(qulonglong(field_->panelCount())).arg(shadows_ ? "on" : "off").arg(options_.aa)
             .arg(!selected_ ? "No selection" : QString("H%1").arg(qulonglong(*selected_))));
    }

    Viewport viewportForValidation() const
    {
        return {std::uint32_t(std::max(1,qRound(width()*devicePixelRatio()))),
                std::uint32_t(std::max(1,qRound(height()*devicePixelRatio())))};
    }

    CameraState cameraState(Viewport viewport) const
    {
        if (savedMode_) return snapshotView_->savedCamera(*native_->world.camera,viewport);
        return snapshotView_ ? snapshotView_->camera(orbit_,elevation_,zoom_,projection_) : orbitCamera(field_->span(),orbit_,elevation_,zoom_);
    }

    void pollSnapshot()
    {
        if (finished_ || !isExposed() || session_->state()==SessionState::Fresh) return;
        const QFileInfo file(options_.snapshot);
        const auto modified=file.lastModified();
        const auto size=file.size();
        // Atomic replacement normally changes mtime or size. Periodically
        // hash even unchanged metadata, including coarse timestamp filesystems.
        if (modified==observedModified_ && size==observedSize_ && ++polls_<12) return;
        observedModified_=modified;
        observedSize_=size;
        polls_=0;
        reloadSnapshot(true);
    }

    void reloadSnapshot(bool automatic=false)
    {
        // Explicit reload of a complete, read-only snapshot. Keep the current
        // native resources alive until the candidate parses, validates and
        // produces a camera/picking view. Never re-use ordinal IDs.
        std::unique_ptr<SnapshotFile> next;
        std::unique_ptr<SnapshotView> nextView;
        std::unique_ptr<RendererSession> nextSession;
        std::optional<OccurrenceId> nextSelection;
        const auto api=session_->capabilities().resolvedApi;
        bool read=false;
        try {
            const auto bytes=readSnapshotBytes(options_.snapshot);
            read=true;
            const auto digest=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
            if (automatic && digest==observedDigest_) return;
            observedDigest_=digest;
            next=std::make_unique<SnapshotFile>(parseSnapshot(bytes));
            if (next->nonCameraDigest==native_->nonCameraDigest) {
                if (savedMode_) {
                    if (!next->world.camera) throw std::invalid_argument("Candidate has no saved camera");
                    (void)snapshotView_->savedCamera(*next->world.camera,viewportForValidation());
                }
                // The live backend and picking view borrow the existing scene.
                // Keep both alive, and update presentation camera only.
                native_->world.camera=next->world.camera;
                native_->sourceDigest=next->sourceDigest;
                stale_=false;
                ++revision_;
                updateTitle();
                qInfo() << "Camera-only revision accepted (GPU scene retained):" << qulonglong(revision_);
                return;
            }
            nextView=std::make_unique<SnapshotView>(next->scene,next->authoredCount);
            if (savedMode_) {
                if (!next->world.camera) throw std::invalid_argument("Candidate has no saved camera; switch to orbit before reload");
                (void)nextView->savedCamera(*next->world.camera,viewportForValidation());
            } else {
                (void)nextView->camera(orbit_,elevation_,zoom_,projection_);
            }
            // Live topology edits can reuse a URL; until canonical persistent
            // identity exists, clear all live selections on a full revision.
            if (!options_.follow)
                nextSelection=remapSelection(native_->scene,native_->hints,next->scene,next->hints,selected_);
            nextSession=std::make_unique<RendererSession>(
                makeFilamentBackend(surface(),nextView->center(),next->terrain,options_.reflectiveMirrors));
        } catch (const std::exception& error) {
            if (options_.follow) {
                if (!read) observedDigest_.clear();
                if (!stale_) qWarning() << "Live snapshot rejected; last valid revision retained:" << error.what();
                stale_=true;
                updateTitle();
            } else {
                qWarning() << "Snapshot reload rejected; previous revision retained:" << error.what();
            }
            return;
        }

        // Do not create two engines/swapchains for the same native window.
        // On GPU assembly failure after teardown, exit visibly rather than
        // pretending the old revision remains renderable.
        try {
            session_->close();
            session_=std::move(nextSession);
            snapshotView_=std::move(nextView);
            native_=std::move(next);
            const bool hadSelection=bool(selected_);
            selected_=nextSelection;
            dragging_=false;
            initialize(api);
            session_->setSelection(selected_);
            stale_=false;
            ++revision_;
            updateTitle();
            qInfo() << "Snapshot reload accepted; revision" << qulonglong(revision_)
                    << (selected_ ? "selection matched by unique URL and shape type" :
                        hadSelection ? "selection cleared (live topology or unresolved correspondence)" : "no selection");
        } catch (const std::exception& error) {
            qCritical() << "Snapshot reload GPU initialization failed:" << error.what();
            abortRun();
        }
    }

    void initialize(GraphicsApi api)
    {
        QElapsedTimer build;
        build.start();
        // Keep the accepted M2 light exactly, including Qt's grid quaternion.
        // Convert its ray propagation direction to canonical Z-up coordinates.
        field::Vec sun;
        if (options_.fixture) sun=field::unit({0,-1,1});
        else {
            const auto v=QQuaternion::fromEulerAngles(-45,-35,0).rotatedVector({0,0,-1});
            sun={v.x(),v.y(),v.z()};
        }
        if (savedMode_) (void)cameraState(viewportForValidation());
        session_->initialize(native_ ? native_->scene : field_->snapshot(),
                            {api,aaMode(options_.aa),shadows_,options_.stable,
                             options_.mapSize,options_.cascades},
                            native_ ? native_->world.illumination() : Illumination{field_scene::canonical(sun),100000.f,12000.f});
        const auto stats=session_->report();
        assemblyMs_=build.nsecsElapsed()/1e6;
        qInfo() << "Resolved Filament backend:" << backendName(session_->capabilities().resolvedApi);
        if (native_) {
            if (stats.instances!=native_->scene.instances().size())
                throw std::runtime_error("Snapshot occurrence count mismatch");
            qInfo() << "Native snapshot:" << native_->authoredCount << "authored surface occurrences,"
                    << native_->scene.meshes().size() << "display meshes; assembly ms:" << assemblyMs_;
            std::size_t mirrorCount=0;
            for (std::size_t k=0;k<native_->authoredCount;++k) {
                const auto& instance=native_->scene.instances()[k];
                if (reflectiveFinish(native_->scene.appearances()[instance.appearance])) ++mirrorCount;
            }
            qInfo() << "Mirror display candidates:" << mirrorCount
                    << "finish:" << (options_.reflectiveMirrors ? "reflective" : "matte comparison");
            qInfo() << "World fill:" << native_->terrain.fill << "grid:" << native_->world.terrain.grid
                    << "bounds (m):" << native_->terrain.origin.x << native_->terrain.origin.y
                    << native_->terrain.origin.z << "size:" << native_->terrain.width << native_->terrain.height;
            if (native_->world.camera) {
                const auto& c=*native_->world.camera;
                qInfo() << "Saved camera position (m):" << c.position.x << c.position.y << c.position.z
                        << "azimuth/elevation (deg):" << c.azimuth << c.elevation
                        << "projection:" << (c.perspective ? "perspective" : "orthographic")
                        << "angle:" << c.angle << "orthographic height:" << c.orthographicHeight;
            } else {
                qInfo() << "Saved camera unavailable (orbit only)";
            }
            qInfo() << "Sun azimuth/elevation (deg):" << native_->world.azimuth << native_->world.elevation
                    << "saved transforms; visual intensity only; no tracker solving or optical tracing.";
            return;
        }
        qInfo() << "Heliostats:" << field_->panelCount() << "instance capacity:"
                << session_->capabilities().instanceBatchCapacity
                << "spatial batches:" << stats.batches << "assembly ms:" << assemblyMs_;
        if (options_.fixture) {
            qInfo() << "Reference: H0 ground shadow center (0,0,0), size 6 x 4.28 m;";
            qInfo() << "H1 is shaded by H0 over" << field::fixtureOverlapArea()
                    << "m2 of" << 6*4.28 << "m2 (76.64%); H2 unshaded.";
        }
    }

    void render()
    {
        if (width()<=0 || height()<=0) return;
        const auto w = std::uint32_t(qRound(width()*devicePixelRatio()));
        const auto h = std::uint32_t(qRound(height()*devicePixelRatio()));
        if (!w || !h) return;
        if (session_->submit(cameraState({w,h}),{w,h})==FrameResult::Deferred) {
            ++skipped_;
            return;
        }
        if (!benchmark()) return;
        if (!interval_.isValid()) {
            firstFrameMs_ = startup_.nsecsElapsed()/1e6;
            // Pure reference pick against precisely the same synthetic transforms.
            const auto& instance = field_->panel(field_->panelCount()/2);
            const auto p = field_scene::renderVector(instance.transform.origin);
            pickVerified_ = field_->pick(p+field::Vec{0,100,0},{0,-1,0}) == instance.id;
            interval_.start();
        } else {
            const qint64 ns = interval_.nsecsElapsed();
            interval_.restart();
            if (++intervals_>options_.warmup) samples_.append(double(ns));
            if (samples_.size()==options_.frames) {
                finish(w,h);
                return;
            }
        }
        orbit_ = 0.15*(intervals_+1);
    }

    void finish(std::uint32_t w,std::uint32_t h)
    {
        finished_ = true;
        session_->flush();
        const auto stats=session_->report();
        const auto caps=session_->capabilities();
        const bool passed = stats.instances==field_->panelCount() && pickVerified_ &&
                            stats.shadowingEnabled==options_.shadows && stats.aaConfigured;
        // Linux Qt is built with libstdc++, but Filament uses libc++.
        // Avoid QJsonObject's initializer_list<std::pair<...>> constructor
        // (its exported symbol depends on the standard library ABI).
        QJsonObject report;
        report.insert(QStringLiteral("schema"),"tonatiuhpp.filament-prototype.v2");
        report.insert(QStringLiteral("status"),passed ? "PASS" : "FAIL");
        report.insert(QStringLiteral("mirror_count"),int(stats.instances));
        report.insert(QStringLiteral("shadows_requested"),options_.shadows);
        report.insert(QStringLiteral("shadowing_enabled"),stats.shadowingEnabled);
        report.insert(QStringLiteral("aa_mode"),options_.aa);
        report.insert(QStringLiteral("aa_configured"),stats.aaConfigured);
        report.insert(QStringLiteral("msaa_configured_samples"),stats.msaaConfiguredSamples);
        report.insert(QStringLiteral("fxaa_enabled"),stats.fxaaEnabled);
        report.insert(QStringLiteral("taa_enabled"),stats.taaEnabled);
        report.insert(QStringLiteral("post_processing"),stats.postProcessing);
        report.insert(QStringLiteral("backend"),backendName(caps.resolvedApi));
        report.insert(QStringLiteral("qt_version"),qVersion());
        report.insert(QStringLiteral("sdk_target"),"v1.82.0");
        report.insert(QStringLiteral("shadow_map_size"),options_.mapSize);
        report.insert(QStringLiteral("shadow_cascades"),options_.cascades);
        report.insert(QStringLiteral("stable_shadows"),options_.stable);
        report.insert(QStringLiteral("batch_capacity"),double(caps.instanceBatchCapacity));
        report.insert(QStringLiteral("batch_count"),double(stats.batches));
        report.insert(QStringLiteral("matrix_payload_bytes"),double(stats.matrixPayloadBytes));
        report.insert(QStringLiteral("assembly_ms"),assemblyMs_);
        report.insert(QStringLiteral("first_submit_ms"),firstFrameMs_);
        report.insert(QStringLiteral("width_px"),int(w));
        report.insert(QStringLiteral("height_px"),int(h));
        report.insert(QStringLiteral("cpu_pick_verified"),pickVerified_);
        report.insert(QStringLiteral("skipped_begin_frame"),double(skipped_));
        report.insert(QStringLiteral("warmup_intervals"),options_.warmup);
        report.insert(QStringLiteral("frame_ns"),samples_);
        report.insert(QStringLiteral("measurement"),"GUI interval between successful endFrame submissions; includes event pacing; not GPU time or display presentation");
        QSaveFile file(options_.output);
        const auto data = QJsonDocument(report).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(data)!=data.size() || !file.commit()) {
            qCritical() << "Cannot write report:" << file.errorString();
            QCoreApplication::exit(2);
            return;
        }
        QCoreApplication::exit(passed ? 0 : 1);
    }

    void abortRun()
    {
        finished_ = true;
        QCoreApplication::exit(2);
    }

    void release()
    {
        session_->close();
        finished_=true;
    }

    QTimer followTimer_;
    QByteArray observedDigest_;
    QDateTime observedModified_;
    qint64 observedSize_=-1;
    int polls_=0;
    bool stale_=false;
    Settings options_;
    std::optional<field_scene::FieldScene> field_;
    std::unique_ptr<SnapshotFile> native_;
    std::unique_ptr<SnapshotView> snapshotView_;
    std::unique_ptr<RendererSession> session_; // destroyed before the borrowed snapshot
    Projection projection_=Projection::Perspective;
    std::uint64_t revision_=1;
    bool shadows_, savedMode_=false, finished_=false, dragging_=false, pickVerified_=false;
    double orbit_=0,elevation_=55,zoom_=1,savedOrbit_=0,savedElevation_=55;
    QPointF press_;
    std::optional<OccurrenceId> selected_;
    int intervals_=0;
    std::size_t skipped_=0;
    double assemblyMs_=0,firstFrameMs_=0;
    QElapsedTimer startup_,interval_;
    QJsonArray samples_;

};

} // namespace

int main(int argc,char** argv)
{
    QGuiApplication app(argc,argv);
    QCommandLineParser parser;
    parser.setApplicationDescription("Isolated Filament heliostat visualization experiment");
    parser.addHelpOption();
    parser.addOptions({
        QCommandLineOption(QStringLiteral("snapshot"),"Render a native snapshot (interactive; C camera mode, P projection, L reload).","path"),
        QCommandLineOption(QStringLiteral("follow"),"Automatically follow atomic live snapshot revisions."),
        QCommandLineOption(QStringLiteral("camera"),"Native camera mode: orbit/saved.","mode","orbit"),
        QCommandLineOption(QStringLiteral("mirror-finish"),"Native mirror display: reflective/matte.","mode","reflective"),
        QCommandLineOption(QStringLiteral("count"),"Grid mirror count.","N","10000"),
        QCommandLineOption(QStringLiteral("fixture"),"Use analytic three-panel shadow fixture (interactive).","mode","grid"),
        QCommandLineOption(QStringLiteral("shadows"),"Enable graphics shadows: on/off.","mode","on"),
        QCommandLineOption(QStringLiteral("aa"),"Antialiasing: none/msaa4/msaa8/post/fxaa/taa.","mode","none"),
        QCommandLineOption(QStringLiteral("backend"),"Graphics backend: auto/opengl/vulkan/metal.","api","auto"),
        QCommandLineOption(QStringLiteral("stable"),"Stable shadow maps: on/off.","mode","on"),
        QCommandLineOption(QStringLiteral("map-size"),"Shadow map resolution: 1024/2048/4096.","N","2048"),
        QCommandLineOption(QStringLiteral("cascades"),"Number of directional shadow cascades: 1-4.","N","4"),
        QCommandLineOption(QStringLiteral("frames"),"Measured submission intervals.","N","60"),
        QCommandLineOption(QStringLiteral("warmup"),"Discarded submission intervals.","N","30"),
        QCommandLineOption(QStringLiteral("output"),"New JSON report file; otherwise interactive.","path")
    });
    parser.process(app);
    Settings options;
    bool ok1,ok2,ok3,ok4,ok5;
    options.count = parser.value("count").toInt(&ok1);
    options.frames = parser.value("frames").toInt(&ok2);
    options.warmup = parser.value("warmup").toInt(&ok3);
    options.mapSize = parser.value("map-size").toInt(&ok4);
    options.cascades = parser.value("cascades").toInt(&ok5);
    const auto shadow = parser.value("shadows"),stable = parser.value("stable"),
               backend = parser.value("backend"),fixture = parser.value("fixture");
    options.shadows = shadow=="on";
    options.stable = stable=="on";
    options.fixture = fixture=="shadow";
    options.output = parser.value("output");
    options.snapshot = parser.value("snapshot");
    options.follow=parser.isSet("follow");
    const auto cameraMode=parser.value("camera");
    options.savedCamera=cameraMode=="saved";
    const auto finish=parser.value("mirror-finish");
    options.reflectiveMirrors=finish=="reflective";
    options.aa = parser.value("aa");
    if (!ok1 || !ok2 || !ok3 || !ok4 || !ok5 ||
        options.count<1 || options.count>1000000 ||
        options.frames<1 || options.frames>10000 || options.warmup<5 || options.warmup>10000 ||
        (options.mapSize!=1024 && options.mapSize!=2048 && options.mapSize!=4096) ||
        options.cascades<1 || options.cascades>4 ||
        (options.aa!="none" && options.aa!="msaa4" && options.aa!="msaa8" &&
         options.aa!="post" && options.aa!="fxaa" && options.aa!="taa") ||
        (shadow!="on" && shadow!="off") || (stable!="on" && stable!="off") ||
        (fixture!="grid" && fixture!="shadow") || (options.fixture && parser.isSet("output")) ||
        (finish!="reflective" && finish!="matte") ||
        (cameraMode!="orbit" && cameraMode!="saved") ||
        ((parser.isSet("camera") || options.follow) && !parser.isSet("snapshot")) ||
        (parser.isSet("mirror-finish") && !parser.isSet("snapshot")) ||
        (parser.isSet("snapshot") && (options.snapshot.isEmpty() || parser.isSet("count") ||
         parser.isSet("fixture") || parser.isSet("output"))) ||
        (parser.isSet("output") && (options.output.isEmpty() || QFileInfo::exists(options.output))))
        parser.showHelp(2);
    if (backend=="opengl") options.backend = GraphicsApi::OpenGL;
    else if (backend=="vulkan") options.backend = GraphicsApi::Vulkan;
    else if (backend=="metal") options.backend = GraphicsApi::Metal;
    else if (backend!="auto") parser.showHelp(2);
    try {
#if defined(Q_OS_LINUX)
    if (QGuiApplication::platformName()!="xcb")
        throw std::runtime_error("Filament native window requires QT_QPA_PLATFORM=xcb");
#endif
    Viewer viewer(options);
    // Use Qt's integer timer API: Qt 6.10 singleShot passes std::chrono
    // types through the binary boundary, incompatible with the Linux
    // Filament SDK's libc++ and the prebuilt Qt kit's libstdc++.
    QTimer benchmarkTimeout;
    if (!options.output.isEmpty()) {
        benchmarkTimeout.setSingleShot(true);
        QObject::connect(&benchmarkTimeout,&QTimer::timeout,&app,&QCoreApplication::quit);
        benchmarkTimeout.start(600000);
    }
    viewer.show();
    const int result = app.exec();
    // Closing a benchmark window or internal timeout without evidence is failure.
    if (!options.output.isEmpty() && !QFileInfo::exists(options.output)) return 2;
    return result;
    } catch (const std::exception& error) {
        qCritical() << error.what();
        return 2;
    }
}
