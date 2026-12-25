#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneDoc.h"
#include "app/scenegraph/SceneOps.h"
#include "app/scenegraph/SceneRegistry.h"
#include "engine/procedural/ProceduralMaterials.h"

#include <QDir>
#include <QtTest>

#include <cmath>

using namespace drift::scenegraph;
using Kind = SceneOp::Kind;

namespace {

const QString kRoot = QStringLiteral(DRIFT_TEST_DATA_DIR "/scenegraph");

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// A scene.json with these nodes besides the Output, links and exposed inputs.
QByteArray sceneJson(const QByteArray &nodes, const QByteArray &links = {}, const QByteArray &exposed = {})
{
    return "{\"format\": 1, \"nodes\": [{\"id\": \"out\", \"type\": \"output\"}" + (nodes.isEmpty() ? QByteArray() : ", " + nodes)
           + "], \"links\": [" + links + "], \"exposed\": [" + exposed + "]}";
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

SceneOp set(const QString &node, const QVariantMap &inputs, const QVariantMap &options = {}, bool force = false)
{
    SceneOp op;
    op.kind = Kind::Set;
    op.node = node;
    op.inputs = inputs;
    op.options = options;
    op.force = force;
    return op;
}

SceneOp wire(const QString &from, const QString &to, std::optional<int> index = {})
{
    SceneOp op;
    op.kind = Kind::Connect;
    op.from = from;
    op.to = to;
    op.index = index;
    return op;
}

SceneOp unwire(const QString &to, const QString &from = {})
{
    SceneOp op;
    op.kind = Kind::Disconnect;
    op.from = from;
    op.to = to;
    return op;
}

SceneOp expose(const QString &input, const QString &key = {}, std::optional<QString> label = {})
{
    SceneOp op;
    op.kind = Kind::Expose;
    op.input = input;
    op.key = key;
    op.label = label;
    return op;
}

SceneOp unexpose(const QString &key, bool force = false)
{
    SceneOp op;
    op.kind = Kind::Unexpose;
    op.key = key;
    op.force = force;
    return op;
}

SceneOp removeNode(const QString &node, bool force = false)
{
    SceneOp op;
    op.kind = Kind::Remove;
    op.node = node;
    op.force = force;
    return op;
}

SceneOp moveNode(const QString &node, std::optional<double> x, std::optional<double> y)
{
    SceneOp op;
    op.kind = Kind::Move;
    op.node = node;
    op.x = x;
    op.y = y;
    return op;
}

SceneDoc must(const SceneDoc &doc, const QList<SceneOp> &ops, const EditContext &context = {})
{
    const EditResult r = applyOps(doc, ops, context);
    if (!r.ok())
        qFatal("%s", qPrintable(r.code + QStringLiteral(": ") + r.message));
    return r.doc;
}

QStringList sourcesOf(const SceneDoc &doc, const QString &to)
{
    QStringList out;
    for (const SceneLink &l : doc.links)
        if (l.to() == to)
            out.append(l.from());
    return out;
}

QStringList keysOf(const SceneDoc &doc)
{
    QStringList out;
    for (const ExposedInput &e : doc.exposed)
        out.append(e.key);
    return out;
}

QVariantMap scriptSocket(const QString &id, const QString &type)
{
    return {{QStringLiteral("id"), id}, {QStringLiteral("type"), type}};
}

QString valueText(const QVariant &v)
{
    if (v.typeId() == QMetaType::QVariantList) {
        QStringList out;
        for (const QVariant &item : v.toList())
            out.append(valueText(item));
        return QLatin1Char('[') + out.join(QStringLiteral(", ")) + QLatin1Char(']');
    }
    return v.isValid() ? v.toString() : QStringLiteral("-");
}

QString socketText(const SocketDef &s)
{
    QString out = QStringLiteral("%1 %2 = %3").arg(s.id, socketTypeName(s.type), valueText(s.def));
    if (s.type == SocketType::Number || s.type == SocketType::Vec3)
        out += QStringLiteral(" soft %1..%2 hard %3..%4 step %5").arg(s.softMin).arg(s.softMax).arg(s.min).arg(s.max).arg(s.step);
    if (s.integer)
        out += QStringLiteral(" integer");
    if (s.list)
        out += QStringLiteral(" list");
    if (s.required)
        out += QStringLiteral(" required");
    return out;
}

} // namespace

class TestSceneDoc : public QObject
{
    Q_OBJECT

private slots:
    void roundTrip();
    void writesInFixedOrder();
    void keepsWhatItDoesNotKnow();
    void newerFormat();
    void limits_data();
    void limits();
    void rejects_data();
    void rejects();
    void hostileText();
    void numbers();
    void luaHashIgnoresCrlf();
    void damagedFiles();
    void truncatedAndFlipped();

    void allOrNothing();
    void buildsTheDefaultScene();
    void refuses_data();
    void refuses();
    void ids();
    void values();
    void presetResetsValues();
    void singleAndListInputs();
    void exposing();
    void exposingVectors();
    void generatedKeys();
    void usedKeys();
    void removing();
    void scriptSockets();
    void layout();
    void sizeOfTheFile();

    void registrySnapshot();
    void registryIsConsistent();
    void everyMaterialParameterHasARange();
    void presetDefaults();
};

// The example of the design's section 1, but for the hash.
void TestSceneDoc::roundTrip()
{
    const QByteArray json = R"({
  "format": 1,
  "lua": {"sha256": "1868c2", "generator": 1},
  "nodes": [
    {"id": "ball", "type": "sphere", "x": 40, "y": 60, "title": "Ball", "inputs": {"radius": 150, "segments": 64}},
    {"id": "gold", "type": "pbr", "x": 40, "y": 300, "options": {"preset": "drift.gold"}},
    {"id": "out", "type": "output", "x": 900, "y": 120, "options": {"tonemap": "aces"}}
  ],
  "links": [
    {"from": "ball.geometry", "to": "out.geometry"}
  ],
  "exposed": [
    {"key": "roughness", "input": "gold.roughness", "label": "Roughness", "min": 0, "max": 1, "step": 0.01, "group": ""}
  ]
}
)";
    const ParseResult r = parseScene(json);
    QVERIFY2(r.ok(), qPrintable(r.message));
    QCOMPARE(writeScene(r.doc), json);
    QCOMPARE(r.doc.luaSha256, QStringLiteral("1868c2"));

    const QByteArray example = readFile(kRoot + QStringLiteral("/example.json"));
    const ParseResult e = parseScene(example);
    QVERIFY2(e.ok(), qPrintable(e.message));
    QCOMPARE(writeScene(e.doc), example);

    const QByteArray empty = writeScene(emptyScene());
    QCOMPARE(parseScene(empty).doc, emptyScene());
    QCOMPARE(writeScene(parseScene(empty).doc), empty);
}

