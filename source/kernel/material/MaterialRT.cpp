#include "MaterialRT.h"

#include "kernel/random/Random.h"
#include "kernel/shape/DifferentialGeometry.h"
#include "libraries/math/3D/Ray.h"

#include <stdexcept>

SO_NODE_ABSTRACT_SOURCE(MaterialRT)

void MaterialRT::initClass()
{
    SO_NODE_INIT_ABSTRACT_CLASS(MaterialRT, TNode, "TNode");
}

MaterialInteraction MaterialRT::interact(
    const Ray& incoming, const DifferentialGeometry& geometry,
    Random& random, Ray& outgoing) const
{
    const auto model = prepareMaterial();
    if (!model)
        throw std::domain_error("Scientific integrity failure: missing prepared material.");
    return model->interact(incoming,
        {geometry.point, geometry.dpdu, geometry.dpdv, geometry.normal},
        random, outgoing);
}
