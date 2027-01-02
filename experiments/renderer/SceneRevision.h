#pragma once
#include "WorldPresentation.h"

namespace visualization {

inline bool sameVector(Vec3 a,Vec3 b) {
    return a.x==b.x && a.y==b.y && a.z==b.z;
}
inline bool sameVectors(const std::vector<Vec3>& a,const std::vector<Vec3>& b) {
    return a.size()==b.size() && std::equal(a.begin(),a.end(),b.begin(),sameVector);
}
inline bool samePlacement(const Affine& a,const Affine& b) {
    return sameVector(a.x,b.x) && sameVector(a.y,b.y) &&
           sameVector(a.z,b.z) && sameVector(a.origin,b.origin);
}
inline bool sameTerrain(const TerrainGeometry& a,const TerrainGeometry& b) {
    if (!sameVector(a.origin,b.origin) || a.width!=b.width || a.height!=b.height || a.fill!=b.fill)
        return false;
    for (std::size_t k=0;k<a.lines.size();++k)
        if (!sameVectors(a.lines[k],b.lines[k])) return false;
    return true;
}
inline bool sameLight(const Illumination& a,const Illumination& b) {
    return sameVector(a.rayDirection,b.rayDirection) && a.direct==b.direct && a.ambient==b.ambient;
}
// Preserve visibility, shadow eligibility, blending and shader identity.
inline int materialBucket(const Appearance& a) {
    if (a.rgba[3]==0) return 0;
    if (a.rgba[3]<1) return 1;
    return reflectiveFinish(a) ? 3 : 2;
}
inline bool reusableScene(const SceneSnapshot& a,const SceneSnapshot& b,
                          const TerrainGeometry& at,const TerrainGeometry& bt,
                          const Illumination& al,const Illumination& bl) {
    if (!sameTerrain(at,bt) || !sameLight(al,bl) ||
        a.meshes().size()!=b.meshes().size() || a.appearances().size()!=b.appearances().size() ||
        a.instances().size()!=b.instances().size()) return false;
    for (std::size_t k=0;k<a.meshes().size();++k) {
        const auto& x=a.meshes()[k]; const auto& y=b.meshes()[k];
        if (!sameVectors(x.positions,y.positions) || !sameVectors(x.normals,y.normals) ||
            x.triangles!=y.triangles) return false;
    }
    for (std::size_t k=0;k<a.appearances().size();++k)
        if (materialBucket(a.appearances()[k])!=materialBucket(b.appearances()[k])) return false;
    for (std::size_t k=0;k<a.instances().size();++k) {
        const auto& x=a.instances()[k]; const auto& y=b.instances()[k];
        if (x.id!=y.id || x.mesh!=y.mesh || x.appearance!=y.appearance || x.selectable!=y.selectable ||
            x.castsShadows!=y.castsShadows || x.receivesShadows!=y.receivesShadows) return false;
    }
    return true;
}
} // namespace visualization
