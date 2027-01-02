#include "../renderer/SkyEnvironment.h"
#include <iostream>
#include <string>
#include <source_location>

using namespace visualization;
void check(bool value,std::source_location where=std::source_location::current()) {
    if (!value) throw std::runtime_error("Reflection environment test failed at line "+std::to_string(where.line()));
}
bool close(Vec3 a,Vec3 b) { return dot(a-b,a-b)<1e-12; }
int main()
{
    using namespace visualization::sky;
    check(close(direction(0,0,0),{1,0,0}));
    check(close(direction(1,0,0),{-1,0,0}));
    check(close(direction(2,0,0),{0,1,0}));
    check(close(direction(3,0,0),{0,-1,0}));
    check(close(direction(4,0,0),{0,0,1}));
    check(close(direction(5,0,0),{0,0,-1}));
    // Adjacent face edges share the same world direction.
    for (double t:{-1.,-.25,0.,.5,1.}) {
        check(close(direction(0,-1,t),direction(4,1,t)));
        check(close(direction(0,1,t),direction(5,-1,t)));
        check(close(direction(2,1,t),direction(0,-t,-1)));
    }
    const auto noon=daylightForSun({0,0,-1});
    check(close(noon.sun,{0,1,0}) && noon.day==1);
    check(radiance({0,1,0},noon).z>radiance({0,-1,0},noon).z);
    check(radiance({0,0,1},noon).x>radiance({0,1,0},noon).x);
    const auto east=daylightForSun(normalized({-1,0,-0.2}));
    const auto west=daylightForSun(normalized({1,0,-0.2}));
    check(east.sun.x>0 && west.sun.x<0);
    const auto towardEast=normalized({1,0.2,0});
    const auto towardWest=normalized({-1,0.2,0});
    check(radiance(towardEast,east).x>radiance(towardWest,east).x);
    check(radiance(towardWest,west).x>radiance(towardEast,west).x);
    check(close(radiance(towardEast,east),radiance(towardWest,west)));
    const auto dusk=daylightForSun(normalized({-1,0,0.04}));
    const auto night=daylightForSun({0,0,1});
    check(dusk.day>0 && dusk.day<1 && night.day==0);
    check(radiance({0,1,0},night).z<radiance({0,1,0},dusk).z);
    check(radiance({0,1,0},dusk).z<radiance({0,1,0},noon).z);
    // Reference Beer-Lambert extinction magnitude of the visual setting,
    // before Filament's in-scattering and opacity cap; not a physics test.
    const auto loss=1-std::exp(-double(visualExtinctionPerMetre)*1000);
    check(loss>0.03 && loss<0.04 && visualMaximumHaze>=loss && visualMaximumHaze<=1);
    check(perceptualRoughness(0,5)==0 && perceptualRoughness(4,5)==1);
    check(perceptualRoughness(2,5)>perceptualRoughness(1,5));
    const auto cube=build(east);
    check(cube.levels.size()==Cube::levelCount);
    for (std::size_t k=0;k<cube.levels.size();++k) {
        const auto& mip=cube.levels[k];
        check(mip.size==(Cube::baseSize>>k));
        for (const auto& pixels:mip.rgba) {
            check(pixels.size()==4*mip.size*mip.size);
            for (std::size_t i=0;i<pixels.size();++i)
                check(std::isfinite(pixels[i]) && pixels[i]>=0 && pixels[i]<=4 &&
                      (i%4!=3 || pixels[i]==1));
        }
    }
    const auto sharp=radiance({0,1,0},east);
    const auto rough=filtered({0,1,0},samples(4,5),east);
    check(rough.x>sharp.x); // rough filter includes brighter horizon
    Appearance a{{.05f,.05f,.05f,1},LegacyDisplayMaterial{{.65f,.72f,.79f},{.3f,.25f,.2f},{0,0,0},.5f},
        DisplayFinish::Mirror};
    check(reflectiveFinish(a) && !reflectiveFinish(a,false));
    const auto silver=displayMaterial(a);
    check(silver.diffuse[0]>.65f && silver.diffuse[0]<1 &&
          silver.diffuse[0]==silver.diffuse[1] && silver.diffuse[3]==1);
    a.legacy->ambient={1,0,0};
    const auto coloredAmbient=displayMaterial(a);
    check(coloredAmbient.diffuse==silver.diffuse && coloredAmbient.ambient!=silver.ambient);
    a.rgba={0,1,0,1};
    const auto coloredDiffuse=displayMaterial(a);
    check(coloredDiffuse.diffuse[1]==1 && coloredDiffuse.diffuse[0]==.65f &&
          coloredDiffuse.ambient==coloredAmbient.ambient);
    check(displayMaterial(a,false).diffuse==a.rgba);
    check(!reflectiveFinish(terrainAppearance()));
    a.rgba[3]=0.5f;
    check(!reflectiveFinish(a));
    bool failed=false;
    try { SceneSnapshot invalid({}, {a}, {}); } catch (const std::invalid_argument&) { failed=true; }
    check(failed);
    std::cout << "PASS: solar direction, day/twilight/night, sky seams, GGX mips, visual haze magnitude and finish separation\n";
}
