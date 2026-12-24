#include "engine/procedural/ProceduralEvaluator.h"

#include "engine/procedural/LuaSandbox.h"
#include "engine/procedural/ProceduralGeometry.h"
#include "engine/procedural/ProceduralMaterials.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace drift {

ProceduralBudgets ProceduralBudgets::forPlatform(bool exportMode)
{
    ProceduralBudgets b;
#if defined(__EMSCRIPTEN__)
    b.maxVertices = 150000;
    b.maxInstances = 15000;
    b.luaMemoryBytes = 24u * 1024u * 1024u;
    b.nativeMemoryBytes = 192u * 1024u * 1024u;
    b.maxTargets = 4;
    b.maxTargetBytes = 64u * 1024u * 1024u;
    b.maxShadowLights = 2;
#elif defined(__ANDROID__)
    b.maxVertices = 300000;
    b.maxInstances = 30000;
    b.luaMemoryBytes = 24u * 1024u * 1024u;
    b.nativeMemoryBytes = 192u * 1024u * 1024u;
    b.maxTargets = 4;
    b.maxTargetBytes = 64u * 1024u * 1024u;
    b.maxShadowLights = 2;
#endif
    b.maxWork = b.maxVertices * 16;
    b.deadlineMs = exportMode ? 5000 : 250;
    return b;
}

namespace {

constexpr std::size_t kMaxLights = 32;
constexpr std::size_t kMaxTraceSteps = 1024;

struct EvalCtx
{
    ProceduralScene *out = nullptr;
    const ProceduralBudgets *budgets = nullptr;
    const std::vector<std::string> *shaders = nullptr; // the package's; null when unknown
    std::size_t vertexTotal = 0;
    std::size_t instanceTotal = 0;
    std::size_t targetBytes = 0;
    int shadowLights = 0; // asked for, which may be more than the budget allows
    ProceduralCanvas canvas;
    bool cameraRead = false;
    double time = 0.0;
    int frame = 0;
    bool timeRead = false; // see showClock
    // Declarations are built here and committed whole. A Lua error may longjmp past the call, so
    // nothing that owns memory lives on its stack, and a pcall never sees half a declaration.
    ProceduralMeshEntry entry;
    ProceduralTarget target;
    ProceduralPass pass;
};

EvalCtx *ctxOf(lua_State *L)
{
    return static_cast<EvalCtx *>(lua_touserdata(L, lua_upvalueindex(1)));
}

[[noreturn]] void budgetFail(lua_State *L, const char *what, std::size_t have, std::size_t limit)
{
    const char *msg = lua_pushfstring(L, "%s budget exceeded (%I of %I)", what, lua_Integer(have), lua_Integer(limit));
    if (LuaSandbox *sb = LuaSandbox::from(L))
        sb->abort(L, msg);
    for (;;)
        lua_error(L);
}

bool validName(const char *s, std::size_t max)
{
    if (!s || !(*s == '_' || std::isalpha(static_cast<unsigned char>(*s))) || std::strlen(s) > max)
        return false;
    for (; *s; ++s)
        if (!(*s == '_' || std::isalnum(static_cast<unsigned char>(*s))))
            return false;
    return true;
}

// Returns the number of floats a uniform value holds (1, 2, 3, 4, 16), or 0 if it is not a valid
// uniform. Writes them to `out` (16 floats) when non-null.
int uniformValue(lua_State *L, int idx, float *out)
{
    float tmp[16];
    float *dst = out ? out : tmp;
    switch (lua_type(L, idx)) {
    case LUA_TNUMBER:
        dst[0] = float(lua_tonumber(L, idx));
        return 1;
    case LUA_TBOOLEAN:
        dst[0] = lua_toboolean(L, idx) ? 1.f : 0.f;
        return 1;
    case LUA_TUSERDATA:
        return toProceduralMat(L, idx, dst) ? 16 : 0;
    case LUA_TTABLE: {
        idx = lua_absindex(L, idx);
        int n = int(lua_rawlen(L, idx));
        if (n == 0) {
            lua_getfield(L, idx, "w");
            const bool w = !lua_isnil(L, -1);
            lua_pop(L, 1);
            lua_getfield(L, idx, "z");
            const bool z = !lua_isnil(L, -1);
            lua_pop(L, 1);
            lua_getfield(L, idx, "y");
            const bool y = !lua_isnil(L, -1);
            lua_pop(L, 1);
            n = w ? 4 : z ? 3 : y ? 2 : 0;
        }
        if (n != 2 && n != 3 && n != 4 && n != 16)
            return 0;
        for (int i = 0; i < n; ++i) {
            lua_rawgeti(L, idx, i + 1);
            if (lua_isnil(L, -1) && i < 4) {
                lua_pop(L, 1);
                lua_getfield(L, idx, i == 0 ? "x" : i == 1 ? "y" : i == 2 ? "z" : "w");
            }
            if (!lua_isnumber(L, -1)) {
                lua_pop(L, 1);
                return 0;
            }
            dst[i] = float(lua_tonumber(L, -1));
            lua_pop(L, 1);
        }
        return n;
    }
    default:
        return 0;
    }
}

// Option tables are strict, so that a misspelled key is not silently ignored.
void checkKeys(lua_State *L, int idx, const char *what, std::initializer_list<const char *> allowed)
{
    lua_pushnil(L);
    while (lua_next(L, idx)) {
        if (lua_type(L, -2) != LUA_TSTRING)
            luaL_error(L, "%s: keys must be strings", what);
        const char *key = lua_tostring(L, -2);
        if (std::none_of(allowed.begin(), allowed.end(), [&](const char *a) { return !std::strcmp(a, key); }))
            luaL_error(L, "%s: unknown key '%s'", what, key);
        lua_pop(L, 1);
    }
}

// Pushes t[key]; pops it again and returns false when it is nil.
bool optField(lua_State *L, int t, const char *key)
{
    if (lua_getfield(L, t, key) != LUA_TNIL)
        return true;
    lua_pop(L, 1);
    return false;
}

template<typename T>
bool optNumber(lua_State *L, int t, const char *what, const char *key, T &dst)
{
    if (!optField(L, t, key))
        return false;
    if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
        luaL_error(L, "%s: '%s' must be a number", what, key);
    dst = T(lua_tonumber(L, -1));
    lua_pop(L, 1);
    return true;
}

bool optBool(lua_State *L, int t, const char *what, const char *key, bool &dst)
{
    if (!optField(L, t, key))
        return false;
    if (!lua_isboolean(L, -1))
        luaL_error(L, "%s: '%s' must be true or false", what, key);
    dst = lua_toboolean(L, -1);
    lua_pop(L, 1);
    return true;
}

// The index of t[key] among `names`, or `def` when absent.
int optChoice(lua_State *L, int t, const char *what, const char *key, std::initializer_list<const char *> names, int def)
{
    if (!optField(L, t, key))
        return def;
    if (lua_type(L, -1) == LUA_TSTRING) {
        int i = 0;
        for (const char *name : names) {
            if (!std::strcmp(name, lua_tostring(L, -1))) {
                lua_pop(L, 1);
                return i;
            }
            ++i;
        }
    }
    lua_pushliteral(L, "");
    for (const char *name : names) {
        lua_pushfstring(L, "%s%s'%s'", lua_tostring(L, -1), lua_rawlen(L, -1) ? ", " : "", name);
        lua_remove(L, -2);
    }
    return luaL_error(L, "%s: '%s' must be one of %s", what, key, lua_tostring(L, -1));
}

bool optVector(lua_State *L, int t, const char *what, const char *key, std::array<float, 3> &dst)
{
    if (!optField(L, t, key))
        return false;
    if (!readProceduralVec3(L, -1, dst.data()))
        luaL_error(L, "%s: '%s' must be a {x, y, z} vector", what, key);
    lua_pop(L, 1);
    return true;
}

// Pushes the table at t[key] and returns its index, or 0 when absent.
int optTable(lua_State *L, int t, const char *what, const char *key)
{
    if (!optField(L, t, key))
        return 0;
    if (!lua_istable(L, -1))
        luaL_error(L, "%s: '%s' must be a table", what, key);
    return lua_gettop(L);
}

const char *declaredName(lua_State *L, const char *what)
{
    const char *name = luaL_checkstring(L, 2);
    if (!validName(name, 64) || !std::strcmp(name, "main"))
        luaL_error(L, "%s: invalid name '%s' (an identifier other than 'main')", what, name);
    return name;
}

template<typename T>
bool hasName(const std::vector<T> &list, const std::string &name)
{
    return std::any_of(list.begin(), list.end(), [&](const T &item) { return item.name == name; });
}

std::size_t targetTexels(const ProceduralTarget &target, const ProceduralCanvas &canvas)
{
    const auto side = [&](int fixed, int whole) {
        return fixed ? std::size_t(fixed) : std::size_t(std::max(1.0, std::round(whole * target.scale)));
    };
    return side(target.width, canvas.width) * side(target.height, canvas.height);
}

int sceneTarget(lua_State *L)
{
    static const char *const what = "scene:target";
    EvalCtx *ctx = ctxOf(L);
    const char *name = declaredName(L, what);
    ProceduralTarget &target = ctx->target;
    target = {};
    target.name = name;
    if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE);
        checkKeys(L, 3, what, {"scale", "size", "format", "depth"});
        const bool scaled = optNumber(L, 3, what, "scale", target.scale);
        if (!(target.scale > 0.0 && target.scale <= 2.0))
            return luaL_error(L, "%s: 'scale' must be in (0, 2]", what);
        if (const int size = optTable(L, 3, what, "size")) {
            if (scaled)
                return luaL_error(L, "%s: give 'scale' or 'size', not both", what);
            int *const sides[2] = {&target.width, &target.height};
            for (int i = 0; i < 2; ++i) {
                lua_rawgeti(L, size, i + 1);
                int isInt = 0;
                const lua_Integer v = lua_tointegerx(L, -1, &isInt);
                if (!isInt || v < 1 || v > 8192)
                    return luaL_error(L, "%s: 'size' must be {width, height}, each 1 to 8192", what);
                *sides[i] = int(v);
                lua_pop(L, 1);
            }
        }
        target.format = ProceduralTarget::Format(optChoice(L, 3, what, "format", {"rgba8", "rgba16f", "depth"}, 0));
        optBool(L, 3, what, "depth", target.depth);
        if (target.format == ProceduralTarget::Format::Depth && !target.depth)
            return luaL_error(L, "%s: a depth target cannot have 'depth' = false", what);
    }

    if (hasName(ctx->out->targets, target.name))
        return luaL_error(L, "%s: '%s' is already declared", what, name);
    if (ctx->out->targets.size() >= ctx->budgets->maxTargets)
        budgetFail(L, "target", ctx->out->targets.size() + 1, ctx->budgets->maxTargets);
    const std::size_t colour = target.format == ProceduralTarget::Format::Rgba8     ? 4
                               : target.format == ProceduralTarget::Format::Rgba16F ? 8
                                                                                    : 0;
    const std::size_t bytes = targetTexels(target, ctx->canvas) * (colour + (target.depth ? 4 : 0));
    if (ctx->targetBytes + bytes > ctx->budgets->maxTargetBytes)
        budgetFail(L, "target memory", ctx->targetBytes + bytes, ctx->budgets->maxTargetBytes);
    ctx->targetBytes += bytes;
    ctx->out->targets.push_back(std::move(target));
    return 0;
}

