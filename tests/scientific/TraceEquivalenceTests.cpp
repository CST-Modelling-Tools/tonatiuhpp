#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QMutex>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <iostream>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QStringList>

#include <Inventor/SoDB.h>
#include <Inventor/sensors/SoSensorManager.h>
#include <Inventor/sensors/SoOneShotSensor.h>
#include <Inventor/sensors/SoIdleSensor.h>
#include <Inventor/actions/SoGetBoundingBoxAction.h>
#include <Inventor/nodes/SoGroup.h>
#include <Inventor/nodes/SoMaterial.h>
#include <Inventor/nodes/SoTexture2.h>
#include <Inventor/nodes/SoTransform.h>
#include <QtGlobal>
#include <Inventor/fields/SoSFDouble.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "core/CorePluginRegistry.h"
#include "core/FluxGridComputation.h"
#include "run/FluxAnalysisTsvWriter.h"
#include "headless/HeadlessScriptFluxBackend.h"
#include "kernel/profiles/ProfileBox.h"
#include "kernel/shape/ShapeSphere.h"
#include "NativeTraceSignature.h"
#include "core/RayTraceExecutor.h"
#include "core/SimulationSession.h"
#include "core/GuiTraceSessionExecution.h"
#include "core/SceneInstanceBuilder.h"
#include "core/SceneLoader.h"
#include "core/TonatiuhCore.h"
#include "core/TracePreparation.h"
#include "run/GuiTraceSeed.h"
#include "kernel/air/AirExponential.h"
#include "kernel/air/AirTransmission.h"
#include "kernel/air/AirVacuum.h"
#include "kernel/material/MaterialRT.h"
#include "kernel/material/MaterialFresnelUnpolarized.h"
#include "kernel/shape/DifferentialGeometry.h"
#include "kernel/random/StandardRandom.h"
#include "libraries/math/3D/Ray.h"
#include "kernel/photons/PhotonsAbstract.h"
#include "kernel/photons/PhotonsBuffer.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/run/RayTracer.h"
#include "kernel/run/SceneBvh.h"
#include "kernel/run/SceneLayoutAdapter.h"
#include "kernel/node/TonatiuhFunctions.h"
#include "libraries/project/ScientificProjectReader.h"
#include "libraries/simulation/ScientificRayTracer.h"
#include "kernel/scene/TSceneKit.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/sun/SunAperture.h"
#include "kernel/sun/SunKit.h"
#include "kernel/sun/SunPosition.h"
#include "kernel/sun/SunShape.h"
#include "kernel/trackers/TrackerKit.h"
#include "kernel/trackers/TrackerTarget.h"
#include "libraries/math/3D/Transform.h"

namespace
{
constexpr std::uint64_t kMasterSeed = 123456789ULL;
constexpr int kSunGridDivisions = 200;
constexpr int kAxisBins = 16;
constexpr std::size_t kHistogramSize = 2 * kAxisBins * kAxisBins * kAxisBins;

enum class PreparationPath
{
    GuiBorrowed,
    HeadlessOwned
};

// Characterize the GUI scene-load lifecycle against the legacy and opt-in
// headless policies without altering production optics or random streams.
enum class TrackerScenePreparation
{
    GuiLifecycle,
    AsLoaded,
    HeadlessOptIn
};

enum class ScientificScene
{
    CylinderVacuum,
    FresnelTwoSurfaceVacuum,
    FresnelTwoSurfaceExponentialAir,
    SpecularTwoReflections,
    TrackerOneAxis
};

// Count uses of the real AirExponential model without changing its physics
// or the random-number stream.
class CountingExponentialAir final : public AirExponential
{
public:
    double transmission(double distance) const override
    {
        m_calls.fetch_add(1, std::memory_order_relaxed);
        return AirExponential::transmission(distance);
    }

    std::unique_ptr<const AtmosphericTransmission> prepareTransmission() const override
    {
        class CountedTransmission final : public AtmosphericTransmission
        {
        public:
            CountedTransmission(double constant, std::atomic<std::uint64_t>& calls):
                m_model(constant), m_calls(calls) {}
            double transmission(double distance) const override
            {
                m_calls.fetch_add(1, std::memory_order_relaxed);
                return m_model.transmission(distance);
            }
        private:
            ExponentialTransmission m_model;
            std::atomic<std::uint64_t>& m_calls;
        };
        return std::make_unique<CountedTransmission>(constant.getValue(), m_calls);
    }

    std::uint64_t calls() const
    {
        return m_calls.load(std::memory_order_relaxed);
    }

private:
    mutable std::atomic<std::uint64_t> m_calls{0};
};

// Exact callback-event multiset. Sorting after a trace removes thread-order
// dependence; raw double bits catch within-bin changes and distinguish -0.
// The comparison is within one platform, not across OS/compiler toolchains.
struct HitEvent
{
    std::string surfaceUrl;
    bool isFront = false;
    std::array<std::uint64_t, 3> positionBits{};

    bool operator==(const HitEvent& other) const
    {
        return std::tie(surfaceUrl, isFront, positionBits)
            == std::tie(other.surfaceUrl, other.isFront, other.positionBits);
    }

    bool operator<(const HitEvent& other) const
    {
        return std::tie(surfaceUrl, isFront, positionBits)
            < std::tie(other.surfaceUrl, other.isFront, other.positionBits);
    }
};

struct ScientificSignature
{
    RayTraceExecutorResult result;
    std::array<std::uint64_t, kHistogramSize> hitBins{};
    std::vector<HitEvent> hitEvents;
    std::uint64_t hitCount = 0;
    std::uint64_t frontHitCount = 0;
    std::uint64_t invalidHitCount = 0;
    std::uint64_t recordedPhotonCount = 0;
    std::uint64_t recordedTwoReflectionReceiverPaths = 0;
    std::string recordedPhotonPreview;
    std::uint64_t airTransmissionCalls = 0;
    std::uint64_t shapeInstanceCount = 0;
};

// Characterize observable propagation decisions without changing RayTracer.
// Histories retain live InstanceNode pointers, so capture surface URLs before
// the LoadedScene goes out of scope. Diagnostic tests use <= one 10k-ray chunk.
struct PropagationObservation
{
    struct CapturedHistory
    {
        RayTracerHistory history;
        std::vector<QString> surfaceUrls;
    };
    struct PhotonPoint
    {
        int id = 0;
        QString surfaceUrl;
        bool isFront = false;
        bool isAbsorbed = false;
    };

    void history(const RayTracerHistory& value)
    {
        CapturedHistory captured;
        captured.history = value;
        for (const RayTracerHistoryStep& step : value.steps)
            captured.surfaceUrls.push_back(step.surface ? step.surface->getURL() : QString());
        std::lock_guard<std::mutex> lock(mutex);
        histories.push_back(std::move(captured));
    }

    std::mutex mutex;
    std::vector<CapturedHistory> histories;
    std::vector<PhotonPoint> photons;
};

// Quantize positions instead of comparing thread-dependent callback ordering.
// The bins intentionally characterize a scene; they are not a flux calculation.
int coordinateBin(double coordinate)
{
    if (coordinate <= -8.)
        return 0;
    if (coordinate >= 8.)
        return kAxisBins - 1;
    return std::clamp(static_cast<int>(std::floor(coordinate + 8.)), 0, kAxisBins - 1);
}

class HitAccumulator
{
public:
    void add(const RayTracerHit& hit)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ++m_signature.hitCount;
        if (hit.isFront)
            ++m_signature.frontHitCount;

        if (!std::isfinite(hit.position.x) || !std::isfinite(hit.position.y)
            || !std::isfinite(hit.position.z)) {
            ++m_signature.invalidHitCount;
            return;
        }

        const int side = hit.isFront ? 1 : 0;
        const std::size_t index = static_cast<std::size_t>(
            ((side * kAxisBins + coordinateBin(hit.position.x)) * kAxisBins
                 + coordinateBin(hit.position.y)) * kAxisBins
                + coordinateBin(hit.position.z));
        ++m_signature.hitBins[index];
        m_signature.hitEvents.push_back(HitEvent{
            hit.surface ? hit.surface->getURL().toStdString() : std::string(),
            hit.isFront,
            {std::bit_cast<std::uint64_t>(hit.position.x),
             std::bit_cast<std::uint64_t>(hit.position.y),
             std::bit_cast<std::uint64_t>(hit.position.z)}
        });
    }

    void copyTo(ScientificSignature* destination) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        destination->hitCount = m_signature.hitCount;
        destination->frontHitCount = m_signature.frontHitCount;
        destination->invalidHitCount = m_signature.invalidHitCount;
        destination->hitBins = m_signature.hitBins;
        destination->hitEvents = m_signature.hitEvents;
        std::sort(destination->hitEvents.begin(), destination->hitEvents.end());
    }

private:
    mutable std::mutex m_mutex;
    ScientificSignature m_signature;
};

QString fixturePath()
{
    return QString::fromUtf8(TONATIUHPP_EQUIVALENCE_SCENE_FILE);
}

QString fixturePath(ScientificScene scene)
{
    switch (scene) {
    case ScientificScene::CylinderVacuum:
        return fixturePath();
    case ScientificScene::FresnelTwoSurfaceVacuum:
    case ScientificScene::FresnelTwoSurfaceExponentialAir:
        return QString::fromUtf8(TONATIUHPP_FRESNEL_SCENE_FILE);
    case ScientificScene::SpecularTwoReflections:
        return QString::fromUtf8(TONATIUHPP_SPECULAR_SCENE_FILE);
    case ScientificScene::TrackerOneAxis:
        return QString::fromUtf8(TONATIUHPP_TRACKER_SCENE_FILE);
    }
    return {};
}

// The canonical full build and incremental subtree insertion must create the
// same occurrence hierarchy, with distinct owners and unchanged Coin identity.
void expectSameInstanceTopology(const InstanceNode* expected, const InstanceNode* actual)
{
    ASSERT_NE(expected, nullptr);
    ASSERT_NE(actual, nullptr);
    EXPECT_EQ(expected->getNode(), actual->getNode());
    EXPECT_EQ(expected->getURL(), actual->getURL());
    ASSERT_EQ(expected->childCount(), actual->childCount());
    for (int row = 0; row < expected->childCount(); ++row) {
        SCOPED_TRACE(row);
        const InstanceNode* expectedChild = expected->childAt(row);
        const InstanceNode* actualChild = actual->childAt(row);
        ASSERT_NE(expectedChild, nullptr);
        ASSERT_NE(actualChild, nullptr);
        EXPECT_EQ(expectedChild->getParent(), expected);
        EXPECT_EQ(actualChild->getParent(), actual);
        expectSameInstanceTopology(expectedChild, actualChild);
    }
}

std::uint64_t hitsOnSurface(const ScientificSignature& signature, const std::string& path)
{
    return static_cast<std::uint64_t>(std::count_if(
        signature.hitEvents.begin(), signature.hitEvents.end(),
        [&path](const HitEvent& event) { return event.surfaceUrl == path; }));
}

std::uint64_t countShapeInstances(const InstanceNode* node)
{
    if (!node)
        return 0;
    std::uint64_t count = dynamic_cast<TShapeKit*>(node->getNode()) ? 1 : 0;
    for (const InstanceNode* child : node->children())
        count += countShapeInstances(child);
    return count;
}

// Exercise the production GUI borrowed-tree preparation without widgets.
// The preparation itself must size the sun from analytical bounds; tests must
// not pre-size it or they could mask a regression in the GUI path.
// This is not an end-to-end MainWindow automation test.
InstanceNode* findInstanceByUrl(InstanceNode* instance, const QString& url)
{
    if (!instance)
        return nullptr;
    if (instance->getURL() == url)
        return instance;
    for (InstanceNode* child : instance->children()) {
        if (InstanceNode* found = findInstanceByUrl(child, url))
            return found;
    }
    return nullptr;
}

bool traceOnce(PreparationPath path, ulong rays, bool recordPhotons,
               ScientificSignature* signature, std::string* errorText,
               ScientificScene scene = ScientificScene::CylinderVacuum,
               std::uint64_t masterSeed = kMasterSeed,
               TrackerScenePreparation trackerPreparation = TrackerScenePreparation::GuiLifecycle,
               const QString& exportSurfaceUrl = QString(),
               PropagationObservation* observation = nullptr)
{
    auto fail = [errorText](const QString& message) {
        if (errorText)
            *errorText = message.toStdString();
        return false;
    };
    if (!signature)
        return fail("Missing result storage.");
    if (recordPhotons && path != PreparationPath::GuiBorrowed)
        return fail("Headless preparation does not currently accept a photon buffer.");
    if (trackerPreparation == TrackerScenePreparation::HeadlessOptIn
        && path != PreparationPath::HeadlessOwned)
        return fail("The headless tracker option requires headless preparation.");

    LoadedScene loaded;
    QString error;
    if (!SceneLoader::readFile(fixturePath(scene), &loaded, &error))
        return fail(error);

    // Native GUI scene updates drive trackers. Characterize the corresponding
    // fully prepared scene here, in both the GUI-style and headless paths.
    // TracePreparation does not currently update trackers automatically.
    if (scene == ScientificScene::TrackerOneAxis
        && trackerPreparation == TrackerScenePreparation::GuiLifecycle) {
        loaded.get()->updateParents();
        loaded.get()->updateTrackers();
    }

    // The multi-surface Fresnel scene continues rays after the first hit,
    // allowing the RayTracer's atmospheric attenuation branch to run.
    CountingExponentialAir* countedAir = nullptr;
    if (scene == ScientificScene::FresnelTwoSurfaceExponentialAir) {
        countedAir = new CountingExponentialAir;
        countedAir->constant.setValue(0.35);
        if (!loaded.get()->setPart("world.air.transmission", countedAir))
            return fail("Cannot set non-vacuum air transmission.");
    }

    SceneInstanceTree topology = SceneInstanceBuilder::build(loaded.get());
    signature->shapeInstanceCount = countShapeInstances(topology.layoutRoot);

    HitAccumulator hits;
    SceneInstanceTree borrowedTree;
    InstanceNode borrowedSun(nullptr);
    std::unique_ptr<PhotonsBuffer> photonBuffer;
    if (recordPhotons)
        photonBuffer = std::make_unique<PhotonsBuffer>(0, 0);

    PreparedTraceContext context;
    if (path == PreparationPath::GuiBorrowed) {
        borrowedTree = SceneInstanceBuilder::build(loaded.get());
        if (!borrowedTree.layoutRoot)
            return fail("GUI-style instance tree has no layout.");

        auto* sun = static_cast<SunKit*>(loaded.get()->getPart("world.sun", false));
        if (!sun)
            return fail("GUI-style scene has no sun.");
        auto* air = static_cast<AirTransmission*>(
            loaded.get()->getPart("world.air.transmission", false));
        GuiTracePreparationInput input;
        input.scene = loaded.get();
        input.layoutRoot = borrowedTree.layoutRoot;
        input.sunInstance = &borrowedSun;
        input.configuration.masterSeed = masterSeed;
        input.photonBuffer = photonBuffer.get();
        if (!exportSurfaceUrl.isEmpty()) {
            InstanceNode* selected = findInstanceByUrl(borrowedTree.layoutRoot, exportSurfaceUrl);
            if (!selected)
                return fail(QString("Unknown test export surface: %1").arg(exportSurfaceUrl));
            input.exportSurfaceList.push_back(selected);
        }
        // Use the real production policy, not a duplicated test-only condition.
        input.tracingAir = TracePreparation::effectiveTracingAir(air);
        input.hitCallback = [&hits](const RayTracerHit& hit) {
            hits.add(hit);
        };
        if (observation) {
            input.historyCallback = [observation](const RayTracerHistory& history) {
                observation->history(history);
            };
        }
        input.configuration.rays = rays;
        input.configuration.sunWidthDivisions = kSunGridDivisions;
        input.configuration.sunHeightDivisions = kSunGridDivisions;
        if (!TracePreparation::prepareGuiTrace(input, &context, &error))
            return fail(error);
    } else {
        HeadlessTracePreparationInput input;
        input.scene = loaded.get();
        input.updateTrackers =
            trackerPreparation == TrackerScenePreparation::HeadlessOptIn;
        input.hitCallback = [&hits](const RayTracerHit& hit) {
            hits.add(hit);
        };
        if (observation) {
            input.historyCallback = [observation](const RayTracerHistory& history) {
                observation->history(history);
            };
        }
        input.configuration.rays = rays;
        input.configuration.masterSeed = masterSeed;
        input.configuration.sunWidthDivisions = kSunGridDivisions;
        input.configuration.sunHeightDivisions = kSunGridDivisions;
        if (!TracePreparation::prepareHeadlessTrace(input, &context, &error))
            return fail(error);
    }

    TracePreparation::initializeResult(context, &signature->result);
    RayTraceExecutor executor;
    RayTraceExecution execution = executor.start(std::move(context));
    if (!execution.started)
        return fail(execution.errorMessage);
    if (!executor.waitForFinished(&execution, &error))
        return fail(error);
    signature->result.energyBudget = execution.energyBudget;
    if (!TracePreparation::finalizeResult(*execution.context(), executor.exportFailed(),
                                          0., &signature->result, &error))
        return fail(error);

    hits.copyTo(signature);
    if (photonBuffer) {
        const std::vector<Photon>& photons = photonBuffer->getPhotons();
        signature->recordedPhotonCount = photons.size();
        if (observation) {
            for (const Photon& photon : photons) {
                observation->photons.push_back(PropagationObservation::PhotonPoint{
                    photon.id,
                    photon.surface ? photon.surface->getURL() : QString(),
                    photon.isFront,
                    photon.isAbsorbed
                });
            }
        }
        if (scene == ScientificScene::SpecularTwoReflections) {
            std::ostringstream preview;
            const std::size_t previewCount = std::min<std::size_t>(photons.size(), 40);
            for (std::size_t n = 0; n < previewCount; ++n) {
                const Photon& photon = photons[n];
                preview << " " << photon.id << ":"
                        << (photon.surface
                            ? photon.surface->getURL().toStdString() : "air");
            }
            signature->recordedPhotonPreview = preview.str();
            // Photon ids restart at zero for each launched ray. A 0,1,2,3
            // run proves a single ray went Sun -> First -> Second -> Receiver,
            // unlike a global hit count that can be lower than rays launched.
            for (std::size_t i = 0; i + 3 < photons.size(); ++i) {
                const Photon& first = photons[i + 1];
                const Photon& second = photons[i + 2];
                const Photon& receiver = photons[i + 3];
                if (photons[i].id == 0
                    && first.id == 1 && first.surface
                    && first.surface->getURL() == QStringLiteral("//Node/First/Shape")
                    && second.id == 2 && second.surface
                    && second.surface->getURL() == QStringLiteral("//Node/Second/Shape")
                    && receiver.id == 3 && receiver.surface
                    && receiver.surface->getURL() == QStringLiteral("//Node/Receiver/Shape")) {
                    ++signature->recordedTwoReflectionReceiverPaths;
                }
            }
        }
    }
    if (countedAir)
        signature->airTransmissionCalls = countedAir->calls();
    return true;
}

