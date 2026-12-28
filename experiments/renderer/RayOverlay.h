#pragma once
#include "SceneSnapshot.h"
#include <limits>
#include <numeric>

namespace visualization {
// Presentation-only world positions, exactly the displayed samples from the
// existing ray drawing path. No energy, surface or ray-tracing state is owned.
struct RayOverlay {
    std::vector<Vec3> points;
    std::vector<std::uint32_t> lengths;
    bool rays=false, photons=false;
    void validate() const {
        constexpr auto max=std::numeric_limits<std::uint32_t>::max();
        if (points.size()>max/2 || lengths.size()>points.size())
            throw std::invalid_argument("Ray overlay exceeds index capacity");
        std::size_t sum=0;
        for (auto n:lengths) {
            if (!n || n>points.size()-sum) throw std::invalid_argument("Invalid ray overlay partition");
            sum+=n;
        }
        if (sum!=points.size()) throw std::invalid_argument("Unpartitioned ray overlay points");
        for (auto p:points) if (!finite(p)) throw std::invalid_argument("Non-finite ray overlay position");
    }
    std::vector<std::uint32_t> lineIndices() const {
        validate();
        std::vector<std::uint32_t> indices;
        indices.reserve(2*(points.size()-lengths.size()));
        std::uint32_t offset=0;
        for (auto n:lengths) {
            for (std::uint32_t j=1;j<n;++j) { indices.push_back(offset+j-1); indices.push_back(offset+j); }
            offset+=n;
        }
        return indices;
    }
};
}