void readPassCamera(lua_State *L, int idx, ProceduralPassCamera &cam)
{
    static const char *const what = "scene:pass camera";
    checkKeys(L, idx, what, {"eye", "target", "up", "fov", "near", "far", "width", "height", "view", "proj"});
    const auto has = [&](const char *key) {
        const bool found = optField(L, idx, key);
        if (found)
            lua_pop(L, 1);
        return found;
    };
    if (has("view") || has("proj")) {
        checkKeys(L, idx, what, {"view", "proj"});
        cam.kind = ProceduralPassCamera::Kind::Matrices;
        const struct { const char *key; float *dst; } matrices[] = {{"view", cam.view.data()}, {"proj", cam.proj.data()}};
        for (const auto &m : matrices) {
            lua_getfield(L, idx, m.key);
            if (!toProceduralMat(L, -1, m.dst))
                luaL_error(L, "%s: 'view' and 'proj' must both be a mat", what);
            lua_pop(L, 1);
        }
        return;
    }
    const bool ortho = has("width") || has("height");
    cam.kind = ortho ? ProceduralPassCamera::Kind::Ortho : ProceduralPassCamera::Kind::LookAt;
    if (!optVector(L, idx, what, "eye", cam.look.eye) || !optVector(L, idx, what, "target", cam.look.target))
        luaL_error(L, "%s: 'eye' and 'target' are required", what);
    optVector(L, idx, what, "up", cam.look.up);
    if (optNumber(L, idx, what, "fov", cam.look.fov) && ortho)
        luaL_error(L, "%s: an orthographic camera has no 'fov'", what);
    optNumber(L, idx, what, "near", cam.look.nearPlane);
    optNumber(L, idx, what, "far", cam.look.farPlane);
    if (!(cam.look.fov > 0.f && cam.look.fov < 3.14159f) || cam.look.nearPlane <= 0.f
        || cam.look.farPlane <= cam.look.nearPlane)
        luaL_error(L, "%s: invalid fov or clip range", what);
    if (ortho) {
        optNumber(L, idx, what, "width", cam.orthoWidth);
        optNumber(L, idx, what, "height", cam.orthoHeight);
        if (!(cam.orthoWidth > 0.f && cam.orthoHeight > 0.f))
            luaL_error(L, "%s: 'width' and 'height' must both be positive", what);
    }
}