void expectEqualScience(const ScientificSignature& expected,
                        const ScientificSignature& actual)
{
    EXPECT_EQ(expected.result.raysTraced, actual.result.raysTraced);
    EXPECT_EQ(expected.result.workerCount, actual.result.workerCount);
    EXPECT_EQ(expected.result.chunkCount, actual.result.chunkCount);
    EXPECT_EQ(expected.result.chunkSize, actual.result.chunkSize);
    EXPECT_DOUBLE_EQ(expected.result.sunApertureArea, actual.result.sunApertureArea);
    EXPECT_DOUBLE_EQ(expected.result.irradiance, actual.result.irradiance);
    EXPECT_DOUBLE_EQ(expected.result.powerPerRay, actual.result.powerPerRay);
    EXPECT_EQ(expected.result.exportFailed, actual.result.exportFailed);
    EXPECT_EQ(expected.result.energyBudget.launched, actual.result.energyBudget.launched);
    EXPECT_EQ(expected.result.energyBudget.surfaceAbsorbed, actual.result.energyBudget.surfaceAbsorbed);
    EXPECT_EQ(expected.result.energyBudget.airAbsorbed, actual.result.energyBudget.airAbsorbed);
    EXPECT_EQ(expected.result.energyBudget.escaped, actual.result.energyBudget.escaped);
    EXPECT_EQ(expected.hitCount, actual.hitCount);
    EXPECT_EQ(expected.frontHitCount, actual.frontHitCount);
    EXPECT_EQ(expected.invalidHitCount, actual.invalidHitCount);
    EXPECT_EQ(expected.shapeInstanceCount, actual.shapeInstanceCount);
    EXPECT_EQ(expected.airTransmissionCalls, actual.airTransmissionCalls);

    std::size_t differentBins = 0;
    for (std::size_t index = 0; index < kHistogramSize; ++index) {
        if (expected.hitBins[index] == actual.hitBins[index])
            continue;
        if (differentBins < 5) {
            ADD_FAILURE() << "Hit histogram bin " << index << " differs: "
                          << expected.hitBins[index] << " vs " << actual.hitBins[index];
        }
        ++differentBins;
    }
    EXPECT_EQ(differentBins, 0U);

    ASSERT_EQ(expected.hitEvents.size(), actual.hitEvents.size());
    std::size_t differentEvents = 0;
    for (std::size_t index = 0; index < expected.hitEvents.size(); ++index) {
        if (expected.hitEvents[index] == actual.hitEvents[index])
            continue;
        if (differentEvents < 3) {
            const HitEvent& a = expected.hitEvents[index];
            const HitEvent& b = actual.hitEvents[index];
            ADD_FAILURE() << "Exact hit event " << index << " differs: "
                          << a.surfaceUrl << " (front=" << a.isFront << ") at "
                          << a.positionBits[0] << "," << a.positionBits[1] << ","
                          << a.positionBits[2] << " vs "
                          << b.surfaceUrl << " (front=" << b.isFront << ") at "
                          << b.positionBits[0] << "," << b.positionBits[1] << ","
                          << b.positionBits[2];
        }
        ++differentEvents;
    }
    EXPECT_EQ(differentEvents, 0U);
}

void expectValidTrace(const ScientificSignature& signature, ulong rays)
{
    EXPECT_EQ(signature.result.raysTraced, rays);
    EXPECT_EQ(signature.result.chunkCount,
              static_cast<qulonglong>(rays / 10000 + (rays % 10000 != 0)));
    EXPECT_EQ(signature.result.chunkSize, std::min<ulong>(rays, 10000UL));
    EXPECT_FALSE(signature.result.exportFailed);
    EXPECT_TRUE(signature.result.energyBudget.matches(rays))
        << "Every ray must have exactly one terminal category.";
    EXPECT_EQ(signature.invalidHitCount, 0U);
}

std::array<std::uint64_t, 3> vectorBits(const vec3d& vector)
{
    return {std::bit_cast<std::uint64_t>(vector.x),
            std::bit_cast<std::uint64_t>(vector.y),
            std::bit_cast<std::uint64_t>(vector.z)};
}

// Compare full per-ray geometry, termination and surface identity. Do not
// compare raw InstanceNode pointers from independently loaded scenes.
void expectSamePropagation(const PropagationObservation& expected,
                           const PropagationObservation& actual)
{
    ASSERT_EQ(expected.histories.size(), actual.histories.size());
    for (std::size_t i = 0; i < expected.histories.size(); ++i) {
        SCOPED_TRACE(i);
        const auto& first = expected.histories[i];
        const auto& second = actual.histories[i];
        EXPECT_EQ(first.history.rayIndex, second.history.rayIndex);
        EXPECT_EQ(first.history.termination, second.history.termination);
        EXPECT_EQ(vectorBits(first.history.sunOrigin), vectorBits(second.history.sunOrigin));
        EXPECT_EQ(vectorBits(first.history.sunDirection), vectorBits(second.history.sunDirection));
        EXPECT_EQ(vectorBits(first.history.terminalOrigin), vectorBits(second.history.terminalOrigin));
        EXPECT_EQ(vectorBits(first.history.terminalDirection), vectorBits(second.history.terminalDirection));
        EXPECT_EQ(std::bit_cast<std::uint64_t>(first.history.terminalDistance),
                  std::bit_cast<std::uint64_t>(second.history.terminalDistance));
        EXPECT_EQ(first.surfaceUrls, second.surfaceUrls);
        ASSERT_EQ(first.history.steps.size(), second.history.steps.size());
        for (std::size_t j = 0; j < first.history.steps.size(); ++j) {
            const auto& a = first.history.steps[j];
            const auto& b = second.history.steps[j];
            EXPECT_EQ(a.continued, b.continued);
            EXPECT_EQ(a.isFront, b.isFront);
            EXPECT_EQ(vectorBits(a.position), vectorBits(b.position));
            EXPECT_EQ(vectorBits(a.incomingOrigin), vectorBits(b.incomingOrigin));
            EXPECT_EQ(vectorBits(a.incomingDirection), vectorBits(b.incomingDirection));
            EXPECT_EQ(vectorBits(a.outgoingOrigin), vectorBits(b.outgoingOrigin));
            EXPECT_EQ(vectorBits(a.outgoingDirection), vectorBits(b.outgoingDirection));
        }
    }
}

} // namespace

namespace
{
HeadlessTracePreparationInput lifecycleInput(TSceneKit* scene, ulong rays = 20001UL)
{
    HeadlessTracePreparationInput input;
    input.scene = scene;
    input.configuration.rays = rays;
    input.configuration.masterSeed = kMasterSeed;
    return input;
}

class FailingScientificExporter final : public PhotonsAbstract
{
public:
    ulong savePhotons(const std::vector<Photon>&) override { return 0; }
    bool hasExportError() const override { return true; }
};
}

// The GUI and headless trees must be structurally identical at construction;
// insertion and paste use this same recursion instead of a GUI-only algorithm.
TEST(SceneInstanceBuilderRegression, FullBuildMatchesInsertedNestedSubtree)
{
    LoadedScene loaded;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(
        fixturePath(ScientificScene::SpecularTwoReflections), &loaded, &error))
        << error.toStdString();

    SceneInstanceTree canonical = SceneInstanceBuilder::build(loaded.get());
    ASSERT_NE(canonical.sceneRoot, nullptr);
    ASSERT_NE(canonical.layoutRoot, nullptr);
    ASSERT_EQ(canonical.sceneRoot->childCount(), 1);
    EXPECT_EQ(canonical.sceneRoot->childAt(0), canonical.layoutRoot);

    InstanceNode independentRoot(loaded.get());
    InstanceNode* inserted = SceneInstanceBuilder::insertSubtree(
        &independentRoot, loaded.get()->getLayout(), 0);
    ASSERT_NE(inserted, nullptr);
    ASSERT_EQ(independentRoot.childCount(), 1);
    EXPECT_EQ(independentRoot.childAt(0), inserted);
    EXPECT_EQ(inserted->getParent(), &independentRoot);
    expectSameInstanceTopology(canonical.layoutRoot, inserted);
    EXPECT_EQ(countShapeInstances(inserted), 3U);
}

TEST(SceneInstanceBuilderRegression, InsertSharedGroupKeepsSiblingAndSubtreeIdentities)
{
    LoadedScene loaded;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(
        fixturePath(ScientificScene::SpecularTwoReflections), &loaded, &error))
        << error.toStdString();

    SceneInstanceTree tree = SceneInstanceBuilder::build(loaded.get());
    InstanceNode* layout = tree.layoutRoot;
    ASSERT_NE(layout, nullptr);
    ASSERT_EQ(layout->childCount(), 3);
    InstanceNode* first = layout->childAt(0);
    InstanceNode* second = layout->childAt(1);
    InstanceNode* third = layout->childAt(2);
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    ASSERT_NE(third, nullptr);

    // Model a GUI Paste of a shared Coin group at a nonfinal sibling row.
    InstanceNode* shared = SceneInstanceBuilder::insertSubtree(
        layout, first->getNode(), 1);
    ASSERT_NE(shared, nullptr);
    EXPECT_NE(shared, first);
    EXPECT_EQ(shared->getNode(), first->getNode());
    EXPECT_EQ(shared->getParent(), layout);
    ASSERT_EQ(layout->childCount(), 4);
    EXPECT_EQ(layout->childAt(0), first);
    EXPECT_EQ(layout->childAt(1), shared);
    EXPECT_EQ(layout->childAt(2), second);
    EXPECT_EQ(layout->childAt(3), third);
    expectSameInstanceTopology(first, shared);
    EXPECT_EQ(countShapeInstances(layout), 4U);

    EXPECT_EQ(SceneInstanceBuilder::insertSubtree(nullptr, first->getNode(), 0), nullptr);
    EXPECT_EQ(SceneInstanceBuilder::insertSubtree(layout, nullptr, 0), nullptr);
    EXPECT_EQ(layout->childCount(), 4);
}

// Production GUI consumers borrow one resolved document. This is a
// behavioral test on the public preparation path, not instrumentation.
TEST(ScientificLiveLayout, ReusesRevisionAndRejectsStaleOccurrences)
{
    LoadedScene loaded;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(
        fixturePath(ScientificScene::SpecularTwoReflections), &loaded, &error))
        << error.toStdString();
    SceneInstanceTree tree = SceneInstanceBuilder::build(loaded.get());
    auto* layout = tree.layoutRoot;
    ASSERT_NE(layout, nullptr);
    auto* sunKit = static_cast<SunKit*>(loaded.get()->getPart("world.sun", false));
    ASSERT_NE(sunKit, nullptr);
    const auto first = sunKit->sizeFromLiveLayout(*layout);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(layout->resolvedLayout(), first);
    const auto before = first->layout().bounds().center();

    InstanceNode sun(nullptr);
    GuiTracePreparationInput input;
    input.scene = loaded.get();
    input.layoutRoot = layout;
    input.sunInstance = &sun;
    input.configuration.masterSeed = kMasterSeed;
    input.configuration.rays = 10000;
    input.configuration.sunWidthDivisions = kSunGridDivisions;
    input.configuration.sunHeightDivisions = kSunGridDivisions;
    PreparedTraceContext prepared;
    ASSERT_TRUE(TracePreparation::prepareGuiTrace(input, &prepared, &error))
        << error.toStdString();
    EXPECT_EQ(layout->resolvedLayout(), first);

    auto* rootTransform = static_cast<TTransform*>(
        loaded.get()->getLayout()->getPart("transform", false));
    ASSERT_NE(rootTransform, nullptr);
    const auto original = rootTransform->translation.getValue();
    rootTransform->translation.setValue(original[0] + 100.f, original[1], original[2]);
    const auto translated = layout->resolvedLayout();
    ASSERT_NE(translated, first);
    EXPECT_NEAR(translated->layout().bounds().center().x - before.x, 100., 1e-5);
    EXPECT_DOUBLE_EQ(first->layout().bounds().center().x, before.x);
    EXPECT_EQ(layout->resolvedLayout(), translated);

    // Independent changes to the Coin graph must not leave the editor
    // occurrence tree silently out of sync. Rebuild only after model insert.
    auto* group = static_cast<SoGroup*>(loaded.get()->getLayout()->getPart("group", false));
    ASSERT_NE(group, nullptr);
    auto* shared = group->getChild(0);
    const int row = group->getNumChildren();
    group->addChild(shared);
    EXPECT_THROW(layout->resolvedLayout(), std::runtime_error);
    auto* added = SceneInstanceBuilder::insertSubtree(layout, shared, row);
    ASSERT_NE(added, nullptr);
    const auto inserted = layout->resolvedLayout();
    EXPECT_NE(inserted, translated);
    EXPECT_EQ(inserted->layout().traceLeaves().size(),
              translated->layout().traceLeaves().size()+1);
    EXPECT_EQ(layout->resolvedLayout(), inserted);
    std::unique_ptr<InstanceNode> removed(layout->takeChildAt(row));
    group->removeChild(row);
    const auto restored = layout->resolvedLayout();
    EXPECT_NE(restored, inserted);
    EXPECT_EQ(restored->layout().size(), translated->layout().size());
    EXPECT_EQ(layout->resolvedLayout(), restored);

    // Renaming is not a transform edit but must invalidate URL selection.
    shared->setName("RenamedOccurrence");
    shared->touch();
    const auto renamed = layout->resolvedLayout();
    EXPECT_NE(renamed, restored);
    EXPECT_TRUE(renamed->layout().node(1).path.endsWith("/RenamedOccurrence"));
}

// Reference algorithm used only by scientific tests: linear, authored-order
// scanning of shape occurrences. It deliberately performs no BVH traversal;
// shape-level intersection is the same optical primitive used by production.
void collectLinearReferenceShapes(const InstanceNode* instance,
                                  std::vector<const InstanceNode*>& shapes)
{
    if (!instance || !instance->getNode())
        return;
    if (instance->childCount() == 1) {
        collectLinearReferenceShapes(instance->childAt(0), shapes);
        return;
    }
    const SoType type = instance->getNode()->getTypeId();
    if (type == TShapeKit::getClassTypeId()) {
        shapes.push_back(instance);
    } else if (type == TSeparatorKit::getClassTypeId()) {
        for (const InstanceNode* child : instance->children())
            collectLinearReferenceShapes(child, shapes);
    }
}

bool findLinearReferenceHit(const InstanceNode* root,
                            const std::vector<const InstanceNode*>& shapes,
                            const Ray& ray, InstanceNode::Intersection& hit)
{
    Ray rootRay = ray;
    rootRay.tMax = hit.distance;
    if (!root->getBox().intersect(rootRay))
        return false;
    bool found = false;
    for (const InstanceNode* shape : shapes) {
        // Equal-distance hits preserve the first occurrence. This is a
        // test-only O(N) oracle, never called by tracing workers.
        if (shape->intersectShape(ray, hit))
            found = true;
    }
    return found;
}

// Compare the BVH against the independent linear reference, including
// instance identity, geometry, misses and axis-parallel rays.
std::size_t compareBvhRaySweep(const InstanceNode* root, const SceneBvh& bvh,
                               const Box3D& bounds)
{
    const vec3d center = bounds.center();
    const vec3d extent = bounds.size();
    const double span = std::max({extent.x, extent.y, extent.z, 1.0});
    std::vector<const InstanceNode*> shapes;
    collectLinearReferenceShapes(root, shapes);
    std::size_t hits = 0;
    for (int axis = 0; axis < 3; ++axis) {
        const int u = (axis + 1) % 3;
        const int v = (axis + 2) % 3;
        for (int sign : {-1, 1}) {
            for (double offsetU : {-0.3, 0.0, 0.3}) {
                for (double offsetV : {-0.3, 0.0, 0.3}) {
                    vec3d origin = center;
                    origin[axis] += sign * 4. * span;
                    origin[u] += offsetU * extent[u];
                    origin[v] += offsetV * extent[v];
                    vec3d direction;
                    direction[axis] = -sign;
                    const Ray ray(origin, direction);
                    InstanceNode::Intersection original;
                    InstanceNode::Intersection accelerated;
                    const bool originalHit = findLinearReferenceHit(root, shapes, ray, original);
                    const bool acceleratedHit = bvh.findNearestHit(ray, accelerated);
                    EXPECT_EQ(originalHit, acceleratedHit);
                    if (!originalHit || !acceleratedHit)
                        continue;
                    ++hits;
                    EXPECT_EQ(original.instance, accelerated.instance);
                    EXPECT_EQ(original.material, accelerated.material);
                    EXPECT_NE(accelerated.preparedMaterial, nullptr);
                    EXPECT_EQ(std::bit_cast<std::uint64_t>(original.distance),
                              std::bit_cast<std::uint64_t>(accelerated.distance));
                    EXPECT_EQ(vectorBits(original.geometry.point),
                              vectorBits(accelerated.geometry.point));
                    EXPECT_EQ(vectorBits(original.geometry.normal),
                              vectorBits(accelerated.geometry.normal));
                    EXPECT_EQ(original.geometry.isFront, accelerated.geometry.isFront);
                }
            }
        }
    }
    return hits;
}

TEST(SceneBvhRegression, MatchesAuthoredNearestHitsAcrossScientificFixtures)
{
    const std::array scenes{
        ScientificScene::CylinderVacuum,
        ScientificScene::FresnelTwoSurfaceVacuum,
        ScientificScene::SpecularTwoReflections,
        ScientificScene::TrackerOneAxis
    };
    std::size_t totalHits = 0;
    for (ScientificScene scene : scenes) {
        SCOPED_TRACE(static_cast<int>(scene));
        LoadedScene loaded;
        QString error;
        ASSERT_TRUE(SceneLoader::readFile(fixturePath(scene), &loaded, &error))
            << error.toStdString();
        if (scene == ScientificScene::TrackerOneAxis) {
            loaded.get()->updateParents();
            loaded.get()->updateTrackers();
        }
        SceneInstanceTree tree = SceneInstanceBuilder::build(loaded.get());
        ASSERT_NE(tree.layoutRoot, nullptr);
        tree.layoutRoot->updateTree(Transform::Identity);
        const SceneBvh bvh(tree.layoutRoot);
        EXPECT_EQ(bvh.shapeCount(), countShapeInstances(tree.layoutRoot));
        // A single-shape scene must also be BVH-only, never a fallback.
        EXPECT_TRUE(bvh.isActive());
        totalHits += compareBvhRaySweep(tree.layoutRoot, bvh, tree.layoutRoot->getBox());
        if (scene == ScientificScene::SpecularTwoReflections) {
            // Do not silently disable acceleration for a nonconservative
            // ancestor bound. The trace preparation must reject this scene.
            const Box3D saved = tree.layoutRoot->getBox();
            const vec3d far = saved.max() + vec3d(1e6, 1e6, 1e6);
            tree.layoutRoot->setBox(Box3D(far, far));
            EXPECT_THROW({
                const SceneBvh rejected(tree.layoutRoot);
                (void)rejected;
            }, std::domain_error);
            tree.layoutRoot->setBox(saved);
        }
    }
    EXPECT_GT(totalHits, 0U);
}

TEST(SceneBvhRegression, CoincidentSharedOccurrencesKeepFirstInstanceIdentity)
{
    LoadedScene loaded;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(
        fixturePath(ScientificScene::SpecularTwoReflections), &loaded, &error))
        << error.toStdString();
    SceneInstanceTree canonical = SceneInstanceBuilder::build(loaded.get());
    ASSERT_NE(canonical.layoutRoot, nullptr);
    ASSERT_GT(canonical.layoutRoot->childCount(), 0);
    SoNode* sharedShape = canonical.layoutRoot->childAt(0)->getNode();
    ASSERT_NE(sharedShape, nullptr);

    InstanceNode root(loaded.get()->getLayout());
    for (int i = 0; i < 8; ++i)
        ASSERT_NE(SceneInstanceBuilder::insertSubtree(&root, sharedShape, i), nullptr);
    root.updateTree(Transform::Identity);
    const SceneBvh bvh(&root);
    ASSERT_TRUE(bvh.isActive());
    EXPECT_EQ(bvh.shapeCount(), 8U);
    EXPECT_NE(root.childAt(0), root.childAt(1));
    EXPECT_EQ(root.childAt(0)->getNode(), root.childAt(1)->getNode());

    const std::size_t hits = compareBvhRaySweep(&root, bvh, root.getBox());
    EXPECT_GT(hits, 0U);
    const vec3d center = root.getBox().center();
    const double distance = std::max({root.getBox().size().x,
                                      root.getBox().size().y,
                                      root.getBox().size().z, 1.0}) * 4.;
    std::size_t firstHits = 0;
    for (int axis = 0; axis < 3; ++axis) {
        for (int sign : {-1, 1}) {
            vec3d origin = center;
            vec3d direction;
            origin[axis] += sign * distance;
            direction[axis] = -sign;
            const Ray ray(origin, direction);
            InstanceNode::Intersection accelerated;
            if (bvh.findNearestHit(ray, accelerated)) {
                EXPECT_EQ(accelerated.instance, root.childAt(0)->childAt(0));
                ++firstHits;
            }
        }
    }
    EXPECT_GT(firstHits, 0U);
}

