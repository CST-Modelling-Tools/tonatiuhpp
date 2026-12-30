#pragma once

#include <memory>
#include <QStringList>
#include "libraries/sun/PreparedSunAperture.h"
#include "libraries/optics/SolarDistribution.h"
#include "libraries/optics/AtmosphericTransmission.h"

// Values needed to size the solar aperture and locate the launch plane.
// Uses the same analytical bounds and margin as the historical SunKit.
struct TONATIUH_LIBRARIES SolarApertureSizing
{
    double xMin, xMax, yMin, yMax, delta, back;
    static SolarApertureSizing calculate(const Box3D& bounds,
                                          const Transform& worldToSun,
                                          double thetaMax);
};

// Scientific world input, independent of graphical nodes and display state.
// A null atmosphere denotes vacuum (no random draw during propagation).
struct ScientificWorld
{
    Transform worldToSun = Transform::Identity;
    double irradiance = 1000.;
    bool trackable = true;
    QStringList disabledPaths;
    std::shared_ptr<const SolarDistribution> solar;
    std::shared_ptr<const AtmosphericTransmission> air;
};

struct PreparedIllumination
{
    PreparedSunAperture aperture;
    Transform launchTransform;
    double irradiance = 0.;
    std::shared_ptr<const SolarDistribution> solar;
    std::shared_ptr<const AtmosphericTransmission> air;
};
