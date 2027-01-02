#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <vector>
#include <QPair>
#include <QVector>
#include "libraries/simulation/PreparedScene.h"
#include "libraries/simulation/RayEnergyBudget.h"
#include "libraries/simulation/RayHistoryTermination.h"
#include "libraries/optics/MaterialInteraction.h"

class Random;
class PreparedSunAperture;
class SolarDistribution;
class AtmosphericTransmission;

struct TONATIUH_LIBRARIES ScientificRayHit
{
    vec3d position;
    OccurrenceId surface = NoOccurrence;
    bool isFront = false;
};

// Optional ordered-ray observation data. Each entry describes one launched ray, including
// misses, sequential interactions and the way propagation ended.
// This is not the photon output/file format.
struct TONATIUH_LIBRARIES ScientificRayHistoryStep
{
    vec3d position;
    vec3d incomingOrigin;
    vec3d incomingDirection;
    vec3d outgoingOrigin;
    vec3d outgoingDirection;
    OccurrenceId surface = NoOccurrence;
    bool isFront = false;
    bool continued = false;
};

struct TONATIUH_LIBRARIES ScientificRayHistory
{
    std::uint64_t rayIndex = 0;
    vec3d sunOrigin;
    vec3d sunDirection;
    std::vector<ScientificRayHistoryStep> steps;
    RayHistoryTermination termination = RayHistoryTermination::Escaped;
    vec3d terminalOrigin;
    vec3d terminalDirection;
    double terminalDistance = 0.;
};

// Existing photon path fields, using a scene-local occurrence ID. A sink
// receives a complete chunk; exporting and persistence belong to adapters.
struct ScientificPhoton
{
    int id;
    vec3d pos;
    OccurrenceId surface;
    bool isFront;
    bool isAbsorbed = false;
};

class TONATIUH_LIBRARIES ScientificRayTracer
{
public:
    using HitCallback = std::function<void(const ScientificRayHit&)>;
    using HistoryCallback = std::function<void(const ScientificRayHistory&)>;
    using PhotonSink = std::function<bool(const std::vector<ScientificPhoton>&)>;
    using InteractionCallback = std::function<void(OccurrenceId, bool, MaterialInteraction)>;

    ScientificRayTracer(const PreparedScene& scene,
                        OccurrenceId sunOccurrence,
                        const PreparedSunAperture& sunAperture,
                        const Transform& sunTransform,
                        const SolarDistribution* sunShape,
                        const AtmosphericTransmission* air,
                        Random* rand,
                        PhotonSink photonSink = {},
                        QVector<OccurrenceId> exportSurfaceList = {},
                        std::atomic_bool* exportFailed = nullptr,
                        HitCallback hitCallback = {},
                        HistoryCallback historyCallback = {},
                        std::uint64_t firstRayIndex = 0,
                        InteractionCallback interactionCallback = {});

    void operator()(ulong nRays);
    RayEnergyBudget energyBudget() const { return m_energyBudget; }

private:
    template<bool CaptureHistory, bool CaptureSurfacePower>
    void traceRays(ulong nRays);
    bool NewPrimitiveRay(Ray* ray, Random& rand);
    const PreparedScene& m_sceneBvh;
    OccurrenceId m_sunOccurrence;
    const PreparedSunAperture& m_sunAperture;
    const SolarDistribution* m_sunShape;
    Transform m_sunTransform;
    const AtmosphericTransmission* m_air;
    Random* m_rand;
    PhotonSink m_photonSink;
    std::atomic_bool* m_exportFailed;
    HitCallback m_hitCallback;
    HistoryCallback m_historyCallback;
    std::uint64_t m_firstRayIndex;
    QVector<OccurrenceId> m_exportSurfaceList;
    const std::vector<QPair<int, int>>& m_sunCells;
    RayEnergyBudget m_energyBudget;
    InteractionCallback m_interactionCallback;
};
