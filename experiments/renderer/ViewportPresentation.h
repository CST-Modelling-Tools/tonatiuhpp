#pragma once
#include "RendererBackend.h"
#include <set>

namespace visualization {
// Display-only triangle topology. A shared mesh gets one line index buffer,
// never an optical surface or an independent scientific tessellation.
inline std::vector<uint32_t> meshEdges(const Mesh& mesh)
{
    std::set<std::pair<uint32_t,uint32_t>> edges;
    if (mesh.triangles.size()%3) throw std::invalid_argument("Invalid triangle list");
    for (std::size_t k=0;k<mesh.triangles.size();k+=3)
        for (int j=0;j<3;++j) {
            auto a=mesh.triangles[k+j],b=mesh.triangles[k+(j+1)%3];
            if (a>=mesh.positions.size() || b>=mesh.positions.size())
                throw std::invalid_argument("Invalid mesh edge index");
            if (a!=b) edges.emplace(std::min(a,b),std::max(a,b));
        }
    if (edges.size()>UINT32_MAX/2) throw std::invalid_argument("Mesh edge index limit");
    std::vector<uint32_t> result;
    result.reserve(2*edges.size());
    for (auto [a,b]:edges) { result.push_back(a); result.push_back(b); }
    return result;
}

// Unit-box outline: each edge joins two corners differing in one bit.
// The local padding keeps the indicator outside planar/solid geometry.
inline constexpr std::array<Vec3,8> selectionCorners{{
    {-1,-1,-1},{1,-1,-1},{-1,1,-1},{1,1,-1},
    {-1,-1,1},{1,-1,1},{-1,1,1},{1,1,1}}};
inline constexpr std::array<uint32_t,24> selectionEdges{{
    0,1,0,2,0,4,1,3,1,5,2,3,2,6,3,7,4,5,4,6,5,7,6,7}};
inline Affine selectionBoxPose(const Bounds& local,const Affine& pose)
{
    const auto half=(local.hi-local.lo)*0.5;
    const auto pad=std::max(0.001,0.015*std::max({half.x,half.y,half.z}));
    return {pose.x*(half.x+pad),pose.y*(half.y+pad),pose.z*(half.z+pad),
            pose.point(local.center())};
}

struct ScreenPlane {
    Vec3 center,right,up,forward;
    double unitsPerPixel;
    Vec3 point(double x,double y) const { return center+(right*x+up*y)*unitsPerPixel; }
};
inline ScreenPlane screenPlane(const CameraState& c,Viewport viewport)
{
    validateCamera(c);
    if (!viewport.width || !viewport.height) throw std::invalid_argument("Empty viewport");
    const auto f=normalized(c.target-c.eye),r=normalized(cross(f,c.up)),u=cross(r,f);
    // Keep marker geometry inside the depth range, not on the near plane.
    const double depth=c.nearPlane+(c.farPlane-c.nearPlane)*0.1;
    constexpr double rad=3.14159265358979323846/180;
    const double h=c.projection==Projection::Perspective ?
        2*depth*std::tan(c.verticalFovDegrees*rad/2) : c.orthographicHeight;
    return {c.eye+f*depth,r,u,f,h/viewport.height};
}
inline Affine axisMarker(const ScreenPlane& p,Vec3 axis,double x,double y,double length)
{
    // Project the canonical direction into the camera plane, retaining
    // foreshortening. The marker has no world/optical extent.
    const auto v=(p.right*dot(axis,p.right)+p.up*dot(axis,p.up))*length*p.unitsPerPixel;
    const auto w=cross(p.forward,v);
    // Even an axis parallel to the camera must have a valid transform.
    if (dot(v,v)<p.unitsPerPixel*p.unitsPerPixel*1e-8)
        return {p.right*(p.unitsPerPixel*0.1),p.up*(p.unitsPerPixel*0.1),
                p.forward*p.unitsPerPixel,p.point(x,y)};
    return {v,w,p.forward*p.unitsPerPixel,p.point(x,y)};
}
}
