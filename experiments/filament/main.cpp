#include "FieldGeometry.h"

#include <filament/Box.h>
#include <filament/Camera.h>
#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/IndirectLight.h>
#include <filament/InstanceBuffer.h>
#include <filament/LightManager.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderableManager.h>
#include <filament/Renderer.h>
#include <filament/Scene.h>
#include <filament/SwapChain.h>
#include <filament/TransformManager.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <math/mat4.h>
#include <utils/EntityManager.h>

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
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

using namespace filament;
using namespace filament::math;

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
    Engine::Backend backend = Engine::Backend::DEFAULT;
    QString output;
    QString aa = "none";
};

float3 toFloat(field::Vec v) { return {float(v.x), float(v.y), float(v.z)}; }
double3 toDouble(field::Vec v) { return {v.x,v.y,v.z}; }

mat4f transform(const field::Panel& p, double offset = 0,
                double xScale = 1, double yScale = 1)
{
    const auto t = p.tangent();
    const auto n = p.normal();
    const auto c = p.center + n*offset;
    // The local quad lies in XY, front normal +Z. Filament matrices are
    // column-major; explicitly map all three basis vectors and translation.
    return mat4f{float4{float(xScale),0,0,0},
                 float4{toFloat(t*yScale),0},
                 float4{toFloat(n),0},
                 float4{toFloat(c),1}};
}

QString backendName(Engine::Backend backend)
{
    switch (backend) {
    case Engine::Backend::OPENGL: return "opengl";
    case Engine::Backend::VULKAN: return "vulkan";
    case Engine::Backend::METAL: return "metal";
    default: return "unsupported";
    }
}

struct Vertex {
    float x,y,z;
    float tx,ty,tz,tw; // tangent frame quaternion; local X,Y,Z basis is identity
};

Vertex quad[] = {
    {-3,-2.14f,0, 0,0,0,1}, {3,-2.14f,0, 0,0,0,1},
    {3,2.14f,0, 0,0,0,1}, {-3,2.14f,0, 0,0,0,1}
};
std::uint16_t indices[] = {0,1,2,0,2,3};

class Viewer final : public QWindow
{
public:
    explicit Viewer(Settings settings)
        : options_(std::move(settings)),
          field_(options_.fixture ? field::Field::fixture() : field::Field::grid(options_.count)),
          shadows_(options_.shadows)
    {
        resize(1103,750);
        if (options_.fixture) orbit_ = 25;
        updateTitle();
        startup_.start();
    }

