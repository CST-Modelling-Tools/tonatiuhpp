#include "../renderer/BridgeCamera.h"
#include "../renderer/SnapshotView.h"
#include "FilamentBackend.h"
#include "SnapshotFile.h"
#include <QByteArray>
#include <QString>
#include <algorithm>
#include <cstring>
#include <limits>

using namespace visualization;
namespace {
struct State {
    // All objects and their destruction stay in the module's C++ runtime.
    SnapshotFile snapshot;
    Bounds fallback;
    SnapshotView view;
    RendererSession session;
    State(SnapshotFile scene,void* nativeWindow,QString materials,GraphicsApi api)
        : snapshot(std::move(scene)),fallback(snapshot.editorBounds()),view(snapshot.scene,snapshot.authoredCount,&fallback),
          session(makeFilamentBackend({[nativeWindow]{return nativeWindow;},std::move(materials)},
                    view.center(),snapshot.terrain,true))
    {
        RenderOptions options;
        options.api=api;
        options.aa=Antialiasing::Msaa4;
        session.initialize(snapshot.scene,options,snapshot.world.illumination());
    }
};

void errorText(char* out,uint64_t capacity,const char* text) noexcept
{
    if (!out || !capacity) return;
    const auto n=std::min<uint64_t>(capacity-1,std::strlen(text));
    std::memcpy(out,text,std::size_t(n));
    out[n]='\0';
}
template<class F> int protect(char* out,uint64_t capacity,F action) noexcept
{
    errorText(out,capacity,"");
    try { return action(); }
    catch (const std::exception& e) { errorText(out,capacity,e.what()); }
    catch (...) { errorText(out,capacity,"Unknown Filament bridge failure"); }
    return TPP_FRAME_ERROR;
}
void* create(void* window,const char* materials,const char* data,uint64_t length,
             uint32_t api,char* error,uint64_t capacity) noexcept
{
    State* result=nullptr;
    protect(error,capacity,[&]{
        if (!window || !materials || !*materials || !data || !length ||
            length>uint64_t(std::numeric_limits<qsizetype>::max()))
            throw std::invalid_argument("Invalid native window, materials or snapshot bytes");
        const auto requested=apiFromBridge(api);
        auto parsed=parseSnapshot(QByteArray(data,qsizetype(length)),true);
        result=new State(std::move(parsed),window,QString::fromUtf8(materials),requested);
        return 1;
    });
    return result;
}
uint32_t resolved(void* handle) noexcept
{
    try {
        if (handle) return bridgeApi(static_cast<State*>(handle)->session.capabilities().resolvedApi);
    } catch (...) {}
    return TPP_API_AUTO;
}
int render(void* handle,const TppFilamentCamera* camera,uint32_t width,uint32_t height,
           char* error,uint64_t capacity) noexcept
{
    return protect(error,capacity,[&]{
        if (!handle || !camera) throw std::invalid_argument("Missing bridge session or camera");
        const auto result=static_cast<State*>(handle)->session.submit(cameraFromBridge(*camera),{width,height});
        return result==FrameResult::Submitted ? TPP_FRAME_SUBMITTED : TPP_FRAME_DEFERRED;
    });
}
int select(void* handle,const uint64_t* ids,uint64_t count,char* error,uint64_t capacity) noexcept
{
    return protect(error,capacity,[&]{
        if (!handle || (count && !ids)) throw std::invalid_argument("Invalid bridge selection");
        auto& state=*static_cast<State*>(handle);
        if (count>state.snapshot.authoredCount) throw std::invalid_argument("Selection exceeds authored occurrences");
        std::vector<OccurrenceId> selection;
        if (count) selection.assign(ids,ids+std::size_t(count));
        state.session.setSelections(selection);
        return 1;
    });
}
int overlay(void* handle,const TppOverlayPoint* points,uint64_t count,const uint32_t* lengths,
            uint64_t rays,uint32_t flags,char* error,uint64_t capacity) noexcept
{
    return protect(error,capacity,[&]{
        if (!handle || (count && !points) || (rays && !lengths) ||
            count>std::numeric_limits<uint32_t>::max()/2 || rays>count ||
            (flags & ~(TPP_SHOW_RAYS|TPP_SHOW_PHOTONS)))
            throw std::invalid_argument("Invalid ray overlay ABI payload");
        RayOverlay data;
        data.rays=bool(flags & TPP_SHOW_RAYS); data.photons=bool(flags & TPP_SHOW_PHOTONS);
        data.points.reserve(std::size_t(count));
        for (uint64_t i=0;i<count;++i) data.points.push_back({points[i].x,points[i].y,points[i].z});
        if (rays) data.lengths.assign(lengths,lengths+std::size_t(rays));
        static_cast<State*>(handle)->session.setRayOverlay(data);
        return 1;
    });
}
int style(void* handle,uint32_t mode,uint32_t aim,char* error,uint64_t capacity) noexcept
{
    return protect(error,capacity,[&]{
        if (!handle || aim>1) throw std::invalid_argument("Invalid display style ABI payload");
        static_cast<State*>(handle)->session.setStyle(drawModeFromBridge(mode),bool(aim));
        return 1;
    });
}
void destroy(void* handle) noexcept { delete static_cast<State*>(handle); }
const TppFilamentBridgeV3 apiTable{TPP_FILAMENT_BRIDGE_VERSION,sizeof(TppFilamentBridgeV3),
                                   create,resolved,render,select,destroy,overlay,style};
}
#if defined(_WIN32)
#define TPP_BRIDGE_EXPORT __declspec(dllexport)
#else
#define TPP_BRIDGE_EXPORT __attribute__((visibility("default")))
#endif
extern "C" TPP_BRIDGE_EXPORT const TppFilamentBridgeV3* tpp_filament_bridge_v3() noexcept
{
    return &apiTable;
}
