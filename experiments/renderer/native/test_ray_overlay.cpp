#include "RayOverlayExtraction.h"
#include "view/trf.h"
#include "kernel/photons/PhotonsBuffer.h"
#include <Inventor/SoDB.h>
#include <Inventor/nodes/SoSeparator.h>
#include <Inventor/nodes/SoSwitch.h>
#include <Inventor/nodes/SoLineSet.h>
#include <QCoreApplication>
#include <iostream>
using namespace native_extraction;
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    SoDB::init();
    auto* root=new SoSeparator; root->ref();
    int result=0;
    try {
        require(readRayOverlay(*root).points.empty(),"New scene has overlay");
        PhotonsBuffer empty(0);
        trf::DrawRays(root,empty,10);
        require(readRayOverlay(*root).points.empty(),"Empty draw produced imaginary photon");
        PhotonsBuffer map(0);
        const std::vector<Photon> photons{
            {0,vec3d(0,0,10),nullptr,true}, {1,vec3d(0,1,1),nullptr,true}, {2,vec3d(0,2,8),nullptr,true},
            {0,vec3d(3,4,5),nullptr,true}, {0,vec3d(6,7,8),nullptr,true}, {1,vec3d(9,10,11),nullptr,true}};
        require(map.addPhotons(photons),"Cannot populate photon fixture");
        trf::DrawRays(root,map,2);
        auto* rays=static_cast<SoSwitch*>(root->getChild(2));
        auto* points=static_cast<SoSwitch*>(root->getChild(3));
        rays->whichChild=SO_SWITCH_ALL; points->whichChild=SO_SWITCH_NONE;
        auto display=readRayOverlay(*root);
        require(display.rays && !display.photons,"Independent ray/point flags");
        require(display.lengths==std::vector<uint32_t>{3,1} && display.points.size()==4,"Legacy display ray limit or boundary changed");
        require(display.lineIndices()==std::vector<uint32_t>{0,1,1,2},"Separate rays incorrectly joined");
        for (std::size_t k=0;k<display.points.size();++k) {
            const auto p=display.points[k]; const auto original=photons[k].pos;
            require(p.x==float(original.x) && p.y==float(original.y) && p.z==float(original.z),"Rendered coordinates differ from legacy display");
        }
        rays->whichChild=SO_SWITCH_NONE; points->whichChild=SO_SWITCH_ALL;
        display=readRayOverlay(*root);
        require(!display.rays && display.photons && display.points.size()==4,"Visibility altered geometry");
        trf::DrawRays(root,map,3);
        display=readRayOverlay(*root);
        require(display.lengths==std::vector<uint32_t>{3,1,2} && display.points.size()==6,"Replacement trace not reflected");
        auto* line=static_cast<SoLineSet*>(static_cast<SoSwitch*>(root->getChild(2))->getChild(1));
        line->numVertices.set1Value(0,99);
        bool invalid=false;
        try { readRayOverlay(*root); } catch (const std::invalid_argument&) { invalid=true; }
        require(invalid,"Malformed display accepted");
        root->removeAllChildren();
        require(readRayOverlay(*root).points.empty(),"Cleared display not reflected");
        require(map.getPhotons().size()==photons.size() && map.getExporter()==nullptr,"Readout mutated scientific buffer");
        std::cout << "PASS: actual DrawRays readout, display cap, partitions, visibility, replacement, clear and unmodified photons\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result=1; }
    root->unref();
    return result;
}
