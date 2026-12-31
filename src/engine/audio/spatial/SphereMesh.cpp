#include "engine/audio/spatial/SphereMesh.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace drift {

namespace {

double dot(const std::array<float, 3> &a, const Vec3 &b)
{
    return double(a[0]) * b.x + double(a[1]) * b.y + double(a[2]) * b.z;
}

Vec3 cross(const Vec3 &u, const Vec3 &v)
{
    return {u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
}

using Exact = std::array<double, 3>;

double dot(const Exact &a, const Exact &b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

} // namespace

std::vector<SphereMesh::Corners> SphereMesh::triangulate(std::span<const Vec3> directions)
{
    if (directions.size() < 4 || directions.size() > 16384)
        return {};
    // Measured directions lie on rings, four and more to a plane. A nudge far below their accuracy
    // makes every plane unambiguous; only which corners belong together is taken from here.
    std::vector<Exact> points;
    points.reserve(directions.size());
    uint32_t random = 1;
    const auto nudge = [&random] {
        random = random * 1664525u + 1013904223u;
        return (double(random >> 8) / 16777216.0 - 0.5) * 2.0e-5;
    };
    for (const Vec3 &d : directions) {
        Exact p{double(d.x) + nudge(), double(d.y) + nudge(), double(d.z) + nudge()};
        const double size = std::sqrt(dot(p, p));
        for (double &x : p)
            x /= size;
        points.push_back(p);
    }

    struct Face
    {
        Corners corner;
        Exact normal;
    };
    const auto face = [&points](uint16_t a, uint16_t b, uint16_t c) {
        const Exact &p = points[a];
        const Exact u{points[b][0] - p[0], points[b][1] - p[1], points[b][2] - p[2]};
        const Exact v{points[c][0] - p[0], points[c][1] - p[1], points[c][2] - p[2]};
        return Face{{a, b, c}, {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]}};
    };
    const auto above = [&points](const Face &f, size_t point) {
        const Exact &p = points[f.corner[0]];
        const Exact &q = points[point];
        return dot(f.normal, {q[0] - p[0], q[1] - p[1], q[2] - p[2]});
    };

    std::vector<Face> hull{face(0, 1, 2), face(0, 2, 1)};
    // The first two faces are one triangle seen from both sides; the next point opens them up.
    std::vector<Face> kept;
    std::map<std::pair<uint16_t, uint16_t>, bool> edges;
    for (size_t i = 3; i < points.size(); ++i) {
        kept.clear();
        edges.clear();
        for (const Face &f : hull) {
            if (above(f, i) > 0.0) {
                for (size_t e = 0; e < 3; ++e)
                    edges[{f.corner[e], f.corner[(e + 1) % 3]}] = true;
            } else {
                kept.push_back(f);
            }
        }
        for (const auto &[edge, seen] : edges) {
            if (!edges.contains({edge.second, edge.first}))
                kept.push_back(face(edge.first, edge.second, static_cast<uint16_t>(i)));
        }
        hull.swap(kept);
    }

    std::vector<Corners> triangles;
    triangles.reserve(hull.size());
    for (const Face &f : hull) {
        if (dot(f.normal, points[f.corner[0]]) <= 0.0)
            return {};
        triangles.push_back(f.corner);
    }
    if (triangles.size() != 2 * directions.size() - 4)
        return {};
    return triangles;
}

bool SphereMesh::build(std::span<const Vec3> directions, std::span<const Corners> triangles)
{
    if (triangles.empty())
        return false;
    m_triangles.assign(triangles.size(), {});
    std::map<std::pair<uint16_t, uint16_t>, uint16_t> edges;
    for (size_t t = 0; t < m_triangles.size(); ++t) {
        Triangle &triangle = m_triangles[t];
        triangle.corner = triangles[t];
        const Vec3 &a = directions[triangle.corner[0]];
        const Vec3 &b = directions[triangle.corner[1]];
        const Vec3 &c = directions[triangle.corner[2]];
        const Vec3 rows[3] = {cross(b, c), cross(c, a), cross(a, b)};
        const float determinant = a.x * rows[0].x + a.y * rows[0].y + a.z * rows[0].z;
        if (!(determinant > 1.0e-7f))
            return false;
        for (size_t i = 0; i < 3; ++i) {
            triangle.inverse[i] = {rows[i].x / determinant, rows[i].y / determinant, rows[i].z / determinant};
            edges[{triangle.corner[(i + 1) % 3], triangle.corner[(i + 2) % 3]}] = static_cast<uint16_t>(t);
        }
    }
    for (Triangle &triangle : m_triangles) {
        for (size_t i = 0; i < 3; ++i) {
            const auto other = edges.find({triangle.corner[(i + 2) % 3], triangle.corner[(i + 1) % 3]});
            if (other == edges.end())
                return false;
            triangle.across[i] = other->second;
        }
    }

    m_cellTriangle.resize(size_t(6) * kCells * kCells);
    size_t triangle = 0;
    for (int face = 0; face < 6; ++face) {
        for (int row = 0; row < kCells; ++row) {
            for (int column = 0; column < kCells; ++column) {
                const float u = (float(column) + 0.5f) * 2.0f / kCells - 1.0f;
                const float v = (float(row) + 0.5f) * 2.0f / kCells - 1.0f;
                const float w = face % 2 ? -1.0f : 1.0f;
                const Vec3 d = face < 2 ? Vec3{w, u, v} : face < 4 ? Vec3{u, w, v} : Vec3{u, v, w};
                triangle = walk(triangle, d);
                m_cellTriangle[cellOf(d)] = static_cast<uint16_t>(triangle);
            }
        }
    }
    return true;
}

size_t SphereMesh::cellOf(const Vec3 &d)
{
    const float ax = std::abs(d.x);
    const float ay = std::abs(d.y);
    const float az = std::abs(d.z);
    size_t face = 4;
    float major = d.z;
    float u = d.x;
    float v = d.y;
    if (ax >= ay && ax >= az) {
        face = 0;
        major = d.x;
        u = d.y;
        v = d.z;
    } else if (ay >= az) {
        face = 2;
        major = d.y;
        v = d.z;
    }
    const auto cell = [&](float x) {
        const float position = (x / std::abs(major) + 1.0f) * 0.5f * kCells;
        return static_cast<size_t>(std::clamp(static_cast<int>(position), 0, kCells - 1));
    };
    return ((face + (major < 0.0f ? 1 : 0)) * kCells + cell(v)) * kCells + cell(u);
}

std::array<float, 3> SphereMesh::weights(const Triangle &triangle, const Vec3 &d)
{
    return {static_cast<float>(dot(triangle.inverse[0], d)), static_cast<float>(dot(triangle.inverse[1], d)),
            static_cast<float>(dot(triangle.inverse[2], d))};
}

// Crosses the edge the direction lies furthest beyond until it is inside. The tolerance is above
// float rounding, so a direction on an edge cannot bounce between the triangles on either side.
size_t SphereMesh::walk(size_t triangle, const Vec3 &d) const
{
    for (size_t steps = 0; steps < m_triangles.size(); ++steps) {
        const std::array<float, 3> w = weights(m_triangles[triangle], d);
        const size_t worst = static_cast<size_t>(std::min_element(w.begin(), w.end()) - w.begin());
        if (w[worst] >= -1.0e-5f)
            break;
        triangle = m_triangles[triangle].across[worst];
    }
    return triangle;
}

SphereMesh::Point SphereMesh::locate(const Vec3 &direction) const
{
    const Triangle &triangle = m_triangles[walk(m_cellTriangle[cellOf(direction)], direction)];
    Point point{triangle.corner, weights(triangle, direction)};
    for (float &x : point.weight)
        x = std::max(x, 0.0f);
    const float sum = point.weight[0] + point.weight[1] + point.weight[2];
    for (float &x : point.weight)
        x /= sum;
    return point;
}

} // namespace drift
