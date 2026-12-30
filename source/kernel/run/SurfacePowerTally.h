#pragma once

#include <cstdint>
#include <cstddef>
#include <array>
#include <optional>
#include <unordered_map>
#include <vector>

#include "kernel/material/MaterialInteraction.h"

class InstanceNode;

#include "libraries/simulation/SurfacePowerCounts.h"

// One immutable selection is shared by all workers; each worker owns its
// counters. No allocation, locking or random sampling in record().
// An oriented occurrence is identified by its shape pointer and side.
// Slot 0 is back, slot 1 is front. An empty slot was not requested.
using SurfacePowerSideSlots = std::array<std::optional<std::size_t>, 2>;
using SurfacePowerSelection = std::unordered_map<const InstanceNode*, SurfacePowerSideSlots>;

struct SurfacePowerTally
{
    const SurfacePowerSelection& selection;
    std::vector<SurfacePowerCounts>& counts;

    void record(const InstanceNode* surface, bool isFront, MaterialInteraction event) noexcept
    {
        const auto found = selection.find(surface);
        if (found == selection.end())
            return;
        const auto& slot = found->second[isFront ? 1 : 0];
        if (slot)
            counts[*slot].record(event);
    }
};
