#pragma once
#include "WorldPresentation.h"

namespace visualization::sky {

// Filament's Y-up cubemap convention, faces +X,-X,+Y,-Y,+Z,-Z.
// u,v are texture coordinates in [-1,1], increasing with uploaded rows.
// This is a purely presentation environment, not a meteorological sky model.
inline Vec3 direction(int face,double u,double v)
{
    switch (face) {
    case 0: return normalized({1,-v,-u});
    case 1: return normalized({-1,-v,u});
    case 2: return normalized({u,1,v});
    case 3: return normalized({u,-1,-v});
    case 4: return normalized({u,-v,1});
    case 5: return normalized({-u,-v,-1});
    default: throw std::invalid_argument("Invalid sky cubemap face");
    }
}
inline double smooth(double a,double b,double v)
{
    const auto t=std::clamp((v-a)/(b-a),0.0,1.0);
    return t*t*(3-2*t);
}
inline Vec3 mix(Vec3 a,Vec3 b,double t) { return a*(1-t)+b*t; }

inline Vec3 radiance(Vec3 d)
{
    // HDR-like relative RGB in linear space. A bright horizon, blue
    // zenith and soft cloud patches provide directional features that
    // move correctly across curved specular surfaces as the camera moves.
    // No solar disc: the saved directional Sun remains the only direct
    // source. Lower hemisphere is a generic earth tone, not scene terrain.
    const auto blue=mix({1.8,1.95,2.1},{0.20,0.48,1.10},
                        smooth(0,0.85,std::max(0.0,d.y)));
    static const std::array<Vec3,6> clouds={
        normalized(Vec3{1,0.35,0.4}),normalized(Vec3{0.65,0.45,0.85}),
        normalized(Vec3{-0.3,0.62,1}),normalized(Vec3{-0.6,0.55,0.85}),
        normalized(Vec3{-1,0.48,-0.5}),normalized(Vec3{0.45,0.8,-1})};
    double cloud=0;
    for (auto c:clouds)
        cloud=std::max(cloud,smooth(0.89,0.98,dot(d,c)));
    const auto upper=mix(blue,{2.6,2.65,2.7},0.87*cloud);
    const auto lower=mix({0.18,0.14,0.11},{0.58,0.55,0.50},smooth(-0.65,0,d.y));
    return mix(lower,upper,smooth(-0.04,0.06,d.y));
}

struct Sample { Vec3 local; double weight; };
inline double radicalInverse(unsigned bits)
{
    double x=0, f=0.5;
    while (bits) { if (bits&1u) x+=f; bits>>=1; f*=0.5; }
    return x;
}
inline double perceptualRoughness(unsigned level,unsigned count)
{
    if (count<2 || level>=count) throw std::invalid_argument("Invalid sky mip level");
    // Inverse of Filament's perceptualRoughnessToLod mapping:
    // lod=(levels-1)*r*(2-r). Generate roughness-specific levels, not
    // plain box-downsampled mipmaps.
    return 1-std::sqrt(1-double(level)/double(count-1));
}
inline std::vector<Sample> samples(unsigned level,unsigned count)
{
    if (!level) return {{{0,0,1},1}};
    const double r=perceptualRoughness(level,count), alpha=r*r;
    const unsigned n=64u << (level-1);
    std::vector<Sample> out;
    out.reserve(n);
    constexpr double pi=3.14159265358979323846;
    for (unsigned i=0;i<n;++i) {
        const double u=(i+0.5)/n, phi=2*pi*radicalInverse(i);
        const double ch=std::sqrt((1-u)/(1+(alpha*alpha-1)*u));
        const double sh=std::sqrt(std::max(0.0,1-ch*ch));
        const double z=2*ch*ch-1;
        if (z>0) out.push_back({{2*ch*sh*std::cos(phi),2*ch*sh*std::sin(phi),z},z});
    }
    return out;
}
inline Vec3 filtered(Vec3 n,const std::vector<Sample>& taps)
{
    const auto t=normalized(cross(std::abs(n.y)<0.95 ? Vec3{0,1,0} : Vec3{1,0,0},n));
    const auto b=cross(n,t);
    Vec3 sum{}; double total=0;
    for (const auto& tap:taps) {
        const auto v=t*tap.local.x+b*tap.local.y+n*tap.local.z;
        sum=sum+radiance(v)*tap.weight;
        total+=tap.weight;
    }
    return sum*(1/total);
}
struct Level {
    unsigned size;
    std::array<std::vector<float>,6> rgba;
};
struct Cube {
    static constexpr unsigned baseSize=128, levelCount=5;
    std::vector<Level> levels;
};
inline Cube build()
{
    Cube result;
    for (unsigned level=0;level<Cube::levelCount;++level) {
        const unsigned dim=Cube::baseSize>>level;
        Level mip{dim,{}};
        const auto taps=samples(level,Cube::levelCount);
        for (int face=0;face<6;++face) {
            auto& pixels=mip.rgba[face];
            pixels.reserve(std::size_t(dim)*dim*4);
            for (unsigned y=0;y<dim;++y) for (unsigned x=0;x<dim;++x) {
                const auto n=direction(face,2*(x+0.5)/dim-1,2*(y+0.5)/dim-1);
                const auto c=level ? filtered(n,taps) : radiance(n);
                pixels.insert(pixels.end(),{float(c.x),float(c.y),float(c.z),1.f});
            }
        }
        result.levels.push_back(std::move(mip));
    }
    return result;
}
}
