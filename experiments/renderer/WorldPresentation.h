#pragma once
#include "SavedCamera.h"
#include <algorithm>
#include <limits>

namespace visualization {

// The authored World is presentation metadata, not an optical surface.
struct TerrainSettings {
    bool fill=true, grid=true;
    Vec3 min{-10,-10,0}, max{10,10,0}, steps{1,1,1};
    std::array<int,3> divisions{5,5,5};
};
struct TerrainGeometry {
    Vec3 origin{};
    double width=0, height=0;
    // Local endpoints, grouped as minor / major / axes. Grid only has no
    // triangle receiver and does not participate in GPU shadow or CPU pick.
    std::array<std::vector<Vec3>,3> lines;
    bool fill=false;
    Mesh ground() const {
        return {{{0,0,0},{width,0,0},{width,height,0},{0,height,0}},
                {0,1,2,0,2,3},{{0,0,1},{0,0,1},{0,0,1},{0,0,1}}};
    }
};

inline TerrainGeometry terrainGeometry(const TerrainSettings& settings)
{
    const auto& s=settings;
    if (!finite(s.min) || !finite(s.max) || !finite(s.steps) ||
        s.steps.x<=0 || s.steps.y<=0 || s.steps.z<=0 ||
        s.min.x>s.max.x || s.min.y>s.max.y || s.min.z>s.max.z ||
        std::any_of(s.divisions.begin(),s.divisions.end(),[](int d){return d<=0;}))
        throw std::invalid_argument("Invalid World terrain settings");
    // Match GridNode3D::create: snap outward to authored step multiples,
    // mean Z for the plane, separately styled minor/major/zero axes.
    const double ax=std::floor(s.min.x/s.steps.x), bx=std::ceil(s.max.x/s.steps.x);
    const double ay=std::floor(s.min.y/s.steps.y), by=std::ceil(s.max.y/s.steps.y);
    // Guard conversion and allocation, rather than silently decimating.
    constexpr double limit=1e12;
    if (std::abs(ax)>limit || std::abs(bx)>limit || std::abs(ay)>limit || std::abs(by)>limit ||
        (s.grid && (bx-ax+by-ay)>200000))
        throw std::invalid_argument("World grid exceeds prototype range");
    TerrainGeometry g;
    g.origin={ax*s.steps.x,ay*s.steps.y,s.min.z*0.5+s.max.z*0.5};
    g.width=(bx-ax)*s.steps.x; g.height=(by-ay)*s.steps.y;
    g.fill=s.fill && g.width>0 && g.height>0;
    if (!finite(g.origin) || !std::isfinite(g.width) || !std::isfinite(g.height))
        throw std::invalid_argument("Invalid World terrain extent");
    if (!s.grid) return g;
    // Lines are raised a tiny amount for depth separation, a display-only
    // offset that never changes the filled terrain or the optical scene.
    const double z=std::max(0.00001,std::max(g.width,g.height)*1e-6);
    auto line=[&](int group,Vec3 a,Vec3 b) {
        g.lines[group].push_back(a); g.lines[group].push_back(b);
    };
    for (auto k=std::int64_t(ax); k<=std::int64_t(bx); ++k) {
        if (k==0) continue;
        const double x=(double(k)-ax)*s.steps.x;
        line(k%s.divisions[0]==0 ? 1 : 0,{x,0,z},{x,g.height,z});
    }
    for (auto k=std::int64_t(ay); k<=std::int64_t(by); ++k) {
        if (k==0) continue;
        const double y=(double(k)-ay)*s.steps.y;
        line(k%s.divisions[1]==0 ? 1 : 0,{0,y,z},{g.width,y,z});
    }
    // Same axis extents as the production display code.
    line(2,{-s.steps.x,-g.origin.y,z},{g.width+s.steps.x,-g.origin.y,z});
    line(2,{-g.origin.x,-s.steps.y,z},{-g.origin.x,g.height+s.steps.y,z});
    return g;
}

struct WorldPresentation {
    double azimuth=0,elevation=90,dni=1000;
    Vec3 rayDirection{0,0,-1};
    TerrainSettings terrain;
    std::optional<SavedCamera> camera;
    Illumination illumination() const {
        // Direction follows the saved Sun. Intensities are deliberately
        // display constants, not a conversion from W/m2 to photometric lux.
        if (!std::isfinite(azimuth) || !std::isfinite(elevation) ||
            !std::isfinite(dni) || dni<0)
            throw std::invalid_argument("Invalid World Sun");
        const Illumination light{rayDirection,
            elevation>0 && dni>0 ? 100000.f : 0.f,12000.f};
        validateIllumination(light);
        constexpr double rad=3.14159265358979323846/180;
        const Vec3 expected{-std::sin(azimuth*rad)*std::cos(elevation*rad),
                            -std::cos(azimuth*rad)*std::cos(elevation*rad),
                            -std::sin(elevation*rad)};
        const auto d=expected-rayDirection;
        if (dot(d,d)>1e-12) throw std::invalid_argument("World Sun direction does not match saved angles");
        return light;
    }
};

// Legacy display controls are independent of optical material properties.
inline bool reflectiveFinish(const Appearance& a,bool enabled=true)
{
    return enabled && a.finish==DisplayFinish::Mirror && a.rgba[3]==1;
}
struct DisplayMaterial {
    std::array<float,4> diffuse;
    std::array<float,3> ambient;
    bool operator==(const DisplayMaterial&) const = default;
};
inline DisplayMaterial displayMaterial(const Appearance& a,bool mirrors=true)
{
    DisplayMaterial result{a.rgba,{}};
    // Keep an illustrative metallic base for mirrors even with the legacy
    // near-black diffuse defaults. Matte diffuse is passed through unchanged.
    if (reflectiveFinish(a,mirrors))
        for (int k=0;k<3;++k) result.diffuse[k]=0.65f+0.35f*a.rgba[k];
    // Independent exposure-independent visual fill; not emitted optical
    // power or the scientific ambient irradiance. No legacy term for fixtures.
    if (a.legacy)
        for (int k=0;k<3;++k) result.ambient[k]=0.22f*a.legacy->ambient[k];
    return result;
}
inline Appearance terrainAppearance()
{
    // Filament-only World terrain fill: matte slate blue, with a matching
    // visual ambient term for readability while keeping solar shadows visible.
    // The built-in World terrain is not an authored optical surface.
    return {{0.12f,0.18f,0.27f,1.f},LegacyDisplayMaterial{
        {0.28f,0.42f,0.60f},{0.02f,0.02f,0.02f},{0,0,0},0.1f}};
}
}
