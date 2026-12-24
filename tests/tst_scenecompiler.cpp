#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneOps.h"
#include "app/scenegraph/SceneRegistry.h"
#include "engine/procedural/ProceduralEvaluator.h"
#include "engine/procedural/ProceduralMesh.h"

#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QtTest>

#include <algorithm>
#include <clocale>
#include <cmath>

using namespace drift::scenegraph;
using drift::ProceduralAssetSet;
using drift::ProceduralBudgets;
using drift::ProceduralEvaluator;
using drift::ProceduralMesh;
using drift::ProceduralParam;
using drift::ProceduralParams;
using drift::ProceduralScene;
using Kind = SceneOp::Kind;

namespace {

const QString kRoot = QStringLiteral(DRIFT_TEST_DATA_DIR "/scenegraph");

QString s(const char *text)
{
    return QString::fromUtf8(text);
}

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// Compares line by line, so that a failure shows the line. DRIFT_UPDATE_GOLDENS=1 writes the file.
QString compareGolden(const QString &name, const QByteArray &actual)
{
    const QString path = kRoot + QLatin1Char('/') + name;
    if (qEnvironmentVariableIsSet("DRIFT_UPDATE_GOLDENS")) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(actual) != actual.size())
            return QStringLiteral("cannot write ") + path;
        return {};
    }
    const QByteArray expected = readFile(path);
    if (expected == actual)
        return {};
    const QList<QByteArray> a = expected.split('\n'), b = actual.split('\n');
    for (qsizetype i = 0; i < std::max(a.size(), b.size()); ++i)
        if (a.value(i) != b.value(i))
            return QStringLiteral("%1:%2\n  expected: %3\n  actual:   %4").arg(name).arg(i + 1).arg(s(a.value(i).constData()), s(b.value(i).constData()));
    return QStringLiteral("%1 differs").arg(name);
}

SceneOp add(const QString &type, const QString &node, const QVariantMap &inputs = {}, const QVariantMap &options = {})
{
    SceneOp op;
    op.kind = Kind::Add;
    op.type = type;
    op.node = node;
    op.inputs = inputs;
    op.options = options;
    return op;
}

SceneOp wire(const QString &from, const QString &to)
{
    SceneOp op;
    op.kind = Kind::Connect;
    op.from = from;
    op.to = to;
    return op;
}

SceneOp expose(const QString &input, const QString &key = {})
{
    SceneOp op;
    op.kind = Kind::Expose;
    op.input = input;
    op.key = key;
    return op;
}

SceneDoc must(const SceneDoc &doc, const QList<SceneOp> &ops)
{
    const EditResult r = applyOps(doc, ops);
    if (!r.ok())
        qFatal("%s", qPrintable(r.code + QStringLiteral(": ") + r.message));
    return r.doc;
}

QVariantMap socket(const char *id, SocketType type)
{
    return {{s("id"), s(id)}, {s("type"), socketTypeName(type)}};
}

QVariantMap script(const QVariantList &inputs, const QVariantList &outputs, const QString &code)
{
    return {{s("inputs"), inputs}, {s("outputs"), outputs}, {s("code"), code}};
}

CompileResult mustCompile(const SceneDoc &doc, const AssetNames &assets = {})
{
    const CompileResult r = compile(doc, assets);
    for (const NodeError &e : r.errors)
        qFatal("%s.%s: %s", qPrintable(e.node), qPrintable(e.input), qPrintable(e.message));
    return r;
}

// --- evaluation ---------------------------------------------------------------------------------------

ProceduralScene evaluate(const QByteArray &lua, const ProceduralParams &params = {}, double time = 1.5,
                         const std::shared_ptr<const ProceduralAssetSet> &assets = nullptr)
{
    ProceduralBudgets budgets = ProceduralBudgets::forPlatform(true);
    budgets.deadlineMs = 30000;
    return ProceduralEvaluator::evaluate(lua.toStdString(), params, time, {}, {}, budgets, 0, 0, assets, std::vector<std::string>());
}

// The same on a device that draws only so many clones.
ProceduralScene evaluateWithin(std::size_t instances, const QByteArray &lua)
{
    ProceduralBudgets budgets = ProceduralBudgets::forPlatform(true);
    budgets.deadlineMs = 30000;
    budgets.maxInstances = instances;
    return ProceduralEvaluator::evaluate(lua.toStdString(), {}, 1.5, {}, {}, budgets, 0, 0, nullptr, std::vector<std::string>());
}

ProceduralParams defaultsOf(const CompileResult &r)
{
    ProceduralParams out;
    for (const QJsonValue &v : r.parameters) {
        const QJsonObject p = v.toObject();
        const QJsonValue def = p.value(s("defaultValue"));
        ProceduralParam &param = out[p.value(s("identifier")).toString().toStdString()];
        if (def.isBool()) {
            param = ProceduralParam::fromBool(def.toBool());
        } else if (def.isString()) {
            const uint rgb = def.toString().sliced(1).toUInt(nullptr, 16);
            param = ProceduralParam::fromVector({((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0});
        } else {
            param = ProceduralParam::fromNumber(def.toDouble());
        }
    }
    return out;
}

QString errorOf(const ProceduralScene &scene)
{
    return scene.ok() ? QString() : QString::fromStdString(scene.errors.front());
}

std::shared_ptr<const ProceduralMesh> triangle()
{
    auto mesh = std::make_shared<ProceduralMesh>();
    mesh->position = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    mesh->normal = {0, 0, -1, 0, 0, -1, 0, 0, -1};
    mesh->uv = {0, 0, 1, 0, 0, 1};
    mesh->indices = {0, 1, 2};
    return mesh;
}

// ship.glb has two parts: a plain one, and a see-through, double-sided one.
std::shared_ptr<const ProceduralAssetSet> shipAssets(bool textured)
{
    auto assets = std::make_shared<ProceduralAssetSet>();
    drift::ProceduralModelPart hull;
    hull.mesh = triangle();
    hull.baseColor = {0.5f, 0.25f, 0.125f, 1.f};
    hull.roughness = 0.75f;
    if (textured) {
        hull.baseColorTexture = "ship.glb#0";
        hull.normalTexture = "ship.glb#1";
        hull.metallicRoughnessTexture = "ship.glb#2";
        hull.emissiveTexture = "ship.glb#3";
    }
    drift::ProceduralModelPart window = hull;
    window.alpha = drift::ProceduralModelPart::Alpha::Blend;
    window.doubleSided = true;
    assets->models["ship.glb"] = {hull, window};
    assets->textures = {"ship.glb#0", "ship.glb#1", "ship.glb#2", "ship.glb#3", "ball.png"};
    // The mesh of a Text node "n".
    for (const char *role : {"front", "side", "bevel"}) {
        drift::ProceduralModelPart face;
        face.mesh = triangle();
        face.role = role;
        assets->texts["n"].push_back(face);
    }
    return assets;
}

const AssetNames kAssets{{QStringLiteral("ship.glb")}, {QStringLiteral("ball.png")}};

// --- one scene per node type ----------------------------------------------------------------------------

// How a value of each type gets to the Output, so that the node is not left out. With `probe`, geometry
// goes to a Script that counts it and turns the count into a light, which needs nothing of scene:add.
QList<SceneOp> sink(const QString &from, SocketType type, int index, bool probe)
{
    const QString n = QStringLiteral("z%1").arg(index);
    const auto into = [&](const char *nodeType, const char *input, const char *output, const QString &to) {
        return QList<SceneOp>{add(s(nodeType), n), wire(from, n + QLatin1Char('.') + s(input)), wire(n + QLatin1Char('.') + s(output), to)};
    };
    const auto probeOf = [&](const char *code) {
        const QVariantMap options = script({socket("x", type)}, {socket("light", SocketType::Light)}, s(code));
        return QList<SceneOp>{add(s("script"), n, {}, options), wire(from, n + s(".x")), wire(n + s(".light"), s("out.light"))};
    };
    switch (type) {
    case SocketType::Geometry:
        if (!probe)
            return {wire(from, s("out.geometry"))};
        return probeOf("local count = 0\nfor _, a in ipairs(x) do\n  count = count + a.mesh:count()\nend\nreturn {intensity = count}");
    case SocketType::Points: return probe ? probeOf("return {intensity = #x}") : into("points_show", "points", "geometry", s("out.geometry"));
    case SocketType::Material:
        if (probe)
            return probeOf("return {intensity = #x.name}");
        return into("set_material", "material", "geometry", s("out.geometry")) + QList<SceneOp>{add(s("box"), n + s("b")), wire(n + s("b.geometry"), n + s(".geometry"))};
    case SocketType::Light: return {wire(from, s("out.light"))};
    case SocketType::Environment: return {wire(from, s("out.environment"))};
    case SocketType::Camera: return {wire(from, s("out.camera"))};
    case SocketType::Number: return into("light_point", "intensity", "light", s("out.light"));
    case SocketType::Vec3: return into("light_point", "position", "light", s("out.light"));
    case SocketType::Color: return into("light_point", "color", "light", s("out.light"));
    case SocketType::Bool: return into("light_directional", "shadow", "light", s("out.light"));
    case SocketType::Clones: {
        QList<SceneOp> ops{add(s("cloner"), n + s("c")), add(s("box"), n + s("b")), wire(n + s("b.geometry"), n + s("c.geometry")), wire(from, n + s("c.clones"))};
        if (!probe)
            return ops + QList<SceneOp>{wire(n + s("c.geometry"), s("out.geometry"))};
        const QVariantMap options = script({socket("x", SocketType::Geometry)}, {socket("light", SocketType::Light)}, s("return {intensity = #x[1].clones}"));
        return ops + QList<SceneOp>{add(s("script"), n, {}, options), wire(n + s("c.geometry"), n + s(".x")), wire(n + s(".light"), s("out.light"))};
    }
    case SocketType::Field:
        return QList<SceneOp>{add(s("clone_grid"), n + s("g")), add(s("fx_plain"), n + s("e"), {{s("position"), QVariantList{0.0, 50.0, 0.0}}}),
                              wire(n + s("g.clones"), n + s("e.clones")), wire(from, n + s("e.field"))}
               + sink(n + s("e.clones"), SocketType::Clones, index, probe);
    }
    return {};
}

// Something to connect to an input of each type.
QList<SceneOp> source(const QString &to, SocketType type, int index)
{
    const QString n = QStringLiteral("a%1").arg(index);
    const auto from = [&](const char *nodeType, const char *output, const QVariantMap &inputs = {}) {
        return QList<SceneOp>{add(s(nodeType), n, inputs), wire(n + QLatin1Char('.') + s(output), to)};
    };
    switch (type) {
    case SocketType::Geometry: // with a matrix that is still to be applied
        return QList<SceneOp>{add(s("box"), n + s("b")), add(s("transform"), n, {{s("translate"), QVariantList{10.0, 0.0, 0.0}}}),
                              wire(n + s("b.geometry"), n + s(".geometry")), wire(n + s(".geometry"), to)};
    case SocketType::Points: return from("point_grid", "points");
    case SocketType::Material: return from("unlit", "material");
    case SocketType::Light: return from("light_spot", "light");
    case SocketType::Environment: return from("environment", "environment");
    case SocketType::Camera: return from("camera", "camera");
    case SocketType::Number: return from("number", "value", {{s("value"), 2.4}});
    case SocketType::Vec3: return from("vector", "vector", {{s("y"), 1.0}});
    case SocketType::Color: return from("color", "color", {{s("color"), s("#ff8000")}});
    case SocketType::Bool: {
        const QVariantMap options = script({}, {socket("on", SocketType::Bool)}, s("return time > 1"));
        return {add(s("script"), n, {}, options), wire(n + s(".on"), to)};
    }
    case SocketType::Clones: return from("clone_linear", "clones");
    case SocketType::Field: return from("field_linear", "field");
    }
    return {};
}

QVariantMap optionsFor(const QString &type)
{
    if (type == s("model"))
        return {{s("file"), s("ship.glb")}};
    if (type == s("matcap"))
        return {{s("image"), s("ball.png")}};
    if (type == s("script")) {
        return script({socket("shape", SocketType::Geometry), socket("where", SocketType::Points), socket("paint", SocketType::Material),
                       socket("amount", SocketType::Number), socket("offset", SocketType::Vec3), socket("tint", SocketType::Color),
                       socket("on", SocketType::Bool)},
                      {socket("result", SocketType::Geometry), socket("size", SocketType::Number)},
                      s("for _, a in ipairs(shape) do\n  a.mesh:displace(1 / 40, amount)\nend\nreturn shape, amount"));
    }
    return {};
}

enum class Mode { Defaults, Wired, Exposed };

// Node "n" of this type, with nothing set, with every input connected, or with every value exposed.
SceneDoc sceneFor(const QString &type, Mode mode, bool probe)
{
    QList<SceneOp> ops;
    SceneNode node;
    node.type = type;
    node.options = optionsFor(type);
    const bool output = type == s("output");
    const QString id = output ? s("out") : s("n");
    if (!output)
        ops.append(add(type, id, {}, node.options));
    int index = 0;
    for (const SocketDef &in : nodeInputs(node)) {
        const bool valued = in.def.isValid();
        if (mode == Mode::Defaults && !in.required)
            continue;
        if (output && probe && in.type == SocketType::Geometry)
            continue;
        if (valued && mode == Mode::Exposed)
            ops.append(expose(id + QLatin1Char('.') + in.id));
        else
            ops += source(id + QLatin1Char('.') + in.id, in.type, ++index);
    }
    for (const SocketDef &out : nodeOutputs(node))
        ops += sink(id + QLatin1Char('.') + out.id, out.type, ++index, probe);
    return ops.isEmpty() ? emptyScene() : must(emptyScene(), ops);
}

const CompileResult::Range *rangeOf(const CompileResult &r, const QString &node)
{
    const auto it = std::find_if(r.lines.begin(), r.lines.end(), [&](const CompileResult::Range &x) { return x.node == node; });
    return it == r.lines.end() ? nullptr : &*it;
}

QByteArray lineOf(const QByteArray &lua, int line)
{
    return lua.split('\n').value(line - 1);
}

QStringList codesOf(const QList<NodeError> &errors)
{
    QStringList out;
    for (const NodeError &e : errors)
        out.append(e.node + QLatin1Char(':') + e.input + QLatin1Char(':') + e.code);
    return out;
}

// What a Script prints about the values it gets.
QStringList logOf(const ProceduralScene &scene)
{
    QStringList out;
    for (const std::string &line : scene.log)
        out.append(QString::fromStdString(line));
    return out;
}

QList<SceneOp> printer(const QString &from, SocketType type, const char *code, const char *id = "p")
{
    const QVariantMap options = script({socket("x", type)}, {socket("light", SocketType::Light)}, s(code) + s("\nreturn {}"));
    return {add(s("script"), s(id), {}, options), wire(from, s(id) + s(".x")), wire(s(id) + s(".light"), s("out.light"))};
}

constexpr const char *kPrintPositions = "for _, a in ipairs(x) do\n"
                                        "  local p = a.mesh:get('position')\n"
                                        "  for i = 1, #p do\n"
                                        "    print(string.format('%.2f %.2f %.2f', p[i][1] + 0.001, p[i][2] + 0.001, p[i][3] + 0.001))\n"
                                        "  end\n"
                                        "end";

} // namespace

class TestSceneCompiler : public QObject
{
    Q_OBJECT

private slots:
    void example();
    void exampleEvaluates();
    void sameBytesForAnyOrder();
    void sameBytesInAnyLocale();
    void onlyWhatReachesTheOutput();
    void nodeGoldens_data();
    void nodeGoldens();
    void variants();
    void outputBloom();
    void texts();
    void everyNodeEvaluates_data();
    void everyNodeEvaluates();
    void everyNodeDraws_data();
    void everyNodeDraws();

    void halfWired();
    void emptyGeometryEvaluates();
    void errors_data();
    void errors();
    void manifest();
    void unreachableStaysInTheManifest();
    void hostileStrings();
    void limitOnTheScript();
    void noLimitOnLocals();

    void scriptSyntax_data();
    void scriptSyntax();
    void scriptLines();
    void scriptOutputs_data();
    void scriptOutputs();
    void scriptCannotReachOtherNodes();

    void math_data();
    void math();
    void remapAndNoise();
    void wiredValuesAreClamped();
    void transformOrder();
    void fanOut();
    void displaceKeepsTheOriginal();
    void pointsFromSeveralParts();
    void clonerInACloner();
    void movedGroup();
    void effectorsTurnAsTransforms();
    void meshNodesOnClones();
    void cloneColors();
    void fieldOnAnEffector();
    void combinedFields();
    void countsAreClamped();
    void tooManyClones();
    void noPointsNoClones();
    void layoutsFromGeometry();
    void scriptsWithClones();
    void scriptClonesErrors_data();
    void scriptClonesErrors();
    void seedsDiffer();
    void deformersMeasureAllParts();
    void lightsAndCamera();
    void models_data();
    void models();
    void traces();

    void locatesErrors_data();
    void locatesErrors();
    void locatesRealErrors();
    void locatesRealBudgetErrors();

    void compileTime_data();
    void compileTime();
    void largeGraphEvaluates();
    void largeGraphDraws();
};

// The design's section 4.6. example.lua is copied from there.
void TestSceneCompiler::example()
{
    const ParseResult parsed = parseScene(readFile(kRoot + s("/example.json")));
    QVERIFY2(parsed.ok(), qPrintable(parsed.message));
    const CompileResult r = compile(parsed.doc, {});
    QVERIFY(r.ok());
    QVERIFY(r.warnings.isEmpty());
    const QString difference = compareGolden(s("example.lua"), r.lua);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));

    QCOMPARE(r.lines.size(), 19);
    int before = 0;
    for (const CompileResult::Range &range : r.lines) {
        QVERIFY(range.first > before && range.last > range.first);
        before = range.last;
        const QByteArray comment = lineOf(r.lua, range.first);
        QVERIFY2(comment.startsWith("-- ") && comment.endsWith('[' + range.node.toUtf8() + ']'), comment.constData());
        QVERIFY(lineOf(r.lua, range.last + 1).isEmpty());
    }
    QCOMPARE(QJsonDocument(r.parameters).toJson(QJsonDocument::Compact),
             QByteArray(R"([{"defaultValue":0.22,"displayName":"Roughness","identifier":"roughness","maxValue":1,"minValue":0,"step":0.01,"type":"float"},)"
                        R"({"defaultValue":"#4fa3ff","displayName":"Cage color","identifier":"cage_color","type":"color"},)"
                        R"({"defaultValue":40,"displayName":"Speed","identifier":"speed","maxValue":360,"minValue":0,"step":1,"type":"float"}])"));
}

