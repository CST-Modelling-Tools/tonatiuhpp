#pragma once

#include <cstdint>
#include <cstddef>
#include <array>
#include <optional>
#include <unordered_map>
#include <vector>

#include "kernel/material/MaterialInteraction.h"

class InstanceNode;

// Equal-power analog Monte Carlo: count each sampled material interaction,
// not each distinct ray. Only absorption is terminal.
struct SurfacePowerCounts
{
    std::uint64_t absorbed = 0;
    std::uint64_t reflected = 0;
    std::uint64_t transmitted = 0;

    std::uint64_t incident() const { return absorbed + reflected + transmitted; }

    void record(MaterialInteraction event) noexcept
    {
        switch (event) {
        case MaterialInteraction::Absorbed: ++absorbed; break;
        case MaterialInteraction::SpecularReflection:
        case MaterialInteraction::DiffuseReflection: ++reflected; break;
        case MaterialInteraction::Transmission: ++transmitted; break;
        }
    }

    SurfacePowerCounts& operator+=(const SurfacePowerCounts& other) noexcept
    {
        absorbed += other.absorbed;
        reflected += other.reflected;
        transmitted += other.transmitted;
        return *this;
    }
};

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
