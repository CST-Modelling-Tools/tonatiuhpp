#pragma once

// Experimental presentation-only contract. World coordinates are right-handed,
// metres, +X east, +Y north, +Z up. Mesh coordinates are local to an instance.
// No Qt, Coin, Filament, optical materials, photons or scientific scene pointers.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <optional>
#include <unordered_set>
#include <utility>
#include <vector>

namespace visualization {

struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 b) const { return {x+b.x,y+b.y,z+b.z}; }
    Vec3 operator-(Vec3 b) const { return {x-b.x,y-b.y,z-b.z}; }
    Vec3 operator*(double s) const { return {x*s,y*s,z*s}; }
};
inline double dot(Vec3 a, Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline Vec3 cross(Vec3 a, Vec3 b)
{
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
inline bool finite(Vec3 v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// Explicit column basis: world point = origin + x*p.x + y*p.y + z*p.z.
// Double precision until the native graphics adapter converts to GPU format.
struct Affine {
    Vec3 x{1,0,0}, y{0,1,0}, z{0,0,1}, origin{};
    Vec3 point(Vec3 p) const { return origin+x*p.x+y*p.y+z*p.z; }
};

// Coordinate conversion belongs to a renderer boundary, never to the optics.
inline Vec3 toYUp(Vec3 p) { return {p.x,p.z,-p.y}; }
inline Vec3 fromYUp(Vec3 p) { return {p.x,-p.z,p.y}; }
inline Affine toYUp(Affine a)
{
    return {toYUp(a.x),toYUp(a.y),toYUp(a.z),toYUp(a.origin)};
}

using OccurrenceId = std::uint64_t;
struct Mesh {
    std::vector<Vec3> positions;
    std::vector<std::uint32_t> triangles;
    std::vector<Vec3> normals{}; // optional for synthetic meshes; required for native snapshots
};
struct LegacyDisplayMaterial {
    std::array<float,3> ambient, specular, emissive;
    float shininess;
};
enum class DisplayFinish { Matte, Mirror };
struct Appearance {
    // Display color, not an optical reflectance or emissivity.
    std::array<float,4> rgba;
    std::optional<LegacyDisplayMaterial> legacy{};
    DisplayFinish finish=DisplayFinish::Matte;
};
struct Instance {
    OccurrenceId id;
    std::size_t mesh, appearance;
    Affine transform;
    bool selectable, castsShadows, receivesShadows;
};

// Owns all values; readers have const access and do not retain application or
// graphics handles. IDs identify occurrences, not mesh indices or GPU entities.
// A future producer must supply persistent IDs from canonical scene occurrences;
// synthetic IDs in this experiment are assigned by the fixture builder.
class SceneSnapshot {
public:
    SceneSnapshot(std::vector<Mesh> meshes, std::vector<Appearance> appearances,
                  std::vector<Instance> instances)
        : meshes_(std::move(meshes)), appearances_(std::move(appearances)),
          instances_(std::move(instances))
    {
        for (const auto& mesh : meshes_) {
            if (mesh.positions.empty() || mesh.triangles.empty() || mesh.triangles.size()%3)
                throw std::invalid_argument("Invalid visualization mesh topology");
            for (auto v : mesh.positions)
                if (!finite(v)) throw std::invalid_argument("Non-finite visualization vertex");
            if (!mesh.normals.empty() && mesh.normals.size()!=mesh.positions.size())
                throw std::invalid_argument("Invalid visualization normal count");
            for (auto n : mesh.normals)
                if (!finite(n) || std::abs(dot(n,n)-1)>1e-5)
                    throw std::invalid_argument("Invalid visualization normal");
            for (auto i : mesh.triangles)
                if (i>=mesh.positions.size()) throw std::invalid_argument("Invalid mesh vertex index");
        }
        for (const auto& material : appearances_) {
            auto check=[](float c) {
                if (!std::isfinite(c) || c<0 || c>1)
                    throw std::invalid_argument("Invalid display color or shininess");
            };
            for (float c : material.rgba) check(c);
            if (material.finish!=DisplayFinish::Matte && material.finish!=DisplayFinish::Mirror)
                throw std::invalid_argument("Invalid display finish");
            if (material.finish==DisplayFinish::Mirror && material.rgba[3]!=1)
                throw std::invalid_argument("Mirror finish requires opaque display material");
            if (material.legacy) {
                for (auto v : {material.legacy->ambient,material.legacy->specular,material.legacy->emissive})
                    for (float c:v) check(c);
                check(material.legacy->shininess);
            }
        }
        std::unordered_set<OccurrenceId> ids;
        ids.reserve(instances_.size());
        for (const auto& i : instances_) {
            if (!ids.insert(i.id).second) throw std::invalid_argument("Duplicate occurrence ID");
            if (i.mesh>=meshes_.size() || i.appearance>=appearances_.size())
                throw std::invalid_argument("Invalid visualization resource reference");
            const auto& a = i.transform;
            const double determinant = dot(a.x,cross(a.y,a.z));
            if (!finite(a.x) || !finite(a.y) || !finite(a.z) || !finite(a.origin) ||
                !std::isfinite(determinant) || determinant==0)
                throw std::invalid_argument("Invalid visualization transform");
        }
    }

    const std::vector<Mesh>& meshes() const { return meshes_; }
    const std::vector<Appearance>& appearances() const { return appearances_; }
    const std::vector<Instance>& instances() const { return instances_; }

    // Interactive lookup only: no per-frame scene traversal is required.
    const Instance* find(OccurrenceId id) const
    {
        for (const auto& i : instances_)
            if (i.id==id) return &i;
        return nullptr;
    }

private:
    std::vector<Mesh> meshes_;
    std::vector<Appearance> appearances_;
    std::vector<Instance> instances_;
};

} // namespace visualization