void TestSceneCompiler::exampleEvaluates()
{
    const CompileResult r = compile(parseScene(readFile(kRoot + s("/example.json"))).doc, {});
    const ProceduralScene scene = evaluate(r.lua, defaultsOf(r));
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(scene.meshes.size(), std::size_t(3));
    // See-through last, whatever the order of the wires.
    QCOMPARE(scene.meshes[2].shader, std::string("drift.wireframe"));
    QVERIFY(scene.output.linear);
    QCOMPARE(scene.lights.size(), std::size_t(1));
}

void TestSceneCompiler::sameBytesForAnyOrder()
{
    SceneDoc doc = parseScene(readFile(kRoot + s("/example.json"))).doc;
    const CompileResult first = compile(doc, {});
    quint32 state = 7;
    const auto shuffle = [&](auto &list) {
        for (qsizetype i = list.size() - 1; i > 0; --i) {
            state = state * 1664525u + 1013904223u;
            std::swap(list[i], list[qsizetype((state >> 8) % quint32(i + 1))]);
        }
    };
    const QList<SceneLink> links = doc.links;
    for (int round = 0; round < 20; ++round) {
        shuffle(doc.nodes);
        // Links too, except that those into the Output's geometry keep their order.
        doc.links = links;
        shuffle(doc.links);
        const auto isList = [](const SceneLink &l) { return l.to() == s("out.geometry"); };
        doc.links.removeIf(isList);
        for (const SceneLink &l : links)
            if (isList(l))
                doc.links.append(l);
        const CompileResult again = compile(doc, {});
        QCOMPARE(again.lua, first.lua);
        QCOMPARE(again.parameters, first.parameters);
    }
}

void TestSceneCompiler::sameBytesInAnyLocale()
{
    const QByteArray json = readFile(kRoot + s("/example.json"));
    const CompileResult plain = compile(parseScene(json).doc, {});
    const QByteArray before(std::setlocale(LC_ALL, nullptr));
    const QLocale beforeQt;
    bool comma = false;
    for (const char *name : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "en_DK.UTF-8", "de-DE"})
        comma = comma || (std::setlocale(LC_ALL, name) && *std::localeconv()->decimal_point == ',');
    QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
    const ParseResult parsed = parseScene(json);
    const CompileResult german = compile(parsed.doc, {});
    const QByteArray written = writeScene(parsed.doc);
    std::setlocale(LC_ALL, before.constData());
    QLocale::setDefault(beforeQt);

    QCOMPARE(german.lua, plain.lua);
    QCOMPARE(german.parameters, plain.parameters);
    QCOMPARE(written, json);
    if (!comma)
        QSKIP("Checked with a German QLocale only: this machine has no C locale with a decimal comma");
}

void TestSceneCompiler::onlyWhatReachesTheOutput()
{
    const SceneDoc doc = must(emptyScene(), {add(s("box"), s("a")), add(s("box"), s("b")), add(s("transform"), s("t")), wire(s("a.geometry"), s("out.geometry")),
                                             wire(s("a.geometry"), s("t.geometry"))});
    SceneDoc broken = doc;
    SceneNode unknown;
    unknown.id = s("future");
    unknown.type = s("teapot");
    broken.nodes.append(unknown);
    const CompileResult r = mustCompile(broken);
    QCOMPARE(r.lines.size(), 2);
    QVERIFY(!r.lua.contains("v.b ") && !r.lua.contains("v.t ") && !r.lua.contains("local function each"));
    QVERIFY(r.warnings.isEmpty());

    const CompileResult empty = mustCompile(emptyScene());
    QCOMPARE(empty.lua, QByteArray("-- Generated by Drift from scene.json. After an edit here, the node graph asks before it replaces this file.\n"
                                   "local v = {}\n\n-- Output [out]\nscene:output{linear = true, tonemap = \"aces\", exposure = 1}\n"));
    const ProceduralScene scene = evaluate(empty.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
}

void TestSceneCompiler::nodeGoldens_data()
{
    QTest::addColumn<QString>("type");
    for (const NodeDef &def : allNodeDefs())
        QTest::newRow(qPrintable(def.type)) << def.type;
}

void TestSceneCompiler::nodeGoldens()
{
    QFETCH(QString, type);
    QByteArray text;
    const std::pair<Mode, const char *> modes[] = {{Mode::Defaults, "defaults"}, {Mode::Wired, "every input connected"}, {Mode::Exposed, "every value exposed"}};
    for (const auto &[mode, name] : modes) {
        const SceneDoc doc = sceneFor(type, mode, false);
        const ParseResult again = parseScene(writeScene(doc));
        QVERIFY2(again.ok(), qPrintable(again.message));
        QCOMPARE(again.doc, doc);
        const CompileResult r = mustCompile(doc, kAssets);
        text += "---- " + QByteArray(name) + " ----\n" + r.lua;
    }
    const QString difference = compareGolden(QStringLiteral("nodes/%1.lua").arg(type), text);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

// The options, and values of exposed vectors, that the goldens per node do not show.
void TestSceneCompiler::variants()
{
    const auto line = [](const QString &type, const QVariantMap &inputs, const QVariantMap &options, const QList<SceneOp> &more = {}) {
        SceneNode n;
        n.type = type;
        QList<SceneOp> ops{add(type, s("n"), inputs, options)};
        for (const SocketDef &in : nodeInputs(n))
            if (in.required)
                ops += source(s("n.") + in.id, in.type, 1);
        ops += more;
        for (const SocketDef &out : nodeDef(type)->outputs)
            ops += sink(s("n.") + out.id, out.type, 9, false);
        const CompileResult r = mustCompile(must(emptyScene(), ops), kAssets);
        const CompileResult::Range *range = rangeOf(r, s("n"));
        return QString::fromUtf8(r.lua.split('\n').mid(range->first, range->last - range->first).join('\n'));
    };
    const auto preset = [](const char *name) { return QVariantMap{{s("preset"), s(name)}}; };

    QCOMPARE(line(s("pbr"), {}, preset("drift.gold")), s("v.n = {name = \"drift.gold\", uniforms = {}}"));
    QCOMPARE(line(s("pbr"), {}, preset("drift.glass")), s("v.n = {name = \"drift.glass\", clear = true, uniforms = {}}"));
    QCOMPARE(line(s("pbr"), {{s("opacity"), 1.0}}, preset("drift.glass")), s("v.n = {name = \"drift.glass\", uniforms = {opacity = 1}}"));
    QCOMPARE(line(s("pbr"), {{s("emission"), 3.2}}, preset("drift.neon")), s("v.n = {name = \"drift.neon\", uniforms = {emissive = {3.2, 0.2008, 1.4055}}}"));
    QCOMPARE(line(s("pbr"), {{s("emission"), 5.0}}, {}), s("v.n = {name = \"drift.pbr\", uniforms = {emissive = {0, 0, 0}}}"));
    QCOMPARE(line(s("pbr"), {{s("emissive"), s("#ff0000")}}, {}, {expose(s("n.emission"), s("glow"))}),
             s("v.n = {name = \"drift.pbr\", uniforms = {emissive = scaled({1, 0, 0}, params.glow)}}"));
    QCOMPARE(line(s("wireframe"), {{s("fill"), s("#000000")}, {s("fill_opacity"), 0.5}}, {}),
             s("v.n = {name = \"drift.wireframe\", clear = true, uniforms = {fill = faded({0, 0, 0}, 0.5)}}"));
    QCOMPARE(line(s("matcap"), {}, {}), s("v.n = {name = \"drift.matcap\", uniforms = {}}"));
    QCOMPARE(line(s("text"), {}, {}, {add(s("toon"), s("m")), wire(s("m.material"), s("n.bevel_material"))}),
             s("v.n = text_parts(\"n\", nil, nil, v.m)"));
    QCOMPARE(line(s("text"), {}, {{s("text"), s(" \n ")}}), s("v.n = {}"));

    QCOMPARE(line(s("displace"), {{s("octaves"), 5}}, {{s("kind"), s("simplex")}}).split(QLatin1Char('\n')).value(2),
             s("  a.mesh:displace({freq = 1 / 100, offset = {0, 0, 0}, kind = \"simplex\"}, 20)"));
    QCOMPARE(line(s("box"), {{s("segments"), QVariantList{2.0, 0.0, 3.4}}}, {}), s("v.n = part(\"n\", geo.box(240, 240, 240, 2, 1, 3))"));
    QCOMPARE(line(s("box"), {}, {}, {expose(s("n.segments.y"), s("cuts"))}), s("v.n = part(\"n\", geo.box(240, 240, 240, cells({1, params.cuts, 1})))"));
    QCOMPARE(line(s("fx_noise"), {{s("octaves"), 5}}, {{s("kind"), s("simplex")}}),
             s("v.n = clones_moved(clone.noise, v.a1, {position = {0, 0, 0}, rotation = {0, 0, 0}, scale = {0, 0, 0}, freq = 1 / 100, offset = {0, 0, 0}, kind = \"simplex\"}, 1)"));
    QCOMPARE(line(s("clone_path"), {}, {{s("align"), false}, {s("closed"), true}, {s("loop"), true}}),
             s("v.n = clones_path(v.a1, clones_count(\"n\", 20), {offset = 0, align = false, closed = true, loop = true})"));
    QCOMPARE(line(s("noise"), {}, {{s("kind"), s("simplex")}}), s("v.n = sampled(noise.simplex, {0, 0, 0}, 1) * 1"));
    QCOMPARE(line(s("remap"), {}, {{s("clamp"), false}}), s("v.n = remap(0.0, 0.0, 1.0, 0.0, 1.0, false)"));
    QCOMPARE(line(s("set_material"), {}, {{s("only_unassigned"), true}}, {add(s("toon"), s("m")), wire(s("m.material"), s("n.material"))}),
             s("v.n = each(\"n\", v.a1, function(a)\n  a.material = a.material or v.m\n  return a\nend)"));
    QCOMPARE(line(s("light_directional"), {{s("shadow"), false}}, {{s("shadow_size"), 512.0}}),
             s("v.n = {type = \"directional\", dir = {0.5, 1, 0.6}, color = {1, 1, 1}, intensity = 1, shadow = false}"));
    QCOMPARE(line(s("environment"), {}, {{s("rig"), s("three-point")}}), s("v.n = {rig = \"three-point\", intensity = 1}"));
    QCOMPARE(line(s("transform"), {{s("translate"), QVariantList{1.0, 2.0, 3.5}}}, {}, {expose(s("n.translate.y"), s("rise")), expose(s("n.rotate"), s("turn"))}),
             s("v.n = each(\"n\", v.a1, function(a)\n  return move(a, placed({1, params.rise, 3.5}, {params.turn_x, params.turn_y, params.turn_z}, {1, 1, 1}))\nend)"));

    const CompileResult agx = mustCompile(must(emptyScene(), {[] {
        SceneOp op;
        op.kind = Kind::Set;
        op.node = s("out");
        op.options = {{s("tonemap"), s("agx")}};
        op.inputs = {{s("exposure"), 1.5}};
        op.title = s("Final");
        return op;
    }()}));
    QVERIFY(agx.lua.endsWith("-- Output \"Final\" [out]\nscene:output{linear = true, tonemap = \"agx\", exposure = 1.5}\n"));
}

// The Output node's bloom: nothing at all until it has an amount, so older graphs keep their main.lua.
void TestSceneCompiler::outputBloom()
{
    const auto output = [](const QVariantMap &inputs, const QList<SceneOp> &more = {}) {
        SceneOp op;
        op.kind = Kind::Set;
        op.node = s("out");
        op.inputs = inputs;
        return mustCompile(must(emptyScene(), QList<SceneOp>{op} + more));
    };
    const QByteArray plain = mustCompile(emptyScene()).lua;
    QVERIFY(!plain.contains("bloom"));
    QCOMPARE(output({{s("bloomThreshold"), 3.0}, {s("bloomRadius"), 0.2}}).lua, plain);

    const CompileResult on = output({{s("bloom"), 1.5}, {s("bloomRadius"), 0.2}});
    QVERIFY2(on.lua.endsWith("scene:output{linear = true, tonemap = \"aces\", exposure = 1, "
                             "bloom = {amount = 1.5, threshold = 1, radius = 0.2}}\n"),
             on.lua.constData());
    ProceduralScene scene = evaluate(on.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(scene.output.bloom.amount, 1.5f);
    QCOMPARE(scene.output.bloom.threshold, 1.f);
    QCOMPARE(scene.output.bloom.radius, 0.2f);

    // A wire may carry anything, so it is held to what scene:output takes.
    const CompileResult wired = output({}, {add(s("number"), s("n"), {{s("value"), 9.0}}), wire(s("n.value"), s("out.bloom")),
                                            wire(s("n.value"), s("out.bloomRadius")), wire(s("n.value"), s("out.bloomThreshold"))});
    scene = evaluate(wired.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(scene.output.bloom.amount, 4.f);
    QCOMPARE(scene.output.bloom.radius, 1.f);
    QCOMPARE(scene.output.bloom.threshold, 9.f);

    // Exposed, it is written even while its value is 0, so that keys can raise it.
    const CompileResult exposed = output({}, {expose(s("out.bloom"), s("glow"))});
    QVERIFY2(exposed.lua.contains("bloom = {amount = math.max(0, math.min(4, params.glow)), threshold = 1, radius = 0.5}"),
             exposed.lua.constData());
    scene = evaluate(exposed.lua, defaultsOf(exposed));
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(scene.output.bloom.amount, 0.f);
    QVERIFY(scene.output.hdr);
}

void TestSceneCompiler::texts()
{
    const QVariantMap options{{s("text"), s("Two\r\nlines \"here\"")}, {s("font"), s("Anton")}, {s("weight"), 400.0},
                              {s("italic"), true},   {s("size"), 120.0},    {s("align"), s("right")},
                              {s("depth"), 8.0},     {s("bevel"), 1.5},     {s("bevelSegments"), 2.0}};
    const SceneDoc doc = must(emptyScene(), {add(s("text"), s("title"), {}, options), add(s("text"), s("plain")),
                                             add(s("text"), s("unused")), add(s("text"), s("blank"), {}, {{s("text"), s("  ")}}),
                                             wire(s("title.geometry"), s("out.geometry")), wire(s("plain.geometry"), s("out.geometry")),
                                             wire(s("blank.geometry"), s("out.geometry"))});
    const CompileResult r = mustCompile(doc);
    QCOMPARE(r.texts.keys(), (QStringList{s("plain"), s("title")}));
    QCOMPARE(r.texts.value(s("title")).toObject(),
             (QJsonObject{{s("text"), s("Two\nlines \"here\"")}, {s("font"), s("Anton")}, {s("weight"), 400}, {s("italic"), true},
                          {s("size"), 120.0}, {s("align"), s("right")}, {s("depth"), 8.0}, {s("bevel"), 1.5}, {s("bevelSegments"), 2}}));
    QCOMPARE(r.texts.value(s("plain")).toObject(),
             (QJsonObject{{s("text"), s("Text")}, {s("font"), s("Inter")}, {s("weight"), 700}, {s("italic"), false},
                          {s("size"), 200.0}, {s("align"), s("center")}, {s("depth"), 40.0}, {s("bevel"), 4.0},
                          {s("bevelSegments"), 3}}));
    QCOMPARE(codesOf(r.warnings), QStringList{s("blank:text:unconnected")});
    // The words are in the manifest only.
    QVERIFY(!r.lua.contains("lines"));

    // A text the engine could not build is the node's error.
    auto assets = std::make_shared<ProceduralAssetSet>();
    assets->textErrors["plain"] = "text needs a build with Skia";
    const ProceduralScene scene = evaluate(r.lua, {}, 1.5, assets);
    QVERIFY(!scene.ok());
    const NodeError error = locateError(r, errorOf(scene));
    QCOMPARE(error.node, s("plain"));
    QVERIFY2(error.message.contains(s("geo.text: 'plain': text needs a build with Skia")), qPrintable(error.message));

    for (const auto &[option, value] : {std::pair<const char *, QVariant>{"text", s("a\u0007")}, {"text", QString(501, QLatin1Char('a'))},
                                        {"font", s("  ")}, {"size", 0.0}, {"size", 2001.0}, {"size", s("big")},
                                        {"depth", -1.0}, {"bevel", qInf()}, {"weight", 450.0}, {"bevelSegments", 9.0},
                                        {"align", s("justify")}}) {
        QVERIFY2(!applyOps(emptyScene(), {add(s("text"), s("t"), {}, {{s(option), value}})}).ok(), option);
    }

    QList<SceneOp> many;
    for (int i = 10; i < 27; ++i) {
        const QString id = QStringLiteral("t%1").arg(i);
        many << add(s("text"), id) << wire(id + s(".geometry"), s("out.geometry"));
    }
    const CompileResult over = compile(must(emptyScene(), many), {});
    QCOMPARE(codesOf(over.errors), QStringList{s("t26::limit")});
    QVERIFY(over.lua.isEmpty() && over.texts.isEmpty());
}

void TestSceneCompiler::everyNodeEvaluates_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<int>("mode");
    for (const NodeDef &def : allNodeDefs())
        for (const auto &[mode, name] : {std::pair(Mode::Defaults, "defaults"), std::pair(Mode::Wired, "wired"), std::pair(Mode::Exposed, "exposed")})
            QTest::newRow(qPrintable(def.type + QLatin1Char(' ') + s(name))) << def.type << int(mode);
}

// Runs the node's code without drawing: its result goes to a Script that measures it.
void TestSceneCompiler::everyNodeEvaluates()
{
    QFETCH(QString, type);
    QFETCH(int, mode);
    const CompileResult r = mustCompile(sceneFor(type, Mode(mode), true), kAssets);
    const ProceduralScene scene = evaluate(r.lua, defaultsOf(r), 1.5, shipAssets(false));
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene) + QLatin1Char('\n') + QString::fromUtf8(r.lua)));
    const QString category = nodeDef(type)->category;
    if (category == s("geometry") || (category == s("clones") && Mode(mode) == Mode::Wired))
        QVERIFY(!scene.lights.empty() && scene.lights.front().intensity > 0.f);
}

