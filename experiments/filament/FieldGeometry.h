#pragma once

// Synthetic visualization geometry, independent of the Tonatiuh++ kernel,
// Qt, Filament, and platform-specific graphics APIs. Units: metres, Y up.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace field {

struct Vec {
    double x = 0, y = 0, z = 0;
    Vec operator+(Vec b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec operator-(Vec b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec operator*(double s) const { return {x * s, y * s, z * s}; }
};
inline double dot(Vec a, Vec b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
inline Vec cross(Vec a, Vec b)
{
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
inline Vec unit(Vec a) { return a * (1.0 / std::sqrt(dot(a, a))); }

constexpr double pi = 3.14159265358979323846;
constexpr double halfWidth = 3.0;
constexpr double halfHeight = 2.14;

struct Panel {
    Vec center;
    double tilt; // degrees from horizontal about +X; local +Y points north
    Vec tangent() const
    {
        const double a = tilt * pi / 180;
        return {0, std::sin(a), -std::cos(a)};
    }
    Vec normal() const { return cross({1, 0, 0}, tangent()); }
    std::array<Vec, 4> corners() const
    {
        const Vec u{halfWidth, 0, 0};
        const Vec v = tangent() * halfHeight;
        return {center-u-v, center+u-v, center+u+v, center-u+v};
    }
};

struct Field {
    std::vector<Panel> panels;
    int rows = 0, columns = 0;
    double span = 0;
    bool shadowFixture = false;

    static Field grid(int n)
    {
        if (n < 1 || n > 1000000) throw std::invalid_argument("Invalid field size");
        Field f;
        f.columns = int(std::ceil(std::sqrt(double(n))));
        f.rows = (n + f.columns - 1) / f.columns;
        f.span = 8.0 * std::max(f.rows, f.columns);
        f.panels.reserve(n);
        for (int i = 0; i < n; ++i) {
            // Coin fixture: (x,y,z) -> (x,z,-y), preserving handedness.
            f.panels.push_back({{8.0 * (i % f.columns - (f.columns - 1) / 2.0),
                                2.0,
                                -8.0 * (i / f.columns - (f.rows - 1) / 2.0)},
                                double(10 + 5 * (i % 5))});
        }
        return f;
    }

    static Field fixture()
    {
        // At ray direction (0,-1,+1), upper H0 partially shades lower H1.
        // H2 is isolated. The three panels remain real shadow receivers.
        Field f;
        f.shadowFixture = true;
        f.span = 32;
        f.columns = 3;
        f.rows = 1;
        f.panels = {{{0,4,-4},0}, {{0,2,-1},0}, {{10,2,-2},0}};
        return f;
    }

    // Spatially compact batches using a device-specific instance capacity.
    // Stable identifiers remain the original indices, not batch-local IDs.
    std::vector<std::vector<std::size_t>> batches(std::size_t capacity) const
    {
        if (!capacity) throw std::invalid_argument("Zero batch capacity");
        const int edge = std::max(1, int(std::sqrt(double(capacity))));
        std::vector<std::vector<std::size_t>> result;
        for (int r = 0; r < rows; r += edge) {
            for (int c = 0; c < columns; c += edge) {
                std::vector<std::size_t> ids;
                for (int y = r; y < std::min(r+edge, rows); ++y)
                    for (int x = c; x < std::min(c+edge, columns); ++x) {
                        const auto i = std::size_t(y)*columns+x;
                        if (i < panels.size()) ids.push_back(i);
                    }
                if (!ids.empty()) result.push_back(std::move(ids));
            }
        }
        return result;
    }
};

// Nearest two-sided planar pick. Only a GUI click calls this O(N) routine;
// no picking work occurs during normal frame measurements.
inline int pick(const Field& f, Vec origin, Vec direction)
{
    int hit = -1;
    double nearest = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < f.panels.size(); ++i) {
        const Panel& p = f.panels[i];
        const double den = dot(direction, p.normal());
        if (std::abs(den) < 1e-12) continue;
        const double t = dot(p.center-origin, p.normal()) / den;
        if (t <= 0 || t >= nearest) continue;
        const Vec local = origin + direction*t - p.center;
        if (std::abs(local.x) <= halfWidth &&
            std::abs(dot(local, p.tangent())) <= halfHeight) {
            nearest = t;
            hit = int(i);
        }
    }
    return hit;
}

inline std::array<Vec,4> projectShadow(const Panel& panel, Vec direction, double height)
{
    if (direction.y >= 0) throw std::invalid_argument("Sun ray must travel downward");
    auto result = panel.corners();
    for (Vec& v : result) {
        const double t = (height-v.y)/direction.y;
        if (t < 0) throw std::invalid_argument("Receiver above caster");
        v = v + direction*t;
    }
    return result;
}

inline double fixtureOverlapArea()
{
    const Field f = Field::fixture();
    const auto upperProjected = projectShadow(f.panels[0], {0,-1,1}, 2);
    const auto lower = f.panels[1].corners();
    // Equal, aligned horizontal rectangles: interval intersection in X/Z.
    const double overlapZ = std::max(0.0, std::min(upperProjected[0].z,lower[0].z)
                                      - std::max(upperProjected[2].z,lower[2].z));
    const double overlapX = std::max(0.0, std::min(upperProjected[1].x,lower[1].x)
                                      - std::max(upperProjected[0].x,lower[0].x));
    return overlapX * overlapZ;
}
}
