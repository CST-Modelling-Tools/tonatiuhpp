#include "../renderer/SceneRevision.h"
#include "../renderer/NativeBatchPlan.h"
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
void validateNativeBatches() {
    // Actual field scale, with independent resource equality, two display
    // colors, nonselectable/transparent/invisible/mirrored occurrences.
    auto mesh=field_scene::FieldScene::fixture().snapshot().meshes()[0];
    std::vector<Mesh> meshes;
    std::vector<Appearance> styles;
    std::unordered_map<std::size_t,std::vector<std::size_t>> meshKeys,styleKeys;
    const auto m=internDisplayResource(meshes,meshKeys,mesh,meshHash,sameMesh);
    require(internDisplayResource(meshes,meshKeys,mesh,meshHash,sameMesh)==m,"identical mesh interning");
    auto different=mesh; different.positions[0].x+=0.1;
    require(internDisplayResource(meshes,meshKeys,different,meshHash,sameMesh)!=m,"distinct mesh stays distinct");
    const auto collision=[](const Mesh&){return std::size_t(0);};
    std::unordered_map<std::size_t,std::vector<std::size_t>> collisions;
    std::vector<Mesh> collisionMeshes;
    require(internDisplayResource(collisionMeshes,collisions,mesh,collision,sameMesh)!=
            internDisplayResource(collisionMeshes,collisions,different,collision,sameMesh),"hash collisions must not merge");
    Appearance blue{{0.4f,0.6f,1,1}},gold{{1,1,0,1}};
    const auto blueId=internDisplayResource(styles,styleKeys,blue,appearanceHash,sameAppearance);
    require(internDisplayResource(styles,styleKeys,blue,appearanceHash,sameAppearance)==blueId,"style interning");
    const auto goldId=internDisplayResource(styles,styleKeys,gold,appearanceHash,sameAppearance);
    require(goldId!=blueId,"Christmas outline color remains distinct");
    auto transparent=blue; transparent.rgba[3]=0.5f;
    auto invisible=blue; invisible.rgba[3]=0.f;
    auto mirrored=blue; mirrored.finish=DisplayFinish::Mirror;
    auto ambient=blue; ambient.legacy=LegacyDisplayMaterial{{.8f,0,0},{0,0,0},{0,0,0},.5f};
    const auto glass=internDisplayResource(styles,styleKeys,transparent,appearanceHash,sameAppearance);
    const auto hidden=internDisplayResource(styles,styleKeys,invisible,appearanceHash,sameAppearance);
    require(internDisplayResource(styles,styleKeys,mirrored,appearanceHash,sameAppearance)!=blueId,"finish distinction");
    require(internDisplayResource(styles,styleKeys,ambient,appearanceHash,sameAppearance)!=blueId,"ambient distinction");
    std::vector<Instance> instances;
    for (std::size_t k=0;k<70004;++k) {
        Affine pose; pose.origin={double(k%265)*12,double(k/265)*12,3};
        instances.push_back({100000+k,m,k%17==0 ? goldId : blueId,pose,true,true,true});
    }
    instances[0].appearance=glass; instances[1].appearance=glass;
    instances[2].appearance=hidden;
    instances[3].transform.x.x=-1; instances[4].selectable=false;
    instances[5].castsShadows=false; instances[6].receivesShadows=false;
    const SceneSnapshot snapshot(meshes,styles,instances);
    const auto plan=nativeBatches(snapshot,64);
    std::vector<int> seen(instances.size());
    require(plan.size()<5000,"large field must not create one entity per occurrence");
    Bounds local; for (auto v:mesh.positions) local.add(v);
    const Vec3 origin{100,200,30};
    for (const auto& batch:plan) {
        require(!batch.members.empty() && batch.members.size()<=64,"bounded capacity");
        const auto& first=instances[batch.members.front()];
        Bounds bounds;
        for (auto k:batch.members) {
            require(k<instances.size(),"valid occurrence slot");
            ++seen[k];
            const auto& i=instances[k];
            require(i.mesh==first.mesh && i.appearance==first.appearance &&
                    i.selectable==first.selectable && i.castsShadows==first.castsShadows &&
                    i.receivesShadows==first.receivesShadows,"compatible batch");
            if (i.appearance==glass || !positiveHandedness(i.transform))
                require(batch.members.size()==1,"blend order or winding requires singleton");
            addTransformedBounds(bounds,local,i.transform,origin);
        }
        for (auto k:batch.members) for (auto v:mesh.positions) {
            const auto p=toYUp(instances[k].transform.point(v)-origin);
            require(p.x>=bounds.lo.x && p.x<=bounds.hi.x &&
                    p.y>=bounds.lo.y && p.y<=bounds.hi.y &&
                    p.z>=bounds.lo.z && p.z<=bounds.hi.z,"conservative rebased bound");
        }
    }
    for (std::size_t k=0;k<seen.size();++k) require(seen[k]==(k==2 ? 0 : 1),"exact visible occurrence coverage");
    const auto single=nativeBatches(snapshot,1);
    require(single.size()==70003,"capacity one fallback");
    std::cout<<"Native 70004 occurrence plan: "<<plan.size()<<" draw batches (capacity 64)\n";
}
void run() {
    validateNativeBatches();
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
