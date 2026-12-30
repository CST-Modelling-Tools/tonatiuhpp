#include "MaterialAbsorber.h"

SO_NODE_SOURCE(MaterialAbsorber)

void MaterialAbsorber::initClass()
{
     SO_NODE_INIT_CLASS(MaterialAbsorber, MaterialRT, "MaterialRT");
}

MaterialAbsorber::MaterialAbsorber()
{
    SO_NODE_CONSTRUCTOR(MaterialAbsorber);
    isBuiltIn = TRUE;
}

std::unique_ptr<const OpticalMaterial> MaterialAbsorber::prepareMaterial() const
{
    return std::make_unique<AbsorbingMaterial>();
}
