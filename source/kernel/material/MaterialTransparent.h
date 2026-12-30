#pragma once

#include "kernel/material/MaterialRT.h"


class TONATIUH_KERNEL MaterialTransparent: public MaterialRT
{
    SO_NODE_HEADER(MaterialTransparent);

public:
    static void initClass();
    MaterialTransparent();


    std::unique_ptr<const OpticalMaterial> prepareMaterial() const override;

    NAME_ICON_FUNCTIONS("Transparent", ":/material/MaterialTransparent.png")

protected:
    ~MaterialTransparent() {}
};
