#include "../renderer/RendererBackend.h"
#include "FieldScene.h"
#include <iostream>
#include <limits>

using namespace visualization;
namespace {
void require(bool ok,const char* message)
{
    if (!ok) throw std::runtime_error(message);
}
template<class E,class F> void rejects(F operation)
{
    try { operation(); }
    catch (const E&) { return; }
    throw std::runtime_error("Expected exception not raised");
}
bool same(field::Vec a,field::Vec b)
{
    return std::abs(a.x-b.x)<1e-10 && std::abs(a.y-b.y)<1e-10 && std::abs(a.z-b.z)<1e-10;
}
void cameraRegression()
{
    for (double span : {24.0,800.0,2120.0})
        for (double orbit : {-180.0,0.0,25.0,135.0})
            for (double elevation : {12.0,55.0,89.0})
                for (double zoom : {0.12,1.0,4.0}) {
                    const double a=orbit*field::pi/180,b=elevation*field::pi/180,r=span*1.4*zoom;
                    const field::Vec eye{r*std::sin(a)*std::cos(b),r*std::sin(b),r*std::cos(a)*std::cos(b)};
                    const auto c=orbitCamera(span,orbit,elevation,zoom);
                    require(same(eye,field_scene::renderVector(c.eye)),"M2 camera position changed");
                    require(c.nearPlane==std::max(0.1,r-span) && c.farPlane==r+1.5*span &&
                            c.verticalFovDegrees==52,"M2 projection changed");
                    const auto f=field::unit(eye*(-1));
                    const auto right=field::unit(field::cross(f,{0,1,0}));
                    const auto up=field::cross(right,f);
                    for (auto v : {Viewport{1103,750},Viewport{800,1200}})
                        for (double x : {0.,v.width/2.,double(v.width)})
                            for (double y : {0.,v.height/2.,double(v.height)}) {
                                const double t=std::tan(26*field::pi/180);
                                const auto expected=field::unit(f+right*((2*x/v.width-1)*t*v.width/v.height)
                                                               +up*((1-2*y/v.height)*t));
                                const auto ray=perspectivePickRay(c,v,x,y);
                                require(same(eye,field_scene::renderVector(ray.origin)) &&
                                        same(expected,field_scene::renderVector(ray.direction)),"M2 pick ray changed");
                            }
                }
    auto c=orbitCamera(24,25,55,1);
    rejects<std::invalid_argument>([&]{ perspectivePickRay(c,{0,1},0,0); });
    c.up=c.target-c.eye;
    rejects<std::invalid_argument>([&]{ validateCamera(c); });
    c.up={0,0,1}; c.farPlane=c.nearPlane;
    rejects<std::invalid_argument>([&]{ validateCamera(c); });
    rejects<std::invalid_argument>([]{ orbitCamera(1,0,55,std::numeric_limits<double>::quiet_NaN()); });
}
struct Trace {
    int initialized=0,stopped=0,submitted=0,flushed=0,selections=0;
    bool shadows=false,failInit=false,failFrame=false,defer=false,ortho=false;
    const SceneSnapshot* scene=nullptr;
    RenderOptions options;
    Illumination light;
    CameraState camera;
    Viewport size{};
    std::optional<OccurrenceId> selection;
    std::vector<OccurrenceId> multiple;
    RayOverlay overlay;
    int overlayCalls=0,styleCalls=0,atmosphereCalls=0;
    bool sky=false,haze=false;
    DrawMode mode=DrawMode::Material; bool aim=false;
    GraphicsApi api=GraphicsApi::Vulkan;
};
class FakeBackend final : public RendererBackend {
public:
    explicit FakeBackend(Trace& t): t_(t) {}
    void initialize(const SceneSnapshot& s,const RenderOptions& o,const Illumination& l) override
    {
        ++t_.initialized; t_.scene=&s; t_.options=o; t_.light=l; t_.shadows=o.shadows;
        if(t_.failInit) throw std::runtime_error("init");
    }
    Capabilities capabilities() const override { return {t_.api,true,true,true,64,t_.ortho}; }
    BackendReport report() const override { return {3,1,192,t_.shadows,true,4,false,false,false}; }
    FrameResult submit(const CameraState& c,Viewport v) override
    {
        ++t_.submitted; t_.camera=c; t_.size=v;
        if (t_.failFrame) throw std::runtime_error("frame");
        return t_.defer ? FrameResult::Deferred : FrameResult::Submitted;
    }
    void setSelection(std::optional<OccurrenceId> id) override { ++t_.selections; t_.selection=id; t_.multiple.clear(); }
    void setSelections(const std::vector<OccurrenceId>& ids) override { t_.multiple=ids; ++t_.selections; }
    void setRayOverlay(const RayOverlay& overlay) override { t_.overlay=overlay; ++t_.overlayCalls; }
    void setAtmosphere(bool sky,bool haze) override { ++t_.atmosphereCalls; t_.sky=sky; t_.haze=haze; }
    void setStyle(DrawMode mode,bool aim) override { ++t_.styleCalls; t_.mode=mode; t_.aim=aim; }
    void setShadows(bool b) override { t_.shadows=b; }
    void flush() override { ++t_.flushed; }
    void shutdown() noexcept override { ++t_.stopped; t_.scene=nullptr; }
private:
    Trace& t_;
};
void lifecycle()
{
    const auto fixture=field_scene::FieldScene::fixture();
    const auto& scene=fixture.snapshot();
    const auto light=Illumination{field_scene::canonical(field::unit({0,-1,1}))};
    const auto camera=orbitCamera(fixture.span(),25,55,1);
    RenderOptions options; options.aa=Antialiasing::Msaa4;
    Trace t;
    {
        RendererSession session(std::make_unique<FakeBackend>(t));
        require(session.state()==SessionState::Fresh,"initial state");
        rejects<std::logic_error>([&]{ session.submit(camera,{1,1}); });
        rejects<std::invalid_argument>([&]{ session.initialize(scene,options,{{0,0,0}}); });
        require(t.initialized==0,"invalid light reached backend");
        session.initialize(scene,options,light);
        require(session.state()==SessionState::Ready && t.scene==&scene &&
                t.options.aa==Antialiasing::Msaa4 &&
                same(field_scene::renderVector(t.light.rayDirection),field::unit({0,-1,1})) &&
                session.capabilities().resolvedApi==GraphicsApi::Vulkan,"initialization transfer");
        rejects<std::logic_error>([&]{ session.initialize(scene,options,light); });
        require(session.submit(camera,{0,750})==FrameResult::Deferred && !t.submitted,"zero viewport");
        auto invalid=camera; invalid.eye=invalid.target;
        rejects<std::invalid_argument>([&]{ session.submit(invalid,{1103,750}); });
        auto ortho=camera; ortho.projection=Projection::Orthographic;
        rejects<std::invalid_argument>([&]{ session.submit(ortho,{1103,750}); });
        require(t.submitted==0,"unsupported projection reached renderer");
        t.defer=true;
        require(session.submit(camera,{1103,750})==FrameResult::Deferred,"backend deferred");
        t.defer=false;
        require(session.submit(camera,{1103,750})==FrameResult::Submitted &&
                t.submitted==2 && t.size.width==1103 && t.size.height==750,"submission transfer");
        session.setAtmosphere(true,false);
        require(t.atmosphereCalls==1 && t.sky && !t.haze,"independent sky controls");
        session.setAtmosphere(false,true);
        require(t.atmosphereCalls==2 && !t.sky && t.haze &&
                t.scene==&scene && t.initialized==1 && t.stopped==0,"atmosphere changes reuse the active scene");
        session.setSelection(0);
        require(t.selection==0,"zero occurrence ID");
        session.setSelection(2);
        require(t.selection==2,"stable occurrence ID");
        rejects<std::invalid_argument>([&]{ session.setSelection(fixture.ground().id); });
        rejects<std::invalid_argument>([&]{ session.setSelection(999); });
        session.setSelection(std::nullopt);
        require(!t.selection && t.selections==3,"selection clearing");
        session.setSelections({0,2});
        require(t.multiple==std::vector<OccurrenceId>{0,2},"multiple occurrence highlights");
        rejects<std::invalid_argument>([&]{ session.setSelections({0,0}); });
        rejects<std::invalid_argument>([&]{ session.setSelections({0,999}); });
        rejects<std::invalid_argument>([&]{ session.setSelections({0,fixture.ground().id}); });
        require(t.selections==4 && session.state()==SessionState::Ready,"invalid selection not forwarded");
        session.setSelections({});
        require(t.multiple.empty() && !t.selection,"multiple highlights cleared");
        RayOverlay display{{{0,0,1},{0,1,0},{5,5,5}}, {2,1},true,false};
        session.setRayOverlay(display);
        require(t.overlayCalls==1 && t.overlay.rays && !t.overlay.photons &&
                t.overlay.lineIndices()==std::vector<uint32_t>{0,1},"Ray overlay transfer");
        display.lengths={3,1};
        rejects<std::invalid_argument>([&]{ session.setRayOverlay(display); });
        require(t.overlayCalls==1 && session.state()==SessionState::Ready,"Invalid overlay reached backend");
        session.setRayOverlay({});
        require(t.overlayCalls==2 && t.overlay.points.empty(),"Overlay clear");
        session.setStyle(DrawMode::Both,true);
        require(t.mode==DrawMode::Both && t.aim && t.styleCalls==1,"Style transfer");
        rejects<std::invalid_argument>([&]{ session.setStyle(static_cast<DrawMode>(99),false); });
        require(t.styleCalls==1 && session.state()==SessionState::Ready,"Invalid style not forwarded");
        session.setStyle(DrawMode::Mesh,false);
        require(t.mode==DrawMode::Mesh && !t.aim && t.styleCalls==2,"Style update");
        session.setShadows(false);
        require(!session.report().shadowingEnabled,"shadow state");
        session.flush();
        require(t.flushed==1,"flush");
        session.close(); session.close();
        require(t.stopped==1 && session.state()==SessionState::Closed,"idempotent close");
        rejects<std::logic_error>([&]{ session.setShadows(true); });
    }
    require(t.stopped==1 && scene.instances().size()==4 &&
            fixture.panel(0).id==0 && fixture.panel(0).castsShadows,"snapshot unchanged");
    Trace orthoTrace; orthoTrace.ortho=true;
    {
        RendererSession session(std::make_unique<FakeBackend>(orthoTrace));
        session.initialize(scene,options,light);
        auto c=camera; c.projection=Projection::Orthographic; c.orthographicHeight=23;
        require(session.submit(c,{800,600})==FrameResult::Submitted &&
                orthoTrace.camera.projection==Projection::Orthographic &&
                orthoTrace.camera.orthographicHeight==23,"orthographic backend transfer");
    }
    for (int failure : {0,1,2}) {
        Trace trace;
        {
            RendererSession session(std::make_unique<FakeBackend>(trace));
            RenderOptions requested=options;
            if (failure==0) trace.failInit=true;
            if (failure==1) requested.api=GraphicsApi::OpenGL;
            if (failure<2) rejects<std::runtime_error>([&]{ session.initialize(scene,requested,light); });
            else {
                session.initialize(scene,requested,light);
                trace.failFrame=true;
                rejects<std::runtime_error>([&]{ session.submit(camera,{1103,750}); });
            }
            require(session.state()==SessionState::Failed && trace.stopped==1,"failure cleanup");
            rejects<std::logic_error>([&]{ session.initialize(scene,requested,light); });
        }
        require(trace.stopped==1,"failure shutdown repeated");
    }
}
}
int main()
{
    try {
        cameraRegression(); lifecycle();
        std::cout << "PASS: neutral camera and pick parity, typed configuration, selection, submission and lifecycle\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