void TestSceneDoc::writesInFixedOrder()
{
    const ParseResult r = parseScene(R"({"exposed": [], "links": [
        {"to": "out.geometry", "from": "b.geometry"}, {"from": "p.material", "to": "a.material"}, {"from": "a.geometry", "to": "out.geometry"}],
        "nodes": [{"type": "output", "id": "out"}, {"id": "p", "type": "pbr", "inputs": {"baseColor": "#FFFFFF", "opacity": 0.5}},
                  {"id": "b", "type": "sphere", "inputs": {"radius": 140, "rings": 12.0}}, {"id": "a", "type": "set_material"}], "format": 1})");
    QVERIFY2(r.ok(), qPrintable(r.message));
    // Defaults are gone, nodes go by id, links by target; links into one input keep their order.
    QCOMPARE(writeScene(r.doc), QByteArray(R"({
  "format": 1,
  "lua": {"sha256": "", "generator": 1},
  "nodes": [
    {"id": "a", "type": "set_material", "x": 0, "y": 0},
    {"id": "b", "type": "sphere", "x": 0, "y": 0, "inputs": {"rings": 12}},
    {"id": "out", "type": "output", "x": 0, "y": 0},
    {"id": "p", "type": "pbr", "x": 0, "y": 0, "inputs": {"opacity": 0.5}}
  ],
  "links": [
    {"from": "p.material", "to": "a.material"},
    {"from": "b.geometry", "to": "out.geometry"},
    {"from": "a.geometry", "to": "out.geometry"}
  ],
  "exposed": []
}
)"));
}

void TestSceneDoc::keepsWhatItDoesNotKnow()
{
    const QByteArray json = R"({
  "format": 1,
  "lua": {"sha256": "", "generator": 7},
  "nodes": [
    {"id": "cloner", "type": "teapot", "x": 1, "y": 2, "inputs": {"count": [1, {"a": null}], "mode": "\u0001x"}, "options": {"deep": {"er": [true, 1.5]}}, "color": "red"},
    {"id": "out", "type": "output", "x": 0, "y": 0, "inputs": {"bloom": 3}, "options": {"grain": 0.5}}
  ],
  "links": [
    {"from": "cloner.instances", "to": "out.fog"},
    {"from": "cloner.geometry", "to": "out.geometry"}
  ],
  "exposed": [
    {"key": "count", "input": "cloner.count", "label": "", "group": "", "unit": "m"}
  ],
  "comments": [{"x": 1}]
}
)";
    const ParseResult r = parseScene(json);
    QVERIFY2(r.ok(), qPrintable(r.message));
    QCOMPARE(writeScene(r.doc), json);
    // Edits elsewhere leave it alone too.
    const EditResult edited = applyOps(r.doc, {moveNode(QStringLiteral("out"), 5.0, 6.0)});
    QVERIFY(edited.ok());
    QByteArray moved = json;
    moved.replace("\"type\": \"output\", \"x\": 0, \"y\": 0", "\"type\": \"output\", \"x\": 5, \"y\": 6");
    QCOMPARE(writeScene(edited.doc), moved);
    QCOMPARE(applyOps(r.doc, {set(QStringLiteral("cloner"), {{QStringLiteral("count"), 1.0}})}).code, QStringLiteral("unknown_type"));

    QStringList codes;
    const CompileResult compiled = compile(r.doc, {});
    for (const NodeError &e : compiled.errors)
        codes.append(e.node + QLatin1Char(':') + e.code);
    QVERIFY(compiled.lua.isEmpty());
    QVERIFY(codes.contains(QStringLiteral("cloner:unknown_type")));
    QVERIFY(codes.contains(QStringLiteral("out:unknown_socket")));
}

void TestSceneDoc::newerFormat()
{
    const ParseResult r = parseScene(R"({"format": 2, "nodes": "something else entirely"})");
    QCOMPARE(r.code, QStringLiteral("newer_format"));
    QCOMPARE(r.message, QStringLiteral("Made with a newer Drift"));
}

void TestSceneDoc::limits_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<bool>("fits");

    const auto many = [](int count, const auto &item) {
        QByteArrayList out;
        for (int i = 0; i < count; ++i)
            out.append(item(i));
        return out.join(", ");
    };
    const auto pair = [](const char *name, const QByteArray &fits, const QByteArray &over) {
        QTest::newRow(qPrintable(QLatin1String(name) + QStringLiteral(", at the limit"))) << fits << true;
        QTest::newRow(qPrintable(QLatin1String(name) + QStringLiteral(", over it"))) << over << false;
    };
    const auto node = [](const char *type) {
        return [type](int i) { return "{\"id\": \"n" + QByteArray::number(i) + "\", \"type\": \"" + type + "\"}"; };
    };
    const auto padded = [&](qsizetype size) {
        const QByteArray json = sceneJson({});
        return json + QByteArray(size - json.size(), ' ');
    };
    pair("file size", padded(kMaxSceneBytes), padded(kMaxSceneBytes + 1));
    pair("nodes", sceneJson(many(511, node("sphere"))), sceneJson(many(512, node("sphere"))));

    // 40 merges with 64 wires each from different spheres.
    const auto links = [](int i) {
        return "{\"from\": \"n" + QByteArray::number(i % 64) + ".geometry\", \"to\": \"m" + QByteArray::number(i / 64) + ".geometry\"}";
    };
    const QByteArray meshes = many(64, node("sphere")) + ", "
                              + many(40, [](int i) { return "{\"id\": \"m" + QByteArray::number(i) + "\", \"type\": \"merge\"}"; });
    pair("links", sceneJson(meshes, many(2048, links)), sceneJson(meshes, many(2049, links)));

    const auto into = [](const char *to) {
        return [to](int i) { return "{\"from\": \"n" + QByteArray::number(i) + ".light\", \"to\": \"" + to + "\"}"; };
    };
    pair("lights", sceneJson(many(33, node("light_point")), many(32, into("out.light"))),
         sceneJson(many(33, node("light_point")), many(33, into("out.light"))));
    const auto geometry = [](int i) { return "{\"from\": \"n" + QByteArray::number(i) + ".geometry\", \"to\": \"out.geometry\"}"; };
    pair("list input", sceneJson(many(65, node("box")), many(64, geometry)), sceneJson(many(65, node("box")), many(65, geometry)));

    const auto exposed = [](int i) {
        const QByteArray n = QByteArray::number(i);
        return "{\"key\": \"k" + n + "\", \"input\": \"n" + n + ".value\"}";
    };
    pair("exposed", sceneJson(many(65, node("number")), {}, many(64, exposed)), sceneJson(many(65, node("number")), {}, many(65, exposed)));

    const auto script = [&](int code, int inputs, int outputs) {
        const auto sockets = [&](int count) {
            return many(count, [](int i) { return "{\"id\": \"s" + QByteArray::number(i) + "\", \"type\": \"number\"}"; });
        };
        return sceneJson("{\"id\": \"s\", \"type\": \"script\", \"options\": {\"code\": \"" + QByteArray(code, ' ') + "\", \"inputs\": ["
                         + sockets(inputs) + "], \"outputs\": [" + sockets(outputs) + "]}}");
    };
    pair("script code", script(kMaxScriptBytes, 0, 0), script(kMaxScriptBytes + 1, 0, 0));
    pair("script inputs", script(0, 16, 0), script(0, 17, 0));
    pair("script outputs", script(0, 0, 8), script(0, 0, 9));

    // A character is a code point, whatever it takes in UTF-8 or UTF-16.
    const auto title = [](int count) {
        return sceneJson("{\"id\": \"a\", \"type\": \"box\", \"title\": \"" + QByteArray("\xF0\x9F\x98\x80").repeated(count) + "\"}");
    };
    pair("title", title(80), title(81));
    const auto text = [](const char *key, int count) {
        return sceneJson("{\"id\": \"a\", \"type\": \"number\"}", {},
                         "{\"key\": \"k\", \"input\": \"a.value\", \"" + QByteArray(key) + "\": \"" + QByteArray(count, 'x') + "\"}");
    };
    pair("label", text("label", 80), text("label", 81));
    pair("group", text("group", 80), text("group", 81));
    const auto at = [](const char *x) { return sceneJson("{\"id\": \"a\", \"type\": \"box\", \"x\": " + QByteArray(x) + "}"); };
    pair("position", at("-1000000"), at("1000000.5"));
}