int scenePass(lua_State *L)
{
    static const char *const what = "scene:pass";
    EvalCtx *ctx = ctxOf(L);
    const char *name = declaredName(L, what);
    ProceduralPass &pass = ctx->pass;
    pass = {};
    pass.name = name;
    if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE);
        checkKeys(L, 3, what, {"stage", "target", "clear", "mirror", "camera"});
        pass.stage = ProceduralPass::Stage(optChoice(L, 3, what, "stage", {"before", "after"}, 0));
        if (optField(L, 3, "target")) {
            if (lua_type(L, -1) != LUA_TSTRING || !validName(lua_tostring(L, -1), 64))
                return luaL_error(L, "%s: 'target' must be a target name", what);
            pass.target = lua_tostring(L, -1);
            lua_pop(L, 1);
        }
        if (const int clear = optTable(L, 3, what, "clear")) {
            for (int i = 0; i < 4; ++i) {
                lua_rawgeti(L, clear, i + 1);
                if (lua_type(L, -1) != LUA_TNUMBER)
                    return luaL_error(L, "%s: 'clear' must be {r, g, b, a}", what);
                pass.clear[std::size_t(i)] = float(lua_tonumber(L, -1));
                lua_pop(L, 1);
            }
        }
        const int mirror = optTable(L, 3, what, "mirror");
        if (mirror) {
            checkKeys(L, mirror, "scene:pass mirror", {"point", "normal"});
            pass.camera.kind = ProceduralPassCamera::Kind::Mirror;
            optVector(L, mirror, "scene:pass mirror", "point", pass.camera.point);
            std::array<float, 3> &n = pass.camera.normal;
            optVector(L, mirror, "scene:pass mirror", "normal", n);
            const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (!(l > 0.f))
                return luaL_error(L, "%s: the mirror 'normal' must not be zero", what);
            for (float &c : n)
                c /= l;
        }
        if (const int camera = optTable(L, 3, what, "camera")) {
            if (mirror)
                return luaL_error(L, "%s: give 'mirror' or 'camera', not both", what);
            readPassCamera(L, camera, pass.camera);
        }
    }

    if (hasName(ctx->out->passes, pass.name))
        return luaL_error(L, "%s: '%s' is already declared", what, name);
    if (pass.stage == ProceduralPass::Stage::Before && pass.target.empty())
        return luaL_error(L, "%s: '%s' runs before the main pass, so it needs a 'target'", what, name);
    ctx->out->passes.push_back(std::move(pass));
    return 0;
}

int sceneOutput(lua_State *L)
{
    static const char *const what = "scene:output";
    EvalCtx *ctx = ctxOf(L);
    luaL_checktype(L, 2, LUA_TTABLE);
    checkKeys(L, 2, what, {"hdr", "linear", "tonemap", "exposure", "bloom"});
    ProceduralOutput output;
    optBool(L, 2, what, "hdr", output.hdr);
    optBool(L, 2, what, "linear", output.linear);
    output.hdr = output.hdr || output.linear;
    output.tonemap = ProceduralOutput::Tonemap(optChoice(L, 2, what, "tonemap", {"none", "aces", "agx"}, 0));
    optNumber(L, 2, what, "exposure", output.exposure);
    if (output.exposure < 0.f)
        return luaL_error(L, "%s: 'exposure' must not be negative", what);
    if (const int bloom = optTable(L, 2, what, "bloom")) {
        static const char *const inBloom = "scene:output bloom";
        checkKeys(L, bloom, inBloom, {"amount", "threshold", "radius"});
        ProceduralOutput::Bloom &b = output.bloom;
        optNumber(L, bloom, inBloom, "amount", b.amount);
        optNumber(L, bloom, inBloom, "threshold", b.threshold);
        optNumber(L, bloom, inBloom, "radius", b.radius);
        if (b.amount < 0.f || b.amount > 4.f)
            return luaL_error(L, "%s: 'amount' must be in [0, 4]", inBloom);
        if (b.threshold < 0.f || b.threshold > 16.f)
            return luaL_error(L, "%s: 'threshold' must be in [0, 16]", inBloom);
        if (b.radius < 0.f || b.radius > 1.f)
            return luaL_error(L, "%s: 'radius' must be in [0, 1]", inBloom);
        // Even at amount 0, so that a glow keyed down to nothing does not switch the dither off.
        output.hdr = true;
        lua_pop(L, 1);
    }
    ctx->out->output = output;
    return 0;
}

int sceneEnvironment(lua_State *L)
{
    static const char *const what = "scene:environment";
    luaL_checktype(L, 2, LUA_TTABLE);
    checkKeys(L, 2, what, {"rig", "intensity"});
    ProceduralEnvironment environment;
    const int rig = optChoice(L, 2, what, "rig", {"studio", "three-point", "sunset"}, 0);
    environment.rig = ProceduralEnvironment::Rig(rig + int(ProceduralEnvironment::Rig::Studio));
    optNumber(L, 2, what, "intensity", environment.intensity);
    if (environment.intensity < 0.f)
        return luaL_error(L, "%s: 'intensity' must not be negative", what);
    ctxOf(L)->out->environment = environment;
    return 0;
}

// Appends ", item" (or "item" first) to the string on top of the stack.
void appendToList(lua_State *L, const char *item)
{
    lua_pushfstring(L, "%s%s%s", lua_tostring(L, -1), lua_rawlen(L, -1) ? ", " : "", item);
    lua_remove(L, -2);
}

// The mat at `idx`. mesh:transform divides by w, which a matrix can only do in the vertex shader when
// it is the same everywhere, so a perspective is refused.
void readAffine(lua_State *L, int idx, const char *what, const char *key, std::array<float, 16> &out)
{
    float m[16];
    if (!toProceduralMat(L, idx, m))
        luaL_error(L, "%s: '%s' must be a mat", what, key);
    if (m[3] != 0.f || m[7] != 0.f || m[11] != 0.f || m[15] == 0.f)
        luaL_error(L, "%s: '%s' must not be a perspective matrix", what, key);
    for (std::size_t i = 0; i < 16; ++i) {
        out[i] = m[i] / m[15];
        if (!std::isfinite(out[i]))
            luaL_error(L, "%s: '%s' must hold finite numbers", what, key);
    }
}