    ~Viewer() override { release(); }

protected:
    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::UpdateRequest) {
            if (isExposed() && !finished_) {
                try {
                    if (!engine_) initialize();
                    render();
                    if (!finished_) requestUpdate();
                } catch (const std::exception& error) {
                    qCritical() << error.what();
                    abortRun();
                } catch (...) {
                    qCritical() << "Filament reported an initialization/render error";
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
        if (benchmark() || !dragging_) return;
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
        if (std::abs(d.x())+std::abs(d.y())<=3 && engine_) {
            if (width() <= 0 || height() <= 0) return;
            const auto eye = eyePosition();
            const auto forward = field::unit(eye*(-1));
            const auto right = field::unit(field::cross(forward,{0,1,0}));
            const auto up = field::cross(right,forward);
            const double tangent = std::tan(26*field::pi/180);
            const double sx = (2*e->position().x()/width()-1)*tangent*width()/height();
            const double sy = (1-2*e->position().y()/height())*tangent;
            selected_ = field::pick(field_,eye,field::unit(forward+right*sx+up*sy));
            updateSelection();
        }
    }

    void wheelEvent(QWheelEvent* e) override
    {
        if (!benchmark())
            zoom_ = std::clamp(zoom_*std::pow(0.85,e->angleDelta().y()/120.0),0.12,4.0);
    }

    void keyPressEvent(QKeyEvent* e) override
    {
        if (benchmark() || !view_) return;
        if (e->key()==Qt::Key_S) {
            shadows_ = !shadows_;
            view_->setShadowingEnabled(shadows_);
            updateTitle();
        } else if (e->key()==Qt::Key_R) {
            orbit_ = options_.fixture ? 25 : 0;
            elevation_ = 55;
            zoom_ = 1;
        }
    }

private:
    bool benchmark() const { return !options_.output.isEmpty(); }
    void updateTitle()
    {
        setTitle(QString("Tonatiuh++ | Filament prototype | %1 mirrors | shadows %2 | AA %3 | %4 | drag / wheel / S / R")
             .arg(qulonglong(field_.panels.size())).arg(shadows_ ? "on" : "off").arg(options_.aa)
             .arg(selected_<0 ? "No selection" : QString("H%1").arg(selected_)));
    }

    field::Vec eyePosition() const
    {
        const double a = orbit_*field::pi/180, b = elevation_*field::pi/180;
        const double radius = field_.span*1.4*zoom_;
        return {radius*std::sin(a)*std::cos(b), radius*std::sin(b),
                radius*std::cos(a)*std::cos(b)};
    }

    utils::Entity entity()
    {
        const auto e = utils::EntityManager::get().create();
        entities_.push_back(e);
        return e;
    }

    int requestedSamples() const
    {
        if (options_.aa=="msaa4") return 4;
        if (options_.aa=="msaa8") return 8;
        return 1;
    }

    bool requestedPostProcessing() const
    {
        return options_.aa=="post" || options_.aa=="fxaa" || options_.aa=="taa";
    }

    bool antialiasingConfigured() const
    {
        const auto& msaa = view_->getMultiSampleAntiAliasingOptions();
        return msaa.enabled == (requestedSamples()>1) &&
               (!msaa.enabled || msaa.sampleCount == requestedSamples()) &&
               view_->getAntiAliasing() == (options_.aa=="fxaa"
                   ? View::AntiAliasing::FXAA : View::AntiAliasing::NONE) &&
               view_->getTemporalAntiAliasingOptions().enabled == (options_.aa=="taa") &&
               view_->isPostProcessingEnabled() == requestedPostProcessing();
    }

    void configureAntialiasing()
    {
        // Keep "none" identical to M2. MSAA can use the intermediate buffer
        // without post-processing in Filament v1.82.0. FXAA/TAA require it;
        // the "post" control isolates its color grading and buffer overhead.
        view_->setPostProcessingEnabled(requestedPostProcessing());
        view_->setAntiAliasing(options_.aa=="fxaa"
            ? View::AntiAliasing::FXAA : View::AntiAliasing::NONE);
        View::MultiSampleAntiAliasingOptions msaa;
        msaa.enabled = requestedSamples()>1;
        msaa.sampleCount = std::uint8_t(requestedSamples());
        msaa.customResolve = false;
        view_->setMultiSampleAntiAliasingOptions(msaa);
        View::TemporalAntiAliasingOptions taa;
        taa.enabled = options_.aa=="taa";
        taa.upscaling = 1.0f; // native viewport, not upscaling
        view_->setTemporalAntiAliasingOptions(taa);
        if (requestedPostProcessing()) view_->setDithering(View::Dithering::NONE);
        if (!antialiasingConfigured())
            throw std::runtime_error("Requested antialiasing configuration was not accepted");
        qInfo() << "AA mode:" << options_.aa
                << "configured MSAA samples:" << (msaa.enabled ? requestedSamples() : 1)
                << "post-processing:" << requestedPostProcessing()
                << "(device may use fewer effective MSAA samples)";
    }

    void initialize()
    {
        QElapsedTimer build;
        build.start();
        // Keep native window integration confined to Qt public APIs. The
        // pinned Filament WGL/Vulkan Win32 implementations accept HWND;
        // Linux xcb/native XID; macOS Metal accepts NSView.
#if defined(Q_OS_LINUX)
        if (QGuiApplication::platformName() != "xcb")
            throw std::runtime_error("M2 Linux native window requires QT_QPA_PLATFORM=xcb (Wayland/XWayland may use xcb)");
#endif
        engine_ = Engine::create(options_.backend);
        if (!engine_) throw std::runtime_error("Cannot initialize Filament engine");
        backend_ = backendName(engine_->getBackend());
        if (backend_=="unsupported") throw std::runtime_error("Unsupported resolved graphics backend");
        qInfo() << "Resolved Filament backend:" << backend_;
        swap_ = engine_->createSwapChain(reinterpret_cast<void*>(winId()));
        renderer_ = engine_->createRenderer();
        scene_ = engine_->createScene();
        view_ = engine_->createView();
        if (!swap_ || !renderer_ || !scene_ || !view_) throw std::runtime_error("Cannot create viewer resources");
        camera_ = engine_->createCamera(entity());
        camera_->setExposure(16.f,1.f/125.f,100.f);
        view_->setScene(scene_);
        view_->setCamera(camera_);
        view_->setShadowingEnabled(shadows_);
        view_->setShadowType(View::ShadowType::PCF);
        configureAntialiasing();
        Renderer::ClearOptions clear;
        clear.clearColor = {0.09,0.14,0.22,1};
        clear.clear = true;
        renderer_->setClearOptions(clear);

        QFile file(QCoreApplication::applicationDirPath()+"/heliostat.filamat");
        if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open heliostat.filamat beside executable");
        const auto package = file.readAll();
        material_ = Material::Builder().package(package.constData(),std::size_t(package.size())).build(*engine_);
        if (!material_) throw std::runtime_error("Failed to load SDK-matched material");
        mirrorsMat_ = material_->createInstance();
        groundMat_ = material_->createInstance();
        selectionMat_ = material_->createInstance();
        mirrorsMat_->setParameter("tint",float4{0.25f,0.48f,0.72f,1});
        groundMat_->setParameter("tint",float4{0.38f,0.32f,0.22f,1});
        selectionMat_->setParameter("tint",float4{1,0.7f,0.02f,1});

        vertices_ = VertexBuffer::Builder().vertexCount(4).bufferCount(1)
            .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,0,sizeof(Vertex))
            .attribute(VertexAttribute::TANGENTS,0,VertexBuffer::AttributeType::FLOAT4,offsetof(Vertex,tx),sizeof(Vertex))
            .build(*engine_);
        indices_ = IndexBuffer::Builder().indexCount(6).bufferType(IndexBuffer::IndexType::USHORT).build(*engine_);
        vertices_->setBufferAt(*engine_,0,VertexBuffer::BufferDescriptor(quad,sizeof(quad)));
        indices_->setBuffer(*engine_,IndexBuffer::BufferDescriptor(indices,sizeof(indices)));

        capacity_ = engine_->getMaxAutomaticInstances();
        if (!capacity_) throw std::runtime_error("Device reports no instance-buffer capacity");
        const auto batches = field_.batches(capacity_);
        for (const auto& ids : batches) addBatch(ids);
        // Ground is an ordinary receiver, not an occluder. Its local dimensions
        // are scaled to the same 1.2*span square as the Qt experiment.
        ground_ = entity();
        addSingle(ground_,groundMat_,false,true,
                  transform({{0,0,0},0},0,field_.span*1.2/6,field_.span*1.2/4.28));
        scene_->addEntity(ground_);
        selection_ = entity();
        addSingle(selection_,selectionMat_,false,false,mat4f{});
        // Selection is not in the scene until the user picks a mirror.

        const auto light = entity();
        float3 sun;
        if (options_.fixture) sun = toFloat(field::unit({0,-1,1}));
        else {
            const auto v = QQuaternion::fromEulerAngles(-45,-35,0).rotatedVector({0,0,-1});
            sun = {v.x(),v.y(),v.z()};
        }
        LightManager::ShadowOptions sh;
        sh.mapSize = std::uint32_t(options_.mapSize);
        sh.shadowCascades = std::uint8_t(options_.cascades);
        sh.cascadeSplitPositions[0] = 0.125f;
        sh.cascadeSplitPositions[1] = 0.35f;
        sh.cascadeSplitPositions[2] = 0.65f;
        sh.stable = options_.stable;
        sh.constantBias = 0.001f;
        sh.normalBias = 1.0f;
        sh.shadowNearHint = 0;
        sh.shadowFarHint = std::numeric_limits<float>::infinity();
        // Set the light and leave the geometry's cast/receive flags intact.
        LightManager::Builder(LightManager::Type::DIRECTIONAL)
            .direction(sun).intensity(100000.f).castShadows(true).shadowOptions(sh)
            .build(*engine_,light);
        scene_->addEntity(light);
        // Constant diffuse ambient illumination for visual contrast only.
        // No second directional light and no additional shadow caster.
        const float3 ambient[] = {{1,1,1}};
        ambient_ = IndirectLight::Builder().irradiance(1,ambient)
            .intensity(12000.f).build(*engine_);
        scene_->setIndirectLight(ambient_);

        assemblyMs_ = build.nsecsElapsed()/1e6;
        qInfo() << "Heliostats:" << field_.panels.size() << "instance capacity:" << capacity_
                << "spatial batches:" << instanceBuffers_.size()
                << "assembly ms:" << assemblyMs_;
        if (options_.fixture) {
            qInfo() << "Reference: H0 ground shadow center (0,0,0), size 6 x 4.28 m;";
            qInfo() << "H1 is shaded by H0 over" << field::fixtureOverlapArea()
                    << "m2 of" << 6*4.28 << "m2 (76.64%); H2 unshaded.";
        }
    }

    void addBatch(const std::vector<std::size_t>& ids)
    {
        std::vector<mat4f> matrices;
        matrices.reserve(ids.size());
        field::Vec lo{1e10,1e10,1e10},hi{-1e10,-1e10,-1e10};
        for (auto i : ids) {
            const auto& p = field_.panels[i];
            matrices.push_back(transform(p));
            for (auto c : p.corners()) {
                lo = {std::min(lo.x,c.x),std::min(lo.y,c.y),std::min(lo.z,c.z)};
                hi = {std::max(hi.x,c.x),std::max(hi.y,c.y),std::max(hi.z,c.z)};
            }
        }
        auto* buffer = InstanceBuffer::Builder(matrices.size()).localTransforms(matrices.data()).build(*engine_);
        instanceBuffers_.push_back(buffer);
        if (buffer->getInstanceCount()!=ids.size()) throw std::runtime_error("Instance table size mismatch");
        const auto e = entity();
        auto& transforms = engine_->getTransformManager();
        transforms.create(e);
        const auto midpoint = toFloat((hi+lo)*0.5);
        // Ensure nonzero extents even for a horizontal single-panel batch.
        const auto half = toFloat((hi-lo)*0.5+field::Vec{0.02,0.02,0.02});
        const auto result = RenderableManager::Builder(1)
            .boundingBox(Box{midpoint,half})
            .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,vertices_,indices_)
            .material(0,mirrorsMat_).instances(ids.size(),buffer)
            .castShadows(true).receiveShadows(true).build(*engine_,e);
        if (result != RenderableManager::Builder::Success)
            throw std::runtime_error("Building instance batch failed");
        // Verify table data written to the SDK, including stable mapping.
        for (std::size_t j=0;j<ids.size();++j) {
            const auto& actual = buffer->getLocalTransform(j);
            for (int c=0;c<4;++c)
                for (int r=0;r<4;++r)
                    if (std::abs(actual[c][r]-matrices[j][c][r])>1e-5f)
                        throw std::runtime_error("Instance transform mismatch");
        }
        scene_->addEntity(e);
        builtInstances_ += ids.size();
    }

    void addSingle(utils::Entity e,MaterialInstance* material,bool cast,bool receive,const mat4f& matrix)
    {
        engine_->getTransformManager().create(e,{},matrix);
        const auto result = RenderableManager::Builder(1)
            .boundingBox(Box{{0,0,0},{3,2.14f,0.02f}})
            .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,vertices_,indices_)
            .material(0,material).castShadows(cast).receiveShadows(receive).build(*engine_,e);
        if (result!=RenderableManager::Builder::Success)
            throw std::runtime_error("Building single mesh failed");
    }

    void updateSelection()
    {
        if (selectionVisible_) {
            scene_->remove(selection_);
            selectionVisible_ = false;
        }
        if (selected_>=0) {
            auto& tm = engine_->getTransformManager();
            tm.setTransform(tm.getInstance(selection_),transform(field_.panels[selected_],0.04));
            scene_->addEntity(selection_);
            selectionVisible_ = true;
        }
        updateTitle();
    }

    void render()
    {
        if (width()<=0 || height()<=0) return;
        const auto w = std::uint32_t(qRound(width()*devicePixelRatio()));
        const auto h = std::uint32_t(qRound(height()*devicePixelRatio()));
        if (!w || !h) return;
        view_->setViewport({0,0,w,h});
        const auto eye = eyePosition();
        const double radius = field_.span*1.4*zoom_;
        // Fit near/far conservatively around the field to avoid gratuitous
        // depth range. Both camera and shadow geometry remain in metres.
        const double near = std::max(0.1,radius-field_.span);
        const double far = radius+1.5*field_.span;
        camera_->setProjection(52,double(w)/h,near,far,Camera::Fov::VERTICAL);
        camera_->lookAt(toDouble(eye),{0,0,0},{0,1,0});
        if (!renderer_->beginFrame(swap_)) {
            ++skipped_;
            return;
        }
        renderer_->render(view_);
        renderer_->endFrame();
        if (!benchmark()) return;
        if (!interval_.isValid()) {
            firstFrameMs_ = startup_.nsecsElapsed()/1e6;
            // Pure reference pick against precisely the same synthetic transforms.
            const auto p = field_.panels[field_.panels.size()/2].center;
            pickVerified_ = field::pick(field_,p+field::Vec{0,100,0},{0,-1,0})
                == int(field_.panels.size()/2);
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
        engine_->flushAndWait();
        const bool passed = builtInstances_==field_.panels.size() && pickVerified_ &&
                            view_->isShadowingEnabled()==options_.shadows && antialiasingConfigured();
        // Linux Qt is built with libstdc++, but Filament uses libc++.
        // Avoid QJsonObject's initializer_list<std::pair<...>> constructor
        // (its exported symbol depends on the standard library ABI).
        QJsonObject report;
        report.insert(QStringLiteral("schema"),"tonatiuhpp.filament-prototype.v2");
        report.insert(QStringLiteral("status"),passed ? "PASS" : "FAIL");
        report.insert(QStringLiteral("mirror_count"),int(builtInstances_));
        report.insert(QStringLiteral("shadows_requested"),options_.shadows);
        report.insert(QStringLiteral("shadowing_enabled"),view_->isShadowingEnabled());
        report.insert(QStringLiteral("aa_mode"),options_.aa);
        report.insert(QStringLiteral("aa_configured"),antialiasingConfigured());
        report.insert(QStringLiteral("msaa_configured_samples"),view_->getMultiSampleAntiAliasingOptions().enabled
                ? int(view_->getMultiSampleAntiAliasingOptions().sampleCount) : 1);
        report.insert(QStringLiteral("fxaa_enabled"),view_->getAntiAliasing()==View::AntiAliasing::FXAA);
        report.insert(QStringLiteral("taa_enabled"),view_->getTemporalAntiAliasingOptions().enabled);
        report.insert(QStringLiteral("post_processing"),view_->isPostProcessingEnabled());
        report.insert(QStringLiteral("backend"),backend_);
        report.insert(QStringLiteral("qt_version"),qVersion());
        report.insert(QStringLiteral("sdk_target"),"v1.82.0");
        report.insert(QStringLiteral("shadow_map_size"),options_.mapSize);
        report.insert(QStringLiteral("shadow_cascades"),options_.cascades);
        report.insert(QStringLiteral("stable_shadows"),options_.stable);
        report.insert(QStringLiteral("batch_capacity"),double(capacity_));
        report.insert(QStringLiteral("batch_count"),double(instanceBuffers_.size()));
        report.insert(QStringLiteral("matrix_payload_bytes"),double(builtInstances_*sizeof(mat4f)));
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
        if (!engine_) return;
        engine_->flushAndWait();
        if (view_) engine_->destroy(view_);
        if (scene_) engine_->destroy(scene_);
        for (auto e : entities_) {
            engine_->destroy(e);
            utils::EntityManager::get().destroy(e);
        }
        for (auto* b : instanceBuffers_) engine_->destroy(b);
        if (indices_) engine_->destroy(indices_);
        if (vertices_) engine_->destroy(vertices_);
        if (selectionMat_) engine_->destroy(selectionMat_);
        if (groundMat_) engine_->destroy(groundMat_);
        if (mirrorsMat_) engine_->destroy(mirrorsMat_);
        if (material_) engine_->destroy(material_);
        if (ambient_) engine_->destroy(ambient_);
        if (renderer_) engine_->destroy(renderer_);
        if (swap_) engine_->destroy(swap_);
        Engine::destroy(&engine_);
        finished_ = true;
    }

    Settings options_;
    field::Field field_;
    bool shadows_, finished_=false, dragging_=false, selectionVisible_=false, pickVerified_=false;
    double orbit_=0,elevation_=55,zoom_=1,savedOrbit_=0,savedElevation_=55;
    QPointF press_;
    int selected_=-1,intervals_=0;
    std::size_t capacity_=0,builtInstances_=0,skipped_=0;
    double assemblyMs_=0,firstFrameMs_=0;
    QElapsedTimer startup_,interval_;
    QJsonArray samples_;
    QString backend_;
    Engine* engine_=nullptr;
    SwapChain* swap_=nullptr;
    Renderer* renderer_=nullptr;
    Scene* scene_=nullptr;
    View* view_=nullptr;
    Camera* camera_=nullptr;
    Material* material_=nullptr;
    IndirectLight* ambient_=nullptr;
    MaterialInstance *mirrorsMat_=nullptr,*groundMat_=nullptr,*selectionMat_=nullptr;
    VertexBuffer* vertices_=nullptr;
    IndexBuffer* indices_=nullptr;
    utils::Entity ground_,selection_;
    std::vector<utils::Entity> entities_;
    std::vector<InstanceBuffer*> instanceBuffers_;
};

} // namespace

int main(int argc,char** argv)
{
    QGuiApplication app(argc,argv);
    QCommandLineParser parser;
    parser.setApplicationDescription("Isolated Filament heliostat visualization experiment");
    parser.addHelpOption();
    parser.addOptions({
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
        (parser.isSet("output") && (options.output.isEmpty() || QFileInfo::exists(options.output))))
        parser.showHelp(2);
    if (backend=="opengl") options.backend = Engine::Backend::OPENGL;
    else if (backend=="vulkan") options.backend = Engine::Backend::VULKAN;
    else if (backend=="metal") options.backend = Engine::Backend::METAL;
    else if (backend!="auto") parser.showHelp(2);
    Viewer viewer(options);
    if (!options.output.isEmpty())
        QTimer::singleShot(600000,&app,&QCoreApplication::quit);
    viewer.show();
    const int result = app.exec();
    // Closing a benchmark window or internal timeout without evidence is failure.
    if (!options.output.isEmpty() && !QFileInfo::exists(options.output)) return 2;
    return result;
}
