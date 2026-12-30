#pragma once

#include "kernel/sun/SunShape.h"


class SunBuie: public SunShape
{
    SO_NODE_HEADER(SunBuie);

public:
    static void initClass();
    SunBuie();
    SoNode* copy(SbBool copyConnections) const;

    vec3d generateRay(Random& rand) const;
    double getThetaMax() const;
    double shape(double theta) const;
    std::unique_ptr<const SolarDistribution> prepareDistribution() const override;

    SoSFDouble csr;

    NAME_ICON_FUNCTIONS("Buie", ":/SunBuie.png")

protected:
     ~SunBuie();

     void updateState(double csrValue);
     BuieDistribution m_distribution;

     static const double s_csrMin;
     static const double s_csrMax;

     SoNodeSensor* m_sensor;
     static void onSensor(void* data, SoSensor*);
};


class SunBuieFactory:
    public QObject, public SunFactoryT<SunBuie>
{
    Q_OBJECT
    Q_INTERFACES(SunFactory)
    Q_PLUGIN_METADATA(IID "tonatiuh.SunFactory" FILE "../../tonatiuhpp-headless-plugin.json")
};
