#include "AirMirval.h"

SO_NODE_SOURCE(AirMirval)


void AirMirval::initClass()
{
    SO_NODE_INIT_CLASS(AirMirval, AirTransmission, "Air");
}

AirMirval::AirMirval()
{
    SO_NODE_CONSTRUCTOR(AirMirval);
}

double AirMirval::transmission(double distance) const
{
    return MirvalTransmission().transmission(distance);
}

std::unique_ptr<const AtmosphericTransmission> AirMirval::prepareTransmission() const
{
    return std::make_unique<MirvalTransmission>();
}