// The linked list {node, matrixOrFalse, previousOrFalse} at the stack's top, which it pops. Read raw, so
// no metamethod runs, and bounded, so a list that bites its tail ends in an error.
void readTrace(lua_State *L, std::vector<ProceduralTraceStep> &trace)
{
    static const char *const what = "scene:add trace";
    luaL_checkstack(L, 8, what);
    while (lua_type(L, -1) != LUA_TBOOLEAN) {
        if (!lua_istable(L, -1))
            luaL_error(L, "%s: a step must be {node, matrix or false, previous step or false}", what);
        if (trace.size() >= kMaxTraceSteps)
            luaL_error(L, "%s: more than %d steps", what, int(kMaxTraceSteps));
        const int step = lua_gettop(L);
        int fields = 0;
        lua_pushnil(L);
        while (fields <= 3 && lua_next(L, step)) {
            ++fields;
            lua_pop(L, 1);
        }
        lua_settop(L, step);
        lua_rawgeti(L, step, 1);
        lua_rawgeti(L, step, 2);
        lua_rawgeti(L, step, 3);
        const auto isFalse = [L](int idx) { return lua_isboolean(L, idx) && !lua_toboolean(L, idx); };
        std::size_t length = 0;
        const char *node = lua_type(L, step + 1) == LUA_TSTRING ? lua_tolstring(L, step + 1, &length) : nullptr;
        if (fields != 3 || !node || !validName(node, 64) || std::strlen(node) != length
            || !(isFalse(step + 3) || lua_istable(L, step + 3)))
            luaL_error(L, "%s: a step must be {node, matrix or false, previous step or false}", what);
        chargeProceduralBytes(L, sizeof(ProceduralTraceStep) + length);
        ProceduralTraceStep &out = trace.emplace_back();
        out.node = node;
        if (!isFalse(step + 2)) {
            readAffine(L, step + 2, what, "matrix", out.matrix);
            out.hasMatrix = true;
        }
        lua_replace(L, step);
        lua_settop(L, step);
    }
    lua_pop(L, 1);
}

void readDrawState(lua_State *L, int idx, ProceduralMeshEntry &entry)
{
    ProceduralDrawState &state = entry.state;
    static const char *const what = "scene:add state";
    luaL_checktype(L, idx, LUA_TTABLE);
    checkKeys(L, idx, what, {"pass", "blend", "depthWrite", "depthTest", "cull", "castShadow", "transform", "trace"});
    if (optField(L, idx, "pass")) {
        const int value = lua_gettop(L);
        const auto append = [&] {
            if (lua_type(L, -1) != LUA_TSTRING)
                luaL_error(L, "%s: 'pass' must be a pass name or a list of them", what);
            const char *name = lua_tostring(L, -1);
            if (std::find(state.passes.begin(), state.passes.end(), name) == state.passes.end())
                state.passes.emplace_back(name);
        };
        if (lua_istable(L, value)) {
            const lua_Integer n = lua_Integer(lua_rawlen(L, value));
            if (n == 0)
                luaL_error(L, "%s: 'pass' must name at least one pass", what);
            for (lua_Integer i = 1; i <= n; ++i) {
                lua_rawgeti(L, value, i);
                append();
                lua_pop(L, 1);
            }
        } else {
            append();
        }
        lua_pop(L, 1);
    }
    state.blend = ProceduralDrawState::Blend(optChoice(L, idx, what, "blend", {"alpha", "add", "none"}, 0));
    optBool(L, idx, what, "depthWrite", state.depthWrite);
    optBool(L, idx, what, "depthTest", state.depthTest);
    state.cull = ProceduralDrawState::Cull(optChoice(L, idx, what, "cull", {"none", "back", "front"}, int(state.cull)));
    if (!optBool(L, idx, what, "castShadow", state.castShadow))
        state.castShadow = state.castShadow && state.blend != ProceduralDrawState::Blend::Add;
    if (optField(L, idx, "transform")) {
        readAffine(L, -1, what, "transform", entry.transform);
        lua_pop(L, 1);
    }
    if (optTable(L, idx, what, "trace"))
        readTrace(L, entry.trace);
}

// The key and value on top of the stack. Strict where a package's own shader is not, since here the
// parameters are known.
void readMaterialParam(lua_State *L, const ProceduralMaterial &material, ProceduralMeshEntry &entry)
{
    const char *key = lua_tostring(L, -2);
    const ProceduralMaterialParam *param = material.param(key);
    if (!param) {
        lua_pushliteral(L, "");
        for (const ProceduralMaterialParam &p : material.params)
            appendToList(L, p.name);
        luaL_error(L, "scene:add: %s has no '%s'; it has %s", material.name, key, lua_tostring(L, -1));
        return;
    }
    if (param->components == 0) {
        if (lua_type(L, -1) != LUA_TSTRING)
            luaL_error(L, "scene:add: %s '%s' must be a texture name", material.name, key);
        // It would hold colour as the scene stores it, and the material expects a picture's sRGB.
        if (*lua_tostring(L, -1) == '@')
            luaL_error(L, "scene:add: %s '%s' must be an image of the package, not a target", material.name, key);
        entry.textures[key] = lua_tostring(L, -1);
        return;
    }
    float v[16];
    const int count = uniformValue(L, -1, v);
    if (param->components == 4 && count == 3) {
        v[3] = 1.f;
    } else if (count != param->components) {
        luaL_error(L, "scene:add: %s '%s' must be %s", material.name, key,
                   param->components == 1   ? "a number"
                   : param->components == 3 ? "{r, g, b}"
                                            : "{r, g, b} or {r, g, b, a}");
    }
    entry.uniforms[key].assign(v, v + param->components);
}