TEST(SceneBvhRegression, RebuildingAfterSceneTranslationUsesCurrentWorldBounds)
{
    LoadedScene loaded;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(
        fixturePath(ScientificScene::SpecularTwoReflections), &loaded, &error))
        << error.toStdString();
    SceneInstanceTree tree = SceneInstanceBuilder::build(loaded.get());
    ASSERT_NE(tree.layoutRoot, nullptr);
    tree.layoutRoot->updateTree(Transform::Identity);
    const Box3D originalBounds = tree.layoutRoot->getBox();
    const SceneBvh originalBvh(tree.layoutRoot);
    ASSERT_TRUE(originalBvh.isActive());

    TTransform* layoutTransform = static_cast<TTransform*>(
        loaded.get()->getLayout()->getPart("transform", true));
    ASSERT_NE(layoutTransform, nullptr);
    const SbVec3f originalTranslation = layoutTransform->translation.getValue();
    layoutTransform->translation.setValue(originalTranslation[0] + 100.0f,
                                          originalTranslation[1],
                                          originalTranslation[2]);
    tree.layoutRoot->updateTree(Transform::Identity);
    const SceneBvh updatedBvh(tree.layoutRoot);
    EXPECT_TRUE(updatedBvh.isActive());
    EXPECT_EQ(updatedBvh.shapeCount(), originalBvh.shapeCount());
    EXPECT_GT(tree.layoutRoot->getBox().center().x - originalBounds.center().x, 90.0);
    EXPECT_GT(compareBvhRaySweep(tree.layoutRoot, updatedBvh,
                                 tree.layoutRoot->getBox()), 0U);
}

// Replay every actual traced ray leg against a test-only linear oracle and
// the production BVH, without sampling material or advancing either RNG.
// Both read the same canonical instances, so pointer identity is comparable.
void expectBvhHistoryGeometryParity(const InstanceNode* root,
                                    const SceneBvh& bvh,
                                    const PropagationObservation& observation,
                                    std::size_t* comparedHits,
                                    std::size_t* comparedMisses)
{
    ASSERT_NE(root, nullptr);
    ASSERT_NE(comparedHits, nullptr);
    ASSERT_NE(comparedMisses, nullptr);
    std::vector<const InstanceNode*> shapes;
    collectLinearReferenceShapes(root, shapes);

    for (const auto& captured : observation.histories) {
        const RayTracerHistory& history = captured.history;
        SCOPED_TRACE(history.rayIndex);
        auto compareLeg = [&](const vec3d& origin, const vec3d& direction,
                              InstanceNode* recordedSurface, bool expectHit) {
            // MaterialRT::interact creates outgoing Rays with the default
            // tMin/tMax; reconstruct that ray without advancing either RNG.
            const Ray incoming(origin, direction);
            InstanceNode::Intersection reference;
            InstanceNode::Intersection accelerated;
            const bool originalHit = findLinearReferenceHit(root, shapes, incoming, reference);
            const bool bvhHit = bvh.findNearestHit(incoming, accelerated);
            ASSERT_EQ(originalHit, bvhHit);
            EXPECT_EQ(originalHit, expectHit);
            if (!originalHit) {
                ++*comparedMisses;
                return;
            }
            ++*comparedHits;
            if (recordedSurface)
                EXPECT_EQ(reference.instance, recordedSurface);
            EXPECT_EQ(reference.instance, accelerated.instance);
            EXPECT_EQ(reference.material, accelerated.material);
            EXPECT_EQ(std::bit_cast<std::uint64_t>(reference.distance),
                      std::bit_cast<std::uint64_t>(accelerated.distance));
            EXPECT_EQ(vectorBits(reference.geometry.point),
                      vectorBits(accelerated.geometry.point));
            EXPECT_EQ(vectorBits(reference.geometry.normal),
                      vectorBits(accelerated.geometry.normal));
            EXPECT_EQ(vectorBits(reference.geometry.dpdu),
                      vectorBits(accelerated.geometry.dpdu));
            EXPECT_EQ(vectorBits(reference.geometry.dpdv),
                      vectorBits(accelerated.geometry.dpdv));
            EXPECT_EQ(std::bit_cast<std::uint64_t>(reference.geometry.uv.x),
                      std::bit_cast<std::uint64_t>(accelerated.geometry.uv.x));
            EXPECT_EQ(std::bit_cast<std::uint64_t>(reference.geometry.uv.y),
                      std::bit_cast<std::uint64_t>(accelerated.geometry.uv.y));
            EXPECT_EQ(reference.geometry.isFront, accelerated.geometry.isFront);
        };

        for (const RayTracerHistoryStep& step : history.steps) {
            ASSERT_NE(step.surface, nullptr);
            compareLeg(step.incomingOrigin, step.incomingDirection, step.surface, true);
        }
        // A terminal surface is already represented by its final step.
        // Escapes and air terminations have an unrecorded last ray segment.
        if (history.termination != RayTracerHistoryTermination::Surface) {
            compareLeg(history.terminalOrigin, history.terminalDirection, nullptr,
                       history.termination == RayTracerHistoryTermination::Air);
        }
    }
}

// Repeating the exact seed must preserve every recorded photon, including
// surface occurrence identities, path IDs, positions and absorption flags.
void expectRepeatPhotonParity(const PhotonsBuffer& firstRun,
                              const PhotonsBuffer& secondRun)
{
    const auto& first = firstRun.getPhotons();
    const auto& second = secondRun.getPhotons();
    ASSERT_EQ(first.size(), second.size());
    for (std::size_t i = 0; i < first.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(first[i].id, second[i].id);
        EXPECT_EQ(vectorBits(first[i].pos), vectorBits(second[i].pos));
        EXPECT_EQ(first[i].surface, second[i].surface);
        EXPECT_EQ(first[i].isFront, second[i].isFront);
        EXPECT_EQ(first[i].isAbsorbed, second[i].isAbsorbed);
    }
}

TEST(SceneBvhRegression, FixedSeedPropagationIsRepeatableAndMatchesLinearOracle)
{
    struct Scenario
    {
        const char* name;
        ScientificScene scene;
        bool updatedTracker = false;
        bool exponentialAir = false;
        bool sharedOccurrence = false;
    };
    const std::array scenarios{
        Scenario{"Fresnel / vacuum", ScientificScene::FresnelTwoSurfaceVacuum},
        Scenario{"Fresnel / exponential air", ScientificScene::FresnelTwoSurfaceExponentialAir,
                 false, true},
        Scenario{"Two specular reflections", ScientificScene::SpecularTwoReflections},
        Scenario{"Tracker / authored state", ScientificScene::TrackerOneAxis},
        Scenario{"Tracker / updated orientation", ScientificScene::TrackerOneAxis, true},
        Scenario{"Shared coincident mirror occurrence", ScientificScene::SpecularTwoReflections,
                 false, false, true}
    };
    constexpr ulong raysPerChunk = 4096UL;
    constexpr std::array<std::uint64_t, 2> chunkIndices{0, 7};
    std::size_t totalReplayedHits = 0;
    std::size_t totalReplayedMisses = 0;
    std::size_t totalAirTerminations = 0;
    std::size_t totalMultibounceRays = 0;

    for (const Scenario& scenario : scenarios) {
        SCOPED_TRACE(scenario.name);
        LoadedScene loaded;
        QString error;
        ASSERT_TRUE(SceneLoader::readFile(fixturePath(scenario.scene), &loaded, &error))
            << error.toStdString();

        if (scenario.updatedTracker) {
            loaded.get()->updateParents();
            loaded.get()->updateTrackers();
        }
        if (scenario.exponentialAir) {
            auto* air = new AirExponential;
            air->constant.setValue(0.35);
            ASSERT_TRUE(loaded.get()->setPart("world.air.transmission", air));
        }
        if (scenario.sharedOccurrence) {
            // Insert the same Coin node twice in the *actual* authored group.
            // Their identical URL/geometry must not hide an identity swap.
            auto* group = static_cast<SoGroup*>(
                loaded.get()->getLayout()->getPart("group", false));
            ASSERT_NE(group, nullptr);
            ASSERT_GT(group->getNumChildren(), 0);
            group->insertChild(group->getChild(0), 1);
        }

        SceneInstanceTree tree = SceneInstanceBuilder::build(loaded.get());
        ASSERT_NE(tree.layoutRoot, nullptr);
        InstanceNode sunInstance(nullptr);
        auto* air = static_cast<AirTransmission*>(
            loaded.get()->getPart("world.air.transmission", false));
        GuiTracePreparationInput input;
        input.scene = loaded.get();
        input.layoutRoot = tree.layoutRoot;
        input.sunInstance = &sunInstance;
        input.tracingAir = TracePreparation::effectiveTracingAir(air);
        input.configuration.rays = raysPerChunk;
        input.configuration.masterSeed = kMasterSeed;
        input.configuration.sunWidthDivisions = kSunGridDivisions;
        input.configuration.sunHeightDivisions = kSunGridDivisions;
        PreparedTraceContext prepared;
        ASSERT_TRUE(TracePreparation::prepareGuiTrace(input, &prepared, &error))
            << error.toStdString();

        const SceneBvh bvh(tree.layoutRoot);
        ASSERT_TRUE(bvh.isActive()) << "The expanded comparison must exercise the BVH.";
        auto* sun = static_cast<SunKit*>(loaded.get()->getPart("world.sun", false));
        ASSERT_NE(sun, nullptr);
        auto* sunShape = static_cast<SunShape*>(sun->getPart("shape", false));
        auto* aperture = static_cast<SunAperture*>(sun->getPart("aperture", false));
        ASSERT_NE(sunShape, nullptr);
        ASSERT_NE(aperture, nullptr);
        auto distribution = sunShape->prepareDistribution();
        auto transmission = input.tracingAir ? input.tracingAir->prepareTransmission() : nullptr;
        ASSERT_NE(distribution, nullptr);

        InstanceNode* firstSharedShape = nullptr;
        InstanceNode* duplicatedSharedShape = nullptr;
        if (scenario.sharedOccurrence) {
            ASSERT_GE(tree.layoutRoot->childCount(), 2);
            InstanceNode* first = tree.layoutRoot->childAt(0);
            InstanceNode* duplicate = tree.layoutRoot->childAt(1);
            ASSERT_NE(first, nullptr);
            ASSERT_NE(duplicate, nullptr);
            ASSERT_NE(first, duplicate);
            EXPECT_EQ(first->getNode(), duplicate->getNode());
            ASSERT_EQ(first->childCount(), 1);
            ASSERT_EQ(duplicate->childCount(), 1);
            firstSharedShape = first->childAt(0);
            duplicatedSharedShape = duplicate->childAt(0);
            ASSERT_NE(firstSharedShape, duplicatedSharedShape);
        }
        std::size_t firstSharedHits = 0;
        std::size_t duplicatedSharedHits = 0;

        for (std::uint64_t chunkIndex : chunkIndices) {
            SCOPED_TRACE(chunkIndex);
            const std::uint64_t firstRayIndex = chunkIndex * 10'000ULL;
            const std::uint64_t seed = StandardRandom::deriveChunkSeed(kMasterSeed, chunkIndex);
            StandardRandom firstRandom(seed);
            StandardRandom secondRandom(seed);
            QMutex firstMutex;
            QMutex secondMutex;
            PhotonsBuffer firstPhotons(0, 0);
            PhotonsBuffer secondPhotons(0, 0);
            HitAccumulator firstHits;
            HitAccumulator secondHits;
            PropagationObservation firstObservation;
            PropagationObservation secondObservation;

            RayTracer firstTracer(bvh, &sunInstance, aperture->prepared(), sunInstance.getTransform(), distribution.get(),
                                   transmission.get(), &firstRandom,
                                   &firstPhotons, &firstMutex, {}, nullptr,
                                   [&firstHits](const RayTracerHit& hit) { firstHits.add(hit); },
                                   [&firstObservation](const RayTracerHistory& history) {
                                       firstObservation.history(history);
                                   }, firstRayIndex);
            RayTracer secondTracer(bvh, &sunInstance, aperture->prepared(), sunInstance.getTransform(), distribution.get(),
                                transmission.get(), &secondRandom,
                                &secondPhotons, &secondMutex, {}, nullptr,
                                [&secondHits](const RayTracerHit& hit) { secondHits.add(hit); },
                                [&secondObservation](const RayTracerHistory& history) {
                                    secondObservation.history(history);
                                }, firstRayIndex);
            firstTracer(raysPerChunk);
            secondTracer(raysPerChunk);

            const RayEnergyBudget firstBudget = firstTracer.energyBudget();
            const RayEnergyBudget secondBudget = secondTracer.energyBudget();
            EXPECT_EQ(firstBudget.launched, secondBudget.launched);
            EXPECT_EQ(firstBudget.surfaceAbsorbed, secondBudget.surfaceAbsorbed);
            EXPECT_EQ(firstBudget.airAbsorbed, secondBudget.airAbsorbed);
            EXPECT_EQ(firstBudget.escaped, secondBudget.escaped);
            EXPECT_TRUE(firstBudget.matches(raysPerChunk));
            EXPECT_TRUE(secondBudget.matches(raysPerChunk));

            ScientificSignature firstSignature;
            ScientificSignature secondSignature;
            firstHits.copyTo(&firstSignature);
            secondHits.copyTo(&secondSignature);
            EXPECT_EQ(firstSignature.hitEvents, secondSignature.hitEvents);
            EXPECT_EQ(firstSignature.hitCount, secondSignature.hitCount);
            EXPECT_GT(firstSignature.hitCount, 0U);
            expectSamePropagation(firstObservation, secondObservation);
            expectRepeatPhotonParity(firstPhotons, secondPhotons);

            ASSERT_EQ(firstObservation.histories.size(), raysPerChunk);
            ASSERT_EQ(secondObservation.histories.size(), raysPerChunk);
            for (std::size_t i = 0; i < firstObservation.histories.size(); ++i) {
                SCOPED_TRACE(i);
                const RayTracerHistory& reference = firstObservation.histories[i].history;
                const RayTracerHistory& actual = secondObservation.histories[i].history;
                EXPECT_EQ(reference.rayIndex, firstRayIndex + i);
                ASSERT_EQ(reference.steps.size(), actual.steps.size());
                if (reference.steps.size() > 1)
                    ++totalMultibounceRays;
                if (reference.termination == RayTracerHistoryTermination::Air)
                    ++totalAirTerminations;
                for (std::size_t j = 0; j < reference.steps.size(); ++j) {
                    EXPECT_EQ(reference.steps[j].surface, actual.steps[j].surface);
                    if (reference.steps[j].surface == firstSharedShape)
                        ++firstSharedHits;
                    if (reference.steps[j].surface == duplicatedSharedShape)
                        ++duplicatedSharedHits;
                }
            }

            // Replay real BVH paths against an O(N), test-only oracle,
            // including misses and segments stopped by atmospheric absorption.
            expectBvhHistoryGeometryParity(tree.layoutRoot, bvh, firstObservation,
                                          &totalReplayedHits, &totalReplayedMisses);
        }
        if (scenario.sharedOccurrence) {
            EXPECT_GT(firstSharedHits, 0U);
            EXPECT_EQ(duplicatedSharedHits, 0U);
        }
    }

    EXPECT_GT(totalReplayedHits, 0U);
    EXPECT_GT(totalReplayedMisses, 0U);
    EXPECT_GT(totalMultibounceRays, 0U);
    EXPECT_GT(totalAirTerminations, 0U);
}

// M3 Step 3C: orchestration around the existing shared session. These tests
// deliberately use the nonvisual headless preparation adapter, so the GUI
// progress handoff is covered without requiring a widget/event loop.
TEST(ScientificGuiTraceSessionExecution, RejectsUnpreparedSessionWithoutEnteringProgress)
{
    SimulationSession session;
    bool progressCalled = false;
    const auto outcome = GuiTraceSessionExecution::runPrepared(
        session, [&](const QFuture<void>&) { progressCalled = true; });

    EXPECT_FALSE(outcome.started);
    EXPECT_FALSE(progressCalled);
    EXPECT_FALSE(outcome.completed);
    EXPECT_FALSE(outcome.error.isEmpty());
    EXPECT_EQ(session.state(), SimulationSession::State::Idle);
}

TEST(ScientificGuiTraceSessionExecution, CompletedRunJoinsBeforeReportingSuccess)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error)) << error.toStdString();

    SimulationSession session;
    ASSERT_TRUE(session.prepareHeadless(lifecycleInput(scene.get(), 1024UL), &error))
        << error.toStdString();
    bool progressCalled = false;
    const auto outcome = GuiTraceSessionExecution::runPrepared(
        session, [&](const QFuture<void>& future) {
            progressCalled = true;
            EXPECT_TRUE(future.isValid());
            EXPECT_EQ(session.state(), SimulationSession::State::Running);
        });

    EXPECT_TRUE(progressCalled);
    EXPECT_TRUE(outcome.started);
    EXPECT_TRUE(outcome.completed) << outcome.error.toStdString();
    EXPECT_FALSE(outcome.cancelled);
    EXPECT_FALSE(outcome.exportFailed);
    EXPECT_EQ(outcome.raysTraced, 1024UL);
    EXPECT_EQ(session.state(), SimulationSession::State::Completed);
}

TEST(ScientificGuiTraceSessionExecution, ProgressFutureCancellationRejectsPartialRun)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error)) << error.toStdString();

    SimulationSession session;
    ASSERT_TRUE(session.prepareHeadless(lifecycleInput(scene.get(), 3000000UL), &error))
        << error.toStdString();
    bool progressCalled = false;
    const auto outcome = GuiTraceSessionExecution::runPrepared(
        session, [&](const QFuture<void>& future) {
            progressCalled = true;
            QFuture<void> guiWatcherFuture = future;
            guiWatcherFuture.cancel();
        });

    EXPECT_TRUE(progressCalled);
    EXPECT_TRUE(outcome.started);
    EXPECT_FALSE(outcome.completed);
    EXPECT_TRUE(outcome.cancelled);
    EXPECT_FALSE(outcome.exportFailed);
    EXPECT_EQ(outcome.raysTraced, session.fullyCompletedRays());
    EXPECT_EQ(session.state(), SimulationSession::State::Cancelled);
}

TEST(ScientificGuiTraceSessionExecution, WorkerFailurePropagatesWithoutFalseCompletion)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error)) << error.toStdString();

    SimulationSession session;
    auto input = lifecycleInput(scene.get(), 1024UL);
    input.hitCallback = [](const RayTracerHit&) {
        throw std::runtime_error("injected Step 3C worker failure");
    };
    ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
    const auto outcome = GuiTraceSessionExecution::runPrepared(
        session, [](const QFuture<void>&) {});

    EXPECT_TRUE(outcome.started);
    EXPECT_FALSE(outcome.completed);
    EXPECT_FALSE(outcome.cancelled);
    EXPECT_TRUE(outcome.error.contains("injected Step 3C worker failure"))
        << outcome.error.toStdString();
    EXPECT_EQ(session.state(), SimulationSession::State::Failed);
}

