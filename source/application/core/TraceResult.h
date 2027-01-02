#pragma once
#include <vector>
#include <QString>
#include <QtGlobal>
#include "libraries/simulation/RayEnergyBudget.h"
#include "libraries/simulation/SurfacePowerCounts.h"

struct IntegratedSurfacePower
{
    double incident = 0.;
    double absorbed = 0.;
    double reflected = 0.;
    double transmitted = 0.;
};

struct SurfacePowerResult
{
    QString surfaceUrl;
    bool isFront;
    SurfacePowerCounts counts;
};

struct RayTraceExecutorResult
{
    QString photonExportPath; // native File export destination after successful finalization
    QString scientificBackend; // empty for legacy compatibility output
    double elapsedSeconds = 0.;
    double raysPerSecond = 0.;
    double sunApertureArea = 0.;
    double irradiance = 0.;
    double powerPerRay = 0.;
    ulong raysTraced = 0;
    int workerCount = 1;
    ulong chunkSize = 0;
    qulonglong chunkCount = 0;
    bool exportFailed = false;
    RayEnergyBudget energyBudget;
    // Published only after successful completion of the whole session.
    std::vector<SurfacePowerResult> surfacePower;
    IntegratedSurfacePower powerWatts(const SurfacePowerCounts& counts) const
    {
        return {counts.incident() * powerPerRay, counts.absorbed * powerPerRay,
                counts.reflected * powerPerRay, counts.transmitted * powerPerRay};
    }
    double inputPowerWatts() const { return sunApertureArea * irradiance; }
};
