#include "../renderer/SnapshotView.h"
#include <iostream>

using namespace visualization;
namespace {
constexpr double rad=3.14159265358979323846/180;
void require(bool ok,const char* why)
{
    if (!ok) throw std::runtime_error(why);
}
bool equal(Vec3 a,Vec3 b,double tolerance=1e-9)
{
    return dot(a-b,a-b)<tolerance*tolerance;
}
// Independent reference implements TPerspectiveCamera's sequential rotations.
Vec3 nativeRotation(Vec3 p,double az,double el)
{
    const double x=(el+90)*rad,z=-az*rad;
    const Vec3 q{p.x,p.y*std::cos(x)-p.z*std::sin(x),p.y*std::sin(x)+p.z*std::cos(x)};
    return {q.x*std::cos(z)-q.y*std::sin(z),q.x*std::sin(z)+q.y*std::cos(z),q.z};
}
void parity()
{
    for (double az:{0.,30.,90.,180.,270.,-72.})
        for (double el:{-90.,-45.,0.,55.,90.})
            for (bool perspective:{true,false}) {
                const SavedCamera saved{{10,-30,20},az,el,perspective,37,48};
                for (auto v:{Viewport{1103,750},Viewport{800,1200},Viewport{600,600}}) {
                    const auto c=saved.camera(v,100,.001,1000);
                    require(equal(c.eye,saved.position),"saved eye");
                    require(equal(normalized(c.target-c.eye),nativeRotation({0,0,-1},az,el)),"native aim");
                    require(equal(c.up,nativeRotation({0,1,0},az,el)),"native vertical basis");
                    for (double x:{0.,v.width/2.,double(v.width)})
                        for (double y:{0.,v.height/2.,double(v.height)}) {
                            double sx=2*x/v.width-1,sy=1-2*y/v.height;
                            if (v.width>v.height) sx*=double(v.width)/v.height;
                            else sy*=double(v.height)/v.width;
                            const auto ray=cameraPickRay(c,v,x,y);
                            if (perspective) {
                                const auto expected=normalized(nativeRotation({sx,sy,-1/std::tan(saved.angle*rad/2)},az,el));
                                require(equal(ray.origin,saved.position) && equal(ray.direction,expected),"native perspective ray");
                            } else {
                                const auto expected=saved.position+nativeRotation({sx*24,sy*24,0},az,el);
                                require(equal(ray.origin,expected) && equal(ray.direction,nativeRotation({0,0,-1},az,el)),
                                        "native orthographic ray");
                            }
                        }
                }
            }
}
void clipping()
{
    const Mesh quad{{{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}},{0,1,2,0,2,3}};
    Affine moved; moved.origin={10000000,20000000,0};
    Affine lower=moved; lower.origin.z=-100;
    const SceneSnapshot scene({quad},{{{1,1,1,1}}},
        {{0,0,0,moved,true,true,true},{1,0,0,lower,false,false,true}});
    const SnapshotView view(scene,1); // far receiver excluded from fit, included in clipping
    SavedCamera saved{{10000000,20000000,10},0,-90,false,30,8};
    auto c=view.savedCamera(saved,{800,600});
    const auto ray=cameraPickRay(c,{800,600},400,300);
    require(equal(c.eye,saved.position) && c.farPlane>110,"bounds-derived depth including receiver");
    require(view.pick(ray,c.nearPlane,c.farPlane)==0,"saved camera pick");
    saved.azimuth=45; saved.elevation=90;
    c=view.savedCamera(saved,{800,600});
    require(!view.pick(cameraPickRay(c,{800,600},400,300),c.nearPlane,c.farPlane),"eye looks away, no automatic reaim");
    saved.angle=180;
    bool rejected=false;
    try { (void)view.savedCamera(saved,{800,600}); } catch (const std::invalid_argument&) { rejected=true; }
    require(rejected,"invalid camera accepted");
}
}
int main()
{
    try {
        parity(); clipping();
        std::cout << "PASS: native camera basis, pole orientation, perspective/orthographic rays, portrait framing and bounds clipping\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
