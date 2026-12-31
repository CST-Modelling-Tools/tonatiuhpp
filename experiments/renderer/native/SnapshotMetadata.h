#pragma once
#include "../SceneSnapshot.h"
#include <QString>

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

}
