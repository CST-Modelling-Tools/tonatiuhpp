#include "../renderer/WorldPresentation.h"
#include <iostream>
using namespace visualization;
void check(bool value) { if (!value) throw std::runtime_error("World presentation test failed"); }
int main()
{
    TerrainSettings s{true,true,{-15.7,-15.4,-1},{15.6,15.8,1},{1,1,1},{5,5,5}};
    auto t=terrainGeometry(s);
    check(t.fill && t.origin.x==-16 && t.origin.y==-16 && t.origin.z==0);
    check(t.width==32 && t.height==32 && t.ground().positions[2].x==32);
    check(t.lines[0].size()==104 && t.lines[1].size()==24 && t.lines[2].size()==4);
    s.fill=false; t=terrainGeometry(s); check(!t.fill && !t.lines[0].empty());
    s.grid=false; t=terrainGeometry(s); check(!t.fill && t.lines[0].empty());
    s.fill=true; t=terrainGeometry(s); check(t.fill && t.lines[2].empty());
    s.steps.x=0; bool failed=false;
    try { (void)terrainGeometry(s); } catch (const std::invalid_argument&) { failed=true; }
    check(failed);
    WorldPresentation world;
    world.elevation=45; world.rayDirection={0,-std::sqrt(.5),-std::sqrt(.5)};
    check(world.illumination().direct==100000.f);
    world.dni=0; check(world.illumination().direct==0);
    world.rayDirection={0,1,0}; failed=false;
    try { (void)world.illumination(); } catch (const std::invalid_argument&) { failed=true; }
    check(failed);
    const Appearance mirror{{.05f,.05f,.05f,1},LegacyDisplayMaterial{{.65f,.72f,.79f},{.3f,.25f,.2f},{0,0,0},.5f}};
    const auto c=nativeColor(mirror);
    check(std::abs(c[0]-.5f)<1e-6 && std::abs(c[1]-.5525f)<1e-6 && c[3]==1);
    check(nativeColor(terrainAppearance())[0]>.6f);
    check(nativeColor(Appearance{{.1f,.2f,.3f,.4f}})[3]==.4f);
    std::cout << "PASS: World terrain bounds, flags, grid, Sun direction and legacy display mapping\n";
}
