#pragma once

#include "kernel/sun/SunShape.h"


class SunGaussian: public SunShape
{
    SO_NODE_HEADER(SunGaussian);

public:
    static void initClass();
    SunGaussian();
    SoNode* copy(SbBool copyConnections) const;

    vec3d generateRay(Random& rand) const;
    double getThetaMax() const;
    double shape(double theta) const;
    std::unique_ptr<const SolarDistribution> prepareDistribution() const override;

    SoSFDouble sigma;

    NAME_ICON_FUNCTIONS("Gaussian", ":/SunGaussian.png")

protected:
    ~SunGaussian();

    void updateSigma();
    GaussianDistribution m_distribution;

    SoNodeSensor* m_sensor;
    static void onSensor(void* data, SoSensor*);
};


class SunGaussianFactory:
    public QObject, public SunFactoryT<SunGaussian>
{
    Q_OBJECT
    Q_INTERFACES(SunFactory)
    Q_PLUGIN_METADATA(IID "tonatiuh.SunFactory" FILE "../../tonatiuhpp-headless-plugin.json")
};
