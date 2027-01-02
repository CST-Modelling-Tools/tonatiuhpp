#include "ScientificRayTracer.h"
#include <type_traits>
#include <stdexcept>
#include <utility>
#include "libraries/random/Random.h"
#include "libraries/random/RussianRoulette.h"
#include "libraries/math/3D/Ray.h"
#include "libraries/sun/PreparedSunAperture.h"
#include "libraries/optics/OpticalMaterial.h"
#include "libraries/optics/SolarDistribution.h"
#include "libraries/optics/AtmosphericTransmission.h"

namespace
{
// The no-history state is empty; only history-enabled tracing stores diagnostics.
struct NoRayHistoryState {};

struct CapturedRayHistoryState
{
    ScientificRayHistory history;
    bool airAbsorbed = false;
    double airDistance = 0.;
};

void beginHistory(ScientificRayHistory& history, std::uint64_t firstRayIndex,
                  ulong index, const Ray& ray)
{
    history.rayIndex = firstRayIndex + static_cast<std::uint64_t>(index);
    history.sunOrigin = ray.origin;
    history.sunDirection = ray.direction();
}

void reflectedHistory(ScientificRayHistory& history, const Ray& ray,
                      const Ray& outgoing, OccurrenceId surface, bool front)
{
    history.steps.push_back(ScientificRayHistoryStep{
        ray.point(ray.tMax), ray.origin, ray.direction(),
        outgoing.origin, outgoing.direction(), surface, front, true
    });
}

void endHistory(ScientificRayHistory& history, const Ray& ray,
                OccurrenceId surface, bool front,
                bool airAbsorbed, double airDistance,
                const ScientificRayTracer::HistoryCallback& callback)
{
    const bool surfaceTerminated =
        !airAbsorbed && surface && ray.tMax != gcf::infinity;
    if (surfaceTerminated) {
        history.steps.push_back(ScientificRayHistoryStep{
            ray.point(ray.tMax), ray.origin, ray.direction(),
            vec3d(), vec3d(), surface, front, false
        });
    }
    history.termination = airAbsorbed ? RayHistoryTermination::Air
        : surfaceTerminated ? RayHistoryTermination::Surface
        : RayHistoryTermination::Escaped;
    history.terminalOrigin = ray.origin;
    history.terminalDirection = ray.direction();
    // In the air-loss branch tMax is reset to the infinity sentinel
    // after transmission. Preserve the actual sampled segment distance.
    history.terminalDistance = airAbsorbed ? airDistance : ray.tMax;
    callback(history);
}
} // namespace

ScientificRayTracer::ScientificRayTracer(const PreparedScene& sceneBvh,
    OccurrenceId sunOccurrence,
    const PreparedSunAperture& sunAperture,
    const Transform& sunTransform,
    const SolarDistribution* sunShape,
    const AtmosphericTransmission* air,
    Random* rand,
    PhotonSink photonSink,
    QVector<OccurrenceId> exportSurfaceList,
    std::atomic_bool* exportFailed,
    HitCallback hitCallback,
    HistoryCallback historyCallback,
    std::uint64_t firstRayIndex,
    InteractionCallback interactionCallback
):
    m_sceneBvh(sceneBvh),
    m_sunOccurrence(sunOccurrence),
    m_sunAperture(sunAperture),
    m_sunShape(sunShape),
    m_sunTransform(sunTransform),
    m_air(air),
    m_rand(rand),
    m_photonSink(std::move(photonSink)),
    m_exportFailed(exportFailed),
    m_hitCallback(hitCallback),
    m_historyCallback(historyCallback),
    m_firstRayIndex(firstRayIndex),
    m_exportSurfaceList(std::move(exportSurfaceList)),
    m_sunCells(sunAperture.getCells()),
    m_interactionCallback(std::move(interactionCallback))
{

}

// Select history policy once per tracing task, not once per ray.
// Both specializations share the single propagation implementation below.
void ScientificRayTracer::operator()(ulong nRays)
{
    m_energyBudget = {};
    if (m_historyCallback) {
        if (m_interactionCallback)
            traceRays<true, true>(nRays);
        else
            traceRays<true, false>(nRays);
    } else if (m_interactionCallback) {
        traceRays<false, true>(nRays);
    } else {
        traceRays<false, false>(nRays);
    }
}

