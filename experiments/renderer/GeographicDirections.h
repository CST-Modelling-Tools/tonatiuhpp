#pragma once
#include "SnapshotView.h"
#include "ViewportPresentation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace visualization::geography {
inline constexpr double radians=3.14159265358979323846/180.;
inline Vec3 horizonPoint(double degrees,double radius,double height)
{
    return {radius*std::sin(degrees*radians),radius*std::cos(degrees*radians),height};
}

// The sky is angular, independent of the observing position and of the
// projection used for the plant. Match Coin's separate perspective sky.
struct AngularView {
    Vec3 forward,right,up;
    double tangent,halfWidth,halfHeight;
    AngularView(const CameraState& c,Viewport v)
        : forward(normalized(c.target-c.eye)),right(normalized(cross(forward,c.up))),
          up(cross(right,forward)),tangent(std::tan(c.verticalFovDegrees*radians/2)),
          halfWidth(v.width/2.),halfHeight(v.height/2.) {}
    // Shared angular sky/compass mapping. Screen coordinates have their
    // origin at the viewport center and +Y upward.
    Vec3 horizontalRaySpan() const { return right*(tangent*halfWidth/halfHeight); }
    Vec3 verticalRaySpan() const { return up*tangent; }
    Vec3 ray(double x,double y) const
    {
        return normalized(forward+horizontalRaySpan()*(x/halfWidth)+verticalRaySpan()*(y/halfHeight));
    }
    Vec3 local(Vec3 p) const { return {dot(p,right),dot(p,up),dot(p,forward)}; }
    Vec3 screen(Vec3 p) const
    {
        return {p.x*halfHeight/(p.z*tangent),p.y*halfHeight/(p.z*tangent),0};
    }
    std::array<double,5> planes(Vec3 p) const
    {
        const double x=p.z*tangent*halfWidth/halfHeight,y=p.z*tangent;
        return {p.z-1e-8,x+p.x,x-p.x,y+p.y,y-p.y};
    }
    std::optional<Vec3> project(Vec3 p) const
    {
        p=local(p);
        for (auto v:planes(p)) if (v<0) return {};
        return screen(p);
    }
    bool clip(Vec3& a,Vec3& b) const
    {
        a=local(a); b=local(b);
        const auto fa=planes(a),fb=planes(b);
        double lo=0,hi=1;
        for (std::size_t k=0;k<fa.size();++k) {
            if (fa[k]<0 && fb[k]<0) return false;
            if (fa[k]<0) lo=std::max(lo,fa[k]/(fa[k]-fb[k]));
            else if (fb[k]<0) hi=std::min(hi,fa[k]/(fa[k]-fb[k]));
        }
        if (hi<lo) return false;
        const auto p=a,d=b-a;
        a=screen(p+d*lo); b=screen(p+d*hi);
        return true;
    }
    bool same(const AngularView& other) const
    {
        auto equal=[](Vec3 a,Vec3 b) { return dot(a-b,a-b)<1e-24; };
        return equal(forward,other.forward) && equal(right,other.right) && equal(up,other.up) &&
               tangent==other.tangent && halfWidth==other.halfWidth && halfHeight==other.halfHeight;
    }
};

