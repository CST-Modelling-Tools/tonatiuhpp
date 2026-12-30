#include "RayTracer.h"
#include "libraries/simulation/ScientificRayTracer.h"
#include "kernel/run/SceneBvh.h"
#include "kernel/run/SurfacePowerTally.h"
#include "kernel/photons/PhotonsBuffer.h"
#include <QMutexLocker>
#include <utility>

namespace
{
struct LegacyHitSink
{
    const SceneBvh& scene;
    InstanceNode* sun;
    const RayTracer::HitCallback& hit;
    void operator()(const ScientificRayHit& value) const
    {
        hit(RayTracerHit{value.position, scene.instanceFor(value.surface, sun), value.isFront});
    }
};

struct LegacyHistorySink
{
    const SceneBvh& scene;
    InstanceNode* sun;
    const RayTracer::HistoryCallback& history;
    void operator()(const ScientificRayHistory& value) const
    {
        RayTracerHistory result;
        result.rayIndex = value.rayIndex;
        result.sunOrigin = value.sunOrigin;
        result.sunDirection = value.sunDirection;
        result.termination = value.termination;
        result.terminalOrigin = value.terminalOrigin;
        result.terminalDirection = value.terminalDirection;
        result.terminalDistance = value.terminalDistance;
        result.steps.reserve(value.steps.size());
        for (const ScientificRayHistoryStep& step : value.steps) {
            result.steps.push_back(RayTracerHistoryStep{
                step.position, step.incomingOrigin, step.incomingDirection,
                step.outgoingOrigin, step.outgoingDirection,
                scene.instanceFor(step.surface, sun), step.isFront, step.continued
            });
        }
        history(result);
    }
};

struct LegacyPhotonSink
{
    const SceneBvh& scene;
    InstanceNode* sun;
    PhotonsBuffer& buffer;
    QMutex& mutex;
    bool operator()(const std::vector<ScientificPhoton>& photons) const
    {
        // Chunk-sized conversion only; retain existing photon file and
        // in-memory identities, including the sun and null termination.
        std::vector<Photon> converted;
        converted.reserve(photons.size());
        for (const ScientificPhoton& photon : photons) {
            converted.emplace_back(photon.id, photon.pos,
                scene.instanceFor(photon.surface, sun), photon.isFront, photon.isAbsorbed);
        }
        QMutexLocker lock(&mutex);
        return buffer.addPhotons(converted);
    }
};

struct LegacyInteractionSink
{
    const SceneBvh& scene;
    SurfacePowerTally& tally;
    void operator()(OccurrenceId id, bool isFront, MaterialInteraction event) const
    {
        tally.record(scene.instanceFor(id), isFront, event);
    }
};
}

RayTracer::RayTracer(const SceneBvh& sceneBvh,
    InstanceNode* instanceSun,
    const PreparedSunAperture& sunAperture,
    const Transform& sunTransform,
    const SolarDistribution* sunShape,
    const AtmosphericTransmission* air,
    Random* rand,
    PhotonsBuffer* photonBuffer,
    QMutex* mutexPhotons,
    QVector<InstanceNode*> exportSuraceList,
    std::atomic_bool* exportFailed,
    HitCallback hitCallback,
    HistoryCallback historyCallback,
    std::uint64_t firstRayIndex,
    SurfacePowerTally* surfacePowerTally
):
    m_sceneBvh(sceneBvh),
    m_instanceSun(instanceSun),
    m_sunAperture(sunAperture),
    m_sunShape(sunShape),
    m_sunTransform(sunTransform),
    m_air(air),
    m_rand(rand),
    m_photonBuffer(photonBuffer),
    m_mutexPhotonsBuffer(mutexPhotons),
    m_exportFailed(exportFailed),
    m_hitCallback(hitCallback),
    m_historyCallback(historyCallback),
    m_firstRayIndex(firstRayIndex),
    m_exportSurfaceList(exportSuraceList),
    m_surfacePowerTally(surfacePowerTally)
{

}

void RayTracer::operator()(ulong nRays)
{
    m_energyBudget = {};
    ScientificRayTracer::HitCallback hit;
    ScientificRayTracer::HistoryCallback history;
    ScientificRayTracer::PhotonSink photons;
    ScientificRayTracer::InteractionCallback interaction;
    if (m_hitCallback)
        hit = LegacyHitSink{m_sceneBvh, m_instanceSun, m_hitCallback};
    if (m_historyCallback)
        history = LegacyHistorySink{m_sceneBvh, m_instanceSun, m_historyCallback};
    if (m_photonBuffer && m_mutexPhotonsBuffer)
        photons = LegacyPhotonSink{m_sceneBvh, m_instanceSun, *m_photonBuffer, *m_mutexPhotonsBuffer};
    if (m_surfacePowerTally)
        interaction = LegacyInteractionSink{m_sceneBvh, *m_surfacePowerTally};

    QVector<OccurrenceId> exportIds;
    exportIds.reserve(m_exportSurfaceList.size());
    for (const InstanceNode* surface : m_exportSurfaceList)
        exportIds.append(m_sceneBvh.idFor(surface, m_instanceSun));

    ScientificRayTracer tracer(m_sceneBvh.preparedScene(),
        m_instanceSun ? SunOccurrence : NoOccurrence,
        m_sunAperture, m_sunTransform, m_sunShape, m_air, m_rand,
        std::move(photons), std::move(exportIds), m_exportFailed,
        std::move(hit), std::move(history), m_firstRayIndex, std::move(interaction));
    tracer(nRays);
    m_energyBudget = tracer.energyBudget();
}
