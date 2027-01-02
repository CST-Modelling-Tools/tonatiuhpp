#include "MaterialVirtual.h"

SO_NODE_SOURCE(MaterialVirtual)

void MaterialVirtual::initClass()
{
     SO_NODE_INIT_CLASS(MaterialVirtual, MaterialRT, "MaterialRT");
}

MaterialVirtual::MaterialVirtual()
{
    SO_NODE_CONSTRUCTOR(MaterialVirtual);
    isBuiltIn = TRUE;
}

std::unique_ptr<const OpticalMaterial> MaterialVirtual::prepareMaterial() const
{
    return std::make_unique<PassThroughMaterial>();
}