int sceneAdd(lua_State *L)
{
    EvalCtx *ctx = ctxOf(L);
    if (!toProceduralMesh(L, 2))
        return luaL_error(L, "scene:add: first argument must be a mesh");
    const char *shader = luaL_checkstring(L, 3);
    const ProceduralMaterial *material = nullptr;
    ProceduralMeshEntry &entry = ctx->entry;
    entry = {};
    if (isBuiltinShaderName(shader)) {
        const ProceduralMaterialPreset *preset = proceduralMaterialPreset(shader);
        material = proceduralMaterial(preset ? preset->material : shader);
        if (!material) {
            lua_pushliteral(L, "");
            for (const ProceduralMaterial &m : proceduralMaterials())
                appendToList(L, m.name);
            for (const ProceduralMaterialPreset &p : proceduralMaterialPresets())
                appendToList(L, p.name);
            return luaL_error(L, "scene:add: no built-in material '%s'; there are %s", shader, lua_tostring(L, -1));
        }
        for (const ProceduralMaterialParam &p : material->params) {
            if (p.components > 0)
                entry.uniforms[p.name].assign(p.value.begin(), p.value.begin() + p.components);
        }
        entry.state.castShadow = material->castShadow;
        if (preset) {
            for (const auto &[name, values] : preset->values)
                entry.uniforms[name] = values;
            if (preset->cullBack)
                entry.state.cull = ProceduralDrawState::Cull::Back;
        }
    } else if (!validName(shader, 64)) {
        return luaL_error(L, "scene:add: invalid shader name '%s'", shader);
    } else if (ctx->shaders && std::find(ctx->shaders->begin(), ctx->shaders->end(), shader) == ctx->shaders->end()) {
        lua_pushliteral(L, "");
        for (const std::string &name : *ctx->shaders)
            appendToList(L, name.c_str());
        return luaL_error(L, "scene:add: unknown shader '%s'; the package has %s, and built-in materials start with 'drift.'",
                          shader, lua_rawlen(L, -1) ? lua_tostring(L, -1) : "none of its own");
    }
    if (!lua_isnoneornil(L, 4)) {
        luaL_checktype(L, 4, LUA_TTABLE);
        lua_pushnil(L);
        while (lua_next(L, 4)) {
            if (lua_type(L, -2) != LUA_TSTRING || !validName(lua_tostring(L, -2), 64))
                return luaL_error(L, "scene:add: uniform names must be identifiers");
            if (material) {
                readMaterialParam(L, *material, entry);
            } else if (lua_type(L, -1) == LUA_TSTRING) {
                entry.textures[lua_tostring(L, -2)] = lua_tostring(L, -1);
            } else {
                float v[16];
                const int count = uniformValue(L, -1, v);
                if (!count)
                    return luaL_error(L, "scene:add: uniform '%s' must be a number, boolean, vec2-4 table, mat or texture name",
                                      lua_tostring(L, -2));
                entry.uniforms[lua_tostring(L, -2)].assign(v, v + count);
            }
            lua_pop(L, 1);
        }
    }
    if (!lua_isnoneornil(L, 5))
        readDrawState(L, 5, entry);

    // Fetched only now: reading the tables above can run script code, which may replace the mesh data.
    const ProceduralMesh *mesh = toProceduralMesh(L, 2);
    std::size_t n = mesh->vertexCount();
    if (n == 0)
        return luaL_error(L, "scene:add: mesh has no vertices");
    if ((!mesh->normal.empty() && mesh->normal.size() != n * 3) || (!mesh->uv.empty() && mesh->uv.size() != n * 2)
        || (!mesh->color.empty() && mesh->color.size() != n * 4))
        return luaL_error(L, "scene:add: attribute sizes do not match the vertex count");
    for (const auto &c : mesh->custom)
        if (c.data.size() != n * std::size_t(c.components))
            return luaL_error(L, "scene:add: attribute '%s' does not match the vertex count", c.name.c_str());

    const bool wireframe = material && std::string_view(material->name) == "drift.wireframe"
                           && mesh->topology == ProceduralMesh::Topology::Triangles;
    if (wireframe && !mesh->indices.empty())
        n = mesh->indices.size();
    if (ctx->vertexTotal + n > ctx->budgets->maxVertices)
        budgetFail(L, "vertex", ctx->vertexTotal + n, ctx->budgets->maxVertices);
    const std::size_t inst = mesh->instanceCount();
    if (ctx->instanceTotal + inst > ctx->budgets->maxInstances)
        budgetFail(L, "instance", ctx->instanceTotal + inst, ctx->budgets->maxInstances);
    ctx->vertexTotal += n;
    ctx->instanceTotal += inst;

    entry.mesh = wireframe ? proceduralWireframeMesh(*mesh) : shareProceduralMesh(L, 2);
    entry.shader = material ? material->name : shader;
    ctx->out->meshes.push_back(std::move(entry));
    return 0;
}

int sceneLight(lua_State *L)
{
    EvalCtx *ctx = ctxOf(L);
    luaL_checktype(L, 2, LUA_TTABLE);
    if (ctx->out->lights.size() >= kMaxLights)
        return luaL_error(L, "scene:light: at most %d lights", int(kMaxLights));
    ProceduralLight light;
    lua_getfield(L, 2, "type");
    const char *type = lua_isnil(L, -1) ? "point" : luaL_checkstring(L, -1);
    if (!std::strcmp(type, "point")) light.type = ProceduralLight::Type::Point;
    else if (!std::strcmp(type, "directional")) light.type = ProceduralLight::Type::Directional;
    else if (!std::strcmp(type, "spot")) light.type = ProceduralLight::Type::Spot;
    else return luaL_error(L, "scene:light: type must be point, directional or spot");
    lua_pop(L, 1);
    auto vec = [&](const char *key, std::array<float, 3> &dst) {
        lua_getfield(L, 2, key);
        if (!lua_isnil(L, -1) && !readProceduralVec3(L, -1, dst.data()))
            luaL_error(L, "scene:light: '%s' must be a {x, y, z} vector", key);
        lua_pop(L, 1);
    };
    auto num = [&](const char *key, float &dst) {
        lua_getfield(L, 2, key);
        if (!lua_isnil(L, -1))
            dst = float(luaL_checknumber(L, -1));
        lua_pop(L, 1);
    };
    vec("pos", light.pos);
    vec("dir", light.dir);
    vec("color", light.color);
    num("intensity", light.intensity);
    num("range", light.range);
    light.cone = 0.5f;
    num("cone", light.cone);
    const float l = std::sqrt(light.dir[0] * light.dir[0] + light.dir[1] * light.dir[1] + light.dir[2] * light.dir[2]);
    if (l > 0.f)
        for (float &c : light.dir)
            c /= l;
    if (lua_getfield(L, 2, "shadow") != LUA_TNIL) {
        static const char *const what = "scene:light shadow";
        ProceduralShadow &shadow = light.shadow;
        if (lua_istable(L, -1)) {
            const int t = lua_gettop(L);
            shadow.enabled = true;
            checkKeys(L, t, what, {"size", "bias", "center", "extent"});
            double size = shadow.size;
            optNumber(L, t, what, "size", size);
            if (!(size >= 256 && size <= 4096 && size == std::floor(size)))
                return luaL_error(L, "%s: 'size' must be a whole number from 256 to 4096", what);
            shadow.size = int(size);
            optNumber(L, t, what, "bias", shadow.bias);
            const bool hasCenter = optVector(L, t, what, "center", shadow.center);
            const bool hasExtent = optNumber(L, t, what, "extent", shadow.extent);
            if (hasCenter != hasExtent)
                return luaL_error(L, "%s: 'center' and 'extent' go together", what);
            if (hasExtent && light.type != ProceduralLight::Type::Directional)
                return luaL_error(L, "%s: 'center' and 'extent' are for directional lights", what);
            if (hasExtent && !(shadow.extent > 0.f))
                return luaL_error(L, "%s: 'extent' must be positive", what);
            shadow.hasBounds = hasExtent;
        } else if (lua_isboolean(L, -1)) {
            shadow.enabled = lua_toboolean(L, -1);
        } else {
            return luaL_error(L, "scene:light: 'shadow' must be true, false or a table");
        }
    }
    lua_pop(L, 1);
    if (light.shadow.enabled) {
        if (light.type == ProceduralLight::Type::Point)
            return luaL_error(L, "scene:light: point lights cannot cast shadows");
        // Lit without its shadow rather than an error: the limit is lower on phones and the web, and a
        // package made on a desktop should still draw there. evaluate() logs the warning.
        if (++ctx->shadowLights > ctx->budgets->maxShadowLights)
            light.shadow.enabled = false;
    }
    ctx->out->lights.push_back(light);
    return 0;
}

