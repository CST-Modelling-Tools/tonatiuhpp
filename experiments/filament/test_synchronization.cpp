#include "../renderer/SnapshotView.h"
#include "../renderer/SnapshotSynchronization.h"
#include <iostream>

using namespace visualization;
namespace {
void require(bool ok,const char* why)
{
    if (!ok) throw std::runtime_error(why);
}
bool equal(Vec3 a,Vec3 b)
{
    return dot(a-b,a-b)<1e-16;
}
const Mesh panel{{{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}},{0,1,2,0,2,3}};
Instance at(OccurrenceId id,double x,bool selectable=true,std::size_t appearance=0)
{
    Affine a; a.origin={x,0,0};
    return {id,0,appearance,a,selectable,true,true};
}
SceneSnapshot scene(std::vector<Instance> instances)
{
    return {{panel}, {{{1,1,1,1}},{{1,1,1,0}}},std::move(instances)};
}
void projection()
{
    const auto model=scene({at(0,-3),at(7,3)});
    const SnapshotView view(model);
    for (double zoom:{0.12,1.,4.}) {
        for (auto v:{Viewport{800,600},Viewport{901,1273}}) {
            for (double orbit:{0.,35.,150.}) {
                const auto p=view.camera(orbit,55,zoom);
                const auto o=view.camera(orbit,55,zoom,Projection::Orthographic);
                require(equal(p.target,o.target),"target changed");
                const auto f=normalized(p.target-p.eye);
                for (double x:{0.,v.width/2.,double(v.width)}) {
                    for (double y:{0.,v.height/2.,double(v.height)}) {
                        const auto rp=cameraPickRay(p,v,x,y),ro=cameraPickRay(o,v,x,y);
                        require(equal(ro.direction,f),"orthographic ray not parallel");
                        const auto pp=rp.origin+rp.direction*(dot(p.target-rp.origin,f)/dot(rp.direction,f));
                        const auto po=ro.origin+ro.direction*dot(o.target-ro.origin,f);
                        require(equal(pp,po),"projection not matched at target plane");
                    }
                }
            }
        }
    }
    CameraState o;
    o.eye={0,0,10}; o.target={0,0,0}; o.up={0,1,0};
    o.projection=Projection::Orthographic; o.orthographicHeight=8;
    o.nearPlane=1; o.farPlane=20;
    // At 2:1 aspect the visible rectangle is 16x8 world metres.
    require(view.pick(cameraPickRay(o,{800,400},250,200),o.nearPlane,o.farPlane)==0,"left pick");
    require(view.pick(cameraPickRay(o,{800,400},550,200),o.nearPlane,o.farPlane)==7,"right pick");
    require(!view.pick(cameraPickRay(o,{800,400},400,200),o.nearPlane,o.farPlane),"empty pick");
    require(!view.pick(cameraPickRay(o,{800,400},250,200),11,20),"near clip");
    require(!view.pick(cameraPickRay(o,{800,400},550,200),1,9),"far clip");
    o.orthographicHeight=0;
    bool rejected=false;
    try { (void)cameraPickRay(o,{800,400},0,0); } catch (const std::invalid_argument&) { rejected=true; }
    require(rejected,"invalid height accepted");
}
void correspondence()
{
    const auto old=scene({at(0,-3),at(1,3),at(2,9)});
    const auto next=scene({at(0,20),at(7,10),at(8,3),at(9,-9,false),at(10,-10,true,1)});
    const std::vector<OccurrenceHint> a={{0,"/A","Planar"},{1,"/B","Planar"},{2,"/C","Planar"}};
    const std::vector<OccurrenceHint> b={{0,"/new","Planar"},{7,"/A","Planar"},{8,"/B","Cylinder"},
        {9,"/hidden","Planar"},{10,"/transparent","Planar"}};
    require(remapSelection(old,a,next,b,0)==7,"selection must follow name, not ordinal/position");
    require(!remapSelection(old,a,next,b,1),"shape type changed");
    require(!remapSelection(old,a,next,b,2),"removed occurrence");
    require(!remapSelection(old,a,next,b,std::nullopt),"empty selection");
    auto duplicate=b; duplicate[0].url="/A";
    require(!remapSelection(old,a,next,duplicate,0),"ambiguous next URL");
    auto ambiguous=a; ambiguous[2].url="/A";
    require(!remapSelection(old,ambiguous,next,b,0),"ambiguous old URL");
    auto hidden=b; hidden[1].url="/different"; hidden[3].url="/A";
    require(!remapSelection(old,a,next,hidden,0),"unselectable target");
    hidden[3].url="/hidden"; hidden[4].url="/A";
    require(!remapSelection(old,a,next,hidden,0),"invisible target");
    require(!remapSelection(old,{},next,b,0),"missing authored identity");
    require(old.find(0)->transform.origin.x==-3 && next.find(7)->transform.origin.x==10,
            "synchronization must leave source data untouched");
}
}
int main()
{
    try {
        projection(); correspondence();
        std::cout << "PASS: orthographic geometry, framing, clipping and conservative selection correspondence\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