void TestSceneDoc::limits()
{
    QFETCH(QByteArray, json);
    QFETCH(bool, fits);
    const ParseResult r = parseScene(json);
    QVERIFY2(r.ok() == fits, qPrintable(r.message));
    if (!fits)
        QCOMPARE(r.code, QStringLiteral("limit"));
}

void TestSceneDoc::rejects_data()
{
    QTest::addColumn<QByteArray>("json");
    const QByteArray n = "{\"id\": \"n\", \"type\": \"number\"}";
    const auto id = [](const QByteArray &text) { return sceneJson("{\"id\": \"" + text + "\", \"type\": \"box\"}"); };
    const auto key = [&](const QByteArray &text) { return sceneJson(n, {}, "{\"key\": \"" + text + "\", \"input\": \"n.value\"}"); };

    QTest::newRow("empty") << QByteArray();
    QTest::newRow("not JSON") << QByteArray("local v = {}");
    QTest::newRow("not an object") << QByteArray("[]");
    QTest::newRow("no format") << QByteArray(R"({"nodes": [{"id": "out", "type": "output"}]})");
    QTest::newRow("format 0") << QByteArray(R"({"format": 0, "nodes": [{"id": "out", "type": "output"}]})");
    QTest::newRow("trailing text") << sceneJson({}) + "x";
    QTest::newRow("no output") << QByteArray(R"({"format": 1, "nodes": []})");
    QTest::newRow("two outputs") << sceneJson(R"({"id": "b", "type": "output"})");
    QTest::newRow("nodes is an object") << QByteArray(R"({"format": 1, "nodes": {}})");
    QTest::newRow("node is a string") << sceneJson("\"box\"");
    QTest::newRow("no type") << sceneJson(R"({"id": "b"})");
    QTest::newRow("inputs is a list") << sceneJson(R"({"id": "b", "type": "box", "inputs": []})");
    QTest::newRow("x is text") << sceneJson(R"({"id": "b", "type": "box", "x": "1"})");
    QTest::newRow("infinite number") << sceneJson(R"({"id": "b", "type": "box", "inputs": {"width": 1e999}})");
    QTest::newRow("infinite number in an unknown node") << sceneJson(R"({"id": "b", "type": "b", "options": {"a": [{"b": -1e999}]}})");
    QTest::newRow("NaN") << sceneJson(R"({"id": "b", "type": "box", "inputs": {"width": NaN}})");
    QTest::newRow("duplicate id") << sceneJson(n + ", " + n);

    QTest::newRow("empty id") << id("");
    QTest::newRow("id with a quote") << id("a\\\"]=os");
    QTest::newRow("id with a bracket") << id("a]");
    QTest::newRow("id with a space") << id("a b");
    QTest::newRow("id with a dot") << id("a.b");
    QTest::newRow("id with a trailing line feed") << id("a\\n");
    QTest::newRow("id in upper case") << id("Ball");
    QTest::newRow("id starting with a digit") << id("1a");
    QTest::newRow("id starting with _") << id("_env");
    QTest::newRow("id beyond ASCII") << id("b\xC3\xA4ll");
    QTest::newRow("id is a Lua keyword") << id("end");
    QTest::newRow("id of 33 characters") << id(QByteArray(33, 'a'));

    QTest::newRow("key is a Lua keyword") << key("nil");
    QTest::newRow("key with code") << key("a = os.exit() --");
    QTest::newRow("key is a reserved uniform") << key("u_time");
    QTest::newRow("key is a reserved prefix") << key("u_history4");
    QTest::newRow("key of 49 characters") << key(QByteArray(49, 'a'));
    QTest::newRow("duplicate key") << sceneJson(n + R"(, {"id": "m", "type": "number"})", {},
                                               R"({"key": "k", "input": "n.value"}, {"key": "k", "input": "m.value"})");
    QTest::newRow("key made by a vector is taken")
        << sceneJson(n + R"(, {"id": "t", "type": "transform"})", {},
                     R"({"key": "k_y", "input": "n.value"}, {"key": "k", "input": "t.translate"})");
    QTest::newRow("input exposed twice") << sceneJson(n, {}, R"({"key": "k", "input": "n.value"}, {"key": "l", "input": "n.value"})");
    QTest::newRow("vector and its x exposed")
        << sceneJson(R"({"id": "t", "type": "transform"})", {}, R"({"key": "k", "input": "t.scale"}, {"key": "l", "input": "t.scale.x"})");
    QTest::newRow("x exposed and its vector")
        << sceneJson(R"({"id": "t", "type": "transform"})", {}, R"({"key": "k", "input": "t.scale.x"}, {"key": "l", "input": "t.scale"})");
    QTest::newRow("exposed input of a missing node") << sceneJson({}, {}, R"({"key": "k", "input": "n.value"})");
    QTest::newRow("range upside down") << sceneJson(n, {}, R"({"key": "k", "input": "n.value", "min": 2, "max": 1})");

    QTest::newRow("link to a missing node") << sceneJson(R"({"id": "b", "type": "box"})", R"({"from": "b.geometry", "to": "nope.geometry"})");
    QTest::newRow("link from a missing node") << sceneJson({}, R"({"from": "b.geometry", "to": "out.geometry"})");
    QTest::newRow("link without a socket") << sceneJson(R"({"id": "b", "type": "box"})", R"({"from": "b", "to": "out.geometry"})");
    QTest::newRow("link with code in a socket")
        << sceneJson(R"({"id": "b", "type": "b"})", R"({"from": "b.x\"] = os.exit() --", "to": "out.geometry"})");
    QTest::newRow("link twice") << sceneJson(R"({"id": "b", "type": "box"})",
                                             R"({"from": "b.geometry", "to": "out.geometry"}, {"from": "b.geometry", "to": "out.geometry"})");
}

void TestSceneDoc::rejects()
{
    QFETCH(QByteArray, json);
    const ParseResult r = parseScene(json);
    QCOMPARE(r.code, QStringLiteral("invalid"));
    QVERIFY(!r.message.isEmpty());
    QVERIFY(r.doc.nodes.isEmpty());
}

void TestSceneDoc::hostileText()
{
    const ParseResult r = parseScene(sceneJson(R"({"id": "a", "type": "box", "title": "one\ntwo\r\u0000\u0085 ‮three]]\t\""})"));
    QVERIFY2(r.ok(), qPrintable(r.message));
    QCOMPARE(r.doc.node(QStringLiteral("a"))->title, QStringLiteral("onetwothree]]\""));
    // An emoji made of several code points stays whole.
    const QString family = QString::fromUtf8("\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7");
    QCOMPARE(cleanText(family), family);
    QCOMPARE(textLength(family), 3);
}

