#pragma once
#include "../SavedCamera.h"

namespace embedded_filament {
enum class DragMode { Orbit, Rotate, Pan };
inline double anchorDepth(const visualization::SavedCamera& camera,visualization::Vec3 center)
{
    using namespace visualization;
    const auto offset=center-camera.position;
    const double depth=dot(offset,camera.forward());
    return std::max(0.01,depth>0 ? depth : std::sqrt(dot(offset,offset)));
}
inline visualization::SavedCamera dragCamera(visualization::SavedCamera start,
    visualization::Vec3 center,visualization::Viewport viewport,double dx,double dy,DragMode mode)
{
    using namespace visualization;
    start.validate();
    if (!viewport.width || !viewport.height || !std::isfinite(dx) || !std::isfinite(dy))
        throw std::invalid_argument("Invalid viewport gesture");
    const double depth=anchorDepth(start,center);
    auto next=start;
    if (mode==DragMode::Pan) {
        const auto f=start.forward(),up=start.up(),right=normalized(cross(f,up));
        const auto calibrated=start.camera(viewport,depth,0.001,depth+1);
        constexpr double rad=3.14159265358979323846/180;
        const double height=start.perspective ? 2*depth*std::tan(calibrated.verticalFovDegrees*rad/2)
                                             : calibrated.orthographicHeight;
        next.position=start.position+(right*(-dx)+up*dy)*(height/viewport.height);
    } else {
        const auto anchor=start.position+start.forward()*depth;
        next.azimuth=std::remainder(start.azimuth+0.25*dx,360.);
        next.elevation=std::clamp(start.elevation-0.25*dy,-89.9,89.9);
        if (mode==DragMode::Orbit) next.position=anchor-next.forward()*depth;
    }
    next.validate();
    return next;
}
inline visualization::SavedCamera zoomCamera(visualization::SavedCamera start,
    visualization::Vec3 center,double steps)
{
    if (!std::isfinite(steps)) throw std::invalid_argument("Invalid zoom gesture");
    const double factor=std::exp(std::clamp(-steps*0.15,-3.,3.));
    if (start.perspective) {
        const double depth=anchorDepth(start,center);
        start.position=start.position+start.forward()*(depth-std::max(0.01,depth*factor));
    } else start.orthographicHeight=std::clamp(start.orthographicHeight*factor,0.001,1e9);
    start.validate();
    return start;
}
}
