#include "MaterialSpecular.h"

SO_NODE_SOURCE(MaterialSpecular)

void MaterialSpecular::initClass()
{
    SO_NODE_INIT_CLASS(MaterialSpecular, MaterialRT, "MaterialRT");
}

MaterialSpecular::MaterialSpecular()
{
    SO_NODE_CONSTRUCTOR(MaterialSpecular);
    isBuiltIn = TRUE;

    SO_NODE_ADD_FIELD(reflectivity, (0.95) ); // 1 may give infinite reflections

    SO_NODE_DEFINE_ENUM_VALUE(Distribution, pillbox);
    SO_NODE_DEFINE_ENUM_VALUE(Distribution, Gaussian);
    SO_NODE_SET_SF_ENUM_TYPE(distribution, Distribution);
    SO_NODE_ADD_FIELD(distribution, (Gaussian) );

    SO_NODE_ADD_FIELD(slope, (0.002) ); // in radians

    // Invalid coefficients are rejected, never silently clamped.
}

MaterialSpecular::~MaterialSpecular() = default;

std::unique_ptr<const OpticalMaterial> MaterialSpecular::prepareMaterial() const
{
    return std::make_unique<SpecularOpticalMaterial>(reflectivity.getValue(), distribution.getValue(), slope.getValue());
}
