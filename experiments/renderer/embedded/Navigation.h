#pragma once
#include "../SnapshotView.h"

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

// Fit the authored scene in the actual exposed viewport, preserving its
// direction and projection. The terrain is the fallback only for empty scenes.
inline visualization::SavedCamera fitCamera(visualization::SavedCamera s,
    const visualization::Bounds& bounds,visualization::Viewport viewport)
{
    using namespace visualization;
    const auto c=s.camera(viewport,1,0.001,2);
    const auto f=s.forward(),u=s.up(),r=normalized(cross(f,u)),center=bounds.center();
    constexpr double rad=3.14159265358979323846/180;
    const double t=std::tan(c.verticalFovDegrees*rad/2),aspect=double(viewport.width)/viewport.height;
    double distance=0.01, halfHeight=0.001;
    for (double x:{bounds.lo.x,bounds.hi.x})
        for (double y:{bounds.lo.y,bounds.hi.y})
            for (double z:{bounds.lo.z,bounds.hi.z}) {
                const auto d=Vec3{x,y,z}-center;
                const double depth=dot(d,f), h=std::max(std::abs(dot(d,u)),std::abs(dot(d,r))/aspect);
                distance=std::max({distance,1.1*h/t-depth,0.01-depth});
                halfHeight=std::max(halfHeight,1.1*h);
            }
    s.position=center-f*(distance+0.01);
    if (!s.perspective) s.orthographicHeight=std::clamp(
        2*halfHeight/std::max(1.,1/aspect),0.001,1e9);
    s.validate();
    return s;
}
inline visualization::SavedCamera orientCamera(visualization::SavedCamera s,
    double azimuth,double elevation,std::optional<visualization::Vec3> anchor={})
{
    using namespace visualization;
    s.azimuth=azimuth; s.elevation=elevation;
    if (anchor) {
        const auto d=s.position-*anchor;
        const double distance=std::max(0.01,std::sqrt(dot(d,d)));
        s.position=*anchor-s.forward()*distance;
    }
    s.validate();
    return s;
}
inline std::optional<visualization::Vec3> navigationAnchor(
    const visualization::SnapshotView& view,const visualization::CameraState& camera,
    visualization::Viewport size,double x,double y)
{
    using namespace visualization;
    const auto ray=cameraPickRay(camera,size,x,y);
    const double cosine=dot(ray.direction,normalized(camera.target-camera.eye));
    if (const auto hit=view.hit(ray,std::min(0.1,camera.nearPlane)/cosine,INFINITY,true))
        return ray.origin+ray.direction*hit->distance;
    // Coin falls back to the world Z=0 plane when the layout is not hit.
    if (std::abs(ray.direction.z)<1e-12) return std::nullopt;
    const double t=-ray.origin.z/ray.direction.z;
    if (t<=0 || !std::isfinite(t)) return std::nullopt;
    return ray.origin+ray.direction*t;
}
// Conservative frustum rejection: if every AABB corner falls outside
// the same plane, the authored geometry cannot be on screen. Merely
// overlapping the frustum does not prove that any triangle is visible.
inline bool boundsMayBeVisible(const visualization::SavedCamera& s,
    const visualization::Bounds& b,visualization::Viewport viewport)
{
    using namespace visualization;
    const auto c=s.camera(viewport,1,0.001,2);
    const auto f=s.forward(),u=s.up(),r=normalized(cross(f,u));
    constexpr double rad=3.14159265358979323846/180;
    const double t=std::tan(c.verticalFovDegrees*rad/2);
    const double aspect=double(viewport.width)/viewport.height;
    std::array<bool,5> outside{true,true,true,true,true};
    for (double x:{b.lo.x,b.hi.x})
        for (double y:{b.lo.y,b.hi.y})
            for (double z:{b.lo.z,b.hi.z}) {
                const auto d=Vec3{x,y,z}-s.position;
                const double depth=dot(d,f), h=s.perspective ? depth*t : c.orthographicHeight/2;
                const double horizontal=dot(d,r), vertical=dot(d,u);
                outside[0]&=depth<=0;
                outside[1]&=horizontal < -h*aspect;
                outside[2]&=horizontal > h*aspect;
                outside[3]&=vertical < -h;
                outside[4]&=vertical > h;
            }
    return std::none_of(outside.begin(),outside.end(),[](bool p){return p;});
}

// Upward directions are intentional in the original Camera menu (Zenith
// and Sun to). Never reinterpret their angles as looking down. Other
// directions recover if an in-place turn puts the complete layout outside
// the frustum. An explicit anchored command always has a useful fallback.
inline visualization::SavedCamera directionView(visualization::SavedCamera s,
    double azimuth,double elevation,bool anchored,const visualization::SnapshotView& view,
    visualization::Viewport size)
{
    std::optional<visualization::Vec3> anchor;
    if (anchored) {
        const auto current=view.savedCamera(s,size);
        anchor=navigationAnchor(view,current,size,size.width/2.,size.height/2.);
    }
    auto next=orientCamera(s,azimuth,elevation,anchor);
    if ((anchored && !anchor) ||
        (next.forward().z<=1e-12 && !boundsMayBeVisible(next,view.bounds(),size)))
        next=fitCamera(next,view.bounds(),size);
    return next;
}

// All is the plant recovery command. Horizontal views may reduce a
// flat layout to an edge; upward views may be occluded by opaque terrain.
// Use a downward view for recovery, preserving azimuth and projection.
inline visualization::SavedCamera viewAllCamera(visualization::SavedCamera s,
    const visualization::Bounds& bounds,visualization::Viewport size)
{
    if (s.forward().z>=-1e-12)
        s.elevation=-std::max(30.,std::asin(std::clamp(s.forward().z,0.,1.))*180./3.14159265358979323846);
    return fitCamera(s,bounds,size);
}

