#pragma once
#include "core/FluxGridAccumulator.h"
#include "libraries/simulation/ScientificRayTracer.h"
#include <mutex>
#include <memory>

class QWidget;

// One selected oriented scientific surface; the callback records only real
// optical hits. The shape lifetime is held independently of the GUI revision.
struct NativeFluxCapture {
    OccurrenceId id=NoOccurrence;
    bool front=true;
    QString path,error;
    std::shared_ptr<const SurfaceGeometry> shape;
    FluxGridComputation::Accumulator grid;
    std::mutex mutex;
    void add(const ScientificRayHit& hit) {
        if (hit.surface!=id || hit.isFront!=front) return;
        const std::lock_guard lock(mutex);
        if (error.isEmpty()) grid.add(hit.position,&error);
    }
};
struct CaptureFluxHit {
    std::shared_ptr<NativeFluxCapture> capture;
    void operator()(const ScientificRayHit& hit) const { capture->add(hit); }
};
void showNativeFlux(QWidget* parent,const FluxGridComputationResult& result,const QString& path,bool front);
