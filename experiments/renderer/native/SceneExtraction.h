#pragma once

#include "../SceneSnapshot.h"
#include <QString>

class InstanceNode;

namespace native_extraction {
struct Occurrence {
    visualization::OccurrenceId id;
    QString url, shapeType;
    std::vector<int> childRows; // relative to the layout root; not a durable ID
    bool reverseNormals;
};
// Diagnostic metadata only: no optical or GPU surface is created for a
// passive tracker control. Paths retain original sibling row numbers.
struct TrackerControl {
    QString url;
    std::vector<int> childRows;
    bool enabled;
};
struct Extraction {
    visualization::SceneSnapshot snapshot;
    std::vector<Occurrence> occurrences;
    std::vector<TrackerControl> trackerControls;
};

// Fail closed before preparing the private canonical tree. Control-only
// trackers are allowed; trackers with external display meshes are not.
void validateLayout(const InstanceNode& layout);

// The caller owns a frozen, already prepared canonical occurrence tree.
// No tracker update, scene writes, physics calls, or renderer resources here.
// Empty layout is accepted only when the embedded editor explicitly opts in.
Extraction extract(const InstanceNode& layout,bool allowEmpty=false);
}
