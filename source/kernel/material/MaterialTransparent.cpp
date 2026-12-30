#include "MaterialTransparent.h"

SO_NODE_SOURCE(MaterialTransparent)

void MaterialTransparent::initClass()
{
     SO_NODE_INIT_CLASS(MaterialTransparent, MaterialRT, "MaterialRT");
}

MaterialTransparent::MaterialTransparent()
{
    SO_NODE_CONSTRUCTOR(MaterialTransparent);
    isBuiltIn = TRUE;
}

std::unique_ptr<const OpticalMaterial> MaterialTransparent::prepareMaterial() const
{
    return std::make_unique<PassThroughMaterial>();
}
