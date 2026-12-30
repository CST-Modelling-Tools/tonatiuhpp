#pragma once

#include "kernel/material/MaterialRT.h"


class TONATIUH_KERNEL MaterialRough: public MaterialRT
{
    SO_NODE_HEADER(MaterialRough);

public:
    enum Distribution {
        Beckmann, // Beckmann–Spizzichino, similar to Gaussian
        Trowbridge // Trowbridge–Reitz, similar to Lorentzian
    };

    static void initClass();
    MaterialRough();


    SoSFDouble diffuse;
    SoSFDouble specular;
    SoSFEnum distribution;
    SoSFDouble roughness;

    std::unique_ptr<const OpticalMaterial> prepareMaterial() const override;

    NAME_ICON_FUNCTIONS("Rough", ":/material/MaterialRough.png")

protected:
    ~MaterialRough() {}
};

