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

// A compact physically-inspired clear-sky approximation in relative linear
// RGB, not calibrated radiance or a physical radiative-transfer solver.
// The sun direction is from the scene toward the Sun, in Filament Y-up.
struct Daylight {
    Vec3 sun{0,1,0};
    double day=1, twilight=0, warm=0;
};
inline Daylight daylightForSun(Vec3 canonicalRayDirection)
{
    const auto sun=normalized(toYUp(canonicalRayDirection)*-1);
    const double day=smooth(-0.104528,0.087156,sun.y); // approx. -6 to +5 degrees
    return {sun,day,day*(1-smooth(0,0.20,sun.y)),1-smooth(0,0.35,sun.y)};
}
inline constexpr float visualExtinctionPerMetre=0.000035f;
inline constexpr float visualMaximumHaze=0.40f;
inline Vec3 radiance(Vec3 d,const Daylight& sky)
{
    const auto elevation=std::max(0.,d.y);
    // Air mass increases toward the horizon. Use a smooth, bounded
    // approximation rather than a singular secant at zero elevation.
    const auto blue=mix({1.75,1.98,2.18},{0.30,0.68,1.45},smooth(0,0.90,elevation));
    const auto mu=std::clamp(dot(d,sky.sun),-1.,1.);
    const auto rayleigh=0.75*(1+mu*mu); // normalized angular dependence
    // Broad forward scattering around the saved Sun, without a second
    // solar disk. Filament's SUN light draws the disk and casts shadows.
    const auto forward=std::max(0.,mu);
    const auto f2=forward*forward,f4=f2*f2,f8=f4*f4,f16=f8*f8;
    const auto glow=mix({0.52,0.48,0.36},{0.85,0.40,0.14},sky.warm);
    const auto horizon=mix(blue,{1.9,1.15,0.74},sky.twilight*0.50*(1-smooth(0,0.5,elevation)));
    const auto upper=mix({0.012,0.020,0.045},
        horizon*(0.78+0.22*rayleigh)+glow*f16,sky.day);
    const auto lower=mix({0.18,0.14,0.11},{0.58,0.55,0.50},smooth(-0.65,0,d.y))*
        (0.12+0.88*sky.day);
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
inline Vec3 filtered(Vec3 n,const std::vector<Sample>& taps,const Daylight& sky)
{
    const auto t=normalized(cross(std::abs(n.y)<0.95 ? Vec3{0,1,0} : Vec3{1,0,0},n));
    const auto b=cross(n,t);
    Vec3 sum{}; double total=0;
    for (const auto& tap:taps) {
        const auto v=t*tap.local.x+b*tap.local.y+n*tap.local.z;
        sum=sum+radiance(v,sky)*tap.weight;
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
inline Cube build(const Daylight& sky)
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
                const auto c=level ? filtered(n,taps,sky) : radiance(n,sky);
                pixels.insert(pixels.end(),{float(c.x),float(c.y),float(c.z),1.f});
            }
        }
        result.levels.push_back(std::move(mip));
    }
    return result;
}
}