TEST(ScientificSessionLifecycle, RepeatsAndRejectsConcurrentOperations)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error)) << error.toStdString();

    SimulationSession session;
    HitAccumulator firstHits;
    auto input = lifecycleInput(scene.get());
    input.hitCallback = [&firstHits](const RayTracerHit& hit) { firstHits.add(hit); };
    EXPECT_EQ(session.state(), SimulationSession::State::Idle);
    ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
    EXPECT_EQ(session.state(), SimulationSession::State::Prepared);
    ASSERT_NE(session.preparedContext(), nullptr);
    ASSERT_TRUE(session.start(&error)) << error.toStdString();
    EXPECT_EQ(session.state(), SimulationSession::State::Running);
    EXPECT_FALSE(session.start(&error));
    EXPECT_FALSE(session.prepareHeadless(input, &error));
    EXPECT_EQ(session.state(), SimulationSession::State::Running);
    ASSERT_TRUE(session.waitForFinished(&error)) << error.toStdString();
    EXPECT_EQ(session.state(), SimulationSession::State::Completed);
    EXPECT_EQ(session.fullyCompletedRays(), 20001U);
    EXPECT_EQ(session.fullyCompletedChunks(), 3U);
    EXPECT_EQ(session.result().raysTraced, 20001UL);
    EXPECT_FALSE(session.result().exportFailed);

    ScientificSignature first;
    firstHits.copyTo(&first);
    HitAccumulator secondHits;
    input.hitCallback = [&secondHits](const RayTracerHit& hit) { secondHits.add(hit); };
    ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
    ASSERT_TRUE(session.start(&error)) << error.toStdString();
    ASSERT_TRUE(session.waitForFinished(&error)) << error.toStdString();
    ScientificSignature second;
    secondHits.copyTo(&second);
    EXPECT_EQ(first.hitEvents, second.hitEvents);
    EXPECT_EQ(session.result().raysTraced, 20001UL);
    EXPECT_FALSE(session.waitForFinished(&error));
    EXPECT_EQ(session.state(), SimulationSession::State::Completed);
}

TEST(ScientificSessionLifecycle, CancellationNeverBecomesCompleted)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error)) << error.toStdString();

    SimulationSession session;
    auto input = lifecycleInput(scene.get(), 3000000UL);
    input.configuration.surfacePowerTargets = {{QStringLiteral("//Node/Shape"), true}};
    ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
    ASSERT_TRUE(session.start(&error)) << error.toStdString();
    session.cancel();
    EXPECT_FALSE(session.waitForFinished(&error));
    EXPECT_EQ(session.state(), SimulationSession::State::Cancelled);
    EXPECT_EQ(session.result().raysTraced, session.fullyCompletedRays());
    EXPECT_LE(session.fullyCompletedRays(), 3000000U);
    EXPECT_FALSE(session.result().exportFailed);
    EXPECT_TRUE(session.result().surfacePower.empty());
}

TEST(ScientificSessionLifecycle, WorkerExceptionReportsFailure)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error)) << error.toStdString();

    SimulationSession session;
    auto input = lifecycleInput(scene.get(), 1024UL);
    input.hitCallback = [](const RayTracerHit&) {
        throw std::runtime_error("injected M3.1 worker failure");
    };
    input.configuration.surfacePowerTargets = {{QStringLiteral("//Node/Shape"), true}};
    ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
    ASSERT_TRUE(session.start(&error)) << error.toStdString();
    EXPECT_FALSE(session.waitForFinished(&error));
    EXPECT_EQ(session.state(), SimulationSession::State::Failed);
    EXPECT_TRUE(error.contains("injected M3.1 worker failure")) << error.toStdString();
    EXPECT_LT(session.fullyCompletedRays(), 1024U);
    EXPECT_TRUE(session.result().surfacePower.empty());
}

TEST(ScientificSessionLifecycle, ExportFailureReportsIncompleteRun)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error)) << error.toStdString();

    FailingScientificExporter exporter;
    PhotonsBuffer photonBuffer(1);
    ASSERT_TRUE(photonBuffer.setExporter(&exporter));
    SimulationSession session;
    auto input = lifecycleInput(scene.get(), 1024UL);
    input.photonBuffer = &photonBuffer;
    input.configuration.surfacePowerTargets = {{QStringLiteral("//Node/Shape"), true}};
    ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
    ASSERT_TRUE(session.start(&error)) << error.toStdString();
    EXPECT_FALSE(session.waitForFinished(&error));
    EXPECT_EQ(session.state(), SimulationSession::State::Failed);
    EXPECT_TRUE(session.exportFailed());
    EXPECT_TRUE(session.result().exportFailed);
    EXPECT_LE(session.fullyCompletedRays(), 1024U);
    EXPECT_TRUE(session.result().surfacePower.empty());
}

TEST(ScientificSessionLifecycle, DestructorJoinsWorkersAndReleasesPins)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error)) << error.toStdString();

    std::weak_ptr<int> weakToken;
    {
        SimulationSession session;
        auto token = std::make_shared<int>(42);
        weakToken = token;
        session.retainResource(token);
        token.reset();
        ASSERT_FALSE(weakToken.expired());
        const auto input = lifecycleInput(scene.get(), 3000000UL);
        ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
        ASSERT_TRUE(session.start(&error)) << error.toStdString();
        // A live session destructor must cancel and join before returning.
    }
    EXPECT_TRUE(weakToken.expired());
}

// Compare analysis-enabled execution against independent history observation.
// Both planar Fresnel surfaces have z normals; with zero slope, the sign of
// incoming/outgoing z independently distinguishes reflection and transmission.
TEST(ScientificSurfacePower, FresnelCountsAndRandomStreamsMatchHistory)
{
    const QStringList urls{QStringLiteral("//Node/Incident/Shape"),
                           QStringLiteral("//Node/Reflected/Shape")};
    for (bool airEnabled : {false, true}) {
        SCOPED_TRACE(airEnabled);
        LoadedScene scene;
        QString error;
        ASSERT_TRUE(SceneLoader::readFile(fixturePath(ScientificScene::FresnelTwoSurfaceVacuum),
                                          &scene, &error)) << error.toStdString();
        SceneInstanceTree tree = SceneInstanceBuilder::build(scene.get());
        auto* incident = findInstanceByUrl(tree.layoutRoot, urls[0]);
        ASSERT_NE(incident, nullptr);
        auto* kit = static_cast<TShapeKit*>(incident->getNode());
        auto* fresnel = dynamic_cast<MaterialFresnelUnpolarized*>(kit->materialRT.getValue());
        ASSERT_NE(fresnel, nullptr);
        fresnel->slope.setValue(0.);
        if (airEnabled) {
            auto* air = new CountingExponentialAir;
            air->constant.setValue(0.35);
            ASSERT_TRUE(scene.get()->setPart("world.air.transmission", air));
        }

        SimulationSession session;
        auto input = lifecycleInput(scene.get(), 20001UL);
        PropagationObservation reference, observed;
        input.historyCallback = [&reference](const RayTracerHistory& history) {
            reference.history(history);
        };
        ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
        ASSERT_TRUE(session.start(&error)) << error.toStdString();
        ASSERT_TRUE(session.waitForFinished(&error)) << error.toStdString();
        const auto baseline = session.result();
        EXPECT_TRUE(baseline.surfacePower.empty());

        for (const QString& url : urls) {
            input.configuration.surfacePowerTargets.emplace_back(url, true);
            input.configuration.surfacePowerTargets.emplace_back(url, false);
        }
        input.historyCallback = [&observed](const RayTracerHistory& history) {
            observed.history(history);
        };
        ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
        ASSERT_TRUE(session.start(&error)) << error.toStdString();
        ASSERT_TRUE(session.waitForFinished(&error)) << error.toStdString();
        const auto result = session.result();
        ASSERT_EQ(result.surfacePower.size(), 4U);
        EXPECT_EQ(result.energyBudget.launched, baseline.energyBudget.launched);
        EXPECT_EQ(result.energyBudget.surfaceAbsorbed, baseline.energyBudget.surfaceAbsorbed);
        EXPECT_EQ(result.energyBudget.airAbsorbed, baseline.energyBudget.airAbsorbed);
        EXPECT_EQ(result.energyBudget.escaped, baseline.energyBudget.escaped);
        EXPECT_DOUBLE_EQ(result.powerPerRay, baseline.powerPerRay);

        const auto byRayIndex = [](const auto& a, const auto& b) {
            return a.history.rayIndex < b.history.rayIndex;
        };
        std::sort(reference.histories.begin(), reference.histories.end(), byRayIndex);
        std::sort(observed.histories.begin(), observed.histories.end(), byRayIndex);
        ASSERT_EQ(reference.histories.size(), 20001U);
        expectSamePropagation(reference, observed);

        std::array<SurfacePowerCounts, 4> expected{};
        for (const auto& ray : reference.histories) {
            for (std::size_t j = 0; j < ray.history.steps.size(); ++j) {
                const auto& step = ray.history.steps[j];
                const auto index = urls.indexOf(ray.surfaceUrls[j]);
                ASSERT_GE(index, 0);
                auto& counts = expected[static_cast<std::size_t>(index) * 2 + (step.isFront ? 0 : 1)];
                if (!step.continued)
                    ++counts.absorbed;
                else if (step.incomingDirection.z * step.outgoingDirection.z < 0.)
                    ++counts.reflected;
                else
                    ++counts.transmitted;
            }
        }
        for (std::size_t i = 0; i < expected.size(); ++i) {
            const auto& row = result.surfacePower[i];
            EXPECT_EQ(row.surfaceUrl, urls[static_cast<qsizetype>(i / 2)]);
            EXPECT_EQ(row.isFront, i % 2 == 0);
            EXPECT_EQ(row.counts.absorbed, expected[i].absorbed);
            EXPECT_EQ(row.counts.reflected, expected[i].reflected);
            EXPECT_EQ(row.counts.transmitted, expected[i].transmitted);
            EXPECT_EQ(row.counts.incident(), expected[i].incident());
            const auto watts = result.powerWatts(row.counts);
            EXPECT_DOUBLE_EQ(watts.absorbed, expected[i].absorbed * result.powerPerRay);
            EXPECT_NEAR(watts.incident, watts.absorbed + watts.reflected + watts.transmitted,
                        1e-10 * result.inputPowerWatts());
        }
        EXPECT_GT(expected[0].reflected + expected[1].reflected, 0U);
        EXPECT_GT(expected[0].transmitted + expected[1].transmitted, 0U);
        EXPECT_EQ(expected[0].absorbed + expected[1].absorbed, 0U);
        EXPECT_GT(expected[2].absorbed + expected[3].absorbed, 0U);
        EXPECT_EQ(expected[2].reflected + expected[3].reflected, 0U);
        EXPECT_EQ(expected[2].transmitted + expected[3].transmitted, 0U);
        // Independent history must exercise both incidence sides; sums here
        // are assertions against the system energy budget, not output rows.
        EXPECT_GT(expected[0].incident() + expected[2].incident(), 0U);
        EXPECT_GT(expected[1].incident() + expected[3].incident(), 0U);
        EXPECT_EQ(expected[2].absorbed + expected[3].absorbed,
                  result.energyBudget.surfaceAbsorbed);
        if (airEnabled)
            EXPECT_GT(result.energyBudget.airAbsorbed, 0U);
        else
            EXPECT_EQ(result.energyBudget.airAbsorbed, 0U);

        // History-disabled execution selecting each receiver side alone.
        // The other side must not be reported or included in its counts.
        input.historyCallback = {};
        for (bool front : {true, false}) {
            input.configuration.surfacePowerTargets = {{urls[1], front}};
            ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
            ASSERT_TRUE(session.start(&error)) << error.toStdString();
            ASSERT_TRUE(session.waitForFinished(&error)) << error.toStdString();
            ASSERT_EQ(session.result().surfacePower.size(), 1U);
            const auto& row = session.result().surfacePower[0];
            EXPECT_EQ(row.surfaceUrl, urls[1]);
            EXPECT_EQ(row.isFront, front);
            const auto& counts = expected[front ? 2 : 3];
            EXPECT_EQ(row.counts.absorbed, counts.absorbed);
            EXPECT_EQ(row.counts.incident(), counts.incident());
        }
    }
}

TEST(ScientificSurfacePower, GuiAndFilteredPhotonRecordingPreserveSelection)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(ScientificScene::SpecularTwoReflections),
                                     &scene, &error)) << error.toStdString();
    const QStringList urls{QStringLiteral("//Node/First/Shape"),
                           QStringLiteral("//Node/Second/Shape"),
                           QStringLiteral("//Node/Receiver/Shape")};
    SimulationSession session;
    auto input = lifecycleInput(scene.get(), 20001UL);
    for (const QString& url : urls) {
        input.configuration.surfacePowerTargets.emplace_back(url, true);
        input.configuration.surfacePowerTargets.emplace_back(url, false);
    }
    ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
    ASSERT_TRUE(session.start(&error)) << error.toStdString();
    ASSERT_TRUE(session.waitForFinished(&error)) << error.toStdString();
    const auto reference = session.result();
    ASSERT_EQ(reference.surfacePower.size(), 6U);
    EXPECT_GT(reference.surfacePower[0].counts.reflected + reference.surfacePower[1].counts.reflected, 0U);
    EXPECT_GT(reference.surfacePower[2].counts.reflected + reference.surfacePower[3].counts.reflected, 0U);
    EXPECT_GT(reference.surfacePower[4].counts.absorbed + reference.surfacePower[5].counts.absorbed, 0U);
    std::uint64_t absorbed = 0;
    for (const auto& row : reference.surfacePower) {
        EXPECT_EQ(row.counts.transmitted, 0U);
        absorbed += row.counts.absorbed;
    }
    EXPECT_EQ(absorbed, reference.energyBudget.surfaceAbsorbed);

    SceneInstanceTree tree = SceneInstanceBuilder::build(scene.get());
    InstanceNode sun(nullptr);
    PhotonsBuffer photons(0, 0);
    GuiTracePreparationInput gui;
    gui.scene = scene.get();
    gui.layoutRoot = tree.layoutRoot;
    gui.sunInstance = &sun;
    gui.configuration = input.configuration;
    gui.photonBuffer = &photons;
    auto* selected = findInstanceByUrl(tree.layoutRoot, urls[0]);
    ASSERT_NE(selected, nullptr);
    gui.exportSurfaceList = {selected}; // deliberately exclude receiver
    ASSERT_TRUE(session.prepareGui(gui, &error)) << error.toStdString();
    ASSERT_TRUE(session.start(&error)) << error.toStdString();
    ASSERT_TRUE(session.waitForFinished(&error)) << error.toStdString();
    const auto& actual = session.result();
    ASSERT_EQ(actual.surfacePower.size(), 6U);
    for (std::size_t i = 0; i < 6; ++i) {
        EXPECT_EQ(actual.surfacePower[i].surfaceUrl, reference.surfacePower[i].surfaceUrl);
        EXPECT_EQ(actual.surfacePower[i].isFront, reference.surfacePower[i].isFront);
        EXPECT_EQ(actual.surfacePower[i].counts.absorbed, reference.surfacePower[i].counts.absorbed);
        EXPECT_EQ(actual.surfacePower[i].counts.reflected, reference.surfacePower[i].counts.reflected);
        EXPECT_EQ(actual.surfacePower[i].counts.transmitted, reference.surfacePower[i].counts.transmitted);
    }
    EXPECT_DOUBLE_EQ(actual.powerPerRay, reference.powerPerRay);
    EXPECT_GT(photons.getPhotons().size(), 0U);
}

TEST(ScientificSurfacePower, SelectionAndRepeatedInteractions)
{
    InstanceNode first(nullptr), second(nullptr);
    SurfacePowerSelection selection;
    selection[&first][1] = 0; // front
    selection[&first][0] = 1; // back
    selection[&second][1] = 2; // front only
    std::vector<SurfacePowerCounts> counts(3);
    SurfacePowerTally tally{selection, counts};
    tally.record(&first, true, MaterialInteraction::SpecularReflection);
    tally.record(&first, true, MaterialInteraction::DiffuseReflection);
    tally.record(&first, false, MaterialInteraction::Transmission);
    tally.record(&second, false, MaterialInteraction::Absorbed); // unselected side
    tally.record(&first, false, MaterialInteraction::Absorbed);
    tally.record(&second, true, MaterialInteraction::Transmission);
    EXPECT_EQ(counts[0].incident(), 2U);
    EXPECT_EQ(counts[0].absorbed, 0U);
    EXPECT_EQ(counts[0].reflected, 2U);
    EXPECT_EQ(counts[0].transmitted, 0U);
    EXPECT_EQ(counts[1].incident(), 2U);
    EXPECT_EQ(counts[1].absorbed, 1U);
    EXPECT_EQ(counts[1].reflected, 0U);
    EXPECT_EQ(counts[1].transmitted, 1U);
    EXPECT_EQ(counts[2].incident(), 1U);
    EXPECT_EQ(counts[2].absorbed, 0U);
    EXPECT_EQ(counts[2].transmitted, 1U);

    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error)) << error.toStdString();
    SimulationSession session;
    auto input = lifecycleInput(scene.get(), 10UL);
    for (const std::vector<SurfacePowerTarget>& targets : {
        std::vector<SurfacePowerTarget>{{QStringLiteral("//Node"), true}},
        std::vector<SurfacePowerTarget>{{QStringLiteral("//Node/DoesNotExist"), false}},
        std::vector<SurfacePowerTarget>{{QStringLiteral("//Node/Shape"), true},
                                        {QStringLiteral("//Node/Shape"), true}},
        std::vector<SurfacePowerTarget>{{QString(), false}}}) {
        input.configuration.surfacePowerTargets = targets;
        EXPECT_FALSE(session.prepareHeadless(input, &error));
        EXPECT_FALSE(error.isEmpty());
        EXPECT_TRUE(session.result().surfacePower.empty());
    }

    // The same shape with two distinct, explicit sides is valid.
    input.configuration.surfacePowerTargets = {{QStringLiteral("//Node/Shape"), true},
                                               {QStringLiteral("//Node/Shape"), false}};
    ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
    ASSERT_TRUE(session.start(&error)) << error.toStdString();
    ASSERT_TRUE(session.waitForFinished(&error)) << error.toStdString();
    ASSERT_EQ(session.result().surfacePower.size(), 2U);
    EXPECT_TRUE(session.result().surfacePower[0].isFront);
    EXPECT_FALSE(session.result().surfacePower[1].isFront);

    auto* group = static_cast<SoGroup*>(scene.get()->getLayout()->getPart("group", false));
    ASSERT_NE(group, nullptr);
    ASSERT_EQ(group->getNumChildren(), 1);
    group->addChild(group->getChild(0)); // distinct occurrence, identical URL
    input.configuration.surfacePowerTargets = {{QStringLiteral("//Node/Shape"), true}};
    EXPECT_FALSE(session.prepareHeadless(input, &error));
    EXPECT_TRUE(error.contains("2 shape matches")) << error.toStdString();
    EXPECT_TRUE(session.result().surfacePower.empty());
}

