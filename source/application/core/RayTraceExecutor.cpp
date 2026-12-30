#include "RayTraceExecutor.h"
#include "core/TracePreparation.h"
#include "libraries/random/StandardRandom.h"
#include "kernel/run/InstanceNode.h"
#include "kernel/run/RayTracer.h"
#include <exception>

RayTraceExecution RayTraceExecutor::start(PreparedTraceContext&& context)
{
    RayTraceExecution failed;
    if (!context.m_layoutRoot || !context.m_sunInstance || !context.m_illumination
        || !context.m_illumination->solar || context.m_configuration.rays == 0) {
        failed.errorMessage = "RayTraceExecutor requires a valid prepared trace context.";
        return failed;
    }
    if (isRunning()) {
        failed.errorMessage = "RayTraceExecutor already has an active execution.";
        return failed;
    }
    try {
        struct TraceChunkRunner
        {
            QMutex* photonMutex;
            std::shared_ptr<PreparedTraceContext> workerContext;

            RayEnergyBudget operator()(StandardRandom& random, qulonglong firstRay, ulong raysThisChunk,
                                       std::vector<SurfacePowerCounts>& counts, std::atomic_bool& exportFailed) const
            {
                SurfacePowerTally tally{workerContext->m_surfacePowerSelection, counts};
                RayTracer tracer(*workerContext->m_sceneBvh,
                                 workerContext->m_sunInstance,
                                 workerContext->m_illumination->aperture,
                                 workerContext->m_illumination->launchTransform,
                                 workerContext->m_illumination->solar.get(),
                                 workerContext->m_illumination->air.get(),
                                 &random,
                                 workerContext->m_photonBuffer,
                                 workerContext->m_photonBuffer ? photonMutex : nullptr,
                                 workerContext->m_exportSurfaceList,
                                 &exportFailed,
                                 workerContext->m_hitCallback,
                                 workerContext->m_historyCallback,
                                 firstRay,
                                 counts.empty() ? nullptr : &tally);
                tracer(raysThisChunk);
                return tracer.energyBudget();
            }
        };

        auto prepared = std::make_shared<PreparedTraceContext>(std::move(context));
        auto execution = m_executor.start(prepared->m_configuration.rays,
            prepared->m_configuration.masterSeed, prepared->m_configuration.surfacePowerTargets.size(),
            TraceChunkRunner{&m_photonBufferMutex, prepared});
        return RayTraceExecution(std::move(execution), std::move(prepared));
    } catch (const std::exception& error) {
        failed.errorMessage = QString("Could not start ray tracing: %1").arg(error.what());
    } catch (...) {
        failed.errorMessage = "Could not start ray tracing because an unknown exception was raised.";
    }
    return failed;
}