int sceneCamera(lua_State *L)
{
    EvalCtx *ctx = ctxOf(L);
    luaL_checktype(L, 2, LUA_TTABLE);
    ProceduralSceneCamera cam;
    auto vec = [&](const char *key, std::array<float, 3> &dst, bool required) {
        lua_getfield(L, 2, key);
        if (lua_isnil(L, -1) ? required : !readProceduralVec3(L, -1, dst.data()))
            luaL_error(L, "scene:camera: '%s' must be a {x, y, z} vector", key);
        lua_pop(L, 1);
    };
    auto num = [&](const char *key, float &dst) {
        lua_getfield(L, 2, key);
        if (!lua_isnil(L, -1))
            dst = float(luaL_checknumber(L, -1));
        lua_pop(L, 1);
    };
    vec("eye", cam.eye, true);
    vec("target", cam.target, true);
    vec("up", cam.up, false);
    num("fov", cam.fov);
    num("near", cam.nearPlane);
    num("far", cam.farPlane);
    if (!(cam.fov > 0.f && cam.fov < 3.14159f) || cam.nearPlane <= 0.f || cam.farPlane <= cam.nearPlane)
        return luaL_error(L, "scene:camera: invalid fov or clip range");
    ctx->out->camera = cam;
    ctx->out->hasCamera = true;
    return 0;
}

int cameraIndex(lua_State *L)
{
    ctxOf(L)->cameraRead = true;
    lua_pushvalue(L, 2);
    lua_rawget(L, lua_upvalueindex(2));
    return 1;
}

int cameraPairs(lua_State *L)
{
    ctxOf(L)->cameraRead = true;
    lua_getglobal(L, "next");
    lua_pushvalue(L, lua_upvalueindex(2));
    lua_pushnil(L);
    return 3;
}

int readOnly(lua_State *L)
{
    return luaL_error(L, "this table is read-only");
}

void pushVec3(lua_State *L, const std::array<float, 3> &v)
{
    pushProceduralVec3(L, v[0], v[1], v[2]);
}

void pushParams(lua_State *L, const ProceduralParams &params)
{
    lua_createtable(L, 0, int(params.size()));
    for (const auto &[key, p] : params) {
        switch (p.kind) {
        case ProceduralParam::Kind::Number: lua_pushnumber(L, p.number); break;
        case ProceduralParam::Kind::Bool: lua_pushboolean(L, p.boolean); break;
        case ProceduralParam::Kind::String: lua_pushlstring(L, p.string.data(), p.string.size()); break;
        case ProceduralParam::Kind::Vector: {
            lua_createtable(L, int(p.vector.size()), 4);
            static const char *const names[4] = {"x", "y", "z", "w"};
            for (std::size_t i = 0; i < p.vector.size(); ++i) {
                lua_pushnumber(L, p.vector[i]);
                lua_rawseti(L, -2, lua_Integer(i + 1));
                if (i < 4) {
                    lua_pushnumber(L, p.vector[i]);
                    lua_setfield(L, -2, names[i]);
                }
            }
            break;
        }
        }
        lua_setfield(L, -2, key.c_str());
    }
}

void pushCamera(lua_State *L, EvalCtx *ctx, const ProceduralCameraInput &c)
{
    lua_createtable(L, 0, 9); // backing
    pushVec3(L, c.eye);
    lua_setfield(L, -2, "eye");
    pushVec3(L, c.right);
    lua_setfield(L, -2, "right");
    pushVec3(L, c.up);
    lua_setfield(L, -2, "up");
    pushVec3(L, c.forward);
    lua_setfield(L, -2, "forward");
    lua_pushnumber(L, c.fov);
    lua_setfield(L, -2, "fov");
    lua_pushnumber(L, c.nearPlane);
    lua_setfield(L, -2, "near");
    lua_pushnumber(L, c.farPlane);
    lua_setfield(L, -2, "far");
    pushProceduralMat(L, c.view.data());
    lua_setfield(L, -2, "view");
    pushProceduralMat(L, c.proj.data());
    lua_setfield(L, -2, "proj");

    // The proxy is empty so every access goes through __index and is seen.
    lua_newtable(L);
    lua_newtable(L); // metatable
    lua_pushlightuserdata(L, ctx);
    lua_pushvalue(L, -4);
    lua_pushcclosure(L, cameraIndex, 2);
    lua_setfield(L, -2, "__index");
    lua_pushlightuserdata(L, ctx);
    lua_pushvalue(L, -4);
    lua_pushcclosure(L, cameraPairs, 2);
    lua_setfield(L, -2, "__pairs");
    lua_pushcfunction(L, readOnly);
    lua_setfield(L, -2, "__newindex");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, -2);
    lua_remove(L, -2); // backing
}

// `time` and `frame` are not among the globals until something asks for them, so whatever does is seen.
// From then on they are ordinary globals and the table has no metatable, as if it had always been so.
// That makes one read enough, and any other way to look at the table safe once it has called this:
// reading by name (whoever does it, through _G, _ENV or another table's __index), assigning to them, and
// the functions of guardClock, which look past metamethods.
void showClock(lua_State *L, EvalCtx *ctx)
{
    if (ctx->timeRead)
        return;
    ctx->timeRead = true;
    lua_pushglobaltable(L);
    lua_pushnil(L);
    lua_setmetatable(L, -2);
    lua_pushnumber(L, ctx->time);
    lua_setfield(L, -2, "time");
    lua_pushinteger(L, ctx->frame);
    lua_setfield(L, -2, "frame");
    lua_pop(L, 1);
}

