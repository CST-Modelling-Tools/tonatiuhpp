#pragma once

#include "kernel/material/MaterialRT.h"


class TONATIUH_KERNEL MaterialVirtual: public MaterialRT
{
	SO_NODE_HEADER(MaterialVirtual);

public:
    static void initClass();
    MaterialVirtual();


    std::unique_ptr<const OpticalMaterial> prepareMaterial() const override;

    NAME_ICON_FUNCTIONS("Virtual", ":/material/MaterialVirtual.png")

protected:
    ~MaterialVirtual() {}
};
