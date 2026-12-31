#include "FilamentBackend.h"
#include "FieldScene.h"
#include "../renderer/SnapshotView.h"
#include "../renderer/SkyEnvironment.h"
#include "../renderer/ViewportPresentation.h"
#include "../renderer/GeographicDirections.h"
#include "../renderer/SceneRevision.h"
#include "../renderer/NativeBatchPlan.h"
#include <math/mat3.h>
#include <array>
#include <cstddef>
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
#include <filament/Texture.h>
#include <filament/SwapChain.h>
#include <filament/TransformManager.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <math/mat4.h>
#include <utils/EntityManager.h>

#include <QDir>
#include <QDebug>
#include <QFile>


using namespace filament;
using namespace filament::math;

namespace {

float3 toFloat(field::Vec v) { return {float(v.x), float(v.y), float(v.z)}; }
double3 toDouble(visualization::Vec3 p)
{
    const auto v = visualization::toYUp(p);
    return {v.x,v.y,v.z};
}

// The native adapter is the only place where canonical world transforms
// become Filament's Y-up, single-precision column-major matrices.
mat4f transform(const visualization::Instance& instance, double offset = 0, visualization::Vec3 origin = {})
{
    const auto a = visualization::toYUp(instance.transform);
    const auto c = a.origin + a.z*offset - visualization::toYUp(origin);
    return mat4f{float4{toFloat({a.x.x,a.x.y,a.x.z}),0},
                 float4{toFloat({a.y.x,a.y.y,a.y.z}),0},
                 float4{toFloat({a.z.x,a.z.y,a.z.z}),0},
                 float4{toFloat({c.x,c.y,c.z}),1}};
}

void applyDisplayMaterial(MaterialInstance* material,const visualization::DisplayMaterial& display)
{
    const auto& d=display.diffuse;
    const auto& a=display.ambient;
    material->setParameter("tint",float4{d[0],d[1],d[2],d[3]});
    material->setParameter("ambientTint",float3{a[0],a[1],a[2]});
}

visualization::GraphicsApi resolvedApi(Engine::Backend backend)
{
    switch (backend) {
    case Engine::Backend::OPENGL: return visualization::GraphicsApi::OpenGL;
    case Engine::Backend::VULKAN: return visualization::GraphicsApi::Vulkan;
    case Engine::Backend::METAL: return visualization::GraphicsApi::Metal;
    default: return visualization::GraphicsApi::Unknown;
    }
}

struct Vertex {
    float x,y,z;
    float tx,ty,tz,tw; // tangent frame quaternion; local X,Y,Z basis is identity
};

class FilamentBackend final : public visualization::RendererBackend
{
public:
    FilamentBackend(FilamentSurface surface,const field_scene::FieldScene& field)
        : surface_(std::move(surface)),field_(&field) {}
    FilamentBackend(FilamentSurface surface,visualization::Vec3 origin,const visualization::TerrainGeometry& terrain,bool reflectiveMirrors)
        : surface_(std::move(surface)),origin_(origin),terrain_(&terrain),reflectiveMirrors_(reflectiveMirrors) {}
    ~FilamentBackend() override { shutdown(); }
private:
    static void requireEntities(std::size_t count)
    {
        auto& manager=utils::EntityManager::get();
        if (count>manager.getMaxEntityCount()-manager.getEntityCount())
            throw std::runtime_error("Filament entity capacity exceeded; use Coin3D for this scene");
    }
    static utils::Entity allocateEntity()
    {
        requireEntities(1);
        auto e=utils::EntityManager::get().create();
        if (e.isNull()) throw std::runtime_error("Filament entity allocation failed");
        return e;
    }
    utils::Entity entity()
    {
        const auto e=allocateEntity();
        entities_.push_back(e);
        return e;
    }

    int requestedSamples() const
    {
        if (options_.aa==visualization::Antialiasing::Msaa4) return 4;
        if (options_.aa==visualization::Antialiasing::Msaa8) return 8;
        return 1;
    }

    bool requestedPostProcessing() const
    {
        return options_.aa==visualization::Antialiasing::Post || options_.aa==visualization::Antialiasing::Fxaa || options_.aa==visualization::Antialiasing::Taa;
    }

    bool antialiasingConfigured() const
    {
        const auto& msaa = view_->getMultiSampleAntiAliasingOptions();
        return msaa.enabled == (requestedSamples()>1) &&
               (!msaa.enabled || msaa.sampleCount == requestedSamples()) &&
               view_->getAntiAliasing() == (options_.aa==visualization::Antialiasing::Fxaa
                   ? View::AntiAliasing::FXAA : View::AntiAliasing::NONE) &&
               view_->getTemporalAntiAliasingOptions().enabled == (options_.aa==visualization::Antialiasing::Taa) &&
               view_->isPostProcessingEnabled() == requestedPostProcessing();
    }

    void configureAntialiasing()
    {
        // Keep "none" identical to M2. MSAA can use the intermediate buffer
        // without post-processing in Filament v1.82.0. FXAA/TAA require it;
        // the "post" control isolates its color grading and buffer overhead.
        view_->setPostProcessingEnabled(requestedPostProcessing());
        view_->setAntiAliasing(options_.aa==visualization::Antialiasing::Fxaa
            ? View::AntiAliasing::FXAA : View::AntiAliasing::NONE);
        View::MultiSampleAntiAliasingOptions msaa;
        msaa.enabled = requestedSamples()>1;
        msaa.sampleCount = std::uint8_t(requestedSamples());
        msaa.customResolve = false;
        view_->setMultiSampleAntiAliasingOptions(msaa);
        View::TemporalAntiAliasingOptions taa;
        taa.enabled = options_.aa==visualization::Antialiasing::Taa;
        taa.upscaling = 1.0f; // native viewport, not upscaling
        view_->setTemporalAntiAliasingOptions(taa);
        if (requestedPostProcessing()) view_->setDithering(View::Dithering::NONE);
        if (!antialiasingConfigured())
            throw std::runtime_error("Requested antialiasing configuration was not accepted");
        qInfo() << "Configured MSAA samples:" << (msaa.enabled ? requestedSamples() : 1)
                << "post-processing:" << requestedPostProcessing()
                << "(device may use fewer effective MSAA samples)";
    }

public:
    void initialize(const visualization::SceneSnapshot& snapshot,
                    const visualization::RenderOptions& options,
                    const visualization::Illumination& illumination) override
    {
        if (field_ && &snapshot!=&field_->snapshot())
            throw std::invalid_argument("Filament fixture adapter requires its own scene snapshot");
        options_=options;
        snapshot_=&snapshot;
        // The host validates its platform and owns the exposed native surface.
        if (!surface_.handle) throw std::invalid_argument("Missing native surface provider");
        void* nativeWindow=surface_.handle();
        if (!nativeWindow) throw std::runtime_error("Missing native window handle");
        Engine::Backend requested = Engine::Backend::DEFAULT;
        switch (options_.api) {
        case visualization::GraphicsApi::OpenGL: requested=Engine::Backend::OPENGL; break;
        case visualization::GraphicsApi::Vulkan: requested=Engine::Backend::VULKAN; break;
        case visualization::GraphicsApi::Metal: requested=Engine::Backend::METAL; break;
        default: break;
        }
        engine_ = Engine::create(requested);
        if (!engine_) throw std::runtime_error("Cannot initialize Filament engine");
        backend_ = resolvedApi(engine_->getBackend());
        if (backend_==visualization::GraphicsApi::Unknown) throw std::runtime_error("Unsupported resolved graphics backend");
        swap_ = engine_->createSwapChain(nativeWindow);
        renderer_ = engine_->createRenderer();
        scene_ = engine_->createScene();
        view_ = engine_->createView();
        if (!swap_ || !renderer_ || !scene_ || !view_) throw std::runtime_error("Cannot create viewer resources");
        cameraEntity_=allocateEntity();
        camera_ = engine_->createCamera(cameraEntity_);
        if (!camera_) throw std::runtime_error("Cannot create viewer camera");
        camera_->setExposure(16.f,1.f/125.f,100.f);
        view_->setScene(scene_);
        view_->setCamera(camera_);
        view_->setShadowingEnabled(options_.shadows);
        view_->setShadowType(View::ShadowType::PCF);
        configureAntialiasing();
        Renderer::ClearOptions clear;
        clear.clearColor = {0.09,0.14,0.22,1};
        clear.clear = true;
        renderer_->setClearOptions(clear);
        if (!field_) {
            engine_->setAutomaticInstancingEnabled(options_.automaticInstancing);
            qInfo() << "Native automatic instancing:" << engine_->isAutomaticInstancingEnabled();
        }
        populateScene(snapshot,illumination);
    }

private:
    void populateScene(const visualization::SceneSnapshot& snapshot,
                       const visualization::Illumination& illumination)
    {
        illumination_=illumination;
        QFile file(QDir(surface_.materialDirectory).filePath("heliostat.filamat"));
        if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open heliostat.filamat beside executable");
        const auto package = file.readAll();
        material_ = Material::Builder().package(package.constData(),std::size_t(package.size())).build(*engine_);
        if (!material_) throw std::runtime_error("Failed to load SDK-matched material");
        if (field_) {
            selectionMat_ = material_->createInstance();
            if (!selectionMat_) throw std::runtime_error("Cannot allocate fixture selection material");
            applyDisplayMaterial(selectionMat_,{{1,0.7f,0.02f,1},{}});
            mirrorsMat_ = material_->createInstance();
            groundMat_ = material_->createInstance();
            if (!mirrorsMat_ || !groundMat_) throw std::runtime_error("Cannot allocate fixture materials");
            applyDisplayMaterial(mirrorsMat_,visualization::displayMaterial(snapshot.appearances()[field_->panel(0).appearance],false));
            applyDisplayMaterial(groundMat_,visualization::displayMaterial(snapshot.appearances()[field_->ground().appearance],false));

            // M3.1 adapter supports the shared local planar mesh of this fixture.
            // Store upload memory until viewer teardown (Filament uploads asynchronously).
            const auto& mesh = snapshot.meshes()[field_->panel(0).mesh];
            if (mesh.positions.size()!=quad_.size() || mesh.triangles.size()!=triangles_.size())
                throw std::runtime_error("Unsupported prototype visualization mesh");
            for (std::size_t i=0;i<quad_.size();++i) {
                const auto v = mesh.positions[i];
                quad_[i] = {float(v.x),float(v.y),float(v.z),0,0,0,1};
            }
            for (std::size_t i=0;i<triangles_.size();++i)
                triangles_[i] = std::uint16_t(mesh.triangles[i]);
            vertices_ = VertexBuffer::Builder().vertexCount(4).bufferCount(1)
                .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,0,sizeof(Vertex))
                .attribute(VertexAttribute::TANGENTS,0,VertexBuffer::AttributeType::FLOAT4,offsetof(Vertex,tx),sizeof(Vertex))
                .build(*engine_);
            indices_ = IndexBuffer::Builder().indexCount(6).bufferType(IndexBuffer::IndexType::USHORT).build(*engine_);
            vertices_->setBufferAt(*engine_,0,VertexBuffer::BufferDescriptor(quad_.data(),quad_.size()*sizeof(Vertex)));
            indices_->setBuffer(*engine_,IndexBuffer::BufferDescriptor(triangles_.data(),triangles_.size()*sizeof(std::uint16_t)));

            capacity_ = engine_->getMaxAutomaticInstances();
            if (!capacity_) throw std::runtime_error("Device reports no instance-buffer capacity");
            const auto batches = field_->batches(capacity_);
            for (const auto& ids : batches) addBatch(ids);
            // Ground is an ordinary receiver, not an occluder. Its local dimensions
            // are scaled to the same 1.2*span square as the Qt experiment.
            ground_ = entity();
            const auto& ground = field_->ground();
            addSingle(ground_,groundMat_,ground.castsShadows,ground.receivesShadows,
                      transform(ground));
            scene_->addEntity(ground_);
            selection_ = entity();
            addSingle(selection_,selectionMat_,false,false,mat4f{});
            // Selection is not in the scene until the user picks a mirror.
        } else {
            capacity_=engine_->getMaxAutomaticInstances();
            if (!capacity_) throw std::runtime_error("Device reports no instance-buffer capacity");
            addSnapshot(snapshot);
            addGrid();
        }