bool namesClock(lua_State *L, int idx)
{
    if (lua_type(L, idx) != LUA_TSTRING)
        return false;
    const char *key = lua_tostring(L, idx);
    return !std::strcmp(key, "time") || !std::strcmp(key, "frame");
}

int globalsIndex(lua_State *L)
{
    if (namesClock(L, 2))
        showClock(L, ctxOf(L));
    lua_pushvalue(L, 2);
    lua_rawget(L, 1);
    return 1;
}

int globalsNewIndex(lua_State *L)
{
    if (namesClock(L, 2))
        showClock(L, ctxOf(L));
    lua_rawset(L, 1);
    return 0;
}

// Stands in for a function that reaches a table's own content. Upvalues: the one the original has (so it
// can run in this frame and its errors stay the same), the context, the original, and whether only a
// call that names the clock counts.
int guardClock(lua_State *L)
{
    auto *ctx = static_cast<EvalCtx *>(lua_touserdata(L, lua_upvalueindex(2)));
    if (!ctx->timeRead && lua_istable(L, 1)) {
        lua_pushglobaltable(L);
        const bool globals = lua_rawequal(L, 1, -1);
        lua_pop(L, 1);
        if (globals && (!lua_toboolean(L, lua_upvalueindex(4)) || (lua_gettop(L) >= 2 && namesClock(L, 2))))
            showClock(L, ctx);
    }
    return lua_tocfunction(L, lua_upvalueindex(3))(L);
}

void hideClock(lua_State *L, EvalCtx *ctx)
{
    const struct { const char *name; bool byKey; } raw[] = {
        {"next", false}, {"pairs", false}, {"getmetatable", false}, {"setmetatable", false}, {"rawget", true}, {"rawset", true}};
    for (const auto &fn : raw) {
        lua_getglobal(L, fn.name);
        if (!lua_getupvalue(L, -1, 1))
            lua_pushnil(L);
        lua_insert(L, -2);
        lua_pushlightuserdata(L, ctx);
        lua_insert(L, -2);
        lua_pushboolean(L, fn.byKey);
        lua_pushcclosure(L, guardClock, 4);
        lua_setglobal(L, fn.name);
    }
    lua_pushglobaltable(L);
    lua_createtable(L, 0, 2);
    const struct { const char *name; lua_CFunction fn; } events[] = {{"__index", globalsIndex}, {"__newindex", globalsNewIndex}};
    for (const auto &event : events) {
        lua_pushlightuserdata(L, ctx);
        lua_pushcclosure(L, event.fn, 1);
        lua_setfield(L, -2, event.name);
    }
    lua_setmetatable(L, -2);
    lua_pop(L, 1);
}

void pushScene(lua_State *L, EvalCtx *ctx)
{
    lua_newtable(L);
    lua_newtable(L); // __index methods
    const struct { const char *name; lua_CFunction fn; } methods[] = {
        {"add", sceneAdd},     {"light", sceneLight}, {"camera", sceneCamera},
        {"target", sceneTarget}, {"pass", scenePass},   {"output", sceneOutput},
        {"environment", sceneEnvironment}};
    for (const auto &m : methods) {
        lua_pushlightuserdata(L, ctx);
        lua_pushcclosure(L, m.fn, 1);
        lua_setfield(L, -2, m.name);
    }
    lua_newtable(L); // metatable
    lua_insert(L, -2);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, readOnly);
    lua_setfield(L, -2, "__newindex");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, -2);
}

void transformPoint(const float *m, const float *p, float *o)
{
    for (int r = 0; r < 3; ++r)
        o[r] = m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r];
}

void finalize(ProceduralScene &scene)
{
    ProceduralStats &st = scene.stats;
    st.meshCount = scene.meshes.size();
    for (const ProceduralMeshEntry &e : scene.meshes) {
        const ProceduralMesh &m = *e.mesh;
        st.vertexCount += m.vertexCount();
        st.instanceCount += std::max<std::size_t>(1, m.instanceCount());
        if (m.topology == ProceduralMesh::Topology::Triangles)
            st.triangleCount += m.indices.size() / 3;
        auto grow = [&](const float *p) {
            if (!scene.aabbValid) {
                scene.aabbMin = {p[0], p[1], p[2]};
                scene.aabbMax = scene.aabbMin;
                scene.aabbValid = true;
                return;
            }
            for (std::size_t a = 0; a < 3; ++a) {
                scene.aabbMin[a] = std::min(scene.aabbMin[a], p[a]);
                scene.aabbMax[a] = std::max(scene.aabbMax[a], p[a]);
            }
        };
        float o[3];
        if (e.hasTransform() && m.instanceCount() == 0) {
            // Vertex by vertex: the corners of a turned box reach further than what is in it.
            for (std::size_t i = 0; i < m.vertexCount(); ++i) {
                transformPoint(e.transform.data(), &m.position[i * 3], o);
                grow(o);
            }
            continue;
        }
        std::array<float, 3> mn, mx;
        if (!m.bounds(mn, mx))
            continue;
        const std::size_t n = std::max<std::size_t>(1, m.instanceCount());
        for (std::size_t i = 0; i < n; ++i)
            for (int corner = 0; corner < 8; ++corner) {
                const float c[3] = {(corner & 1) ? mx[0] : mn[0], (corner & 2) ? mx[1] : mn[1], (corner & 4) ? mx[2] : mn[2]};
                if (m.instanceCount() == 0) {
                    grow(c);
                } else {
                    transformPoint(&m.instances[i * 16], c, o);
                    if (e.hasTransform()) {
                        const float placed[3] = {o[0], o[1], o[2]};
                        transformPoint(e.transform.data(), placed, o);
                    }
                    grow(o);
                }
            }
    }
}

// Linear light needs the precision: with scene:output{linear = true} every colour target is half float.
// Only known once the script is done. Returns an error or an empty string.
std::string widenTargets(EvalCtx &ctx)
{
    for (ProceduralTarget &target : ctx.out->targets) {
        if (target.format != ProceduralTarget::Format::Rgba8)
            continue;
        target.format = ProceduralTarget::Format::Rgba16F;
        ctx.targetBytes += targetTexels(target, ctx.canvas) * 4;
    }
    if (ctx.targetBytes <= ctx.budgets->maxTargetBytes)
        return {};
    return "scene:output{linear = true} stores every colour target as rgba16f: " + std::to_string(ctx.targetBytes)
           + " bytes of targets, and the budget is " + std::to_string(ctx.budgets->maxTargetBytes);
}