void TestSceneCompiler::everyNodeDraws_data()
{
    everyNodeEvaluates_data();
}

void TestSceneCompiler::everyNodeDraws()
{
    QFETCH(QString, type);
    QFETCH(int, mode);
    const CompileResult r = mustCompile(sceneFor(type, Mode(mode), false), kAssets);
    const ProceduralScene scene = evaluate(r.lua, defaultsOf(r), 1.5, shipAssets(false));
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene) + QLatin1Char('\n') + QString::fromUtf8(r.lua)));
    // The Script hands on the geometry it gets, which by default is none.
    const bool nothing = type == s("script") && Mode(mode) == Mode::Defaults;
    QCOMPARE(scene.meshes.empty(), nothing || !r.lua.contains("draw("));
}

// --- the graph ------------------------------------------------------------------------------------------

void TestSceneCompiler::halfWired()
{
    const SceneDoc doc = must(emptyScene(), {add(s("transform"), s("t")), add(s("displace"), s("d")), add(s("normals"), s("s")), add(s("set_material"), s("m")),
                                             add(s("merge"), s("j")), add(s("points_from"), s("p")), add(s("points_show"), s("q")), add(s("points_show"), s("r")),
                                             add(s("line"), s("l")), add(s("model"), s("g")), wire(s("p.points"), s("r.points")), wire(s("p.points"), s("l.points")),
                                             wire(s("t.geometry"), s("out.geometry")), wire(s("d.geometry"), s("out.geometry")),
                                             wire(s("s.geometry"), s("out.geometry")), wire(s("m.geometry"), s("out.geometry")),
                                             wire(s("j.geometry"), s("out.geometry")), wire(s("q.geometry"), s("out.geometry")),
                                             wire(s("r.geometry"), s("out.geometry")), wire(s("l.geometry"), s("out.geometry")),
                                             wire(s("g.geometry"), s("out.geometry"))});
    const CompileResult r = mustCompile(doc);
    QStringList codes = codesOf(r.warnings);
    codes.sort();
    QCOMPARE(codes, (QStringList{s("d:geometry:unconnected"), s("g:file:unconnected"), s("j:geometry:unconnected"), s("m:geometry:unconnected"),
                                 s("p:geometry:unconnected"), s("q:points:unconnected"), s("s:geometry:unconnected"), s("t:geometry:unconnected")}));
    // Nothing is drawn, so scene:add is never called, whatever it can do.
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QVERIFY(scene.meshes.empty());
}

void TestSceneCompiler::emptyGeometryEvaluates()
{
    // A required input left open inside a graph that is otherwise complete.
    const SceneDoc doc = must(emptyScene(), QList<SceneOp>{add(s("transform"), s("t")), add(s("transform"), s("u")), wire(s("t.geometry"), s("u.geometry"))}
                                                + printer(s("u.geometry"), SocketType::Geometry, "print(#x)"));
    const CompileResult r = mustCompile(doc);
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(logOf(scene), QStringList{s("0")});
}

void TestSceneCompiler::errors_data()
{
    QTest::addColumn<QByteArray>("nodes");
    QTest::addColumn<QByteArray>("links");
    QTest::addColumn<QStringList>("codes");
    const auto row = [](const char *name, const char *nodes, const char *links, const QStringList &codes) {
        QTest::newRow(name) << QByteArray(nodes) << QByteArray(links) << codes;
    };
    row("unknown type", R"({"id": "a", "type": "teapot"})", R"({"from": "a.geometry", "to": "out.geometry"})", {s("a::unknown_type")});
    row("unknown input with a value", R"({"id": "a", "type": "box", "inputs": {"bevel": 2}})", R"({"from": "a.geometry", "to": "out.geometry"})",
        {s("a:bevel:unknown_socket")});
    row("unknown option", R"({"id": "a", "type": "box", "options": {"round": true}})", R"({"from": "a.geometry", "to": "out.geometry"})",
        {s("a:round:unknown_socket")});
    row("unknown output", R"({"id": "a", "type": "box"})", R"({"from": "a.instances", "to": "out.geometry"})", {s("a:instances:unknown_socket")});
    row("unknown target", R"({"id": "a", "type": "box"})", R"({"from": "a.geometry", "to": "out.fog"})", {s("out:fog:unknown_socket")});
    row("wrong type", R"({"id": "a", "type": "color"})", R"({"from": "a.color", "to": "out.geometry"})", {s("out:geometry:type_mismatch")});
    row("geometry as clones", R"({"id": "a", "type": "box"}, {"id": "b", "type": "cloner"})",
        R"({"from": "a.geometry", "to": "b.clones"}, {"from": "a.geometry", "to": "b.geometry"}, {"from": "b.geometry", "to": "out.geometry"})", {s("b:clones:type_mismatch")});
    row("clones as points", R"({"id": "a", "type": "clone_grid"}, {"id": "b", "type": "points_show"})",
        R"({"from": "a.clones", "to": "b.points"}, {"from": "b.geometry", "to": "out.geometry"})", {s("b:points:type_mismatch")});
    row("clones as geometry", R"({"id": "a", "type": "clone_grid"})", R"({"from": "a.clones", "to": "out.geometry"})", {s("out:geometry:type_mismatch")});
    row("a number as a field", R"({"id": "a", "type": "clone_grid"}, {"id": "b", "type": "fx_plain"}, {"id": "c", "type": "cloner"}, {"id": "d", "type": "box"}, {"id": "e", "type": "number"})",
        R"({"from": "a.clones", "to": "b.clones"}, {"from": "e.value", "to": "b.field"}, {"from": "b.clones", "to": "c.clones"}, {"from": "d.geometry", "to": "c.geometry"},
           {"from": "c.geometry", "to": "out.geometry"})", {s("b:field:type_mismatch")});
    row("two wires", R"({"id": "a", "type": "number"}, {"id": "b", "type": "number"}, {"id": "c", "type": "number"})",
        R"({"from": "a.value", "to": "out.exposure"}, {"from": "b.value", "to": "out.exposure"}, {"from": "c.value", "to": "out.exposure"})",
        {s("out:exposure:limit")});
    row("bad value", R"({"id": "a", "type": "sphere", "inputs": {"radius": "big", "rings": 1}})", R"({"from": "a.geometry", "to": "out.geometry"})",
        {s("a:radius:bad_value"), s("a:rings:bad_value")});
    row("bad option", R"({"id": "a", "type": "environment", "options": {"rig": "\"} os.exit() --"}})", R"({"from": "a.environment", "to": "out.environment"})",
        {s("a:rig:bad_value")});
    row("missing model", R"({"id": "a", "type": "model", "options": {"file": "boat.glb"}})", R"({"from": "a.geometry", "to": "out.geometry"})",
        {s("a:file:missing_asset")});
    // The nodes on the cycle, not what comes before and after it.
    row("cycle", R"({"id": "a", "type": "merge"}, {"id": "b", "type": "transform"}, {"id": "c", "type": "transform"}, {"id": "d", "type": "box"})",
        R"({"from": "d.geometry", "to": "a.geometry"}, {"from": "b.geometry", "to": "a.geometry"}, {"from": "a.geometry", "to": "b.geometry"},
           {"from": "b.geometry", "to": "c.geometry"}, {"from": "c.geometry", "to": "out.geometry"})",
        {s("a::cycle"), s("b::cycle")});
    row("nothing of it reaches the Output", R"({"id": "a", "type": "teapot"}, {"id": "b", "type": "sphere", "inputs": {"rings": 1}})",
        R"({"from": "a.x", "to": "b.radius"})", {});
}

