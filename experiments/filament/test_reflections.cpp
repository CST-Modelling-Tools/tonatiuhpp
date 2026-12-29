#include "../renderer/SkyEnvironment.h"
#include <iostream>

using namespace visualization;
void check(bool value) { if (!value) throw std::runtime_error("Reflection environment test failed"); }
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
    check(radiance({0,1,0}).z>radiance({0,-1,0}).z);
    check(radiance({0,0,1}).x>radiance({0,1,0}).x);
    check(perceptualRoughness(0,5)==0 && perceptualRoughness(4,5)==1);
    check(perceptualRoughness(2,5)>perceptualRoughness(1,5));
    const auto cube=build();
    check(cube.levels.size()==Cube::levelCount);
    for (std::size_t k=0;k<cube.levels.size();++k) {
        const auto& mip=cube.levels[k];
        check(mip.size==(Cube::baseSize>>k));
        for (const auto& pixels:mip.rgba) {
            check(pixels.size()==4*mip.size*mip.size);
            for (std::size_t i=0;i<pixels.size();++i)
                check(std::isfinite(pixels[i]) && pixels[i]>=0 && pixels[i]<=3 &&
                      (i%4!=3 || pixels[i]==1));
        }
    }
    const auto sharp=radiance({0,1,0});
    const auto rough=filtered({0,1,0},samples(4,5));
    check(rough.x>sharp.x); // rough filter includes brighter horizon and clouds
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
    std::cout << "PASS: cubemap orientation/seams, GGX roughness levels, finite sky radiance and finish separation\n";
}