        const auto light = entity();
        const auto sun = toFloat(field_scene::renderVector(illumination.rayDirection));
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
        auto lightBuilder=LightManager::Builder(field_ ? LightManager::Type::DIRECTIONAL : LightManager::Type::SUN);
        if (!field_) lightBuilder.sunAngularRadius(0.265f).sunHaloSize(1.f);
        lightBuilder.direction(sun).intensity(illumination.direct).castShadows(illumination.direct>0).shadowOptions(sh)
            .build(*engine_,light);
        scene_->addEntity(light);
        // Constant diffuse ambient illumination for visual contrast only.
        // No second directional light and no additional shadow caster.
        const float3 ambient[] = {{1,1,1}};
        const bool needsEnvironment = !field_;
        const bool environmentSupported = needsEnvironment &&
            Texture::isTextureFormatSupported(*engine_,Texture::InternalFormat::RGBA16F);
        if (needsEnvironment && !environmentSupported && hasMirrors_ && reflectiveMirrors_)
            throw std::runtime_error("RGBA16F reflection cubemap unsupported; use --mirror-finish matte");
        if (environmentSupported) {
            addReflectionEnvironment();
            const auto daylight=visualization::sky::daylightForSun(illumination.rayDirection);
            ambient_ = IndirectLight::Builder().reflections(skyTexture_).irradiance(1,ambient)
                .intensity(float(illumination.ambient*(0.1+0.9*daylight.day))).build(*engine_);
        } else {
            if (needsEnvironment)
                qWarning() << "RGBA16F environment unsupported; using constant ambient light";
            ambient_ = IndirectLight::Builder().irradiance(1,ambient)
                .intensity(illumination.ambient).build(*engine_);
        }
        if (!ambient_) throw std::runtime_error("Cannot allocate indirect visual light");
        scene_->setIndirectLight(ambient_);
        if (!field_) applyAtmosphere();
    }

private:

    struct MeshBuffers {
        std::vector<Vertex> upload;
        std::vector<std::uint32_t> indexUpload,edgeUpload;
        VertexBuffer* vertices=nullptr;
        IndexBuffer* indices=nullptr;
        IndexBuffer* edges=nullptr;
        Box box;
        visualization::Bounds localBounds;
    };

    void addReflectionEnvironment()
    {
        // No downloaded HDR images, cmgen executable, or runtime file paths.
        // Generate a small deterministic GGX-prefiltered cube on the CPU.
        // Retain every upload until engine teardown.
        if (!Texture::isTextureFormatSupported(*engine_,Texture::InternalFormat::RGBA16F))
            throw std::runtime_error("RGBA16F reflection cubemap unsupported; native mirror environment unavailable");
        // Preserve the CPU cube across structural revisions at the same
        // Sun direction. The GPU texture is still owned by the current scene.
        if (!skyDirection_ || !visualization::sameVector(*skyDirection_,illumination_.rayDirection)) {
            skyCube_=visualization::sky::build(visualization::sky::daylightForSun(illumination_.rayDirection));
            skyDirection_=illumination_.rayDirection;
        }
        skyTexture_=Texture::Builder().width(visualization::sky::Cube::baseSize)
            .height(visualization::sky::Cube::baseSize).levels(visualization::sky::Cube::levelCount)
            .sampler(Texture::Sampler::SAMPLER_CUBEMAP).format(Texture::InternalFormat::RGBA16F).build(*engine_);
        if (!skyTexture_ || skyTexture_->getLevels()!=visualization::sky::Cube::levelCount)
            throw std::runtime_error("Cannot allocate full reflection mip chain");
        for (std::size_t k=0;k<skyCube_.levels.size();++k) {
            auto& level=skyCube_.levels[k];
            for (std::uint32_t face=0;face<6;++face) {
                auto& pixels=level.rgba[face];
                // Pinned Filament API treats cube faces as six successive
                // array layers. Upload explicitly, including each roughness mip.
                skyTexture_->setImage(*engine_,k,0,0,face,level.size,level.size,1,
                    Texture::PixelBufferDescriptor(pixels.data(),pixels.size()*sizeof(float),
                                                   Texture::Format::RGBA,Texture::Type::FLOAT));
            }
        }
        qInfo() << "Sun-aligned reflection environment: 128x128, five GGX mips";
    }

