#include "../renderer/RayOverlay.h"
#include "../renderer/SnapshotView.h"
#include "FieldScene.h"
#include <iostream>
using namespace visualization;
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
template<class F> void reject(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Expected invalid argument");
}
int main() {
    try {
        RayOverlay data{{{1,2,3},{2,3,4},{3,4,5},{8,9,10},{10,20,30},{11,12,13}}, {3,1,2},true,true};
        data.validate();
        const std::vector<uint32_t> expected{0,1,1,2,4,5};
        require(data.lineIndices()==expected,"Ray paths joined, missing segment or single photon rendered as line");
        data.rays=false;
        require(data.lineIndices()==expected && data.points.size()==6,"Visibility changed data");
        require(RayOverlay{}.lineIndices().empty(),"Empty overlay");
        auto invalid=data; invalid.lengths={3,0,3}; reject([&]{invalid.validate();});
        invalid=data; invalid.lengths={3,4}; reject([&]{invalid.validate();});
        invalid=data; invalid.lengths={3}; reject([&]{invalid.validate();});
        invalid=data; invalid.points[0].x=INFINITY; reject([&]{invalid.validate();});
        const auto field=field_scene::FieldScene::fixture();
        const SnapshotView view(field.snapshot(),3);
        const SavedCamera camera{{0,-50,20},0,-15,true,45,32};
        const Viewport viewport{800,600};
        const auto before=view.savedCamera(camera,viewport);
        Bounds overlay;
        overlay.add(camera.position+camera.forward()*1000);
        const auto after=view.savedCamera(camera,viewport,&overlay);
        require(after.farPlane>1000 && after.farPlane>before.farPlane,"Visible distant ray clipped");
        require(after.eye.x==before.eye.x && after.eye.y==before.eye.y && after.eye.z==before.eye.z &&
                after.target.x==before.target.x && after.target.y==before.target.y && after.target.z==before.target.z &&
                after.verticalFovDegrees==before.verticalFovDegrees,"Overlay changed authored camera");
        auto ortho=camera; ortho.perspective=false;
        require(view.savedCamera(ortho,viewport,&overlay).orthographicHeight==32,"Overlay changed orthographic scale");
        std::cout << "PASS: exact independent ray partitions, photon samples, validation, clipping and camera invariants\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
