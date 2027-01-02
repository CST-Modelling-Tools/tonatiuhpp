#include "FieldScene.h"

#include <iostream>
#include <limits>
#include <type_traits>

namespace {
bool close(double a,double b) { return std::abs(a-b)<1e-9; }
bool same(field::Vec a,field::Vec b)
{
    return close(a.x,b.x) && close(a.y,b.y) && close(a.z,b.z);
}
void require(bool ok,const char* message)
{
    if (!ok) throw std::runtime_error(message);
}
template<class F> void rejects(F action)
{
    try { action(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Invalid snapshot accepted");
}

void validateFixture(const field::Field& old,const field_scene::FieldScene& scene)
{
    const auto& snapshot = scene.snapshot();
    require(scene.panelCount()==old.panels.size() && close(scene.span(),old.span),
            "Fixture dimensions changed");
    require(snapshot.meshes().size()==1 && snapshot.appearances().size()==2 &&
            snapshot.instances().size()==scene.panelCount()+1,
            "Shared mesh or occurrence count changed");
    const auto& mesh = snapshot.meshes()[0];
    require(mesh.positions.size()==4 &&
            mesh.triangles==std::vector<std::uint32_t>{0,1,2,0,2,3},
            "Triangle topology changed");
    require(snapshot.appearances()[0].rgba==std::array<float,4>{0.25f,0.48f,0.72f,1}
            && snapshot.appearances()[1].rgba==std::array<float,4>{0.38f,0.32f,0.22f,1},
            "Display colors changed");
    for (std::size_t i=0;i<scene.panelCount();++i) {
        const auto& p = old.panels[i];
        const auto& occurrence = scene.panel(i);
        const auto& a = occurrence.transform;
        const auto adapted = visualization::toYUp(a);
        require(occurrence.id==i && occurrence.mesh==0 && occurrence.appearance==0 &&
                occurrence.selectable && occurrence.castsShadows && occurrence.receivesShadows,
                "Panel identity or display behavior changed");
        require(close(visualization::dot(a.x,visualization::cross(a.y,a.z)),1),
                "Coordinate mapping changed handedness");
        require(same(field_scene::renderVector(a.origin),p.center) &&
                same(field_scene::renderVector(a.x),{1,0,0}) &&
                same(field_scene::renderVector(a.y),p.tangent()) &&
                same(field_scene::renderVector(a.z),p.normal()),"Panel transform changed");
        // Compare the entire shared mesh after the affine and renderer map.
        const auto corners = p.corners();
        for (std::size_t j=0;j<mesh.positions.size();++j) {
            const auto v = adapted.point(mesh.positions[j]);
            require(same(field_scene::renderVector(a.point(mesh.positions[j])),corners[j]) &&
                    same({v.x,v.y,v.z},corners[j]),"Panel corner or renderer adapter changed");
        }
    }
    const auto& ground = scene.ground();
    require(!ground.selectable && !ground.castsShadows && ground.receivesShadows &&
            ground.mesh==0 && ground.appearance==1 && ground.id==scene.panelCount(),
            "Ground behavior changed");
    for (auto v : mesh.positions) {
        const auto p = field_scene::renderVector(ground.transform.point(v));
        require(close(p.y,0) && close(std::abs(p.x),old.span*0.6) &&
                close(std::abs(p.z),old.span*0.6),"Ground geometry changed");
    }
    for (std::size_t cap : {1u,7u,32u,64u,256u,1024u})
        require(scene.batches(cap)==old.batches(cap),"Spatial batch membership/order changed");
    for (std::size_t id : {std::size_t(0),scene.panelCount()/2,scene.panelCount()-1}) {
        require(snapshot.find(id)==&scene.panel(id),"Occurrence lookup failed");
        const auto c=old.panels[id].center;
        for (field::Vec offset : {field::Vec{0,100,0},field::Vec{8,80,-13},
                                  field::Vec{0,-100,0},field::Vec{0,100,1}}) {
            const auto o=c+offset, d=field::unit(offset*(-1));
            const int expected=field::pick(old,o,d);
            const auto actual=scene.pick(o,d);
            require((expected<0 && !actual) ||
                    (expected>=0 && actual && *actual==visualization::OccurrenceId(expected)),
                    "Nearest occurrence pick changed");
        }
    }
    require(!scene.pick({old.span*2,100,old.span*2},{0,-1,0}),"Miss became pick");
    require(!snapshot.find(9999999),"Unknown occurrence became valid");
}
}

int main()
{
    try {
        using namespace visualization;
        static_assert(std::is_same_v<decltype(std::declval<const SceneSnapshot&>().instances()),
                      const std::vector<Instance>&>);
        const auto v = toYUp(Vec3{3,5,7});
        require(v.x==3 && v.y==7 && v.z==-5,"Z-up to Y-up mapping incorrect");
        const auto q = fromYUp(v);
        require(q.x==3 && q.y==5 && q.z==7,"Coordinate round trip incorrect");
        for (int n : {1,7,1000,10000,70000,100000})
            validateFixture(field::Field::grid(n),field_scene::FieldScene::grid(n));
        const auto fixture = field_scene::FieldScene::fixture();
        validateFixture(field::Field::fixture(),fixture);
        require(fixture.pick({0,20,-3},{0,-1,0})==OccurrenceId(0),"Upper panel not selected");
        require(fixture.pick({10,20,-2},{0,-1,0})==OccurrenceId(2),"Isolated panel not selected");

        // Explicit IDs are independent of array position, mesh and appearance.
        const std::vector<Mesh> meshes{{{{0,0,0},{1,0,0},{0,1,0}},{0,1,2}}};
        const std::vector<Appearance> colors{{{1,1,1,1}}};
        const Instance first{42,0,0,{},true,true,true};
        auto second=first;
        second.id=17;
        const SceneSnapshot nonSequential(meshes,colors,{second,first});
        require(nonSequential.find(42)==&nonSequential.instances()[1] &&
                nonSequential.find(17)==&nonSequential.instances()[0],"IDs derived from position");
        rejects([&]{ SceneSnapshot s(meshes,colors,{first,first}); });
        auto invalid=first;
        invalid.mesh=8;
        rejects([&]{ SceneSnapshot s(meshes,colors,{invalid}); });
        invalid=first;
        invalid.appearance=8;
        rejects([&]{ SceneSnapshot s(meshes,colors,{invalid}); });
        invalid=first;
        invalid.transform.origin.x=std::numeric_limits<double>::quiet_NaN();
        rejects([&]{ SceneSnapshot s(meshes,colors,{invalid}); });
        invalid=first;
        invalid.transform.y=invalid.transform.x;
        rejects([&]{ SceneSnapshot s(meshes,colors,{invalid}); });
        auto badMesh=meshes;
        badMesh[0].triangles[2]=8;
        rejects([&]{ SceneSnapshot s(badMesh,colors,{first}); });
        badMesh=meshes;
        badMesh[0].triangles.pop_back();
        rejects([&]{ SceneSnapshot s(badMesh,colors,{first}); });
        auto badColor=colors;
        badColor[0].rgba[0]=1.5f;
        rejects([&]{ SceneSnapshot s(meshes,badColor,{first}); });

        std::cout << "PASS: canonical scene snapshot, stable IDs, mesh/transform parity, "
                     "materials/shadow flags, batching, nearest picking and invalid input\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