struct Stroke { Vec3 a,b; double width; };
inline std::string label(int azimuth)
{
    switch (azimuth) {
    case 0:return "N"; case 45:return "NE"; case 90:return "E"; case 135:return "SE";
    case 180:return "S"; case 225:return "SW"; case 270:return "W"; case 315:return "NW";
    default:return std::to_string(azimuth);
    }
}
inline double tickHeight(int azimuth)
{
    return azimuth%90==0 ? 22. : azimuth%15==0 ? 14. : azimuth%5==0 ? 8. : 4.;
}
// Compact screen-aligned vector lettering; no system-font dependency.
inline std::string_view glyph(char c)
{
    switch(c) {
    case '0':return "02288660"; case '1':return "17";
    case '2':return "0225533668"; case '3':return "02283586";
    case '4':return "033528"; case '5':case 'S':return "2003355886";
    case '6':return "2006688553"; case '7':return "0227";
    case '8':return "0228866035"; case '9':return "0228353086";
    case 'N':return "600882"; case 'E':return "20066835"; case 'W':return "06644882";
    default:return {};
    }
}
inline void lettering(std::vector<Stroke>& out,Vec3 at,std::string_view s,double h,double width)
{
    const double w=h*0.55,gap=h*0.20,total=s.size()*w+(s.size()-1)*gap;
    double x=at.x-total/2;
    for (char c:s) {
        const auto pairs=glyph(c);
        auto point=[&](char k) {
            const int n=k-'0';
            return Vec3{x+(n%3)*w/2,at.y+(2-n/3)*h/2,0};
        };
        for (std::size_t j=0;j+1<pairs.size();j+=2)
            out.push_back({point(pairs[j]),point(pairs[j+1]),width});
        x+=w+gap;
    }
}
inline std::vector<Stroke> strokes(const AngularView& v)
{
    std::vector<Stroke> out;
    // The projected zero-elevation plane is a straight line. The gradient
    // of ray.z in screen coordinates points toward the sky, even with roll.
    const Vec3 normal{v.right.z,v.up.z,0};
    const double length=std::sqrt(dot(normal,normal));
    if (length<1e-10) return out;
    const auto above=normal*(1/length);
    for (int k=0;k<96;++k) {
        auto a=horizonPoint(k*360./96,1,0),b=horizonPoint((k+1)*360./96,1,0);
        if (!v.clip(a,b)) continue;
        out.push_back({a,b,1.4});
        out.push_back({a-above*3,b-above*3,0.8});
    }
    for (int az=0;az<360;++az) {
        const auto at=v.project(horizonPoint(az,1,0));
        if (!at) continue;
        const double w=az%90==0 ? 2.4 : az%15==0 ? 1.8 : az%5==0 ? 1.4 : 1.;
        out.push_back({*at,*at+above*tickHeight(az),w});
    }
    // Prefer cardinal/intercardinal labels if a very wide field of view
    // or a small window leaves insufficient space for every number.
    struct Rect { double l,r,b,t; };
    std::vector<Rect> used;
    for (int rank=0;rank<4;++rank) for (int az=0;az<360;az+=5) {
        const int priority=az%90==0 ? 0 : az%45==0 ? 1 : az%15==0 ? 2 : 3;
        if (priority!=rank) continue;
        const double h=rank==0 ? 20. : rank==1 ? 15. : rank==2 ? 14. : 12.;
        const auto horizon=v.project(horizonPoint(az,1,0));
        if (!horizon) continue;
        const auto at=*horizon+above*(tickHeight(az)+5);
        const auto s=label(az);
        const double half=(s.size()*h*0.75-h*0.20)/2+2;
        const Rect box{at.x-half,at.x+half,at.y-2,at.y+h+2};
        if (box.l< -v.halfWidth || box.r>v.halfWidth || box.b< -v.halfHeight || box.t>v.halfHeight) continue;
        if (std::any_of(used.begin(),used.end(),[&](Rect b) {
            return box.l<b.r && box.r>b.l && box.b<b.t && box.t>b.b;
        })) continue;
        used.push_back(box);
        lettering(out,at,s,h,rank==0 ? 2.6 : 1.9);
    }
    return out;
}

// Thick strokes are portable triangles (no API-dependent line widths).
inline std::vector<Vec3> triangles(const std::vector<Stroke>& lines,double padding)
{
    std::vector<Vec3> out;
    out.reserve(lines.size()*6);
    for (const auto& s:lines) {
        const auto d=s.b-s.a;
        const double length=std::sqrt(dot(d,d));
        if (length<1e-8) continue;
        const auto half=(s.width+padding)/2;
        const auto n=Vec3{-d.y,d.x,0}*(half/length);
        const auto cap=d*(half/length);
        const auto a=s.a-cap,b=s.b+cap;
        out.insert(out.end(),{a+n,a-n,b+n,b+n,a-n,b-n});
    }
    return out;
}
inline ScreenPlane backgroundPlane(const CameraState& c,Viewport size,const AngularView& a)
{
    // Behind the plant; normal depth testing hides the signs where
    // the authored scene covers the horizon. Never change scene bounds.
    const double depth=c.farPlane-(c.farPlane-c.nearPlane)*1e-4;
    const double height=c.projection==Projection::Perspective ? 2*depth*a.tangent : c.orthographicHeight;
    return {c.eye+a.forward*depth,a.right,a.up,a.forward,height/size.height};
}
}
