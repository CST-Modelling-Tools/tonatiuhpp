#pragma once
#include "../RayOverlay.h"
class SoSeparator;
namespace native_extraction {
// Read only the exact display graph produced by trf::DrawRays. No access
// to the scientific photon buffer (including its exporter) is needed.
visualization::RayOverlay readRayOverlay(const SoSeparator& root);
}