TEST(ScientificTraceBaseline, HeadlessIsRepeatableAcrossIndependentScenes)
{
    for (const ulong rays : {1024UL, 20001UL}) {
        SCOPED_TRACE(rays);
        ScientificSignature first;
        ScientificSignature second;
        std::string error;
        ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false, &first, &error))
            << error;
        ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false, &second, &error))
            << error;
        expectValidTrace(first, rays);
        expectValidTrace(second, rays);
        expectEqualScience(first, second);
    }
}

TEST(ScientificTraceBaseline, GuiStylePreparationIsRepeatableWithoutWidgets)
{
    for (const ulong rays : {1024UL, 20001UL}) {
        SCOPED_TRACE(rays);
        ScientificSignature first;
        ScientificSignature second;
        std::string error;
        ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false, &first, &error))
            << error;
        ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false, &second, &error))
            << error;
        expectValidTrace(first, rays);
        expectValidTrace(second, rays);
        expectEqualScience(first, second);
    }
}

// Regression: GUI borrowed and headless owned preparation must independently
// compute identical analytical ray-tracing sun geometry.
TEST(ScientificTraceRegression, GuiStyleMatchesHeadless)
{
    for (const ulong rays : {1024UL, 20001UL}) {
        SCOPED_TRACE(rays);
        ScientificSignature gui;
        ScientificSignature headless;
        std::string error;
        ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false, &gui, &error))
            << error;
        ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false, &headless, &error))
            << error;
        expectEqualScience(gui, headless);
    }
}

// Regression: photon buffering exercises the other RayTracer propagation loop,
// without starting a file exporter. Keep checking equivalence during refactoring.
TEST(ScientificTraceRegression, PhotonRecordingPreservesScientificHits)
{
    ScientificSignature withoutRecording;
    ScientificSignature withRecording;
    std::string error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, 1024UL, false,
                          &withoutRecording, &error)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, 1024UL, true,
                          &withRecording, &error)) << error;
    EXPECT_GT(withRecording.recordedPhotonCount, 0U);
    expectEqualScience(withoutRecording, withRecording);
}

// Recording must not change terminal propagation histories or physical hits.
// Callback scheduling/order is intentionally not part of this contract.
TEST(ScientificPropagationSemantics, TerminalInteractionsPreserveHistoriesAcrossRecordingModes)
{
    constexpr ulong rays = 1024UL;  // exactly one worker chunk
    ScientificSignature noRecord, recorded;
    PropagationObservation noRecordEvents, recordedEvents;
    std::string error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false, &noRecord, &error,
                          ScientificScene::CylinderVacuum, kMasterSeed,
                          TrackerScenePreparation::GuiLifecycle, QString(), &noRecordEvents)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, true, &recorded, &error,
                          ScientificScene::CylinderVacuum, kMasterSeed,
                          TrackerScenePreparation::GuiLifecycle, QString(), &recordedEvents)) << error;
    expectEqualScience(noRecord, recorded);
    ASSERT_EQ(noRecordEvents.histories.size(), rays);
    ASSERT_EQ(recordedEvents.histories.size(), rays);
    expectSamePropagation(noRecordEvents, recordedEvents);
    EXPECT_GT(std::count_if(noRecordEvents.histories.begin(), noRecordEvents.histories.end(),
                             [](const auto& event) {
                                 return event.history.termination == RayTracerHistoryTermination::Surface;
                             }), 0);
    EXPECT_GT(recorded.recordedPhotonCount, 0U);
    EXPECT_TRUE(std::any_of(recordedEvents.photons.begin(), recordedEvents.photons.end(),
                            [](const auto& photon) {
                                return photon.id == 0 && photon.isFront;
                            }));
}

// Characterize current export-surface filtering: recording-mode terminal
// hits can be filtered while intermediate and unrecorded hits remain.
// This regression does not imply a preferred future callback API policy.
TEST(ScientificPropagationSemantics, FilteredExportSuppressesRecordedTerminalHits)
{
    constexpr ulong rays = 4096UL;
    const QString firstSurface = QStringLiteral("//Node/First/Shape");
    const std::string receiverSurface = "//Node/Receiver/Shape";
    ScientificSignature noRecord, recorded;
    PropagationObservation noRecordEvents, recordedEvents;
    std::string error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false, &noRecord, &error,
                          ScientificScene::SpecularTwoReflections, kMasterSeed,
                          TrackerScenePreparation::GuiLifecycle, firstSurface, &noRecordEvents)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, true, &recorded, &error,
                          ScientificScene::SpecularTwoReflections, kMasterSeed,
                          TrackerScenePreparation::GuiLifecycle, firstSurface, &recordedEvents)) << error;
    ASSERT_EQ(noRecordEvents.histories.size(), rays);
    ASSERT_EQ(recordedEvents.histories.size(), rays);
    expectSamePropagation(noRecordEvents, recordedEvents);
    EXPECT_EQ(hitsOnSurface(noRecord, "//Node/First/Shape"),
              hitsOnSurface(recorded, "//Node/First/Shape"));
    EXPECT_GT(hitsOnSurface(noRecord, receiverSurface), 0U);
    EXPECT_EQ(hitsOnSurface(recorded, receiverSurface), 0U);
    EXPECT_GT(hitsOnSurface(recorded, "//Node/Second/Shape"), 0U)
        << "Intermediate reflected hits remain visible despite export filtering.";
    ASSERT_FALSE(recordedEvents.photons.empty());
    for (const auto& photon : recordedEvents.photons) {
        EXPECT_EQ(photon.surfaceUrl, firstSurface);
        EXPECT_GT(photon.id, 0) << "Filtering must not renumber path interaction IDs.";
    }
}

// Atmospheric termination must preserve sampled segment distance and
// terminal geometry with or without recording, including escape paths.
TEST(ScientificPropagationSemantics, AirLossTerminalRecordsMatchWithRecording)
{
    constexpr ulong rays = 4096UL;
    ScientificSignature noRecord, recorded;
    PropagationObservation noRecordEvents, recordedEvents;
    std::string error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false, &noRecord, &error,
                          ScientificScene::FresnelTwoSurfaceExponentialAir, kMasterSeed,
                          TrackerScenePreparation::GuiLifecycle, QString(), &noRecordEvents)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, true, &recorded, &error,
                          ScientificScene::FresnelTwoSurfaceExponentialAir, kMasterSeed,
                          TrackerScenePreparation::GuiLifecycle, QString(), &recordedEvents)) << error;
    expectEqualScience(noRecord, recorded);
    ASSERT_EQ(noRecordEvents.histories.size(), rays);
    ASSERT_EQ(recordedEvents.histories.size(), rays);
    expectSamePropagation(noRecordEvents, recordedEvents);
    EXPECT_GT(noRecord.airTransmissionCalls, 0U);
    EXPECT_GT(std::count_if(noRecordEvents.histories.begin(), noRecordEvents.histories.end(),
                             [](const auto& event) {
                                 return event.history.termination == RayTracerHistoryTermination::Air;
                             }), 0);
}

// This stable two-surface Fresnel fixture exercises material continuation,
// a receiver, the borrowed GUI-style contract and owned headless preparation.
TEST(ScientificTraceExtended, FresnelTwoSurfaceIsRepeatableAndMatchesPaths)
{
    for (const ulong rays : {4096UL, 20001UL}) {
        SCOPED_TRACE(rays);
        ScientificSignature first;
        ScientificSignature repeated;
        ScientificSignature gui;
        std::string error;
        ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                              &first, &error, ScientificScene::FresnelTwoSurfaceVacuum)) << error;
        ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                              &repeated, &error, ScientificScene::FresnelTwoSurfaceVacuum)) << error;
        ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false,
                              &gui, &error, ScientificScene::FresnelTwoSurfaceVacuum)) << error;

        expectValidTrace(first, rays);
        expectValidTrace(gui, rays);
        EXPECT_GE(first.shapeInstanceCount, 2U);
        EXPECT_GT(first.hitCount, 0U);
        EXPECT_EQ(first.airTransmissionCalls, 0U);
        expectEqualScience(first, repeated);
        expectEqualScience(first, gui);
    }
}

TEST(ScientificTraceExtended, ExponentialAirIsExercisedAndMatchesPaths)
{
    constexpr ulong rays = 4096UL;
    ScientificSignature first;
    ScientificSignature repeated;
    ScientificSignature gui;
    std::string error;
    ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                          &first, &error, ScientificScene::FresnelTwoSurfaceExponentialAir)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                          &repeated, &error, ScientificScene::FresnelTwoSurfaceExponentialAir)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false,
                          &gui, &error, ScientificScene::FresnelTwoSurfaceExponentialAir)) << error;

    expectValidTrace(first, rays);
    EXPECT_GE(first.shapeInstanceCount, 2U);
    EXPECT_GT(first.hitCount, 0U);
    EXPECT_GT(first.airTransmissionCalls, 0U)
        << "A non-vacuum regression must exercise atmospheric transmission.";
    expectEqualScience(first, repeated);
    expectEqualScience(first, gui);
}

TEST(ScientificHitEvents, ExactMultisetDistinguishesWithinBinAndSurfaceChanges)
{
    EXPECT_EQ(coordinateBin(0.25), coordinateBin(0.75));
    const HitEvent original{
        "//Node/First/Shape", true,
        {std::bit_cast<std::uint64_t>(0.25), std::bit_cast<std::uint64_t>(0.5),
         std::bit_cast<std::uint64_t>(0.)}
    };
    HitEvent moved = original;
    moved.positionBits[0] = std::bit_cast<std::uint64_t>(0.75);
    EXPECT_FALSE(original == moved);
    HitEvent otherSurface = original;
    otherSurface.surfaceUrl = "//Node/Second/Shape";
    EXPECT_FALSE(original == otherSurface);
    HitEvent otherSide = original;
    otherSide.isFront = false;
    EXPECT_FALSE(original == otherSide);
}

TEST(ScientificTraceExtended, SpecularTwoReflectionsRepeatAndMatchPreparation)
{
    for (const ulong rays : {4096UL, 20001UL}) {
        SCOPED_TRACE(rays);
        ScientificSignature headless;
        ScientificSignature repeated;
        ScientificSignature gui;
        std::string error;
        ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                              &headless, &error, ScientificScene::SpecularTwoReflections)) << error;
        ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                              &repeated, &error, ScientificScene::SpecularTwoReflections)) << error;
        ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false,
                              &gui, &error, ScientificScene::SpecularTwoReflections)) << error;

        expectValidTrace(headless, rays);
        EXPECT_EQ(headless.shapeInstanceCount, 3U);
        EXPECT_GT(hitsOnSurface(headless, "//Node/First/Shape"), 0U);
        EXPECT_GT(hitsOnSurface(headless, "//Node/Second/Shape"), 0U);
        EXPECT_GT(hitsOnSurface(headless, "//Node/Receiver/Shape"), 0U);
        // Total callback events need not exceed rays launched: some rays miss
        // or terminate early. Recording tests below verify full bounce paths.
        expectEqualScience(headless, repeated);
        expectEqualScience(headless, gui);
    }
}

TEST(ScientificTraceExtended, SpecularRecordingPreservesExactEvents)
{
    constexpr ulong rays = 4096UL;
    ScientificSignature withoutRecording;
    ScientificSignature withRecording;
    std::string error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false,
                          &withoutRecording, &error,
                          ScientificScene::SpecularTwoReflections)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, true,
                          &withRecording, &error,
                          ScientificScene::SpecularTwoReflections)) << error;
    EXPECT_GT(withRecording.recordedPhotonCount, 0U);
    EXPECT_GT(withRecording.recordedTwoReflectionReceiverPaths, 0U)
        << "Expected at least one complete Sun -> First -> Second -> Receiver path."
        << "\nRecorded photons: " << withRecording.recordedPhotonCount
        << "\nFirst photons (id:surface):" << withRecording.recordedPhotonPreview;
    expectEqualScience(withoutRecording, withRecording);
}

TEST(ScientificTracker, OneAxisUpdateRotatesMirrorAndRespondsToSun)
{
    LoadedScene loaded;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(ScientificScene::TrackerOneAxis),
                                      &loaded, &error)) << error.toStdString();
    auto* sceneGroup = static_cast<SoGroup*>(loaded.get()->getLayout()->getPart("group", false));
    ASSERT_NE(sceneGroup, nullptr);
    auto* assembly = dynamic_cast<TSeparatorKit*>(sceneGroup->getChild(0));
    ASSERT_NE(assembly, nullptr);
    auto* assemblyGroup = static_cast<SoGroup*>(assembly->getPart("group", false));
    ASSERT_NE(assemblyGroup, nullptr);
    auto* tracker = dynamic_cast<TrackerKit*>(assemblyGroup->getChild(0));
    auto* primary = dynamic_cast<TSeparatorKit*>(assemblyGroup->getChild(1));
    ASSERT_NE(tracker, nullptr);
    ASSERT_NE(primary, nullptr);
    auto* target = dynamic_cast<TrackerTarget*>(tracker->target.getValue());
    auto* primaryTransform = dynamic_cast<TTransform*>(primary->getPart("transform", false));
    auto* sun = static_cast<SunPosition*>(
        loaded.get()->getPart("world.sun.position", false));
    ASSERT_NE(target, nullptr);
    ASSERT_NE(primaryTransform, nullptr);
    ASSERT_NE(sun, nullptr);

    // The GUI scene setup initializes this backlink before tracking.
    // Without it TrackerKit updates its target angle but silently skips
    // the primary transform in onSensor_target().
    loaded.get()->updateParents();
    ASSERT_EQ(tracker->m_parent, assembly);
    loaded.get()->updateTrackers();
    const auto trackedRevision = loaded.get()->getLayout()->getNodeId();
    loaded.get()->ensureTrackersCurrent();
    EXPECT_EQ(loaded.get()->getLayout()->getNodeId(), trackedRevision);
    const float initialAngle = target->angles.getValue()[0];
    SbVec3f axis;
    float radians = 0.f;
    primaryTransform->rotation.getValue().getValue(axis, radians);
    EXPECT_GT(std::abs(initialAngle), 1.f);
    EXPECT_GT(std::abs(radians), 0.01f);

    sun->azimuth.setValue(270.);
    loaded.get()->ensureTrackersCurrent();
    const float updatedAngle = target->angles.getValue()[0];
    EXPECT_GT(std::abs(updatedAngle - initialAngle), 1.f);

    tracker->enabled = false;
    sun->azimuth.setValue(90.);
    loaded.get()->updateTrackers();
    EXPECT_FLOAT_EQ(target->angles.getValue()[0], updatedAngle);
}

TEST(ScientificTracker, UpdatedSceneRepeatsAndMatchesPreparation)
{
    constexpr ulong rays = 4096UL;
    ScientificSignature headless;
    ScientificSignature repeated;
    ScientificSignature gui;
    std::string error;
    ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                          &headless, &error, ScientificScene::TrackerOneAxis)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                          &repeated, &error, ScientificScene::TrackerOneAxis)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false,
                          &gui, &error, ScientificScene::TrackerOneAxis)) << error;

    expectValidTrace(headless, rays);
    EXPECT_EQ(headless.shapeInstanceCount, 2U);
    EXPECT_GT(hitsOnSurface(headless, "//Node/TrackingAssembly/Primary/Shape"), 0U);
    EXPECT_GT(hitsOnSurface(headless, "//Node/Target/Shape"), 0U);
    expectEqualScience(headless, repeated);
    expectEqualScience(headless, gui);
}

TEST(ScientificTracker, HeadlessOptInMatchesGuiLifecycleAndDiffersFromLegacy)
{
    // Same fixture and master seed, separately loaded scenes. Only the
    // tracker-preparation policy changes; check complete hit event multisets.
    constexpr ulong rays = 20001UL;
    ScientificSignature gui;
    ScientificSignature headlessOptIn;
    ScientificSignature headlessRepeated;
    ScientificSignature legacy;
    ScientificSignature legacyRepeated;
    std::string error;

    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false,
                          &gui, &error, ScientificScene::TrackerOneAxis)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                          &headlessOptIn, &error, ScientificScene::TrackerOneAxis,
                          kMasterSeed, TrackerScenePreparation::HeadlessOptIn)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                          &headlessRepeated, &error, ScientificScene::TrackerOneAxis,
                          kMasterSeed, TrackerScenePreparation::HeadlessOptIn)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                          &legacy, &error, ScientificScene::TrackerOneAxis,
                          kMasterSeed, TrackerScenePreparation::AsLoaded)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                          &legacyRepeated, &error, ScientificScene::TrackerOneAxis,
                          kMasterSeed, TrackerScenePreparation::AsLoaded)) << error;

    expectValidTrace(gui, rays);
    expectValidTrace(legacy, rays);
    EXPECT_GT(hitsOnSurface(gui, "//Node/Target/Shape"), 0U);

    expectEqualScience(gui, headlessOptIn);
    expectEqualScience(headlessOptIn, headlessRepeated);

    // Do not silently migrate legacy default behavior or benchmark outputs.
    expectEqualScience(legacy, legacyRepeated);
    EXPECT_FALSE(legacy.hitEvents == gui.hitEvents)
        << "As-loaded headless unexpectedly matches the rotated GUI tracker.";
}

TEST(ScientificTracker, OptInPreservesNoTrackerScene)
{
    constexpr ulong rays = 4096UL;
    ScientificSignature legacy;
    ScientificSignature optIn;
    std::string error;
    ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                          &legacy, &error, ScientificScene::CylinderVacuum,
                          kMasterSeed, TrackerScenePreparation::AsLoaded)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::HeadlessOwned, rays, false,
                          &optIn, &error, ScientificScene::CylinderVacuum,
                          kMasterSeed, TrackerScenePreparation::HeadlessOptIn)) << error;
    expectValidTrace(legacy, rays);
    expectEqualScience(legacy, optIn);
}

TEST(ScientificTraceExtended, ExponentialAirPhotonRecordingPreservesHits)
{
    constexpr ulong rays = 4096UL;
    ScientificSignature withoutRecording;
    ScientificSignature withRecording;
    std::string error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false,
                          &withoutRecording, &error,
                          ScientificScene::FresnelTwoSurfaceExponentialAir)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, true,
                          &withRecording, &error,
                          ScientificScene::FresnelTwoSurfaceExponentialAir)) << error;

    EXPECT_GT(withoutRecording.airTransmissionCalls, 0U);
    EXPECT_GT(withRecording.recordedPhotonCount, 0U);
    expectEqualScience(withoutRecording, withRecording);
}

// Compare independent optical scene bounds with a correctly applied Coin3D
// action; the exact GUI production sizing call has a separate opt-in test.
TEST(ScientificTraceExtended, InventorSceneBoundingActionTraversesFixtures)
{
    for (ScientificScene scene : {ScientificScene::CylinderVacuum,
                                  ScientificScene::FresnelTwoSurfaceVacuum}) {
        SCOPED_TRACE(fixturePath(scene).toStdString());
        LoadedScene loaded;
        QString error;
        ASSERT_TRUE(SceneLoader::readFile(fixturePath(scene), &loaded, &error))
            << error.toStdString();
        ASSERT_NE(loaded.get()->getLayout(), nullptr);

        SoGetBoundingBoxAction action{SbViewportRegion()};
        action.apply(loaded.get()->getLayout());
        const SbBox3f sceneBox = action.getBoundingBox();
        ASSERT_FALSE(sceneBox.isEmpty());
        for (int axis = 0; axis < 3; ++axis) {
            const double minimum = sceneBox.getMin()[axis];
            const double maximum = sceneBox.getMax()[axis];
            EXPECT_TRUE(std::isfinite(minimum));
            EXPECT_TRUE(std::isfinite(maximum));
            EXPECT_GE(maximum, minimum);
        }

        SceneInstanceTree tree = SceneInstanceBuilder::build(loaded.get());
        ASSERT_NE(tree.layoutRoot, nullptr);
        tree.layoutRoot->updateTree(Transform::Identity);
        EXPECT_TRUE(tree.layoutRoot->getBox().isValid());
    }
}

