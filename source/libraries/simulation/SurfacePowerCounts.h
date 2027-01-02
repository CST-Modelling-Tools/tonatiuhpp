#pragma once

#include <cstdint>
#include <array>
#include <optional>
#include <unordered_map>
#include <vector>
#include <cstddef>
#include "libraries/optics/MaterialInteraction.h"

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

// An immutable oriented occurrence selection; each worker owns its counts.
using SurfacePowerSideSlots = std::array<std::optional<std::size_t>, 2>;
template<class Key>
using SurfacePowerSelectionFor = std::unordered_map<Key, SurfacePowerSideSlots>;

template<class Key>
struct SurfacePowerTallyFor
{
    const SurfacePowerSelectionFor<Key>& selection;
    std::vector<SurfacePowerCounts>& counts;

    void record(Key surface, bool isFront, MaterialInteraction event) noexcept
    {
        const auto found = selection.find(surface);
        if (found == selection.end())
            return;
        const auto& slot = found->second[isFront ? 1 : 0];
        if (slot)
            counts[*slot].record(event);
    }
};