void TestSceneCompiler::errors()
{
    QFETCH(QByteArray, nodes);
    QFETCH(QByteArray, links);
    QFETCH(QStringList, codes);
    const ParseResult parsed = parseScene("{\"format\": 1, \"nodes\": [{\"id\": \"out\", \"type\": \"output\"}, " + nodes + "], \"links\": [" + links + "]}");
    QVERIFY2(parsed.ok(), qPrintable(parsed.message));
    const CompileResult r = compile(parsed.doc, kAssets);
    QCOMPARE(codesOf(r.errors), codes);
    QCOMPARE(r.lua.isEmpty(), !codes.isEmpty());
    for (const NodeError &e : r.errors)
        QVERIFY(!e.message.isEmpty());
}

void TestSceneCompiler::manifest()
{
    SceneOp radius = expose(s("a.radius"), s("size"));
    radius.label = s("Size");
    radius.group = s("Ball");
    const SceneDoc doc = must(emptyScene(), {add(s("sphere"), s("a")), add(s("transform"), s("t"), {{s("scale"), QVariantList{1.0, 2.0, 3.0}}}),
                                             add(s("light_directional"), s("l")), wire(s("a.geometry"), s("t.geometry")), wire(s("t.geometry"), s("out.geometry")),
                                             wire(s("l.light"), s("out.light")), expose(s("l.shadow")), radius, expose(s("a.segments")), expose(s("t.scale")),
                                             expose(s("t.rotate.z"), s("spin"))});
    const CompileResult r = mustCompile(doc);
    QStringList lines;
    for (const QJsonValue &p : r.parameters)
        lines.append(QString::fromUtf8(QJsonDocument(p.toObject()).toJson(QJsonDocument::Compact)));
    QCOMPARE(lines, (QStringList{
                        s(R"({"defaultValue":true,"displayName":"Shadow","identifier":"shadow","type":"bool"})"),
                        s(R"({"defaultValue":140,"displayName":"Size","group":"Ball","identifier":"size","maxValue":1000,"minValue":0,"step":1,"type":"float"})"),
                        s(R"({"defaultValue":48,"displayName":"Segments","identifier":"segments","maxValue":512,"minValue":3,"step":1,"type":"int"})"),
                        s(R"({"defaultValue":1,"displayName":"Scale X","group":"Scale","identifier":"scale_x","maxValue":4,"minValue":0,"step":0.01,"type":"float"})"),
                        s(R"({"defaultValue":2,"displayName":"Scale Y","group":"Scale","identifier":"scale_y","maxValue":4,"minValue":0,"step":0.01,"type":"float"})"),
                        s(R"({"defaultValue":3,"displayName":"Scale Z","group":"Scale","identifier":"scale_z","maxValue":4,"minValue":0,"step":0.01,"type":"float"})"),
                        s(R"({"defaultValue":0,"displayName":"Rotation Z","identifier":"spin","maxValue":360,"minValue":-360,"step":1,"type":"float"})")}));
    QVERIFY(r.lua.contains("geo.sphere(params.size, whole(params.segments, 3, 512), 24)"));
    QVERIFY(r.lua.contains("shadow = params.shadow and {size = 2048}"));
}

void TestSceneCompiler::unreachableStaysInTheManifest()
{
    const CompileResult r = mustCompile(must(emptyScene(), {add(s("sphere"), s("a")), expose(s("a.radius"))}));
    QCOMPARE(r.parameters.size(), 1);
    QVERIFY(!r.lua.contains("params"));
}

void TestSceneCompiler::hostileStrings()
{
    // Past the parser and applyOps, which already clean and check: the compiler does not rely on them.
    const QString file = s("a\"..os.exit()..\"\\\n\r\x01\x7f]]#1.glb");
    SceneDoc doc = must(emptyScene(), {add(s("model"), s("m")), wire(s("m.geometry"), s("out.geometry"))});
    doc.node(s("m"))->options.insert(s("file"), file);
    doc.node(s("m"))->title = s("x\nos.exit()\r--[[");
    const CompileResult r = mustCompile(doc, {{file}, {}});
    QVERIFY(r.lua.contains("\n-- glTF model \"xos.exit()--[[\" [m]\n"));
    QVERIFY(r.lua.contains("model(\"m\", \"a\\\"..os.exit()..\\\"\\\\\\010\\013\\001\\127]]#1.glb\", 300)"));
    // Lua reads back the very same name.
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY(errorOf(scene).contains(s("geo.model: unknown model '") + file));

    doc = emptyScene();
    doc.nodes.first().id = s("out] os.exit() --");
    QCOMPARE(compile(doc, {}).errors.size(), 1);
}

void TestSceneCompiler::limitOnTheScript()
{
    // 15 Scripts of nearly 64 KiB fit into scene.json; with three bytes to a character they need not.
    SceneDoc doc = emptyScene();
    QList<SceneOp> ops{add(s("merge"), s("m")), wire(s("m.geometry"), s("out.geometry"))};
    for (int i = 0; i < 17; ++i) {
        const QString id = QStringLiteral("s%1").arg(i);
        ops.append(add(s("script"), id, {}, script({}, {socket("g", SocketType::Geometry)}, s("return {}"))));
        ops.append(wire(id + s(".g"), s("m.geometry")));
    }
    doc = must(doc, ops);
    for (SceneNode &n : doc.nodes)
        if (n.type == s("script"))
            n.options.insert(s("code"), s("--") + QString(64000, QLatin1Char('x')));
    const CompileResult r = compile(doc, {});
    QCOMPARE(codesOf(r.errors), QStringList{s("::limit")});
    QVERIFY(r.lua.isEmpty() && r.lines.isEmpty());
}

void TestSceneCompiler::noLimitOnLocals()
{
    // Lua allows 200 locals and 255 registers; the results live in a table.
    QList<SceneOp> ops{add(s("number"), s("n0"))};
    for (int i = 1; i < 240; ++i) {
        ops.append(add(s("split"), QStringLiteral("n%1").arg(i)));
        if (i == 1)
            ops.append(wire(s("n0.value"), s("n1.vector")));
        else
            ops.append(wire(QStringLiteral("n%1.y").arg(i - 1), QStringLiteral("n%1.vector").arg(i)));
    }
    const int last = int(ops.size() - 1) / 2;
    ops.append(wire(QStringLiteral("n%1.x").arg(last), s("out.exposure")));
    const CompileResult r = mustCompile(must(emptyScene(), ops));
    QVERIFY(r.lines.size() > 230);
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(scene.output.exposure, 0.f);
}

// --- Script nodes -----------------------------------------------------------------------------------------

void TestSceneCompiler::scriptSyntax_data()
{
    QTest::addColumn<QString>("code");
    QTest::addColumn<int>("line"); // 0: valid
    QTest::newRow("empty") << QString() << 0;
    QTest::newRow("plain") << s("local a = 1\nreturn {}") << 0;
    QTest::newRow("comment without a line feed") << s("return {} -- done") << 0;
    QTest::newRow("long string") << s("local a = [[\n]=]\nend\n]]\nreturn {}") << 0;
    QTest::newRow("typo") << s("local a = 1\nlocal b = = 2") << 2;
    QTest::newRow("an end too many") << s("return {}\nend\nos.exit()\ndo") << 2;
    QTest::newRow("closes the function") << s("end)() os.exit() v.x = (function()") << 1;
    QTest::newRow("open block") << s("if true then\n\n") << 3;
    QTest::newRow("open comment") << s("return {} --[[") << 1;
    QTest::newRow("open string") << s("\n\nlocal a = \"") << 3;
    // Fine as a chunk, not in a function without "...".
    QTest::newRow("varargs") << s("local a = 1\nlocal b = ...") << 2;
    QTest::newRow("goto out") << s("goto outside") << 1;
    QTest::newRow("bytecode") << s("\x1bLua") << 1;
    QTest::newRow("windows line ends") << s("local a = 1\r\nlocal b = 2\r\nlocal = 3") << 3;
}

void TestSceneCompiler::scriptSyntax()
{
    QFETCH(QString, code);
    QFETCH(int, line);
    const SceneDoc doc = must(emptyScene(), {add(s("script"), s("w"), {}, script({}, {socket("light", SocketType::Light)}, code)), wire(s("w.light"), s("out.light"))});
    const CompileResult r = compile(doc, {});
    if (line == 0) {
        QVERIFY(r.ok());
        QVERIFY(r.lua.contains('\n' + code.toUtf8() + "\nend)()\n"));
        return;
    }
    QCOMPARE(codesOf(r.errors), QStringList{s("w:code:syntax")});
    QCOMPARE(r.errors.first().line, line);
    QVERIFY(r.lua.isEmpty());
}

// Code is counted as Lua counts, so that what comes after it is still attributed right.
void TestSceneCompiler::scriptLines()
{
    for (const char *code : {"local a = 1\n\nerror('here')", "local a = 1\r\n\r\nerror('here')", "local a = 1\r\rerror('here')", "\r\rerror('here')",
                             "local a = [[\r\n]]\nerror('here')", "local a = 1\n\r\n\rerror('here')\r"}) {
        const SceneDoc doc = must(emptyScene(), {add(s("script"), s("a"), {}, script({}, {socket("on", SocketType::Bool)}, s("if not params then\n") + s(code) + s("\nend return true"))),
                                                 add(s("script"), s("b"), {}, script({socket("on", SocketType::Bool)}, {socket("light", SocketType::Light)}, s(code))),
                                                 wire(s("a.on"), s("b.on")), wire(s("b.light"), s("out.light"))});
        const CompileResult r = mustCompile(doc);
        const NodeError e = locateError(r, errorOf(evaluate(r.lua)));
        QCOMPARE(e.node, s("b"));
        QCOMPARE(e.line, 3);
        QCOMPARE(e.message, s("line 3: here"));
    }
}

void TestSceneCompiler::scriptOutputs_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<QString>("code");
    QTest::addColumn<QString>("error"); // empty: fine
    const auto row = [](const char *name, SocketType type, const char *code, const char *error = "") {
        QTest::newRow(name) << int(type) << s(code) << s(error);
    };
    row("mesh", SocketType::Geometry, "return geo.box(1, 1, 1)");
    row("part", SocketType::Geometry, "return {mesh = geo.box(1, 1, 1)}");
    row("parts", SocketType::Geometry, "return {{mesh = geo.box(1, 1, 1), trace = 5}, {mesh = geo.box(1, 1, 1), m = mat.scale(2)}}");
    row("empty mesh", SocketType::Geometry, "return geo.points(0)");
    row("no return", SocketType::Geometry, "", "a geometry output must be a mesh or a list of parts, not a nil");
    row("a buffer", SocketType::Geometry, "return buf.new('vec3', 1)", "a geometry output must be a mesh or a list of parts, not a userdata");
    row("list of meshes", SocketType::Geometry, "return {geo.box(1, 1, 1)}", "part 1 of a geometry output has no mesh");
    row("points", SocketType::Points, "return buf.new('vec3', 3)");
    row("numbers for points", SocketType::Points, "return buf.new('float', 3)", "the output 'g' is not a points");
    row("number", SocketType::Number, "return 1");
    row("text for a number", SocketType::Number, "return '1'", "the output 'g' is not a number");
    row("vector", SocketType::Vec3, "return {x = 1, y = 2, z = 3}");
    row("short vector", SocketType::Vec3, "return {1, 2}", "the output 'g' is not a vec3");
    row("colour", SocketType::Color, "return {1, 0, 0}");
    row("material", SocketType::Material, "return {name = 'drift.gold'}");
    row("material without a name", SocketType::Material, "return {}", "the output 'g' is not a material");
    row("bool", SocketType::Bool, "return time > 100");
    row("nil for a bool", SocketType::Bool, "", "the output 'g' is not a bool");
}

void TestSceneCompiler::scriptOutputs()
{
    QFETCH(int, type);
    QFETCH(QString, code);
    QFETCH(QString, error);
    const SceneDoc doc = must(emptyScene(), QList<SceneOp>{add(s("script"), s("w"), {}, script({}, {socket("g", SocketType(type))}, code))}
                                                + printer(s("w.g"), SocketType(type), ""));
    const CompileResult r = mustCompile(doc);
    const ProceduralScene scene = evaluate(r.lua);
    if (error.isEmpty()) {
        QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
        return;
    }
    const NodeError e = locateError(r, errorOf(scene));
    QCOMPARE(e.node, s("w"));
    QCOMPARE(e.message, error);
}

void TestSceneCompiler::scriptCannotReachOtherNodes()
{
    const auto writer = [](const char *id, SocketType type, const QString &from, const char *code) {
        const QVariantMap options = script({socket("x", type)}, {socket("light", SocketType::Light)}, s(code) + s("\nreturn {}"));
        return QList<SceneOp>{add(s("script"), s(id), {}, options), wire(from, s(id) + s(".x")), wire(s(id) + s(".light"), s("out.light"))};
    };
    // Each writer runs before the reader of the same output; r1 is last because the id v sorts last.
    QList<SceneOp> ops{add(s("vector"), s("v"), {{s("x"), 1.0}}), add(s("point_grid"), s("g"), {{s("width"), 2.0}, {s("height"), 2.0}, {s("columns"), 2}, {s("rows"), 2}}),
                       add(s("pbr"), s("m"), {{s("roughness"), 0.25}}), add(s("line"), s("l"), {{s("end"), QVariantList{7.0, 0.0, 0.0}}}), add(s("set_material"), s("lm")),
                       wire(s("l.geometry"), s("lm.geometry")), wire(s("m.material"), s("lm.material"))};
    ops += writer("a1", SocketType::Vec3, s("v.vector"), "x[1] = 99");
    ops += writer("a2", SocketType::Points, s("g.points"), "x[1] = {99, 99, 99}");
    ops += writer("a3", SocketType::Material, s("m.material"), "x.name = 'drift.gold' x.uniforms.roughness = 99");
    ops += writer("a4", SocketType::Geometry, s("lm.geometry"), "x[1].mesh:transform(mat.scale(99)) x[1].material.uniforms.roughness = 99 x[1] = nil");
    ops += printer(s("v.vector"), SocketType::Vec3, "print(x[1])", "r1");
    ops += printer(s("g.points"), SocketType::Points, "print(x[1][1])", "r2");
    ops += printer(s("m.material"), SocketType::Material, "print(x.name, x.uniforms.roughness)", "r3");
    ops += printer(s("lm.geometry"), SocketType::Geometry, "print(#x, x[1].mesh:get('position')[2][1], x[1].material.uniforms.roughness)", "r4");
    const CompileResult r = mustCompile(must(emptyScene(), ops));
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(logOf(scene), (QStringList{s("-1.0"), s("drift.pbr\t0.25"), s("1\t7.0\t0.25"), s("1")}));
}

