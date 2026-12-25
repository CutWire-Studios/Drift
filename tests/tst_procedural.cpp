#include <QScopeGuard>
#include <QtTest>

#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/procedural/ProceduralEvaluator.h"
#include "engine/procedural/ProceduralMaterials.h"
#include "engine/procedural/ProceduralSceneCache.h"

#include <chrono>
#include <atomic>
#include <cmath>
#include <functional>
#include <thread>

using namespace drift;

namespace {

ProceduralScene run(const std::string &source, ProceduralBudgets budgets = ProceduralBudgets::forPlatform(),
                    const ProceduralParams &params = {}, double t = 0.0, std::int64_t seed = 1,
                    const ProceduralCameraInput &camera = {})
{
    return ProceduralEvaluator::evaluate(source, params, t, camera, ProceduralCanvas{1280, 720}, budgets, 3, seed);
}

QString errorsOf(const ProceduralScene &s)
{
    QStringList l;
    for (const std::string &e : s.errors)
        l << QString::fromStdString(e);
    return l.join('\n');
}

bool sameMesh(const ProceduralMesh &a, const ProceduralMesh &b)
{
    return a.position == b.position && a.normal == b.normal && a.uv == b.uv && a.indices == b.indices
        && a.instances == b.instances;
}

// Asserts for the clones in a buffer: where clone `i` is, and where its axis `a` (1 to 3) points.
const std::string kCloneHelpers = R"(
    local function near(a, b) return math.abs(a - b) < 1e-4 end
    local function at(b, i, x, y, z)
        local e = b[i]
        assert(near(e[13], x) and near(e[14], y) and near(e[15], z), i .. ": " .. e[13] .. " " .. e[14] .. " " .. e[15])
    end
    local function axis(b, i, a, x, y, z)
        local e, k = b[i], a * 4 - 3
        assert(near(e[k], x) and near(e[k + 1], y) and near(e[k + 2], z), i .. ": " .. e[k] .. " " .. e[k + 1] .. " " .. e[k + 2])
    end
)";

// Triangles whose corners' normals are not close to the way the triangle faces.
int foldedTriangles(const ProceduralMesh &m)
{
    int count = 0;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const auto corner = [&](size_t c, const std::vector<float> &v) {
            const float *p = &v[size_t(m.indices[t + c]) * 3];
            return std::array<double, 3>{p[0], p[1], p[2]};
        };
        const auto a = corner(0, m.position), b = corner(1, m.position), c = corner(2, m.position);
        const std::array<double, 3> u{b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const std::array<double, 3> f{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        const double length = std::hypot(f[0], f[1], f[2]);
        for (size_t k = 0; k < 3; ++k) {
            const auto n = corner(k, m.normal);
            count += f[0] * n[0] + f[1] * n[1] + f[2] * n[2] < 0.95 * length;
        }
    }
    return count;
}

ProceduralEvalRequest request(const char *source, double t = 0.0, float cameraX = 0.f)
{
    ProceduralEvalRequest r;
    r.source = source;
    r.sourceHash = "hash-of-" + std::to_string(std::hash<std::string>{}(r.source));
    r.time = t;
    r.canvas = {640, 360};
    r.camera.eye = {cameraX, 0.f, -500.f};
    return r;
}

std::shared_ptr<const ProceduralAssetSet> testAssets()
{
    const ProceduralScene box = run("scene:add(geo.box(10, 10, 10), 'a')");
    auto assets = std::make_shared<ProceduralAssetSet>();
    assets->textures = {"waves.png", "ship.glb#0"};
    ProceduralModelPart hull;
    hull.mesh = std::make_shared<const ProceduralMesh>(*box.meshes[0].mesh);
    hull.baseColor = {0.5f, 0.25f, 0.125f, 1.f};
    hull.metallic = 0.25f;
    hull.roughness = 0.75f;
    hull.emissive = {1.f, 2.f, 3.f};
    hull.alpha = ProceduralModelPart::Alpha::Mask;
    hull.alphaCutoff = 0.25f;
    hull.doubleSided = true;
    hull.baseColorTexture = "ship.glb#0";
    ProceduralModelPart glass;
    glass.mesh = hull.mesh;
    glass.alpha = ProceduralModelPart::Alpha::Blend;
    assets->models["ship.glb"] = {hull, glass};
    return assets;
}

ProceduralScene runAssets(const std::string &source, const std::shared_ptr<const ProceduralAssetSet> &assets,
                          ProceduralBudgets budgets = ProceduralBudgets::forPlatform())
{
    return ProceduralEvaluator::evaluate(source, {}, 0.0, {}, ProceduralCanvas{1280, 720}, budgets, 0, 1, assets);
}

// Fails unless the script gives an empty error scene whose message contains `expected`.
void expectError(const std::string &source, const char *expected,
                 ProceduralBudgets budgets = ProceduralBudgets::forPlatform())
{
    const ProceduralScene s = runAssets(source, testAssets(), budgets);
    const std::string context = source + "\n -> " + errorsOf(s).toStdString();
    QVERIFY2(!s.ok() && errorsOf(s).contains(expected), context.c_str());
    QVERIFY2(s.meshes.empty() && s.lights.empty() && !s.hasCamera && s.targets.empty() && s.passes.empty()
                 && !s.output.hdr,
             context.c_str());
}

constexpr const char *kEverything = R"(
    scene:add(geo.grid(10, 10), "sea", {normals = "waves.png", refl = "@reflect", d = "@reflect.depth", k = 2},
              {pass = "main", blend = "alpha", cull = "back"})
    for _, part in ipairs(geo.model("ship.glb")) do
        scene:add(part.mesh, "ship", {base = part.textures.baseColor, color = part.baseColor},
                  {pass = {"reflect", "main"}})
    end
    scene:add(geo.grid(2, 2), "grade", {src = "@main", z = "@main.depth"}, {pass = "grade", blend = "none"})
    scene:pass("grade", {stage = "after"})
    scene:pass("reflect", {target = "reflect", mirror = {point = {0, 0, 0}, normal = {0, -2, 0}}, clear = {0, 0, 0, 1}})
    scene:target("reflect", {scale = 0.5, format = "rgba16f"})
    scene:output{hdr = true, tonemap = "aces", exposure = 1.5}
    scene:light{type = "directional", dir = {0, 1, 0}, shadow = {size = 1024, bias = 0.01, center = {1, 2, 3}, extent = 50}}
)";

constexpr const char *kBoxScript = "scene:add(geo.box(10 + time, 10, 10), 'flat')";
constexpr const char *kCameraScript = "local e = camera.eye\nscene:add(geo.box(10 + e[1], 10, 10), 'flat')";

} // namespace

