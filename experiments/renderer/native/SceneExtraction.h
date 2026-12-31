#pragma once
#include "SnapshotMetadata.h"

class InstanceNode;

namespace native_extraction {
// Fail closed before preparing the private canonical tree. Control-only
// trackers are allowed; trackers with external display meshes are not.
void validateLayout(const InstanceNode& layout);

// The caller owns a frozen, already prepared canonical occurrence tree.
// No tracker update, scene writes, physics calls, or renderer resources here.
// Empty layout is accepted only when the embedded editor explicitly opts in.
Extraction extract(const InstanceNode& layout,bool allowEmpty=false);
}
