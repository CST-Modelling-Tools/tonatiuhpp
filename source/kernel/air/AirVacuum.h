#pragma once

#include "kernel/air/AirTransmission.h"


class TONATIUH_KERNEL AirVacuum: public AirTransmission
{
    SO_NODE_HEADER(AirVacuum);

public:
    static void initClass();
    AirVacuum();

    double transmission(double distance) const {return VacuumTransmission().transmission(distance);}
    std::unique_ptr<const AtmosphericTransmission> prepareTransmission() const override;

    NAME_ICON_FUNCTIONS("Vacuum", ":/air/AirAbstract.png")
};