// M0C: Both preparation entry points must overwrite any legacy/stale sun
// sizing with the same analytical bounds before computing cells and power.
TEST(ScientificSunSizing, GuiAndHeadlessUseIdenticalAnalyticalBounds)
{
    for (ScientificScene scene : {ScientificScene::CylinderVacuum,
                                  ScientificScene::FresnelTwoSurfaceVacuum}) {
        SCOPED_TRACE(fixturePath(scene).toStdString());
        LoadedScene guiScene;
        LoadedScene headlessScene;
        QString error;
        ASSERT_TRUE(SceneLoader::readFile(fixturePath(scene), &guiScene, &error))
            << error.toStdString();
        ASSERT_TRUE(SceneLoader::readFile(fixturePath(scene), &headlessScene, &error))
            << error.toStdString();

        SceneInstanceTree borrowed = SceneInstanceBuilder::build(guiScene.get());
        ASSERT_NE(borrowed.layoutRoot, nullptr);
        InstanceNode guiSun(nullptr);
        auto* guiSunKit = static_cast<SunKit*>(guiScene.get()->getPart("world.sun", false));
        auto* headlessSunKit = static_cast<SunKit*>(headlessScene.get()->getPart("world.sun", false));
        ASSERT_NE(guiSunKit, nullptr);
        ASSERT_NE(headlessSunKit, nullptr);

        // Deliberately corrupt only the old GUI sun bounding setup; the
        // production preparation must replace it with optical scene bounds.
        guiSunKit->setBox(Box3D(vec3d(-9., -9., -9.), vec3d(9., 9., 9.)));

        constexpr ulong rays = 4096UL;
        GuiTracePreparationInput guiInput;
        guiInput.scene = guiScene.get();
        guiInput.layoutRoot = borrowed.layoutRoot;
        guiInput.sunInstance = &guiSun;
        guiInput.configuration.rays = rays;
        guiInput.configuration.masterSeed = kMasterSeed;
        guiInput.configuration.sunWidthDivisions = kSunGridDivisions;
        guiInput.configuration.sunHeightDivisions = kSunGridDivisions;
        PreparedTraceContext guiContext;
        ASSERT_TRUE(TracePreparation::prepareGuiTrace(guiInput, &guiContext, &error))
            << error.toStdString();

        HeadlessTracePreparationInput headlessInput;
        headlessInput.scene = headlessScene.get();
        headlessInput.configuration.rays = rays;
        headlessInput.configuration.masterSeed = kMasterSeed;
        headlessInput.configuration.sunWidthDivisions = kSunGridDivisions;
        headlessInput.configuration.sunHeightDivisions = kSunGridDivisions;
        PreparedTraceContext headlessContext;
        ASSERT_TRUE(TracePreparation::prepareHeadlessTrace(headlessInput, &headlessContext, &error))
            << error.toStdString();

        auto* guiAperture = static_cast<SunAperture*>(guiSunKit->getPart("aperture", false));
        auto* headlessAperture = static_cast<SunAperture*>(headlessSunKit->getPart("aperture", false));
        ASSERT_NE(guiAperture, nullptr);
        ASSERT_NE(headlessAperture, nullptr);
        EXPECT_EQ(guiAperture->getCells(), headlessAperture->getCells());
        EXPECT_GT(guiAperture->getCells().size(), 0U);
        EXPECT_DOUBLE_EQ(guiContext.sunApertureArea(), headlessContext.sunApertureArea());
        EXPECT_DOUBLE_EQ(guiContext.powerPerRay(), headlessContext.powerPerRay());
        EXPECT_GT(guiContext.powerPerRay(), 0.);
    }
}

// M1: adapters must converge on shared geometry/sun setup while preserving
// borrowed GUI ownership and owned headless preparation progress.
TEST(ScientificTracePreparation, CommonPipelinePreservesAdapterContracts)
{
    LoadedScene guiScene;
    LoadedScene headlessScene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &guiScene, &error))
        << error.toStdString();
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &headlessScene, &error))
        << error.toStdString();

    SceneInstanceTree borrowedTree = SceneInstanceBuilder::build(guiScene.get());
    ASSERT_NE(borrowedTree.layoutRoot, nullptr);
    InstanceNode borrowedSun(nullptr);
    int synchronizeCalls = 0;

    GuiTracePreparationInput gui;
    gui.scene = guiScene.get();
    gui.layoutRoot = borrowedTree.layoutRoot;
    gui.sunInstance = &borrowedSun;
    gui.configuration.rays = 4096;
    gui.configuration.masterSeed = kMasterSeed;
    gui.synchronizeScene = [&synchronizeCalls] { ++synchronizeCalls; };

    PreparedTraceContext guiContext;
    ASSERT_TRUE(TracePreparation::prepareGuiTrace(gui, &guiContext, &error))
        << error.toStdString();
    EXPECT_EQ(synchronizeCalls, 1);
    EXPECT_EQ(guiContext.rays(), 4096UL);
    EXPECT_EQ(guiContext.photonBuffer(), nullptr);

    HeadlessTracePreparationInput headless;
    headless.scene = headlessScene.get();
    headless.configuration = gui.configuration;
    QStringList progress;
    headless.progress = [&progress](const QString& message) { progress << message; };

    PreparedTraceContext headlessContext;
    ASSERT_TRUE(TracePreparation::prepareHeadlessTrace(headless, &headlessContext, &error))
        << error.toStdString();
    EXPECT_EQ(headlessContext.rays(), 4096UL);
    EXPECT_EQ(headlessContext.photonBuffer(), nullptr);
    EXPECT_EQ(progress, (QStringList{
        QStringLiteral("Preparing scene."),
        QStringLiteral("Building ray-tracing instance tree."),
        QStringLiteral("Updating ray-tracing instance tree."),
        QStringLiteral("Sizing sun aperture."),
        QStringLiteral("Finding sun aperture cells.")
    }));

    auto* guiAperture = static_cast<SunAperture*>(
        guiScene.get()->getPart("world.sun.aperture", false));
    auto* headlessAperture = static_cast<SunAperture*>(
        headlessScene.get()->getPart("world.sun.aperture", false));
    ASSERT_NE(guiAperture, nullptr);
    ASSERT_NE(headlessAperture, nullptr);
    EXPECT_EQ(guiAperture->getCells(), headlessAperture->getCells());
    EXPECT_DOUBLE_EQ(guiContext.sunApertureArea(), headlessContext.sunApertureArea());
    EXPECT_DOUBLE_EQ(guiContext.irradiance(), headlessContext.irradiance());
    EXPECT_DOUBLE_EQ(guiContext.powerPerRay(), headlessContext.powerPerRay());
}

// M1.3: each caller provides effective values to the same prepared-scene
// contract. Compare borrowed GUI and owned headless state before tracing,
// including a non-default grid and opt-in tracker synchronization.
TEST(ScientificTracePreparation, EffectiveInputsAndDiagnosticMetadataMatchAcrossAdapters)
{
    struct Case
    {
        ScientificScene scene;
        int width;
        int height;
    };
    const std::array<Case, 3> cases = {{{ScientificScene::CylinderVacuum, 119, 121},
                                        {ScientificScene::SpecularTwoReflections, 200, 200},
                                        {ScientificScene::TrackerOneAxis, 200, 200}}};
    for (const Case& scenario : cases) {
        const QString path = fixturePath(scenario.scene);
        SCOPED_TRACE(path.toStdString());
        LoadedScene guiScene;
        LoadedScene headlessScene;
        QString error;
        ASSERT_TRUE(SceneLoader::readFile(path, &guiScene, &error)) << error.toStdString();
        ASSERT_TRUE(SceneLoader::readFile(path, &headlessScene, &error)) << error.toStdString();

        const bool tracker = scenario.scene == ScientificScene::TrackerOneAxis;
        if (tracker) {
            // Match the native GUI scene lifecycle; headless only updates
            // trackers when the caller explicitly opts in.
            guiScene.get()->updateParents();
            guiScene.get()->updateTrackers();
        }
        SceneInstanceTree borrowed = SceneInstanceBuilder::build(guiScene.get());
        ASSERT_NE(borrowed.layoutRoot, nullptr);
        InstanceNode guiSun(nullptr);

        SimulationConfig configuration;
        configuration.rays = 20001UL;
        configuration.masterSeed = kMasterSeed;
        configuration.sunWidthDivisions = scenario.width;
        configuration.sunHeightDivisions = scenario.height;

        GuiTracePreparationInput gui;
        gui.scene = guiScene.get();
        gui.layoutRoot = borrowed.layoutRoot;
        gui.sunInstance = &guiSun;
        gui.configuration = configuration;
        PreparedTraceContext guiContext;
        ASSERT_TRUE(TracePreparation::prepareGuiTrace(gui, &guiContext, &error))
            << error.toStdString();

        HeadlessTracePreparationInput headless;
        headless.scene = headlessScene.get();
        headless.configuration = configuration;
        headless.updateTrackers = tracker;
        PreparedTraceContext headlessContext;
        ASSERT_TRUE(TracePreparation::prepareHeadlessTrace(headless, &headlessContext, &error))
            << error.toStdString();

        const auto guiInputs = NativeTraceSignature::inputsForPreparedTrace(path, guiContext);
        const auto headlessInputs = NativeTraceSignature::inputsForPreparedTrace(path, headlessContext);
        EXPECT_EQ(guiContext.rays(), configuration.rays);
        EXPECT_EQ(headlessContext.rays(), configuration.rays);
        EXPECT_EQ(guiContext.configuration().masterSeed, kMasterSeed);
        EXPECT_EQ(headlessContext.configuration().masterSeed, kMasterSeed);
        EXPECT_EQ(guiInputs.sceneFile, path);
        EXPECT_EQ(guiInputs.sceneFile, headlessInputs.sceneFile);
        EXPECT_EQ(guiInputs.rays, headlessInputs.rays);
        EXPECT_EQ(guiInputs.seed, headlessInputs.seed);
        EXPECT_EQ(guiInputs.sunGridWidth, scenario.width);
        EXPECT_EQ(guiInputs.sunGridHeight, scenario.height);
        EXPECT_EQ(guiInputs.sunGridWidth, headlessInputs.sunGridWidth);
        EXPECT_EQ(guiInputs.sunGridHeight, headlessInputs.sunGridHeight);
        EXPECT_DOUBLE_EQ(guiInputs.apertureArea, headlessInputs.apertureArea);
        EXPECT_DOUBLE_EQ(guiInputs.irradiance, headlessInputs.irradiance);
        EXPECT_DOUBLE_EQ(guiInputs.powerPerRay, headlessInputs.powerPerRay);
        EXPECT_GT(guiInputs.powerPerRay, 0.);

        auto* guiAperture = static_cast<SunAperture*>(
            guiScene.get()->getPart("world.sun.aperture", false));
        auto* headlessAperture = static_cast<SunAperture*>(
            headlessScene.get()->getPart("world.sun.aperture", false));
        ASSERT_NE(guiAperture, nullptr);
        ASSERT_NE(headlessAperture, nullptr);
        EXPECT_EQ(guiAperture->getCells(), headlessAperture->getCells());

        RayTraceExecutorResult guiResult;
        RayTraceExecutorResult headlessResult;
        TracePreparation::initializeResult(guiContext, &guiResult);
        TracePreparation::initializeResult(headlessContext, &headlessResult);
        EXPECT_EQ(guiResult.chunkCount, 3ULL);
        EXPECT_EQ(guiResult.chunkCount, headlessResult.chunkCount);
        EXPECT_EQ(guiResult.chunkSize, headlessResult.chunkSize);
        EXPECT_DOUBLE_EQ(guiResult.powerPerRay, headlessResult.powerPerRay);
    }
}

TEST(ScientificGuiSeed, ParsesPortableDecimalInput)
{
    std::uint64_t seed = 99;
    EXPECT_TRUE(GuiTraceSeed::parseFixedSeed(QStringLiteral("0"), &seed));
    EXPECT_EQ(seed, 0ULL);
    EXPECT_TRUE(GuiTraceSeed::parseFixedSeed(QStringLiteral("123456789"), &seed));
    EXPECT_EQ(seed, 123456789ULL);
    EXPECT_TRUE(GuiTraceSeed::parseFixedSeed(QStringLiteral("4294967295"), &seed));
    EXPECT_EQ(seed, 4294967295ULL);

    for (const char* invalid : {"", "-1", " 123", "123 ", "1.5",
                                "0x10", "4294967296", "18446744073709551615"}) {
        seed = 99;
        EXPECT_FALSE(GuiTraceSeed::parseFixedSeed(QString::fromLatin1(invalid), &seed))
            << invalid;
        EXPECT_EQ(seed, 99ULL);
    }
    EXPECT_FALSE(GuiTraceSeed::parseFixedSeed(QStringLiteral("1"), nullptr));
}

TEST(ScientificGuiSeed, FixedSelectionDoesNotChangeAutomaticMode)
{
    int automaticCalls = 0;
    auto automaticSeed = [&automaticCalls] {
        ++automaticCalls;
        return std::uint64_t{17};
    };
    const std::optional<std::uint64_t> automatic;
    EXPECT_EQ(GuiTraceSeed::resolve(automatic, automaticSeed), 17ULL);
    EXPECT_EQ(automaticCalls, 1);
    EXPECT_EQ(GuiTraceSeed::resolve(std::optional<std::uint64_t>{0}, automaticSeed), 0ULL);
    EXPECT_EQ(GuiTraceSeed::resolve(std::optional<std::uint64_t>{123456789ULL}, automaticSeed),
              123456789ULL);
    EXPECT_EQ(automaticCalls, 1);
}

TEST(ScientificGuiSeed, FixedSeedRepeatsThroughGuiStylePreparation)
{
    const std::uint64_t selectedSeed = GuiTraceSeed::resolve(
        std::optional<std::uint64_t>{987654321ULL},
        [] { return std::uint64_t{17}; });
    ScientificSignature first;
    ScientificSignature second;
    std::string error;
    constexpr ulong rays = 20001UL;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false, &first, &error,
                          ScientificScene::CylinderVacuum, selectedSeed)) << error;
    ASSERT_TRUE(traceOnce(PreparationPath::GuiBorrowed, rays, false, &second, &error,
                          ScientificScene::CylinderVacuum, selectedSeed)) << error;
    expectValidTrace(first, rays);
    expectEqualScience(first, second);
}

#ifdef Q_OS_WIN
TEST(ScientificPluginPaths, WindowsBuildTreeIncludesMaterialPluginRoot)
{
    // TONATIUHPP_P1_CENTRAL_WIN_RUNTIME: shared executables are in
    // build/bin/<config>; scientific plugins are in its plugins/ subdir.
    const QDir pluginRoot(QString::fromUtf8(TONATIUHPP_SCIENTIFIC_PLUGIN_DIRECTORY));
    ASSERT_TRUE(pluginRoot.exists());

    const QString executableDir =
        pluginRoot.absoluteFilePath("..");
    const QString expected = QDir::cleanPath(pluginRoot.absolutePath());
    const QStringList searchPaths = TonatiuhCore::pluginSearchPaths(executableDir);

    bool found = false;
    for (const QString& directory : searchPaths) {
        if (QDir::cleanPath(QDir(directory).absolutePath()) == expected) {
            found = true;
            break;
        }
    }
    EXPECT_TRUE(found) << "Windows CMake application must find build/plugins: "
                       << expected.toStdString();
}
#endif

TEST(ScientificNativeTraceSignature, OrderIndependentAndSensitiveToCoordinates)
{
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    NativeTraceSignature::Inputs input;
    input.sceneFile = fixturePath();
    input.rays = 4;
    input.seed = kMasterSeed;
    input.sunGridWidth = 200;
    input.sunGridHeight = 200;
    input.apertureArea = 2.;
    input.irradiance = 1000.;
    input.powerPerRay = 500.;
    const RayTracerHit a{vec3d(0.25, 0.5, 0.125), nullptr, true};
    const RayTracerHit b{vec3d(0.75, 0.5, 0.125), nullptr, false};
    NativeTraceSignature first, reverse, changed;
    first.add(a);
    first.add(b);
    reverse.add(b);
    reverse.add(a);
    changed.add(a);
    changed.add(RayTracerHit{vec3d(0.751, 0.5, 0.125), nullptr, false});

    QString error;
    const QString p1 = temp.filePath("a.json");
    const QString p2 = temp.filePath("b.json");
    const QString p3 = temp.filePath("c.json");
    ASSERT_TRUE(first.write(p1, "native-gui", input, &error)) << error.toStdString();
    ASSERT_TRUE(reverse.write(p2, "headless-cli", input, &error)) << error.toStdString();
    ASSERT_TRUE(changed.write(p3, "headless-cli", input, &error)) << error.toStdString();

    auto read = [](const QString& path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    };
    const QJsonObject one = read(p1), two = read(p2), three = read(p3);
    ASSERT_FALSE(one.isEmpty());
    EXPECT_EQ(one.value("hit_sha256"), two.value("hit_sha256"));
    EXPECT_NE(one.value("hit_sha256"), three.value("hit_sha256"));
    EXPECT_EQ(one.value("scene_sha256"), two.value("scene_sha256"));
    EXPECT_EQ(one.value("hit_count").toString(), QStringLiteral("2"));
    NativeTraceSignature empty;
    EXPECT_FALSE(empty.write(temp.filePath("empty.json"), "headless-cli", input, &error));
    EXPECT_FALSE(NativeTraceSignature::validateRayCount(
        NativeTraceSignature::kMaxDiagnosticRays + 1, &error));
}

TEST(ScientificSimulationConfig, DefaultsAndValidation)
{
    SimulationConfig configuration;
    EXPECT_FALSE(HeadlessTracePreparationInput{}.updateTrackers);
    EXPECT_EQ(configuration.rays, 0UL);
    EXPECT_EQ(configuration.masterSeed, 0ULL);
    EXPECT_EQ(configuration.sunWidthDivisions, 200);
    EXPECT_EQ(configuration.sunHeightDivisions, 200);

    QString error;
    EXPECT_FALSE(configuration.validate(&error));
    EXPECT_EQ(error, QStringLiteral("Ray count must be greater than zero."));
    configuration.rays = 4096UL;
    configuration.sunWidthDivisions = 0;
    EXPECT_FALSE(configuration.validate(&error));
    EXPECT_EQ(error, QStringLiteral("Sun grid dimensions must be greater than zero."));
    configuration.sunWidthDivisions = 200;
    configuration.sunHeightDivisions = -1;
    EXPECT_FALSE(configuration.validate(&error));
    EXPECT_EQ(error, QStringLiteral("Sun grid dimensions must be greater than zero."));
    configuration.sunHeightDivisions = 200;
    EXPECT_TRUE(configuration.validate(&error));
    EXPECT_TRUE(error.isEmpty());
}

TEST(ScientificSimulationConfig, BothPreparationPathsRejectInvalidConfiguration)
{
    PreparedTraceContext context;
    GuiTracePreparationInput gui;
    HeadlessTracePreparationInput headless;
    QString error;
    EXPECT_FALSE(TracePreparation::prepareGuiTrace(gui, &context, &error));
    EXPECT_EQ(error, QStringLiteral("Ray count must be greater than zero."));
    EXPECT_FALSE(TracePreparation::prepareHeadlessTrace(headless, &context, &error));
    EXPECT_EQ(error, QStringLiteral("Ray count must be greater than zero."));
    gui.configuration.rays = 1UL;
    headless.configuration.rays = 1UL;
    gui.configuration.sunWidthDivisions = 0;
    headless.configuration.sunWidthDivisions = 0;
    EXPECT_FALSE(TracePreparation::prepareGuiTrace(gui, &context, &error));
    EXPECT_EQ(error, QStringLiteral("Sun grid dimensions must be greater than zero."));
    EXPECT_FALSE(TracePreparation::prepareHeadlessTrace(headless, &context, &error));
    EXPECT_EQ(error, QStringLiteral("Sun grid dimensions must be greater than zero."));
}