// --- values -------------------------------------------------------------------------------------------------

void TestSceneCompiler::math_data()
{
    QTest::addColumn<QString>("op");
    QTest::addColumn<double>("a");
    QTest::addColumn<double>("b");
    QTest::addColumn<double>("expected");
    const auto row = [](const char *op, double a, double b, double expected) {
        QTest::newRow(qPrintable(QStringLiteral("%1 %2 %3").arg(s(op)).arg(a).arg(b))) << s(op) << a << b << expected;
    };
    row("add", 2, -3, -1);
    row("subtract", 2, -3, 5);
    row("multiply", 1e10, 1e10, 1e20); // integers would wrap around
    row("divide", 1, 4, 0.25);
    row("divide", 1, 0, 0);
    row("modulo", -1, 360, 359);
    row("modulo", 5, 0, 0);
    row("power", -2, 2, 4); // not -(2^2)
    row("min", 2, -3, -3);
    row("max", 2, -3, 2);
    row("sine", 90, 7, 1);
    row("cosine", 180, 7, -1);
    row("absolute", -4.5, 7, 4.5);
    row("floor", -1.5, 7, -2);
}

void TestSceneCompiler::math()
{
    QFETCH(QString, op);
    QFETCH(double, a);
    QFETCH(double, b);
    QFETCH(double, expected);
    // Once with typed values and once with wires, which take other paths.
    const QVariantMap options{{s("op"), op}};
    const SceneDoc typed = must(emptyScene(), QList<SceneOp>{add(s("math"), s("m"), {{s("a"), a}, {s("b"), b}}, options)}
                                                  + printer(s("m.value"), SocketType::Number, "print(string.format('%.6g', x), math.type(x))"));
    const SceneDoc wired = must(emptyScene(), QList<SceneOp>{add(s("number"), s("a"), {{s("value"), a}}), add(s("number"), s("b"), {{s("value"), b}}),
                                                             add(s("math"), s("m"), {}, options), wire(s("a.value"), s("m.a")), wire(s("b.value"), s("m.b"))}
                                                  + printer(s("m.value"), SocketType::Number, "print(string.format('%.6g', x), math.type(x))"));
    for (const SceneDoc &doc : {typed, wired}) {
        const CompileResult r = mustCompile(doc);
        const ProceduralScene scene = evaluate(r.lua);
        QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
        const QStringList out = logOf(scene).value(0).split(QLatin1Char('\t'));
        QCOMPARE(out.value(0).toDouble(), expected);
        QCOMPARE(out.value(1), s("float"));
    }
}

void TestSceneCompiler::remapAndNoise()
{
    const auto value = [](const QList<SceneOp> &ops, const char *from) {
        const CompileResult r = mustCompile(must(emptyScene(), ops + printer(s(from), SocketType::Number, "print(string.format('%.6f', x))")));
        const ProceduralScene scene = evaluate(r.lua);
        return scene.ok() ? logOf(scene).value(0).toDouble() : std::nan("");
    };
    const auto remap = [&](double x, double low, double high, bool clamp) {
        return value({add(s("remap"), s("r"), {{s("value"), x}, {s("from_min"), low}, {s("from_max"), high}, {s("to_min"), 10.0}, {s("to_max"), 20.0}}, {{s("clamp"), clamp}})}, "r.value");
    };
    QCOMPARE(remap(0.5, 0, 1, true), 15.0);
    QCOMPARE(remap(3, 0, 1, true), 20.0);
    QCOMPARE(remap(3, 0, 1, false), 40.0);
    QCOMPARE(remap(3, 2, 2, false), 10.0);

    const auto noise = [&](const char *kind, int octaves) {
        return value({add(s("noise"), s("n"), {{s("position"), QVariantList{0.3, 0.7, 0.1}}, {s("frequency"), 2.0}, {s("octaves"), octaves}, {s("amplitude"), 3.0}}, {{s("kind"), s(kind)}})},
                     "n.value");
    };
    QVERIFY(std::abs(noise("perlin", 1) - 3.0 * double(drift::proceduralPerlin(0.6f, 1.4f, 0.2f))) < 1e-5);
    QVERIFY(std::abs(noise("perlin", 3) - 3.0 * double(drift::proceduralFbm(0.6f, 1.4f, 0.2f, 3, 2.f, 0.5f))) < 1e-5);
    QVERIFY(std::abs(noise("simplex", 1) - 3.0 * double(drift::proceduralSimplex(0.6f, 1.4f, 0.2f))) < 1e-5);
}

void TestSceneCompiler::wiredValuesAreClamped()
{
    // 3.5 segments, no angle at all, and not-a-number: none of these may stop the scene.
    const QList<SceneOp> shared{add(s("sphere"), s("ball")), add(s("camera"), s("cam")), add(s("environment"), s("sky")), add(s("light_spot"), s("spot")),
                                wire(s("n.value"), s("ball.segments")), wire(s("n.value"), s("ball.rings")), wire(s("n.value"), s("cam.fov")),
                                wire(s("n.value"), s("sky.intensity")), wire(s("n.value"), s("spot.angle")), wire(s("n.value"), s("out.exposure")),
                                wire(s("cam.camera"), s("out.camera")), wire(s("sky.environment"), s("out.environment")), wire(s("spot.light"), s("out.light"))};
    const auto run = [&](const QList<SceneOp> &source) {
        const CompileResult r = mustCompile(must(emptyScene(), source + shared + printer(s("ball.geometry"), SocketType::Geometry, "print((x[1].mesh:count()))")));
        return evaluate(r.lua);
    };
    ProceduralScene scene = run({add(s("number"), s("n"), {{s("value"), 3.5}})});
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(logOf(scene), QStringList{s("25")}); // (4 + 1) * (4 + 1)
    scene = run({add(s("number"), s("n"), {{s("value"), -1e9}})});
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(logOf(scene), QStringList{s("12")}); // (3 + 1) * (2 + 1)
    QCOMPARE(scene.output.exposure, 0.f);
    QVERIFY(std::abs(scene.camera.fov - 0.0174533f) < 1e-5f);
    scene = run({add(s("math"), s("n"), {{s("a"), -1.0}, {s("b"), 0.5}}, {{s("op"), s("power")}})});
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
}

// The order of clips: Rx * Ry * Rz, so Z turns first. And later nodes act on what earlier ones placed.
void TestSceneCompiler::transformOrder()
{
    const QList<SceneOp> ops{add(s("line"), s("l"), {{s("start"), QVariantList{0.0, 0.0, 0.0}}, {s("end"), QVariantList{1.0, 0.0, 0.0}}}),
                             add(s("transform"), s("t"), {{s("rotate"), QVariantList{90.0, 0.0, 90.0}}, {s("scale"), QVariantList{2.0, 3.0, 4.0}}, {s("translate"), QVariantList{5.0, 0.0, 0.0}}}),
                             add(s("transform"), s("u"), {{s("scale"), QVariantList{10.0, 10.0, 10.0}}}), wire(s("l.geometry"), s("t.geometry")),
                             wire(s("t.geometry"), s("u.geometry"))};
    const CompileResult r = mustCompile(must(emptyScene(), ops + printer(s("u.geometry"), SocketType::Geometry, kPrintPositions)));
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    // (1, 0, 0) is scaled to (2, 0, 0), turned about Z to (0, 2, 0), about X to (0, 0, 2), moved, then times 10.
    QCOMPARE(logOf(scene), (QStringList{s("50.00 0.00 0.00"), s("50.00 0.00 20.00")}));
}

// One box read by two transforms, a merge and a Script that writes: each sees its own.
void TestSceneCompiler::fanOut()
{
    const char *bounds = "for _, a in ipairs(x) do\n  local low, high = a.mesh:bounds()\n  print(string.format('%.1f %.1f', low[1], high[1]))\nend";
    QList<SceneOp> ops{add(s("box"), s("b"), {{s("width"), 2.0}}), add(s("transform"), s("t1"), {{s("translate"), QVariantList{100.0, 0.0, 0.0}}}),
                       add(s("transform"), s("t2"), {{s("scale"), QVariantList{5.0, 1.0, 1.0}}}), add(s("merge"), s("m")),
                       wire(s("b.geometry"), s("t1.geometry")), wire(s("b.geometry"), s("t2.geometry")), wire(s("t1.geometry"), s("m.geometry")),
                       wire(s("b.geometry"), s("m.geometry")), wire(s("t2.geometry"), s("m.geometry"))};
    ops += printer(s("b.geometry"), SocketType::Geometry, "x[1].mesh:transform(mat.scale(1000))", "p1");
    ops += printer(s("m.geometry"), SocketType::Geometry, bounds, "p2");
    ops += printer(s("b.geometry"), SocketType::Geometry, bounds, "p3");
    const CompileResult r = mustCompile(must(emptyScene(), ops));
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    // p3 needs only the box, so it runs before the merge that p2 reads.
    QCOMPARE(logOf(scene), (QStringList{s("-1.0 1.0"), s("99.0 101.0"), s("-1.0 1.0"), s("-5.0 5.0")}));
}

void TestSceneCompiler::displaceKeepsTheOriginal()
{
    const char *radius = "local p = x[1].mesh:get('position')\nlocal far = 0\nfor i = 1, #p do\n  far = math.max(far, math.sqrt(p[i][1]^2 + p[i][2]^2 + p[i][3]^2))\nend\nprint(math.abs(far - 100) < 0.01)";
    QList<SceneOp> ops{add(s("sphere"), s("b"), {{s("radius"), 100.0}}), add(s("displace"), s("d")), add(s("normals"), s("n")), wire(s("b.geometry"), s("d.geometry")),
                       wire(s("d.geometry"), s("n.geometry"))};
    ops += printer(s("d.geometry"), SocketType::Geometry, radius, "p1");
    ops += printer(s("n.geometry"), SocketType::Geometry, radius, "p2");
    ops += printer(s("b.geometry"), SocketType::Geometry, radius, "p3");
    const CompileResult r = mustCompile(must(emptyScene(), ops));
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    // Those whose inputs are ready first run first: the sphere is read after both were made from it.
    QStringList log = logOf(scene);
    log.sort();
    QCOMPARE(log, (QStringList{s("false"), s("false"), s("true")}));
}

void TestSceneCompiler::pointsFromSeveralParts()
{
    // A line and a box do not merge as meshes, and one of them still has its matrix to be applied.
    const QList<SceneOp> ops{add(s("line"), s("l"), {{s("start"), QVariantList{1.0, 2.0, 3.0}}, {s("end"), QVariantList{4.0, 5.0, 6.0}}}), add(s("box"), s("b")),
                             add(s("transform"), s("t"), {{s("translate"), QVariantList{100.0, 0.0, 0.0}}}), add(s("merge"), s("m")), add(s("points_from"), s("f")),
                             wire(s("l.geometry"), s("t.geometry")), wire(s("b.geometry"), s("m.geometry")), wire(s("t.geometry"), s("m.geometry")),
                             wire(s("m.geometry"), s("f.geometry"))};
    const CompileResult r = mustCompile(must(emptyScene(), ops + printer(s("f.points"), SocketType::Points, "print(#x, x[25][1], x[26][3])")));
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(logOf(scene), QStringList{s("26\t101.0\t6.0")});
}

// --- clones ---------------------------------------------------------------------------------------------------

namespace {

QVariantList xyz(double x, double y, double z)
{
    return {x, y, z};
}

// Where a mesh of the scene is drawn, from the centre of the canvas, one entry for each clone.
QStringList placesOf(const drift::ProceduralMeshEntry &entry)
{
    QStringList out;
    const std::size_t n = entry.mesh->instanceCount();
    for (std::size_t i = 0; i < std::max<std::size_t>(n, 1); ++i) {
        const float origin[4] = {0.f, 0.f, 0.f, 1.f};
        const float *place = n ? &entry.mesh->instances[i * 16 + 12] : origin;
        QStringList numbers;
        for (std::size_t row = 0; row < 3; ++row) {
            float v = 0.f;
            for (std::size_t c = 0; c < 4; ++c)
                v += entry.transform[c * 4 + row] * place[c];
            numbers.append(QString::number(qRound(v - (row == 0 ? 960.f : row == 1 ? 540.f : 0.f))));
        }
        out.append(numbers.join(QLatin1Char(' ')));
    }
    return out;
}

// A box "b" through a Cloner "c" over the clones of `from`, to the Output.
QList<SceneOp> clonedBox(const QString &from)
{
    return {add(s("box"), s("b")), add(s("cloner"), s("c")), wire(s("b.geometry"), s("c.geometry")), wire(from, s("c.clones")), wire(s("c.geometry"), s("out.geometry"))};
}

SceneOp row(const char *id, int count, const QVariantList &step)
{
    return add(s("clone_linear"), s(id), {{s("count"), count}, {s("step"), step}});
}

#define VERIFY_RUNS(scene) QVERIFY2((scene).ok(), qPrintable(errorOf(scene)))

} // namespace