template<bool CaptureHistory, bool CaptureSurfacePower>
void ScientificRayTracer::traceRays(ulong nRays)
{
    if (m_sunCells.empty()) return;
    if (m_exportFailed && m_exportFailed->load())
        return;

    Random& rand = *m_rand;

    // The inactive specialization contains no history callback checks or
    // per-ray geometry-history state; both modes share physical propagation.
    using HistoryState = std::conditional_t<CaptureHistory,
        CapturedRayHistoryState, NoRayHistoryState>;

    // Both modes now use the same ray launch, intersection, air-transmission,
    // reflection and termination loop. Photon capture is observation only.
    const bool recordPhotons = static_cast<bool>(m_photonSink);
    const bool bExportAll = recordPhotons && m_exportSurfaceList.empty();
    const bool bExportLight = recordPhotons
        && (bExportAll || m_exportSurfaceList.contains(m_sunOccurrence));

    std::vector<ScientificPhoton> photons;
    if (recordPhotons)
        photons.reserve(2*nRays);

    for (ulong n = 0; n < nRays; ++n) {
        if (m_exportFailed && m_exportFailed->load())
            return;

        Ray ray;
        NewPrimitiveRay(&ray, rand);
        ++m_energyBudget.launched;
        HistoryState historyState;
        if constexpr (CaptureHistory)
            beginHistory(historyState.history, m_firstRayIndex, n, ray);
        bool isFront = true;
        int rayLength = 0;
        OccurrenceId intersectedSurface = recordPhotons ? m_sunOccurrence : NoOccurrence;

        if (bExportLight)
            photons.push_back(ScientificPhoton{rayLength, ray.origin, m_sunOccurrence, isFront});

        bool isReflected = true;
        bool airAbsorbed = false;
        while (isReflected) {
            if (rayLength >= 1'000'000)
                throw std::runtime_error(
                    "Scientific integrity failure: ray exceeded one million interactions.");
            Ray rayReflected;
            isFront = false;
            intersectedSurface = NoOccurrence;
            PreparedIntersection hit;
            const bool hasHit = m_sceneBvh.findNearestHit(ray, hit);
            if (hasHit) {
                ray.tMax = hit.distance;
                isFront = hit.geometry.isFront;
                intersectedSurface = hit.occurrence;
            }

            // One validated atmospheric survival decision per eligible segment.
            // The direct solar leg is intentionally outside this contract.
            // Ground-level input DNI is assigned at the first optical surface;
            // do not apply atmosphere to the initial sun-to-surface leg.
            // Only finite post-first-hit paths between optical surfaces are
            // attenuated. A missed surface has no finite segment length: do
            // not evaluate a distance polynomial at infinity.
            if (m_air && rayLength > 0 && hasHit &&
                RussianRoulette::sample(rand, m_air->transmission(ray.tMax))
                    == RussianRoulette::Outcome::Absorbed) {
                airAbsorbed = true;
                if constexpr (CaptureHistory) {
                    historyState.airAbsorbed = true;
                    historyState.airDistance = ray.tMax;
                }
                // The recording path's terminal photon ID includes this air
                // interaction; the unrecorded path does not expose that ID.
                if (recordPhotons)
                    ++rayLength;
                intersectedSurface = NoOccurrence;
                ray.tMax = gcf::infinity;
                break;
            }

            if (!hasHit)
                break;
            const MaterialInteraction event =
                hit.preparedMaterial->interact(ray,
                    {hit.geometry.point, hit.geometry.dpdu, hit.geometry.dpdv, hit.geometry.normal},
                    rand, rayReflected);
            if constexpr (CaptureSurfacePower)
                m_interactionCallback(intersectedSurface, isFront, event);
            isReflected = event != MaterialInteraction::Absorbed;
            if (!isReflected)
                break;

            if constexpr (CaptureHistory)
                reflectedHistory(historyState.history, ray, rayReflected, intersectedSurface, isFront);
            if (m_hitCallback && intersectedSurface)
                m_hitCallback(ScientificRayHit{ray.point(ray.tMax), intersectedSurface, isFront});
            ++rayLength;
            if (recordPhotons && (bExportAll || m_exportSurfaceList.contains(intersectedSurface)))
                photons.push_back(ScientificPhoton{rayLength, ray.point(ray.tMax), intersectedSurface, isFront, true});
            ray = rayReflected;
        }

        // Record one outcome for every physically completed propagation,
        // regardless of photon export and without extra random draws.
        m_energyBudget.record(airAbsorbed ? RayTerminalOutcome::Air
            : (intersectedSurface && ray.tMax != gcf::infinity)
                ? RayTerminalOutcome::SurfaceAbsorbed
                : RayTerminalOutcome::Escaped);

        // Preserve the M2.1-observed callback contract. The no-recording
        // terminal hit precedes history; recording emits history first, then
        // its legacy export-filtered terminal hit. Neither alters propagation.
        if (!recordPhotons) {
            if (m_hitCallback && intersectedSurface && ray.tMax != gcf::infinity)
                m_hitCallback(ScientificRayHit{ray.point(ray.tMax), intersectedSurface, isFront});
            if constexpr (CaptureHistory)
                endHistory(historyState.history, ray, intersectedSurface, isFront,
                           historyState.airAbsorbed, historyState.airDistance, m_historyCallback);
            continue;
        }

        // Observe the physical terminal state before export-only tMax changes.
        if constexpr (CaptureHistory)
            endHistory(historyState.history, ray, intersectedSurface, isFront,
                       historyState.airAbsorbed, historyState.airDistance, m_historyCallback);

        // Retain the historical photon-selection and local path-ID policy.
        if (rayLength == 0 && ray.tMax == gcf::infinity)
            continue;
        if (!bExportAll && !m_exportSurfaceList.contains(intersectedSurface))
            continue;
        if (ray.tMax == gcf::infinity) {
            ray.tMax = 1.;
            isFront = false;
        }
        if (m_hitCallback && intersectedSurface)
            m_hitCallback(ScientificRayHit{ray.point(ray.tMax), intersectedSurface, isFront});
        photons.push_back(ScientificPhoton{++rayLength, ray.point(ray.tMax), intersectedSurface, isFront});
    }

    if (recordPhotons) {
        const bool photonsSaved = m_photonSink(photons);
        if (!photonsSaved && m_exportFailed)
            m_exportFailed->store(true);
    }
}

bool ScientificRayTracer::NewPrimitiveRay(Ray* ray, Random& rand)
{
    int index = int(rand.RandomDouble()*m_sunCells.size());
    QPair<int, int> cell = m_sunCells[index];

    vec3d origin = m_sunAperture.Sample(rand.RandomDouble(), rand.RandomDouble(), cell.first, cell.second);
    vec3d direction = m_sunShape->generateRay(rand);
    *ray = m_sunTransform(Ray(origin, direction));
    return true;
}