void TestSceneDoc::numbers()
{
    QCOMPARE(formatNumber(140), QStringLiteral("140"));
    QCOMPARE(formatNumber(-0.0), QStringLiteral("0"));
    QCOMPARE(formatNumber(0.1), QStringLiteral("0.1"));
    QCOMPARE(formatNumber(-1.35), QStringLiteral("-1.35"));
    QCOMPARE(formatNumber(1e6), QStringLiteral("1000000"));
    QCOMPARE(formatNumber(1.0 / 3.0).toDouble(), 1.0 / 3.0);
    for (const double v : {1e300, 5e-324, 123456789.125, 1e15, 0.30000000000000004})
        QCOMPARE(formatNumber(v).toDouble(), v);
}

void TestSceneDoc::luaHashIgnoresCrlf()
{
    QCOMPARE(luaHash("a\r\nb\r\n"), luaHash("a\nb\n"));
    QVERIFY(luaHash("a\nb") != luaHash("a\nb\n"));
    QVERIFY(luaHash("a\rb") != luaHash("a\nb"));
    QCOMPARE(luaHash("abc"), QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

void TestSceneDoc::damagedFiles()
{
    const QDir dir(kRoot + QStringLiteral("/damaged"));
    const QStringList files = dir.entryList({QStringLiteral("*.json")}, QDir::Files);
    QVERIFY(files.size() >= 6);
    for (const QString &file : files) {
        const ParseResult r = parseScene(readFile(dir.filePath(file)));
        // The names say what is expected: a file that does not open, or a graph that opens with errors.
        if (file.startsWith(QLatin1String("reject"))) {
            QVERIFY2(!r.ok(), qPrintable(file));
        } else {
            QVERIFY2(r.ok(), qPrintable(file + QStringLiteral(": ") + r.message));
            const CompileResult compiled = compile(r.doc, {});
            QVERIFY2(!compiled.ok() && compiled.lua.isEmpty(), qPrintable(file));
            QCOMPARE(parseScene(writeScene(r.doc)).doc, r.doc);
        }
    }
}

// Whatever happens to a file, it is refused or gives a document that survives a round trip.
void TestSceneDoc::truncatedAndFlipped()
{
    const QByteArray whole = readFile(kRoot + QStringLiteral("/example.json"));
    QVERIFY(!whole.isEmpty());
    int opened = 0;
    const auto survive = [&](const QByteArray &json) {
        const ParseResult r = parseScene(json);
        if (!r.ok()) {
            QVERIFY(!r.message.isEmpty());
            return;
        }
        ++opened;
        const QByteArray written = writeScene(r.doc);
        const ParseResult again = parseScene(written);
        QVERIFY2(again.ok(), qPrintable(again.message));
        QCOMPARE(writeScene(again.doc), written);
        (void)compile(r.doc, {});
    };
    for (qsizetype size = 0; size < whole.size() - 2; size += 7)
        QVERIFY(!parseScene(whole.first(size)).ok());
    quint32 state = 1;
    const auto random = [&](qsizetype limit) {
        state = state * 1664525u + 1013904223u;
        return qsizetype((state >> 8) % quint32(limit));
    };
    const QByteArray bytes("\"{}[]:,.-0189eEnul\\xy_\n\0\xff\xc3", 27);
    for (int i = 0; i < 4000; ++i) {
        QByteArray json = whole;
        for (qsizetype n = 1 + random(3); n > 0; --n) {
            const qsizetype at = random(json.size());
            switch (random(4)) {
            case 0: json[at] = bytes.at(random(bytes.size())); break;
            case 1: json.remove(at, 1 + random(20)); break;
            case 2: json.insert(at, whole.mid(random(whole.size()), 1 + random(60))); break;
            default: json[at] = char(json.at(at) ^ (1 << random(7))); break;
            }
        }
        survive(json);
        if (QTest::currentTestFailed())
            return;
    }
    QVERIFY(opened > 100);
}

// --- operations -------------------------------------------------------------------------------------

void TestSceneDoc::allOrNothing()
{
    const SceneDoc before = must(emptyScene(), {add(QStringLiteral("box"), QStringLiteral("a"))});
    const EditResult r = applyOps(before, {add(QStringLiteral("sphere"), {}), wire(QStringLiteral("sphere.geometry"), QStringLiteral("out.geometry")),
                                           removeNode(QStringLiteral("a")), wire(QStringLiteral("sphere.geometry"), QStringLiteral("out.exposure"))});
    QCOMPARE(r.code, QStringLiteral("type_mismatch"));
    QCOMPARE(r.opIndex, 3);
    QVERIFY(r.message.startsWith(QStringLiteral("ops[3]: ")));
    QVERIFY(r.created.isEmpty());
    QCOMPARE(r.doc, before);
    QCOMPARE(applyOps(before, {}).code, QStringLiteral("bad_args"));
}

// The example of the design's section 7.
void TestSceneDoc::buildsTheDefaultScene()
{
    SceneOp speed = expose(QStringLiteral("clock.speed"), QStringLiteral("speed"), QStringLiteral("Speed"));
    speed.min = 0;
    speed.max = 360;
    const EditResult r = applyOps(
        emptyScene(),
        {add(QStringLiteral("time"), QStringLiteral("clock"), {{QStringLiteral("speed"), 60}}), add(QStringLiteral("vector"), QStringLiteral("turn")),
         add(QStringLiteral("sphere"), QStringLiteral("ball")),
         add(QStringLiteral("pbr"), QStringLiteral("paint"), {{QStringLiteral("baseColor"), QStringLiteral("#4fa3ff")}}),
         add(QStringLiteral("set_material"), QStringLiteral("painted")), add(QStringLiteral("transform"), QStringLiteral("spin")),
         add(QStringLiteral("light_directional"), QStringLiteral("sun")), add(QStringLiteral("environment"), QStringLiteral("sky")),
         wire(QStringLiteral("clock.time"), QStringLiteral("turn.y")), wire(QStringLiteral("ball.geometry"), QStringLiteral("painted.geometry")),
         wire(QStringLiteral("paint.material"), QStringLiteral("painted.material")),
         wire(QStringLiteral("painted.geometry"), QStringLiteral("spin.geometry")), wire(QStringLiteral("turn.vector"), QStringLiteral("spin.rotate")),
         wire(QStringLiteral("spin.geometry"), QStringLiteral("out.geometry")), wire(QStringLiteral("sun.light"), QStringLiteral("out.light")),
         wire(QStringLiteral("sky.environment"), QStringLiteral("out.environment")), speed});
    QVERIFY2(r.ok(), qPrintable(r.message));
    QCOMPARE(r.created.size(), 8);
    QCOMPARE(r.exposedKeys, QStringList{QStringLiteral("speed")});
    QCOMPARE(parseScene(writeScene(r.doc)).doc, r.doc);
    const CompileResult compiled = compile(r.doc, {});
    QVERIFY(compiled.ok());
    QVERIFY(compiled.warnings.isEmpty());
    QVERIFY(compiled.lua.contains("v.clock = time * params.speed + 0\n"));
}

void TestSceneDoc::refuses_data()
{
    QTest::addColumn<QList<SceneOp>>("ops");
    QTest::addColumn<QString>("code");
    const auto row = [](const char *name, const QList<SceneOp> &ops, const char *code) { QTest::newRow(name) << ops << QString::fromLatin1(code); };
    const auto s = [](const char *text) { return QString::fromLatin1(text); };

    // On top of a = box -> t = transform -> m = merge, n = number (exposed as k) and v = vector.
    row("unknown type", {add(s("teapot"), {})}, "unknown_type");
    row("second output", {add(s("output"), {})}, "bad_args");
    row("bad id", {add(s("box"), s("A"))}, "bad_args");
    row("keyword as id", {add(s("box"), s("end"))}, "bad_args");
    row("taken id", {add(s("box"), s("a"))}, "bad_args");
    row("unknown input", {set(s("a"), {{s("radius"), 1.0}})}, "not_found");
    row("unknown option", {set(s("a"), {}, {{s("preset"), s("gold")}})}, "not_found");
    row("unknown node", {set(s("b"), {})}, "not_found");
    row("text for a number", {set(s("a"), {{s("width"), s("1")}})}, "bad_args");
    row("infinity", {set(s("a"), {{s("width"), std::numeric_limits<double>::infinity()}})}, "bad_args");
    row("NaN", {set(s("a"), {{s("width"), std::nan("")}})}, "bad_args");
    row("fraction for a count", {add(s("sphere"), s("b"), {{s("rings"), 2.5}})}, "bad_args");
    row("beyond the hard range", {add(s("sphere"), s("b"), {{s("rings"), 1}})}, "bad_args");
    row("bad colour", {add(s("color"), s("b"), {{s("color"), s("red")}})}, "bad_args");
    row("colour with alpha", {add(s("color"), s("b"), {{s("color"), s("#ff00ff00")}})}, "bad_args");
    row("short vector", {set(s("t"), {{s("scale"), QVariantList{1.0, 2.0}}})}, "bad_args");
    row("value for a wire", {set(s("t"), {{s("geometry"), 1.0}})}, "bad_args");
    row("bad choice", {add(s("noise"), s("b"), {}, {{s("kind"), s("worley")}})}, "bad_args");
    row("x without y", {moveNode(s("a"), 1.0, {})}, "bad_args");
    row("position out of range", {moveNode(s("a"), 1.0, 2e6)}, "bad_args");
    row("delete the output", {removeNode(s("out"))}, "bad_args");

    row("wire into itself", {wire(s("t.geometry"), s("t.geometry"))}, "cycle");
    row("cycle", {wire(s("m.geometry"), s("t.geometry"))}, "cycle");
    row("vector into a number", {wire(s("v.vector"), s("a.width"))}, "type_mismatch");
    row("geometry into a material", {add(s("set_material"), s("b")), wire(s("a.geometry"), s("b.material"))}, "type_mismatch");
    row("vector into a colour", {add(s("unlit"), s("b")), wire(s("v.vector"), s("b.baseColor"))}, "type_mismatch");
    row("from an input", {wire(s("a.width"), s("t.geometry"))}, "not_found");
    row("into an output", {wire(s("a.geometry"), s("t.nothing"))}, "not_found");
    row("into a missing node", {wire(s("a.geometry"), s("z.geometry"))}, "not_found");
    row("no socket", {wire(s("a"), s("t.geometry"))}, "bad_args");
    row("index on a single input", {wire(s("a.geometry"), s("t.geometry"), 0)}, "bad_args");
    row("negative index", {wire(s("a.geometry"), s("m.geometry"), -1)}, "bad_args");
    row("into an exposed input", {wire(s("v.vector"), s("t.translate")), add(s("number"), s("b")), wire(s("b.value"), s("n.value"))}, "bad_args");
    row("no such wire", {unwire(s("t.scale"))}, "not_found");
    row("wrong wire", {unwire(s("t.geometry"), s("m.geometry"))}, "not_found");
    row("which of two wires", {wire(s("a.geometry"), s("m.geometry")), unwire(s("m.geometry"))}, "bad_args");

    row("expose a wire", {expose(s("t.geometry"))}, "bad_args");
    row("expose a connected input", {wire(s("v.vector"), s("t.scale")), expose(s("t.scale"))}, "bad_args");
    row("expose x of a number", {expose(s("a.width.x"))}, "bad_args");
    row("expose w", {expose(s("t.scale.w"))}, "bad_args");
    row("expose twice as a part", {expose(s("t.scale")), expose(s("t.scale.y"))}, "bad_args");
    row("taken key", {expose(s("a.width"), s("k"))}, "bad_args");
    row("taken by a vector", {expose(s("t.scale"), s("size")), expose(s("a.width"), s("size_x"))}, "bad_args");
    row("reserved key", {expose(s("a.width"), s("u_resolution"))}, "bad_args");
    row("reserved part of a vector", {expose(s("t.scale"), s("u_texture"))}, "bad_args");
    row("keyword as key", {expose(s("a.width"), s("while"))}, "bad_args");
    row("new key for an exposed input", {expose(s("n.value"), s("other"))}, "bad_args");
    SceneOp range = expose(s("a.width"));
    range.min = 5;
    range.max = 5;
    row("empty range", {range}, "bad_args");
    SceneOp beyond = expose(s("s.rings"));
    beyond.max = 9999;
    row("range beyond the input's", {add(s("sphere"), s("s")), beyond}, "bad_args");
    row("unknown key", {unexpose(s("nope"))}, "not_found");
    row("long title", {[&] { SceneOp op = set(s("a"), {}); op.title = QString(81, QLatin1Char('x')); return op; }()}, "limit");
}

void TestSceneDoc::refuses()
{
    QFETCH(QList<SceneOp>, ops);
    QFETCH(QString, code);
    const auto s = [](const char *text) { return QString::fromLatin1(text); };
    const SceneDoc base = must(emptyScene(), {add(s("box"), s("a")), add(s("transform"), s("t")), add(s("merge"), s("m")), add(s("number"), s("n")),
                                              add(s("vector"), s("v")), wire(s("a.geometry"), s("t.geometry")),
                                              wire(s("t.geometry"), s("m.geometry")), expose(s("n.value"), s("k"))});
    const EditResult r = applyOps(base, ops);
    QCOMPARE(r.code, code);
    QCOMPARE(r.opIndex, int(ops.size()) - 1);
    QCOMPARE(r.doc, base);
}

void TestSceneDoc::ids()
{
    const EditResult r = applyOps(emptyScene(), {add(QStringLiteral("sphere"), {}), add(QStringLiteral("sphere"), {}), add(QStringLiteral("light_point"), {}),
                                                 add(QStringLiteral("light_point"), {}), removeNode(QStringLiteral("sphere")), add(QStringLiteral("sphere"), {})});
    QVERIFY(r.ok());
    QStringList ids;
    for (const SceneNode &n : r.doc.nodes)
        ids.append(n.id);
    QCOMPARE(ids, (QStringList{QStringLiteral("light_point"), QStringLiteral("light_point2"), QStringLiteral("out"), QStringLiteral("sphere"), QStringLiteral("sphere2")}));

    QList<SceneOp> many;
    for (int i = 0; i < 500; ++i)
        many.append(add(QStringLiteral("box"), {}));
    const SceneDoc full = must(emptyScene(), many);
    QCOMPARE(applyOps(full, many).code, QStringLiteral("limit"));
    many.append(many.first());
    QCOMPARE(applyOps(emptyScene(), many).code, QStringLiteral("bad_args"));
}

void TestSceneDoc::values()
{
    const QString a = QStringLiteral("a");
    SceneDoc doc = must(emptyScene(), {add(QStringLiteral("sphere"), a, {{QStringLiteral("radius"), 10}, {QStringLiteral("rings"), 24}})});
    QCOMPARE(doc.node(a)->inputs, (QVariantMap{{QStringLiteral("radius"), 10.0}})); // 24 rings is the default
    doc = must(doc, {set(a, {{QStringLiteral("radius"), QVariant()}})});
    QVERIFY(doc.node(a)->inputs.isEmpty());

    // A wire hides the value and does not lose it.
    doc = must(doc, {set(a, {{QStringLiteral("radius"), 10.0}}), add(QStringLiteral("time"), QStringLiteral("t")),
                     wire(QStringLiteral("t.time"), QStringLiteral("a.radius"))});
    QCOMPARE(doc.node(a)->inputs.value(QStringLiteral("radius")).toDouble(), 10.0);

    SceneOp title = set(a, {});
    title.title = QStringLiteral("Tab\there");
    QCOMPARE(must(doc, {title}).node(a)->title, QStringLiteral("Tabhere"));
}

void TestSceneDoc::presetResetsValues()
{
    const QString g = QStringLiteral("g");
    const QString preset = QStringLiteral("preset");
    const SceneDoc doc = must(emptyScene(), {add(QStringLiteral("pbr"), g, {{QStringLiteral("roughness"), 0.9}}, {{preset, QStringLiteral("drift.gold")}})});
    QCOMPARE(must(doc, {set(g, {}, {{preset, QStringLiteral("drift.gold")}})}).node(g)->inputs.size(), 1);
    const SceneDoc chrome = must(doc, {set(g, {{QStringLiteral("ior"), 2.0}}, {{preset, QStringLiteral("drift.chrome")}})});
    QCOMPARE(chrome.node(g)->inputs, (QVariantMap{{QStringLiteral("ior"), 2.0}}));
    // Gold's own roughness is not written.
    QVERIFY(must(doc, {set(g, {{QStringLiteral("roughness"), 0.22}})}).node(g)->inputs.isEmpty());
}

void TestSceneDoc::singleAndListInputs()
{
    const auto s = [](const char *text) { return QString::fromLatin1(text); };
    const SceneDoc doc = must(emptyScene(), {add(s("box"), s("a")), add(s("box"), s("b")), add(s("box"), s("c")), add(s("transform"), s("t")),
                                             wire(s("a.geometry"), s("out.geometry")), wire(s("b.geometry"), s("out.geometry")),
                                             wire(s("c.geometry"), s("out.geometry"), 0), wire(s("a.geometry"), s("t.geometry"))});
    QCOMPARE(sourcesOf(doc, s("out.geometry")), (QStringList{s("c.geometry"), s("a.geometry"), s("b.geometry")}));
    const auto after = [&](const SceneOp &op, const char *to) { return sourcesOf(must(doc, {op}), s(to)); };
    // A second wire replaces the one of a single input.
    QCOMPARE(after(wire(s("b.geometry"), s("t.geometry")), "t.geometry"), QStringList{s("b.geometry")});
    // Connecting again does nothing, and with an index it moves the wire.
    QCOMPARE(must(doc, {wire(s("a.geometry"), s("out.geometry"))}), doc);
    QCOMPARE(after(wire(s("c.geometry"), s("out.geometry"), 1), "out.geometry"), (QStringList{s("a.geometry"), s("c.geometry"), s("b.geometry")}));
    QCOMPARE(after(wire(s("c.geometry"), s("out.geometry"), 99), "out.geometry"), (QStringList{s("a.geometry"), s("b.geometry"), s("c.geometry")}));
    QCOMPARE(after(unwire(s("out.geometry"), s("a.geometry")), "out.geometry"), (QStringList{s("c.geometry"), s("b.geometry")}));
    QVERIFY(after(unwire(s("t.geometry")), "t.geometry").isEmpty());

    QList<SceneOp> lights;
    for (int i = 0; i < 33; ++i) {
        lights.append(add(s("light_point"), QStringLiteral("l%1").arg(i)));
        lights.append(wire(QStringLiteral("l%1.light").arg(i), s("out.light")));
    }
    QCOMPARE(applyOps(doc, lights).code, s("limit"));
    lights.resize(64);
    QVERIFY(applyOps(doc, lights).ok());
}

void TestSceneDoc::exposing()
{
    const auto s = [](const char *text) { return QString::fromLatin1(text); };
    SceneDoc doc = must(emptyScene(), {add(s("sphere"), s("a"), {{s("radius"), 5000.0}}), add(s("pbr"), s("p")), expose(s("a.radius"))});
    ExposedInput e = doc.exposed.first();
    QCOMPARE(e.key, s("radius"));
    QCOMPARE(e.label, s("Radius"));
    QCOMPARE(e.min, 0.0);
    QCOMPARE(e.max, 5000.0); // the soft range, widened to hold the value
    QCOMPARE(e.step, 1.0);

    SceneOp edit = expose(s("a.radius"), {}, s("Size"));
    edit.max = 200;
    edit.group = s("Ball");
    doc = must(doc, {edit, expose(s("p.baseColor"))});
    QCOMPARE(keysOf(doc), (QStringList{s("radius"), s("base_color")}));
    e = doc.exposed.first();
    QCOMPARE(e.label, s("Size"));
    QCOMPARE(e.group, s("Ball"));
    QCOMPARE(e.max, 200.0);
    QVERIFY(!doc.exposed.last().min);
    QCOMPARE(parseScene(writeScene(doc)).doc, doc);

    QVERIFY(must(doc, {unexpose(s("radius")), unexpose(s("base_color"))}).exposed.isEmpty());
}

void TestSceneDoc::exposingVectors()
{
    const auto s = [](const char *text) { return QString::fromLatin1(text); };
    const SceneDoc doc = must(emptyScene(), {add(s("transform"), s("t"), {{s("translate"), QVariantList{0.0, -9000.0, 0.0}}}),
                                             expose(s("t.translate.y"), s("rise")), expose(s("t.scale"), {}, s("Size"))});
    QCOMPARE(parameterKeys(doc, doc.exposed.at(0)), QStringList{s("rise")});
    QCOMPARE(doc.exposed.at(0).min, -9000.0);
    QCOMPARE(doc.exposed.at(0).label, s("Position Y"));
    QCOMPARE(parameterKeys(doc, doc.exposed.at(1)), (QStringList{s("size_x"), s("size_y"), s("size_z")}));
    QCOMPARE(parseScene(writeScene(doc)).doc, doc);
}

void TestSceneDoc::generatedKeys()
{
    const auto s = [](const char *text) { return QString::fromUtf8(text); };
    const auto key = [&](const char *label, const EditContext &context = {}) {
        const EditResult r = applyOps(emptyScene(), {add(s("sphere"), s("a")), expose(s("a.radius"), {}, s(label))}, context);
        return r.ok() ? r.doc.exposed.first().key : r.message;
    };
    QCOMPARE(key("Cage Color"), s("cage_color"));
    QCOMPARE(key("  2nd ball's size!"), s("nd_ball_s_size"));
    QCOMPARE(key("RGB"), s("rgb"));
    QCOMPARE(key("End"), s("end_2"));     // a Lua keyword
    QCOMPARE(key("u time"), s("u_time_2")); // a uniform of the renderer
    QCOMPARE(key("半径"), s("radius"));    // nothing left of the label
    QVERIFY(isValidParameterKey(key(QByteArray(80, 'x').constData())));
    EditContext context;
    context.keyUses.insert(s("size"), 1);
    QCOMPARE(key("Size", context), s("size_2"));

    const SceneDoc twice = must(emptyScene(), {add(s("sphere"), s("a")), add(s("sphere"), s("b")), expose(s("a.radius")), expose(s("b.radius"))});
    QCOMPARE(keysOf(twice), (QStringList{s("radius"), s("radius_2")}));
}

void TestSceneDoc::usedKeys()
{
    const auto s = [](const char *text) { return QString::fromLatin1(text); };
    const SceneDoc doc = must(emptyScene(), {add(s("sphere"), s("a")), add(s("transform"), s("t")), expose(s("a.radius")), expose(s("t.scale"))});
    EditContext context;
    context.keyUses = {{s("radius"), 3}, {s("scale_z"), 1}};
    QCOMPARE(applyOps(doc, {unexpose(s("radius"))}, context).code, s("in_use"));
    QCOMPARE(applyOps(doc, {unexpose(s("scale"))}, context).code, s("in_use"));
    QCOMPARE(applyOps(doc, {removeNode(s("a"))}, context).code, s("in_use"));
    const SceneDoc without = must(doc, {removeNode(s("a"), true), unexpose(s("scale"), true)}, context);
    QVERIFY(without.exposed.isEmpty());
    // Asked for by name, a key that clips still hold values for comes back.
    QCOMPARE(keysOf(must(without, {expose(s("t.rotate.x"), s("radius"))}, context)), QStringList{s("radius")});
}

void TestSceneDoc::removing()
{
    const auto s = [](const char *text) { return QString::fromLatin1(text); };
    const SceneDoc doc = must(emptyScene(), {add(s("box"), s("a")), add(s("transform"), s("t")), wire(s("a.geometry"), s("t.geometry")),
                                             wire(s("t.geometry"), s("out.geometry")), expose(s("t.scale")), expose(s("a.width")), removeNode(s("t"))});
    QVERIFY(doc.links.isEmpty());
    QCOMPARE(keysOf(doc), QStringList{s("width")});
    const EditResult r = applyOps(doc, {add(s("box"), s("b")), expose(s("b.width")), removeNode(s("b"))});
    QVERIFY(r.ok() && r.created.isEmpty() && r.exposedKeys.isEmpty());
}

void TestSceneDoc::scriptSockets()
{
    const auto s = [](const char *text) { return QString::fromLatin1(text); };
    const QVariantList in{scriptSocket(s("shape"), s("geometry")), scriptSocket(s("amount"), s("number")), scriptSocket(s("tint"), s("color"))};
    const QVariantList out{scriptSocket(s("result"), s("geometry"))};
    const SceneDoc doc = must(emptyScene(), {add(s("script"), s("w"), {}, {{s("inputs"), in}, {s("outputs"), out}}), add(s("box"), s("a")), add(s("number"), s("n")),
                                             set(s("w"), {{s("amount"), 4.0}}), wire(s("a.geometry"), s("w.shape")), wire(s("n.value"), s("w.tint")),
                                             wire(s("w.result"), s("out.geometry")), expose(s("w.amount"))});
    QCOMPARE(doc.links.size(), 3);

    const auto change = [&](const QVariantList &inputs) { return set(s("w"), {}, {{s("inputs"), inputs}}); };
    // tint as a vector still takes the number; amount as a switch keeps neither value nor parameter.
    const SceneDoc other = must(doc, {change({scriptSocket(s("shape"), s("points")), scriptSocket(s("amount"), s("bool")), scriptSocket(s("tint"), s("vec3"))})});
    QCOMPARE(other.links.size(), 2);
    QVERIFY(sourcesOf(other, s("w.shape")).isEmpty());
    QVERIFY(other.exposed.isEmpty());
    QVERIFY(other.node(s("w"))->inputs.isEmpty());

    EditContext context;
    context.keyUses.insert(s("amount"), 2);
    QCOMPARE(applyOps(doc, {change({})}, context).code, s("in_use"));
    QVERIFY(applyOps(doc, {set(s("w"), {}, {{s("inputs"), QVariantList()}}, true)}, context).ok());

    const auto refused = [&](const QVariantList &inputs) { return applyOps(doc, {change(inputs)}).code; };
    QCOMPARE(refused({scriptSocket(s("a"), s("number")), scriptSocket(s("a"), s("number"))}), s("bad_args"));
    QCOMPARE(refused({scriptSocket(s("end"), s("number"))}), s("bad_args"));
    QCOMPARE(refused({scriptSocket(s("a) os.exit("), s("number"))}), s("bad_args"));
    QCOMPARE(refused({scriptSocket(s("a"), s("field"))}), s("bad_args"));
    QCOMPARE(refused(QVariantList(17, scriptSocket(s("a"), s("number")))), s("bad_args"));
    QCOMPARE(applyOps(doc, {set(s("w"), {}, {{s("code"), QString(kMaxScriptBytes + 1, QLatin1Char(' '))}})}).code, s("bad_args"));
}

void TestSceneDoc::layout()
{
    const auto s = [](const char *text) { return QString::fromLatin1(text); };
    const SceneDoc doc = must(emptyScene(), {moveNode(s("out"), 1000.0, 100.0), add(s("box"), s("a")), add(s("transform"), s("t")), add(s("sphere"), s("b")),
                                             wire(s("a.geometry"), s("t.geometry")), wire(s("t.geometry"), s("out.geometry")),
                                             wire(s("b.geometry"), s("out.geometry"))});
    const auto at = [&](const char *id) { return QPointF(doc.node(s(id))->x, doc.node(s(id))->y); };
    QCOMPARE(at("t"), QPointF(740, 100));
    QCOMPARE(at("b"), QPointF(740, 320));
    QCOMPARE(at("a"), QPointF(480, 100));
    // What has a place stays there.
    const SceneDoc more = must(doc, {add(s("box"), s("c")), wire(s("c.geometry"), s("out.geometry"))});
    QCOMPARE(more.node(s("c"))->y, 540.0);
    QCOMPARE(more.node(s("a"))->x, 480.0);
}

void TestSceneDoc::sizeOfTheFile()
{
    QList<SceneOp> ops;
    for (int i = 0; i < 17; ++i)
        ops.append(add(QStringLiteral("script"), {}, {}, {{QStringLiteral("code"), QString(kMaxScriptBytes, QLatin1Char(' '))}}));
    const EditResult r = applyOps(emptyScene(), ops);
    QCOMPARE(r.code, QStringLiteral("limit"));
    ops.resize(15);
    QVERIFY(parseScene(writeScene(must(emptyScene(), ops))).ok());
}

// --- registry ---------------------------------------------------------------------------------------

// Defaults are not in the saved files, so changing one here changes scenes people have made. Add a
// node type instead. To accept a deliberate change, run with DRIFT_UPDATE_GOLDENS=1.
void TestSceneDoc::registrySnapshot()
{
    QStringList lines;
    for (const NodeDef &def : allNodeDefs()) {
        lines.append(QStringLiteral("%1 (%2)").arg(def.type, def.category));
        for (const SocketDef &s : def.inputs)
            lines.append(QStringLiteral("  in  ") + socketText(s));
        for (const SocketDef &s : def.outputs)
            lines.append(QStringLiteral("  out ") + s.id + QLatin1Char(' ') + socketTypeName(s.type));
        for (const OptionDef &o : def.options) {
            QStringList choices;
            for (const OptionChoice &c : o.choices)
                choices.append(c.value.toString());
            lines.append(QStringLiteral("  opt %1 = \"%2\" %3").arg(o.id, o.def.toString(), choices.join(QLatin1Char('|'))).trimmed().prepend(QStringLiteral("  ")));
        }
        for (const OptionChoice &c : def.type == QLatin1String("pbr") ? def.options.first().choices : QList<OptionChoice>()) {
            SceneNode n;
            n.type = def.type;
            n.options.insert(QStringLiteral("preset"), c.value);
            QStringList values;
            for (const SocketDef &s : nodeInputs(n))
                values.append(s.id + QLatin1Char('=') + valueText(s.def));
            lines.append(QStringLiteral("  preset %1: %2").arg(c.value.toString(), values.join(QLatin1Char(' '))));
        }
    }
    const QByteArray actual = lines.join(QLatin1Char('\n')).toUtf8() + '\n';
    const QString path = kRoot + QStringLiteral("/registry.txt");
    if (qEnvironmentVariableIsSet("DRIFT_UPDATE_GOLDENS")) {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(actual);
    }
    const QList<QByteArray> expected = readFile(path).split('\n');
    const QList<QByteArray> got = actual.split('\n');
    for (qsizetype i = 0; i < std::max(expected.size(), got.size()); ++i)
        QCOMPARE(got.value(i), expected.value(i));
}

void TestSceneDoc::registryIsConsistent()
{
    const QStringList accents{QStringLiteral("amber"), QStringLiteral("red"),  QStringLiteral("violet"), QStringLiteral("blue"),   QStringLiteral("emerald"),
                              QStringLiteral("pink"),  QStringLiteral("cyan"), QStringLiteral("lime"),   QStringLiteral("orange"), QStringLiteral("indigo")};
    QSet<QString> types;
    for (const NodeDef &def : allNodeDefs()) {
        QVERIFY2(isValidNodeId(def.type) && !types.contains(def.type), qPrintable(def.type));
        types.insert(def.type);
        QCOMPARE(nodeDef(def.type), &def);
        QVERIFY(def.emitLua);
        QVERIFY(!def.label.isEmpty() && !def.description.isEmpty() && !def.category.isEmpty());
        QVERIFY(accents.contains(def.accent));
        QSet<QString> ids;
        for (const SocketDef &s : def.inputs) {
            QVERIFY2(isValidSocketId(s.id) && !ids.contains(s.id), qPrintable(def.type + QLatin1Char('.') + s.id));
            ids.insert(s.id);
            QVERIFY(!s.label.isEmpty());
            if (!s.def.isValid())
                continue;
            QString error;
            const std::optional<QVariant> read = readSocketValue(s, s.def, &error);
            QVERIFY2(read && *read == s.def, qPrintable(def.type + QLatin1Char('.') + s.id + error));
            QVERIFY(s.softMin >= s.min && s.softMax <= s.max && s.softMin < s.softMax && s.step > 0);
        }
        for (const OptionDef &o : def.options) {
            QVERIFY2(!ids.contains(o.id), qPrintable(def.type + QLatin1Char('.') + o.id));
            QVERIFY(checkOption(o, o.def));
        }
    }
    QCOMPARE(types.size(), 55);
}

void TestSceneDoc::everyMaterialParameterHasARange()
{
    const QHash<QString, QString> nodes{{QStringLiteral("drift.pbr"), QStringLiteral("pbr")},
                                        {QStringLiteral("drift.matcap"), QStringLiteral("matcap")},
                                        {QStringLiteral("drift.toon"), QStringLiteral("toon")},
                                        {QStringLiteral("drift.unlit"), QStringLiteral("unlit")},
                                        {QStringLiteral("drift.wireframe"), QStringLiteral("wireframe")},
                                        {QStringLiteral("drift.outline"), QStringLiteral("outline")}};
    for (const drift::ProceduralMaterial &m : drift::proceduralMaterials()) {
        const NodeDef *def = nodeDef(nodes.value(QString::fromLatin1(m.name)));
        QVERIFY2(def, m.name);
        for (const drift::ProceduralMaterialParam &p : m.params) {
            if (p.components == 0)
                continue; // a texture: an option, or set by the glTF node
            const auto s = std::find_if(def->inputs.begin(), def->inputs.end(), [&](const SocketDef &x) { return x.id == QLatin1String(p.name); });
            QVERIFY2(s != def->inputs.end(), qPrintable(QStringLiteral("%1.%2 needs a row in SceneRegistry.cpp").arg(QLatin1String(m.name), QLatin1String(p.name))));
            QCOMPARE(s->type, p.components == 1 ? SocketType::Number : SocketType::Color);
        }
    }
    for (const drift::ProceduralMaterialPreset &p : drift::proceduralMaterialPresets())
        QVERIFY2(checkOption(*nodeDef(QStringLiteral("pbr"))->option(QStringLiteral("preset")), QString::fromLatin1(p.name)), p.name);
}

void TestSceneDoc::presetDefaults()
{
    SceneNode n;
    n.type = QStringLiteral("pbr");
    n.options.insert(QStringLiteral("preset"), QStringLiteral("drift.neon"));
    // {1.6, 0.1, 0.7} is brighter than a colour can be.
    QCOMPARE(nodeInput(n, QStringLiteral("emissive"))->def, QVariant(QStringLiteral("#ff1070")));
    QCOMPARE(nodeInput(n, QStringLiteral("emission"))->def, QVariant(1.6));
    QCOMPARE(nodeInput(n, QStringLiteral("roughness"))->def, QVariant(0.5));
    n.options.insert(QStringLiteral("preset"), QStringLiteral("drift.gold"));
    QCOMPARE(nodeInput(n, QStringLiteral("baseColor"))->def, QVariant(QStringLiteral("#ffbd66")));
    QCOMPARE(nodeInput(n, QStringLiteral("metallic"))->def, QVariant(1.0));
}

QTEST_APPLESS_MAIN(TestSceneDoc)
#include "tst_scenedoc.moc"
