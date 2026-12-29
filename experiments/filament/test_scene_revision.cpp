#include "../renderer/SceneRevision.h"
#include "FieldScene.h"
#include <iostream>

using namespace visualization;
namespace {
void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
struct Fake final : RendererBackend {
    int initializations=0,updates=0,stops=0;
    bool fail=false;
    void initialize(const SceneSnapshot&,const RenderOptions&,const Illumination&) override { ++initializations; }
    RevisionKind replaceScene(const SceneSnapshot&,const Illumination&,Vec3,const TerrainGeometry&,double) override {
        ++updates;
        if (fail) throw std::runtime_error("replacement failed");
        return RevisionKind::Incremental;
    }
    Capabilities capabilities() const override { return {GraphicsApi::Vulkan,true,true,true,64,true}; }
    BackendReport report() const override { return {}; }
    FrameResult submit(const CameraState&,Viewport) override { return FrameResult::Submitted; }
    void setSelection(std::optional<OccurrenceId>) override {}
    void setShadows(bool) override {}
    void flush() override {}
    void shutdown() noexcept override { ++stops; }
};
void run() {
    const auto fixture=field_scene::FieldScene::fixture();
    const auto& base=fixture.snapshot();
    auto meshes=base.meshes();
    auto appearances=base.appearances();
    auto instances=base.instances();
    TerrainGeometry terrain{};
    Illumination light{{0,0,-1},100000,12000};
    const auto reusable=[&](const SceneSnapshot& b,const TerrainGeometry& t,const Illumination& l) {
        return reusableScene(base,b,terrain,t,light,l);
    };
    require(reusable(base,terrain,light),"identical scene must be reusable");
    instances[0].transform.origin.x+=3;
    appearances[0].rgba[0]=0.7f;
    SceneSnapshot moved(meshes,appearances,instances);
    require(reusable(moved,terrain,light),"transform and color edits must reuse scene");
    require(!samePlacement(base.instances()[0].transform,moved.instances()[0].transform),"transform comparison");
    require(displayMaterial(base.appearances()[0])!=displayMaterial(moved.appearances()[0]),"tint comparison");
    appearances[0].legacy=LegacyDisplayMaterial{{.8f,0,0},{0,0,0},{0,0,0},.5f};
    SceneSnapshot ambientOnly(meshes,appearances,instances);
    require(reusableScene(moved,ambientOnly,terrain,terrain,light,light),"ambient changes are incremental");
    require(displayMaterial(ambientOnly.appearances()[0]).diffuse==displayMaterial(moved.appearances()[0]).diffuse &&
            displayMaterial(ambientOnly.appearances()[0]).ambient!=displayMaterial(moved.appearances()[0]).ambient,
            "independent ambient revision must update shader parameters");
    appearances[0].rgba[3]=0.5f;
    require(!reusable(SceneSnapshot(meshes,appearances,instances),terrain,light),"alpha class changes rebuild");
    appearances=base.appearances();
    meshes[0].positions[0].x+=0.1;
    require(!reusable(SceneSnapshot(meshes,appearances,instances),terrain,light),"mesh edits rebuild");
    meshes=base.meshes();
    instances[0].castsShadows=false;
    require(!reusable(SceneSnapshot(meshes,appearances,instances),terrain,light),"shadow policy changes rebuild");
    instances=base.instances();
    instances[0].id=999;
    SceneSnapshot identity(meshes,appearances,instances);
    require(!reusable(identity,terrain,light),"identity changes rebuild");
    auto newTerrain=terrain; newTerrain.width=4;
    require(!reusable(base,newTerrain,light),"terrain changes rebuild");
    auto newLight=light; newLight.direct=0;
    require(!reusable(base,terrain,newLight),"light changes rebuild");
    auto fake=std::make_unique<Fake>(); auto* trace=fake.get();
    RendererSession session(std::move(fake));
    session.initialize(base,{},light);
    require(session.replaceScene(identity,light,{},terrain,100)==RevisionKind::Incremental,"replacement result");
    require(trace->initializations==1 && trace->updates==1 && trace->stops==0,"session remains ready");
    session.setSelection(999);
    bool rejected=false;
    try { session.setSelection(base.instances()[0].id); } catch(const std::invalid_argument&) { rejected=true; }
    require(rejected,"selection must use new snapshot");
    trace->fail=true;
    rejected=false;
    try { session.replaceScene(base,light,{},terrain,100); } catch(const std::runtime_error&) { rejected=true; }
    require(rejected && session.state()==SessionState::Failed && trace->stops==1,"failed replacement must close");
    session.close();
    require(trace->stops==1,"failed replacement must not close twice");
}
}
int main() {
    try { run(); std::cout<<"Scene revision contract passed\n"; return 0; }
    catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