void TestSceneCompiler::clonerInACloner()
{
    // A row of two, 10 up and turned a quarter about Z, in a row of three.
    QList<SceneOp> ops{row("inner", 2, xyz(100, 0, 0)), row("outer", 3, xyz(1000, 0, 0)), add(s("box"), s("b")), add(s("cloner"), s("c1")),
                       add(s("transform"), s("t"), {{s("translate"), xyz(0, -10, 0)}, {s("rotate"), xyz(0, 0, 90)}}), add(s("cloner"), s("c2")),
                       wire(s("b.geometry"), s("c1.geometry")), wire(s("inner.clones"), s("c1.clones")), wire(s("c1.geometry"), s("t.geometry")),
                       wire(s("t.geometry"), s("c2.geometry")), wire(s("outer.clones"), s("c2.clones")), wire(s("c2.geometry"), s("out.geometry"))};
    const ProceduralScene scene = evaluate(mustCompile(must(emptyScene(), ops)).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(scene.meshes.size(), std::size_t(1));
    QCOMPARE(placesOf(scene.meshes[0]), (QStringList{s("0 -10 0"), s("0 90 0"), s("1000 -10 0"), s("1000 90 0"), s("2000 -10 0"), s("2000 90 0")}));
    // No vertex was touched.
    QCOMPARE(scene.meshes[0].mesh->vertexCount(), std::size_t(24));
    QCOMPARE(scene.stats.instanceCount, std::size_t(6));
}

void TestSceneCompiler::movedGroup()
{
    QList<SceneOp> ops{row("r", 3, xyz(100, 0, 0)), add(s("box"), s("b")), add(s("cloner"), s("c")),
                       add(s("transform"), s("t"), {{s("translate"), xyz(5, 0, 0)}, {s("scale"), xyz(2, 2, 2)}}), wire(s("b.geometry"), s("c.geometry")),
                       wire(s("r.clones"), s("c.clones")), wire(s("c.geometry"), s("t.geometry")), wire(s("t.geometry"), s("out.geometry"))};
    const ProceduralScene scene = evaluate(mustCompile(must(emptyScene(), ops)).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(placesOf(scene.meshes[0]), (QStringList{s("5 0 0"), s("205 0 0"), s("405 0 0")}));
    // Through the entry's matrix, so a group that moves is not uploaded again.
    QCOMPARE(scene.meshes[0].transform[0], 2.f);
    QCOMPARE(scene.meshes[0].mesh->instances[16 + 12], 100.f);

    // Without a layout the Cloner hands its geometry on.
    const ProceduralScene plain = evaluate(mustCompile(must(emptyScene(), {add(s("box"), s("b")), add(s("cloner"), s("c")), wire(s("b.geometry"), s("c.geometry")),
                                                                           wire(s("c.geometry"), s("out.geometry"))})).lua);
    VERIFY_RUNS(plain);
    QCOMPARE(plain.meshes.size(), std::size_t(1));
    QCOMPARE(plain.meshes[0].mesh->instanceCount(), std::size_t(0));
}

void TestSceneCompiler::effectorsTurnAsTransforms()
{
    const QVariantList turn = xyz(30, 50, 70);
    for (const char *effector : {"fx_plain", "fx_step"}) {
        // The last clone of a Step gets all of it.
        QList<SceneOp> ops{row("r", 2, xyz(0, 0, 0)), add(s(effector), s("e"), {{s("position"), xyz(1, 2, 3)}, {s("rotation"), turn}, {s("scale"), xyz(1, 0, 0)}}), wire(s("r.clones"), s("e.clones")),
                           add(s("box"), s("b2")), add(s("transform"), s("t"), {{s("translate"), xyz(1, 2, 3)}, {s("rotate"), turn}, {s("scale"), xyz(2, 1, 1)}}),
                           wire(s("b2.geometry"), s("t.geometry"))};
        ops += clonedBox(s("e.clones"));
        ops.append(wire(s("t.geometry"), s("out.geometry")));
        const ProceduralScene scene = evaluate(mustCompile(must(emptyScene(), ops)).lua);
        VERIFY_RUNS(scene);
        QCOMPARE(scene.meshes.size(), std::size_t(2));
        for (std::size_t i = 0; i < 16; ++i) {
            const float centre = i == 12 ? 960.f : i == 13 ? 540.f : 0.f;
            QVERIFY2(std::abs(scene.meshes[0].mesh->instances[16 + i] + centre - scene.meshes[1].transform[i]) < 1e-3f, effector);
        }
    }
}

// Displace, Smooth normals and the deformers change the mesh inside the clones and leave the group's matrix.
void TestSceneCompiler::meshNodesOnClones()
{
    for (const char *type : {"displace", "normals", "twist", "bend", "taper"}) {
        QList<SceneOp> ops{row("r", 4, xyz(100, 0, 0)), add(s("box"), s("b"), {{s("segments"), xyz(1, 6, 1)}}), add(s("cloner"), s("c")), add(s("transform"), s("t"), {{s("translate"), xyz(0, 40, 0)}}),
                           add(s(type), s("d")), wire(s("b.geometry"), s("c.geometry")), wire(s("r.clones"), s("c.clones")), wire(s("c.geometry"), s("t.geometry")),
                           wire(s("t.geometry"), s("d.geometry")), wire(s("d.geometry"), s("out.geometry")), wire(s("b.geometry"), s("out.geometry"))};
        const ProceduralScene scene = evaluate(mustCompile(must(emptyScene(), ops)).lua);
        VERIFY_RUNS(scene);
        QCOMPARE(scene.meshes.size(), std::size_t(2));
        QCOMPARE(placesOf(scene.meshes[0]), (QStringList{s("0 40 0"), s("100 40 0"), s("200 40 0"), s("300 40 0")}));
        QCOMPARE(scene.meshes[0].mesh->vertexCount(), scene.meshes[1].mesh->vertexCount());
        const bool normals = s(type) == s("normals");
        QCOMPARE(scene.meshes[0].mesh->position == scene.meshes[1].mesh->position, normals);
        QVERIFY(scene.meshes[0].mesh->normal != scene.meshes[1].mesh->normal);
        // The box itself is as it was.
        QCOMPARE(scene.meshes[1].mesh->instanceCount(), std::size_t(0));
    }
}

void TestSceneCompiler::cloneColors()
{
    const auto reds = [](const ProceduralScene &scene) {
        QStringList out;
        const std::vector<float> &c = scene.meshes.at(0).mesh->instanceColor;
        for (std::size_t i = 0; i < c.size(); i += 4)
            out.append(QString::number(double(c[i]), 'g', 3));
        return out.join(QLatin1Char(' '));
    };
    // White on the left, black on the right.
    const auto shaded = [](const char *id, int count, const char *layout) {
        const QString n = s(id);
        return QList<SceneOp>{row(layout, count, xyz(100, 0, 0)), add(s("field_linear"), n + s("f"), {{s("from"), xyz(0, 0, 0)}, {s("to"), xyz(100.0 * (count - 1), 0, 0)}}, {{s("smooth"), false}}),
                              add(s("fx_color"), n, {{s("color"), s("#000000")}}), wire(s(layout) + s(".clones"), n + s(".clones")), wire(n + s("f.field"), n + s(".field"))};
    };
    ProceduralScene scene = evaluate(mustCompile(must(emptyScene(), shaded("e", 3, "r") + clonedBox(s("e.clones")))).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(reds(scene), s("1 0.5 0"));

    const auto nested = [&](const QString &inner, const QString &outer) {
        return evaluate(mustCompile(must(emptyScene(), shaded("e", 2, "r") + shaded("g", 3, "q")
                                                           + QList<SceneOp>{add(s("box"), s("b")), add(s("cloner"), s("c1")), add(s("cloner"), s("c2")), wire(s("b.geometry"), s("c1.geometry")),
                                                                            wire(inner, s("c1.clones")), wire(s("c1.geometry"), s("c2.geometry")), wire(outer, s("c2.clones")),
                                                                            wire(s("c2.geometry"), s("out.geometry"))})).lua);
    };
    scene = nested(s("e.clones"), s("q.clones"));
    VERIFY_RUNS(scene);
    QCOMPARE(reds(scene), s("1 0 1 0 1 0"));
    scene = nested(s("r.clones"), s("g.clones"));
    VERIFY_RUNS(scene);
    QCOMPARE(reds(scene), s("1 1 0.5 0.5 0 0"));
    // Both have some: the outer ones win.
    scene = nested(s("e.clones"), s("g.clones"));
    VERIFY_RUNS(scene);
    QCOMPARE(reds(scene), s("1 1 0.5 0.5 0 0"));
}

void TestSceneCompiler::fieldOnAnEffector()
{
    const auto places = [](const char *effector, bool invert, double strength) {
        QList<SceneOp> ops{row("r", 3, xyz(100, 0, 0)), add(s("field_linear"), s("f"), {{s("from"), xyz(0, 0, 0)}, {s("to"), xyz(200, 0, 0)}}, {{s("smooth"), false}, {s("invert"), invert}}),
                           add(s(effector), s("e"), {{s("position"), xyz(0, 80, 0)}, {s("strength"), strength}}), wire(s("r.clones"), s("e.clones")), wire(s("f.field"), s("e.field"))};
        const ProceduralScene scene = evaluate(mustCompile(must(emptyScene(), ops + clonedBox(s("e.clones")))).lua);
        return scene.ok() ? placesOf(scene.meshes.at(0)) : QStringList{errorOf(scene)};
    };
    QCOMPARE(places("fx_plain", false, 1.0), (QStringList{s("0 0 0"), s("100 40 0"), s("200 80 0")}));
    QCOMPARE(places("fx_plain", true, 1.0), (QStringList{s("0 80 0"), s("100 40 0"), s("200 0 0")}));
    QCOMPARE(places("fx_plain", false, 0.5), (QStringList{s("0 0 0"), s("100 20 0"), s("200 40 0")}));
    QCOMPARE(places("fx_step", false, 1.0), (QStringList{s("0 0 0"), s("100 20 0"), s("200 80 0")}));
    // The first clone is out of reach.
    QCOMPARE(places("fx_random", false, 1.0).first(), s("0 0 0"));
    QVERIFY(places("fx_random", false, 1.0).last() != s("200 0 0"));
    QCOMPARE(places("fx_noise", false, 1.0).first(), s("0 0 0"));
    QVERIFY(places("fx_noise", false, 1.0).last() != s("200 0 0"));
}

void TestSceneCompiler::combinedFields()
{
    // Everything in the box but what the ball covers.
    QList<SceneOp> ops{row("r", 4, xyz(100, 0, 0)), add(s("field_sphere"), s("ball"), {{s("radius"), 50}, {s("inner"), 1.0}}, {{s("invert"), true}}),
                       add(s("field_box"), s("f"), {{s("size"), xyz(500, 100, 100)}, {s("inner"), 1.0}}), wire(s("ball.field"), s("f.and")),
                       add(s("fx_plain"), s("e"), {{s("position"), xyz(0, 10, 0)}}), wire(s("r.clones"), s("e.clones")), wire(s("f.field"), s("e.field"))};
    ops += clonedBox(s("e.clones"));
    ProceduralScene scene = evaluate(mustCompile(must(emptyScene(), ops)).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(placesOf(scene.meshes[0]), (QStringList{s("0 0 0"), s("100 10 0"), s("200 10 0"), s("300 0 0")}));

    // A size or a radius below nothing reaches nothing.
    ops += QList<SceneOp>{add(s("number"), s("n"), {{s("value"), -1.0}}), wire(s("n.value"), s("f.size")), wire(s("n.value"), s("ball.radius"))};
    scene = evaluate(mustCompile(must(emptyScene(), ops)).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(placesOf(scene.meshes[0]).at(1), s("100 0 0"));
}

void TestSceneCompiler::countsAreClamped()
{
    struct Layout
    {
        const char *type;
        const char *input;
        int others;
    };
    for (const Layout &layout : {Layout{"clone_grid", "columns", 1}, {"clone_grid", "layers", 5}, {"clone_linear", "count", 1}, {"clone_radial", "count", 1}, {"clone_path", "count", 1}, {"clone_surface", "count", 1}}) {
        for (const auto &[value, expected] : {std::pair(0.0, 1), std::pair(-1e30, 1), std::pair(2.6, 3), std::pair(1e30, 20)}) {
            QList<SceneOp> ops{add(s("number"), s("n"), {{s("value"), value}}), add(s(layout.type), s("l")), wire(s("n.value"), s("l.") + s(layout.input))};
            if (s(layout.type) == s("clone_grid")) {
                ops[1].inputs = {{s("rows"), 1}};
                ops[1].inputs.insert(s("columns"), layout.others);
                ops[1].inputs.remove(s(layout.input));
            }
            for (const SocketDef &in : nodeDef(s(layout.type))->inputs)
                if (in.required)
                    ops += source(s("l.") + in.id, in.type, 1);
            const CompileResult r = mustCompile(must(emptyScene(), ops + clonedBox(s("l.clones"))));
            const ProceduralScene scene = evaluateWithin(20, r.lua);
            VERIFY_RUNS(scene);
            const int clones = std::min(20, expected * layout.others);
            QCOMPARE(int(scene.stats.instanceCount), clones);
            const bool warned = value != 2.6;
            QCOMPARE(logOf(scene).size(), warned ? 1 : 0);
            if (warned)
                QVERIFY2(logOf(scene).first().startsWith(s("warning: [l] a count of ")), qPrintable(logOf(scene).first()));
        }
    }
    QVERIFY(!applyOps(emptyScene(), {add(s("clone_linear"), s("r"), {{s("count"), 0}})}).ok());
}

void TestSceneCompiler::tooManyClones()
{
    // Four times six on a device that draws ten: a cloner leaves out whole groups.
    QList<SceneOp> ops{row("inner", 4, xyz(1, 0, 0)), row("outer", 6, xyz(0, 100, 0)), add(s("box"), s("b")), add(s("cloner"), s("c1")), add(s("cloner"), s("c2")),
                       wire(s("b.geometry"), s("c1.geometry")), wire(s("inner.clones"), s("c1.clones")), wire(s("c1.geometry"), s("c2.geometry")),
                       wire(s("outer.clones"), s("c2.clones")), wire(s("c2.geometry"), s("out.geometry"))};
    ProceduralScene scene = evaluateWithin(10, mustCompile(must(emptyScene(), ops)).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(scene.stats.instanceCount, std::size_t(8));
    QCOMPARE(logOf(scene), QStringList{s("warning: [c2] 24 clones are too many here: the first 8 are kept")});

    // Three meshes of seven share the ten.
    ops = {row("r", 7, xyz(1, 0, 0))};
    for (const char *id : {"x", "y", "z"}) {
        const QString n = s(id);
        ops += QList<SceneOp>{add(s("box"), n + s("b")), add(s("cloner"), n), wire(n + s("b.geometry"), n + s(".geometry")), wire(s("r.clones"), n + s(".clones")), wire(n + s(".geometry"), s("out.geometry"))};
    }
    scene = evaluateWithin(10, mustCompile(must(emptyScene(), ops)).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(scene.meshes.size(), std::size_t(2));
    QCOMPARE(scene.stats.instanceCount, std::size_t(10));
    QCOMPARE(logOf(scene).size(), 2);
}

// An empty buffer given to mesh:instances would draw the mesh once.
void TestSceneCompiler::noPointsNoClones()
{
    const QVariantMap none = script({}, {socket("p", SocketType::Points)}, s("return buf.new('vec3', 0)"));
    const QVariantMap one = script({}, {socket("p", SocketType::Points)}, s("return buf.from({{7, 8, 9}})"));
    const QList<QList<SceneOp>> between{
        {wire(s("w.p"), s("c.clones"))},
        {add(s("clone_path"), s("l")), wire(s("w.p"), s("l.points")), wire(s("l.clones"), s("c.clones"))},
        {add(s("fx_noise"), s("l"), {{s("position"), xyz(0, 0, 0)}}), wire(s("w.p"), s("l.clones")), wire(s("l.clones"), s("c.clones"))},
        {add(s("fx_color"), s("l")), wire(s("w.p"), s("l.clones")), wire(s("l.clones"), s("c.clones"))},
        {add(s("fx_plain"), s("l")), add(s("field_sphere"), s("f")), wire(s("f.field"), s("l.field")), wire(s("w.p"), s("l.clones")), wire(s("l.clones"), s("c.clones"))}};
    for (const QList<SceneOp> &ops : between) {
        const QList<SceneOp> box{add(s("box"), s("b")), add(s("cloner"), s("c")), wire(s("b.geometry"), s("c.geometry")), wire(s("c.geometry"), s("out.geometry"))};
        const ProceduralScene empty = evaluate(mustCompile(must(emptyScene(), QList<SceneOp>{add(s("script"), s("w"), {}, none)} + box + ops)).lua);
        VERIFY_RUNS(empty);
        QVERIFY(empty.meshes.empty());
        const ProceduralScene single = evaluate(mustCompile(must(emptyScene(), QList<SceneOp>{add(s("script"), s("w"), {}, one)} + box + ops)).lua);
        VERIFY_RUNS(single);
        QCOMPARE(placesOf(single.meshes.at(0)), QStringList{s("7 8 9")});
    }

    // Required inputs left open, up to a cloner in a cloner.
    const SceneDoc open = must(emptyScene(), {add(s("clone_surface"), s("l")), add(s("fx_step"), s("e")), add(s("clone_path"), s("p")), add(s("box"), s("b")), add(s("cloner"), s("c1")), add(s("cloner"), s("c2")),
                                              add(s("cloner"), s("c3")), add(s("twist"), s("t")), wire(s("b.geometry"), s("c1.geometry")), wire(s("l.clones"), s("c1.clones")), wire(s("c1.geometry"), s("c2.geometry")),
                                              wire(s("e.clones"), s("c2.clones")), wire(s("c2.geometry"), s("out.geometry")), wire(s("t.geometry"), s("c3.geometry")), wire(s("p.clones"), s("c3.clones")),
                                              wire(s("c3.geometry"), s("out.geometry"))});
    const CompileResult r = mustCompile(open);
    QStringList codes = codesOf(r.warnings);
    codes.sort();
    QCOMPARE(codes, (QStringList{s("e:clones:unconnected"), s("l:geometry:unconnected"), s("p:points:unconnected"), s("t:geometry:unconnected")}));
    const ProceduralScene scene = evaluate(r.lua);
    VERIFY_RUNS(scene);
    QVERIFY(scene.meshes.empty());
}

void TestSceneCompiler::layoutsFromGeometry()
{
    // A moved plane, a line and a cloned box: only the plane has a surface to stand on.
    QList<SceneOp> ops{add(s("plane"), s("p")), add(s("transform"), s("t"), {{s("translate"), xyz(0, 0, 500)}}), wire(s("p.geometry"), s("t.geometry")), add(s("line"), s("i")), row("r", 2, xyz(9, 0, 0)),
                       add(s("box"), s("b1")), add(s("cloner"), s("k")), wire(s("b1.geometry"), s("k.geometry")), wire(s("r.clones"), s("k.clones")), add(s("merge"), s("m")),
                       wire(s("t.geometry"), s("m.geometry")), wire(s("i.geometry"), s("m.geometry")), wire(s("k.geometry"), s("m.geometry")), add(s("clone_surface"), s("l"), {{s("count"), 30}}),
                       wire(s("m.geometry"), s("l.geometry"))};
    ProceduralScene scene = evaluate(mustCompile(must(emptyScene(), ops + clonedBox(s("l.clones")))).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(logOf(scene), QStringList{s("warning: [l] geometry that is itself cloned is left out")});
    const QStringList places = placesOf(scene.meshes.at(0));
    QCOMPARE(places.size(), 30);
    for (const QString &place : places)
        QVERIFY2(place.endsWith(s(" 500")), qPrintable(place));

    // The vertices of the mesh, once.
    ops = {row("r", 5, xyz(9, 0, 0)), add(s("box"), s("b1")), add(s("cloner"), s("k")), wire(s("b1.geometry"), s("k.geometry")), wire(s("r.clones"), s("k.clones")), add(s("points_from"), s("f")),
           wire(s("k.geometry"), s("f.geometry"))};
    scene = evaluate(mustCompile(must(emptyScene(), ops + clonedBox(s("f.points")))).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(scene.stats.instanceCount, std::size_t(24));
    QCOMPARE(logOf(scene), QStringList{s("warning: [f] the points are those of the mesh, once, and not of its clones")});
}

void TestSceneCompiler::scriptsWithClones()
{
    // It gets the group's matrix, the clones and their colours, all of them its own, and hands them on.
    const QVariantMap options = script({socket("x", SocketType::Geometry)}, {socket("g", SocketType::Geometry)},
                                       s("local a = x[1]\nprint(#a.clones, #a.colors, a.m ~= nil)\na.clones[1] = mat.translate(0, 70, 0)\nreturn x"));
    QList<SceneOp> ops{row("r", 2, xyz(100, 0, 0)), add(s("fx_color"), s("e")), wire(s("r.clones"), s("e.clones"))};
    ops += clonedBox(s("e.clones"));
    ops += QList<SceneOp>{add(s("transform"), s("t"), {{s("translate"), xyz(5, 0, 0)}}), wire(s("c.geometry"), s("t.geometry")), add(s("script"), s("w"), {}, options),
                          wire(s("t.geometry"), s("w.x")), wire(s("w.g"), s("out.geometry"))};
    ProceduralScene scene = evaluate(mustCompile(must(emptyScene(), ops)).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(logOf(scene), QStringList{s("2\t2\ttrue")});
    QCOMPARE(scene.meshes.size(), std::size_t(2));
    QCOMPARE(placesOf(scene.meshes[0]), (QStringList{s("0 0 0"), s("100 0 0")}));
    QCOMPARE(placesOf(scene.meshes[1]), (QStringList{s("5 70 0"), s("105 0 0")}));
    QCOMPARE(scene.meshes[1].mesh->instanceColor.size(), std::size_t(8));

    // Made by a Script, in a scene without a Cloner; a part whose clones are none is not drawn.
    const QVariantMap maker = script({}, {socket("g", SocketType::Geometry)},
                                     s("local box = geo.box(1, 1, 1)\nreturn {{mesh = box, clones = clone.linear(3, {1, 0, 0})}, {mesh = box, clones = buf.new('mat4', 0)}}"));
    scene = evaluate(mustCompile(must(emptyScene(), {add(s("script"), s("w"), {}, maker), wire(s("w.g"), s("out.geometry"))})).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(scene.meshes.size(), std::size_t(1));
    QCOMPARE(scene.stats.instanceCount, std::size_t(3));

    // Instances in the mesh itself are lost in a Cloner, which says so.
    const QVariantMap old = script({}, {socket("g", SocketType::Geometry)}, s("return geo.box(1, 1, 1):instances(clone.linear(3, {1, 0, 0}))"));
    scene = evaluate(mustCompile(must(emptyScene(), {add(s("script"), s("w"), {}, old), row("r", 2, xyz(9, 0, 0)), add(s("cloner"), s("c")), wire(s("w.g"), s("c.geometry")),
                                                     wire(s("r.clones"), s("c.clones")), wire(s("c.geometry"), s("out.geometry"))})).lua);
    VERIFY_RUNS(scene);
    QCOMPARE(scene.stats.instanceCount, std::size_t(2));
    QCOMPARE(logOf(scene).size(), 1);
}

void TestSceneCompiler::scriptClonesErrors_data()
{
    QTest::addColumn<QString>("fields");
    QTest::addColumn<QString>("error");
    QTest::newRow("a table") << s("clones = {}") << s("the clones of part 1 are not a mat4 buffer");
    QTest::newRow("points") << s("clones = buf.new('vec3', 2)") << s("the clones of part 1 are not a mat4 buffer");
    QTest::newRow("colours too few") << s("clones = clone.linear(2, {1, 0, 0}), colors = buf.new('vec4', 1)")
                                     << s("the colors of part 1 are not a vec4 buffer with one for each clone");
}

void TestSceneCompiler::scriptClonesErrors()
{
    QFETCH(QString, fields);
    QFETCH(QString, error);
    const QVariantMap options = script({}, {socket("g", SocketType::Geometry)}, s("return {mesh = geo.box(1, 1, 1), ") + fields + QLatin1Char('}'));
    const CompileResult r = mustCompile(must(emptyScene(), {add(s("script"), s("w"), {}, options), wire(s("w.g"), s("out.geometry"))}));
    const NodeError e = locateError(r, errorOf(evaluate(r.lua)));
    QCOMPARE(e.node, s("w"));
    QCOMPARE(e.message, error);
}

void TestSceneCompiler::seedsDiffer()
{
    const auto places = [](int seed, std::int64_t clip) {
        const QList<SceneOp> ops{row("r", 3, xyz(0, 0, 0)), add(s("fx_random"), s("e"), {{s("position"), xyz(500, 500, 500)}, {s("seed"), seed}}), wire(s("r.clones"), s("e.clones"))};
        const CompileResult r = mustCompile(must(emptyScene(), ops + clonedBox(s("e.clones"))));
        const ProceduralScene scene = ProceduralEvaluator::evaluate(r.lua.toStdString(), {}, 0.0, {}, {}, ProceduralBudgets::forPlatform(true), 0, clip, nullptr, std::vector<std::string>());
        return scene.ok() ? placesOf(scene.meshes.at(0)) : QStringList{errorOf(scene)};
    };
    QCOMPARE(places(1, 5), places(1, 5));
    QVERIFY(places(1, 5) != places(2, 5));
    QVERIFY(places(1, 5) != places(1, 6)); // another clip of the same scene
}

void TestSceneCompiler::deformersMeasureAllParts()
{
    // Two boxes one above the other, from -150 to 150, as the parts of a text are: they taper as one.
    const auto widths = [](const QVariantMap &inputs, const QVariantMap &options) {
        QList<SceneOp> ops{add(s("merge"), s("m")), add(s("taper"), s("d"), inputs, options), wire(s("m.geometry"), s("d.geometry")), wire(s("d.geometry"), s("out.geometry"))};
        for (const auto &[id, y] : {std::pair("a", -100.0), std::pair("z", 100.0)}) {
            const QString n = s(id);
            ops += QList<SceneOp>{add(s("box"), n, {{s("width"), 120}, {s("height"), 100}, {s("depth"), 120}}), add(s("transform"), n + s("t"), {{s("translate"), xyz(0, y, 0)}}),
                                  wire(n + s(".geometry"), n + s("t.geometry")), wire(n + s("t.geometry"), s("m.geometry"))};
        }
        const ProceduralScene scene = evaluate(mustCompile(must(emptyScene(), ops)).lua);
        QStringList out;
        for (const drift::ProceduralMeshEntry &e : scene.meshes) {
            QMap<int, float> at; // half the width, by height
            for (std::size_t i = 0; i < e.mesh->position.size(); i += 3) {
                float &w = at[qRound(e.mesh->position[i + 1])];
                w = std::max(w, e.mesh->position[i]);
            }
            for (const float w : at)
                out.append(QString::number(qRound(w)));
        }
        return scene.ok() ? out.join(QLatin1Char(' ')) : errorOf(scene);
    };
    QCOMPARE(widths({{s("scale"), 0.0}}, {}), s("60 40 20 0"));
    QCOMPARE(widths({{s("scale"), 0.0}}, {{s("flip"), true}}), s("0 20 40 60"));
    QCOMPARE(widths({{s("scale"), 0.0}, {s("to"), 0.5}}, {}), s("60 20 0 0"));
    QCOMPARE(widths({{s("scale"), 0.0}, {s("to"), 0.5}}, {{s("flip"), true}}), s("0 0 20 60"));
}

void TestSceneCompiler::lightsAndCamera()
{
    QList<SceneOp> ops{add(s("light_spot"), s("a"), {{s("position"), QVariantList{0.0, -100.0, 0.0}}, {s("target"), QVariantList{0.0, 50.0, 0.0}}, {s("angle"), 90.0}}),
                       add(s("light_directional"), s("b")), add(s("light_point"), s("c"), {{s("range"), 400.0}}), add(s("camera"), s("cam"), {{s("roll"), 90.0}}),
                       wire(s("a.light"), s("out.light")), wire(s("b.light"), s("out.light")), wire(s("c.light"), s("out.light")), wire(s("cam.camera"), s("out.camera"))};
    CompileResult r = mustCompile(must(emptyScene(), ops));
    QCOMPARE(codesOf(r.warnings), QStringList{s("out:camera:own_camera")});
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    // The canvas is 1920 x 1080, and the graph's origin is its centre.
    const auto near = [](const std::array<float, 3> &a, float x, float y, float z) {
        return std::abs(a[0] - x) < 1e-3f && std::abs(a[1] - y) < 1e-3f && std::abs(a[2] - z) < 1e-3f;
    };
    QCOMPARE(scene.lights.size(), std::size_t(3));
    QVERIFY(near(scene.lights[0].pos, 960, 440, 0));
    QVERIFY(near(scene.lights[0].dir, 0, 1, 0));
    QVERIFY(std::abs(scene.lights[0].cone - 0.785398f) < 1e-5f);
    QVERIFY(scene.lights[0].shadow.enabled);
    QCOMPARE(scene.lights[1].type, drift::ProceduralLight::Type::Directional);
    QVERIFY(near(scene.lights[2].pos, 960, 240, -300));
    QCOMPARE(scene.lights[2].range, 400.f);
    QVERIFY(near(scene.camera.eye, 960, 540, -1200));
    QVERIFY(near(scene.camera.target, 960, 540, 0));
    QVERIFY(near(scene.camera.up, 1, 0, 0)); // a quarter turn clockwise: up is now to the right

    for (int i = 0; i < 6; ++i) {
        ops.append(add(s("light_point"), QStringLiteral("x%1").arg(i)));
        ops.append(wire(QStringLiteral("x%1.light").arg(i), s("out.light")));
    }
    r = mustCompile(must(emptyScene(), ops));
    QCOMPARE(codesOf(r.warnings), (QStringList{s("out:camera:own_camera"), s("out:light:lights")}));
}

void TestSceneCompiler::models_data()
{
    QTest::addColumn<bool>("textured");
    QTest::newRow("plain") << false;
    QTest::newRow("textured") << true;
}

void TestSceneCompiler::models()
{
    QFETCH(bool, textured);
    const CompileResult r = mustCompile(must(emptyScene(), {add(s("model"), s("m"), {}, {{s("file"), s("ship.glb")}}), wire(s("m.geometry"), s("out.geometry"))}), kAssets);
    const ProceduralScene scene = evaluate(r.lua, {}, 0.0, shipAssets(textured));
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(scene.meshes.size(), std::size_t(2));
    const drift::ProceduralMeshEntry &hull = scene.meshes[0];
    // The file's linear 0.5, 0.25 and 0.125 as sRGB; alpha stays.
    const std::vector<float> &base = hull.uniforms.at("baseColor");
    QCOMPARE(base.size(), std::size_t(4));
    const float expected[4] = {0.7354f, 0.5371f, 0.3886f, 1.f};
    for (std::size_t i = 0; i < 4; ++i)
        QVERIFY2(std::abs(base[i] - expected[i]) < 0.0005f, qPrintable(QString::number(base[i])));
    QCOMPARE(hull.uniforms.at("roughness"), std::vector<float>{0.75f});
    QCOMPARE(hull.state.cull, drift::ProceduralDrawState::Cull::Back);
    QCOMPARE(scene.meshes[1].state.cull, drift::ProceduralDrawState::Cull::None);
    QCOMPARE(hull.textures.size(), std::size_t(textured ? 4 : 0));
    if (textured) {
        QCOMPARE(hull.textures.at("baseColorTexture"), std::string("ship.glb#0"));
        QCOMPARE(hull.textures.at("normalTexture"), std::string("ship.glb#1"));
        QCOMPARE(hull.textures.at("metallicRoughnessTexture"), std::string("ship.glb#2"));
        QCOMPARE(hull.textures.at("emissiveTexture"), std::string("ship.glb#3"));
    }
}

// Every node a part passed is in its trace, newest first, also through a Merge and a Script.
void TestSceneCompiler::traces()
{
    const char *print = "for _, a in ipairs(x) do\n  local ids, step = {}, a.trace\n  while step do\n    ids[#ids + 1] = step[1] .. (step[2] and '*' or '')\n    step = step[3]\n  end\n"
                        "  print(table.concat(ids, ' '))\nend";
    const QVariantMap options = script({socket("x", SocketType::Geometry)}, {socket("g", SocketType::Geometry)}, s("x[#x + 1] = {mesh = geo.box(1, 1, 1)}\nreturn x"));
    const QList<SceneOp> ops{add(s("box"), s("b")), add(s("transform"), s("t")), add(s("merge"), s("m")), add(s("unlit"), s("u")), add(s("set_material"), s("a")), add(s("script"), s("w"), {}, options),
                             wire(s("b.geometry"), s("t.geometry")), wire(s("t.geometry"), s("m.geometry")), wire(s("b.geometry"), s("m.geometry")),
                             wire(s("m.geometry"), s("a.geometry")), wire(s("u.material"), s("a.material")), wire(s("a.geometry"), s("w.x"))};
    const CompileResult r = mustCompile(must(emptyScene(), ops + printer(s("w.g"), SocketType::Geometry, print)));
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(logOf(scene), (QStringList{s("p w a m t* b"), s("p w a m b"), s("p w")})); // * has a matrix
}

// --- errors --------------------------------------------------------------------------------------------------

void TestSceneCompiler::locatesErrors_data()
{
    QTest::addColumn<QString>("error"); // {ball}: a line of that node's block, {helper}: one of the helpers
    QTest::addColumn<QString>("node");
    QTest::addColumn<QString>("code");
    QTest::addColumn<QString>("message");
    const auto row = [](const char *name, const char *error, const char *node, const char *code, const char *message) {
        QTest::newRow(name) << s(error) << s(node) << s(code) << s(message);
    };
    row("in the node's own line", "main.lua:{ball}: bad argument #2 to 'sphere'\nstack traceback:\n\t[C]: in function 'geo.sphere'\n\tmain.lua:{ball}: in main chunk\n\t[C]: in ?", "ball",
        "script", "bad argument #2 to 'sphere'");
    row("in a helper",
        "main.lua:{helper}: attempt to index a nil value\nstack traceback:\n\tmain.lua:{helper}: in upvalue 'placed'\n\tmain.lua:{cage}: in local 'fn'\n\tmain.lua:{helper}: in local "
        "'each'\n\tmain.lua:{cage}: in main chunk\n\t[C]: in ?",
        "cage", "script", "attempt to index a nil value");
    row("scene:add, called from the Output", "main.lua:{helper}: scene:add: mesh has no vertices\nstack traceback:\n\t[C]: in method 'add'\n\tmain.lua:{helper}: in local 'draw'\n\tmain.lua:{out}: in main chunk\n\t[C]: in ?",
        "out", "script", "scene:add: mesh has no vertices");
    row("budget with a traceback", "vertex budget exceeded (2000000 of 1000000)\nstack traceback:\n\t[C]: in function 'geo.grid'\n\tmain.lua:{floor}: in main chunk\n\t[C]: in ?", "floor", "budget",
        "The scene is over budget here: vertex budget exceeded (2000000 of 1000000)");
    row("memory", "main.lua:{bumps}: script exceeded the memory limit\nstack traceback:\n\tmain.lua:{bumps}: in main chunk", "bumps", "budget",
        "The scene is over budget here: script exceeded the memory limit");
    row("budget without a traceback", "work budget exceeded (17000000 of 16000000)", "", "budget", "The scene is over budget here: work budget exceeded (17000000 of 16000000)");
    row("deadline", "script exceeded the time limit\nstack traceback:\n\tmain.lua:{helper}: in local 'each'\n\tmain.lua:{spin}: in main chunk\n\t[C]: in ?", "spin", "deadline",
        "The scene takes too long to build. It got as far as this node, which need not be the slow one");
    row("deadline without a traceback", "script exceeded the time limit", "", "deadline", "The scene takes too long to build");
    row("unknown texture", "scene:add (shader 'drift.matcap'): unknown texture 'a.png'", "", "script", "scene:add (shader 'drift.matcap'): unknown texture 'a.png'");
    row("a message that lies", "main.lua:{gold}: see\nmain.lua:{ball}: here\nstack traceback:\n\tmain.lua:{ball}: fake\nstack traceback:\n\tmain.lua:{gold}: in main chunk", "gold", "script",
        "see\nmain.lua:{ball}: here\nstack traceback:\n\tmain.lua:{ball}: fake");
    row("a function's definition", "boom\nstack traceback:\n\t[C]: in function 'error'\n\tmain.lua:{sky}: in function <main.lua:{ball}>\n\t[C]: in ?", "sky", "script", "boom");
}

void TestSceneCompiler::locatesErrors()
{
    QFETCH(QString, error);
    QFETCH(QString, node);
    QFETCH(QString, code);
    QFETCH(QString, message);
    const CompileResult r = mustCompile(parseScene(readFile(kRoot + s("/example.json"))).doc);
    const auto fill = [&](QString text) {
        for (const CompileResult::Range &range : r.lines)
            text.replace(QLatin1Char('{') + range.node + QLatin1Char('}'), QString::number(range.last));
        return text.replace(s("{helper}"), QString::number(r.lines.first().first - 3));
    };
    const NodeError e = locateError(r, fill(error));
    QCOMPARE(e.node, node);
    QCOMPARE(e.code, code);
    QCOMPARE(e.message, fill(message));
    QCOMPARE(nodeForError(r, fill(error)), node);
}

void TestSceneCompiler::locatesRealErrors()
{
    const QVariantMap broken = script({socket("x", SocketType::Geometry)}, {socket("g", SocketType::Geometry)}, s("local function deep()\n  return x.nothing.here\nend\nreturn deep()"));
    SceneDoc doc = must(emptyScene(), QList<SceneOp>{add(s("box"), s("b")), add(s("script"), s("w"), {}, broken), wire(s("b.geometry"), s("w.x"))}
                                          + printer(s("w.g"), SocketType::Geometry, ""));
    CompileResult r = mustCompile(doc);
    NodeError e = locateError(r, errorOf(evaluate(r.lua)));
    QCOMPARE(e.node, s("w"));
    QCOMPARE(e.line, 2);
    QVERIFY2(e.message.startsWith(s("line 2: attempt to index a nil value")), qPrintable(e.message));

    // Through `each`, `placed` and a native call.
    const QVariantMap vector = script({}, {socket("v", SocketType::Light)}, s("return {intensity = {}}"));
    doc = must(emptyScene(), {add(s("script"), s("w"), {}, vector), wire(s("w.v"), s("out.light"))});
    r = mustCompile(doc);
    QCOMPARE(nodeForError(r, errorOf(evaluate(r.lua))), s("out"));

    // The loader refuses a file the assets do not hold.
    r = mustCompile(must(emptyScene(), QList<SceneOp>{add(s("model"), s("m"), {}, {{s("file"), s("ship.glb")}})} + printer(s("m.geometry"), SocketType::Geometry, "")), kAssets);
    QCOMPARE(nodeForError(r, errorOf(evaluate(r.lua))), s("m"));
}

void TestSceneCompiler::locatesRealBudgetErrors()
{
    const CompileResult r = mustCompile(must(emptyScene(), QList<SceneOp>{add(s("plane"), s("big"), {{s("columns"), 1000}, {s("rows"), 1000}}), add(s("box"), s("b")),
                                                                          add(s("merge"), s("m")), wire(s("b.geometry"), s("m.geometry")), wire(s("big.geometry"), s("m.geometry"))}
                                                               + printer(s("m.geometry"), SocketType::Geometry, "")));
    const ProceduralScene scene = evaluate(r.lua);
    const NodeError e = locateError(r, errorOf(scene));
    QCOMPARE(e.code, s("budget"));
    QCOMPARE(e.node, s("big"));
}

// --- size ------------------------------------------------------------------------------------------------------

namespace {

// Chains of sphere, noise, displace, four transforms and a material, as in the design's section 9. Without
// `displace` two smaller transforms stand in for it, and a Script instead of the Output reads the result.
SceneDoc largeScene(int nodes, bool displace)
{
    SceneDoc doc = must(emptyScene(), {add(s("time"), s("clock")), add(s("merge"), s("all")), add(s("pbr"), s("paint"))});
    int chain = 0;
    while (doc.nodes.size() + 10 <= nodes) {
        const QString c = QStringLiteral("c%1_").arg(chain++);
        QList<SceneOp> ops{add(s("sphere"), c + s("ball"), {{s("segments"), 64}, {s("rings"), 51}}), add(s("noise"), c + s("noise"), {{s("frequency"), 1.0 + chain}}),
                           add(s("math"), c + s("math"), {{s("b"), 10.0}}, {{s("op"), s("multiply")}}), add(displace ? s("displace") : s("transform"), c + s("t0")),
                           add(s("set_material"), c + s("mat")),
                           wire(s("clock.time"), c + s("noise.position")), wire(c + s("noise.value"), c + s("math.a")),
                           wire(c + s("ball.geometry"), c + s("t0.geometry")), wire(c + s("math.value"), c + (displace ? s("t0.amount") : s("t0.translate"))),
                           wire(s("paint.material"), c + s("mat.material"))};
        for (int i = 1; i <= 5; ++i) {
            const QString t = c + QStringLiteral("t%1").arg(i);
            ops.append(add(s("transform"), t, {{s("translate"), QVariantList{double(i), 0.5, 0.0}}}));
            ops.append(wire(c + QStringLiteral("t%1.geometry").arg(i - 1), t + s(".geometry")));
        }
        ops.append(wire(c + s("t5.geometry"), c + s("mat.geometry")));
        ops.append(wire(c + s("mat.geometry"), s("all.geometry")));
        doc = must(doc, ops);
    }
    if (displace)
        doc = must(doc, {wire(s("all.geometry"), s("out.geometry"))});
    else
        doc = must(doc, printer(s("all.geometry"), SocketType::Geometry, "print(#x)", "probe"));
    for (int i = 0; doc.nodes.size() < nodes; ++i) {
        const QString id = QStringLiteral("lamp%1").arg(i);
        doc = must(doc, {add(s("light_point"), id), wire(id + s(".light"), s("out.light"))});
    }
    return doc;
}

} // namespace

void TestSceneCompiler::compileTime_data()
{
    QTest::addColumn<int>("nodes");
    QTest::newRow("300 nodes") << 300;
    QTest::newRow("512 nodes") << 512;
}

void TestSceneCompiler::compileTime()
{
    QFETCH(int, nodes);
    const SceneDoc doc = largeScene(nodes, true);
    QCOMPARE(doc.nodes.size(), nodes);
    QList<double> times;
    CompileResult r;
    for (int i = 0; i < 51; ++i) {
        QElapsedTimer timer;
        timer.start();
        r = compile(doc, {});
        times.append(double(timer.nsecsElapsed()) / 1e6);
    }
    QVERIFY(r.ok());
    QCOMPARE(r.lines.size(), nodes);
    std::sort(times.begin(), times.end());
    qInfo("%d nodes, %lld wires: %.2f ms (median of %lld), %lld bytes, %lld lines", nodes, (long long)doc.links.size(), times.at(times.size() / 2), (long long)times.size(),
          (long long)r.lua.size(), (long long)r.lua.count('\n'));
    // The target is 5 ms in an optimised build; this only catches a wrong order of growth.
    QVERIFY(times.at(times.size() / 2) < 250.0);
}

// Everything but Displace and the drawing, over the same chains.
void TestSceneCompiler::largeGraphEvaluates()
{
    const SceneDoc doc = largeScene(300, false);
    const CompileResult r = mustCompile(doc);
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(logOf(scene), QStringList{s("29")});
    qInfo("300 nodes without Displace: %.1f ms, %.1f MB of Lua memory", scene.stats.elapsedMs, double(scene.stats.luaBytesPeak) / 1e6);
}

void TestSceneCompiler::largeGraphDraws()
{
    const CompileResult r = mustCompile(largeScene(300, true));
    const ProceduralScene scene = evaluate(r.lua);
    QVERIFY2(scene.ok(), qPrintable(errorOf(scene)));
    QCOMPARE(scene.meshes.size(), std::size_t(29));
    qInfo("300 nodes: %.1f ms, %zu vertices", scene.stats.elapsedMs, scene.stats.vertexCount);
}

QTEST_APPLESS_MAIN(TestSceneCompiler)
#include "tst_scenecompiler.moc"