TEST(ScientificTracePreparation, VacuumExcludedAndExponentialRetained)
{
    LoadedScene loaded;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &loaded, &error))
        << error.toStdString();

    auto* vacuum = static_cast<AirTransmission*>(
        loaded.get()->getPart("world.air.transmission", false));
    ASSERT_NE(vacuum, nullptr);
    ASSERT_EQ(vacuum->getTypeId(), AirVacuum::getClassTypeId());
    EXPECT_EQ(TracePreparation::effectiveTracingAir(nullptr), nullptr);
    EXPECT_EQ(TracePreparation::effectiveTracingAir(vacuum), nullptr);

    // A non-vacuum atmosphere must retain its exact node and absorption.
    auto* atmosphere = new CountingExponentialAir;
    atmosphere->constant.setValue(0.35);
    ASSERT_TRUE(loaded.get()->setPart("world.air.transmission", atmosphere));
    auto* selected = static_cast<AirTransmission*>(
        loaded.get()->getPart("world.air.transmission", false));
    ASSERT_EQ(selected, atmosphere);
    EXPECT_EQ(TracePreparation::effectiveTracingAir(selected), selected);
    EXPECT_LT(selected->transmission(2.), 1.);
    const auto prepared = selected->prepareTransmission();
    ASSERT_NE(prepared, nullptr);
    const double original = prepared->transmission(2.);
    atmosphere->constant.setValue(0.1);
    EXPECT_DOUBLE_EQ(prepared->transmission(2.), original);
    EXPECT_NE(selected->transmission(2.), original);
}

// This exercises the REAL dynamically loaded MaterialSpecular plugin, not
// merely the standalone random-selection helper.
TEST(ScientificRouletteIntegration, RealSpecularPluginReflectsNinetyPercent)
{
    LoadedScene loaded;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(
        fixturePath(ScientificScene::SpecularTwoReflections), &loaded, &error))
        << error.toStdString();
    SceneInstanceTree tree = SceneInstanceBuilder::build(loaded.get());
    InstanceNode* first = findInstanceByUrl(
        tree.layoutRoot, QStringLiteral("//Node/First/Shape"));
    ASSERT_NE(first, nullptr);
    auto* kit = static_cast<TShapeKit*>(first->getNode());
    auto* material = static_cast<MaterialRT*>(kit->materialRT.getValue());
    ASSERT_NE(material, nullptr);
    auto* reflectivity = static_cast<SoSFDouble*>(material->getField("reflectivity"));
    auto* slope = static_cast<SoSFDouble*>(material->getField("slope"));
    ASSERT_NE(reflectivity, nullptr);
    ASSERT_NE(slope, nullptr);
    reflectivity->setValue(0.9);
    slope->setValue(0.);

    DifferentialGeometry dg;
    dg.point = vec3d(1., 2., 0.);
    dg.dpdu = vec3d(1., 0., 0.);
    dg.dpdv = vec3d(0., 1., 0.);
    dg.normal = vec3d(0., 0., 1.);
    dg.isFront = true;
    const Ray incoming(vec3d(1., 2., 1.), vec3d(0., 0., -1.));
    StandardRandom rng(123456789ULL);
    constexpr int samples = 200000;
    int reflections = 0;
    int badRays = 0;
    int badEvents = 0;
    for (int n = 0; n < samples; ++n) {
        Ray outgoing;
        const MaterialInteraction event = material->interact(incoming, dg, rng, outgoing);
        if (event == MaterialInteraction::SpecularReflection) {
            ++reflections;
            if (outgoing.origin != dg.point
                || outgoing.direction() != vec3d(0., 0., 1.))
                ++badRays;
        } else if (event != MaterialInteraction::Absorbed) {
            ++badEvents;
        }
    }
    EXPECT_EQ(badRays, 0);
    EXPECT_EQ(badEvents, 0);
    EXPECT_NEAR(static_cast<double>(reflections)/samples, 0.9, 0.004);
    reflectivity->setValue(1.1);
    Ray outgoing;
    EXPECT_THROW(material->interact(incoming, dg, rng, outgoing), std::domain_error);

    // The prepared BVH pins the numerical resource, not the mutable Coin
    // coefficients. Rebuilding captures the subsequent authored edit.
    reflectivity->setValue(1.);
    tree.layoutRoot->updateTree(Transform::Identity);
    const SceneBvh beforeEdit(tree.layoutRoot);
    const Transform& world = first->getTransform();
    const Ray probe(world.transformPoint(vec3d(0., 0., 1.)),
                    world.transformVector(vec3d(0., 0., -1.)));
    InstanceNode::Intersection oldHit;
    ASSERT_TRUE(beforeEdit.findNearestHit(probe, oldHit));
    ASSERT_EQ(oldHit.instance, first);
    ASSERT_NE(oldHit.preparedMaterial, nullptr);
    reflectivity->setValue(0.);
    const SceneBvh afterEdit(tree.layoutRoot);
    InstanceNode::Intersection newHit;
    ASSERT_TRUE(afterEdit.findNearestHit(probe, newHit));
    ASSERT_EQ(newHit.instance, first);
    ASSERT_NE(newHit.preparedMaterial, nullptr);
    const OpticalSurfaceFrame frame{dg.point, dg.dpdu, dg.dpdv, dg.normal};
    EXPECT_EQ(oldHit.preparedMaterial->interact(incoming, frame, rng, outgoing),
              MaterialInteraction::SpecularReflection);
    EXPECT_EQ(newHit.preparedMaterial->interact(incoming, frame, rng, outgoing),
              MaterialInteraction::Absorbed);

    // Keep the original conservative bounds and transforms so only the
    // authored profile changes. A previously prepared trace must still
    // see its old profile while a new trace captures the edit.
    auto* profile = dynamic_cast<ProfileBox*>(kit->profileRT.getValue());
    ASSERT_NE(profile, nullptr);
    const Ray offCenter(world.transformPoint(vec3d(0., 0.4, 1.)),
                        world.transformVector(vec3d(0., 0., -1.)));
    InstanceNode::Intersection wideHit;
    ASSERT_TRUE(beforeEdit.findNearestHit(offCenter, wideHit));
    ASSERT_EQ(wideHit.instance, first);
    profile->vSize = 0.1;
    const SceneBvh narrow(tree.layoutRoot);
    InstanceNode::Intersection pinnedHit, narrowHit;
    ASSERT_TRUE(beforeEdit.findNearestHit(offCenter, pinnedHit));
    EXPECT_EQ(pinnedHit.instance, first);
    EXPECT_EQ(vectorBits(pinnedHit.geometry.point), vectorBits(wideHit.geometry.point));
    EXPECT_FALSE(narrow.findNearestHit(offCenter, narrowHit) && narrowHit.instance == first);
}


TEST(ScientificSunSizing, SceneReleaseDropsOwnedSunNodeReferences)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error))
        << error.toStdString();
    auto* sun = static_cast<SunKit*>(scene.get()->getPart("world.sun", false));
    ASSERT_NE(sun, nullptr);
    const std::array<SoNode*, 3> nodes{
        sun->m_transform, sun->m_imageMaterial, sun->m_imageTexture
    };
    for (SoNode* node : nodes) {
        ASSERT_NE(node, nullptr);
        EXPECT_EQ(node->getRefCount(), 1);
    }
    // Hold one observer reference so the objects can safely be inspected
    // after their SunKit owner has been destroyed.
    for (SoNode* node : nodes)
        node->ref();
    scene.reset();
    for (SoNode* node : nodes) {
        EXPECT_EQ(node->getRefCount(), 1);
        node->unref();
    }
}

TEST(ScientificSunSizing, RepeatedPreparationPreservesOrderedApertureCells)
{
    LoadedScene scene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scene, &error))
        << error.toStdString();
    SceneInstanceTree tree = SceneInstanceBuilder::build(scene.get());
    ASSERT_NE(tree.layoutRoot, nullptr);
    InstanceNode sunInstance(nullptr);
    auto* sun = static_cast<SunKit*>(scene.get()->getPart("world.sun", false));
    ASSERT_NE(sun, nullptr);
    auto* aperture = static_cast<SunAperture*>(sun->getPart("aperture", false));
    ASSERT_NE(aperture, nullptr);

    GuiTracePreparationInput input;
    input.scene = scene.get();
    input.layoutRoot = tree.layoutRoot;
    input.sunInstance = &sunInstance;
    input.configuration.rays = 10000;
    input.configuration.masterSeed = kMasterSeed;
    input.configuration.sunWidthDivisions = kSunGridDivisions;
    input.configuration.sunHeightDivisions = kSunGridDivisions;

    std::vector<QPair<int, int>> referenceCells;
    double referenceArea = 0.;
    double referencePower = 0.;
    // Repeated aperture preparation in one live scene. Leak detection can
    // use this same test; equality alone is not a memory-leak measurement.
    int iterations = 32;
    if (qEnvironmentVariableIsSet("TONATIUHPP_APERTURE_STRESS_ITERATIONS")) {
        bool ok = false;
        iterations = qEnvironmentVariableIntValue("TONATIUHPP_APERTURE_STRESS_ITERATIONS", &ok);
        ASSERT_TRUE(ok);
        ASSERT_GT(iterations, 0);
    }
    for (int iteration = 0; iteration < iterations; ++iteration) {
        PreparedTraceContext context;
        ASSERT_TRUE(TracePreparation::prepareGuiTrace(input, &context, &error))
            << error.toStdString();
        ASSERT_FALSE(aperture->getCells().empty());
        if (iteration == 0) {
            referenceCells = aperture->getCells();
            referenceArea = context.sunApertureArea();
            referencePower = context.powerPerRay();
            ASSERT_GT(referenceArea, 0.);
            ASSERT_GT(referencePower, 0.);
            // A prepared trace owns its launch data even if the authored
            // aperture is refreshed before the context is consumed.
            const auto savedArea = context.sunApertureArea();
            const auto savedPower = context.powerPerRay();
            const double savedIrradiance = context.irradiance();
            auto* position = static_cast<SunPosition*>(sun->getPart("position", false));
            ASSERT_NE(position, nullptr);
            const double originalIrradiance = position->irradiance.getValue();
            aperture->setSize(-2., 2., -2., 2., 0.5);
            position->irradiance = originalIrradiance + 1.;
            EXPECT_DOUBLE_EQ(savedArea, context.sunApertureArea());
            EXPECT_DOUBLE_EQ(savedPower, context.powerPerRay());
            EXPECT_DOUBLE_EQ(savedIrradiance, context.irradiance());
            position->irradiance = originalIrradiance;
        } else {
            EXPECT_EQ(referenceCells, aperture->getCells());
            EXPECT_DOUBLE_EQ(referenceArea, context.sunApertureArea());
            EXPECT_DOUBLE_EQ(referencePower, context.powerPerRay());
        }
    }
}

TEST(ScientificFluxStatistics, ScaledPlanarGridAndIndependentSides)
{
    auto* kit = new TShapeKit;
    kit->ref();
    const auto releaseKit = [](TShapeKit* node) { node->unref(); };
    std::unique_ptr<TShapeKit, decltype(releaseKit)> owner(kit, releaseKit);
    auto* profile = static_cast<ProfileBox*>(kit->profileRT.getValue());
    ASSERT_NE(profile, nullptr);
    profile->uSize = 2.;
    profile->vSize = 2.;
    InstanceNode surface(kit);
    const Transform transform = Transform::scale(2., 3., 1.);
    surface.setTransform(transform);
    std::vector<Photon> photons;
    // 1,2,3,4 front-side hits, one back-side hit only.
    for (int r = 0; r < 2; ++r) {
        for (int c = 0; c < 2; ++c) {
            const vec3d point = transform.transformPoint(vec3d(r - 0.5, c - 0.5, 0.));
            for (int n = 0; n < 1 + 2*r + c; ++n)
                photons.emplace_back(1, point, &surface, true);
            if (r == 0 && c == 0)
                photons.emplace_back(1, point, &surface, false);
        }
    }
    FluxGridComputationResult front;
    QString error;
    ASSERT_TRUE(FluxGridComputation::calculate(photons, &surface, "front", 2, 2, 12.,
                                               &front, &error)) << error.toStdString();
    // Four 6 m2 cells; each photon carries 12 W.
    EXPECT_DOUBLE_EQ(front.gridArea, 24.);
    EXPECT_DOUBLE_EQ(front.powerTotal, 120.);
    EXPECT_DOUBLE_EQ(front.minimumFlux, 2.);
    EXPECT_DOUBLE_EQ(front.maximumFlux, 8.);
    EXPECT_DOUBLE_EQ(front.averageFlux, 5.);
    EXPECT_EQ(front.maximumFluxPos.x, 1);
    EXPECT_EQ(front.maximumFluxPos.y, 1);
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 2; ++c) {
            EXPECT_EQ(front.binsPhotons(r, c), 1 + 2*r + c);
            EXPECT_DOUBLE_EQ(front.binsFlux(r, c), 2.*(1 + 2*r + c));
        }

    FluxGridComputationResult back;
    ASSERT_TRUE(FluxGridComputation::calculate(photons, &surface, "back", 2, 2, 12.,
                                               &back, &error)) << error.toStdString();
    EXPECT_DOUBLE_EQ(back.powerTotal, 12.);
    EXPECT_DOUBLE_EQ(back.minimumFlux, 0.);
    EXPECT_DOUBLE_EQ(back.maximumFlux, 2.);
    EXPECT_DOUBLE_EQ(back.averageFlux, 0.5);
    EXPECT_EQ(back.maximumFluxPos.x, 0);
    EXPECT_EQ(back.maximumFluxPos.y, 0);

    FluxGridComputationResult zero;
    ASSERT_TRUE(FluxGridComputation::calculate({}, &surface, "front", 2, 2, 12.,
                                               &zero, &error)) << error.toStdString();
    EXPECT_DOUBLE_EQ(zero.powerTotal, 0.);
    EXPECT_DOUBLE_EQ(zero.minimumFlux, 0.);
    EXPECT_DOUBLE_EQ(zero.maximumFlux, 0.);
    EXPECT_DOUBLE_EQ(zero.averageFlux, 0.);
    EXPECT_EQ(zero.maximumFluxPos.x, 0);
    EXPECT_EQ(zero.maximumFluxPos.y, 0);
}

TEST(ScientificFluxStatistics, CurvedGridUsesCellAreaRatherThanPhotonPeak)
{
    auto* kit = new TShapeKit;
    kit->ref();
    const auto releaseKit = [](TShapeKit* node) { node->unref(); };
    std::unique_ptr<TShapeKit, decltype(releaseKit)> owner(kit, releaseKit);
    auto* sphere = new ShapeSphere;
    kit->shapeRT = sphere;
    auto* profile = static_cast<ProfileBox*>(kit->profileRT.getValue());
    ASSERT_NE(profile, nullptr);
    profile->uSize = 1.;
    profile->vSize = 2.8;
    InstanceNode surface(kit);
    surface.setTransform(Transform::Identity);

    const double du = 0.5;
    const double dv = 0.7;
    std::vector<Photon> photons;
    // More photons towards the equator, but smaller cells at high latitude.
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 4; ++c) {
            const vec3d point = sphere->getPoint(-0.5 + (r + 0.5)*du,
                                                 -1.4 + (c + 0.5)*dv);
            for (int n = 0; n < ((c == 0 || c == 3) ? 2 : 3); ++n)
                photons.emplace_back(1, point, &surface, true);
        }
    FluxGridComputationResult result;
    QString error;
    ASSERT_TRUE(FluxGridComputation::calculate(photons, &surface, "front", 2, 4, 10.,
                                               &result, &error)) << error.toStdString();
    double totalArea = 0., integratedPower = 0.;
    double trueMin = std::numeric_limits<double>::infinity(), trueMax = 0.;
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 4; ++c) {
            const double v0 = -1.4 + c*dv, v1 = v0 + dv;
            // Independent analytic area of the planar chordal trapezoid:
            // the two parallel latitude chords and their center separation.
            // This checks the existing numerical faceted area, not the
            // exact spherical surface integral.
            const double chord0 = 2.*std::cos(v0)*std::sin(du/2.);
            const double chord1 = 2.*std::cos(v1)*std::sin(du/2.);
            const double separation = std::hypot(
                std::cos(du/2.)*(std::cos(v1) - std::cos(v0)),
                std::sin(v1) - std::sin(v0));
            const double area = (chord0 + chord1)*separation/2.;
            const int count = (c == 0 || c == 3) ? 2 : 3;
            const double expected = count*10./area;
            EXPECT_EQ(result.binsPhotons(r, c), count);
            EXPECT_NEAR(result.binsFlux(r, c), expected, 1e-10);
            totalArea += area;
            integratedPower += result.binsFlux(r, c)*area;
            trueMin = std::min(trueMin, expected);
            trueMax = std::max(trueMax, expected);
        }
    EXPECT_DOUBLE_EQ(result.powerTotal, 200.);
    EXPECT_NEAR(integratedPower, 200., 1e-10);
    EXPECT_NEAR(result.gridArea, totalArea, 1e-12);
    EXPECT_NEAR(result.averageFlux, 200./totalArea, 1e-10);
    EXPECT_NEAR(result.minimumFlux, trueMin, 1e-10);
    EXPECT_NEAR(result.maximumFlux, trueMax, 1e-10);
    EXPECT_EQ(result.photonsMax, 3);
    EXPECT_EQ(result.binsPhotons(result.maximumFluxPos.x, result.maximumFluxPos.y), 2);
    EXPECT_DOUBLE_EQ(result.maximumFlux,
                     result.binsFlux(result.maximumFluxPos.x, result.maximumFluxPos.y));

    // Export both layouts from exactly the same nonuniform-area grid.
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString matrixPath = temp.filePath("sphere.txt");
    const QString coordsPath = temp.filePath("sphere.dat");
    ASSERT_TRUE(FluxAnalysisTsvWriter::write(matrixPath, result.binsFlux, result.box,
                                            false, &error)) << error.toStdString();
    ASSERT_TRUE(FluxAnalysisTsvWriter::write(coordsPath, result.binsFlux, result.box,
                                            true, &error)) << error.toStdString();
    QFile matrixFile(matrixPath), coordsFile(coordsPath);
    ASSERT_TRUE(matrixFile.open(QIODevice::ReadOnly));
    ASSERT_TRUE(coordsFile.open(QIODevice::ReadOnly));
    const auto matrix = matrixFile.readAll().split('\n');
    const auto coords = coordsFile.readAll().split('\n');
    ASSERT_EQ(matrix.size(), 3);
    ASSERT_EQ(coords.size(), 10);
    EXPECT_EQ(coords.first(), QByteArray("x(m)\ty(m)\tFlux(W/m2)"));
    double exportedPower = 0.;
    for (int r = 0; r < 2; ++r) {
        const auto cells = matrix[r].split('\t');
        ASSERT_EQ(cells.size(), 5);
        EXPECT_TRUE(cells.last().isEmpty());
        for (int c = 0; c < 4; ++c) {
            bool ok = false;
            const double flux = cells[c].toDouble(&ok);
            ASSERT_TRUE(ok);
            EXPECT_DOUBLE_EQ(flux, result.binsFlux(r, c));
            const auto fields = coords[1 + 4*r + c].split('\t');
            ASSERT_EQ(fields.size(), 3);
            EXPECT_NEAR(fields[0].toDouble(&ok), -0.5 + (r + 0.5)*du, 1e-14);
            ASSERT_TRUE(ok);
            EXPECT_NEAR(fields[1].toDouble(&ok), -1.4 + (c + 0.5)*dv, 1e-14);
            ASSERT_TRUE(ok);
            EXPECT_DOUBLE_EQ(fields[2].toDouble(&ok), flux);
            ASSERT_TRUE(ok);
            // Independent area again, rather than a constant cell area.
            const double v0 = -1.4 + c*dv, v1 = v0 + dv;
            const double area = (std::cos(v0) + std::cos(v1))*std::sin(du/2.)
                * std::hypot(std::cos(du/2.)*(std::cos(v1)-std::cos(v0)),
                             std::sin(v1)-std::sin(v0));
            exportedPower += flux*area;
        }
    }
    EXPECT_NEAR(exportedPower, 200., 1e-10);
}

