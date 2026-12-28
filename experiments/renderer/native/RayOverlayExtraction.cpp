#include "RayOverlayExtraction.h"
#include <Inventor/SbName.h>
#include <Inventor/nodes/SoSeparator.h>
#include <Inventor/nodes/SoCoordinate3.h>
#include <Inventor/nodes/SoDrawStyle.h>
#include <Inventor/nodes/SoSwitch.h>
#include <Inventor/nodes/SoLineSet.h>
#include <Inventor/nodes/SoPointSet.h>

namespace native_extraction {
visualization::RayOverlay readRayOverlay(const SoSeparator& root)
{
    visualization::RayOverlay result;
    if (!root.getNumChildren()) return result;
    // DrawRays emits these four children, independent of visibility. Do not
    // traverse Coin's scientific scene, or accept an arbitrary Inventor graph.
    if (root.getNumChildren()!=4) throw std::invalid_argument("Unexpected ray display graph");
    const auto* coordinates=dynamic_cast<const SoCoordinate3*>(root.getChild(0));
    const auto* rays=dynamic_cast<const SoSwitch*>(root.getChild(2));
    const auto* photons=dynamic_cast<const SoSwitch*>(root.getChild(3));
    if (!coordinates || !dynamic_cast<const SoDrawStyle*>(root.getChild(1)) ||
        !rays || !photons || rays->getName()!=SbName("rays") || photons->getName()!=SbName("photons") ||
        rays->getNumChildren()!=2 || photons->getNumChildren()!=2)
        throw std::invalid_argument("Unexpected ray/point display layout");
    const auto* lines=dynamic_cast<const SoLineSet*>(rays->getChild(1));
    const auto* points=dynamic_cast<const SoPointSet*>(photons->getChild(1));
    if (!lines || !points || lines->startIndex.getValue()!=0 || points->startIndex.getValue()!=0 || points->numPoints.getValue()!=-1)
        throw std::invalid_argument("Unsupported display ray/point range");
    const auto visible=[](const SoSwitch& s) {
        const auto value=s.whichChild.getValue();
        if (value!=SO_SWITCH_NONE && value!=SO_SWITCH_ALL) throw std::invalid_argument("Unsupported overlay visibility");
        return value==SO_SWITCH_ALL;
    };
    result.rays=visible(*rays); result.photons=visible(*photons);
    // The empty legacy DrawRays graph may have Coin's default single
    // coordinate and numVertices=-1. Neither represents a recorded photon.
    const int numLines=lines->numVertices.getNum();
    if (numLines==0 || (numLines==1 && lines->numVertices[0]==-1 && coordinates->point.isDefault()))
        return result;
    result.lengths.reserve(std::size_t(numLines));
    for (int i=0;i<numLines;++i) {
        const auto length=lines->numVertices[i];
        if (length<=0) throw std::invalid_argument("Invalid display ray length");
        result.lengths.push_back(std::uint32_t(length));
    }
    const auto count=coordinates->point.getNum();
    if (count<0 || std::uint64_t(count)>std::numeric_limits<std::uint32_t>::max()/2)
        throw std::invalid_argument("Ray display exceeds index capacity");
    result.points.reserve(std::size_t(count));
    for (int i=0;i<count;++i) {
        const auto& p=coordinates->point[i];
        result.points.push_back({p[0],p[1],p[2]});
    }
    result.validate();
    return result;
}
}
