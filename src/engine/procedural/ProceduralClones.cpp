#include "engine/procedural/ProceduralClones.h"

#include "engine/procedural/ProceduralGeometry.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <vector>

// A Lua error may be a longjmp, which runs no destructors: the functions that hold a std::vector take
// plain pointers and never call into Lua.
//
// Which triangle a clone lands on, what a random number is and where a path turns depend on +, -, *, /
// and sqrt alone, which round the same everywhere (the library is built without fused multiply-adds).

namespace drift {

namespace {

constexpr float kTau = 6.28318530717959f;

// --- arguments --------------------------------------------------------------------------------------

struct Options
{
    lua_State *L;
    int idx; // 0 when the call has none
    const char *who;
};

Options checkOptions(lua_State *L, int idx, const char *who, std::initializer_list<const char *> allowed)
{
    if (lua_isnoneornil(L, idx))
        return {L, 0, who};
    if (!lua_istable(L, idx))
        luaL_error(L, "%s: options must be a table, got %s", who, luaL_typename(L, idx));
    lua_pushnil(L);
    while (lua_next(L, idx)) {
        if (lua_type(L, -2) != LUA_TSTRING)
            luaL_error(L, "%s: option names must be strings", who);
        const char *key = lua_tostring(L, -2);
        if (std::none_of(allowed.begin(), allowed.end(), [&](const char *a) { return !std::strcmp(a, key); }))
            luaL_error(L, "%s: unknown option '%s'", who, key);
        lua_pop(L, 1);
    }
    return {L, idx, who};
}

// Pushes the option's value; false, with nothing pushed, when it is not given.
bool pushOption(const Options &o, const char *key)
{
    if (!o.idx)
        return false;
    lua_getfield(o.L, o.idx, key);
    if (!lua_isnil(o.L, -1))
        return true;
    lua_pop(o.L, 1);
    return false;
}

bool toFinite(lua_State *L, int idx, float *out)
{
    if (lua_type(L, idx) != LUA_TNUMBER)
        return false;
    *out = float(lua_tonumber(L, idx));
    return std::isfinite(*out);
}

bool toFiniteVec3(lua_State *L, int idx, float *out)
{
    return readProceduralVec3(L, idx, out) && std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
}

bool numberOption(const Options &o, const char *key, float *out)
{
    if (!pushOption(o, key))
        return false;
    if (!toFinite(o.L, -1, out))
        luaL_error(o.L, "%s: '%s' must be a finite number", o.who, key);
    lua_pop(o.L, 1);
    return true;
}

bool vec3Option(const Options &o, const char *key, float *out)
{
    if (!pushOption(o, key))
        return false;
    if (!toFiniteVec3(o.L, -1, out))
        luaL_error(o.L, "%s: '%s' must be a {x, y, z} vector of finite numbers", o.who, key);
    lua_pop(o.L, 1);
    return true;
}

bool boolOption(const Options &o, const char *key, bool def)
{
    if (!pushOption(o, key))
        return def;
    if (!lua_isboolean(o.L, -1))
        luaL_error(o.L, "%s: '%s' must be true or false", o.who, key);
    const bool v = lua_toboolean(o.L, -1);
    lua_pop(o.L, 1);
    return v;
}

// Any number, as rand.new takes it.
std::uint64_t seedOption(const Options &o)
{
    std::uint64_t seed = 0;
    if (!pushOption(o, "seed"))
        return seed;
    if (lua_type(o.L, -1) != LUA_TNUMBER)
        luaL_error(o.L, "%s: 'seed' must be a number", o.who);
    if (lua_isinteger(o.L, -1)) {
        seed = std::uint64_t(lua_tointeger(o.L, -1));
    } else {
        const double d = lua_tonumber(o.L, -1);
        std::memcpy(&seed, &d, sizeof(seed));
    }
    lua_pop(o.L, 1);
    return seed;
}

float finiteArg(lua_State *L, int i)
{
    const float v = float(luaL_checknumber(L, i));
    luaL_argcheck(L, std::isfinite(v), i, "must be finite");
    return v;
}

void vec3Arg(lua_State *L, int i, float *out)
{
    luaL_argcheck(L, toFiniteVec3(L, i, out), i, "must be a {x, y, z} vector of finite numbers");
}

std::size_t countArg(lua_State *L, int i)
{
    const lua_Integer n = luaL_checkinteger(L, i);
    luaL_argcheck(L, n >= 1, i, "there must be at least 1 clone");
    checkProceduralInstances(L, std::size_t(std::min<std::uint64_t>(std::uint64_t(n), std::numeric_limits<std::size_t>::max())));
    return std::size_t(n);
}

const ProceduralBuffer &matricesArg(lua_State *L, int i)
{
    const ProceduralBuffer *b = toProceduralBuffer(L, i);
    luaL_argcheck(L, b && b->kind == BufferKind::Mat4, i, "must be a mat4 buffer");
    return *b;
}

// A vec3 buffer, or a table of vectors turned into one in its place on the stack.
const ProceduralBuffer &pointsArg(lua_State *L, int i)
{
    if (const ProceduralBuffer *b = toProceduralBuffer(L, i)) {
        luaL_argcheck(L, b->kind == BufferKind::Vec3, i, "must be a vec3 buffer or a table of {x, y, z} points");
        return *b;
    }
    luaL_argcheck(L, lua_istable(L, i), i, "must be a vec3 buffer or a table of {x, y, z} points");
    const std::size_t n = lua_rawlen(L, i);
    ProceduralBuffer &b = newProceduralBuffer(L, BufferKind::Vec3, n);
    for (std::size_t p = 0; p < n; ++p) {
        lua_rawgeti(L, i, lua_Integer(p + 1));
        if (!toFiniteVec3(L, -1, &b.data[p * 3]))
            luaL_error(L, "point %d is not a {x, y, z} vector of finite numbers", int(p + 1));
        lua_pop(L, 1);
    }
    lua_replace(L, i);
    return b;
}

float *newMatrices(lua_State *L, std::size_t n)
{
    checkProceduralInstances(L, n);
    return newProceduralBuffer(L, BufferKind::Mat4, n).data.data();
}

// --- small maths ------------------------------------------------------------------------------------

struct Vec3
{
    float x, y, z;
};

Vec3 at(const float *p) { return {p[0], p[1], p[2]}; }
Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// A rotation as the images of the three axes.
struct Frame
{
    Vec3 x{1.f, 0.f, 0.f}, y{0.f, 1.f, 0.f}, z{0.f, 0.f, 1.f};
};

// The shortest turn that takes the unit vector `a` to `b`; half a turn about `around` when they are opposite.
Frame shortestTurn(Vec3 a, Vec3 b, Vec3 around)
{
    const float c = dot(a, b);
    if (1.f + c < 1e-6f) {
        const auto half = [&](Vec3 v) { return around * (2.f * dot(around, v)) - v; };
        return {half({1.f, 0.f, 0.f}), half({0.f, 1.f, 0.f}), half({0.f, 0.f, 1.f})};
    }
    const Vec3 v = cross(a, b);
    const float k = 1.f / (1.f + c);
    return {{c + v.x * v.x * k, v.x * v.y * k + v.z, v.x * v.z * k - v.y},
            {v.x * v.y * k - v.z, c + v.y * v.y * k, v.y * v.z * k + v.x},
            {v.x * v.z * k + v.y, v.y * v.z * k - v.x, c + v.z * v.z * k}};
}

Vec3 turned(const Frame &f, Vec3 v) { return f.x * v.x + f.y * v.y + f.z * v.z; }

void place(float *m, const Frame &f, Vec3 p)
{
    const float out[16] = {f.x.x, f.x.y, f.x.z, 0.f, f.y.x, f.y.y, f.y.z, 0.f, f.z.x, f.z.y, f.z.z, 0.f, p.x, p.y, p.z, 1.f};
    std::memcpy(m, out, sizeof(out));
}

std::uint64_t mix(std::uint64_t z)
{
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// 0 to 1, the same for a clone however many there are.
double randomUnit(std::uint64_t seed, std::size_t index, unsigned channel)
{
    const std::uint64_t z = mix(mix(seed + 0x9E3779B97F4A7C15ull) + (std::uint64_t(index) * 16 + channel + 1) * 0x9E3779B97F4A7C15ull);
    return double(z >> 11) * (1.0 / 9007199254740992.0);
}

// --- layouts ----------------------------------------------------------------------------------------

int cloneGrid(lua_State *L)
{
    float count[3], spacing[3];
    vec3Arg(L, 1, count);
    vec3Arg(L, 2, spacing);
    std::size_t size[3], n = 1;
    for (int a = 0; a < 3; ++a) {
        luaL_argcheck(L, count[a] >= 1.f && count[a] == std::floor(count[a]), 1, "counts must be whole numbers of at least 1");
        size[a] = std::size_t(std::min(count[a], 1e9f));
        checkProceduralInstances(L, size[a]);
        luaL_argcheck(L, n <= std::numeric_limits<std::size_t>::max() / size[a], 1, "too many clones");
        n *= size[a];
        checkProceduralInstances(L, n);
    }
    float *m = newMatrices(L, n);
    const auto along = [&](int a, std::size_t i) { return (float(i) - float(size[a] - 1) * 0.5f) * spacing[a]; };
    for (std::size_t z = 0; z < size[2]; ++z)
        for (std::size_t y = 0; y < size[1]; ++y)
            for (std::size_t x = 0; x < size[0]; ++x, m += 16)
                place(m, {}, {along(0, x), along(1, y), along(2, z)});
    return 1;
}

int cloneLinear(lua_State *L)
{
    const std::size_t n = countArg(L, 1);
    float step[3];
    vec3Arg(L, 2, step);
    float *m = newMatrices(L, n);
    for (std::size_t i = 0; i < n; ++i)
        place(m + i * 16, {}, at(step) * float(i));
    return 1;
}

int cloneRadial(lua_State *L)
{
    const std::size_t n = countArg(L, 1);
    const float radius = finiteArg(L, 2);
    const Options o = checkOptions(L, 3, "clone.radial", {"start", "sweep", "align"});
    float start = 0.f, sweep = kTau;
    numberOption(o, "start", &start);
    numberOption(o, "sweep", &sweep);
    const bool align = boolOption(o, "align", true);
    float *m = newMatrices(L, n);
    for (std::size_t i = 0; i < n; ++i) {
        const float a = start + sweep * float(i) / float(n);
        const float c = std::cos(a), s = std::sin(a);
        Frame f;
        if (align) {
            f.x = {c, s, 0.f};
            f.y = {-s, c, 0.f};
        }
        place(m + i * 16, f, {c * radius, s * radius, 0.f});
    }
    return 1;
}

int clonePoints(lua_State *L)
{
    const ProceduralBuffer &points = pointsArg(L, 1);
    const std::size_t n = points.count();
    float *m = newMatrices(L, n);
    for (std::size_t i = 0; i < n; ++i)
        place(m + i * 16, {}, at(&points.data[i * 3]));
    return 1;
}

void scatter(const ProceduralMesh &mesh, std::uint64_t seed, bool align, float *m, std::size_t n)
{
    const std::size_t triangles = mesh.indices.size() / 3;
    const auto corner = [&](std::size_t t, std::size_t c) { return at(&mesh.position[std::size_t(mesh.indices[t * 3 + c]) * 3]); };
    std::vector<double> upTo(triangles); // area of the triangles so far
    double total = 0.0;
    for (std::size_t t = 0; t < triangles; ++t) {
        const Vec3 a = corner(t, 0);
        const Vec3 normal = cross(corner(t, 1) - a, corner(t, 2) - a);
        const double area = std::sqrt(double(dot(normal, normal)));
        total += std::isfinite(area) ? area : 0.0;
        upTo[t] = total;
    }
    for (std::size_t i = 0; i < n; ++i) {
        const double pick = randomUnit(seed, i, 0);
        // A mesh without area, such as one scaled to nothing, still has places.
        const std::size_t t = total > 0.0
            ? std::min(std::size_t(std::upper_bound(upTo.begin(), upTo.end(), pick * total) - upTo.begin()), triangles - 1)
            : std::min(std::size_t(pick * double(triangles)), triangles - 1);
        const float r = float(std::sqrt(randomUnit(seed, i, 1))), s = float(randomUnit(seed, i, 2));
        const Vec3 a = corner(t, 0), b = corner(t, 1), c = corner(t, 2);
        Frame f;
        if (align) {
            const Vec3 normal = cross(b - a, c - a);
            const float length = std::sqrt(dot(normal, normal));
            if (length > 0.f)
                f = shortestTurn({0.f, -1.f, 0.f}, normal * (1.f / length), {1.f, 0.f, 0.f});
        }
        place(m + i * 16, f, a * (1.f - r) + b * (r * (1.f - s)) + c * (r * s));
    }
}

int cloneSurface(lua_State *L)
{
    const ProceduralMesh *mesh = toProceduralMesh(L, 1);
    luaL_argcheck(L, mesh, 1, "must be a mesh");
    luaL_argcheck(L, mesh->topology == ProceduralMesh::Topology::Triangles && mesh->indices.size() >= 3, 1,
                  "must be a mesh with triangles");
    luaL_argcheck(L, mesh->instanceCount() == 0, 1, "must be a mesh without instances");
    const std::size_t n = countArg(L, 2);
    const Options o = checkOptions(L, 3, "clone.surface", {"seed", "align"});
    const std::uint64_t seed = seedOption(o);
    const bool align = boolOption(o, "align", true);
    addProceduralWork(L, mesh->indices.size() / 3);
    scatter(*mesh, seed, align, newMatrices(L, n), n);
    return 1;
}

struct PathOptions
{
    bool align, closed, loop;
    float offset;
};

void followPath(const float *points, std::size_t count, const PathOptions &o, float *m, std::size_t n)
{
    const std::size_t segments = o.closed ? count : count - 1;
    std::vector<double> upTo(segments); // length up to the end of the segment
    std::vector<Frame> frames(o.align ? segments : 0);
    double total = 0.0;
    Frame frame;
    bool any = false;
    for (std::size_t s = 0; s < segments; ++s) {
        const Vec3 d = at(&points[(s + 1) % count * 3]) - at(&points[s * 3]);
        const float length = std::sqrt(dot(d, d));
        total += double(length);
        upTo[s] = total;
        if (!o.align)
            continue;
        if (length > 0.f) {
            // Each segment turns the last frame just enough, so nothing rolls about the path.
            const Vec3 to = d * (1.f / length);
            const Frame turn = shortestTurn(any ? frame.x : Vec3{1.f, 0.f, 0.f}, to, any ? frame.z : Vec3{0.f, 0.f, 1.f});
            frame = {to, turned(turn, frame.y), turned(turn, frame.z)};
            if (!any)
                std::fill(frames.begin(), frames.begin() + std::ptrdiff_t(s), frame);
            any = true;
        }
        frames[s] = frame;
    }
    const bool wraps = o.closed || o.loop;
    const double steps = wraps ? double(n) : double(std::max<std::size_t>(n - 1, 1));
    for (std::size_t i = 0; i < n; ++i) {
        double u = double(i) / steps + double(o.offset);
        u = wraps ? u - std::floor(u) : std::clamp(u, 0.0, 1.0);
        const double along = u * total;
        const std::size_t s = std::min(std::size_t(std::lower_bound(upTo.begin(), upTo.end(), along) - upTo.begin()), segments - 1);
        const double from = s ? upTo[s - 1] : 0.0;
        const double length = upTo[s] - from;
        const Vec3 a = at(&points[s * 3]), b = at(&points[(s + 1) % count * 3]);
        const float t = length > 0.0 ? float((along - from) / length) : 0.f;
        place(m + i * 16, o.align ? frames[s] : Frame{}, a + (b - a) * t);
    }
}

int clonePath(lua_State *L)
{
    const ProceduralBuffer &points = pointsArg(L, 1);
    luaL_argcheck(L, points.count() >= 2, 1, "a path needs at least two points");
    const std::size_t n = countArg(L, 2);
    const Options o = checkOptions(L, 3, "clone.path", {"align", "closed", "loop", "offset"});
    PathOptions path{boolOption(o, "align", true), boolOption(o, "closed", false), boolOption(o, "loop", false), 0.f};
    numberOption(o, "offset", &path.offset);
    addProceduralWork(L, points.count());
    followPath(points.data.data(), points.count(), path, newMatrices(L, n), n);
    return 1;
}

int cloneNest(lua_State *L)
{
    float single[2][16];
    const float *data[2];
    std::size_t count[2];
    for (int i = 0; i < 2; ++i) {
        if (toProceduralMat(L, i + 1, single[i])) {
            data[i] = single[i];
            count[i] = 1;
            continue;
        }
        const ProceduralBuffer *b = toProceduralBuffer(L, i + 1);
        luaL_argcheck(L, b && b->kind == BufferKind::Mat4, i + 1, "must be a mat4 buffer or a mat");
        data[i] = b->data.data();
        count[i] = b->count();
    }
    if (count[1] && count[0] > std::numeric_limits<std::size_t>::max() / count[1])
        checkProceduralInstances(L, std::numeric_limits<std::size_t>::max());
    float *m = newMatrices(L, count[0] * count[1]);
    for (std::size_t i = 0; i < count[0]; ++i)
        for (std::size_t j = 0; j < count[1]; ++j, m += 16) {
            const float *a = data[0] + i * 16, *b = data[1] + j * 16;
            for (int c = 0; c < 4; ++c)
                for (int row = 0; row < 4; ++row)
                    m[c * 4 + row] = a[row] * b[c * 4] + a[4 + row] * b[c * 4 + 1] + a[8 + row] * b[c * 4 + 2]
                        + a[12 + row] * b[c * 4 + 3];
        }
    return 1;
}

// --- falloffs ---------------------------------------------------------------------------------------

struct Places
{
    const float *p; // of the first
    std::size_t stride, count;
};

Places placesArg(lua_State *L, int i)
{
    const ProceduralBuffer *b = toProceduralBuffer(L, i);
    luaL_argcheck(L, b && (b->kind == BufferKind::Vec3 || b->kind == BufferKind::Mat4), i, "must be a vec3 or mat4 buffer");
    // An empty buffer's data() is null, which must not be offset.
    if (b->kind == BufferKind::Vec3 || b->data.empty())
        return {b->data.data(), 3, b->count()};
    return {b->data.data() + 12, 16, b->count()};
}

float eased(float t, bool smooth) { return smooth ? t * t * (3.f - 2.f * t) : t; }

// 1 up to `inner`, 0 from 1 on.
struct Falloff
{
    float inner = 0.f;
    bool smooth = true;

    float operator()(float distance) const
    {
        if (distance <= inner)
            return 1.f;
        return distance < 1.f ? eased((1.f - distance) / (1.f - inner), smooth) : 0.f;
    }
};

Falloff falloffOptions(lua_State *L, int idx, const char *who)
{
    const Options o = checkOptions(L, idx, who, {"inner", "smooth"});
    Falloff f;
    numberOption(o, "inner", &f.inner);
    if (f.inner < 0.f || f.inner > 1.f)
        luaL_error(L, "%s: 'inner' must be between 0 and 1", who);
    f.smooth = boolOption(o, "smooth", true);
    return f;
}

int fieldSphere(lua_State *L)
{
    const Places in = placesArg(L, 1);
    float centre[3];
    vec3Arg(L, 2, centre);
    const float radius = finiteArg(L, 3);
    luaL_argcheck(L, radius >= 0.f, 3, "the radius must not be negative");
    const Falloff falloff = falloffOptions(L, 4, "field.sphere");
    float *out = newProceduralBuffer(L, BufferKind::Float, in.count).data.data();
    for (std::size_t i = 0; i < in.count; ++i) {
        const Vec3 d = at(in.p + i * in.stride) - at(centre);
        out[i] = radius > 0.f ? falloff(std::sqrt(dot(d, d)) / radius) : 0.f;
    }
    return 1;
}

int fieldBox(lua_State *L)
{
    const Places in = placesArg(L, 1);
    float centre[3], size[3];
    vec3Arg(L, 2, centre);
    vec3Arg(L, 3, size);
    luaL_argcheck(L, size[0] >= 0.f && size[1] >= 0.f && size[2] >= 0.f, 3, "the size must not be negative");
    const Falloff falloff = falloffOptions(L, 4, "field.box");
    float *out = newProceduralBuffer(L, BufferKind::Float, in.count).data.data();
    const bool empty = size[0] == 0.f || size[1] == 0.f || size[2] == 0.f;
    for (std::size_t i = 0; i < in.count && !empty; ++i) {
        float distance = 0.f;
        for (std::size_t a = 0; a < 3; ++a)
            distance = std::max(distance, std::abs(in.p[i * in.stride + a] - centre[a]) * 2.f / size[a]);
        out[i] = falloff(distance);
    }
    return 1;
}

int fieldLinear(lua_State *L)
{
    const Places in = placesArg(L, 1);
    float from[3], to[3];
    vec3Arg(L, 2, from);
    vec3Arg(L, 3, to);
    const bool smooth = boolOption(checkOptions(L, 4, "field.linear", {"smooth"}), "smooth", true);
    float *out = newProceduralBuffer(L, BufferKind::Float, in.count).data.data();
    const Vec3 along = at(to) - at(from);
    const float length2 = dot(along, along);
    for (std::size_t i = 0; i < in.count && length2 > 0.f; ++i)
        out[i] = eased(std::clamp(dot(at(in.p + i * in.stride) - at(from), along) / length2, 0.f, 1.f), smooth);
    return 1;
}

// --- effectors --------------------------------------------------------------------------------------

// Channels: position 0-2, rotation 3-5, scale 6-8.
struct Effect
{
    float amount[9] = {};
    bool evenScale = false; // one value for the three axes
    float weight = 1.f;
    const float *weights = nullptr;

    // The channel whose value drives channel `c`.
    int source(int c) const { return evenScale && c > 6 ? 6 : c; }
};

Effect effectOptions(const Options &o, std::size_t n)
{
    Effect e;
    vec3Option(o, "position", e.amount);
    vec3Option(o, "rotation", e.amount + 3);
    if (pushOption(o, "scale")) {
        if (toFinite(o.L, -1, e.amount + 6)) {
            e.evenScale = true;
            e.amount[7] = e.amount[8] = e.amount[6];
        } else if (!toFiniteVec3(o.L, -1, e.amount + 6)) {
            luaL_error(o.L, "%s: 'scale' must be a finite number or a {x, y, z} vector of them", o.who);
        }
        lua_pop(o.L, 1);
    }
    if (pushOption(o, "weight")) {
        if (const ProceduralBuffer *b = toProceduralBuffer(o.L, -1)) {
            if (b->kind != BufferKind::Float)
                luaL_error(o.L, "%s: 'weight' must be a number or a float buffer", o.who);
            if (b->count() != n)
                luaL_error(o.L, "%s: 'weight' has %d elements for %d clones", o.who, int(b->count()), int(n));
            // Left on the stack, which keeps it alive: a table with a metatable may have made it just now,
            // and a script it runs later may drop it.
            e.weights = b->data.data();
            return e;
        }
        if (!toFinite(o.L, -1, &e.weight))
            luaL_error(o.L, "%s: 'weight' must be a finite number or a float buffer", o.who);
        lua_pop(o.L, 1);
    }
    return e;
}

// out = in * translate * rotate * scale, each by its amount times value(i, channel) times the weight.
template <typename Value>
void applyEffect(const float *in, float *out, std::size_t n, const Effect &e, Value &&value)
{
    const bool rotates = e.amount[3] != 0.f || e.amount[4] != 0.f || e.amount[5] != 0.f;
    for (std::size_t i = 0; i < n; ++i, in += 16, out += 16) {
        const float w = e.weights ? e.weights[i] : e.weight;
        float d[9];
        for (int c = 0; c < 9; ++c)
            d[c] = e.amount[c] == 0.f || w == 0.f ? 0.f : c == e.source(c) ? e.amount[c] * w * value(i, c) : d[6];
        float turn[16] = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
        if (rotates)
            proceduralRotation(d[3], d[4], d[5], turn);
        for (std::size_t row = 0; row < 4; ++row) {
            const float x = in[row], y = in[4 + row], z = in[8 + row];
            for (std::size_t c = 0; c < 3; ++c) {
                const float scale = std::max(0.f, 1.f + d[6 + c]);
                out[c * 4 + row] = (x * turn[c * 4] + y * turn[c * 4 + 1] + z * turn[c * 4 + 2]) * scale;
            }
            out[12 + row] = x * d[0] + y * d[1] + z * d[2] + in[12 + row];
        }
    }
}

int clonePlain(lua_State *L)
{
    const ProceduralBuffer &in = matricesArg(L, 1);
    const Effect e = effectOptions(checkOptions(L, 2, "clone.plain", {"position", "rotation", "scale", "weight"}), in.count());
    applyEffect(in.data.data(), newMatrices(L, in.count()), in.count(), e, [](std::size_t, int) { return 1.f; });
    return 1;
}

int cloneStep(lua_State *L)
{
    const ProceduralBuffer &in = matricesArg(L, 1);
    const std::size_t n = in.count();
    const Effect e = effectOptions(checkOptions(L, 2, "clone.step", {"position", "rotation", "scale", "weight"}), n);
    const float last = float(n > 1 ? n - 1 : 1);
    applyEffect(in.data.data(), newMatrices(L, n), n, e, [last](std::size_t i, int) { return float(i) / last; });
    return 1;
}

int cloneRandom(lua_State *L)
{
    const ProceduralBuffer &in = matricesArg(L, 1);
    const Options o = checkOptions(L, 2, "clone.random", {"position", "rotation", "scale", "weight", "seed"});
    const Effect e = effectOptions(o, in.count());
    const std::uint64_t seed = seedOption(o);
    applyEffect(in.data.data(), newMatrices(L, in.count()), in.count(), e,
                [seed](std::size_t i, int c) { return float(randomUnit(seed, i, unsigned(c)) * 2.0 - 1.0); });
    return 1;
}

int cloneNoise(lua_State *L)
{
    const ProceduralBuffer &in = matricesArg(L, 1);
    const Options o = checkOptions(L, 2, "clone.noise",
                                   {"position", "rotation", "scale", "weight", "freq", "octaves", "offset", "kind"});
    const Effect e = effectOptions(o, in.count());
    float freq = 0.01f, octavesGiven = 1.f, offset[3] = {0.f, 0.f, 0.f};
    numberOption(o, "freq", &freq);
    numberOption(o, "octaves", &octavesGiven);
    if (octavesGiven != std::floor(octavesGiven) || octavesGiven < 1.f || octavesGiven > 8.f)
        luaL_error(L, "clone.noise: 'octaves' must be a whole number from 1 to 8");
    const int octaves = int(octavesGiven);
    vec3Option(o, "offset", offset);
    bool simplex = false;
    if (pushOption(o, "kind")) {
        const char *kind = lua_tostring(L, -1);
        simplex = kind && !std::strcmp(kind, "simplex");
        if (!simplex && (!kind || std::strcmp(kind, "perlin")))
            luaL_error(L, "clone.noise: 'kind' must be \"perlin\" or \"simplex\"");
        lua_pop(L, 1);
    }
    std::size_t samples = 0;
    for (int c = 0; c < 9; ++c)
        samples += e.amount[c] != 0.f && c == e.source(c);
    addProceduralWork(L, in.count() * samples * std::size_t(simplex ? 1 : octaves));
    applyEffect(in.data.data(), newMatrices(L, in.count()), in.count(), e, [&](std::size_t i, int c) {
        const float *p = in.data.data() + i * 16 + 12;
        // Far apart, so the channels differ, and off the lattice, where Perlin noise is 0: a grid whose
        // spacing is a multiple of 1 / freq would not move.
        const float x = p[0] * freq + offset[0] + float(c + 1) * 31.416f, y = p[1] * freq + offset[1] + float(c + 1) * 17.853f,
                    z = p[2] * freq + offset[2] + float(c + 1) * 47.247f;
        return simplex ? proceduralSimplex(x, y, z) : proceduralFbm(x, y, z, octaves, 2.f, 0.5f);
    });
    return 1;
}

// --- deformers --------------------------------------------------------------------------------------

struct DeformRange
{
    std::size_t axis = 1;
    float from = 0.f, to = 0.f;
    float direction = 0.f; // bend only
};

DeformRange deformOptions(lua_State *L, const Options &o, const ProceduralMesh &mesh)
{
    DeformRange r;
    if (pushOption(o, "axis")) {
        const char *axis = lua_tostring(L, -1);
        if (!axis || axis[0] < 'x' || axis[0] > 'z' || axis[1])
            luaL_error(L, "%s: 'axis' must be \"x\", \"y\" or \"z\"", o.who);
        r.axis = std::size_t(axis[0] - 'x');
        lua_pop(L, 1);
    }
    std::array<float, 3> mn, mx;
    if (mesh.bounds(mn, mx)) {
        r.from = mn[r.axis];
        r.to = mx[r.axis];
    }
    numberOption(o, "from", &r.from);
    numberOption(o, "to", &r.to);
    numberOption(o, "direction", &r.direction);
    return r;
}

float *normalsOf(ProceduralMesh &mesh)
{
    return !mesh.normal.empty() && mesh.normal.size() == mesh.position.size() ? mesh.normal.data() : nullptr;
}

void normalise(float *n)
{
    const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (length > 0.f)
        for (int a = 0; a < 3; ++a)
            n[a] /= length;
}

// The normals below follow the inverse transpose of each deformer's derivative, up to a positive
// factor. Working them out again from the triangles would round off every hard edge.

int meshTwist(lua_State *L)
{
    const ProceduralMesh *read = toProceduralMesh(L, 1);
    luaL_argcheck(L, read, 1, "must be a mesh");
    const float angle = finiteArg(L, 2);
    const DeformRange r = deformOptions(L, checkOptions(L, 3, "twist", {"axis", "from", "to"}), *read);
    ProceduralMesh &mesh = writableProceduralMesh(L, 1);
    const std::size_t count = mesh.vertexCount();
    addProceduralWork(L, count);
    lua_settop(L, 1);
    const float length = r.to - r.from;
    if (length == 0.f)
        return 1;
    float *normals = normalsOf(mesh);
    const std::size_t s = r.axis, u = (s + 1) % 3, v = (s + 2) % 3;
    for (std::size_t i = 0; i < count; ++i) {
        float *p = &mesh.position[i * 3];
        const float t = (p[s] - r.from) / length;
        const float a = angle * std::clamp(t, 0.f, 1.f);
        const float cs = std::cos(a), sn = std::sin(a);
        const float pu = cs * p[u] - sn * p[v], pv = sn * p[u] + cs * p[v];
        p[u] = pu;
        p[v] = pv;
        if (normals) {
            float *n = normals + i * 3;
            const float nu = cs * n[u] - sn * n[v], nv = sn * n[u] + cs * n[v];
            const float slope = t >= 0.f && t <= 1.f ? angle / length : 0.f;
            n[s] -= slope * (pu * nv - pv * nu);
            n[u] = nu;
            n[v] = nv;
            normalise(n);
        }
    }
    return 1;
}

int meshTaper(lua_State *L)
{
    const ProceduralMesh *read = toProceduralMesh(L, 1);
    luaL_argcheck(L, read, 1, "must be a mesh");
    const float end = finiteArg(L, 2);
    luaL_argcheck(L, end >= 0.f, 2, "the scale must not be negative");
    const DeformRange r = deformOptions(L, checkOptions(L, 3, "taper", {"axis", "from", "to"}), *read);
    ProceduralMesh &mesh = writableProceduralMesh(L, 1);
    const std::size_t count = mesh.vertexCount();
    addProceduralWork(L, count);
    lua_settop(L, 1);
    const float length = r.to - r.from;
    if (length == 0.f)
        return 1;
    float *normals = normalsOf(mesh);
    const std::size_t s = r.axis, u = (s + 1) % 3, v = (s + 2) % 3;
    for (std::size_t i = 0; i < count; ++i) {
        float *p = &mesh.position[i * 3];
        const float t = (p[s] - r.from) / length;
        const float scale = 1.f + (end - 1.f) * std::clamp(t, 0.f, 1.f);
        if (normals) {
            float *n = normals + i * 3;
            const float slope = t >= 0.f && t <= 1.f ? (end - 1.f) / length : 0.f;
            n[s] = scale * n[s] - slope * (p[u] * n[u] + p[v] * n[v]);
            normalise(n);
        }
        p[u] *= scale;
        p[v] *= scale;
    }
    return 1;
}

int meshBend(lua_State *L)
{
    const ProceduralMesh *read = toProceduralMesh(L, 1);
    luaL_argcheck(L, read, 1, "must be a mesh");
    const float angle = finiteArg(L, 2);
    const DeformRange r = deformOptions(L, checkOptions(L, 3, "bend", {"axis", "from", "to", "direction"}), *read);
    ProceduralMesh &mesh = writableProceduralMesh(L, 1);
    const std::size_t count = mesh.vertexCount();
    addProceduralWork(L, count);
    lua_settop(L, 1);
    const float length = std::abs(r.to - r.from);
    if (length == 0.f)
        return 1;
    float *normals = normalsOf(mesh);
    const std::size_t s = r.axis, e1 = s == 0 ? 1 : 0, e2 = s == 2 ? 1 : 2;
    const float sign = r.to > r.from ? 1.f : -1.f;
    const float cd = std::cos(r.direction), sd = std::sin(r.direction);
    const float curvature = angle / length;
    for (std::size_t i = 0; i < count; ++i) {
        float *p = &mesh.position[i * 3];
        const float d = (p[s] - r.from) * sign;
        const float arc = std::clamp(d, 0.f, length), rest = d - arc;
        const float side = cd * p[e1] + sd * p[e2], across = -sd * p[e1] + cd * p[e2];
        const float a = curvature * arc, cs = std::cos(a), sn = std::sin(a);
        const float half = std::sin(a * 0.5f);
        const float along = arc * (a == 0.f ? 1.f : sn / a) + rest * cs - side * sn;
        const float bent = arc * (a == 0.f ? 0.f : 2.f * half * half / a) + rest * sn + side * cs;
        p[s] = r.from + sign * along;
        p[e1] = cd * bent - sd * across;
        p[e2] = sd * bent + cd * across;
        if (normals) {
            float *n = normals + i * 3;
            const float squeeze = rest == 0.f ? 1.f - side * curvature : 1.f;
            const float ns = n[s] * sign;
            const float nSide = (cd * n[e1] + sd * n[e2]) * squeeze, nAcross = (-sd * n[e1] + cd * n[e2]) * squeeze;
            const float bentSide = sn * ns + cs * nSide;
            n[s] = (cs * ns - sn * nSide) * sign;
            n[e1] = cd * bentSide - sd * nAcross;
            n[e2] = sd * bentSide + cd * nAcross;
            normalise(n);
        }
    }
    return 1;
}

} // namespace

const luaL_Reg kProceduralDeformers[] = {{"twist", meshTwist}, {"bend", meshBend}, {"taper", meshTaper}, {nullptr, nullptr}};

void registerProceduralClones(lua_State *L)
{
    static const luaL_Reg cloneFuncs[] = {
        {"grid", cloneGrid}, {"linear", cloneLinear}, {"radial", cloneRadial}, {"points", clonePoints},
        {"surface", cloneSurface}, {"path", clonePath}, {"nest", cloneNest}, {"plain", clonePlain},
        {"random", cloneRandom}, {"noise", cloneNoise}, {"step", cloneStep}, {nullptr, nullptr}};
    luaL_newlib(L, cloneFuncs);
    lua_setglobal(L, "clone");

    static const luaL_Reg fieldFuncs[] = {
        {"sphere", fieldSphere}, {"box", fieldBox}, {"linear", fieldLinear}, {nullptr, nullptr}};
    luaL_newlib(L, fieldFuncs);
    lua_setglobal(L, "field");
}

} // namespace drift
