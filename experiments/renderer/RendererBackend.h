#pragma once

// Experimental presentation boundary. No toolkit, native surface or SDK
// types cross this interface; all world data use SceneSnapshot coordinates.
#include "SceneSnapshot.h"
#include "RayOverlay.h"
#include <algorithm>
#include <memory>
#include <optional>

namespace visualization {

enum class GraphicsApi { Auto, OpenGL, Vulkan, Metal, Unknown };
enum class Antialiasing { None, Msaa4, Msaa8, Post, Fxaa, Taa };
enum class Projection { Perspective, Orthographic };
enum class DrawMode { Material, Mesh, Both };
enum class FrameResult { Submitted, Deferred };
enum class SessionState { Fresh, Ready, Failed, Closed };
enum class RevisionKind { Incremental, Rebuilt };
struct TerrainGeometry;

struct RenderOptions {
    GraphicsApi api = GraphicsApi::Auto;
    Antialiasing aa = Antialiasing::None;
    bool shadows = true, stable = true;
    int mapSize = 2048, cascades = 4;
    bool automaticInstancing = false;
};
struct Viewport { std::uint32_t width, height; };
struct CameraState {
    Vec3 eye, target, up{0,0,1};
    double verticalFovDegrees = 52, nearPlane = 0.1, farPlane = 1000;
    Projection projection = Projection::Perspective;
    double orthographicHeight = 1;
};
struct Illumination {
    // Ray propagation direction, not a vector from the scene toward the sun.
    Vec3 rayDirection;
    float direct = 100000.f, ambient = 12000.f; // visual styling only
};
struct PickRay { Vec3 origin, direction; };
struct Capabilities {
    GraphicsApi resolvedApi = GraphicsApi::Unknown;
    bool perspective = false, selection = false, visualShadows = false;
    std::size_t instanceBatchCapacity = 0;
    bool orthographic = false;
};
struct BackendReport {
    std::size_t instances = 0, batches = 0, matrixPayloadBytes = 0;
    bool shadowingEnabled = false, aaConfigured = false;
    int msaaConfiguredSamples = 1;
    bool fxaaEnabled = false, taaEnabled = false, postProcessing = false;
};

inline Vec3 normalized(Vec3 v)
{
    const double n = std::sqrt(dot(v,v));
    if (!finite(v) || !std::isfinite(n) || n<=0)
        throw std::invalid_argument("Invalid direction");
    return v*(1.0/n);
}
inline void validateCamera(const CameraState& c)
{
    if ((c.projection!=Projection::Perspective && c.projection!=Projection::Orthographic) ||
        !std::isfinite(c.orthographicHeight) || c.orthographicHeight<=0 ||
        !finite(c.eye) || !finite(c.target) || !finite(c.up) ||
        !std::isfinite(c.verticalFovDegrees) || c.verticalFovDegrees<=0 || c.verticalFovDegrees>=180 ||
        !std::isfinite(c.nearPlane) || !std::isfinite(c.farPlane) ||
        c.nearPlane<=0 || c.farPlane<=c.nearPlane)
        throw std::invalid_argument("Invalid presentation camera");
    const auto f = normalized(c.target-c.eye);
    const auto u = normalized(c.up);
    if (dot(cross(f,u),cross(f,u))<1e-20)
        throw std::invalid_argument("Degenerate camera orientation");
}
inline void validateIllumination(const Illumination& l)
{
    const double square = dot(l.rayDirection,l.rayDirection);
    if (!finite(l.rayDirection) || !std::isfinite(square) || std::abs(square-1)>1e-6 ||
        !std::isfinite(l.direct) || !std::isfinite(l.ambient) || l.direct<0 || l.ambient<0)
        throw std::invalid_argument("Invalid presentation light");
}
inline CameraState orbitCamera(double span,double orbit,double elevation,double zoom)
{
    constexpr double pi = 3.14159265358979323846;
    if (!std::isfinite(span) || span<=0 || !std::isfinite(orbit) ||
        !std::isfinite(elevation) || !std::isfinite(zoom) || zoom<=0)
        throw std::invalid_argument("Invalid orbit parameters");
    const double a=orbit*pi/180, b=elevation*pi/180, r=span*1.4*zoom;
    CameraState c;
    c.eye={r*std::sin(a)*std::cos(b),-r*std::cos(a)*std::cos(b),r*std::sin(b)};
    c.nearPlane=std::max(0.1,r-span);
    c.farPlane=r+1.5*span;
    validateCamera(c);
    return c;
}
inline PickRay perspectivePickRay(const CameraState& c,Viewport viewport,double x,double y)
{
    constexpr double pi = 3.14159265358979323846;
    validateCamera(c);
    if (c.projection!=Projection::Perspective || !viewport.width || !viewport.height || !std::isfinite(x) || !std::isfinite(y))
        throw std::invalid_argument("Invalid pick viewport");
    const auto f=normalized(c.target-c.eye);
    const auto right=normalized(cross(f,c.up));
    const auto up=cross(right,f);
    const double t=std::tan(c.verticalFovDegrees*0.5*pi/180);
    const double sx=(2*x/viewport.width-1)*t*viewport.width/viewport.height;
    const double sy=(1-2*y/viewport.height)*t;
    return {c.eye,normalized(f+right*sx+up*sy)};
}

// Pixel coordinates have a top-left origin. Orthographic rays are parallel
// and originate in the camera plane; clipping uses the same forward depth.
inline PickRay cameraPickRay(const CameraState& c,Viewport viewport,double x,double y)
{
    if (c.projection==Projection::Perspective) return perspectivePickRay(c,viewport,x,y);
    validateCamera(c);
    if (!viewport.width || !viewport.height || !std::isfinite(x) || !std::isfinite(y))
        throw std::invalid_argument("Invalid pick viewport");
    const auto f=normalized(c.target-c.eye);
    const auto right=normalized(cross(f,c.up));
    const auto up=cross(right,f);
    const double halfH=c.orthographicHeight*0.5;
    const double sx=(2*x/viewport.width-1)*halfH*viewport.width/viewport.height;
    const double sy=(1-2*y/viewport.height)*halfH;
    const auto origin=c.eye+right*sx+up*sy;
    if (!finite(origin)) throw std::invalid_argument("Invalid orthographic pick origin");
    return {origin,f};
}

class RendererBackend {
public:
    virtual ~RendererBackend() = default;
    // The host supplies platform integration when constructing the adapter.
    // The snapshot is borrowed, read-only and must outlive the session.
    virtual void initialize(const SceneSnapshot&,const RenderOptions&,const Illumination&)=0;
    virtual RevisionKind replaceScene(const SceneSnapshot&,const Illumination&,Vec3,
                                     const TerrainGeometry&,double) {
        throw std::logic_error("Scene replacement unsupported");
    }
    virtual Capabilities capabilities() const=0;
    virtual BackendReport report() const=0;
    virtual FrameResult submit(const CameraState&,Viewport)=0;
    virtual void setShadows(bool)=0;
    virtual void setSelection(std::optional<OccurrenceId>)=0;
    virtual void setSelections(const std::vector<OccurrenceId>& ids) {
        if (ids.size()>1) throw std::invalid_argument("Multiple highlights unsupported");
        setSelection(ids.empty() ? std::nullopt : std::optional<OccurrenceId>(ids.front()));
    }
    virtual void setRayOverlay(const RayOverlay&) { throw std::logic_error("Ray overlays unsupported"); }
    virtual void setAtmosphere(bool,bool) { throw std::logic_error("Atmosphere unsupported"); }
    virtual void setStyle(DrawMode,bool) { throw std::logic_error("Display styles unsupported"); }
    virtual void flush()=0;
    virtual void shutdown() noexcept=0;
};

// One session per native surface; never silently change backend or apply
// edits to the authoritative scene. Failure closes resources, then propagates
// to the host. A future host may explicitly construct an alternative adapter.
class RendererSession {
public:
    explicit RendererSession(std::unique_ptr<RendererBackend> backend)
        : backend_(std::move(backend))
    {
        if (!backend_) throw std::invalid_argument("Missing renderer");
    }
    ~RendererSession() { close(); }
    RendererSession(const RendererSession&)=delete;
    RendererSession& operator=(const RendererSession&)=delete;

