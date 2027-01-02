#include "../renderer/BridgeCamera.h"
#include "../renderer/embedded/Navigation.h"
#include "../renderer/embedded/ViewportPreference.h"
#include <iostream>
using namespace visualization;
using namespace embedded_filament;
void require(bool b,const char* why) { if (!b) throw std::runtime_error(why); }
bool near(Vec3 a,Vec3 b) { auto d=a-b; return dot(d,d)<1e-14; }
template<class F> void reject(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Expected invalid argument");
}
int main() {
    try {
        using VP=ViewportPreference;
        require(viewportPreference("auto")==VP::Automatic && viewportPreference("coin")==VP::Coin3D &&
                viewportPreference("filament")==VP::Filament && !viewportPreference("invalid"),
                "startup preference values");
        for (bool native:{false,true}) for (bool runtime:{false,true}) {
            require(attemptFilament(VP::Automatic,native,runtime)==(native && runtime),"supported automatic startup");
            require(!attemptFilament(VP::Coin3D,native,runtime),"explicit Coin safe mode");
            require(attemptFilament(VP::Filament,native,runtime),"explicit Filament request reaches guarded activation");
        }
        SavedCamera s{{3,-25,25},0,-45,true,45,32};
        const Viewport viewport{1103,750};
        const Vec3 center{0,0,0};
        for (bool perspective:{true,false}) {
            s.perspective=perspective;
            const auto cam=s.camera(viewport,30,0.1,1000);
            auto raw=bridgeCamera(cam);
            const auto restored=cameraFromBridge(raw);
            require(near(cam.eye,restored.eye) && near(cam.target,restored.target) && near(cam.up,restored.up) &&
                    cam.projection==restored.projection && cam.orthographicHeight==restored.orthographicHeight &&
                    cam.verticalFovDegrees==restored.verticalFovDegrees && cam.nearPlane==restored.nearPlane &&
                    cam.farPlane==restored.farPlane,"camera ABI roundtrip");
            raw.orthographic=2; reject([&]{cameraFromBridge(raw);});
        }
        for (auto api:{GraphicsApi::Auto,GraphicsApi::OpenGL,GraphicsApi::Vulkan,GraphicsApi::Metal})
            require(apiFromBridge(bridgeApi(api))==api,"API roundtrip");
        reject([]{apiFromBridge(99);});
        const auto depth=anchorDepth(s,center);
        const auto anchor=s.position+s.forward()*depth;
        auto a=dragCamera(s,center,viewport,70,20,DragMode::Orbit);
        require(near(a.position+a.forward()*depth,anchor),"orbit anchor invariant");
        auto r=dragCamera(s,center,viewport,70,20,DragMode::Rotate);
        require(near(r.position,s.position) && !near(r.forward(),s.forward()),"rotation fixed eye");
        auto p=dragCamera(s,center,viewport,50,40,DragMode::Pan);
        require(!near(p.position,s.position) && near(p.forward(),s.forward()),"pan fixed direction");
        require(std::abs(dot(p.position-s.position,s.forward()))<1e-7,"pan on camera plane");
        auto z=zoomCamera(s,center,2);
        require(z.orthographicHeight<s.orthographicHeight && near(z.position,s.position),"orthographic zoom");
        s.perspective=true; z=zoomCamera(s,center,2);
        require(dot(z.position-s.position,s.forward())>0 && near(z.forward(),s.forward()),"perspective zoom");
        reject([&]{dragCamera(s,center,{0,0},1,1,DragMode::Pan);});
        std::cout << "PASS: C ABI camera transfer and presentation navigation invariants\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