TEST(ScientificFluxStatistics, CurvedScriptExportMatchesRecordedGrid)
{
    LoadedScene scriptScene, referenceScene;
    QString error;
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &scriptScene, &error))
        << error.toStdString();
    ASSERT_TRUE(SceneLoader::readFile(fixturePath(), &referenceScene, &error))
        << error.toStdString();
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    ScriptFluxAnalysisRequest request;
    request.surfaceURL = "//Node/Shape";
    request.surfaceSide = "front";
    request.rays = 20001;
    request.heightDivisions = 12;
    request.widthDivisions = 4;
    request.sunWidthDivisions = kSunGridDivisions;
    request.sunHeightDivisions = kSunGridDivisions;
    request.masterSeed = kMasterSeed;
    request.saveCoordinates = false;
    request.fileName = temp.filePath("cylinder.txt");
    ASSERT_TRUE(HeadlessScriptFluxBackend::run(scriptScene.get(), request, &error))
        << error.toStdString();

    // Independent recording run with the identical effective scientific inputs.
    SceneInstanceTree tree = SceneInstanceBuilder::build(referenceScene.get());
    ASSERT_NE(tree.layoutRoot, nullptr);
    InstanceNode* target = tree.layoutRoot->childAt(0);
    ASSERT_NE(target, nullptr);
    ASSERT_EQ(target->getURL(), request.surfaceURL);
    PhotonsBuffer photons(0);
    HeadlessTracePreparationInput input;
    input.scene = referenceScene.get();
    input.photonBuffer = &photons;
    input.updateTrackers = true;
    input.borrowedInstanceTree = &tree;
    input.exportSurfaceUrls = {request.surfaceURL};
    input.configuration.rays = request.rays;
    input.configuration.masterSeed = kMasterSeed;
    input.configuration.sunWidthDivisions = kSunGridDivisions;
    input.configuration.sunHeightDivisions = kSunGridDivisions;
    SimulationSession session;
    ASSERT_TRUE(session.prepareHeadless(input, &error)) << error.toStdString();
    ASSERT_TRUE(session.start(&error)) << error.toStdString();
    ASSERT_TRUE(session.waitForFinished(&error)) << error.toStdString();
    ASSERT_EQ(session.state(), SimulationSession::State::Completed);
    ASSERT_EQ(session.result().raysTraced, request.rays);
    FluxGridComputationResult grid;
    ASSERT_TRUE(FluxGridComputation::calculate(photons.getPhotons(), target, "front",
        request.heightDivisions, request.widthDivisions, session.result().powerPerRay,
        &grid, &error)) << error.toStdString();
    ASSERT_GT(grid.powerTotal, 0.);
    // Independently integrate the numerical cylindrical facets using the
    // world-space circumferential chord and axial step. Use the actual Coin
    // transform rather than assuming exact decimal scale/rotation inputs.
    const double du = grid.box.size().x / request.heightDivisions;
    const double dv = grid.box.size().y / request.widthDivisions;
    const vec3d axis = target->getTransform().transformVector(vec3d(0., 0., dv));

    QFile file(request.fileName);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto rows = file.readAll().split('\n');
    ASSERT_EQ(rows.size(), request.heightDivisions + 1);
    double integratedPower = 0., totalArea = 0.;
    for (int r = 0; r < request.heightDivisions; ++r) {
        const double u0 = grid.box.min().x + r*du, u1 = u0 + du;
        const vec3d chord = target->getTransform().transformVector(
            vec3d(std::cos(u1)-std::cos(u0), std::sin(u1)-std::sin(u0), 0.));
        const double area = std::hypot(chord.y*axis.z - chord.z*axis.y,
            chord.z*axis.x - chord.x*axis.z, chord.x*axis.y - chord.y*axis.x);
        totalArea += area*request.widthDivisions;
        const auto cells = rows[r].split('\t');
        ASSERT_EQ(cells.size(), request.widthDivisions + 1);
        for (int c = 0; c < request.widthDivisions; ++c) {
            bool ok = false;
            const double flux = cells[c].toDouble(&ok);
            ASSERT_TRUE(ok);
            EXPECT_DOUBLE_EQ(flux, grid.binsFlux(r, c));
            integratedPower += flux*area;
        }
    }
    EXPECT_NEAR(totalArea, grid.gridArea, 1e-12);
    EXPECT_NEAR(integratedPower, grid.powerTotal, 1e-10*grid.powerTotal);
}

namespace
{
struct DelayQueueProbe
{
    std::vector<int>* order;
    int id;
    bool rescheduleOnce = false;
};

void recordDelaySensor(void* data, SoSensor* sensor)
{
    auto* probe = static_cast<DelayQueueProbe*>(data);
    probe->order->push_back(probe->id);
    if (probe->rescheduleOnce) {
        probe->rescheduleOnce = false;
        sensor->schedule();
    }
}
}

TEST(ScientificCoinDelayQueue, PreservesPriorityFifoCancellationAndReprioritization)
{
    auto* manager = SoDB::getSensorManager();
    std::vector<int> order;
    DelayQueueProbe a{&order, 1}, b{&order, 2}, c{&order, 3};
    DelayQueueProbe d{&order, 4}, e{&order, 5}, f{&order, 6};
    SoOneShotSensor first(recordDelaySensor, &a);
    SoOneShotSensor second(recordDelaySensor, &b);
    SoOneShotSensor earlier(recordDelaySensor, &c);
    SoOneShotSensor cancelled(recordDelaySensor, &d);
    SoOneShotSensor changed(recordDelaySensor, &e);
    SoOneShotSensor immediate(recordDelaySensor, &f);
    first.setPriority(100);
    second.setPriority(100);
    earlier.setPriority(50);
    cancelled.setPriority(100);
    changed.setPriority(200);
    immediate.setPriority(0);
    first.schedule();
    earlier.schedule();
    cancelled.schedule();
    second.schedule();
    changed.schedule();
    cancelled.unschedule();
    changed.setPriority(100);
    immediate.schedule();
    manager->processDelayQueue(TRUE);
    EXPECT_EQ(order, (std::vector<int>{6, 3, 1, 2, 5}));
    EXPECT_FALSE(cancelled.isScheduled());
}

TEST(ScientificCoinDelayQueue, PreservesIdleAndReschedulingSemantics)
{
    auto* manager = SoDB::getSensorManager();
    std::vector<int> order;
    DelayQueueProbe a{&order, 1, true}, b{&order, 2};
    SoOneShotSensor repeat(recordDelaySensor, &a);
    SoIdleSensor idle(recordDelaySensor, &b);
    repeat.setPriority(50);
    idle.setPriority(100);
    repeat.schedule();
    idle.schedule();
    manager->processDelayQueue(FALSE);
    EXPECT_EQ(order, (std::vector<int>{1}));
    EXPECT_TRUE(repeat.isScheduled());
    EXPECT_TRUE(idle.isScheduled());
    manager->processDelayQueue(TRUE);
    EXPECT_EQ(order, (std::vector<int>{1, 1, 2}));
    EXPECT_FALSE(repeat.isScheduled());
    EXPECT_FALSE(idle.isScheduled());
}

TEST(ScientificCoinDelayQueue, PreservesLargeEqualPriorityQueue)
{
    auto* manager = SoDB::getSensorManager();
    constexpr int count = 10000;
    std::vector<int> order;
    order.reserve(count);
    std::vector<DelayQueueProbe> probes;
    probes.reserve(count);
    std::vector<std::unique_ptr<SoOneShotSensor>> sensors;
    sensors.reserve(count);
    for (int i = 0; i < count; ++i) {
        probes.push_back(DelayQueueProbe{&order, i});
        auto sensor = std::make_unique<SoOneShotSensor>(recordDelaySensor, &probes.back());
        sensor->setPriority(100);
        sensor->schedule();
        sensors.push_back(std::move(sensor));
    }
    manager->processDelayQueue(TRUE);
    ASSERT_EQ(order.size(), static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
        ASSERT_EQ(order[i], i);
}

static void compareIndependentProject(const QString& file, bool actualField, bool active,
                                      const QString& receiverPath = {})
{
    // Geometry/frame differences are bounded in metres or unit-vector
    // components, not rounded into an artificial exact hit signature.
    constexpr double areaRelativeTolerance=.02;
    const ulong rays=active && actualField?100000:20000;
    constexpr double terminalFractionTolerance=.02;
    const double placementTolerance=actualField?1e-3:(active?1e-4:1e-5);
    SCOPED_TRACE(file.toStdString());
    QString error;
    using Policy=ScientificProjectReader::TrackerPolicy;
    auto native=ScientificProjectReader::read(file,&error,active?Policy::UpdateTrackers:
        (actualField?Policy::UseStoredPlacements:Policy::Reject));
    ASSERT_TRUE(native) << error.toStdString();
    LoadedScene legacy;
    ASSERT_TRUE(SceneLoader::readFile(file,&legacy,&error)) << error.toStdString();
    if (active) {
        legacy.get()->updateParents();
        legacy.get()->updateTrackers();
        ASSERT_TRUE(native->trackerInputs());
        ASSERT_FALSE(native->trackerInputs()->empty());
        if (actualField) ASSERT_EQ(native->trackerInputs()->size(),1971u);
    }
    auto tree=SceneInstanceBuilder::build(legacy.get());
    ASSERT_NE(tree.layoutRoot,nullptr);
    SceneLayoutAdapter layout(tree.layoutRoot,SceneLayoutAdapter::Placement::ResolveLocal);
    layout.resolveAndProject(Transform::Identity);
    auto* sun=static_cast<SunKit*>(legacy.get()->getPart("world.sun",false));
    ASSERT_NE(sun,nullptr);
    sun->setBox(layout.layout().bounds());
    auto* sp=static_cast<SunPosition*>(sun->getPart("position",false));
    auto* distribution=static_cast<SunShape*>(sun->getPart("shape",false));
    auto* aperture=static_cast<SunAperture*>(sun->getPart("aperture",false));
    ASSERT_NE(sp,nullptr);
    ASSERT_NE(distribution,nullptr);
    ASSERT_NE(aperture,nullptr);
    ScientificWorld world;
    world.worldToSun=sun->worldToSun();
    world.irradiance=sp->irradiance.getValue();
    world.solar=distribution->prepareDistribution();
    world.disabledPaths=QString(aperture->disabledNodes.getValue().getString()).split(";",Qt::SkipEmptyParts);
    layout.document().setWorld(std::move(world));
    auto oldIllum=layout.document().prepareResolvedIllumination(
        200,200,tgf::makeTransform(sun->m_transform));
    ASSERT_TRUE(oldIllum);
    SceneBvh oldBvh(layout);
    auto prepared=native->prepare(200,200);
    ASSERT_EQ(native->layout().size(),layout.layout().size());
    ASSERT_EQ(prepared.scene->shapeCount(),oldBvh.preparedScene().shapeCount());
    for (std::size_t i=0;i<native->layout().size();++i) {
        const auto& a=native->layout().node(i);
        const auto& b=layout.layout().node(i);
        EXPECT_EQ(a.path,b.path);
        EXPECT_EQ(a.kind,b.kind);
        if (a.kind==ScientificLayout::Kind::Other) continue;
        for (int axis=0;axis<3;++axis) {
            EXPECT_NEAR(a.worldBox.min()[axis],b.worldBox.min()[axis],placementTolerance);
            EXPECT_NEAR(a.worldBox.max()[axis],b.worldBox.max()[axis],placementTolerance);
        }
        for (const vec3d point : {vec3d::Zero,vec3d::UnitX,vec3d::UnitY,vec3d::UnitZ})
            EXPECT_LT((a.worldTransform(point)-b.worldTransform(point)).norm(),placementTolerance);
    }
    EXPECT_EQ(prepared.illumination.irradiance,oldIllum->irradiance);
    EXPECT_LT((prepared.illumination.launchTransform.transformVector(vec3d::UnitZ)-
               oldIllum->launchTransform.transformVector(vec3d::UnitZ)).norm(),placementTolerance);
    const double legacyArea=oldIllum->aperture.getArea();
    ASSERT_GT(legacyArea,0.);
    EXPECT_NEAR(prepared.illumination.aperture.getArea(),legacyArea,
                legacyArea*areaRelativeTolerance);
    OccurrenceId receiverId=NoOccurrence;
    if (!receiverPath.isEmpty()) {
        const auto leaves=native->layout().traceLeaves();
        for (std::size_t i=0;i<leaves.size();++i)
            if (native->layout().node(leaves[i]).path==receiverPath) receiverId=i+2;
        ASSERT_NE(receiverId,NoOccurrence);
    }
    std::uint64_t receivedNative=0,receivedLegacy=0;
    StandardRandom r1(12345),r2(12345);
    ScientificRayTracer t1(*prepared.scene,SunOccurrence,prepared.illumination.aperture,
        prepared.illumination.launchTransform,prepared.illumination.solar.get(),
        prepared.illumination.air.get(),&r1,{}, {},nullptr,{}, {},0,
        [&](OccurrenceId id,bool,MaterialInteraction interaction) {
            if (id==receiverId && interaction==MaterialInteraction::Absorbed) ++receivedNative;
        });
    ScientificRayTracer t2(oldBvh.preparedScene(),SunOccurrence,oldIllum->aperture,
        oldIllum->launchTransform,oldIllum->solar.get(),oldIllum->air.get(),&r2,{}, {},nullptr,{}, {},0,
        [&](OccurrenceId id,bool,MaterialInteraction interaction) {
            if (id==receiverId && interaction==MaterialInteraction::Absorbed) ++receivedLegacy;
        });
    t1(rays);
    t2(rays);
    const auto a=t1.energyBudget(), b=t2.energyBudget();
    ASSERT_TRUE(a.matches(rays));
    ASSERT_TRUE(b.matches(rays));
    EXPECT_NEAR(double(a.surfaceAbsorbed),double(b.surfaceAbsorbed),rays*terminalFractionTolerance);
    EXPECT_NEAR(double(a.escaped),double(b.escaped),rays*terminalFractionTolerance);
    EXPECT_EQ(a.airAbsorbed,b.airAbsorbed);
    const double nativePower=prepared.illumination.aperture.getArea()*
        prepared.illumination.irradiance*double(a.surfaceAbsorbed)/rays;
    const double legacyPower=legacyArea*oldIllum->irradiance*double(b.surfaceAbsorbed)/rays;
    // Total absorbed power across all surfaces (not receiver flux).
    EXPECT_NEAR(nativePower,legacyPower,legacyArea*oldIllum->irradiance*.04);
    if (receiverId!=NoOccurrence) {
        ASSERT_GT(receivedLegacy,0u);
        ASSERT_GT(receivedNative,0u);
        EXPECT_NEAR(double(receivedNative),double(receivedLegacy),rays*terminalFractionTolerance);
        const double pn=prepared.illumination.aperture.getArea()*prepared.illumination.irradiance*
            double(receivedNative)/rays;
        const double pl=legacyArea*oldIllum->irradiance*double(receivedLegacy)/rays;
        EXPECT_NEAR(pn,pl,pl*.03);
        std::cout << "Native/legacy receiver " << receiverPath.toStdString()
                  << ": absorbed " << receivedNative << "/" << receivedLegacy
                  << "; power W " << pn << "/" << pl << '\n';
    }
    std::cout << "Native/legacy " << QFileInfo(file).fileName().toStdString()
              << ": aperture area "<<prepared.illumination.aperture.getArea()
              << "/"<<legacyArea<<"; absorbed "<<a.surfaceAbsorbed<<"/"<<b.surfaceAbsorbed
              << "; total absorbed W "<<nativePower<<"/"<<legacyPower<<'\n';
}

TEST(ScientificProjectInterpretation, IndependentStaticFixturesMatchLegacyPhysicalInputs)
{
    const QString field=QFileInfo(fixturePath()).absoluteDir().filePath("benchmark_heliostat_field_v1.tnhpp");
    for (const QString& file : {fixturePath(ScientificScene::CylinderVacuum),
         fixturePath(ScientificScene::FresnelTwoSurfaceVacuum),
         fixturePath(ScientificScene::SpecularTwoReflections),field})
        compareIndependentProject(file,file==field,false);
}

TEST(ScientificProjectInterpretation, IndependentTrackingMatchesLegacyPhysicalInputs)
{
    const QString oneAxis=fixturePath(ScientificScene::TrackerOneAxis);
    const QDir examples=QFileInfo(fixturePath()).absoluteDir();
    const QString twoAxes=examples.filePath("../trackers/heliostats/heliostat-aiming.tnhpp");
    const QString field=examples.filePath("benchmark_heliostat_field_v1.tnhpp");
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    // Test copies only. Never rewrite a repository project or reference grid.
    auto variant=[&](const QString& file,const QString& name,
                     const QByteArray& from,const QByteArray& to,
                     const QByteArray& from2={},const QByteArray& to2={}) -> QString {
        QFile input(file);
        if (!input.open(QIODevice::ReadOnly)) return {};
        QByteArray bytes=input.readAll();
        if (!bytes.contains(from) || (!from2.isEmpty() && !bytes.contains(from2))) return {};
        bytes.replace(from,to);
        if (!from2.isEmpty()) bytes.replace(from2,to2);
        const QString path=temporary.filePath(name);
        QFile output(path);
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes)!=bytes.size()) return {};
        output.close();
        return path;
    };
    const QString local=variant(oneAxis,"one-axis-local.tnhpp","aimingType global","aimingType local");
    const QString drives=variant(twoAxes,"two-axes-drives.tnhpp","TrackerArmature2A","TrackerArmature2AwD");
    const QString movedField=variant(field,"field-changed-sun.tnhpp","azimuth 180","azimuth 170",
                                     "elevation 67","elevation 60");
    ASSERT_FALSE(local.isEmpty());
    ASSERT_FALSE(drives.isEmpty());
    ASSERT_FALSE(movedField.isEmpty());
    compareIndependentProject(oneAxis,false,true,"//Node/Target/Shape");
    compareIndependentProject(local,false,true);
    compareIndependentProject(twoAxes,false,true);
    compareIndependentProject(drives,false,true);
    compareIndependentProject(movedField,true,true,
        "//Node/Plant/ReceiverGroup/InputAperture/InputApertureRotationX/Shape");
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);

    TonatiuhCore::initializeCoin();
    CorePluginRegistry plugins;
    // Use the known build-tree plugin root regardless of test executable
    // placement on Windows, macOS or Linux.
    plugins.loadScenePlugins({QString::fromUtf8(TONATIUHPP_SCIENTIFIC_PLUGIN_DIRECTORY)});
    TonatiuhCore::setProjectSearchPaths(fixturePath());
    return RUN_ALL_TESTS();
}