// The checks that need every declaration, since the script may make them in any order. Returns the
// first problem, or an empty string.
std::string checkReferences(const ProceduralScene &scene, const ProceduralAssetSet *assets)
{
    std::map<std::string, const ProceduralTarget *> targets;
    for (const ProceduralTarget &t : scene.targets)
        targets[t.name] = &t;

    // Where each pass runs: the Before ones, then main, then the After ones.
    const std::size_t mainAt = std::size_t(std::count_if(scene.passes.begin(), scene.passes.end(), [](const auto &p) {
        return p.stage == ProceduralPass::Stage::Before;
    }));
    std::map<std::string, std::size_t> order{{"main", mainAt}};
    std::map<std::string, std::string> writes{{"main", {}}};
    std::map<std::string, std::size_t> firstWrite;
    std::size_t before = 0, after = mainAt + 1;
    for (const ProceduralPass &p : scene.passes) {
        const std::size_t at = p.stage == ProceduralPass::Stage::Before ? before++ : after++;
        order[p.name] = at;
        writes[p.name] = p.target;
        if (p.target.empty())
            continue;
        if (!targets.count(p.target))
            return "scene:pass '" + p.name + "': unknown target '" + p.target + "'";
        const auto [it, added] = firstWrite.emplace(p.target, at);
        if (!added)
            it->second = std::min(it->second, at);
    }

    const std::vector<std::string> mainOnly{"main"};
    for (const ProceduralMeshEntry &e : scene.meshes) {
        const std::string who = "scene:add (shader '" + e.shader + "'): ";
        const std::vector<std::string> &passes = e.state.passes.empty() ? mainOnly : e.state.passes;
        for (const std::string &pass : passes)
            if (!order.count(pass))
                return who + "unknown pass '" + pass + "'";
        for (const auto &[sampler, ref] : e.textures) {
            if (!ref.starts_with('@')) {
                if (!assets || !assets->textures.count(ref))
                    return who + "unknown texture '" + ref + "'";
                continue;
            }
            std::string name = ref.substr(1);
            const bool depth = name.ends_with(".depth");
            if (depth)
                name.resize(name.size() - 6);
            if (name == "main") {
                for (const std::string &pass : passes)
                    if (order.at(pass) <= mainAt)
                        return who + "'" + ref + "' can only be read in an after pass, not in '" + pass + "'";
                continue;
            }
            const auto target = targets.find(name);
            if (target == targets.end())
                return who + "unknown target in '" + ref + "'";
            if (depth && !target->second->depth)
                return who + "'" + ref + "': that target has no depth";
            if (!depth && target->second->format == ProceduralTarget::Format::Depth)
                return who + "'" + ref + "': a depth target has no colour";
            for (const std::string &pass : passes) {
                if (writes.at(pass) == name)
                    return who + "pass '" + pass + "' reads '" + ref + "', its own target";
                const auto first = firstWrite.find(name);
                if (first == firstWrite.end() || first->second > order.at(pass))
                    return who + "pass '" + pass + "' reads '" + ref + "' before any pass has written it";
            }
        }
    }
    return {};
}

void makeErrorScene(ProceduralScene &scene, std::string error)
{
    scene.meshes.clear();
    scene.lights.clear();
    scene.hasCamera = false;
    scene.targets.clear();
    scene.passes.clear();
    scene.output = {};
    scene.environment = {};
    scene.errors.push_back(std::move(error));
}

} // namespace

ProceduralScene ProceduralEvaluator::evaluate(const std::string &source, const ProceduralParams &params, double t,
                                              const ProceduralCameraInput &camera, const ProceduralCanvas &canvas,
                                              const ProceduralBudgets &budgets, int frame, std::int64_t seed,
                                              const std::shared_ptr<const ProceduralAssetSet> &assets,
                                              const std::optional<std::vector<std::string>> &shaders)
{
    const auto started = std::chrono::steady_clock::now();
    ProceduralScene scene;
    EvalCtx ctx;
    ctx.out = &scene;
    ctx.budgets = &budgets;
    ctx.shaders = shaders ? &*shaders : nullptr;
    ctx.canvas = canvas;
    ctx.time = t;
    ctx.frame = frame;
    std::string error;
    std::size_t luaPeak = 0;
    {
        LuaSandbox::Limits limits;
        limits.memoryBytes = budgets.luaMemoryBytes;
        limits.deadline = std::chrono::milliseconds(budgets.deadlineMs);
        limits.maxLogLines = budgets.maxLogLines;
        LuaSandbox sandbox(limits);
        lua_State *L = sandbox.state();

        GeometryLimits geometry;
        geometry.maxVertices = budgets.maxVertices;
        geometry.maxInstances = budgets.maxInstances;
        geometry.maxWork = budgets.maxWork;
        geometry.maxNativeBytes = budgets.nativeMemoryBytes;
        geometry.assets = assets.get();
        registerProceduralGeometry(L, &geometry);

        lua_pushinteger(L, lua_Integer(seed));
        lua_setglobal(L, "seed");
        pushParams(L, params);
        lua_setglobal(L, "params");
        lua_createtable(L, 0, 2);
        lua_pushinteger(L, canvas.width);
        lua_setfield(L, -2, "w");
        lua_pushinteger(L, canvas.height);
        lua_setfield(L, -2, "h");
        lua_setglobal(L, "canvas");
        lua_createtable(L, 0, 1);
        lua_pushinteger(L, lua_Integer(budgets.maxInstances));
        lua_setfield(L, -2, "instances");
        lua_setglobal(L, "limits");
        pushCamera(L, &ctx, camera);
        lua_setglobal(L, "camera");
        pushScene(L, &ctx);
        lua_setglobal(L, "scene");
        hideClock(L, &ctx);

        const bool ok = sandbox.run(source, "=main.lua", &error);
        if (ok && scene.output.linear)
            error = widenTargets(ctx);
        scene.log = sandbox.takeLog();
        if (ctx.shadowLights > budgets.maxShadowLights) {
            scene.log.push_back("warning: " + std::to_string(ctx.shadowLights) + " lights ask for shadows and this device draws "
                                + std::to_string(budgets.maxShadowLights) + "; the later ones are lit without shadows");
        }
        luaPeak = sandbox.memoryUsed();
        if (ok && error.empty())
            error = checkReferences(scene, assets.get());
        if (!error.empty() || !ok)
            makeErrorScene(scene, std::move(error));
    }
    scene.cameraRead = ctx.cameraRead;
    scene.timeRead = ctx.timeRead;
    if (scene.ok())
        finalize(scene);
    scene.stats.luaBytesPeak = luaPeak;
    scene.stats.elapsedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return scene;
}

} // namespace drift
