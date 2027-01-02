#include "MaterialFresnelUnpolarized.h"

SO_NODE_SOURCE(MaterialFresnelUnpolarized)

void MaterialFresnelUnpolarized::initClass()
{
     SO_NODE_INIT_CLASS(MaterialFresnelUnpolarized, MaterialRT, "MaterialRT");
}

MaterialFresnelUnpolarized::MaterialFresnelUnpolarized()
{
    SO_NODE_CONSTRUCTOR(MaterialFresnelUnpolarized);
//    isBuiltIn = TRUE;
    SO_NODE_ADD_FIELD( nFront, (1.) );// air
    SO_NODE_ADD_FIELD( nBack, (1.5) );// glass

    SO_NODE_DEFINE_ENUM_VALUE(Distribution, pillbox);
    SO_NODE_DEFINE_ENUM_VALUE(Distribution, Gaussian);
    SO_NODE_SET_SF_ENUM_TYPE(distribution, Distribution);
    SO_NODE_ADD_FIELD(distribution, (Gaussian) );

    SO_NODE_ADD_FIELD(slope, (0.002) ); // in radians
}

std::unique_ptr<const OpticalMaterial> MaterialFresnelUnpolarized::prepareMaterial() const
{
    return std::make_unique<FresnelOpticalMaterial>(nFront.getValue(), nBack.getValue(), distribution.getValue(), slope.getValue());
}