    SessionState state() const { return state_; }
    void initialize(const SceneSnapshot& scene,const RenderOptions& options,const Illumination& light)
    {
        if (state_!=SessionState::Fresh) throw std::logic_error("Renderer already initialized or closed");
        validateIllumination(light);
        if (options.api==GraphicsApi::Unknown ||
            (options.mapSize!=1024 && options.mapSize!=2048 && options.mapSize!=4096) ||
            options.cascades<1 || options.cascades>4)
            throw std::invalid_argument("Invalid renderer options");
        try {
            backend_->initialize(scene,options,light);
            capabilities_=backend_->capabilities();
            if (capabilities_.resolvedApi==GraphicsApi::Unknown ||
                capabilities_.resolvedApi==GraphicsApi::Auto ||
                (options.api!=GraphicsApi::Auto && options.api!=capabilities_.resolvedApi) ||
                !capabilities_.perspective || !capabilities_.selection ||
                !capabilities_.visualShadows || !capabilities_.instanceBatchCapacity)
                throw std::runtime_error("Renderer does not satisfy requested capabilities");
            scene_=&scene;
            state_=SessionState::Ready;
        } catch (...) { fail(); throw; }
    }
    // The host retains both snapshots until replacement succeeds.
    RevisionKind replaceScene(const SceneSnapshot& scene,const Illumination& light,
                              Vec3 origin,const TerrainGeometry& terrain,double maxOriginShift)
    {
        ready();
        validateIllumination(light);
        if (!finite(origin) || !std::isfinite(maxOriginShift) || maxOriginShift<=0)
            throw std::invalid_argument("Invalid replacement origin");
        try {
            const auto result=backend_->replaceScene(scene,light,origin,terrain,maxOriginShift);
            scene_=&scene;
            return result;
        } catch (...) { fail(); throw; }
    }
    Capabilities capabilities() const { ready(); return capabilities_; }
    BackendReport report() const { ready(); return backend_->report(); }
    FrameResult submit(const CameraState& camera,Viewport viewport)
    {
        ready();
        if (!viewport.width || !viewport.height) return FrameResult::Deferred;
        validateCamera(camera);
        if (camera.projection==Projection::Orthographic && !capabilities_.orthographic)
            throw std::invalid_argument("Renderer does not support orthographic projection");
        try { return backend_->submit(camera,viewport); }
        catch (...) { fail(); throw; }
    }
    void setShadows(bool enabled)
    {
        ready();
        try { backend_->setShadows(enabled); }
        catch (...) { fail(); throw; }
    }
    void setSelection(std::optional<OccurrenceId> id)
    {
        ready();
        if (id) {
            const auto* i=scene_->find(*id);
            if (!i || !i->selectable) throw std::invalid_argument("Unknown or nonselectable occurrence");
        }
        try { backend_->setSelection(id); }
        catch (...) { fail(); throw; }
    }
    void setSelections(const std::vector<OccurrenceId>& ids)
    {
        ready();
        if (ids.size()<=1) { setSelection(ids.empty() ? std::nullopt : std::optional<OccurrenceId>(ids.front())); return; }
        std::unordered_set<OccurrenceId> remaining(ids.begin(),ids.end());
        if (remaining.size()!=ids.size()) throw std::invalid_argument("Duplicate selection occurrence");
        for (const auto& instance:scene_->instances())
            if (instance.selectable) remaining.erase(instance.id);
        if (!remaining.empty()) throw std::invalid_argument("Unknown or nonselectable occurrence");
        try { backend_->setSelections(ids); }
        catch (...) { fail(); throw; }
    }
    void setRayOverlay(const RayOverlay& overlay)
    {
        ready();
        overlay.validate();
        try { backend_->setRayOverlay(overlay); }
        catch (...) { fail(); throw; }
    }
    void setAtmosphere(bool sky,bool haze)
    {
        ready();
        try { backend_->setAtmosphere(sky,haze); }
        catch (...) { fail(); throw; }
    }
    void setStyle(DrawMode mode,bool aim)
    {
        ready();
        if (mode!=DrawMode::Material && mode!=DrawMode::Mesh && mode!=DrawMode::Both)
            throw std::invalid_argument("Invalid display mode");
        try { backend_->setStyle(mode,aim); }
        catch (...) { fail(); throw; }
    }
    void flush()
    {
        ready();
        try { backend_->flush(); }
        catch (...) { fail(); throw; }
    }
    void close() noexcept
    {
        if (state_==SessionState::Ready) backend_->shutdown();
        scene_=nullptr;
        if (state_!=SessionState::Failed) state_=SessionState::Closed;
    }
private:
    void ready() const
    {
        if (state_!=SessionState::Ready) throw std::logic_error("Renderer not ready");
    }
    void fail() noexcept
    {
        backend_->shutdown();
        scene_=nullptr;
        state_=SessionState::Failed;
    }
    std::unique_ptr<RendererBackend> backend_;
    const SceneSnapshot* scene_=nullptr;
    Capabilities capabilities_;
    SessionState state_=SessionState::Fresh;
};

} // namespace visualization