class TstProcedural : public QObject
{
    Q_OBJECT
private slots:
    void sandboxHasNoEscapes()
    {
        const ProceduralScene s = run(R"(
            assert(os == nil and io == nil and require == nil and dofile == nil and loadfile == nil)
            assert(package == nil and debug == nil and collectgarbage == nil and coroutine == nil)
            assert(string.dump == nil and math.random == nil and math.randomseed == nil and warn == nil)
            assert(load("return os")() == nil)
            assert(load("\27Lua\84\0\25\147\13\10\26\10") == nil)
            assert(load(string.char(27) .. "Lua") == nil)
            assert(load("return 7", "c", "b")() == 7) -- the mode argument cannot enable binary chunks
            assert(not pcall(setmetatable, {}, {__gc = function() end}))
            assert(getmetatable(geo.box(1, 1, 1)) == false)
            assert(string.rep("ab", 3) == "ababab" and utf8.char(228) ~= nil and table.concat({1, 2}) == "12")
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
    }

    void printGoesToLog()
    {
        const ProceduralScene s = run("print('hello', 42)\nprint(nil)");
        QVERIFY(s.ok());
        QCOMPARE(s.log.size(), size_t(2));
        QCOMPARE(QString::fromStdString(s.log[0]), QString("hello\t42"));
    }

    void luaErrorsBecomeErrorScenes()
    {
        const ProceduralScene s = run("scene:add(geo.box(1,1,1), 'a')\nerror('boom')");
        QVERIFY(!s.ok());
        QVERIFY(s.meshes.empty());
        QVERIFY2(errorsOf(s).contains("main.lua:2: boom"), qPrintable(errorsOf(s)));
        QVERIFY(!run("this is not lua").ok());
        QVERIFY(!run("\x1b" "Lua").ok());
    }

    void memoryBombFailsCleanly()
    {
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.luaMemoryBytes = 8u * 1024u * 1024u;
        ProceduralScene s = run("local t = {} for i = 1, 1e9 do t[i] = i end", b);
        QVERIFY(!s.ok());
        QVERIFY2(errorsOf(s).contains("memory"), qPrintable(errorsOf(s)));
        s = run("local s = string.rep('x', 1e9)", b);
        QVERIFY(!s.ok());
        s = run("local s = 'x' for i = 1, 40 do s = s .. s end", b);
        QVERIFY(!s.ok());
        s = run("pcall(function() local t = {} for i = 1, 1e9 do t[i] = i end end) scene:add(geo.box(1,1,1), 'a')", b);
        QVERIFY2(!s.ok(), "pcall must not swallow the memory limit");
    }

    void limitErrorsNameTheLine()
    {
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.maxVertices = 1000;
        b.maxWork = 100000;
        b.luaMemoryBytes = 8u * 1024u * 1024u;
        b.deadlineMs = 1000;
        const auto trace = [&](const std::string &source) {
            const ProceduralScene s = run(source.c_str(), b);
            return s.ok() ? QString("no error") : errorsOf(s);
        };
        const auto names = [&](const std::string &source, const char *reason, std::vector<const char *> lines) {
            const QString error = trace(source);
            bool ok = error.startsWith(reason) && error.contains("stack traceback:");
            qsizetype at = 0;
            for (const char *line : lines) {
                at = error.indexOf(line, at);
                ok = ok && at >= 0;
            }
            QVERIFY2(ok, qPrintable(QString::fromStdString(source) + "\n -> " + error));
        };
        names("local function build()\n  return geo.sphere(1, 64, 64)\nend\nbuild()", "vertex budget exceeded",
              {"[C]: in ", "main.lua:2: in ", "main.lua:4: in main chunk"});
        names("\nfor i = 1, 9 do\n  scene:add(geo.sphere(1, 16, 16), 'a')\nend", "vertex budget exceeded", {"in method 'add'", "main.lua:3:"});
        names("\npcall(function()\n  geo.sphere(1, 64, 64)\nend)", "vertex budget exceeded", {"main.lua:3:", "main.lua:2:"});
        names("local x = buf.new('float', 900)\nfor i = 1, 1000 do\n  x = x:add(1)\nend", "work budget exceeded", {"main.lua:3:"});
        names("local function spin()\n  while true do end\nend\nspin()", "script exceeded the time limit", {"main.lua:2:", "main.lua:4:"});
        names("\nwhile true do pcall(function() while true do end end) end", "script exceeded the time limit", {"main.lua:2:"});
        names("local keep = {}\nfor i = 1, 1e9 do\n  keep = {keep, i}\nend", "script exceeded the memory limit", {"main.lua:3:"});
        names("local keep = {}\npcall(function()\n  while true do keep = {keep} end\nend)", "script exceeded the memory limit", {"main.lua:3:"});

        // A deep stack and a long name cost neither time nor a long message.
        const auto t0 = std::chrono::steady_clock::now();
        const QString deep = trace("local function f(n) if n == 0 then geo.sphere(1, 64, 64) end return (f(n - 1)) end f(20000)");
        const QString cut = trace("local function f(n) if n == 0 then geo.sphere(1, 64, 64) end return (f(n - 1)) end\nf(40)");
        const QString named = trace("local t = {[string.rep('x', 100000)] = function() while true do end end}\nfor k, v in pairs(t) do t[k]() end");
        QVERIFY(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(5));
        for (const QString &error : {deep, cut, named})
            QVERIFY2(error.contains("main.lua:1:") && error.size() < 2000, qPrintable(error.left(2000)));
        QVERIFY2(cut.contains("...") && cut.contains("main.lua:2: in main chunk"), qPrintable(cut));
    }

    void memoryStaysWithinTheReserve()
    {
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.luaMemoryBytes = 8u * 1024u * 1024u;
        for (const char *source : {"local keep = {} while true do keep = {keep} end", "local s = 'x' while true do s = s .. s end",
                                   "local t = {} while true do t[#t + 1] = string.rep('x', 5000, tostring(#t)) end",
                                   "while true do pcall(string.rep, 'x', 1e8) end"}) {
            const ProceduralScene s = run(source, b);
            QVERIFY2(!s.ok() && errorsOf(s).contains("memory limit"), qPrintable(errorsOf(s)));
            QVERIFY2(s.stats.luaBytesPeak <= 9u * 1024u * 1024u, source);
        }
    }

    void infiniteLoopHitsDeadline()
    {
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.deadlineMs = 100;
        for (const char *src : {"while true do end",
                                "while true do pcall(function() while true do end end) end",
                                "local function f() return f() + 1 end f()"}) {
            const auto t0 = std::chrono::steady_clock::now();
            const ProceduralScene s = run(src, b);
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            QVERIFY(!s.ok());
            QVERIFY2(ms < 3000, src);
        }
        const ProceduralScene s = run("while true do end", b);
        QVERIFY2(errorsOf(s).contains("time limit"), qPrintable(errorsOf(s)));
    }

    void gridBoxSphereCylinderTorusCounts()
    {
        const ProceduralScene s = run(R"(
            scene:add(geo.grid(100, 50, 4, 2), "a")
            scene:add(geo.box(2, 4, 6), "a")
            scene:add(geo.sphere(10, 16, 8), "a")
            scene:add(geo.cylinder(5, 10, 12), "a")
            scene:add(geo.torus(10, 2, 12, 6), "a")
            scene:add(geo.line({{0,0,0},{1,2,3},{4,5,6}}), "a")
            scene:add(geo.points(7), "a")
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QCOMPARE(s.meshes.size(), size_t(7));
        QCOMPARE(s.meshes[0].mesh->vertexCount(), size_t(15));
        QCOMPARE(s.meshes[0].mesh->indices.size(), size_t(48));
        QCOMPARE(s.meshes[1].mesh->vertexCount(), size_t(24));
        QCOMPARE(s.meshes[1].mesh->indices.size(), size_t(36));
        QCOMPARE(s.meshes[2].mesh->vertexCount(), size_t(17 * 9));
        QCOMPARE(s.meshes[2].mesh->indices.size(), size_t(16 * 8 * 6));
        QCOMPARE(s.meshes[3].mesh->vertexCount(), size_t(13 * 2 + 2 * 13));
        QCOMPARE(s.meshes[4].mesh->vertexCount(), size_t(13 * 7));
        QCOMPARE(s.meshes[5].mesh->vertexCount(), size_t(3));
        QCOMPARE(s.meshes[5].mesh->indices.size(), size_t(4));
        QVERIFY(s.meshes[5].mesh->topology == ProceduralMesh::Topology::Lines);
        QCOMPARE(s.meshes[6].mesh->vertexCount(), size_t(7));
        QCOMPARE(s.stats.meshCount, size_t(7));
        QCOMPARE(s.stats.vertexCount, size_t(15 + 24 + 153 + 52 + 91 + 3 + 7));
    }

    void closedShapesFaceOutward()
    {
        const ProceduralScene s = run(R"(
            scene:add(geo.box(2, 4, 6), "a")
            scene:add(geo.sphere(10, 16, 8), "a")
            scene:add(geo.cylinder(5, 10, 12), "a")
        )");
        QVERIFY(s.ok());
        for (const ProceduralMeshEntry &e : s.meshes) {
            const ProceduralMesh &m = *e.mesh;
            for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
                const float *p0 = &m.position[m.indices[t] * 3], *p1 = &m.position[m.indices[t + 1] * 3],
                            *p2 = &m.position[m.indices[t + 2] * 3];
                const float e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
                const float e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
                const float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                const float c[3] = {(p0[0] + p1[0] + p2[0]) / 3, (p0[1] + p1[1] + p2[1]) / 3, (p0[2] + p1[2] + p2[2]) / 3};
                const float area2 = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
                if (area2 > 1e-12f)
                    QVERIFY(n[0] * c[0] + n[1] * c[1] + n[2] * c[2] > -1e-4f);
            }
        }
    }

    void boundsTransformMerge()
    {
        const ProceduralScene s = run(R"(
            local b = geo.box(2, 2, 2):transform(mat.translate(10, 0, 0))
            local mn, mx = b:bounds()
            assert(mn.x == 9 and mx.x == 11 and mn[2] == -1 and mx.z == 1)
            local s = geo.sphere(3, 8, 4):transform(mat.scale(2))
            local _, smx = s:bounds()
            assert(math.abs(smx.x - 6) < 1e-4 or math.abs(smx.z - 6) < 1e-4)
            local merged = geo.merge(b, geo.box(1, 1, 1))
            local nv, nt = merged:count()
            assert(nv == 48 and nt == 24)
            scene:add(merged, "a")
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QVERIFY(s.aabbValid);
        QCOMPARE(s.aabbMin[0], -0.5f);
        QCOMPARE(s.aabbMax[0], 11.f);
        QCOMPARE(s.stats.vertexCount, size_t(48));
    }

    void topologyNames()
    {
        const ProceduralScene s = run(R"(
            assert(geo.box(1, 1, 1):topology() == "triangles")
            assert(geo.line({{0, 0, 0}, {1, 0, 0}}):topology() == "lines")
            assert(geo.points(3):copy():topology() == "points")
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
    }

    void instancesAndAttributes()
    {
        const ProceduralScene s = run(R"(
            local m = geo.box(1, 1, 1)
            m:instances(buf.from({mat.translate(0, 0, 0), mat.translate(10, 0, 0), mat.translate(0, 20, 0)}))
            assert(m:instances() == 3)
            local w = buf.new("float", 24):fill(0.5)
            m:set("weight", w)
            assert(m:get("weight")[1] == 0.5 and m:get("weight"):kind() == "float")
            assert(m:get("missing") == nil and m:get("position"):kind() == "vec3")
            local pos = buf.from({{0,0,0},{1,0,0},{0,1,0}})
            assert(not pcall(m.set, m, "position", pos)) -- wrong vertex count
            local v4 = buf.from({{1,2,3,2}})
            local sm = geo.box(1,1,1):instances(v4)
            scene:add(m, "a", {tint = {1, 0, 0}, k = 2, on = true, m = mat.identity()})
            scene:add(sm, "b")
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QCOMPARE(s.meshes[0].instanceCount(), size_t(3));
        QCOMPARE(s.meshes[0].uniforms.at("tint").size(), size_t(3));
        QCOMPARE(s.meshes[0].uniforms.at("k")[0], 2.f);
        QCOMPARE(s.meshes[0].uniforms.at("m").size(), size_t(16));
        QCOMPARE(s.aabbMax[1], 20.5f);
        QCOMPARE(s.stats.instanceCount, size_t(3 + 1));
        QCOMPARE(s.meshes[0].mesh->custom.size(), size_t(1));
        QCOMPARE(s.meshes[1].mesh->instances[0], 2.f);
        QCOMPARE(s.meshes[1].mesh->instances[12], 1.f);
    }

    void bufferOps()
    {
        const ProceduralScene s = run(R"(
            local b = buf.from({1, 2, 3}):add(1):mul(2)
            assert(b[1] == 4 and b[2] == 6 and b[3] == 8 and #b == 3)
            local l = buf.from({0, 10}):lerp(buf.from({10, 20}), 0.5)
            assert(l[1] == 5 and l[2] == 15)
            local v = buf.from({{1,2,3},{4,5,6}}):mul(buf.from({2, 10}))
            assert(v[1][3] == 6 and v[2][1] == 40)
            local m = buf.from({1, 2, 3, 4}):map(function(x, i) return x * i end)
            assert(m[4] == 16)
            local sl = buf.from({1, 2, 3, 4}):slice(2, 3)
            assert(#sl == 2 and sl[1] == 2 and sl[2] == 3)
            local f = buf.from({{0,0,0},{1,2,3}}):noise(0.7, 3)
            assert(#f == 2 and f:kind() == "float")
            assert(#noise.field(buf.new("vec2", 5), 2) == 5)
            local p = buf.new("vec3", 2); p[2] = {1, 2, 3}
            assert(p[2][3] == 3)
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
    }

    void boxAndCylinderCells()
    {
        const ProceduralScene s = run(R"(
            scene:add(geo.box(2, 4, 6, 2, 3, 4), "a")
            scene:add(geo.cylinder(5, 10, 12, 4), "a")
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        const ProceduralMesh &box = *s.meshes[0].mesh;
        QCOMPARE(box.vertexCount(), size_t(2 * (3 * 4 + 4 * 5 + 5 * 3)));
        QCOMPARE(box.indices.size(), size_t(2 * (2 * 3 + 3 * 4 + 4 * 2) * 6));
        QVERIFY(foldedTriangles(box) == 0);
        const ProceduralMesh &cylinder = *s.meshes[1].mesh;
        QCOMPARE(cylinder.vertexCount(), size_t(13 * 5 + 2 * 13));
        QVERIFY(foldedTriangles(cylinder) == 0);
    }

    void cloneLayouts()
    {
        const ProceduralScene s = run(kCloneHelpers + R"(
            local g = clone.grid({2, 3, 2}, {10, 20, 30})
            assert(#g == 12 and g:kind() == "mat4")
            at(g, 1, -5, -20, -15); at(g, 2, 5, -20, -15); at(g, 3, -5, 0, -15); at(g, 12, 5, 20, 15)

            local l = clone.linear(3, {10, -5, 1})
            assert(#l == 3)
            at(l, 1, 0, 0, 0); at(l, 3, 20, -10, 2)

            local r = clone.radial(4, 100)
            at(r, 1, 100, 0, 0); at(r, 2, 0, 100, 0); at(r, 3, -100, 0, 0); at(r, 4, 0, -100, 0)
            axis(r, 2, 1, 0, 1, 0); axis(r, 2, 3, 0, 0, 1)
            r = clone.radial(2, 10, {start = math.pi / 2, sweep = math.pi, align = false})
            at(r, 1, 0, 10, 0); at(r, 2, -10, 0, 0); axis(r, 2, 1, 1, 0, 0)

            local p = clone.points(geo.grid(10, 10):get("position"))
            assert(#p == 4)
            at(p, 1, -5, -5, 0)
            at(clone.points({{1, 2, 3}}), 1, 1, 2, 3)

            local n = clone.nest(clone.linear(2, {100, 0, 0}), clone.linear(3, {0, 10, 0}))
            assert(#n == 6)
            at(n, 2, 0, 10, 0); at(n, 4, 100, 0, 0); at(n, 6, 100, 20, 0)
            at(clone.nest(mat.scale(2), clone.linear(2, {5, 0, 0})), 2, 10, 0, 0)
            at(clone.nest(clone.linear(2, {5, 0, 0}), mat.translate(0, 1, 0)), 2, 5, 1, 0)
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
    }

    void clonesAlongAPath()
    {
        const ProceduralScene s = run(kCloneHelpers + R"(
            local corner = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}}
            local p = clone.path(corner, 5)
            at(p, 1, 0, 0, 0); at(p, 2, 50, 0, 0); at(p, 3, 100, 0, 0); at(p, 4, 100, 50, 0); at(p, 5, 100, 100, 0)
            axis(p, 2, 1, 1, 0, 0); axis(p, 4, 1, 0, 1, 0); axis(p, 4, 2, -1, 0, 0); axis(p, 4, 3, 0, 0, 1)
            axis(clone.path(buf.from(corner), 5, {align = false}), 4, 1, 1, 0, 0)
            at(clone.path(corner, 1), 1, 0, 0, 0)

            -- Nothing rolls over on a path that turns back.
            local back = clone.path({{100, 0, 0}, {0, 0, 0}}, 2)
            axis(back, 1, 1, -1, 0, 0); axis(back, 1, 3, 0, 0, 1)

            local square = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}}
            p = clone.path(square, 4, {closed = true, offset = 0.125})
            at(p, 1, 50, 0, 0); at(p, 2, 100, 50, 0); at(p, 3, 50, 100, 0); at(p, 4, 0, 50, 0)

            local line = {{0, 0, 0}, {100, 0, 0}}
            p = clone.path(line, 4, {loop = true, offset = 0.9})
            at(p, 1, 90, 0, 0); at(p, 2, 15, 0, 0); at(p, 3, 40, 0, 0); at(p, 4, 65, 0, 0)
            p = clone.path(line, 3, {offset = 0.5})
            at(p, 1, 50, 0, 0); at(p, 2, 100, 0, 0); at(p, 3, 100, 0, 0)

            -- Repeated points, at the start and all the way.
            p = clone.path({{0, 0, 0}, {0, 0, 0}, {0, 100, 0}}, 2)
            at(p, 2, 0, 100, 0); axis(p, 1, 1, 0, 1, 0)
            at(clone.path({{7, 0, 0}, {7, 0, 0}}, 3), 3, 7, 0, 0)
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
    }

    void clonesOnASurface()
    {
        const ProceduralScene s = run(kCloneHelpers + R"(
            -- The clone's top (-Y) points away from the surface, on every side of a box.
            local many = clone.surface(geo.box(2, 2, 2), 600, {seed = 4})
            local sides = {}
            for i = 1, #many do
                local e = many[i]
                assert(near(e[5] * e[13] + e[6] * e[14] + e[7] * e[15], -1), i)
                for a = 13, 15 do assert(math.abs(e[a]) < 1.0001) end
                local side = string.format("%.0f %.0f %.0f", e[5], e[6], e[7])
                sides[side] = (sides[side] or 0) + 1
            end
            local seen = 0
            for _, n in pairs(sides) do seen = seen + 1; assert(n > 60 and n < 140, n) end
            assert(seen == 6)
            axis(clone.surface(geo.box(2, 2, 2), 1, {align = false}), 1, 2, 0, 1, 0)

            -- More clones leave the ones there where they are.
            local few = clone.surface(geo.box(2, 2, 2), 10, {seed = 4})
            for i = 1, 10 do for k = 1, 16 do assert(few[i][k] == many[i][k]) end end
            assert(clone.surface(geo.box(2, 2, 2), 1, {seed = 5})[1][13] ~= few[1][13])

            -- Even over the area: the small sheet has a hundredth of it.
            local sheets = geo.merge(geo.grid(100, 100, 3, 3), geo.grid(10, 10, 9, 9):transform(mat.translate(0, 0, 500)))
            local all, small = clone.surface(sheets, 10000), 0
            for i = 1, #all do small = small + (all[i][15] == 500 and 1 or 0) end
            assert(small > 60 and small < 145, small)

            at(clone.surface(geo.box(0, 0, 0), 3), 3, 0, 0, 0)
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
    }

    void falloffs()
    {
        const ProceduralScene s = run(kCloneHelpers + R"(
            local p = buf.from({{0, 0, 0}, {50, 0, 0}, {75, 0, 0}, {100, 0, 0}, {500, 0, 0}})
            local function is(b, ...)
                assert(b:kind() == "float" and #b == 5)
                for i, v in ipairs({...}) do assert(near(b[i], v), i .. ": " .. b[i]) end
            end
            is(field.sphere(p, {0, 0, 0}, 100, {smooth = false}), 1, 0.5, 0.25, 0, 0)
            is(field.sphere(p, {0, 0, 0}, 100), 1, 0.5, 0.15625, 0, 0)
            is(field.sphere(p, {0, 0, 0}, 100, {inner = 0.5, smooth = false}), 1, 1, 0.5, 0, 0)
            is(field.sphere(p, {0, 0, 0}, 100, {inner = 1}), 1, 1, 1, 1, 0)
            is(field.sphere(p, {0, 0, 0}, 0), 0, 0, 0, 0, 0)
            is(field.box(p, {0, 0, 0}, {200, 10, 10}, {smooth = false}), 1, 0.5, 0.25, 0, 0)
            is(field.box(p, {0, 2.5, 0}, {200, 10, 10}, {smooth = false}), 0.5, 0.5, 0.25, 0, 0)
            is(field.box(p, {0, 0, 0}, {200, 0, 10}), 0, 0, 0, 0, 0)
            is(field.linear(p, {0, 0, 0}, {100, 0, 0}, {smooth = false}), 0, 0.5, 0.75, 1, 1)
            is(field.linear(p, {100, 0, 0}, {0, 0, 0}, {smooth = false}), 1, 0.5, 0.25, 0, 0)
            is(field.linear(p, {1, 0, 0}, {1, 0, 0}), 0, 0, 0, 0, 0)
            is(field.sphere(clone.points(p), {0, 0, 0}, 100, {smooth = false}), 1, 0.5, 0.25, 0, 0)
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
    }

    void effectors()
    {
        const ProceduralScene s = run(kCloneHelpers + R"(
            local function same(a, b, eps)
                assert(#a == #b)
                for i = 1, #a do for k = 1, 16 do
                    assert(math.abs(a[i][k] - b[i][k]) <= (eps or 0), i .. "/" .. k .. ": " .. a[i][k] .. " " .. b[i][k])
                end end
            end
            local one = clone.points({{0, 0, 0}})
            local e = clone.plain(one, {position = {10, 0, 0}, rotation = {0.3, 0.4, 0.5}, scale = {1, 0.5, -0.5}})
            same(e, buf.from({mat.translate(10, 0, 0) * mat.rotate(0.3, 0.4, 0.5) * mat.scale(2, 1.5, 0.5)}), 1e-5)
            e = clone.plain(one, {position = {10, 0, 0}, rotation = {0, 0, math.pi / 2}, scale = 1, weight = 0.5})
            same(e, buf.from({mat.translate(5, 0, 0) * mat.rotate(0, 0, math.pi / 4) * mat.scale(1.5)}), 1e-5)
            same(clone.plain(one, {scale = -3}), buf.from({mat.scale(0)}))
            same(clone.plain(one), one)

            -- In each clone's own space: outward for a ring.
            local ring = clone.plain(clone.radial(4, 100), {position = {10, 0, 0}})
            at(ring, 1, 110, 0, 0); at(ring, 2, 0, 110, 0); at(ring, 3, -110, 0, 0)

            local row = clone.linear(5, {10, 0, 0})
            local up = clone.step(row, {position = {0, 8, 0}, scale = -1})
            for i = 1, 5 do at(up, i, (i - 1) * 10, (i - 1) * 2, 0); assert(near(up[i][1], 1 - (i - 1) / 4)) end
            at(row, 5, 40, 0, 0) -- the input stays
            same(clone.step(one, {position = {1, 1, 1}}), one)
            at(clone.plain(row, {position = {0, 1, 0}, weight = buf.from({0, 1, 2, 3, 4})}), 4, 30, 3, 0)

            -- Fixed for good: a saved scene depends on these numbers.
            local r = clone.random(clone.linear(10000, {0, 0, 0}), {position = {1, 1, 1}, seed = 7})
            assert(near(clone.random(one, {position = {1, 0, 0}})[1][13], 0.3048970))
            assert(near(r[4][14], -0.0372307) and near(r[10000][15], 0.4052915))
            local sum, low, high = 0, 1, -1
            for i = 1, #r do local x = r[i][13]; sum, low, high = sum + x, math.min(low, x), math.max(high, x) end
            assert(math.abs(sum / #r) < 0.03 and low >= -1 and low < -0.99 and high <= 1 and high > 0.99)
            local part = clone.random(clone.linear(10, {0, 0, 0}), {position = {1, 1, 1}, seed = 7})
            same(part, r:slice(1, 10))
            assert(clone.random(row, {position = {1, 1, 1}, seed = 8})[1][13] ~= r[1][13])
            same(clone.random(row, {position = {9, 9, 9}, rotation = {1, 1, 1}, scale = 1, weight = 0}), row)
            local even = clone.random(row, {scale = 0.5})
            assert(even[2][1] == even[2][6] and even[2][1] == even[2][11] and even[2][1] ~= even[3][1])
            local uneven = clone.random(row, {scale = {0.5, 0.5, 0.5}})
            assert(uneven[2][1] ~= uneven[2][6])

            local g = clone.grid({3, 1, 1}, {100, 100, 100})
            local waves = clone.noise(g, {position = {40, 0, 0}, freq = 0.01, octaves = 2, offset = {0, 0, 5}})
            for i = 1, 3 do
                local x = (i - 2) * 100
                at(waves, i, x + 40 * noise.fbm(x * 0.01 + 31.416, 17.853, 52.247, 2), 0, 0)
                assert(waves[i][13] ~= x) -- though the spacing is a whole number of cells
            end
            waves = clone.noise(g, {position = {40, 0, 0}, freq = 0.01, kind = "simplex"})
            at(waves, 3, 100 + 40 * noise.simplex(32.416, 17.853, 47.247), 0, 0)
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
    }

    void deformers()
    {
        const ProceduralScene s = run(kCloneHelpers + R"(
            local function is(mesh, ...)
                local p = mesh:get("position")
                for i, v in ipairs({...}) do
                    for a = 1, 3 do assert(math.abs(p[i][a] - v[a]) < 1e-3, i .. "/" .. a .. ": " .. p[i][a]) end
                end
            end
            local pi = math.pi
            local function posts() return geo.points(buf.from({{1, -5, 0}, {1, 5, 0}, {1, 0, 0}})) end
            is(posts():twist(pi), {1, -5, 0}, {-1, 5, 0}, {0, 0, -1})
            is(posts():twist(pi, {from = 5, to = -5}), {-1, -5, 0}, {1, 5, 0}, {0, 0, -1})
            is(posts():twist(pi, {from = -5, to = 0}), {1, -5, 0}, {-1, 5, 0}, {-1, 0, 0})
            is(geo.points(buf.from({{0, 1, 0}, {10, 1, 0}})):twist(pi / 2, {axis = "x"}), {0, 1, 0}, {10, 0, 1})
            is(posts():taper(0.5), {1, -5, 0}, {0.5, 5, 0}, {0.75, 0, 0})
            is(posts():taper(0), {1, -5, 0}, {0, 5, 0}, {0.5, 0, 0})
            is(posts():taper(3, {axis = "z"}), {1, -5, 0}, {1, 5, 0}) -- flat along z: nothing to taper

            local r = 100 / (pi / 2)
            local function bar() return geo.points(buf.from({{0, 0, 0}, {0, 100, 0}, {10, 100, 0}, {0, 150, 0}})) end
            local span = {from = 0, to = 100}
            is(bar():bend(pi / 2, span), {0, 0, 0}, {r, r, 0}, {r, r - 10, 0}, {r + 50, r, 0})
            is(bar():bend(0, span), {0, 0, 0}, {0, 100, 0}, {10, 100, 0}, {0, 150, 0})
            is(bar():bend(1e-5, span), {0, 0, 0}, {0.0005, 100, 0}, {10, 100, 0}, {0.001, 150, 0})
            is(bar():bend(pi / 2, {from = 0, to = 100, direction = pi / 2}), {0, 0, 0}, {0, r, r})
            is(bar():bend(pi / 2, {from = 100, to = 0}), {r, 100 - r, 0}, {0, 100, 0}, {10, 100, 0}, {0, 150, 0})
            is(geo.points(buf.from({{0, 0, 0}, {0, 0, 100}})):bend(pi / 2, {axis = "z"}), {0, 0, 0}, {r, 0, r})

            local box = geo.box(1, 1, 1)
            local kept = box:copy()
            box:twist(1):bend(1):taper(0.5)
            assert(kept:get("position")[1][1] == geo.box(1, 1, 1):get("position")[1][1])

            local function column() return geo.box(20, 100, 30, 8, 64, 8) end
            scene:add(column():twist(2), "a")
            scene:add(column():taper(0.3), "a")
            scene:add(column():taper(2, {from = 50, to = -50}), "a")
            scene:add(column():bend(1.5), "a")
            scene:add(column():bend(1.5, {from = 30, to = -20, direction = 0.7}), "a")
            scene:add(geo.box(100, 20, 30, 64, 8, 8):bend(-2, {axis = "x"}), "a")
            scene:add(geo.box(20, 30, 100, 8, 8, 64):twist(-2, {axis = "z"}), "a")
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        for (size_t i = 0; i < s.meshes.size(); ++i)
            QVERIFY2(foldedTriangles(*s.meshes[i].mesh) == 0,
                     qPrintable(QString("mesh %1: %2").arg(i).arg(foldedTriangles(*s.meshes[i].mesh))));
    }

    void instanceColours()
    {
        const ProceduralScene s = run(R"(
            local m = geo.box(1, 1, 1):instances(clone.linear(2, {5, 0, 0}), buf.from({{1, 0, 0, 1}, {0, 1, 0, 1}}))
            scene:add(m, "a")
            scene:add(m, "drift.wireframe")
            scene:add(m:copy():instances(clone.linear(2, {5, 0, 0})), "a")
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        const std::vector<float> colours{1, 0, 0, 1, 0, 1, 0, 1};
        QVERIFY(s.meshes[0].mesh->instanceColor == colours);
        QVERIFY(s.meshes[1].mesh->instanceColor == colours);
        QVERIFY(s.meshes[2].mesh->instanceColor.empty());
        QVERIFY(proceduralMeshHash(*s.meshes[0].mesh) != proceduralMeshHash(*s.meshes[2].mesh));
        expectError("geo.box(1,1,1):instances(clone.linear(2, {5, 0, 0}), buf.new('vec4', 3))", "one element per instance (2)");
        expectError("geo.box(1,1,1):instances(clone.linear(2, {5, 0, 0}), buf.new('vec3', 2))", "vec4 buffer");
    }

    // Reading the offset runs a script, which here drops the weights read before it and reuses their memory.
    void cloneWeightsDroppedDuringTheCall()
    {
        const ProceduralScene s = run(R"(
            local n = 2000
            local row = clone.linear(n, {1, 0, 0})
            local function weights() return buf.new("float", n):fill(1) end
            local options = {position = {0, 100, 0}, weight = weights()}
            local kept = {}
            options.offset = setmetatable({}, {__index = function()
                if options.weight then
                    options.weight = nil
                    for i = 1, 100000 do local garbage = {i} end
                    for i = 1, 50 do kept[i] = buf.new("float", n):fill(1000) end
                end
                return 0
            end})
            local waves = clone.noise(row, options)
            assert(options.weight == nil and #kept == 50)
            local expected = clone.noise(row, {position = {0, 100, 0}, weight = weights()})
            for i = 1, n do assert(waves[i][14] == expected[i][14], i) end
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
    }

    void cloneErrors_data()
    {
        QTest::addColumn<QString>("source");
        QTest::addColumn<QString>("expected");
        const auto row = [](const char *source, const char *expected) { QTest::newRow(source) << source << expected; };
        row("clone.grid({2, 2}, {1, 1, 1})", "#1 to 'grid' (must be a {x, y, z} vector");
        row("clone.grid({2, 2.5, 1}, {1, 1, 1})", "whole numbers of at least 1");
        row("clone.grid({2, 0, 1}, {1, 1, 1})", "whole numbers of at least 1");
        row("clone.grid({2, 2, 1}, {1, 0/0, 1})", "#2 to 'grid'");
        row("clone.linear(0, {1, 0, 0})", "at least 1 clone");
        row("clone.linear(-1, {1, 0, 0})", "at least 1 clone");
        row("clone.linear(2.5, {1, 0, 0})", "no integer representation");
        row("clone.radial(4, 1/0)", "must be finite");
        row("clone.radial(4, 1, {angle = 1})", "clone.radial: unknown option 'angle'");
        row("clone.radial(4, 1, {start = 'x'})", "clone.radial: 'start' must be a finite number");
        row("clone.radial(4, 1, {align = 1})", "clone.radial: 'align' must be true or false");
        row("clone.radial(4, 1, 5)", "clone.radial: options must be a table, got number");
        row("clone.points(buf.new('vec2', 4))", "vec3 buffer");
        row("clone.points({{1, 2, 3}, {1, 2}})", "point 2 is not");
        row("clone.surface(5, 3)", "must be a mesh");
        row("clone.surface(geo.points(4), 3)", "with triangles");
        row("clone.surface(geo.box(1, 1, 1):instances(clone.linear(2, {1, 0, 0})), 3)", "without instances");
        row("clone.surface(geo.box(1, 1, 1), 3, {seed = 'a'})", "'seed' must be a number");
        row("clone.path({{0, 0, 0}}, 3)", "at least two points");
        row("clone.path({{0, 0, 0}, {1, 0, 0}}, 3, {offset = 0/0})", "'offset' must be a finite number");
        row("clone.nest(clone.linear(2, {1, 0, 0}), 4)", "#2 to 'nest' (must be a mat4 buffer or a mat)");
        row("clone.plain(buf.new('vec3', 2), {})", "must be a mat4 buffer");
        row("clone.plain(buf.new('mat4', 2), {position = 5})", "clone.plain: 'position' must be a {x, y, z} vector");
        row("clone.plain(buf.new('mat4', 2), {scale = 'big'})", "clone.plain: 'scale' must be a finite number or");
        row("clone.plain(buf.new('mat4', 2), {weight = buf.new('float', 3)})", "'weight' has 3 elements for 2 clones");
        row("clone.plain(buf.new('mat4', 2), {weight = buf.new('vec3', 2)})", "'weight' must be a number or a float buffer");
        row("clone.plain(buf.new('mat4', 2), {seed = 2})", "unknown option 'seed'");
        row("clone.noise(buf.new('mat4', 2), {octaves = 9})", "'octaves' must be a whole number from 1 to 8");
        row("clone.noise(buf.new('mat4', 2), {kind = 'worley'})", "'kind' must be");
        row("field.sphere(buf.new('float', 2), {0, 0, 0}, 1)", "vec3 or mat4 buffer");
        row("field.sphere(buf.new('vec3', 2), {0, 0, 0}, -1)", "must not be negative");
        row("field.sphere(buf.new('vec3', 2), {0, 0, 0}, 1, {inner = 2})", "'inner' must be between 0 and 1");
        row("field.box(buf.new('vec3', 2), {0, 0, 0}, 5)", "#3 to 'box'");
        row("field.linear(buf.new('vec3', 2), {0, 0, 0}, {1, 0, 0}, {inner = 0})", "field.linear: unknown option 'inner'");
        row("geo.box(1, 1, 1):twist()", "number expected");
        row("geo.box(1, 1, 1):twist(1, {axis = 'w'})", "twist: 'axis' must be");
        row("geo.box(1, 1, 1):twist(1, {direction = 1})", "twist: unknown option 'direction'");
        row("geo.box(1, 1, 1):taper(-1)", "must not be negative");
        row("geo.box(1, 1, 1):bend(1, {from = 1/0})", "bend: 'from' must be a finite number");
        row("geo.box(1, 1, 1, 0)", "must be between 1 and 10000");
    }

    void cloneErrors()
    {
        QFETCH(QString, source);
        QFETCH(QString, expected);
        expectError(source.toStdString(), expected.toUtf8().constData());
    }

    void cloneLimits()
    {
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.maxInstances = 100;
        QVERIFY(run("clone.grid({10, 10, 1}, {1, 1, 1})", b).ok());
        for (const char *source :
             {"clone.grid({11, 10, 1}, {1, 1, 1})", "clone.grid({1e30, 1e30, 1e30}, {1, 1, 1})", "clone.linear(101, {1, 0, 0})",
              "clone.linear(math.maxinteger, {1, 0, 0})", "clone.radial(101, 1)", "clone.points(buf.new('vec3', 101))",
              "clone.surface(geo.box(1, 1, 1), 101)", "clone.path({{0, 0, 0}, {1, 0, 0}}, 101)",
              "local l = clone.linear(11, {1, 0, 0}) clone.nest(l, l)", "pcall(clone.linear, 101, {1, 0, 0})"})
            expectError(source, "instance budget", b);

        b = ProceduralBudgets::forPlatform();
        b.maxWork = 2000;
        expectError("local g = clone.linear(200, {1, 0, 0}) for i = 1, 20 do g = clone.random(g, {scale = 1}) end", "work budget", b);
        expectError("clone.noise(clone.linear(200, {1, 0, 0}), {position = {1, 1, 1}, octaves = 4})", "work budget", b);
        b.maxWork = 60;
        expectError("local m = geo.box(1, 1, 1) m:twist(1):twist(1)", "work budget", b);

        b = ProceduralBudgets::forPlatform();
        b.nativeMemoryBytes = 64 * 1024;
        expectError("local keep = {} for i = 1, 20 do keep[i] = clone.linear(100, {1, 0, 0}) end", "memory budget", b);
    }

    void clonesAreDeterministic()
    {
        const std::string source = R"(
            local path = clone.path({{0, 0, 0}, {300, 40, 0}, {200, 300, 100}}, 200, {closed = true, offset = time})
            local spread = clone.surface(geo.box(100, 200, 300, 3, 3, 3), 300, {seed = seed})
            local all = clone.nest(mat.translate(5, 6, 7), spread)
            all = clone.random(all, {position = {40, 50, 60}, scale = {0.5, 0.5, 0.5}, seed = seed + 1})
            all = clone.noise(all, {position = {30, 30, 30}, freq = 0.013, octaves = 3, offset = {0, 0, time},
                                    weight = field.sphere(all, {0, 0, 0}, 250, {inner = 0.2})})
            scene:add(geo.box(4, 4, 4):instances(path), "a")
            scene:add(geo.box(4, 4, 4):instances(all), "a")
        )";
        const std::string turning = source + "scene:add(geo.box(9, 90, 9, 1, 20, 1):twist(time):bend(1):taper(0.4)"
                                             ":instances(clone.random(clone.radial(50, 80), {rotation = {1, 2, 3}})), 'a')";
        const ProceduralScene first = run(turning, ProceduralBudgets::forPlatform(), {}, 0.25, 7);
        QVERIFY2(first.ok(), qPrintable(errorsOf(first)));
        std::atomic<int> differ{0};
        std::vector<std::thread> threads;
        for (int t = 0; t < 4; ++t) {
            threads.emplace_back([&] {
                for (int i = 0; i < 5; ++i) {
                    const ProceduralScene again = run(turning, ProceduralBudgets::forPlatform(), {}, 0.25, 7);
                    for (size_t m = 0; m < first.meshes.size(); ++m)
                        differ += !again.ok() || !sameMesh(*first.meshes[m].mesh, *again.meshes[m].mesh);
                }
            });
        }
        for (std::thread &t : threads)
            t.join();
        QCOMPARE(differ.load(), 0);
        QVERIFY(!sameMesh(*first.meshes[1].mesh, *run(source, ProceduralBudgets::forPlatform(), {}, 0.25, 8).meshes[1].mesh));

        // No sine or cosine in here, so these are the bits on every machine.
        QCOMPARE(proceduralMeshHash(*first.meshes[0].mesh), std::uint64_t(17391365787185281309ull));
        QCOMPARE(proceduralMeshHash(*first.meshes[1].mesh), std::uint64_t(2598468399358827697ull));
    }

    void tenThousandAnimatedClones()
    {
        const ProceduralScene s = run(R"(
            local g = clone.grid({100, 100, 1}, {20, 20, 20})
            g = clone.noise(g, {position = {0, 0, 60}, rotation = {0.5, 0.5, 0}, freq = 0.004, octaves = 2, offset = {0, 0, time}})
            g = clone.random(g, {position = {4, 4, 4}, rotation = {1, 1, 1}, scale = 0.4, seed = seed})
            g = clone.step(g, {rotation = {0, 0, time}})
            g = clone.plain(g, {position = {0, 0, -120}, scale = 1.5, weight = field.sphere(g, {0, 0, 0}, 500)})
            scene:add(geo.sphere(8, 12, 8):instances(g), "a")
        )", ProceduralBudgets::forPlatform(), {}, 0.5);
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QCOMPARE(s.stats.instanceCount, size_t(10000));
        qInfo("10,000 clones through 4 effectors: %.1f ms", s.stats.elapsedMs);
    }

    void mapIsCountedAgainstBudget()
    {
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.maxWork = 500;
        const ProceduralScene s = run("local x = buf.new('float', 400):map(function(v) return v end)\n"
                                      "x:map(function(v) return v end)", b);
        QVERIFY(!s.ok());
        QVERIFY2(errorsOf(s).contains("work budget"), qPrintable(errorsOf(s)));
    }

    void vertexBudgetOverflowGivesErrorScene()
    {
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.maxVertices = 1000;
        ProceduralScene s = run("scene:add(geo.box(1,1,1), 'a')\nlocal m = geo.sphere(1, 64, 64)", b);
        QVERIFY(!s.ok());
        QVERIFY(s.meshes.empty());
        QVERIFY2(errorsOf(s).contains("vertex budget"), qPrintable(errorsOf(s)));
        s = run("pcall(geo.sphere, 1, 64, 64) scene:add(geo.box(1,1,1), 'a')", b);
        QVERIFY2(!s.ok(), "pcall must not swallow a budget error");
        s = run("for i = 1, 100 do scene:add(geo.sphere(1, 10, 10), 'a') end", b);
        QVERIFY(!s.ok());
        QVERIFY(errorsOf(s).contains("vertex budget"));
        s = run("scene:add(geo.merge(geo.box(1,1,1), geo.sphere(1, 20, 20)), 'a')", b);
        QVERIFY(s.ok());
    }

    void instanceBudgetOverflowGivesErrorScene()
    {
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.maxInstances = 10;
        const ProceduralScene s = run("geo.box(1,1,1):instances(buf.new('mat4', 100))", b);
        QVERIFY(!s.ok());
        QVERIFY2(errorsOf(s).contains("instance budget"), qPrintable(errorsOf(s)));
    }

    void platformBudgetsMatchPlan()
    {
        const ProceduralBudgets d = ProceduralBudgets::forPlatform();
        QVERIFY(d.maxVertices == 1000000 || d.maxVertices == 300000 || d.maxVertices == 150000);
        QCOMPARE(d.deadlineMs, 250);
        QCOMPARE(ProceduralBudgets::forPlatform(true).deadlineMs, 5000);
    }

    void determinism()
    {
        const char *src = R"(
            local r = rand.new(seed)
            local pts = buf.new("vec3", 200)
            for i = 1, 200 do pts[i] = {r:range(-50, 50), r:float() * 10, r:normal()} end
            local ball = geo.sphere(20, 24, 12):displace({freq = 0.05, octaves = 3}, 5 + time):recomputeNormals()
            ball:set("tint", pts:slice(1, 1):noise(1) and buf.new("float", ball:count()):fill(r:int(1, 6)))
            ball:instances(pts:add(buf.new("vec3", 200)):noise(0.1) and buf.from({mat.translate(r:unit()), mat.translate(1,2,3)}))
            scene:add(ball, "a", {n = noise.simplex(1.5, 2.5, 3.5), f = noise.fbm(1, 2, 3)})
        )";
        const ProceduralScene a = run(src, ProceduralBudgets::forPlatform(), {}, 0.25, 7);
        const ProceduralScene b = run(src, ProceduralBudgets::forPlatform(), {}, 0.25, 7);
        const ProceduralScene c = run(src, ProceduralBudgets::forPlatform(), {}, 0.25, 8);
        QVERIFY2(a.ok(), qPrintable(errorsOf(a)));
        QVERIFY(b.ok() && c.ok());
        QVERIFY(sameMesh(*a.meshes[0].mesh, *b.meshes[0].mesh));
        QVERIFY(a.meshes[0].mesh->custom[0].data == b.meshes[0].mesh->custom[0].data);
        QVERIFY(a.meshes[0].uniforms == b.meshes[0].uniforms);
        QVERIFY(!sameMesh(*a.meshes[0].mesh, *c.meshes[0].mesh));
        const ProceduralScene later = run(src, ProceduralBudgets::forPlatform(), {}, 0.5, 7);
        QVERIFY(!sameMesh(*a.meshes[0].mesh, *later.meshes[0].mesh));
    }

    void pairsOrderIsStable()
    {
#ifdef DRIFT_SYSTEM_LUA
        QSKIP("the system Lua seeds string hashing from the clock, so pairs() order varies there");
#endif
        const char *src = "local t = {} for _, k in ipairs{'a','b','c','d','e','f','g','h'} do t[k] = 1 end "
                          "local order = {} for k in pairs(t) do order[#order + 1] = k end print(table.concat(order))";
        const ProceduralScene a = run(src), b = run(src);
        QVERIFY(a.ok() && !a.log.empty());
        QCOMPARE(a.log, b.log);
    }

    void globalsAndLights()
    {
        ProceduralParams params;
        params["size"] = ProceduralParam::fromNumber(40);
        params["tint"] = ProceduralParam::fromVector({0.1, 0.2, 0.3});
        params["label"] = ProceduralParam::fromString("hi");
        params["flag"] = ProceduralParam::fromBool(true);
        const ProceduralScene s = run(R"(
            assert(frame == 3 and seed == 9 and time == 1.5 and canvas.w == 1280 and canvas.h == 720)
            assert(limits.instances >= 100000)
            assert(params.size == 40 and params.tint.y == 0.2 and params.tint[3] == 0.3 and params.label == "hi" and params.flag)
            scene:light{type = "point", pos = {1, 2, 3}, color = {1, 0.5, 0}, intensity = 2, range = 100}
            scene:light{type = "spot", pos = {0, 0, 0}, dir = {0, 0, 2}, cone = 0.4}
            scene:light{type = "directional", dir = {0, 1, 0}}
            scene:add(geo.grid(params.size, params.size), "a")
        )", ProceduralBudgets::forPlatform(), params, 1.5, 9);
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QCOMPARE(s.lights.size(), size_t(3));
        QVERIFY(s.lights[0].type == ProceduralLight::Type::Point);
        QCOMPARE(s.lights[0].intensity, 2.f);
        QCOMPARE(s.lights[1].dir[2], 1.f);
        QCOMPARE(s.lights[1].cone, 0.4f);
        QVERIFY(s.lights[2].type == ProceduralLight::Type::Directional);
        QCOMPARE(s.aabbMax[0], 20.f);
        QVERIFY(!run("scene:light{type = 'laser'}").ok());
    }

    void cameraReadFlag()
    {
        QVERIFY(!run("scene:add(geo.box(1,1,1), 'a')").cameraRead);
        QVERIFY(run("local f = camera.fov").cameraRead);
        QVERIFY(run("local e = camera.eye.x").cameraRead);
        QVERIFY(run("for k in pairs(camera) do end").cameraRead);
        QVERIFY(run("local v = camera.view:apply(0, 0, 0)").cameraRead);
        QVERIFY(run("error('x') -- after reading camera.fov\nlocal f = camera.fov").cameraRead == false);
        QVERIFY(!run("camera.fov = 3").ok());

        ProceduralCameraInput cam;
        cam.eye = {1, 2, 3};
        cam.fov = 0.75f;
        const ProceduralScene s = run("assert(camera.eye.z == 3 and camera.fov == 0.75 and camera.near == 1 and camera.far == 100000)"
                                      "assert(camera.right.x == 1 and camera.up.y == -1 and camera.forward.z == 1)",
                                      ProceduralBudgets::forPlatform(), {}, 0, 1, cam);
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QVERIFY(s.cameraRead);
    }

    void timeReadFlag()
    {
        for (const char *still : {"scene:add(geo.box(1, 1, 1), 'a')", "-- time and frame\nlocal t = {time = 1, frame = 2} print(t.time, 'time')",
                                  "x = 1 x = nil y = _G.x _G['z'] = 2 assert(_G.z == 2 and rawget(_G, 'z') == 2 and undefined == nil)",
                                  "for k in pairs({1, 2}) do end assert(next({}) == nil and getmetatable('').__index == string)",
                                  "local t = setmetatable({}, {__index = _G}) assert(t.math == math and t.nothing == nil)",
                                  "scene:light{type = 'point'} local s = seed + params.x + canvas.w",
                                  "if false then print(time) end"}) {
            ProceduralParams params;
            params["x"] = ProceduralParam::fromNumber(1);
            const ProceduralScene s = run(still, ProceduralBudgets::forPlatform(), params);
            QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
            QVERIFY2(!s.timeRead, still);
        }
        // `t` must be 1.5 and `f` 3 by every route, as they are when plain globals.
        for (const char *route : {
                 "local t, f = time, frame",
                 "local t, f = _G.time, _G.frame",
                 "local t, f = _G['ti' .. 'me'], _G[string.char(102, 114, 97, 109, 101)]",
                 "local t, f = rawget(_G, 'time'), rawget(_G, 'frame')",
                 "local _, t = pcall(rawget, _G, 'time') local _, f = pcall(function() return frame end)",
                 "local t, f = _ENV.time, _ENV.frame",
                 "local t, f = load('return time, frame')()",
                 "local t, f = load('return time, frame', 'c', 't', setmetatable({}, {__index = _G}))()",
                 "local g = setmetatable({}, {__index = _G}) local t, f = g.time, g.frame",
                 "local t, f for k, v in pairs(_G) do if k == 'time' then t = v elseif k == 'frame' then f = v end end",
                 "local t, f local k, v = next(_G) while k do if k == 'time' then t = v elseif k == 'frame' then f = v end k, v = next(_G, k) end",
                 "setmetatable(_G, {__index = function(_, k) error('undeclared ' .. k) end}) local t, f = time, frame",
                 "assert(getmetatable(_G) == nil) local t, f = time, frame",
                 "local t = tonumber((string.gsub('time', '%a+', _G))) local f = frame",
                 "time = time * 1 local t, f = time, frame",
                 "local later = function() return time, frame end local t, f = later()",
                 "local t, f = select(2, xpcall(function() return time, frame end, print))",
             }) {
            const std::string source = std::string(route) + "\nassert(t == 1.5 and f == 3, tostring(t) .. ' ' .. tostring(f))";
            const ProceduralScene s = run(source.c_str(), ProceduralBudgets::forPlatform(), {}, 1.5);
            QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
            QVERIFY2(s.timeRead, route);
        }
        QVERIFY(run("time = nil assert(time == nil and rawget(_G, 'time') == nil)").ok());
        QVERIFY(run("rawset(_G, 'time', nil) assert(time == nil)").ok());
        QVERIFY(run("time = nil").timeRead);
        // Also in a scene that failed, and before the failure alone.
        QVERIFY(run("local t = time error('x')").timeRead);
        QVERIFY(!run("error('x') local t = time").timeRead);
        QVERIFY(run("error('at ' .. time)").timeRead);
        // The functions that stand in keep their errors.
        QVERIFY2(errorsOf(run("\nnext(nil)")).startsWith("main.lua:2: bad argument #1 to 'next'"), qPrintable(errorsOf(run("\nnext(nil)"))));
        QVERIFY(errorsOf(run("\nsetmetatable({}, {__gc = print})")).startsWith("main.lua:2: __gc"));
    }

    void ownCameraIsRecorded()
    {
        const ProceduralScene s = run(R"(
            scene:camera{eye = {0, 0, -500}, target = {0, 0, 0}, fov = 0.9, near = 2, far = 5000}
            local view = mat.lookAt({0, 0, -500}, {0, 0, 0})
            local x, y, z = view:apply(0, 0, 0)
            assert(math.abs(z - 500) < 1e-3 and math.abs(x) < 1e-4)
            local proj = mat.perspective(0.9, 16 / 9, 2, 5000)
            local _, _, nz = proj:apply(0, 0, 2)
            assert(math.abs(nz + 1) < 1e-3)
            assert(math.abs(select(3, (proj * view):apply(0, 0, 0)) ) < 1)
            local inv = view:inverse()
            local ex, ey, ez = inv:apply(0, 0, 0)
            assert(math.abs(ez + 500) < 1e-2)
            scene:add(geo.box(1, 1, 1), "a")
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QVERIFY(s.hasCamera);
        QCOMPARE(s.camera.eye[2], -500.f);
        QCOMPARE(s.camera.nearPlane, 2.f);
        QVERIFY(!s.cameraRead);
        QVERIFY(!run("scene:camera{eye = {0,0,0}, target = {0,0,1}, fov = 4}").ok());
    }

    void sceneCacheHitsAndMisses()
    {
        ProceduralSceneCache cache;
        const auto a = cache.evaluate(request(kBoxScript, 1.0));
        QVERIFY(a->ok());
        QCOMPARE(a->meshHashes.size(), a->meshes.size());
        QVERIFY(a->meshHashes[0] != 0);
        const auto again = cache.evaluate(request(kBoxScript, 1.0));
        QCOMPARE(again.get(), a.get());
        QCOMPARE(cache.stats().evaluations, size_t(1));
        QCOMPARE(cache.stats().hits, size_t(1));
        const auto later = cache.evaluate(request(kBoxScript, 2.0));
        QVERIFY(later.get() != a.get());
        QCOMPARE(cache.stats().evaluations, size_t(2));

        ProceduralEvalRequest seeded = request(kBoxScript, 1.0);
        seeded.seed = 9;
        cache.evaluate(seeded);
        ProceduralEvalRequest withParam = request(kBoxScript, 1.0);
        withParam.params["x"] = ProceduralParam::fromNumber(1.0);
        cache.evaluate(withParam);
        QCOMPARE(cache.stats().evaluations, size_t(4));
    }

    void sceneCacheKeysOnCameraOnlyWhenRead()
    {
        ProceduralSceneCache cache;
        const auto first = cache.evaluate(request(kBoxScript, 0.0, 0.f));
        const auto second = cache.evaluate(request(kBoxScript, 0.0, 50.f));
        QCOMPARE(second.get(), first.get()); // never touched `camera`
        QCOMPARE(cache.stats().evaluations, size_t(1));
        QVERIFY(!first->cameraRead);

        const auto c0 = cache.evaluate(request(kCameraScript, 0.0, 0.f));
        QVERIFY(c0->cameraRead);
        const auto c1 = cache.evaluate(request(kCameraScript, 0.0, 50.f));
        QVERIFY(c1.get() != c0.get());
        QCOMPARE(cache.stats().evaluations, size_t(3));
        QCOMPARE(cache.evaluate(request(kCameraScript, 0.0, 50.f)).get(), c1.get());
        QCOMPARE(cache.evaluate(request(kCameraScript, 0.0, 0.f)).get(), c0.get());
        QCOMPARE(cache.stats().evaluations, size_t(3));
        const auto width = [](const ProceduralScene &scene) {
            std::array<float, 3> mn, mx;
            scene.meshes[0].mesh->bounds(mn, mx);
            return mx[0] - mn[0];
        };
        QCOMPARE(width(*c0), 10.f);
        QCOMPARE(width(*c1), 60.f);
    }

    void stillSceneIsEvaluatedOnce()
    {
        const char *still = R"(
            for i = 1, 20 do
                local ball = geo.sphere(40, 48, 24):displace({freq = 0.05, octaves = 3}, 6):recomputeNormals()
                scene:add(ball, "drift.pbr", {roughness = i / 20}, {transform = mat.translate(i * 60, 300, 0)})
            end
        )";
        const auto milliseconds = [](const std::function<void()> &work) {
            const auto t0 = std::chrono::steady_clock::now();
            work();
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        };
        ProceduralSceneCache cache;
        ProceduralSceneCache::ScenePtr first;
        const auto frames = [&](const char *source, ProceduralSceneCache &into) {
            for (int i = 0; i < 100; ++i) {
                ProceduralEvalRequest r = request(source, i / 30.0);
                r.frame = i;
                r.budgets.deadlineMs = 10000;
                const auto scene = into.evaluate(r);
                QVERIFY2(scene->ok(), qPrintable(errorsOf(*scene)));
                if (i == 0)
                    first = scene;
                QCOMPARE(scene.get() == first.get(), i == 0 || !scene->timeRead);
            }
        };
        const double once = milliseconds([&] { frames(still, cache); });
        QCOMPARE(cache.stats().evaluations, size_t(1));
        QCOMPARE(cache.stats().hits, size_t(99));
        ProceduralSceneCache other;
        const double each = milliseconds([&] { frames((std::string("local t = time\n") + still).c_str(), other); });
        QCOMPARE(other.stats().evaluations, size_t(100));
        qInfo("100 frames of a still scene: %.1f ms, and %.1f ms when it reads time", once, each);
    }

    // What a script reads may depend on what it has read. Every scene must be the one a fresh
    // evaluation gives, whatever came before it.
    void sceneCacheFollowsWhatWasRead()
    {
        const auto size = [](const ProceduralScene &scene) {
            std::array<float, 3> mn, mx;
            scene.meshes[0].mesh->bounds(mn, mx);
            return mx[0] - mn[0];
        };
        for (const char *source : {
                 "local w = 1 if camera.eye.x > 5 then w = w + time end scene:add(geo.box(w, 1, 1), 'a')",
                 "local w = 1 if time > 1 then w = w + camera.eye.x end scene:add(geo.box(w, 1, 1), 'a')",
                 "local w = 1 if params.live then w = w + time end scene:add(geo.box(w, 1, 1), 'a')",
                 "local w = 1 if params.live then w = w + frame + camera.eye.x end scene:add(geo.box(w, 1, 1), 'a')",
             }) {
            ProceduralSceneCache cache;
            for (int round = 0; round < 2; ++round) {
                for (const double time : {0.0, 2.0, 0.5, 3.0}) {
                    for (const float x : {0.f, 10.f, 20.f}) {
                        for (const bool live : {false, true}) {
                            ProceduralEvalRequest r = request(source, time, x);
                            r.frame = int(time * 30);
                            r.params["live"] = ProceduralParam::fromBool(live);
                            const auto cached = cache.evaluate(r);
                            const ProceduralScene fresh = ProceduralEvaluator::evaluate(r.source, r.params, r.time, r.camera, r.canvas,
                                                                                        r.budgets, r.frame, r.seed);
                            QVERIFY2(cached->ok() && fresh.ok(), qPrintable(errorsOf(fresh)));
                            QVERIFY2(size(*cached) == size(fresh), source);
                        }
                    }
                }
            }
            QVERIFY(cache.stats().hits >= size_t(24));
        }
        // One number in the time and the same in the frame are different keys, as are the seeds.
        ProceduralSceneCache cache;
        ProceduralEvalRequest a = request("scene:add(geo.box(1 + frame, 1, 1), 'a')", 1.0);
        ProceduralEvalRequest b = a;
        b.frame = 7;
        QVERIFY(cache.evaluate(a).get() != cache.evaluate(b).get());
        ProceduralEvalRequest still = request("scene:add(geo.box(seed, 1, 1), 'a')", 1.0);
        still.seed = 1;
        ProceduralEvalRequest reseeded = still;
        reseeded.seed = 2;
        QVERIFY(cache.evaluate(still).get() != cache.evaluate(reseeded).get());
    }

    void sceneCacheEvictsOverTheByteCap()
    {
        ProceduralSceneCache cache(64 * 1024);
        const char *big = "scene:add(geo.grid(100 + time, 100, 20, 20), 'flat')"; // ~ 24 kB a scene, so the cap holds two
        for (int i = 0; i < 12; ++i)
            QVERIFY(cache.evaluate(request(big, double(i)))->ok());
        const auto stats = cache.stats();
        QVERIFY(stats.bytes <= 64 * 1024);
        QVERIFY(stats.entries < 12);
        // The oldest is gone, the newest is still there.
        const size_t before = cache.stats().evaluations;
        cache.evaluate(request(big, 11.0));
        QCOMPARE(cache.stats().evaluations, before);
        cache.evaluate(request(big, 0.0));
        QCOMPARE(cache.stats().evaluations, before + 1);
        cache.setMaxBytes(0);
        QCOMPARE(cache.stats().entries, size_t(0));
    }

    void sceneCacheSharesAnInFlightEvaluation()
    {
        ProceduralSceneCache cache;
        const char *slow = "local x = 0\nfor i = 1, 4000000 do x = x + i end\nscene:add(geo.box(10, 10, 10), 'flat')";
        std::atomic<bool> go{false};
        ProceduralSceneCache::ScenePtr results[2];
        std::thread threads[2];
        for (int i = 0; i < 2; ++i) {
            threads[i] = std::thread([&, i] {
                while (!go.load()) {}
                ProceduralEvalRequest r = request(slow, 1.0);
                // The script must outlast the second thread's arrival, not the default 250 ms
                // deadline: a Debug build under load takes about that long and timed out here.
                r.budgets.deadlineMs = 10'000;
                results[i] = cache.evaluate(r);
            });
        }
        go = true;
        for (std::thread &t : threads)
            t.join();
        QVERIFY(results[0] && results[0]->ok());
        QCOMPARE(results[1].get(), results[0].get());
        QCOMPARE(cache.stats().evaluations, size_t(1));
        QCOMPARE(cache.stats().hits + cache.stats().joined, size_t(1));
    }

    void errorScenesAreCachedButTimeoutsAreNot()
    {
        ProceduralSceneCache cache;
        const auto bad = cache.evaluate(request("error('nope')"));
        QVERIFY(!bad->ok());
        cache.evaluate(request("error('nope')"));
        QCOMPARE(cache.stats().evaluations, size_t(1));

        ProceduralEvalRequest loop = request("while true do end");
        loop.budgets.deadlineMs = 20;
        QVERIFY(!cache.evaluate(loop)->ok());
        cache.evaluate(loop);
        QCOMPARE(cache.stats().evaluations, size_t(3));
    }

    void meshHashFollowsContent()
    {
        const ProceduralScene a = run("scene:add(geo.box(10, 10, 10), 'a')");
        const ProceduralScene b = run("scene:add(geo.box(10, 10, 10), 'b')");
        const ProceduralScene c = run("scene:add(geo.box(10, 10, 11), 'a')");
        QCOMPARE(proceduralMeshHash(*a.meshes[0].mesh), proceduralMeshHash(*b.meshes[0].mesh));
        QVERIFY(proceduralMeshHash(*a.meshes[0].mesh) != proceduralMeshHash(*c.meshes[0].mesh));
        const ProceduralScene inst = run("scene:add(geo.box(10, 10, 10):instances(buf.from({mat.translate(1,2,3)})), 'a')");
        QVERIFY(inst.ok());
        QVERIFY(proceduralMeshHash(*a.meshes[0].mesh) != proceduralMeshHash(*inst.meshes[0].mesh));
    }

    void diagnosticsRegistry()
    {
        ProceduralDiagnostics &d = ProceduralDiagnostics::shared();
        ProceduralClipReport report;
        report.packageId = "demo";
        report.error = "package 'demo' is not installed";
        d.setClip("clip-1", report);
        ProceduralClipReport out;
        QVERIFY(d.clip("clip-1", &out));
        QCOMPARE(out.error, report.error);
        QVERIFY(out.serial > 0);
        d.clearClip("clip-1");
        QVERIFY(!d.clip("clip-1", nullptr));

        d.setShader("h1", "flat", {false, "0:3: error"});
        d.setShader("h1", "glow", {true, ""});
        const auto shaders = d.shaders("h1");
        QCOMPARE(shaders.size(), size_t(2));
        QVERIFY(!shaders.at("flat").ok);
        QVERIFY(d.shaders("other").empty());
    }

    void sceneWarningsAreAnnouncedOnChange()
    {
        ProceduralDiagnostics &d = ProceduralDiagnostics::shared();
        int calls = 0;
        const int id = d.addSceneWarningsListener([&calls] { ++calls; });
        const auto leave = qScopeGuard([&] {
            d.removeSceneWarningsListener(id);
            d.setSceneShadowsWarning({});
            d.setShader("announce", "flat:sceneLights", {true, ""});
        });
        QVERIFY(!d.hasSceneLightsWarning());

        d.setSceneShadowsWarning("no room");
        QCOMPARE(calls, 1);
        // A frame that renews the same text is no news.
        d.setSceneShadowsWarning("no room");
        QCOMPARE(calls, 1);
        d.setSceneShadowsWarning({});
        QCOMPARE(calls, 2);
        d.setSceneShadowsWarning({});
        QCOMPARE(calls, 2);

        d.setSceneLightsWarning("announce", "flat", "0:3: error");
        QCOMPARE(calls, 3);
        QVERIFY(d.hasSceneLightsWarning());
        d.setSceneLightsWarning("announce", "flat", "0:3: error");
        QCOMPARE(calls, 3);
        d.setSceneLightsWarning("announce", "flat", "0:4: error");
        QCOMPARE(calls, 4);

        // A listener that was removed hears nothing.
        d.removeSceneWarningsListener(id);
        d.setSceneShadowsWarning("again");
        QCOMPARE(calls, 4);
    }

    void targetsPassesAndOutput()
    {
        const ProceduralScene s = run(R"(
            scene:target("a")
            scene:target("b", {size = {64, 32}, format = "depth"})
            scene:target("c", {scale = 2, format = "rgba16f", depth = false})
            scene:pass("p", {target = "a", clear = {0.1, 0.2, 0.3, 0.4}})
            scene:pass("m", {target = "a", mirror = {point = {1, 2, 3}, normal = {0, 0, 4}}})
            scene:pass("l", {target = "b", camera = {eye = {0, 0, -5}, target = {0, 0, 0}, up = {0, 1, 0}, fov = 0.5, near = 2, far = 9}})
            scene:pass("o", {target = "b", camera = {eye = {0, 0, -5}, target = {0, 0, 0}, width = 20, height = 10}})
            scene:pass("x", {stage = "after", camera = {view = mat.translate(1, 2, 3), proj = mat.scale(2)}})
            scene:output{hdr = true, tonemap = "aces", exposure = 0.5}
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QCOMPARE(s.targets.size(), size_t(3));
        QVERIFY(s.targets[0].format == ProceduralTarget::Format::Rgba8 && s.targets[0].depth);
        QCOMPARE(s.targets[0].scale, 1.0);
        QCOMPARE(s.targets[1].width, 64);
        QCOMPARE(s.targets[1].height, 32);
        QVERIFY(s.targets[1].format == ProceduralTarget::Format::Depth);
        QVERIFY(s.targets[2].format == ProceduralTarget::Format::Rgba16F && !s.targets[2].depth);
        QCOMPARE(s.passes.size(), size_t(5));
        QVERIFY(s.passes[0].stage == ProceduralPass::Stage::Before);
        QVERIFY(s.passes[0].camera.kind == ProceduralPassCamera::Kind::Main);
        QCOMPARE(s.passes[0].clear[3], 0.4f);
        QVERIFY(s.passes[1].camera.kind == ProceduralPassCamera::Kind::Mirror);
        QCOMPARE(s.passes[1].camera.point[2], 3.f);
        QCOMPARE(s.passes[1].camera.normal[2], 1.f);
        QVERIFY(s.passes[2].camera.kind == ProceduralPassCamera::Kind::LookAt);
        QCOMPARE(s.passes[2].camera.look.fov, 0.5f);
        QCOMPARE(s.passes[2].camera.look.farPlane, 9.f);
        QVERIFY(s.passes[3].camera.kind == ProceduralPassCamera::Kind::Ortho);
        QCOMPARE(s.passes[3].camera.orthoWidth, 20.f);
        QCOMPARE(s.passes[3].camera.orthoHeight, 10.f);
        QVERIFY(s.passes[4].camera.kind == ProceduralPassCamera::Kind::Matrices);
        QVERIFY(s.passes[4].stage == ProceduralPass::Stage::After && s.passes[4].target.empty());
        QCOMPARE(s.passes[4].camera.view[12], 1.f);
        QCOMPARE(s.passes[4].camera.proj[0], 2.f);
        QVERIFY(s.output.hdr && s.output.tonemap == ProceduralOutput::Tonemap::Aces);
        QCOMPARE(s.output.exposure, 0.5f);
    }

    void entryTransform()
    {
        const char *turn = "local m = mat.translate(5, 6, 7) * mat.rotate(0.4, 0.5, 0.6) * mat.scale(3, -1, 0.5) ";
        const ProceduralScene moved = run((std::string(turn) + "scene:add(geo.sphere(10), 'a', nil, {transform = m})").c_str());
        const ProceduralScene baked = run((std::string(turn) + "scene:add(geo.sphere(10):transform(m), 'a')").c_str());
        const ProceduralScene plain = run("scene:add(geo.sphere(10), 'a')");
        QVERIFY2(moved.ok() && baked.ok(), qPrintable(errorsOf(moved)));
        QVERIFY(moved.meshes[0].hasTransform() && !baked.meshes[0].hasTransform() && !plain.meshes[0].hasTransform());
        QCOMPARE(moved.meshes[0].transform[12], 5.f);
        QCOMPARE(proceduralMeshHash(*moved.meshes[0].mesh), proceduralMeshHash(*plain.meshes[0].mesh));
        const auto sameBounds = [](const ProceduralScene &a, const ProceduralScene &b) {
            bool same = a.aabbValid && b.aabbValid;
            for (size_t i = 0; i < 3; ++i)
                same = same && std::abs(a.aabbMin[i] - b.aabbMin[i]) < 1e-3f && std::abs(a.aabbMax[i] - b.aabbMax[i]) < 1e-3f;
            return same;
        };
        QVERIFY(sameBounds(moved, baked));

        const char *spread = "local i = mat.translate(20, 0, 0) * mat.rotate(0, 0, 1) ";
        const std::string head = std::string(turn) + spread;
        const ProceduralScene group = run((head + "scene:add(geo.box(2, 4, 6):instances(buf.from({i, i * i})), 'a', nil, {transform = m})").c_str());
        const ProceduralScene each = run((head + "scene:add(geo.box(2, 4, 6):instances(buf.from({m * i, m * i * i})), 'a')").c_str());
        QVERIFY2(group.ok() && each.ok(), qPrintable(errorsOf(group)));
        QVERIFY(sameBounds(group, each));

        QVERIFY(!run("scene:add(geo.box(1, 1, 1), 'a', nil, {transform = mat.identity()})").meshes[0].hasTransform());
        QVERIFY(run("scene:add(geo.box(1, 1, 1), 'a', nil, {transform = mat.compose({1, 2, 3}, {4, 5, 6}, {7, 8, 9}):inverse()})").ok());
        const char *add = "scene:add(geo.box(1, 1, 1), 'a', nil, ";
        expectError(std::string(add) + "{transform = {1, 0, 0}})", "'transform' must be a mat");
        expectError(std::string(add) + "{transform = mat.perspective(1, 1, 1, 10)})", "perspective");
        expectError(std::string(add) + "{transform = mat.scale(0 / 0)})", "finite");
        expectError(std::string(add) + "{transform = mat.translate(math.huge, 0, 0)})", "finite");
    }

    void entryTrace()
    {
        const ProceduralScene s = run(R"(
            local a = {"ball", false, false}
            local b = {"move_2", mat.translate(1, 2, 3), a}
            scene:add(geo.box(1, 1, 1), "a", nil, {trace = {"paint", false, b}})
            scene:add(geo.box(1, 1, 1), "a", nil, {trace = a})
            scene:add(geo.box(1, 1, 1), "a")
            local long = false
            for i = 1, 1024 do long = {"n" .. i, false, long} end
            scene:add(geo.box(1, 1, 1), "a", nil, {trace = long})
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        const std::vector<ProceduralTraceStep> &trace = s.meshes[0].trace;
        QCOMPARE(trace.size(), size_t(3));
        QCOMPARE(trace[0].node, std::string("paint"));
        QCOMPARE(trace[1].node, std::string("move_2"));
        QCOMPARE(trace[2].node, std::string("ball"));
        QVERIFY(!trace[0].hasMatrix && trace[1].hasMatrix && !trace[2].hasMatrix);
        QCOMPARE(trace[1].matrix[14], 3.f);
        QCOMPARE(s.meshes[1].trace.size(), size_t(1));
        QVERIFY(s.meshes[2].trace.empty());
        QCOMPARE(s.meshes[3].trace.size(), size_t(1024));

        const auto bad = [](const std::string &trace, const char *expected) {
            expectError("scene:add(geo.box(1, 1, 1), 'a', nil, {trace = " + trace + "})", expected);
        };
        bad("'ball'", "'trace' must be a table");
        bad("false", "'trace' must be a table");
        bad("{}", "a step must be");
        bad("{'ball', false}", "a step must be");
        bad("{'ball', false, true}", "a step must be");
        bad("{'ball', false, false, 1}", "a step must be");
        bad("{'ball', false, false, x = 1}", "a step must be");
        bad("{5, false, false}", "a step must be");
        bad("{'', false, false}", "a step must be");
        bad("{'a b', false, false}", "a step must be");
        bad("{'a\\0b', false, false}", "a step must be");
        bad("{string.rep('a', 65), false, false}", "a step must be");
        bad("{'ball', true, false}", "must be a mat");
        bad("{'ball', {1, 2, 3}, false}", "must be a mat");
        bad("{'ball', false, {'ball', 1, false}}", "must be a mat");
        // A metatable cannot stand in for the fields, nor run code while they are read.
        bad("setmetatable({}, {__index = function() error('ran') end})", "a step must be");
        expectError("local a = {'a', false, false} a[3] = a scene:add(geo.box(1, 1, 1), 'a', nil, {trace = a})", "more than 1024 steps");
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.nativeMemoryBytes = 1000000;
        expectError("local t = false for i = 1, 1000 do t = {'n', false, t} end "
                    "local m = geo.points(1) for i = 1, 1000 do scene:add(m, 'a', nil, {trace = t}) end", "memory budget", b);
    }

    void declarationErrors()
    {
        expectError("scene:target('main')", "invalid name 'main'");
        expectError("scene:target('a b')", "invalid name");
        expectError("scene:target('a') scene:target('a')", "already declared");
        expectError("scene:target('a', {sacle = 1})", "unknown key 'sacle'");
        expectError("scene:target('a', {scale = 0})", "scale");
        expectError("scene:target('a', {scale = 2.5})", "scale");
        expectError("scene:target('a', {size = {0, 4}})", "size");
        expectError("scene:target('a', {size = {4, 8193}})", "size");
        expectError("scene:target('a', {scale = 1, size = {4, 4}})", "not both");
        expectError("scene:target('a', {format = 'rgb'})", "'rgba16f'");
        expectError("scene:target('a', {format = 'depth', depth = false})", "depth target");

        const char *target = "scene:target('a') ";
        const auto pass = [&](const char *body, const char *expected) {
            expectError(std::string(target) + body, expected);
        };
        pass("scene:pass('main', {target = 'a'})", "invalid name 'main'");
        pass("scene:pass('p', {target = 'a'}) scene:pass('p', {target = 'a'})", "already declared");
        pass("scene:pass('p')", "needs a 'target'");
        pass("scene:pass('p', {target = 'a', colour = 1})", "unknown key 'colour'");
        pass("scene:pass('p', {target = 'a', stage = 'during'})", "'before', 'after'");
        pass("scene:pass('p', {target = 'a', clear = {0, 0}})", "clear");
        pass("scene:pass('p', {target = 'a', mirror = {normal = {0, 0, 0}}})", "must not be zero");
        pass("scene:pass('p', {target = 'a', mirror = {plane = 1}})", "unknown key 'plane'");
        pass("scene:pass('p', {target = 'a', mirror = {}, camera = {}})", "not both");
        pass("scene:pass('p', {target = 'a', camera = {eye = {0,0,0}}})", "required");
        pass("scene:pass('p', {target = 'a', camera = {eye = {0,0,0}, target = {0,0,1}, fov = 4}})", "invalid fov");
        pass("scene:pass('p', {target = 'a', camera = {eye = {0,0,0}, target = {0,0,1}, near = 0}})", "invalid fov");
        pass("scene:pass('p', {target = 'a', camera = {eye = {0,0,0}, target = {0,0,1}, near = 5, far = 4}})", "invalid fov");
        pass("scene:pass('p', {target = 'a', camera = {eye = {0,0,0}, target = {0,0,1}, width = 4}})", "positive");
        pass("scene:pass('p', {target = 'a', camera = {eye = {0,0,0}, target = {0,0,1}, width = 4, height = 4, fov = 1}})", "no 'fov'");
        pass("scene:pass('p', {target = 'a', camera = {view = mat.identity()}})", "both be a mat");
        pass("scene:pass('p', {target = 'a', camera = {view = mat.identity(), proj = mat.identity(), fov = 1}})", "unknown key 'fov'");

        expectError("scene:output{gamma = 2}", "unknown key 'gamma'");
        expectError("scene:output{tonemap = 'filmic'}", "'none', 'aces'");
        expectError("scene:output{exposure = -1}", "exposure");
        expectError("scene:output{hdr = 1}", "true or false");

        QVERIFY(run("assert(not pcall(scene.target, scene, 'a', {scale = 9})) scene:target('a')").ok());
    }

    void builtinMaterials()
    {
        const ProceduralScene s = runAssets(R"(
            local m = geo.box(1, 1, 1)
            scene:add(m, "drift.pbr")
            scene:add(m, "drift.pbr", {baseColor = {1, 0.5, 0.25}, metallic = true})
            scene:add(m, "drift.gold", {roughness = 0.5})
            scene:add(m, "drift.glass")
            scene:add(m, "drift.glass", nil, {cull = "none"})
            scene:add(m, "drift.matcap", {matcap = "waves.png"})
        )", testAssets());
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        for (int i = 0; i < 5; ++i)
            QCOMPARE(s.meshes[size_t(i)].shader, std::string("drift.pbr"));
        // Every parameter is there, so nothing is left of the entry drawn before.
        QCOMPARE(s.meshes[0].uniforms.size(), size_t(6));
        QCOMPARE(s.meshes[0].uniforms.at("roughness"), std::vector<float>{0.5f});
        QCOMPARE(s.meshes[1].uniforms.at("baseColor"), (std::vector<float>{1.f, 0.5f, 0.25f, 1.f}));
        QCOMPARE(s.meshes[1].uniforms.at("metallic"), std::vector<float>{1.f});
        QCOMPARE(s.meshes[2].uniforms.at("metallic"), std::vector<float>{1.f});
        QCOMPARE(s.meshes[2].uniforms.at("roughness"), std::vector<float>{0.5f});
        QVERIFY(s.meshes[3].state.cull == ProceduralDrawState::Cull::Back);
        QVERIFY(s.meshes[4].state.cull == ProceduralDrawState::Cull::None);
        QCOMPARE(s.meshes[5].textures.at("matcap"), std::string("waves.png"));

        const char *add = "scene:add(geo.box(1, 1, 1), ";
        expectError(std::string(add) + "'drift.pbr', {rougness = 1})", "no 'rougness'; it has baseColor, metallic");
        expectError(std::string(add) + "'drift.pbr', {roughness = {1, 2}})", "'roughness' must be a number");
        expectError(std::string(add) + "'drift.pbr', {roughness = 'waves.png'})", "'roughness' must be a number");
        expectError(std::string(add) + "'drift.pbr', {baseColor = {1, 2}})", "{r, g, b, a}");
        expectError(std::string(add) + "'drift.matcap', {matcap = 1})", "texture name");
        expectError(std::string(add) + "'drift.matcap', {matcap = 'nope.png'})", "unknown texture 'nope.png'");
        expectError(std::string(add) + "'drift.')", "no built-in material");
        expectError(std::string(add) + "'drift.pbr', {normalTexture = {0, 0, 1}})", "'normalTexture' must be a texture name");
        expectError(std::string(add) + "'drift.pbr', {baseColorTexture = 'nope.png'})", "unknown texture 'nope.png'");
        expectError("scene:target('t') scene:add(geo.box(1, 1, 1), 'drift.pbr', {emissiveTexture = '@t'})", "not a target");
        expectError(std::string(add) + "'drift.unlit', {baseColorTexture = 'waves.png'})", "no 'baseColorTexture'");
    }

    void presetsMatchTheirMaterials()
    {
        for (const ProceduralMaterialPreset &preset : proceduralMaterialPresets()) {
            QVERIFY2(isBuiltinShaderName(preset.name) && !proceduralMaterial(preset.name), preset.name);
            const ProceduralMaterial *material = proceduralMaterial(preset.material);
            QVERIFY2(material, preset.name);
            for (const auto &[name, values] : preset.values) {
                const ProceduralMaterialParam *param = material->param(name);
                QVERIFY2(param && values.size() == size_t(param->components), preset.name);
            }
        }
    }

    void wireframeMeshHasItsOwnCorners()
    {
        const char *script = "scene:add(geo.box(2, 2, 2):instances(buf.new('vec4', 3)), 'drift.wireframe')"
                             "scene:add(geo.line({{0, 0, 0}, {1, 0, 0}}), 'drift.wireframe')";
        const ProceduralScene s = run(script);
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        const ProceduralMesh &mesh = *s.meshes[0].mesh;
        QCOMPARE(mesh.vertexCount(), size_t(36));
        QVERIFY(mesh.indices.empty());
        QCOMPARE(mesh.instanceCount(), size_t(3));
        QCOMPARE(mesh.custom.size(), size_t(1));
        QCOMPARE(mesh.custom[0].name, std::string("barycentric"));
        QVERIFY(s.meshes[1].mesh->custom.empty());
        // Counted as drawn, not as given.
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.maxVertices = 30;
        expectError("scene:add(geo.box(2, 2, 2), 'drift.wireframe')", "vertex budget", b);
    }

    void environment()
    {
        QVERIFY(run("").environment.rig == ProceduralEnvironment::Rig::Even);
        const ProceduralScene s = run("scene:environment{rig = 'sunset', intensity = 0.5}");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QVERIFY(s.environment.rig == ProceduralEnvironment::Rig::Sunset);
        QCOMPARE(s.environment.intensity, 0.5f);
        QVERIFY(run("scene:environment{}").environment.rig == ProceduralEnvironment::Rig::Studio);
        QVERIFY(run("scene:environment{rig = 'three-point'}").environment.rig == ProceduralEnvironment::Rig::ThreePoint);
        expectError("scene:environment{rig = 'beach'}", "'studio', 'three-point', 'sunset'");
        expectError("scene:environment{hdri = 'x'}", "unknown key 'hdri'");
        expectError("scene:environment{intensity = -1}", "negative");
        QVERIFY(run("scene:output{tonemap = 'agx'}").output.tonemap == ProceduralOutput::Tonemap::Agx);
    }

    void linearOutput()
    {
        QVERIFY(!run("scene:output{hdr = true}").output.linear);
        // Implies half float, for the targets too, wherever the call stands.
        const char *script = "scene:target('a') scene:target('d', {format = 'depth'}) "
                             "scene:pass('p', {target = 'a'}) scene:output{linear = true}";
        const ProceduralScene s = run(script);
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QVERIFY(s.output.linear && s.output.hdr);
        QVERIFY(s.targets[0].format == ProceduralTarget::Format::Rgba16F);
        QVERIFY(s.targets[1].format == ProceduralTarget::Format::Depth);
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.maxTargetBytes = 100000; // 80000 as rgba8 with depth, 120000 as rgba16f
        QVERIFY(run("scene:target('a', {size = {100, 100}})", b).ok());
        expectError("scene:target('a', {size = {100, 100}}) scene:output{linear = true}", "rgba16f", b);
        expectError("scene:output{linear = 1}", "true or false");
        expectError("scene:target('t') scene:add(geo.box(1, 1, 1), 'drift.matcap', {matcap = '@t'})", "not a target");
    }

    void bloomOutput()
    {
        const ProceduralScene off = run("scene:output{tonemap = 'aces'}");
        QCOMPARE(off.output.bloom.amount, 0.f);
        QVERIFY(!off.output.hdr);
        const ProceduralScene s = run("scene:output{bloom = {amount = 1.5, threshold = 2, radius = 0.25}}");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QCOMPARE(s.output.bloom.amount, 1.5f);
        QCOMPARE(s.output.bloom.threshold, 2.f);
        QCOMPARE(s.output.bloom.radius, 0.25f);
        QVERIFY(s.output.hdr && !s.output.linear);
        // The defaults, and hdr even with no glow, so that keying it to 0 changes nothing else.
        const ProceduralScene defaults = run("scene:output{bloom = {}}");
        QCOMPARE(defaults.output.bloom.amount, 0.f);
        QCOMPARE(defaults.output.bloom.threshold, 1.f);
        QCOMPARE(defaults.output.bloom.radius, 0.5f);
        QVERIFY(defaults.output.hdr);
        QVERIFY(run("scene:output{bloom = {amount = 4, threshold = 16, radius = 1}}").ok());
        QVERIFY(run("scene:output{bloom = {amount = 0, threshold = 0, radius = 0}}").ok());

        expectError("scene:output{bloom = 1}", "'bloom' must be a table");
        expectError("scene:output{bloom = {size = 2}}", "scene:output bloom: unknown key 'size'");
        expectError("scene:output{bloom = {amount = 'lots'}}", "'amount' must be a number");
        expectError("scene:output{bloom = {amount = 0 / 0}}", "'amount' must be a number");
        expectError("scene:output{bloom = {amount = -0.1}}", "'amount' must be in [0, 4]");
        expectError("scene:output{bloom = {amount = 4.5}}", "'amount' must be in [0, 4]");
        expectError("scene:output{bloom = {threshold = -1}}", "'threshold' must be in [0, 16]");
        expectError("scene:output{bloom = {threshold = 17}}", "'threshold' must be in [0, 16]");
        expectError("scene:output{bloom = {radius = -0.5}}", "'radius' must be in [0, 1]");
        expectError("scene:output{bloom = {radius = 2}}", "'radius' must be in [0, 1]");
    }

    void targetBudgets()
    {
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.maxTargets = 2;
        expectError("for i = 1, 3 do scene:target('t' .. i, {size = {4, 4}}) end", "target budget", b);
        // 100 x 100: rgba8 + depth is 80000 bytes, rgba16f without depth 80000, depth only 40000.
        b.maxTargets = 8;
        b.maxTargetBytes = 200000;
        const char *fits = "scene:target('a', {size = {100, 100}}) "
                           "scene:target('b', {size = {100, 100}, format = 'rgba16f', depth = false}) "
                           "scene:target('c', {size = {100, 100}, format = 'depth'})";
        QVERIFY(run(fits, b).ok());
        expectError(std::string(fits) + " scene:target('d', {size = {1, 1}})", "target memory budget", b);
        // Scale is taken against the 1280 x 720 canvas.
        b.maxTargetBytes = 640 * 360 * 8;
        QVERIFY(run("scene:target('a', {scale = 0.5})", b).ok());
        expectError("scene:target('a', {scale = 0.51})", "target memory budget", b);
    }

    void drawStateAndTextures()
    {
        const ProceduralScene s = runAssets(R"(
            local m = geo.box(1, 1, 1)
            scene:add(m, "a")
            scene:add(m, "b", {tex = "waves.png", k = 1}, {pass = {"main", "r"}, blend = "add", depthWrite = false,
                                                         depthTest = false, cull = "front"})
            scene:add(m, "c", nil, {pass = "r", blend = "add", castShadow = true, cull = "back"})
            scene:add(m, "d", {}, {blend = "none"})
            scene:pass("r", {target = "t"})
            scene:target("t")
        )", testAssets());
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        const ProceduralDrawState &plain = s.meshes[0].state;
        QVERIFY(plain.passes.empty() && plain.blend == ProceduralDrawState::Blend::Alpha);
        QVERIFY(plain.depthWrite && plain.depthTest && plain.castShadow);
        QVERIFY(plain.cull == ProceduralDrawState::Cull::None);
        QCOMPARE(s.meshes[1].textures.at("tex"), std::string("waves.png"));
        QCOMPARE(s.meshes[1].uniforms.size(), size_t(1));
        const ProceduralDrawState &add = s.meshes[1].state;
        QCOMPARE(add.passes, (std::vector<std::string>{"main", "r"}));
        QVERIFY(add.blend == ProceduralDrawState::Blend::Add && add.cull == ProceduralDrawState::Cull::Front);
        QVERIFY(!add.depthWrite && !add.depthTest && !add.castShadow);
        QVERIFY(s.meshes[2].state.castShadow && s.meshes[2].state.cull == ProceduralDrawState::Cull::Back);
        QVERIFY(s.meshes[3].state.blend == ProceduralDrawState::Blend::None && s.meshes[3].state.castShadow);
        // Counted once per scene:add, whatever the number of passes.
        QCOMPARE(s.stats.vertexCount, size_t(4 * 24));

        const char *box = "scene:add(geo.box(1,1,1), 'a', nil, ";
        expectError(std::string(box) + "{blned = 'add'})", "unknown key 'blned'");
        expectError(std::string(box) + "{blend = 'screen'})", "'alpha', 'add', 'none'");
        expectError(std::string(box) + "{cull = true})", "cull");
        expectError(std::string(box) + "{depthWrite = 0})", "true or false");
        expectError(std::string(box) + "{pass = 3})", "pass name");
        expectError(std::string(box) + "{pass = {}})", "at least one");
    }

    void referenceErrors()
    {
        const char *decls = "scene:target('t') scene:target('flat', {depth = false}) scene:target('z', {format = 'depth'}) "
                            "scene:target('late') "
                            "scene:pass('pt', {target = 't'}) scene:pass('pf', {target = 'flat'}) "
                            "scene:pass('pz', {target = 'z'}) scene:pass('post', {stage = 'after'}) "
                            "scene:pass('pl', {stage = 'after', target = 'late'}) ";
        const auto add = [&](const char *texture, const char *state, const char *expected) {
            const std::string src = std::string(decls) + "scene:add(geo.box(1,1,1), 'water', {s = '" + texture + "'}, "
                                    + state + ")";
            if (expected) {
                expectError(src, expected);
                expectError(src, "shader 'water'");
            } else {
                const ProceduralScene s = runAssets(src, testAssets());
                QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
            }
        };
        add("@t", "{}", nullptr);
        add("@t.depth", "{}", nullptr);
        add("@z.depth", "{}", nullptr);
        add("@flat", "{}", nullptr);
        add("@main", "{pass = 'post'}", nullptr);
        add("@main.depth", "{pass = {'post', 'pl'}}", nullptr);
        add("@late", "{pass = 'post'}", "before any pass has written it");
        add("@t", "{pass = 'nope'}", "unknown pass 'nope'");
        add("@nope", "{}", "'@nope'");
        add("missing.png", "{}", "unknown texture 'missing.png'");
        add("@z", "{}", "has no colour");
        add("@flat.depth", "{}", "has no depth");
        add("@main", "{}", "after pass");
        add("@main.depth", "{pass = 'pt'}", "after pass");
        add("@main", "{pass = {'post', 'main'}}", "after pass");
        add("@t", "{pass = 'pt'}", "its own target");
        add("@t.depth", "{pass = {'main', 'pt'}}", "its own target");
        add("@late", "{}", "before any pass has written it");
        add("@z.depth", "{pass = 'pt'}", "before any pass has written it");

        expectError("scene:target('t') scene:add(geo.box(1,1,1), 'water', {s = '@t'})", "before any pass has written it");
        expectError("scene:pass('p', {target = 'gone'})", "unknown target 'gone'");
        const ProceduralScene bare = run("scene:add(geo.box(1,1,1), 'a', {s = 'waves.png'})");
        QVERIFY(!bare.ok() && errorsOf(bare).contains("unknown texture 'waves.png'"));
        // A Lua error clears declarations too.
        expectError("scene:target('t') scene:pass('p', {target = 't'}) scene:output{hdr = true} error('boom')", "boom");
    }

    void shadowLights()
    {
        const ProceduralScene s = run(R"(
            scene:light{type = "spot", shadow = true}
            scene:light{type = "directional", shadow = {size = 512, bias = 0.01, center = {1, 2, 3}, extent = 40}}
            scene:light{type = "spot", shadow = false}
            scene:light{type = "point"}
        )");
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QVERIFY(s.lights[0].shadow.enabled && !s.lights[0].shadow.hasBounds);
        QCOMPARE(s.lights[0].shadow.size, 2048);
        const ProceduralShadow &d = s.lights[1].shadow;
        QVERIFY(d.enabled && d.hasBounds);
        QCOMPARE(d.size, 512);
        QCOMPARE(d.bias, 0.01f);
        QCOMPARE(d.center[2], 3.f);
        QCOMPARE(d.extent, 40.f);
        QVERIFY(!s.lights[2].shadow.enabled && !s.lights[3].shadow.enabled);

        expectError("scene:light{type = 'point', shadow = true}", "point lights");
        expectError("scene:light{type = 'spot', shadow = 1}", "true, false or a table");
        expectError("scene:light{type = 'spot', shadow = {res = 1}}", "unknown key 'res'");
        expectError("scene:light{type = 'spot', shadow = {size = 255}}", "size");
        expectError("scene:light{type = 'spot', shadow = {size = 4097}}", "size");
        expectError("scene:light{type = 'directional', shadow = {extent = 4}}", "go together");
        expectError("scene:light{type = 'directional', shadow = {center = {0,0,0}}}", "go together");
        expectError("scene:light{type = 'spot', shadow = {center = {0,0,0}, extent = 4}}", "directional");
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.maxShadowLights = 1;
        const ProceduralScene over = run("for i = 1, 3 do scene:light{type = 'spot', shadow = i ~= 2} end", b);
        QVERIFY2(over.ok(), qPrintable(errorsOf(over)));
        QCOMPARE(over.lights.size(), size_t(3));
        QVERIFY(over.lights[0].shadow.enabled && !over.lights[1].shadow.enabled && !over.lights[2].shadow.enabled);
        QCOMPARE(over.log.size(), size_t(1));
        QVERIFY(QString::fromStdString(over.log[0]).startsWith("warning: 2 lights ask for shadows"));
        QVERIFY(s.log.empty());
    }

    void packageModels()
    {
        const auto assets = testAssets();
        const ProceduralScene s = runAssets(R"(
            local parts = geo.model("ship.glb")
            assert(parts[2] and not parts[3])
            local p, q = parts[1], parts[2]
            assert(p.baseColor[2] == 0.25 and p.metallic == 0.25 and p.roughness == 0.75 and p.emissive[3] == 3)
            assert(p.alpha == "mask" and p.alphaCutoff == 0.25 and p.doubleSided and q.alpha == "blend")
            assert(p.textures.baseColor:find("^ship%.glb.0$") and p.textures.normal == nil and next(q.textures) == nil)
            assert(p.textures.metallicRoughness == nil and p.textures.occlusion == nil and p.textures.emissive == nil)
            assert(p.mesh:count() == 24)
            scene:add(p.mesh, "a", {base = p.textures.baseColor, color = p.baseColor})
        )", assets);
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QCOMPARE(s.meshes[0].mesh.get(), assets->models.at("ship.glb")[0].mesh.get());
        QCOMPARE(s.meshes[0].uniforms.at("color").size(), size_t(4));

        expectError("geo.model('boat.glb')", "available: ship.glb");
        const ProceduralScene none = run("geo.model('ship.glb')");
        QVERIFY(!none.ok() && errorsOf(none).contains("available: none"));
    }

    void packageModelsGoIntoThePbrMaterial()
    {
        auto assets = std::make_shared<ProceduralAssetSet>(*testAssets());
        ProceduralModelPart &hull = assets->models["ship.glb"][0];
        assets->textures = {"ship.glb#0", "ship.glb#1", "ship.glb#2", "ship.glb#3"};
        hull.metallicRoughnessTexture = "ship.glb#1";
        hull.normalTexture = "ship.glb#2";
        hull.emissiveTexture = "ship.glb#3";
        const ProceduralScene s = runAssets(R"(
            for _, part in ipairs(geo.model("ship.glb")) do
                scene:add(part.mesh, "drift.pbr", {
                    baseColor = part.baseColor, metallic = part.metallic, roughness = part.roughness, emissive = part.emissive,
                    baseColorTexture = part.textures.baseColor, metallicRoughnessTexture = part.textures.metallicRoughness,
                    normalTexture = part.textures.normal, emissiveTexture = part.textures.emissive,
                }, {cull = part.doubleSided and "none" or "back"})
            end
        )", assets);
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        const std::map<std::string, std::string> all{{"baseColorTexture", "ship.glb#0"}, {"metallicRoughnessTexture", "ship.glb#1"},
                                                     {"normalTexture", "ship.glb#2"}, {"emissiveTexture", "ship.glb#3"}};
        QVERIFY(s.meshes[0].textures == all);
        QCOMPARE(s.meshes[0].uniforms.at("emissive"), (std::vector<float>{1.f, 2.f, 3.f}));
        QVERIFY(s.meshes[1].textures.empty());
    }

    void meshesAreCopyOnWrite()
    {
        const auto assets = testAssets();
        const std::shared_ptr<const ProceduralMesh> part = assets->models.at("ship.glb")[0].mesh;
        const std::vector<float> original = part->position;
        const ProceduralScene s = runAssets(R"(
            local a = geo.model("ship.glb")[1].mesh
            a:transform(mat.translate(100, 0, 0))
            assert(a:bounds().x == 95 and geo.model("ship.glb")[1].mesh:bounds().x == -5)
            for _, change in ipairs{
                function(m) m:set("position", m:get("position"):add(1)) end,
                function(m) m:displace(0.3, 2) end,
                function(m) m:recomputeNormals() end,
                function(m) m:instances(buf.from({mat.translate(1, 2, 3)})) end,
            } do
                change(geo.model("ship.glb")[1].mesh)
            end

            local base = geo.box(2, 2, 2)
            local copy = base:copy()
            scene:add(base, "base")
            scene:add(copy, "copy")
            copy:transform(mat.translate(10, 0, 0))
            assert(base:bounds().x == -1 and copy:bounds().x == 9)
            scene:add(copy, "moved")
            base:transform(mat.translate(20, 0, 0))
            assert(copy:bounds().x == 9 and base:bounds().x == 19)
            copy:transform(mat.translate(1, 0, 0))
            scene:add(base, "last")
        )", assets);
        QVERIFY2(s.ok(), qPrintable(errorsOf(s)));
        QCOMPARE(part->position, original);
        QVERIFY(part->instances.empty());
        const auto minX = [&](size_t i) {
            std::array<float, 3> mn, mx;
            s.meshes[i].mesh->bounds(mn, mx);
            return mn[0];
        };
        QCOMPARE(s.meshes[0].mesh.get(), s.meshes[1].mesh.get());
        QCOMPARE(minX(0), -1.f);
        QCOMPARE(minX(2), 9.f);
        QCOMPARE(minX(3), 19.f);
    }

    void clonesAreChargedToTheBudgets()
    {
        ProceduralBudgets b = ProceduralBudgets::forPlatform();
        b.maxWork = 40; // one 24-vertex pass over a box fits, a clone plus the transform does not
        expectError("geo.model('ship.glb')[1].mesh:transform(mat.identity())", "work budget", b);
        QVERIFY(runAssets("for i = 1, 100 do local m = geo.model('ship.glb')[1].mesh:copy() end", testAssets(), b).ok());

        b = ProceduralBudgets::forPlatform();
        b.maxVertices = 20;
        expectError("geo.model('ship.glb')[1].mesh:transform(mat.identity())", "vertex budget", b);

        b = ProceduralBudgets::forPlatform();
        b.nativeMemoryBytes = 16 * 1024;
        // A box is under 1 KiB: copies share it, mutated copies each cost their own.
        const char *keep = "local keep = {} local box = geo.box(1,1,1) for i = 1, 60 do keep[i] = box:copy()";
        QVERIFY(run((std::string(keep) + " end").c_str(), b).ok());
        expectError(std::string(keep) + " keep[i]:transform(mat.identity()) end", "memory budget", b);
        // The charge outlives the userdata that made the mesh while a copy still holds it.
        expectError("local keep = {} for i = 1, 60 do keep[i] = geo.box(1,1,1):copy() "
                    "string.rep('x', 100000) end", "memory budget", b);
    }

    void cacheMemoisesHashesAndSharesMeshes()
    {
        const auto assets = testAssets();
        const ProceduralMesh &part = *assets->models.at("ship.glb")[0].mesh;
        ProceduralSceneCache cache;
        ProceduralEvalRequest r = request("local m = geo.model('ship.glb')[1].mesh scene:add(m, 'a') scene:add(m, 'b') "
                                          "scene:add(geo.box(time + 1, 1, 1), 'c')");
        r.assets = assets;
        const auto first = cache.evaluate(r);
        QVERIFY2(first->ok(), qPrintable(errorsOf(*first)));
        QCOMPARE(first->meshHashes[0], proceduralMeshHash(part));
        QCOMPARE(part.hashMemo.value.load(), proceduralMeshHash(part));
        for (size_t i = 0; i < first->meshes.size(); ++i)
            QCOMPARE(first->meshHashes[i], proceduralMeshHash(*first->meshes[i].mesh));
        QCOMPARE(ProceduralMesh(part).hashMemo.value.load(), std::uint64_t(0));

        // The model part is drawn twice and held once.
        const ProceduralMesh *moving = first->meshes[2].mesh.get();
        QCOMPARE(cache.stats().bytes, proceduralSceneBytes(*first) + part.byteSize() + moving->byteSize());
        const size_t one = cache.stats().bytes;
        r.time = 1.0;
        QCOMPARE(cache.evaluate(r)->meshHashes[0], first->meshHashes[0]);
        QVERIFY(cache.stats().bytes < 2 * one - part.byteSize() / 2);
        cache.setMaxBytes(0);
        QCOMPARE(cache.stats().bytes, size_t(0));
    }

    // Motion blur evaluates up to 17 scenes a frame, which only fit the cache if what stands still is
    // held once.
    void cacheHoldsAnUnchangedMeshOnce()
    {
        const char *script = "scene:add(geo.grid(100, 100, 40, 40), 'a') scene:add(geo.box(time + 1, 1, 1), 'b')";
        ProceduralSceneCache cache;
        const auto first = cache.evaluate(request(script, 0.0));
        QVERIFY2(first->ok(), qPrintable(errorsOf(*first)));
        const size_t still = first->meshes[0].mesh->byteSize();
        cache.setMaxBytes(3 * still);
        std::vector<ProceduralSceneCache::ScenePtr> scenes;
        for (int i = 0; i < 17; ++i) {
            scenes.push_back(cache.evaluate(request(script, double(i))));
            QCOMPARE(scenes.back()->meshes[0].mesh.get(), first->meshes[0].mesh.get());
        }
        QVERIFY(scenes[1]->meshes[1].mesh.get() != scenes[2]->meshes[1].mesh.get());
        const size_t evaluations = cache.stats().evaluations;
        for (int i = 0; i < 17; ++i)
            QCOMPARE(cache.evaluate(request(script, double(i))).get(), scenes[size_t(i)].get());
        QCOMPARE(cache.stats().evaluations, evaluations);
        cache.setMaxBytes(0);
        QCOMPARE(cache.stats().bytes, size_t(0));
    }

    void everyFeatureIsDeterministic()
    {
        const auto assets = testAssets();
        const ProceduralScene a = runAssets(kEverything, assets), b = runAssets(kEverything, assets);
        QVERIFY2(a.ok(), qPrintable(errorsOf(a)));
        QCOMPARE(a.meshes.size(), size_t(4));
        QCOMPARE(b.meshes.size(), a.meshes.size());
        for (size_t i = 0; i < a.meshes.size(); ++i) {
            const ProceduralMeshEntry &x = a.meshes[i], &y = b.meshes[i];
            QCOMPARE(proceduralMeshHash(*x.mesh), proceduralMeshHash(*y.mesh));
            QCOMPARE(x.shader, y.shader);
            QVERIFY(x.uniforms == y.uniforms && x.textures == y.textures);
            QCOMPARE(x.state.passes, y.state.passes);
            QVERIFY(x.state.blend == y.state.blend && x.state.cull == y.state.cull);
        }
        QCOMPARE(a.targets.size(), size_t(1));
        QCOMPARE(a.passes.size(), size_t(2));
        QCOMPARE(a.passes[1].camera.normal, b.passes[1].camera.normal);
        QCOMPARE(a.lights[0].shadow.center, b.lights[0].shadow.center);
        QCOMPARE(a.output.exposure, 1.5f);
    }

    void noiseRanges()
    {
        for (int i = 0; i < 200; ++i) {
            const float x = float(i) * 0.37f, y = float(i) * 0.11f, z = float(i) * 0.23f;
            QVERIFY(std::abs(proceduralPerlin(x, y, z)) <= 1.01f);
            QVERIFY(std::abs(proceduralSimplex(x, y, z)) <= 1.05f);
            QVERIFY(std::abs(proceduralFbm(x, y, z, 4, 2.f, 0.5f)) <= 1.01f);
        }
        QCOMPARE(proceduralPerlin(1.f, 2.f, 3.f), 0.f); // lattice points are zero
    }
};

QTEST_APPLESS_MAIN(TstProcedural)
#include "tst_procedural.moc"