    struct NativeDrawBatch {
        visualization::NativeBatch plan;
        utils::Entity solid{},wire{};
        InstanceBuffer* transforms=nullptr;
        Box box{};
    };
    struct SelectionBatch {
        utils::Entity entity{};
        InstanceBuffer* transforms=nullptr;
    };
    static Box worldBox(const visualization::Bounds& b)
    {
        const auto c=b.center(),h=(b.hi-b.lo)*0.5;
        // Conservative float conversion, including roundoff at distant cells.
        const auto pad=[](double c,double h) {
            return 0.02+4*std::numeric_limits<float>::epsilon()*(std::abs(c)+h);
        };
        return Box{{float(c.x),float(c.y),float(c.z)},
            {float(h.x+pad(c.x,h.x)),float(h.y+pad(c.y,h.y)),float(h.z+pad(c.z,h.z))}};
    }
    InstanceBuffer* createInstanceBuffer(const std::vector<mat4f>& matrices)
    {
        auto* buffer=InstanceBuffer::Builder(matrices.size()).localTransforms(matrices.data()).build(*engine_);
        if (!buffer) throw std::runtime_error("Cannot allocate instance table");
        instanceBuffers_.push_back(buffer);
        if (buffer->getInstanceCount()!=matrices.size()) throw std::runtime_error("Instance table size mismatch");
        return buffer;
    }
    Box batchTransforms(const visualization::SceneSnapshot& snapshot,
                        const visualization::NativeBatch& batch,std::vector<mat4f>& matrices)
    {
        visualization::Bounds bounds;
        matrices.reserve(batch.members.size());
        for (auto k:batch.members) {
            const auto& i=snapshot.instances()[k];
            matrices.push_back(transform(i,0,origin_));
            visualization::addTransformedBounds(bounds,realMeshes_[i.mesh].localBounds,i.transform,origin_);
        }
        return worldBox(bounds);
    }
    void addSnapshot(const visualization::SceneSnapshot& snapshot)
    {
        auto plan=visualization::nativeBatches(snapshot,capacity_);
        requireEntities(plan.size());
        QFile file(QDir(surface_.materialDirectory).filePath("transparent.filamat"));
        if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open transparent.filamat");
        const auto package=file.readAll();
        transparent_=Material::Builder().package(package.constData(),std::size_t(package.size())).build(*engine_);
        if (!transparent_) throw std::runtime_error("Cannot load transparent material");
        // Choose finish by the exported display hint, never optical parameters.
        hasMirrors_=std::any_of(snapshot.appearances().begin(),snapshot.appearances().end(),
                                [](const auto& a){return visualization::reflectiveFinish(a);});
        if (hasMirrors_ && reflectiveMirrors_) {
            QFile mirrorFile(QDir(surface_.materialDirectory).filePath("mirror.filamat"));
            if (!mirrorFile.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open mirror.filamat");
            const auto bytes=mirrorFile.readAll();
            mirrorMaterial_=Material::Builder().package(bytes.constData(),std::size_t(bytes.size())).build(*engine_);
            if (!mirrorMaterial_) throw std::runtime_error("Cannot load reflective mirror material");
        }
        realMeshes_.resize(snapshot.meshes().size());
        for (std::size_t k=0;k<realMeshes_.size();++k) {
            const auto& m=snapshot.meshes()[k];
            auto& out=realMeshes_[k];
            if (m.normals.size()!=m.positions.size() ||
                m.positions.size()>std::numeric_limits<std::uint32_t>::max() ||
                m.triangles.size()>std::numeric_limits<std::uint32_t>::max())
                throw std::runtime_error("Unsupported snapshot mesh size or missing normals");
            visualization::Bounds bounds;
            for (std::size_t j=0;j<m.positions.size();++j) {
                const auto p=m.positions[j], n=m.normals[j];
                bounds.add(p);
                const auto t=visualization::normalized(visualization::cross(
                    std::abs(n.z)<0.9 ? visualization::Vec3{0,0,1} : visualization::Vec3{0,1,0},n));
                const auto b=visualization::cross(n,t);
                const auto q=mat3f::packTangentFrame(mat3f{
                    float3{float(t.x),float(t.y),float(t.z)},
                    float3{float(b.x),float(b.y),float(b.z)},
                    float3{float(n.x),float(n.y),float(n.z)}});
                out.upload.push_back({float(p.x),float(p.y),float(p.z),q.x,q.y,q.z,q.w});
            }
            out.localBounds=bounds;
            const auto c=bounds.center(),half=(bounds.hi-bounds.lo)*0.5;
            out.box=Box{{float(c.x),float(c.y),float(c.z)},
                        {float(half.x+0.001),float(half.y+0.001),float(half.z+0.001)}};
            out.vertices=VertexBuffer::Builder().vertexCount(std::uint32_t(m.positions.size())).bufferCount(1)
                .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,0,sizeof(Vertex))
                .attribute(VertexAttribute::TANGENTS,0,VertexBuffer::AttributeType::FLOAT4,offsetof(Vertex,tx),sizeof(Vertex))
                .build(*engine_);
            out.indices=IndexBuffer::Builder().indexCount(std::uint32_t(m.triangles.size())).bufferType(IndexBuffer::IndexType::UINT).build(*engine_);
            if (!out.vertices || !out.indices) throw std::runtime_error("Cannot allocate snapshot mesh");
            out.vertices->setBufferAt(*engine_,0,VertexBuffer::BufferDescriptor(out.upload.data(),out.upload.size()*sizeof(Vertex)));
            out.indexUpload=m.triangles;
            out.indices->setBuffer(*engine_,IndexBuffer::BufferDescriptor(
                out.indexUpload.data(),out.indexUpload.size()*sizeof(std::uint32_t)));
        }
        for (const auto& a:snapshot.appearances()) {
            const bool reflective=visualization::reflectiveFinish(a,reflectiveMirrors_);
            auto* mat=(reflective ? mirrorMaterial_ : a.rgba[3]<1 ? transparent_ : material_)->createInstance();
            if (!mat) throw std::runtime_error("Cannot allocate snapshot material");
            realMaterials_.push_back(mat);
            applyDisplayMaterial(mat,visualization::displayMaterial(a,reflectiveMirrors_));
        }
        applySurfaceDepthBias(snapshot,visualization::DrawMode::Material);
        nativeBatches_.reserve(plan.size());
        for (auto& batch:plan) {
            const auto& i=snapshot.instances()[batch.members.front()];
            const auto& m=realMeshes_[i.mesh];
            NativeDrawBatch draw;
            draw.plan=std::move(batch);
            draw.solid=entity();
            auto& tm=engine_->getTransformManager();
            if (draw.plan.members.size()>1) {
                std::vector<mat4f> matrices;
                draw.box=batchTransforms(snapshot,draw.plan,matrices);
                draw.transforms=createInstanceBuffer(matrices);
                tm.create(draw.solid,{},mat4f{});
            } else {
                draw.box=m.box;
                tm.create(draw.solid,{},transform(i,0,origin_));
            }
            RenderableManager::Builder builder(1);
            builder.boundingBox(draw.box)
                .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,m.vertices,m.indices)
                .material(0,realMaterials_[i.appearance])
                .castShadows(i.castsShadows && snapshot.appearances()[i.appearance].rgba[3]==1)
                .receiveShadows(i.receivesShadows);
            if (draw.transforms) builder.instances(draw.plan.members.size(),draw.transforms);
            if (builder.build(*engine_,draw.solid)!=RenderableManager::Builder::Success)
                throw std::runtime_error("Cannot build snapshot draw batch");
            scene_->addEntity(draw.solid);
            builtInstances_+=draw.plan.members.size();
            nativeBatches_.push_back(std::move(draw));
        }
        const auto visible=builtInstances_;
        builtInstances_=snapshot.instances().size(); // report includes invisible occurrences
        qInfo() << "Native Filament surfaces:" << qulonglong(builtInstances_)
                << "visible:" << qulonglong(visible)
                << "draw batches:" << qulonglong(nativeBatches_.size())
                << "shared meshes:" << qulonglong(realMeshes_.size())
                << "shared appearances:" << qulonglong(snapshot.appearances().size());
    }

    // The parser appends the World terrain as its own display-only instance
    // and appearance. It must lose depth ties against authored surfaces
    // (including coplanar receivers), without translating either mesh.
    // The same positive polygon offset convention is used for wire overlays.
    void applySurfaceDepthBias(const visualization::SceneSnapshot& snapshot,visualization::DrawMode mode)
    {
        const float bias=mode==visualization::DrawMode::Both ? 1.f : 0.f;
        for (std::size_t k=0;k<snapshot.appearances().size();++k)
            realMaterials_[k]->setPolygonOffset(bias,bias);
        if (terrain_ && terrain_->fill && !snapshot.instances().empty()) {
            const auto& ground=snapshot.instances().back();
            if (!ground.selectable && !ground.castsShadows && ground.receivesShadows)
                realMaterials_[ground.appearance]->setPolygonOffset(2.f,8.f);
        }
    }

    Material* loadMaterial(const char* name)
    {
        QFile file(QDir(surface_.materialDirectory).filePath(QString::fromLatin1(name)));
        if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Missing SDK-matched display material");
        const auto package=file.readAll();
        auto* mat=Material::Builder().package(package.constData(),std::size_t(package.size())).build(*engine_);
        if (!mat) throw std::runtime_error("Cannot load SDK-matched display material");
        return mat;
    }
    void buildWireMeshes()
    {
        if (wireMaterial_) return;
        wireMaterial_=loadMaterial("grid.filamat");
        wireMat_=wireMaterial_->createInstance();
        if (!wireMat_) throw std::runtime_error("Cannot allocate wire color");
        wireMat_->setParameter("tint",float4{0,0.5f,0.5f,1});
        const auto& instances=snapshot_->instances();
        requireEntities(nativeBatches_.size());
        for (auto& draw:nativeBatches_) {
            const auto& i=instances[draw.plan.members.front()];
            // World terrain/grid and ray overlay are not affected by drawing mode.
            if (!i.selectable) continue;
            auto& m=realMeshes_[i.mesh];
            if (!m.edges) {
                m.edgeUpload=visualization::meshEdges(snapshot_->meshes()[i.mesh]);
                if (m.edgeUpload.empty()) continue;
                m.edges=IndexBuffer::Builder().indexCount(uint32_t(m.edgeUpload.size()))
                    .bufferType(IndexBuffer::IndexType::UINT).build(*engine_);
                if (!m.edges) throw std::runtime_error("Cannot allocate wire indices");
                m.edges->setBuffer(*engine_,IndexBuffer::BufferDescriptor(
                    m.edgeUpload.data(),m.edgeUpload.size()*sizeof(uint32_t)));
            }
            draw.wire=entity();
            engine_->getTransformManager().create(draw.wire,{},draw.transforms ? mat4f{} : transform(i,0,origin_));
            RenderableManager::Builder builder(1);
            builder.boundingBox(draw.box)
                .geometry(0,RenderableManager::PrimitiveType::LINES,m.vertices,m.edges)
                .material(0,wireMat_).castShadows(false).receiveShadows(false);
            if (draw.transforms) builder.instances(draw.plan.members.size(),draw.transforms);
            if (builder.build(*engine_,draw.wire)!=RenderableManager::Builder::Success)
                throw std::runtime_error("Cannot build wire draw batch");
        }
    }

    void addIndicator(std::size_t index,const std::vector<visualization::Vec3>& lines,float4 color)
    {
        auto& m=hudMeshes_[index];
        for (auto point:lines) {
            m.indexUpload.push_back(uint32_t(m.upload.size()));
            m.upload.push_back({float(point.x),float(point.y),float(point.z),0,0,0,1});
        }
        m.vertices=VertexBuffer::Builder().vertexCount(uint32_t(m.upload.size())).bufferCount(1)
            .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,0,sizeof(Vertex)).build(*engine_);
        m.indices=IndexBuffer::Builder().indexCount(uint32_t(m.indexUpload.size()))
            .bufferType(IndexBuffer::IndexType::UINT).build(*engine_);
        if (!m.vertices || !m.indices) throw std::runtime_error("Cannot allocate viewport indicator");
        m.vertices->setBufferAt(*engine_,0,VertexBuffer::BufferDescriptor(m.upload.data(),m.upload.size()*sizeof(Vertex)));
        m.indices->setBuffer(*engine_,IndexBuffer::BufferDescriptor(m.indexUpload.data(),m.indexUpload.size()*sizeof(uint32_t)));
        auto* mat=hudMaterial_->createInstance();
        if (!mat) throw std::runtime_error("Cannot allocate indicator material");
        hudMaterials_[index]=mat;
        mat->setParameter("skyMode",0.f);
        mat->setDepthCulling(false); // axes/aim retain overlay semantics
        mat->setParameter("tint",color);
        const auto e=entity(); hudEntities_[index]=e;
        engine_->getTransformManager().create(e,{},mat4f{});
        const auto result=RenderableManager::Builder(1).boundingBox(Box{{0,0,0},{1,1,1}})
            .geometry(0,RenderableManager::PrimitiveType::LINES,m.vertices,m.indices)
            .material(0,mat).castShadows(false).receiveShadows(false).culling(false).priority(7)
            .build(*engine_,e);
        if (result!=RenderableManager::Builder::Success) throw std::runtime_error("Cannot build viewport indicator");
        if (index<3) scene_->addEntity(e);
    }
    void ensureHudMaterial()
    {
        if (hudMaterial_) return;
        hudMaterial_=loadMaterial("hud.filamat");
        if (!hudMaterial_->hasParameter("skyMode") ||
            !hudMaterial_->hasParameter("angularForward") ||
            !hudMaterial_->hasParameter("angularRight") ||
            !hudMaterial_->hasParameter("angularUp") ||
            !hudMaterial_->hasParameter("sunDirection") ||
            !hudMaterial_->hasParameter("daylight")) {
            engine_->destroy(hudMaterial_);
            hudMaterial_=nullptr;
            throw std::runtime_error("Outdated hud.filamat: rebuild and stage the bridge and material together");
        }
    }
    void buildIndicators()
    {
        if (!hudEntities_[0].isNull()) return;
        ensureHudMaterial();
        const std::vector<visualization::Vec3> arrow{{0,0,0},{1,0,0},{1,0,0},{0.8,0.12,0},
                                                      {1,0,0},{0.8,-0.12,0}};
        addIndicator(0,arrow,{1,0.12f,0.12f,1});
        addIndicator(1,arrow,{0.12f,0.8f,0.25f,1});
        addIndicator(2,arrow,{0.25f,0.45f,1,1});
        std::vector<visualization::Vec3> corners;
        for (double x:{-1.,1.}) for (double y:{-1.,1.}) {
            corners.insert(corners.end(),{{x,y*0.75,0},{x,y*0.48,0},{x,y*0.75,0},{x*0.73,y*0.75,0}});
        }
        addIndicator(3,corners,{1,1,1,0.8f});
    }
    void updateIndicators(const visualization::CameraState& camera,visualization::Viewport viewport)
    {
        if (hudEntities_[0].isNull()) return;
        const auto p=visualization::screenPlane(camera,viewport);
        auto& tm=engine_->getTransformManager();
        const double length=std::min(34.,std::min(viewport.width,viewport.height)/5.);
        const auto x=double(viewport.width)/2-length*1.6;
        const auto y=-double(viewport.height)/2+length*1.6;
        for (std::size_t k=0;k<3;++k) {
            const visualization::Vec3 axes[]={{1,0,0},{0,1,0},{0,0,1}};
            const auto a=visualization::axisMarker(p,axes[k],x,y,length);
            tm.setTransform(tm.getInstance(hudEntities_[k]),transform({0,0,0,a,false,false,false},0,origin_));
        }
        const double scale=p.unitsPerPixel*std::min(32.,length);
        const visualization::Affine a{p.right*scale,p.up*scale,p.forward*scale,p.center};
        tm.setTransform(tm.getInstance(hudEntities_[3]),transform({0,0,0,a,false,false,false},0,origin_));
    }
    // Background and compass share the same world-independent angular
    // presentation, one unlit, fog-filtered material package, and ordinary
    // depth testing. Opaque authored geometry occludes both; transparent
    // scene geometry is drawn afterwards. No additional optical surfaces.
    static constexpr uint32_t compassCapacity=32766;
    void buildBackgroundDraw(MeshBuffers& m,utils::Entity& e,MaterialInstance*& mat,
                             uint32_t capacity,uint8_t priority,bool sky)
    {
        ensureHudMaterial();
        m.indexUpload.resize(capacity);
        for (uint32_t j=0;j<capacity;++j) m.indexUpload[j]=j;
        m.vertices=VertexBuffer::Builder().vertexCount(capacity).bufferCount(1)
            .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,0,sizeof(Vertex)).build(*engine_);
        m.indices=IndexBuffer::Builder().indexCount(capacity)
            .bufferType(IndexBuffer::IndexType::UINT).build(*engine_);
        if (!m.indices || !m.vertices) throw std::runtime_error("Cannot allocate angular background");
        m.indices->setBuffer(*engine_,IndexBuffer::BufferDescriptor(
            m.indexUpload.data(),m.indexUpload.size()*sizeof(uint32_t)));
        mat=hudMaterial_->createInstance();
        if (!mat) throw std::runtime_error("Cannot allocate angular background material");
        mat->setDepthCulling(true);
        mat->setParameter("skyMode",sky ? 1.f : 0.f);
        e=entity();
        engine_->getTransformManager().create(e,{},mat4f{});
        const auto result=RenderableManager::Builder(1).boundingBox(Box{{0,0,0},{1,1,1}})
            .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,m.vertices,m.indices,0,sky ? 6 : 3)
            .material(0,mat).castShadows(false).receiveShadows(false).culling(false)
            .priority(priority).build(*engine_,e);
        if (result!=RenderableManager::Builder::Success)
            throw std::runtime_error("Cannot build angular background");
    }
    void buildBackground()
    {
        if (backgroundMat_) return;
        buildBackgroundDraw(backgroundMesh_,backgroundEntity_,backgroundMat_,6,0,true);
        // Slight overscan avoids edge gaps after camera-relative float conversion.
        for (auto v:std::array<visualization::Vec3,6>{{
            {-1.01,-1.01,0},{1.01,-1.01,0},{1.01,1.01,0},
            {-1.01,-1.01,0},{1.01,1.01,0},{-1.01,1.01,0}}})
            backgroundMesh_.upload.push_back({float(v.x),float(v.y),0,0,0,0,1});
        backgroundMesh_.vertices->setBufferAt(*engine_,0,VertexBuffer::BufferDescriptor(
            backgroundMesh_.upload.data(),backgroundMesh_.upload.size()*sizeof(Vertex)));
        const auto sky=visualization::sky::daylightForSun(illumination_.rayDirection);
        const auto sun=visualization::fromYUp(sky.sun);
        backgroundMat_->setParameter("sunDirection",float3{float(sun.x),float(sun.y),float(sun.z)});
        backgroundMat_->setParameter("daylight",float4{float(sky.day),float(sky.twilight),float(sky.warm),
                                                       illumination_.direct>0 ? 1.f : 0.f});
        buildBackgroundDraw(compassMesh_,compassEntity_,compassMat_,compassCapacity,1,false);
        // Single solid stroke instead of a thin light line on a dark outline.
        // Navy ink by day (#13263B), ice-blue ink at night (#DAE9F7).
        const float3 ink=sky.day>=0.45 ? float3{19.f/255.f,38.f/255.f,59.f/255.f}
                                      : float3{218.f/255.f,233.f/255.f,247.f/255.f};
        compassMat_->setParameter("tint",float4{ink.x,ink.y,ink.z,1.f});
    }
    void showBackground(bool show)
    {
        if (show==backgroundVisible_) return;
        if (show) scene_->addEntity(backgroundEntity_);
        else scene_->remove(backgroundEntity_);
        backgroundVisible_=show;
    }
    void showCompass(bool show)
    {
        if (show==compassVisible_) return;
        if (show) scene_->addEntity(compassEntity_);
        else scene_->remove(compassEntity_);
        compassVisible_=show;
    }
    static void releaseCompassUpload(void*,std::size_t,void* user)
    {
        delete static_cast<std::vector<Vertex>*>(user);
    }
    void updateGeographicDirections(const visualization::CameraState& camera,visualization::Viewport viewport)
    {
        using namespace visualization;
        if (field_) return;
        if (!skyVisible_) { showCompass(false); showBackground(false); return; }
        buildBackground();
        const geography::AngularView angular(camera,viewport);
        if (!compassView_ || !compassView_->same(angular)) {
            const auto f=angular.forward,r=angular.horizontalRaySpan(),u=angular.verticalRaySpan();
            backgroundMat_->setParameter("angularForward",float3{float(f.x),float(f.y),float(f.z)});
            backgroundMat_->setParameter("angularRight",float3{float(r.x),float(r.y),float(r.z)});
            backgroundMat_->setParameter("angularUp",float3{float(u.x),float(u.y),float(u.z)});
            const auto points=geography::triangles(geography::strokes(angular),0);
            compassHasGeometry_=!points.empty();
            if (compassHasGeometry_) {
                if (points.size()>compassCapacity)
                    throw std::runtime_error("Geographic indicator capacity exceeded");
                auto upload=std::make_unique<std::vector<Vertex>>();
                upload->reserve(points.size());
                for (auto p:points) upload->push_back({float(p.x),float(p.y),0,0,0,0,1});
                auto* data=upload.release();
                compassMesh_.vertices->setBufferAt(*engine_,0,VertexBuffer::BufferDescriptor(
                    data->data(),data->size()*sizeof(Vertex),releaseCompassUpload,data));
                auto& rm=engine_->getRenderableManager();
                rm.setGeometryAt(rm.getInstance(compassEntity_),0,
                    RenderableManager::PrimitiveType::TRIANGLES,compassMesh_.vertices,compassMesh_.indices,0,points.size());
            }
            compassView_=angular;
        }
        const auto p=geography::backgroundPlane(camera,viewport,angular);
        const Affine a{p.right*p.unitsPerPixel,p.up*p.unitsPerPixel,p.forward*p.unitsPerPixel,p.center};
        const Affine full{a.x*angular.halfWidth,a.y*angular.halfHeight,a.z,a.origin};
        auto& tm=engine_->getTransformManager();
        tm.setTransform(tm.getInstance(backgroundEntity_),transform({0,0,0,full,false,false,false},0,origin_));
        if (compassHasGeometry_)
            tm.setTransform(tm.getInstance(compassEntity_),transform({0,0,0,a,false,false,false},0,origin_));
        showBackground(true);
        showCompass(compassHasGeometry_);
    }
    void addGrid()
    {
        if (!terrain_ || (terrain_->lines[0].empty() && terrain_->lines[1].empty() && terrain_->lines[2].empty()))
            return;
        QFile file(QDir(surface_.materialDirectory).filePath("grid.filamat"));
        if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open grid.filamat");
        const auto package=file.readAll();
        gridMaterial_=Material::Builder().package(package.constData(),std::size_t(package.size())).build(*engine_);
        if (!gridMaterial_) throw std::runtime_error("Cannot load grid material");
        for (std::size_t k=0;k<3;++k) {
            const auto& points=terrain_->lines[k];
            if (points.empty()) continue;
            auto& out=gridMeshes_[k];
            visualization::Bounds bounds;
            for (auto p:points) {
                bounds.add(p);
                out.indexUpload.push_back(std::uint32_t(out.upload.size()));
                out.upload.push_back({float(p.x),float(p.y),float(p.z),0,0,0,1});
            }
            const auto c=bounds.center(),half=(bounds.hi-bounds.lo)*0.5;
            out.box=Box{{float(c.x),float(c.y),float(c.z)},
                        {float(half.x+0.001),float(half.y+0.001),float(half.z+0.001)}};
            out.vertices=VertexBuffer::Builder().vertexCount(std::uint32_t(points.size())).bufferCount(1)
                .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,0,sizeof(Vertex)).build(*engine_);
            out.indices=IndexBuffer::Builder().indexCount(std::uint32_t(points.size()))
                .bufferType(IndexBuffer::IndexType::UINT).build(*engine_);
            if (!out.vertices || !out.indices) throw std::runtime_error("Cannot allocate World grid");
            out.vertices->setBufferAt(*engine_,0,VertexBuffer::BufferDescriptor(out.upload.data(),out.upload.size()*sizeof(Vertex)));
            out.indices->setBuffer(*engine_,IndexBuffer::BufferDescriptor(out.indexUpload.data(),out.indexUpload.size()*sizeof(std::uint32_t)));
            auto* mat=gridMaterial_->createInstance();
            if (!mat) throw std::runtime_error("Cannot allocate World grid material");
            realMaterials_.push_back(mat);
            // Ice-blue drafting lines: restrained minor grid, stronger
            // major grid and axes. The transparent grid material expects
            // premultiplied RGB.
            const float alpha[]={0.14f,0.30f,0.50f};
            const float a=alpha[k];
            mat->setParameter("tint",float4{154.f/255.f*a,184.f/255.f*a,208.f/255.f*a,a});
            auto e=entity();
            visualization::Affine pose; pose.origin=terrain_->origin;
            const visualization::Instance placement{0,0,0,pose,false,false,false};
            engine_->getTransformManager().create(e,{},transform(placement,0,origin_));
            const auto result=RenderableManager::Builder(1).boundingBox(out.box)
                .geometry(0,RenderableManager::PrimitiveType::LINES,out.vertices,out.indices)
                .material(0,mat).castShadows(false).receiveShadows(false).build(*engine_,e);
            if (result!=RenderableManager::Builder::Success)
                throw std::runtime_error("Cannot build World grid");
            scene_->addEntity(e);
        }
    }

    void addBatch(const std::vector<std::size_t>& ids)
    {
        std::vector<mat4f> matrices;
        matrices.reserve(ids.size());
        field::Vec lo{1e10,1e10,1e10},hi{-1e10,-1e10,-1e10};
        for (auto i : ids) {
            const auto& p = field_->panel(i);
            matrices.push_back(transform(p));
            const auto& mesh = field_->snapshot().meshes()[p.mesh];
            for (auto v : mesh.positions) {
                const auto c = field_scene::renderVector(p.transform.point(v));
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
            .castShadows(field_->panel(ids.front()).castsShadows)
            .receiveShadows(field_->panel(ids.front()).receivesShadows).build(*engine_,e);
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

public:
    void setSelection(std::optional<visualization::OccurrenceId> id) override
    {
        const auto* instance = id ? snapshot_->find(*id) : nullptr;
        if (id && (!instance || !instance->selectable))
            throw std::invalid_argument("Unknown visualization occurrence");
        if (!field_) {
            setSelections(id ? std::vector<visualization::OccurrenceId>{*id} : std::vector<visualization::OccurrenceId>{});
            return;
        }
        if (selectionVisible_) {
            scene_->remove(selection_);
            selectionVisible_ = false;
        }
        if (instance) {
            auto& tm = engine_->getTransformManager();
            tm.setTransform(tm.getInstance(selection_),transform(*instance,0.04));
            scene_->addEntity(selection_);
            selectionVisible_ = true;
        }
    }

    void setSelections(const std::vector<visualization::OccurrenceId>& ids) override
    {
        if (field_) { visualization::RendererBackend::setSelections(ids); return; }
        std::unordered_set<visualization::OccurrenceId> remaining(ids.begin(),ids.end());
        if (remaining.size()!=ids.size()) throw std::invalid_argument("Duplicate selection occurrence");
        std::vector<std::size_t> next;
        const auto& instances=snapshot_->instances();
        for (std::size_t k=0;k<instances.size();++k)
            if (instances[k].selectable && remaining.erase(instances[k].id) &&
                snapshot_->appearances()[instances[k].appearance].rgba[3]>0) next.push_back(k);
        if (!remaining.empty()) throw std::invalid_argument("Unknown visualization occurrence");
        // A pool of depth-tested line boxes, not replacement fill materials.
        // Selection changes never change the appearance or shadow flags.
        if (next==realSelection_) return;
        if (!next.empty()) buildSelectionOutline();
        const auto needed=next.size()/capacity_+(next.size()%capacity_!=0);
        if (needed>selectionBoxes_.size()) requireEntities(needed-selectionBoxes_.size());
        auto& rm=engine_->getRenderableManager();
        auto& tm=engine_->getTransformManager();
        for (std::size_t b=0;b<needed;++b) {
            const auto start=b*capacity_;
            const auto count=std::min(capacity_,next.size()-start);
            std::vector<mat4f> matrices;
            matrices.reserve(capacity_);
            visualization::Bounds bounds;
            for (std::size_t k=start;k<start+count;++k) {
                const auto& i=instances[next[k]];
                const auto pose=visualization::selectionBoxPose(realMeshes_[i.mesh].localBounds,i.transform);
                matrices.push_back(transform({0,0,0,pose,false,false,false},0,origin_));
                for (auto c:visualization::selectionCorners) bounds.add(visualization::toYUp(pose.point(c)-origin_));
            }
            if (b==selectionBoxes_.size()) {
                const auto e=entity();
                // Allocate a fixed-capacity table; draw only occupied slots.
                matrices.resize(capacity_,mat4f{});
                auto* buffer=createInstanceBuffer(matrices);
                selectionBoxes_.push_back({e,buffer});
                tm.create(e,{},mat4f{});
                const auto result=RenderableManager::Builder(1)
                    .boundingBox(worldBox(bounds))
                    .geometry(0,RenderableManager::PrimitiveType::LINES,
                              outlineMesh_.vertices,outlineMesh_.indices)
                    .material(0,outlineMat_).castShadows(false).receiveShadows(false)
                    .instances(count,buffer).build(*engine_,e);
                if (result!=RenderableManager::Builder::Success)
                    throw std::runtime_error("Cannot build selection outline batch");
                scene_->addEntity(e);
            } else {
                auto& box=selectionBoxes_[b];
                box.transforms->setLocalTransforms(matrices.data(),count);
                const auto handle=rm.getInstance(box.entity);
                rm.setAxisAlignedBoundingBox(handle,worldBox(bounds));
                rm.setInstanceCount(handle,count);
            }
        }
        for (std::size_t b=needed;b<selectionBoxes_.size();++b)
            rm.setInstanceCount(rm.getInstance(selectionBoxes_[b].entity),0);
        realSelection_=std::move(next);
    }

private:
    void buildSelectionOutline()
    {
        if (outlineMaterial_) return;
        outlineMaterial_=loadMaterial("grid.filamat");
        outlineMat_=outlineMaterial_->createInstance();
        if (!outlineMat_) throw std::runtime_error("Cannot allocate selection outline material");
        // Solar-gold presentation accent (#FFCD55), not a material change.
        outlineMat_->setParameter("tint",float4{1.f,205.f/255.f,85.f/255.f,1.f});
        auto& m=outlineMesh_;
        for (auto p:visualization::selectionCorners)
            m.upload.push_back({float(p.x),float(p.y),float(p.z),0,0,0,1});
        m.indexUpload.assign(visualization::selectionEdges.begin(),visualization::selectionEdges.end());
        m.vertices=VertexBuffer::Builder().vertexCount(uint32_t(m.upload.size())).bufferCount(1)
            .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,0,sizeof(Vertex)).build(*engine_);
        m.indices=IndexBuffer::Builder().indexCount(uint32_t(m.indexUpload.size()))
            .bufferType(IndexBuffer::IndexType::UINT).build(*engine_);
        if (!m.indices || !m.vertices) throw std::runtime_error("Cannot allocate selection box mesh");
        m.vertices->setBufferAt(*engine_,0,VertexBuffer::BufferDescriptor(m.upload.data(),m.upload.size()*sizeof(Vertex)));
        m.indices->setBuffer(*engine_,IndexBuffer::BufferDescriptor(m.indexUpload.data(),m.indexUpload.size()*sizeof(uint32_t)));
    }

public:
    void setRayOverlay(const visualization::RayOverlay& data) override
    {
        data.validate();
        const bool same=data.lengths==overlayData_.lengths && data.points.size()==overlayData_.points.size() &&
            std::equal(data.points.begin(),data.points.end(),overlayData_.points.begin(),
                [](auto a,auto b){return a.x==b.x && a.y==b.y && a.z==b.z;});
        if (!same) {
            // Fence outstanding uploads before releasing their CPU storage.
            engine_->flushAndWait();
            clearOverlayGeometry();
            overlayData_=data;
            if (!data.points.empty()) buildOverlayGeometry(data);
        }
        setOverlayVisible(overlayLines_,data.rays);
        setOverlayVisible(overlayPoints_,data.photons);
    }

private:
    struct OverlayDraw {
        utils::Entity entity;
        bool allocated=false,visible=false;
        IndexBuffer* buffer=nullptr;
        std::vector<uint32_t> indices;
    };
    void setOverlayVisible(OverlayDraw& draw,bool visible)
    {
        if (!draw.allocated || draw.visible==visible) return;
        if (visible) scene_->addEntity(draw.entity); else scene_->remove(draw.entity);
        draw.visible=visible;
    }
    void clearOverlayGeometry() noexcept
    {
        for (auto* draw:{&overlayLines_,&overlayPoints_}) {
            if (draw->allocated) {
                if (draw->visible) scene_->remove(draw->entity);
                engine_->destroy(draw->entity);
                utils::EntityManager::get().destroy(draw->entity);
            }
            if (draw->buffer) engine_->destroy(draw->buffer);
            *draw=OverlayDraw{};
        }
        if (overlayVertices_) engine_->destroy(overlayVertices_);
        overlayVertices_=nullptr;
        overlayUpload_.clear();
    }
    void buildOverlayGeometry(const visualization::RayOverlay& data)
    {
        if (!overlayMaterial_) {
            // Same SDK-matched unlit, depth-tested, non-depth-writing
            // material as the existing World grid; no new shader dependency.
            QFile file(QDir(surface_.materialDirectory).filePath("grid.filamat"));
            if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open overlay material");
            const auto package=file.readAll();
            overlayMaterial_=Material::Builder().package(package.constData(),std::size_t(package.size())).build(*engine_);
            if (!overlayMaterial_) throw std::runtime_error("Cannot load overlay material");
            overlayRayMat_=overlayMaterial_->createInstance();
            overlayPhotonMat_=overlayMaterial_->createInstance();
            if (!overlayRayMat_ || !overlayPhotonMat_) throw std::runtime_error("Cannot allocate overlay colors");
            overlayRayMat_->setParameter("tint",float4{1,1,0.8f,1});
            overlayPhotonMat_->setParameter("tint",float4{1,1,0,1});
        }
        visualization::Bounds bounds;
        overlayUpload_.reserve(data.points.size());
        for (const auto& p:data.points) {
            const auto world=visualization::toYUp(p-origin_);
            constexpr auto max=std::numeric_limits<float>::max()/4;
            if (!visualization::finite(world) || std::max({std::abs(world.x),std::abs(world.y),std::abs(world.z)})>max)
                throw std::invalid_argument("Ray overlay outside renderer coordinate range");
            bounds.add(world);
            overlayUpload_.push_back({float(world.x),float(world.y),float(world.z),0,0,0,1});
        }
        const auto center=bounds.center(),half=(bounds.hi-bounds.lo)*0.5;
        const Box box{{float(center.x),float(center.y),float(center.z)},
                      {float(half.x+0.001),float(half.y+0.001),float(half.z+0.001)}};
        overlayVertices_=VertexBuffer::Builder().vertexCount(uint32_t(overlayUpload_.size())).bufferCount(1)
            .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,0,sizeof(Vertex))
            .attribute(VertexAttribute::TANGENTS,0,VertexBuffer::AttributeType::FLOAT4,offsetof(Vertex,tx),sizeof(Vertex))
            .build(*engine_);
        if (!overlayVertices_) throw std::runtime_error("Cannot allocate overlay vertex buffer");
        overlayVertices_->setBufferAt(*engine_,0,VertexBuffer::BufferDescriptor(overlayUpload_.data(),overlayUpload_.size()*sizeof(Vertex)));
        overlayLines_.indices=data.lineIndices();
        overlayPoints_.indices.resize(data.points.size());
        std::iota(overlayPoints_.indices.begin(),overlayPoints_.indices.end(),uint32_t(0));
        auto build=[&](OverlayDraw& draw,RenderableManager::PrimitiveType type,MaterialInstance* material) {
            if (draw.indices.empty()) return;
            draw.buffer=IndexBuffer::Builder().indexCount(uint32_t(draw.indices.size())).bufferType(IndexBuffer::IndexType::UINT).build(*engine_);
            if (!draw.buffer) throw std::runtime_error("Cannot allocate overlay index buffer");
            draw.buffer->setBuffer(*engine_,IndexBuffer::BufferDescriptor(draw.indices.data(),draw.indices.size()*sizeof(uint32_t)));
            // Separate from the scientific scene entity table: never pickable,
            // no shadow casting or reception; opaque plant geometry occludes it.
            draw.entity=allocateEntity(); draw.allocated=true;
            engine_->getTransformManager().create(draw.entity,{},mat4f{});
            const auto result=RenderableManager::Builder(1).boundingBox(box)
                .geometry(0,type,overlayVertices_,draw.buffer).material(0,material)
                .castShadows(false).receiveShadows(false).build(*engine_,draw.entity);
            if (result!=RenderableManager::Builder::Success) throw std::runtime_error("Cannot build ray overlay");
        };
        build(overlayLines_,RenderableManager::PrimitiveType::LINES,overlayRayMat_);
        build(overlayPoints_,RenderableManager::PrimitiveType::POINTS,overlayPhotonMat_);
    }
public:
    void setStyle(visualization::DrawMode mode,bool aim) override
    {
        using visualization::DrawMode;
        if (field_) throw std::logic_error("Display styles are only for native scenes");
        buildIndicators();
        if (aim!=aimVisible_) {
            if (aim) scene_->addEntity(hudEntities_[3]); else scene_->remove(hudEntities_[3]);
            aimVisible_=aim;
        }
        if (mode==drawMode_) return;
        if (mode!=DrawMode::Material) buildWireMeshes();
        const auto& instances=snapshot_->instances();
        for (const auto& draw:nativeBatches_) {
            if (!instances[draw.plan.members.front()].selectable) continue;
            if ((mode==DrawMode::Mesh)!=(drawMode_==DrawMode::Mesh)) {
                if (mode==DrawMode::Mesh) scene_->remove(draw.solid);
                else scene_->addEntity(draw.solid);
            }
            if ((mode==DrawMode::Material)!=(drawMode_==DrawMode::Material) && !draw.wire.isNull()) {
                if (mode==DrawMode::Material) scene_->remove(draw.wire);
                else scene_->addEntity(draw.wire);
            }
        }
        // Preserve the terrain's depth priority when switching draw modes.
        applySurfaceDepthBias(*snapshot_,mode);
        drawMode_=mode;
    }
    void setAtmosphere(bool sky,bool haze) override
    {
        if (field_) throw std::logic_error("Atmosphere is only for native scenes");
        skyVisible_=sky;
        hazeVisible_=haze;
        applyAtmosphere();
    }
private:
    void applyAtmosphere()
    {
        View::FogOptions fog;
        fog.enabled=hazeVisible_;
        // Homogeneous, very light, display-only extinction. No optical
        // transmission parameters, no fog on the already generated sky.
        fog.distance=0.f;
        fog.cutOffDistance=1e8f;
        fog.heightFalloff=0.f;
        fog.height=0.f;
        fog.density=visualization::sky::visualExtinctionPerMetre;
        fog.maximumOpacity=visualization::sky::visualMaximumHaze;
        fog.color={0.72f,0.82f,1.f};
        fog.fogColorFromIbl=skyTexture_!=nullptr;
        fog.inScatteringSize=-1.f;
        view_->setFogOptions(fog);
    }
public:
    void setShadows(bool enabled) override { view_->setShadowingEnabled(enabled); }
    visualization::Capabilities capabilities() const override
    {
        return {backend_,true,true,true,capacity_,true};
    }
    visualization::BackendReport report() const override
    {
        return {builtInstances_,field_ ? instanceBuffers_.size() : nativeBatches_.size(),
                builtInstances_*sizeof(mat4f),
                view_->isShadowingEnabled(),antialiasingConfigured(),
                view_->getMultiSampleAntiAliasingOptions().enabled
                    ? int(view_->getMultiSampleAntiAliasingOptions().sampleCount) : 1,
                view_->getAntiAliasing()==View::AntiAliasing::FXAA,
                view_->getTemporalAntiAliasingOptions().enabled,view_->isPostProcessingEnabled()};
    }
    visualization::FrameResult submit(const visualization::CameraState& camera,
                                      visualization::Viewport size) override
    {
        view_->setViewport({0,0,size.width,size.height});
        const double aspect=double(size.width)/size.height;
        if (camera.projection==visualization::Projection::Orthographic) {
            const double h=camera.orthographicHeight*0.5, w=h*aspect;
            camera_->setProjection(Camera::Projection::ORTHO,-w,w,-h,h,
                                   camera.nearPlane,camera.farPlane);
        } else {
            camera_->setProjection(camera.verticalFovDegrees,aspect,
                                   camera.nearPlane,camera.farPlane,Camera::Fov::VERTICAL);
        }
        camera_->lookAt(toDouble(camera.eye-origin_),toDouble(camera.target-origin_),toDouble(camera.up));
        updateIndicators(camera,size);
        updateGeographicDirections(camera,size);
        if (!renderer_->beginFrame(swap_)) return visualization::FrameResult::Deferred;
        renderer_->render(view_);
        renderer_->endFrame();
        return visualization::FrameResult::Submitted;
    }
    void flush() override { engine_->flushAndWait(); }

    visualization::RevisionKind replaceScene(const visualization::SceneSnapshot& next,
        const visualization::Illumination& light,visualization::Vec3 origin,
        const visualization::TerrainGeometry& terrain,double maxOriginShift) override
    {
        using namespace visualization;
        if (field_ || !snapshot_ || !terrain_) throw std::logic_error("Native revision required");
        const auto shift=origin-origin_;
        if (dot(shift,shift)<=maxOriginShift*maxOriginShift &&
            reusableScene(*snapshot_,next,*terrain_,terrain,illumination_,light) &&
            std::equal(snapshot_->instances().begin(),snapshot_->instances().end(),next.instances().begin(),
                [](const auto& a,const auto& b){return positiveHandedness(a.transform)==positiveHandedness(b.transform);})) {
            // Clear revision-local highlights before switching slot identity;
            // the authoritative Qt selection is reapplied by the host.
            setSelections({});
            auto& tm=engine_->getTransformManager();
            auto& rm=engine_->getRenderableManager();
            for (auto& draw:nativeBatches_) {
                const bool changed=std::any_of(draw.plan.members.begin(),draw.plan.members.end(),
                    [&](auto k){return !samePlacement(next.instances()[k].transform,snapshot_->instances()[k].transform);});
                if (!changed) continue;
                if (draw.transforms) {
                    std::vector<mat4f> matrices;
                    draw.box=batchTransforms(next,draw.plan,matrices);
                    draw.transforms->setLocalTransforms(matrices.data(),matrices.size());
                    rm.setAxisAlignedBoundingBox(rm.getInstance(draw.solid),draw.box);
                    if (!draw.wire.isNull()) rm.setAxisAlignedBoundingBox(rm.getInstance(draw.wire),draw.box);
                } else {
                    const auto matrix=transform(next.instances()[draw.plan.members.front()],0,origin_);
                    tm.setTransform(tm.getInstance(draw.solid),matrix);
                    if (!draw.wire.isNull()) tm.setTransform(tm.getInstance(draw.wire),matrix);
                }
            }
            for (std::size_t k=0;k<next.appearances().size();++k) {
                const auto display=displayMaterial(next.appearances()[k],reflectiveMirrors_);
                if (display!=displayMaterial(snapshot_->appearances()[k],reflectiveMirrors_))
                    applyDisplayMaterial(realMaterials_[k],display);
            }
            snapshot_=&next;
            terrain_=&terrain;
            return RevisionKind::Incremental;
        }
        // Structural changes retire only scene resources. The native
        // engine, renderer, swapchain, view and camera remain alive.
        retireScene();
        origin_=origin;
        snapshot_=&next;
        terrain_=&terrain;
        scene_=engine_->createScene();
        if (!scene_) throw std::runtime_error("Cannot allocate replacement scene");
        view_->setScene(scene_);
        populateScene(next,light);
        return RevisionKind::Rebuilt;
    }

private:
    void retireScene() noexcept
    {
        engine_->flushAndWait();
        clearOverlayGeometry();
        if (overlayRayMat_) engine_->destroy(overlayRayMat_);
        if (overlayPhotonMat_) engine_->destroy(overlayPhotonMat_);
        if (overlayMaterial_) engine_->destroy(overlayMaterial_);
        if (view_) view_->setScene(nullptr);
        if (scene_) engine_->destroy(scene_);
        scene_=nullptr;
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
        for (const auto& m:realMeshes_) {
            if (m.indices) engine_->destroy(m.indices);
            if (m.edges) engine_->destroy(m.edges);
            if (m.vertices) engine_->destroy(m.vertices);
        }
        for (const auto& m:gridMeshes_) {
            if (m.indices) engine_->destroy(m.indices);
            if (m.vertices) engine_->destroy(m.vertices);
        }
        for (const auto& m:hudMeshes_) {
            if (m.indices) engine_->destroy(m.indices);
            if (m.vertices) engine_->destroy(m.vertices);
        }
        for (const auto* m:{&backgroundMesh_,&compassMesh_}) {
            if (m->indices) engine_->destroy(m->indices);
            if (m->vertices) engine_->destroy(m->vertices);
        }
        if (backgroundMat_) engine_->destroy(backgroundMat_);
        if (compassMat_) engine_->destroy(compassMat_);
        for (auto* m:hudMaterials_) if (m) engine_->destroy(m);
        if (hudMaterial_) engine_->destroy(hudMaterial_);
        if (wireMat_) engine_->destroy(wireMat_);
        if (outlineMesh_.indices) engine_->destroy(outlineMesh_.indices);
        if (outlineMesh_.vertices) engine_->destroy(outlineMesh_.vertices);
        if (outlineMat_) engine_->destroy(outlineMat_);
        if (outlineMaterial_) engine_->destroy(outlineMaterial_);
        if (wireMaterial_) engine_->destroy(wireMaterial_);
        for (auto* m:realMaterials_) engine_->destroy(m);
        if (gridMaterial_) engine_->destroy(gridMaterial_);
        if (transparent_) engine_->destroy(transparent_);
        if (mirrorMaterial_) engine_->destroy(mirrorMaterial_);
        if (material_) engine_->destroy(material_);
        if (ambient_) engine_->destroy(ambient_);
        if (skyTexture_) engine_->destroy(skyTexture_);
        // All CPU upload memory can now be released after the initial fence.
        overlayData_={}; overlayRayMat_=overlayPhotonMat_=nullptr; overlayMaterial_=nullptr;
        entities_.clear(); instanceBuffers_.clear(); nativeBatches_.clear(); realSelection_.clear();
        realMeshes_.clear(); realMaterials_.clear();
        gridMeshes_={}; hudMeshes_={}; hudEntities_={}; hudMaterials_={};
        backgroundMesh_={}; compassMesh_={}; backgroundEntity_={}; compassEntity_={};
        backgroundMat_=compassMat_=nullptr;
        compassView_.reset(); backgroundVisible_=compassVisible_=compassHasGeometry_=false;
        indices_=nullptr; vertices_=nullptr;
        selectionMat_=groundMat_=mirrorsMat_=nullptr;
        hudMaterial_=wireMaterial_=gridMaterial_=transparent_=mirrorMaterial_=material_=nullptr;
        wireMat_=nullptr;
        selectionBoxes_.clear(); outlineMesh_={}; outlineMat_=nullptr; outlineMaterial_=nullptr;
        ambient_=nullptr; skyTexture_=nullptr;
        drawMode_=visualization::DrawMode::Material;
        aimVisible_=false; selectionVisible_=false; hasMirrors_=false;
        builtInstances_=0; capacity_=0;
    }

public:
    void shutdown() noexcept override
    {
        if (!engine_) return;
        retireScene();
        if (view_) engine_->destroy(view_);
        if (!cameraEntity_.isNull()) {
            engine_->destroy(cameraEntity_);
            utils::EntityManager::get().destroy(cameraEntity_);
        }
        if (renderer_) engine_->destroy(renderer_);
        if (swap_) engine_->destroy(swap_);
        Engine::destroy(&engine_);
        engine_ = nullptr;
        skyCube_={}; skyDirection_.reset();
    }

private:
    visualization::RayOverlay overlayData_;
    OverlayDraw overlayLines_,overlayPoints_;
    VertexBuffer* overlayVertices_=nullptr;
    std::vector<Vertex> overlayUpload_;
    Material* overlayMaterial_=nullptr;
    MaterialInstance *overlayRayMat_=nullptr,*overlayPhotonMat_=nullptr;
    FilamentSurface surface_;
    const field_scene::FieldScene* field_=nullptr;
    const visualization::SceneSnapshot* snapshot_=nullptr;
    visualization::Vec3 origin_{};
    const visualization::TerrainGeometry* terrain_=nullptr;
    bool reflectiveMirrors_=false,hasMirrors_=false;
    Material* mirrorMaterial_=nullptr;
    visualization::sky::Cube skyCube_;
    std::optional<visualization::Vec3> skyDirection_;
    bool skyVisible_=true,hazeVisible_=true;
    Texture* skyTexture_=nullptr;
    std::array<MeshBuffers,3> gridMeshes_{};
    Material* gridMaterial_=nullptr;
    std::vector<MeshBuffers> realMeshes_;
    std::vector<MaterialInstance*> realMaterials_;
    std::vector<NativeDrawBatch> nativeBatches_;
    std::vector<std::size_t> realSelection_;
    Material* wireMaterial_=nullptr;
    MaterialInstance* wireMat_=nullptr;
    Material* outlineMaterial_=nullptr;
    MaterialInstance* outlineMat_=nullptr;
    MeshBuffers outlineMesh_;
    std::vector<SelectionBatch> selectionBoxes_;
    MeshBuffers backgroundMesh_,compassMesh_;
    utils::Entity backgroundEntity_{},compassEntity_{};
    MaterialInstance *backgroundMat_=nullptr,*compassMat_=nullptr;
    std::optional<visualization::geography::AngularView> compassView_;
    bool backgroundVisible_=false,compassVisible_=false,compassHasGeometry_=false;
    Material* hudMaterial_=nullptr;
    std::array<MeshBuffers,4> hudMeshes_{};
    std::array<utils::Entity,4> hudEntities_{};
    std::array<MaterialInstance*,4> hudMaterials_{};
    visualization::DrawMode drawMode_=visualization::DrawMode::Material;
    bool aimVisible_=false;
    Material* transparent_=nullptr;
    visualization::RenderOptions options_;
    visualization::GraphicsApi backend_=visualization::GraphicsApi::Unknown;
    std::size_t capacity_=0,builtInstances_=0;
    bool selectionVisible_=false;
    Engine* engine_=nullptr;
    SwapChain* swap_=nullptr;
    Renderer* renderer_=nullptr;
    Scene* scene_=nullptr;
    View* view_=nullptr;
    Camera* camera_=nullptr;
    utils::Entity cameraEntity_{};
    visualization::Illumination illumination_{};
    Material* material_=nullptr;
    IndirectLight* ambient_=nullptr;
    MaterialInstance *mirrorsMat_=nullptr,*groundMat_=nullptr,*selectionMat_=nullptr;
    std::array<Vertex,4> quad_{};
    std::array<std::uint16_t,6> triangles_{};
    VertexBuffer* vertices_=nullptr;
    IndexBuffer* indices_=nullptr;
    utils::Entity ground_,selection_;
    std::vector<utils::Entity> entities_;
    std::vector<InstanceBuffer*> instanceBuffers_;
};

} // namespace

std::unique_ptr<visualization::RendererBackend>
makeFilamentBackend(FilamentSurface surface,const field_scene::FieldScene& field)
{
    return std::make_unique<FilamentBackend>(std::move(surface),field);
}

std::unique_ptr<visualization::RendererBackend>
makeFilamentBackend(FilamentSurface surface,visualization::Vec3 displayOrigin,
                    const visualization::TerrainGeometry& terrain,bool reflectiveMirrors)
{
    return std::make_unique<FilamentBackend>(std::move(surface),displayOrigin,terrain,reflectiveMirrors);
}
