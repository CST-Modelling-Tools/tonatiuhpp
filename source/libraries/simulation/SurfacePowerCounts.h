#pragma once

#include <cstdint>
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
