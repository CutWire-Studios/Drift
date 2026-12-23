#include "engine/render3d/text/TextMesh.h"

#include "engine/render3d/models/ModelAnimation.h"

#include "engine/render2d/text/SkiaTextGeometry.h"

#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <array>
#include <cmath>
#include <list>
#include <limits>
#include <vector>

#include <QVector3D>

#include <mapbox/earcut.hpp>

#include "include/core/SkPath.h"
#include "include/pathops/SkPathOps.h"

namespace drift::text {
namespace {
// A curve is cut until it sits this close to its chord. Render px, so the facets are the same size
// on screen at any zoom.
constexpr double kFlattenTolerance = 0.15;
constexpr int kMaxSubdivision = 14;
// Wall and bevel normals blend across a corner shallower than this and split at a sharper one.
constexpr double kCreaseCos = 0.8660254037844387; // cos 30 degrees
// A convex corner's inset follows the miter, but never further than this many bevel sizes.
constexpr double kMiterLimit = 3.0;
// An inset never travels more than this share of the way to the wall it faces, so two sides of a
// thin stroke cannot meet or cross.
constexpr double kThicknessShare = 0.45;
// The share of an edge's length each of its ends may be slid along it by the inset.
constexpr double kEdgeShare = 0.45;
// How fast the inset width may change along the outline, per unit of its length.
constexpr double kWidthSlope = 0.5;
constexpr size_t kMaxCacheEntries = 16;
constexpr size_t kMaxCacheBytes = 64ull * 1024 * 1024;

struct P
{
    double x = 0.0, y = 0.0;
};

P operator+(P a, P b) { return {a.x + b.x, a.y + b.y}; }
P operator-(P a, P b) { return {a.x - b.x, a.y - b.y}; }
P operator*(P a, double s) { return {a.x * s, a.y * s}; }
double dot(P a, P b) { return a.x * b.x + a.y * b.y; }
double cross(P a, P b) { return a.x * b.y - a.y * b.x; }
double length(P a) { return std::hypot(a.x, a.y); }

double distToSegment(P p, P a, P b)
{
    const P ab = b - a;
    const double len2 = dot(ab, ab);
    const double t = len2 > 0.0 ? std::clamp(dot(p - a, ab) / len2, 0.0, 1.0) : 0.0;
    return length(p - (a + ab * t));
}

template <class Eval>
void subdivide(const Eval &eval, double t0, P p0, double t1, P p1, int depth, std::vector<P> &out)
{
    bool flat = depth >= kMaxSubdivision;
    for (const double f : {0.5, 0.25, 0.75}) {
        if (flat)
            break;
        flat = distToSegment(eval(t0 + (t1 - t0) * f), p0, p1) <= kFlattenTolerance;
        if (!flat)
            break;
    }
    if (flat) {
        out.push_back(p1);
        return;
    }
    const double tm = (t0 + t1) * 0.5;
    const P pm = eval(tm);
    subdivide(eval, t0, p0, tm, pm, depth + 1, out);
    subdivide(eval, tm, pm, t1, p1, depth + 1, out);
}

// Outline y flips here once so that everything after works in the mesh's y-up space.
P toP(const SkPoint &p) { return {double(p.fX), -double(p.fY)}; }

double signedArea(const std::vector<P> &ring)
{
    double a = 0.0;
    for (size_t i = 0, n = ring.size(); i < n; ++i)
        a += cross(ring[i], ring[(i + 1) % n]);
    return a * 0.5;
}

bool contains(const std::vector<P> &ring, P p)
{
    bool inside = false;
    for (size_t i = 0, n = ring.size(), j = n - 1; i < n; j = i++) {
        const P a = ring[i], b = ring[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

// Drops repeated and straight-through points: a vertex earcut would drop must not survive in the
// walls either, or the cap and the wall would disagree about the edge.
void tidy(std::vector<P> &ring)
{
    std::vector<P> out;
    out.reserve(ring.size());
    for (const P &p : ring)
        if (out.empty() || length(p - out.back()) > 1e-4)
            out.push_back(p);
    while (out.size() > 1 && length(out.front() - out.back()) <= 1e-4)
        out.pop_back();
    bool changed = true;
    while (changed && out.size() >= 3) {
        changed = false;
        for (size_t i = 0; i < out.size() && out.size() >= 3; ++i) {
            const P a = out[i] - out[(i + out.size() - 1) % out.size()];
            const P b = out[(i + 1) % out.size()] - out[i];
            if (std::abs(cross(a, b)) <= 1e-6 * length(a) * length(b) && dot(a, b) > 0.0) {
                out.erase(out.begin() + std::ptrdiff_t(i));
                changed = true;
                --i;
            }
        }
    }
    ring = std::move(out);
}

std::vector<std::vector<P>> flatten(const SkPath &path)
{
    std::vector<std::vector<P>> rings;
    std::vector<P> cur;
    const auto finish = [&] {
        tidy(cur);
        if (cur.size() >= 3 && std::abs(signedArea(cur)) > 1e-4)
            rings.push_back(std::move(cur));
        cur.clear();
    };
    SkPath::Iter iter(path, true);
    SkPoint pts[4];
    for (SkPath::Verb verb = iter.next(pts); verb != SkPath::kDone_Verb; verb = iter.next(pts)) {
        switch (verb) {
        case SkPath::kMove_Verb:
            finish();
            cur.push_back(toP(pts[0]));
            break;
        case SkPath::kLine_Verb:
            cur.push_back(toP(pts[1]));
            break;
        case SkPath::kQuad_Verb: {
            const P a = toP(pts[0]), b = toP(pts[1]), c = toP(pts[2]);
            subdivide(
                [&](double t) {
                    const double u = 1.0 - t;
                    return a * (u * u) + b * (2.0 * u * t) + c * (t * t);
                },
                0.0, a, 1.0, c, 0, cur);
            break;
        }
        case SkPath::kConic_Verb: {
            const P a = toP(pts[0]), b = toP(pts[1]), c = toP(pts[2]);
            const double w = iter.conicWeight();
            subdivide(
                [&](double t) {
                    const double u = 1.0 - t;
                    const double wa = u * u, wb = 2.0 * u * t * w, wc = t * t;
                    return (a * wa + b * wb + c * wc) * (1.0 / (wa + wb + wc));
                },
                0.0, a, 1.0, c, 0, cur);
            break;
        }
        case SkPath::kCubic_Verb: {
            const P a = toP(pts[0]), b = toP(pts[1]), c = toP(pts[2]), d = toP(pts[3]);
            subdivide(
                [&](double t) {
                    const double u = 1.0 - t;
                    return a * (u * u * u) + b * (3.0 * u * u * t) + c * (3.0 * u * t * t) + d * (t * t * t);
                },
                0.0, a, 1.0, d, 0, cur);
            break;
        }
        default:
            break;
        }
    }
    finish();
    return rings;
}

// One outline with the solid on its left: counter-clockwise for an outer, clockwise for a hole.
// `right` is each edge's outward normal. `in` is where the front cap's boundary sits: the outline
// itself, or the bevel's inset of it.
struct Ring
{
    std::vector<P> o;
    std::vector<P> in;
    std::vector<P> right;
    std::vector<P> normalStart; // wall normal at vertex k for edge k
    std::vector<P> normalEnd;   // ... and for edge k-1; differs from normalStart at a crease
    bool bevelled = false;

    size_t size() const { return o.size(); }
    size_t prev(size_t k) const { return (k + size() - 1) % size(); }
    size_t next(size_t k) const { return (k + 1) % size(); }
};

void prepareNormals(Ring &r)
{
    const size_t n = r.size();
    r.right.resize(n);
    for (size_t k = 0; k < n; ++k) {
        const P d = r.o[r.next(k)] - r.o[k];
        const double len = length(d);
        r.right[k] = {d.y / len, -d.x / len};
    }
    r.normalStart.resize(n);
    r.normalEnd.resize(n);
    for (size_t k = 0; k < n; ++k) {
        const P before = r.right[r.prev(k)], after = r.right[k];
        if (dot(before, after) < kCreaseCos) {
            r.normalStart[k] = after;
            r.normalEnd[k] = before;
        } else {
            const P sum = before + after;
            const double len = length(sum);
            r.normalStart[k] = r.normalEnd[k] = len > 1e-9 ? sum * (1.0 / len) : after;
        }
    }
}

// How far vertex k of ring `self` may move along `dir` before it meets the solid's far side: the
// first edge a ray along `dir` crosses, or the nearest edge of another outline. A first guess; the
// inset is checked for crossings afterwards, which catches what a ray at a slant misses.
double room(const std::vector<Ring> &group, size_t self, size_t k, P dir)
{
    const P from = group[self].o[k];
    double best = std::numeric_limits<double>::infinity();
    for (size_t s = 0; s < group.size(); ++s) {
        const Ring &r = group[s];
        for (size_t e = 0; e < r.size(); ++e) {
            if (s == self && (e == k || r.next(e) == k))
                continue;
            const P a = r.o[e], b = r.o[r.next(e)], edge = b - a;
            const double den = cross(dir, edge);
            if (std::abs(den) > 1e-12) {
                const P ao = a - from;
                const double t = cross(ao, edge) / den;
                const double u = cross(ao, dir) / den;
                if (t > 1e-6 && u >= 0.0 && u <= 1.0)
                    best = std::min(best, t);
            }
            if (s != self)
                best = std::min(best, distToSegment(from, a, b));
        }
    }
    return best;
}

bool segmentsCross(P a, P b, P c, P d)
{
    const double d1 = cross(b - a, c - a), d2 = cross(b - a, d - a), d3 = cross(d - c, a - c), d4 = cross(d - c, b - c);
    return (d1 > 0.0) != (d2 > 0.0) && (d3 > 0.0) != (d4 > 0.0);
}

// Every vertex (ring, index) at either end of an inset edge that crosses another one.
std::vector<std::pair<size_t, size_t>> insetCrossings(const std::vector<Ring> &group)
{
    std::vector<std::pair<size_t, size_t>> bad;
    for (size_t s = 0; s < group.size(); ++s) {
        for (size_t t = s; t < group.size(); ++t) {
            const Ring &a = group[s], &b = group[t];
            for (size_t i = 0; i < a.size(); ++i) {
                const P p = a.in[i], q = a.in[a.next(i)];
                const double loX = std::min(p.x, q.x), hiX = std::max(p.x, q.x);
                const double loY = std::min(p.y, q.y), hiY = std::max(p.y, q.y);
                for (size_t j = s == t ? i + 2 : 0; j < b.size(); ++j) {
                    if (s == t && b.next(j) == i)
                        continue;
                    const P u = b.in[j], v = b.in[b.next(j)];
                    if (std::max(u.x, v.x) < loX || std::min(u.x, v.x) > hiX || std::max(u.y, v.y) < loY
                        || std::min(u.y, v.y) > hiY || !segmentsCross(p, q, u, v))
                        continue;
                    bad.insert(bad.end(), {{s, i}, {s, a.next(i)}, {t, j}, {t, b.next(j)}});
                }
            }
        }
    }
    return bad;
}

// Insets every outline of the group by `bevel`, narrowing it where the solid is thin. An outline
// whose inset still folds over itself or another is left unbevelled (`bevelled` false, `in` = `o`).
void insetGroup(std::vector<Ring> &group, double bevel)
{
    constexpr int kMaxRounds = 8;
    std::vector<std::vector<P>> miter(group.size());
    std::vector<std::vector<double>> width(group.size());
    for (size_t s = 0; s < group.size(); ++s) {
        const Ring &r = group[s];
        const size_t n = r.size();
        miter[s].resize(n);
        width[s].assign(n, bevel);
        for (size_t k = 0; k < n; ++k) {
            const P d0 = r.o[k] - r.o[r.prev(k)], d1 = r.o[r.next(k)] - r.o[k];
            const P l0 = r.right[r.prev(k)] * -1.0, l1 = r.right[k] * -1.0;
            const double den = 1.0 + dot(l0, l1);
            P m = den > 1e-6 ? (l0 + l1) * (1.0 / den) : l1;
            const double mLen = length(m);
            if (mLen > kMiterLimit)
                m = m * (kMiterLimit / mLen);
            miter[s][k] = m;
            // A convex corner slides its neighbours along the edges by width * tan(turn / 2); the
            // two ends of an edge may use at most its length between them, or it turns inside out
            // (a round corner tighter than the bevel collapses to a point, not an inverted arc).
            const double turn = cross(d0, d1);
            if (turn > 0.0) {
                const double tanHalf = turn / (length(d0) * length(d1) + dot(d0, d1));
                width[s][k] = std::min(width[s][k], kEdgeShare * std::min(length(d0), length(d1)) / std::max(tanHalf, 1e-9));
            }
            const double mag = length(m);
            if (mag > 1e-12)
                width[s][k] = std::min(width[s][k], kThicknessShare * room(group, s, k, m * (1.0 / mag)) / mag);
        }
    }

    std::vector<char> failed(group.size(), 0);
    for (int round = 0; round <= kMaxRounds; ++round) {
        for (size_t s = 0; s < group.size(); ++s) {
            Ring &r = group[s];
            const size_t n = r.size();
            // A width that jumps between neighbours folds the inset over; let it change by a
            // bounded amount per unit of outline, so a clamped vertex tapers its neighbours.
            for (int pass = 0; pass < 2; ++pass) {
                for (size_t i = 0; i < n; ++i) {
                    const size_t k = r.next(i);
                    width[s][k] = std::min(width[s][k], width[s][i] + kWidthSlope * length(r.o[k] - r.o[i]));
                }
                for (size_t i = n; i-- > 0;) {
                    const size_t k = r.next(i);
                    width[s][i] = std::min(width[s][i], width[s][k] + kWidthSlope * length(r.o[k] - r.o[i]));
                }
            }
            r.in.resize(n);
            for (size_t k = 0; k < n; ++k)
                r.in[k] = r.o[k] + miter[s][k] * width[s][k];
        }
        const auto bad = insetCrossings(group);
        if (bad.empty())
            break;
        for (const auto &[s, k] : bad) {
            width[s][k] *= 0.5;
            failed[s] = round == kMaxRounds;
        }
    }

    for (size_t s = 0; s < group.size(); ++s) {
        Ring &r = group[s];
        bool ok = !failed[s] && signedArea(r.in) * signedArea(r.o) > 1e-9;
        for (size_t k = 0; ok && k < r.size(); ++k) {
            const P was = r.o[r.next(k)] - r.o[k], now = r.in[r.next(k)] - r.in[k];
            ok = dot(was, now) > 0.0 && length(now) > 1e-6;
        }
        r.bevelled = ok;
        if (!ok)
            r.in = r.o;
    }
}

struct Mesh
{
    std::vector<float> v; // pos3 nrm3
    std::vector<uint32_t> idx[3];

    uint32_t add(double x, double y, double z, double nx, double ny, double nz)
    {
        const uint32_t i = uint32_t(v.size() / 6);
        v.insert(v.end(), {float(x), float(y), float(z), float(nx), float(ny), float(nz)});
        return i;
    }
};

// A row of the swept outline: the vertex serving edge k at its start, and edge k-1 at its end.
struct Row
{
    std::vector<uint32_t> start, end;
};

Row addRow(Mesh &m, const Ring &r, double inset, double z, double outward, double nz)
{
    const size_t n = r.size();
    Row row;
    row.start.resize(n);
    row.end.resize(n);
    for (size_t k = 0; k < n; ++k) {
        const P p = r.o[k] + (r.in[k] - r.o[k]) * inset;
        const P a = r.normalStart[k] * outward, b = r.normalEnd[k] * outward;
        row.start[k] = m.add(p.x, p.y, z, a.x, a.y, nz);
        row.end[k] = (a.x == b.x && a.y == b.y) ? row.start[k] : m.add(p.x, p.y, z, b.x, b.y, nz);
    }
    return row;
}

// `top` is the row at the higher z. Facing outward and up (or down, for a back bevel). A quad that
// bends is cut along the diagonal that keeps both halves facing the way its vertex normals do.
void addStrip(Mesh &m, int material, size_t n, const Row &top, const Row &bottom)
{
    std::vector<uint32_t> &out = m.idx[material];
    const auto pos = [&](uint32_t i) { return QVector3D(m.v[i * 6], m.v[i * 6 + 1], m.v[i * 6 + 2]); };
    for (size_t k = 0; k < n; ++k) {
        const size_t k1 = (k + 1) % n;
        const uint32_t ts = top.start[k], te = top.end[k1], bs = bottom.start[k], be = bottom.end[k1];
        const QVector3D facing(m.v[ts * 6 + 3] + m.v[te * 6 + 3] + m.v[bs * 6 + 3] + m.v[be * 6 + 3],
                               m.v[ts * 6 + 4] + m.v[te * 6 + 4] + m.v[bs * 6 + 4] + m.v[be * 6 + 4],
                               m.v[ts * 6 + 5] + m.v[te * 6 + 5] + m.v[bs * 6 + 5] + m.v[be * 6 + 5]);
        const auto face = [&](uint32_t a, uint32_t b, uint32_t c) {
            return QVector3D::dotProduct(QVector3D::crossProduct(pos(b) - pos(a), pos(c) - pos(a)), facing);
        };
        const float cutA = std::min(face(ts, bs, be), face(ts, be, te));
        const float cutB = std::min(face(ts, bs, te), face(bs, be, te));
        if (cutA >= cutB)
            out.insert(out.end(), {ts, bs, be, ts, be, te});
        else
            out.insert(out.end(), {ts, bs, te, bs, be, te});
    }
}

struct Cap
{
    std::vector<uint32_t> tris; // into the group's flattened rings, counter-clockwise
};

// Triangulates the cap and checks it covers the outlines' area once, with one winding. Earcut is
// forgiving, so a bad inset shows up here rather than as an exception.
bool triangulateCap(const std::vector<Ring> &group, Cap *cap)
{
    std::vector<std::vector<std::array<double, 2>>> poly(group.size());
    std::vector<P> flat;
    double expected = 0.0;
    for (size_t s = 0; s < group.size(); ++s) {
        for (const P &p : group[s].in) {
            poly[s].push_back({p.x, p.y});
            flat.push_back(p);
        }
        expected += signedArea(group[s].in);
    }
    cap->tris = mapbox::earcut<uint32_t>(poly);
    if (cap->tris.empty())
        return false;
    // Earcut winds consistently except for slivers at near-collinear points; each triangle is
    // turned counter-clockwise whatever its own came out as.
    double covered = 0.0;
    for (size_t t = 0; t + 2 < cap->tris.size(); t += 3) {
        const P a = flat[cap->tris[t]], b = flat[cap->tris[t + 1]], c = flat[cap->tris[t + 2]];
        const double area = cross(b - a, c - a) * 0.5;
        covered += std::abs(area);
        if (area < 0.0)
            std::swap(cap->tris[t + 1], cap->tris[t + 2]);
    }
    return std::abs(covered - std::abs(expected)) <= 1e-5 * std::abs(expected) + 1e-6;
}

void addGroup(Mesh &m, std::vector<Ring> &group, const TextSolidParams &params, double bevel, int *fallbacks)
{
    for (Ring &r : group)
        prepareNormals(r);
    Cap cap;
    bool bevelled = false;
    if (bevel > 1e-6) {
        insetGroup(group, bevel);
        for (const Ring &r : group)
            bevelled = bevelled || r.bevelled;
        for (const Ring &r : group)
            *fallbacks += r.bevelled ? 0 : 1;
        if (bevelled && !triangulateCap(group, &cap)) {
            cap.tris.clear();
            for (Ring &r : group) {
                *fallbacks += r.bevelled ? 1 : 0;
                r.bevelled = false;
                r.in = r.o;
            }
        }
    } else {
        for (Ring &r : group) {
            r.in = r.o;
            r.bevelled = false;
        }
    }
    if (cap.tris.empty())
        triangulateCap(group, &cap);

    const double depth = params.depth;
    // Round is a quarter circle: the profile at angle t sits (1 - sin t) of the way back to the
    // inset and 1 - cos t of the bevel down, with the normal swinging from up to outward.
    const bool round = params.bevelProfile == BevelProfile::Round;
    const int steps = round ? std::max(1, params.bevelSegments) : 1;
    for (const Ring &r : group) {
        const size_t n = r.size();
        const double top = r.bevelled ? -bevel : 0.0;
        const double bottom = r.bevelled ? -(depth - bevel) : -depth;
        // Bevels that meet leave no wall; a zero-height strip would only add coincident edges.
        if (top - bottom > 1e-6)
            addStrip(m, kTextMeshSide, n, addRow(m, r, 0.0, top, 1.0, 0.0), addRow(m, r, 0.0, bottom, 1.0, 0.0));
        if (!r.bevelled)
            continue;
        // Row j of the profile, 0 at the cap ring and `steps` at the outline. `z` is the cap's plane
        // and `sign` is +1 on the front, -1 on the back, where the bevel falls the other way.
        const auto profileRow = [&](int j, double z, double sign) {
            const double t = 1.5707963267948966 * j / steps;
            const double inset = round ? 1.0 - std::sin(t) : double(steps - j) / steps;
            const double drop = round ? 1.0 - std::cos(t) : double(j) / steps;
            const double outward = round ? std::sin(t) : 0.7071067811865476;
            const double up = round ? std::cos(t) : 0.7071067811865476;
            return addRow(m, r, inset, z - sign * bevel * drop, outward, sign * up);
        };
        std::vector<Row> rows;
        for (int j = 0; j <= steps; ++j)
            rows.push_back(profileRow(j, 0.0, 1.0));
        for (int j = 0; j < steps; ++j)
            addStrip(m, kTextMeshBevel, n, rows[size_t(j)], rows[size_t(j) + 1]);
        rows.clear();
        for (int j = steps; j >= 0; --j)
            rows.push_back(profileRow(j, -depth, -1.0));
        for (size_t j = 0; j + 1 < rows.size(); ++j)
            addStrip(m, kTextMeshBevel, n, rows[j], rows[j + 1]);
    }

    // Cap vertices are laid out ring after ring, the order earcut indexes them in.
    const uint32_t frontBase = uint32_t(m.v.size() / 6);
    for (const Ring &r : group)
        for (const P &q : r.in)
            m.add(q.x, q.y, 0.0, 0.0, 0.0, 1.0);
    const uint32_t backBase = uint32_t(m.v.size() / 6);
    for (const Ring &r : group)
        for (const P &q : r.in)
            m.add(q.x, q.y, -depth, 0.0, 0.0, -1.0);
    std::vector<uint32_t> &out = m.idx[kTextMeshFront];
    for (size_t t = 0; t + 2 < cap.tris.size(); t += 3) {
        const uint32_t a = cap.tris[t], b = cap.tris[t + 1], c = cap.tris[t + 2];
        out.insert(out.end(), {frontBase + a, frontBase + b, frontBase + c, backBase + a, backBase + c, backBase + b});
    }
}

// Outers and the holes inside them. Depth in the containment tree decides which is which, so
// overlapping source contours are not trusted to carry a direction.
std::vector<std::vector<Ring>> groupContours(std::vector<std::vector<P>> &rings)
{
    const size_t n = rings.size();
    std::vector<double> area(n);
    for (size_t i = 0; i < n; ++i)
        area[i] = std::abs(signedArea(rings[i]));
    std::vector<int> depth(n, 0), parent(n, -1);
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < n; ++j) {
            if (i == j || area[j] <= area[i] || !contains(rings[j], rings[i][0]))
                continue;
            ++depth[i];
            if (parent[i] < 0 || area[j] < area[size_t(parent[i])])
                parent[i] = int(j);
        }
    }
    std::vector<std::vector<Ring>> groups;
    std::vector<int> groupOf(n, -1);
    for (size_t i = 0; i < n; ++i) {
        if (depth[i] % 2 != 0)
            continue;
        groupOf[i] = int(groups.size());
        groups.emplace_back();
        Ring r;
        r.o = std::move(rings[i]);
        if (signedArea(r.o) < 0.0)
            std::reverse(r.o.begin(), r.o.end());
        groups.back().push_back(std::move(r));
    }
    for (size_t i = 0; i < n; ++i) {
        if (depth[i] % 2 == 0 || parent[i] < 0 || groupOf[size_t(parent[i])] < 0)
            continue;
        Ring r;
        r.o = std::move(rings[i]);
        if (signedArea(r.o) > 0.0)
            std::reverse(r.o.begin(), r.o.end());
        groups[size_t(groupOf[size_t(parent[i])])].push_back(std::move(r));
    }
    return groups;
}

void addPiece(Mesh &m, const SkPath &path, const TextSolidParams &params, double bevel, int *fallbacks)
{
    // A glyph's contours may overlap (variable fonts, composites); the union has none.
    const std::optional<SkPath> simple = Simplify(path);
    std::vector<std::vector<P>> rings = flatten(simple ? *simple : path);
    for (std::vector<Ring> &group : groupContours(rings))
        addGroup(m, group, params, bevel, fallbacks);
}

bool sameParams(const TextSolidParams &a, const TextSolidParams &b)
{
    return a.depth == b.depth && a.bevelSize == b.bevelSize && a.bevelSegments == b.bevelSegments
           && a.bevelProfile == b.bevelProfile && a.front == b.front && a.side == b.side && a.bevel == b.bevel
           && a.metallic == b.metallic && a.roughness == b.roughness;
}

struct CacheEntry
{
    quint64 setKey = 0;
    TextSolidParams params;
    std::shared_ptr<const TextMeshResult> mesh; // null = remembered refusal
    QString reason;
    size_t bytes = 0;
};

QMutex g_cacheMutex;
std::list<CacheEntry> g_cache; // most recent first
size_t g_cacheBytes = 0;

size_t estimateBytes(const TextMeshResult *mesh)
{
    if (!mesh)
        return 64;
    const ModelAsset &a = *mesh->asset;
    return size_t(a.vertices.size() + a.rig->vertices.size()) * sizeof(float)
           + size_t(a.indices.size() + a.rig->indices.size()) * sizeof(uint32_t);
}

ModelMaterial materialFor(const QColor &c, const TextSolidParams &p)
{
    ModelMaterial m;
    m.baseColorFactor = QVector4D(float(c.redF()), float(c.greenF()), float(c.blueF()), 1.f);
    m.metallicFactor = float(p.metallic);
    m.roughnessFactor = float(p.roughness);
    return m;
}

std::shared_ptr<const TextMeshResult> build(const FragmentSet &set, const TextSolidParams &params, QString *reason)
{
    const auto refuse = [&](const QString &why) -> std::shared_ptr<const TextMeshResult> {
        *reason = why;
        return nullptr;
    };
    const int pieceCount = int(set.frags.size());
    if (pieceCount > kMaxModelPaletteRows)
        return refuse(QStringLiteral("too many text pieces for the pose palette (%1 > %2)")
                          .arg(pieceCount)
                          .arg(kMaxModelPaletteRows));

    TextSolidParams p = params;
    p.depth = std::max(p.depth, 1e-3);
    const double bevel = std::clamp(p.bevelSize, 0.0, p.depth * 0.5);

    std::vector<Mesh> meshes;
    meshes.resize(size_t(pieceCount));
    qint64 vertexTotal = 0;
    int fallbacks = 0;
    for (int i = 0; i < pieceCount; ++i) {
        const StyledWord &word = set.frags.at(i);
        if (word.colour || !word.geometry || word.geometry->path.isEmpty())
            continue;
        addPiece(meshes[size_t(i)], word.geometry->path, p, bevel, &fallbacks);
        vertexTotal += qint64(meshes[size_t(i)].v.size() / 6);
        if (vertexTotal > kMaxModelVertices)
            return refuse(QStringLiteral("extruded text exceeds the vertex limit (%1)").arg(kMaxModelVertices));
    }
    if (vertexTotal == 0)
        return refuse(QStringLiteral("no outlines to extrude"));

    auto result = std::make_shared<TextMeshResult>();
    auto asset = std::make_shared<ModelAsset>();
    auto rig = std::make_shared<ModelRig>();
    rig->nodes.resize(pieceCount);
    rig->paletteSize = pieceCount;

    QVector3D lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
    for (const Mesh &m : meshes) {
        for (size_t i = 0; i + 5 < m.v.size(); i += 6) {
            const QVector3D v(m.v[i], m.v[i + 1], m.v[i + 2]);
            lo = QVector3D(std::min(lo.x(), v.x()), std::min(lo.y(), v.y()), std::min(lo.z(), v.z()));
            hi = QVector3D(std::max(hi.x(), v.x()), std::max(hi.y(), v.y()), std::max(hi.z(), v.z()));
        }
    }
    const QVector3D extent = hi - lo;
    const float maxExtent = std::max({extent.x(), extent.y(), extent.z(), 1e-6f});
    rig->restCentre = (lo + hi) * 0.5f;
    rig->restInvScale = 1.f / maxExtent;
    rig->restAabbMin = (lo - rig->restCentre) * rig->restInvScale;
    rig->restAabbMax = (hi - rig->restCentre) * rig->restInvScale;
    asset->aabbMin = rig->restAabbMin;
    asset->aabbMax = rig->restAabbMax;

    asset->vertices.reserve(int(vertexTotal) * 8);
    rig->vertices.reserve(int(vertexTotal) * kRigVertStride);
    std::vector<uint32_t> firstVertex(static_cast<size_t>(pieceCount));
    uint32_t base = 0;
    for (int piece = 0; piece < pieceCount; ++piece) {
        const Mesh &m = meshes[size_t(piece)];
        firstVertex[size_t(piece)] = base;
        for (size_t i = 0; i + 5 < m.v.size(); i += 6) {
            const QVector3D pos(m.v[i], m.v[i + 1], m.v[i + 2]);
            const QVector3D baked = (pos - rig->restCentre) * rig->restInvScale;
            asset->vertices << baked.x() << baked.y() << baked.z() << m.v[i + 3] << m.v[i + 4] << m.v[i + 5] << 0.f << 0.f;
            rig->vertices << pos.x() << pos.y() << pos.z() << m.v[i + 3] << m.v[i + 4] << m.v[i + 5] << 0.f << 0.f
                          << float(piece) << 0.f << 0.f << 0.f << 1.f << 0.f << 0.f << 0.f;
        }
        base += uint32_t(m.v.size() / 6);
    }
    // One primitive per material: every vertex names its piece's palette row in joints[0], so the
    // pieces need not be drawn apart.
    for (int material = 0; material < 3; ++material) {
        ModelPrimitive prim;
        prim.firstIndex = int(asset->indices.size());
        prim.material = material;
        for (int piece = 0; piece < pieceCount; ++piece)
            for (const uint32_t i : meshes[size_t(piece)].idx[material])
                asset->indices << firstVertex[size_t(piece)] + i;
        prim.indexCount = int(asset->indices.size()) - prim.firstIndex;
        if (prim.indexCount == 0)
            continue;
        asset->primitives.append(prim);
        rig->primitives.append(prim);
    }
    rig->indices = asset->indices;
    rig->rowBounds = modelRowBounds(*rig);
    asset->materials = {materialFor(p.front, p), materialFor(p.side, p), materialFor(p.bevel, p)};
    asset->rig = rig;

    result->pieceCount = pieceCount;
    result->triangleCount = int(asset->indices.size() / 3);
    result->bevelFallbacks = fallbacks;
    result->asset = asset;
    result->gpuKey = QStringLiteral("text:%1")
                         .arg(qHashMulti(set.key, p.depth, p.bevelSize, p.bevelSegments, int(p.bevelProfile),
                                         p.front.rgba(), p.side.rgba(), p.bevel.rgba(), p.metallic, p.roughness),
                              0, 16);
    return result;
}

} // namespace

std::shared_ptr<const TextMeshResult> buildTextMesh(const FragmentSet &set, const TextSolidParams &params,
                                                    QString *reason)
{
    QString why;
    {
        QMutexLocker lock(&g_cacheMutex);
        for (auto it = g_cache.begin(); it != g_cache.end(); ++it) {
            if (it->setKey != set.key || !sameParams(it->params, params))
                continue;
            g_cache.splice(g_cache.begin(), g_cache, it);
            if (reason)
                *reason = it->reason;
            return it->mesh;
        }
    }
    std::shared_ptr<const TextMeshResult> mesh = build(set, params, &why);
    {
        QMutexLocker lock(&g_cacheMutex);
        CacheEntry entry;
        entry.setKey = set.key;
        entry.params = params;
        entry.mesh = mesh;
        entry.reason = why;
        entry.bytes = estimateBytes(mesh.get());
        g_cacheBytes += entry.bytes;
        g_cache.push_front(std::move(entry));
        while ((g_cache.size() > kMaxCacheEntries || g_cacheBytes > kMaxCacheBytes) && g_cache.size() > 1) {
            g_cacheBytes -= g_cache.back().bytes;
            g_cache.pop_back();
        }
    }
    if (reason)
        *reason = why;
    return mesh;
}

void clearTextMeshCache()
{
    QMutexLocker lock(&g_cacheMutex);
    g_cache.clear();
    g_cacheBytes = 0;
}

} // namespace drift::text
