#pragma once

#include "kernel/material/MaterialRT.h"


class TONATIUH_KERNEL MaterialAbsorber: public MaterialRT
{
    SO_NODE_HEADER(MaterialAbsorber);

public:
    static void initClass();
    MaterialAbsorber();


    std::unique_ptr<const OpticalMaterial> prepareMaterial() const override;

    NAME_ICON_FUNCTIONS("Absorber", ":/material/MaterialAbsorber.png")

protected:
    ~MaterialAbsorber() {}
};
