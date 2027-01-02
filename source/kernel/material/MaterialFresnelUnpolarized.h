#pragma once

#include "kernel/material/MaterialRT.h"


class TONATIUH_KERNEL MaterialFresnelUnpolarized: public MaterialRT
{
    SO_NODE_HEADER(MaterialFresnelUnpolarized);

public:
    enum Distribution {
        pillbox,
        Gaussian
    };

    static void initClass();
    MaterialFresnelUnpolarized();

    SoSFDouble nFront;
    SoSFDouble nBack;

    SoSFEnum distribution;
    SoSFDouble slope;


    std::unique_ptr<const OpticalMaterial> prepareMaterial() const override;

    NAME_ICON_FUNCTIONS("Fresnel (unpolarized)", ":/material/MaterialFresnel.png")

protected:
    ~MaterialFresnelUnpolarized() {}
};

