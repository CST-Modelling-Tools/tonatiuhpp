#pragma once
// Historical compatibility caller; the numerical implementation is shared
// with the Coin-independent editor in FluxGridAccumulator.h.
#include <vector>
#include "FluxGridAccumulator.h"
#include "kernel/photons/Photon.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/shape/ShapeRT.h"
#include "kernel/profiles/ProfileRT.h"
namespace FluxGridComputation {
inline bool calculate(const std::vector<Photon>& photons,InstanceNode* surface,
                      const QString& surfaceSide,int rows,int cols,double powerPhoton,
                      FluxGridComputationResult* output,QString* error=nullptr)
{
    if (!output || !surface) return fail(error,"Flux grid has no result destination or selected surface.");
    if (surfaceSide!="front" && surfaceSide!="back") return fail(error,"Invalid surface side.");
    auto* kit=dynamic_cast<TShapeKit*>(surface->getNode());
    if (!kit) return fail(error,"Flux grid selected surface is not a shape.");
    auto* shape=dynamic_cast<ShapeRT*>(kit->shapeRT.getValue());
    auto* profile=dynamic_cast<ProfileRT*>(kit->profileRT.getValue());
    if (!shape || !profile) return fail(error,"Flux grid selected surface has no shape or profile.");
    const auto prepared=shape->prepareShape();
    const SurfaceGeometry fallback;
    Accumulator accumulator;
    if (!accumulator.initialize(prepared?*prepared:fallback,profile->getBox(),surface->getTransform(),rows,cols,error)) return false;
    for (const auto& photon:photons)
        if (photon.isFront==(surfaceSide=="front") && !accumulator.add(photon.pos,error)) return false;
    return accumulator.finish(powerPhoton,output,error);
}
}
