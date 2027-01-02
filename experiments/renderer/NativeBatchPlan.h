#pragma once

#include "SceneRevision.h"
#include "SnapshotView.h"
#include <functional>
#include <map>
#include <tuple>
#include <unordered_map>

namespace visualization {

// Exact value interning only for presentation resources. Never merge
// occurrences, round coordinates, or infer equality from a hash alone.
inline void hashCombine(std::size_t& h,std::size_t v) {
    h ^= v + std::size_t(0x9e3779b9) + (h<<6) + (h>>2);
}
inline std::size_t meshHash(const Mesh& mesh) {
    std::size_t h=mesh.positions.size();
    for (const auto* vectors:{&mesh.positions,&mesh.normals}) {
        hashCombine(h,vectors->size());
        for (auto v:*vectors) for (double c:{v.x,v.y,v.z})
            hashCombine(h,std::hash<double>{}(c));
    }
    for (auto i:mesh.triangles) hashCombine(h,std::hash<uint32_t>{}(i));
    return h;
}
inline bool sameMesh(const Mesh& a,const Mesh& b) {
    return sameVectors(a.positions,b.positions) && sameVectors(a.normals,b.normals) &&
           a.triangles==b.triangles;
}
inline std::size_t appearanceHash(const Appearance& a) {
    std::size_t h=std::size_t(a.finish);
    for (auto c:a.rgba) hashCombine(h,std::hash<float>{}(c));
    hashCombine(h,a.legacy.has_value());
    if (a.legacy) {
        for (auto rgb:{a.legacy->ambient,a.legacy->specular,a.legacy->emissive})
            for (float c:rgb) hashCombine(h,std::hash<float>{}(c));
        hashCombine(h,std::hash<float>{}(a.legacy->shininess));
    }
    return h;
}
inline bool sameAppearance(const Appearance& a,const Appearance& b) {
    if (a.rgba!=b.rgba || a.finish!=b.finish || bool(a.legacy)!=bool(b.legacy)) return false;
    return !a.legacy || (a.legacy->ambient==b.legacy->ambient &&
        a.legacy->specular==b.legacy->specular && a.legacy->emissive==b.legacy->emissive &&
        a.legacy->shininess==b.legacy->shininess);
}
template<class T,class Hash,class Equal>
std::size_t internDisplayResource(std::vector<T>& values,
    std::unordered_map<std::size_t,std::vector<std::size_t>>& keys,T value,Hash hash,Equal equal) {
    auto& matches=keys[hash(value)];
    for (auto n:matches) if (equal(values[n],value)) return n;
    const auto n=values.size();
    values.push_back(std::move(value));
    matches.push_back(n);
    return n;
}

inline bool positiveHandedness(const Affine& a) { return dot(a.x,cross(a.y,a.z))>0; }

struct NativeBatch {
    std::vector<std::size_t> members; // indices, not occurrence IDs
};
// Preserve per-entity blend sorting for translucent surfaces and the existing
// transform-manager winding policy for negative determinant occurrences.
// Identical opaque resources share a spatial cell and device-sized table.
inline std::vector<NativeBatch> nativeBatches(const SceneSnapshot& snapshot,std::size_t capacity) {
    if (!capacity) throw std::invalid_argument("No instance-buffer capacity");
    using Key=std::tuple<std::size_t,std::size_t,bool,bool,bool,double,double,double>;
    std::map<Key,std::size_t> active;
    std::vector<NativeBatch> out;
    const auto& instances=snapshot.instances();
    constexpr double cell=128.0; // metres; presentation culling granularity only
    for (std::size_t k=0;k<instances.size();++k) {
        const auto& i=instances[k];
        const float alpha=snapshot.appearances()[i.appearance].rgba[3];
        if (alpha==0) continue;
        if (alpha<1 || !positiveHandedness(i.transform)) {
            out.push_back({{k}});
            continue;
        }
        const auto o=i.transform.origin;
        const Key key{i.mesh,i.appearance,i.selectable,i.castsShadows,i.receivesShadows,
            std::floor(o.x/cell),std::floor(o.y/cell),std::floor(o.z/cell)};
        auto [it,inserted]=active.emplace(key,out.size());
        if (inserted || out[it->second].members.size()==capacity) {
            it->second=out.size();
            out.push_back({});
        }
        out[it->second].members.push_back(k);
    }
    return out;
}
// Conservative rebased world bounds including all eight corners, even for
// tilted, sheared or nonuniformly scaled instances. Never used for ray tracing.
inline void addTransformedBounds(Bounds& out,const Bounds& local,const Affine& pose,Vec3 origin) {
    for (double x:{local.lo.x,local.hi.x})
        for (double y:{local.lo.y,local.hi.y})
            for (double z:{local.lo.z,local.hi.z})
                out.add(toYUp(pose.point({x,y,z})-origin));
}
} // namespace visualization
