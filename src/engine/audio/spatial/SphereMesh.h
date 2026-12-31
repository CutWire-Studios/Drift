#pragma once

#include "core/spatial/SpatialMath.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace drift {

// Directions around the listener joined into triangles, to interpolate between the three around any
// other direction. Immutable once built; locate() is allocation-free and a pure function.
class SphereMesh
{
public:
    using Corners = std::array<uint16_t, 3>; // counter-clockwise seen from outside

    struct Point
    {
        Corners corner{};
        std::array<float, 3> weight{}; // none negative, sum 1
    };

    // The convex hull of unit vectors. Empty when they do not surround the listener.
    static std::vector<Corners> triangulate(std::span<const Vec3> directions);

    // False when the triangles do not close around the listener. Every corner must be a direction.
    bool build(std::span<const Vec3> directions, std::span<const Corners> triangles);

    // Continuous over the whole sphere.
    Point locate(const Vec3 &direction) const;

private:
    struct Triangle
    {
        Corners corner{};
        Corners across{};                              // the triangle beyond the edge opposite each corner
        std::array<std::array<float, 3>, 3> inverse{}; // direction to corner weights
    };

    static constexpr int kCells = 16; // per cube face edge

    static std::array<float, 3> weights(const Triangle &triangle, const Vec3 &d);
    size_t walk(size_t triangle, const Vec3 &d) const;
    static size_t cellOf(const Vec3 &d);

    std::vector<Triangle> m_triangles;
    std::vector<uint16_t> m_cellTriangle; // where the walk to a direction starts
};

} // namespace drift
