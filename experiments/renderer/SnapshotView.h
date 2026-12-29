#pragma once
#include "SavedCamera.h"
#include <algorithm>
#include <limits>

namespace visualization {

// Bounds and picking use canonical doubles; the GPU adapter may rebase only
// its presentation coordinates. No intersection here participates in optics.
struct Bounds {
    Vec3 lo{INFINITY,INFINITY,INFINITY},hi{-INFINITY,-INFINITY,-INFINITY};
    void add(Vec3 p) {
        if (!finite(p)) throw std::invalid_argument("Non-finite world vertex");
        lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
        hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
    }
    Vec3 center() const { return lo+(hi-lo)*0.5; }
    bool intersects(PickRay ray,double maxT) const {
        double low=0,high=maxT;
        const double o[]={ray.origin.x,ray.origin.y,ray.origin.z};
        const double d[]={ray.direction.x,ray.direction.y,ray.direction.z};
        const double a[]={lo.x,lo.y,lo.z},b[]={hi.x,hi.y,hi.z};
        for (int k=0;k<3;++k) {
            if (d[k]==0) { if (o[k]<a[k] || o[k]>b[k]) return false; }
            else {
                double t=(a[k]-o[k])/d[k],u=(b[k]-o[k])/d[k];
                if (t>u) std::swap(t,u);
                low=std::max(low,t); high=std::min(high,u);
                if (low>high) return false;
            }
        }
        return true;
    }
};

inline double triangleHit(PickRay ray,Vec3 a,Vec3 b,Vec3 c)
{
    const auto e=b-a,f=c-a,p=cross(ray.direction,f);
    const double det=dot(e,p);
    const double scale=std::sqrt(dot(e,e)*dot(f,f)*dot(ray.direction,ray.direction));
    if (std::abs(det)<=1e-12*scale) return INFINITY;
    const auto s=ray.origin-a,q=cross(s,e);
    const double u=dot(s,p)/det,v=dot(ray.direction,q)/det,t=dot(f,q)/det;
    return u>=-1e-10 && v>=-1e-10 && u+v<=1+1e-10 && t>0 ? t : INFINITY;
}

class SnapshotView {
public:
    explicit SnapshotView(const SceneSnapshot& snapshot,
                          std::size_t fitCount=std::numeric_limits<std::size_t>::max(),
                          const Bounds* emptyBounds=nullptr): snapshot_(snapshot) {
        if (!fitCount && !emptyBounds) throw std::invalid_argument("Empty authored snapshot");
        if (snapshot.instances().empty() && !emptyBounds) throw std::invalid_argument("Empty snapshot");
        for (const auto& i:snapshot.instances()) {
            Bounds b;
            for (auto p:snapshot.meshes()[i.mesh].positions) b.add(i.transform.point(p));
            if (bounds_.size()<fitCount) { world_.add(b.lo); world_.add(b.hi); }
            rendered_.add(b.lo); rendered_.add(b.hi);
            bounds_.push_back(b);
        }
        if (!fitCount || snapshot.instances().empty()) {
            world_=*emptyBounds;
            rendered_.add(world_.lo); rendered_.add(world_.hi);
        }
        const auto d=world_.hi-world_.lo;
        span_=std::max(1.0,std::sqrt(dot(d,d)));
        if (!std::isfinite(span_) || !finite(world_.center())) throw std::invalid_argument("Invalid snapshot bounds");
    }
    Vec3 center() const { return world_.center(); }
    const Bounds& bounds() const { return world_; }
    CameraState camera(double orbit,double elevation,double zoom,Projection projection=Projection::Perspective) const {
        auto c=orbitCamera(span_,orbit,elevation,zoom);
        c.eye=c.eye+center(); c.target=center();
        c.nearPlane=std::max(0.001,span_*0.0001);
        c.projection=projection;
        if (projection==Projection::Orthographic) {
            // Equal vertical framing at the perspective target plane. Keep
            // the eye outside the fitted sphere even at high orthographic zoom.
            const auto displacement=c.eye-c.target;
            const double r=std::sqrt(dot(displacement,displacement));
            constexpr double pi=3.14159265358979323846;
            c.orthographicHeight=2*r*std::tan(c.verticalFovDegrees*pi/360);
            const double distance=std::max(r,span_*1.4);
            c.eye=c.target+normalized(displacement)*distance;
            c.farPlane=distance+1.5*span_;
        }
        validateCamera(c);
        return c;
    }
    CameraState savedCamera(const SavedCamera& saved,Viewport viewport,const Bounds* overlay=nullptr) const {
        // Automatic depth planes are presentation-only. Include all rendered
        // bounds (even terrain); never move the authored eye or aim at center.
        const auto f=saved.forward();
        double nearest=INFINITY, farthest=-INFINITY;
        // Eight corners of the conservative union AABB bound all depth
        // values; no per-frame traversal even in a large heliostat field.
        auto bounds=rendered_;
        if (overlay) { bounds.add(overlay->lo); bounds.add(overlay->hi); }
        for (double x:{bounds.lo.x,bounds.hi.x})
            for (double y:{bounds.lo.y,bounds.hi.y})
                for (double z:{bounds.lo.z,bounds.hi.z}) {
                    const double depth=dot(Vec3{x,y,z}-saved.position,f);
                    if (!std::isfinite(depth)) throw std::invalid_argument("Saved camera depth overflow");
                    nearest=std::min(nearest,depth);
                    farthest=std::max(farthest,depth);
                }
        const double nearPlane=nearest>0 ? std::clamp(nearest*0.5,1e-6,0.1) : 1e-3;
        const double farPlane=std::max(nearPlane+1.,farthest+std::max(1.,span_*0.01));
        return saved.camera(viewport,std::max(1.,span_),nearPlane,farPlane);
    }
    struct Hit { double distance; std::optional<OccurrenceId> id; };
    std::optional<Hit> hit(PickRay ray,double nearT=0,double farT=INFINITY,bool authoredOnly=false) const {
        double closest=farT; std::optional<OccurrenceId> id; bool found=false;
        for (std::size_t k=0;k<bounds_.size();++k) {
            const auto& i=snapshot_.instances()[k];
            if ((authoredOnly && !i.selectable) || snapshot_.appearances()[i.appearance].rgba[3]==0 || !bounds_[k].intersects(ray,closest)) continue;
            const auto& m=snapshot_.meshes()[i.mesh];
            for (std::size_t j=0;j<m.triangles.size();j+=3) {
                const double t=triangleHit(ray,i.transform.point(m.positions[m.triangles[j]]),
                    i.transform.point(m.positions[m.triangles[j+1]]),i.transform.point(m.positions[m.triangles[j+2]]));
                if (t>=nearT && t<closest) { closest=t; found=true; id=i.selectable ? std::optional<OccurrenceId>(i.id) : std::nullopt; }
            }
        }
        return found ? std::optional<Hit>(Hit{closest,id}) : std::nullopt;
    }
    std::optional<OccurrenceId> pick(PickRay ray,double nearT=0,double farT=INFINITY) const {
        const auto closest=hit(ray,nearT,farT);
        return closest ? closest->id : std::nullopt;
    }
private:
    const SceneSnapshot& snapshot_;
    Bounds world_,rendered_;
    std::vector<Bounds> bounds_;
    double span_;
};
}
