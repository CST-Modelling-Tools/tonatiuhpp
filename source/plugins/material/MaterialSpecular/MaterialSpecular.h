#pragma once

#include "kernel/material/MaterialRT.h"


class MaterialSpecular: public MaterialRT
{
    SO_NODE_HEADER(MaterialSpecular);

public:
    enum Distribution {
        pillbox,
        Gaussian
    };

    static void initClass();
    MaterialSpecular();


    SoSFDouble reflectivity;
    SoSFEnum distribution;
    SoSFDouble slope;

    std::unique_ptr<const OpticalMaterial> prepareMaterial() const override;

    NAME_ICON_FUNCTIONS("Specular", ":/MaterialSpecular.png")

protected:
    ~MaterialSpecular();

};


class MaterialSpecularFactory:
    public QObject, public MaterialFactoryT<MaterialSpecular>
{
    Q_OBJECT
    Q_INTERFACES(MaterialFactory)
    Q_PLUGIN_METADATA(IID "tonatiuh.MaterialFactory" FILE "../../tonatiuhpp-headless-plugin.json")
};
