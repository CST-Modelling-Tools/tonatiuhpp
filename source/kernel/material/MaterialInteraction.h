#pragma once

#include <cstdint>

// All supported materials report probabilities; only the shared kernel makes
// the categorical Russian-roulette decision. Invalid scattering is an error.
enum class MaterialInteraction : std::uint8_t {
    SpecularReflection,
    DiffuseReflection,
    Transmission,
    Absorbed
};