inline visualization::SavedCamera aimCamera(visualization::SavedCamera s,
    visualization::Vec3 target,const visualization::Bounds& bounds,visualization::Viewport size)
{
    using namespace visualization;
    const auto d=target-s.position;
    if (!finite(d)) throw std::invalid_argument("Invalid selected camera target");
    const double length=std::sqrt(dot(d,d));
    if (length<1e-8) return viewAllCamera(s,bounds,size);
    constexpr double rad=3.14159265358979323846/180;
    const double horizontal=std::hypot(d.x,d.y);
    if (horizontal>1e-12*length) s.azimuth=std::atan2(d.x,d.y)/rad;
    s.elevation=std::atan2(d.z,horizontal)/rad;
    s.validate();
    return s;
}

inline visualization::SavedCamera zoomAt(visualization::SavedCamera s,visualization::Vec3 anchor,
    visualization::Viewport size,double x,double y,double steps,bool recenter=false)
{
    using namespace visualization;
    if (!std::isfinite(steps)) throw std::invalid_argument("Invalid zoom");
    const double factor=std::exp(std::clamp(steps*std::log(0.7),-3.,3.));
    if (s.perspective) {
        const auto offset=anchor-s.position;
        const auto f=s.forward();
        s.position=anchor-(recenter ? f*dot(offset,f) : offset)*factor;
    } else {
        const auto before=cameraPickRay(s.camera(size,1,0.001,2),size,x,y);
        s.orthographicHeight=std::clamp(s.orthographicHeight*factor,0.001,1e9);
        const auto after=cameraPickRay(s.camera(size,1,0.001,2),size,x,y);
        s.position=s.position+before.origin-after.origin;
    }
    s.validate();
    return s;
}

// Rotate the same two-angle camera basis so a local reference ray maps to
// a desired world direction. Choose the elevation branch nearest the start.
inline std::optional<visualization::SavedCamera> alignRay(
    visualization::SavedCamera s,visualization::Vec3 local,visualization::Vec3 desired)
{
    using namespace visualization;
    constexpr double rad=3.14159265358979323846/180;
    local=normalized(local); desired=normalized(desired);
    const double r=std::hypot(local.y,local.z);
    if (r<1e-12 || std::abs(desired.z)>r+1e-12) return std::nullopt;
    const double phi=std::atan2(local.z,local.y),a=std::asin(std::clamp(desired.z/r,-1.,1.));
    const double candidates[]={std::remainder((a-phi)/rad,360.),std::remainder((3.14159265358979323846-a-phi)/rad,360.)};
    double best=INFINITY;
    std::optional<SavedCamera> result;
    for (double el:candidates) {
        if (el < -89.9 || el > 89.9) continue;
        const double yy=local.y*std::cos(el*rad)-local.z*std::sin(el*rad);
        const double az=std::remainder((std::atan2(desired.x,desired.y)-std::atan2(local.x,yy))/rad,360.);
        const double score=std::abs(std::remainder(el-s.elevation,360.));
        if (score<best) { best=score; result=orientCamera(s,az,el); }
    }
    return result;
}
inline visualization::Vec3 localRay(visualization::SavedCamera s,visualization::Viewport viewport,double x,double y)
{
    s.azimuth=0; s.elevation=0;
    return visualization::cameraPickRay(s.camera(viewport,1,0.001,2),viewport,x,y).direction;
}
inline visualization::SavedCamera panAnchor(visualization::SavedCamera s,
    visualization::Vec3 anchor,visualization::Viewport viewport,double x,double y)
{
    using namespace visualization;
    const auto f=s.forward();
    const auto ray=cameraPickRay(s.camera(viewport,1,0.001,2),viewport,x,y);
    const double t=dot(anchor-ray.origin,f)/dot(ray.direction,f);
    s.position=s.position+anchor-(ray.origin+ray.direction*t);
    s.validate(); return s;
}
// Preserve camera altitude when dragging a grabbed point in perspective.
// Orthographic projection has no depth-dependent scale, so use plane pan.
inline visualization::SavedCamera glideAnchor(visualization::SavedCamera s,
    visualization::Vec3 anchor,visualization::Viewport viewport,double x,double y)
{
    using namespace visualization;
    if (!s.perspective) return panAnchor(s,anchor,viewport,x,y);
    const auto ray=cameraPickRay(s.camera(viewport,1,0.001,2),viewport,x,y);
    if (std::abs(ray.direction.z)<1e-12) return s;
    const double distance=(anchor.z-s.position.z)/ray.direction.z;
    if (!std::isfinite(distance) || distance<=0) return s;
    const auto altitude=s.position.z;
    s.position=anchor-ray.direction*distance;
    s.position.z=altitude;
    s.validate(); return s;
}
inline std::optional<visualization::SavedCamera> orbitAnchor(
    visualization::SavedCamera s,visualization::Vec3 center,visualization::Vec3 point,
    visualization::Viewport size,double x,double y)
{
    using namespace visualization;
    const auto d=s.position-center,delta=point-center;
    const double radius=std::sqrt(dot(d,d));
    const auto ray=localRay(s,size,x,y);
    const double b=radius*ray.y,disc=b*b-radius*radius+dot(delta,delta);
    if (disc<0 || dot(delta,delta)<1e-20) return std::nullopt;
    const double sign=dot(delta,s.forward())<0 ? -1. : 1.;
    const double t=b+sign*std::sqrt(disc);
    if (t<=0) return std::nullopt;
    auto next=alignRay(s,ray*t-Vec3{0,radius,0},delta);
    if (next) next->position=center-next->forward()*radius;
    return next;
}
}
