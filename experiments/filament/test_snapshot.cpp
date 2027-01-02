#include "../renderer/SnapshotView.h"
#include <iostream>

using namespace visualization;
void check(bool value) { if (!value) throw std::runtime_error("Snapshot view test failed"); }
int main()
{
    const Mesh quad{{{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}},
                    {0,1,2,0,2,3},{{0,0,1},{0,0,1},{0,0,1},{0,0,1}}};
    const Mesh vertical{{{0,-1,0},{0,1,0},{0,0,2}}, {0,1,2},{{1,0,0},{1,0,0},{1,0,0}}};
    const Affine back{{2,0,0},{0,3,0},{0,0,1},{10000000,20000000,0}};
    auto front=back; front.origin.z=2; front.x=front.x*-1; // reflected, nonuniform
    auto occluder=front; occluder.origin.z=4;
    auto clear=occluder; clear.origin.z=5;
    auto verticalPose=back; verticalPose.origin.x+=10;
    const SceneSnapshot scene({quad,vertical},{{{1,1,1,1}},{{1,1,1,0}}},
        {{0,0,0,back,true,true,true},{9,0,0,front,true,true,true},
         {10,0,0,occluder,false,true,true},{11,0,1,clear,true,true,true},
         {12,1,0,verticalPose,true,true,true}});
    const SnapshotView view(scene);
    check(finite(view.center()));
    check(view.camera(0,55,1).target.x==view.center().x);
    check(!view.pick({{10000000,20000000,10},{0,0,-1}})); // opaque nonselectable blocks
    check(view.pick({{10000000,20000000,3},{0,0,-1}})==9);
    check(view.pick({{10000000,20000000,1},{0,0,-1}})==0);
    check(!view.pick({{10000020,20000000,10},{0,0,-1}}));
    check(view.pick({{10000000,20000000,1},{0,0,1}},0,2)==9);
    check(!view.pick({{10000000,20000000,3},{0,0,-1}},0,0.5));
    check(view.pick({{10000020,20000000,1},{-1,0,0}})==12);
    check(!std::isfinite(triangleHit({{0,0,1},{0,0,-1}},{0,0,0},{0,0,0},{1,0,0})));
    auto malformed=quad; malformed.normals[0]={0,0,0};
    bool rejected=false;
    try { SceneSnapshot invalid({malformed},{},{}); } catch (const std::invalid_argument&) { rejected=true; }
    check(rejected);
    std::cout << "PASS: native snapshot bounds, clipping, nearest occurrence and normal validation\n";
}
