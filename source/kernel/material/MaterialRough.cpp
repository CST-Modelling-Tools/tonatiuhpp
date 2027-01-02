#include "MaterialRough.h"

SO_NODE_SOURCE(MaterialRough)

void MaterialRough::initClass()
{
     SO_NODE_INIT_CLASS(MaterialRough, MaterialRT, "MaterialRT");
}

MaterialRough::MaterialRough()
{
    SO_NODE_CONSTRUCTOR(MaterialRough);
    isBuiltIn = TRUE;

    SO_NODE_ADD_FIELD(diffuse, (1.) );
    SO_NODE_ADD_FIELD(specular, (0.) );
    SO_NODE_DEFINE_ENUM_VALUE(Distribution, Beckmann);
    SO_NODE_DEFINE_ENUM_VALUE(Distribution, Trowbridge);
    SO_NODE_SET_SF_ENUM_TYPE(distribution, Distribution);
    SO_NODE_ADD_FIELD(distribution, (Beckmann) );
    SO_NODE_ADD_FIELD(roughness, (0.) );

}

std::unique_ptr<const OpticalMaterial> MaterialRough::prepareMaterial() const
{
    return std::make_unique<RoughOpticalMaterial>(specular.getValue(), diffuse.getValue(), distribution.getValue(), roughness.getValue());
}
