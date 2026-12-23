#include "app/scenegraph/SceneGraphMapping.h"
#include "app/scenegraph/SceneRegistry.h"

#include <QtTest>

#include <algorithm>

using namespace drift::scenegraph;

namespace {

SceneDoc defaults()
{
    return defaultScene();
}

const NodeItem *item(const QList<NodeItem> &items, const QString &id)
{
    const auto it = std::find_if(items.cbegin(), items.cend(), [&](const NodeItem &n) { return n.nodeId == id; });
    return it == items.cend() ? nullptr : &*it;
}

QStringList portIds(const QList<NodePortView> &ports)
{
    QStringList out;
    for (const NodePortView &p : ports)
        out << p.id;
    return out;
}

SceneDoc applied(const SceneDoc &doc, const QList<SceneOp> &ops)
{
    const EditResult result = applyOps(doc, ops);
    if (!result.ok())
        qWarning("%s", qPrintable(result.message));
    return result.doc;
}

} // namespace

class TestSceneGraphMapping : public QObject
{
    Q_OBJECT

private slots:
    void listInputsShowOneFreePort();
    void listPortsAreOnlyInTheMapping();
    void numberConnectsToVectorAndColor();
    void unreachableNodesAreDimmed();
    void cyclesAreRefused();
    void pasteKeepsWiresWithNewIds();
    void outputIsNeitherRemovedNorCopied();
    void reorderKeepsKeys();
    void catalogHasNoOutput();
};

void TestSceneGraphMapping::listInputsShowOneFreePort()
{
    const QList<NodeItem> items = nodeItems(defaults(), {});
    const NodeItem *out = item(items, QStringLiteral("out"));
    QVERIFY(out);
    const QStringList ids = portIds(out->inputs);
    QVERIFY(ids.contains(QStringLiteral("geometry#0")));
    QVERIFY(ids.contains(QStringLiteral("geometry#1")));
    QVERIFY(!ids.contains(QStringLiteral("geometry#2")));
    QVERIFY(ids.contains(QStringLiteral("light#1")));
    QVERIFY(!out->deletable);
}

void TestSceneGraphMapping::listPortsAreOnlyInTheMapping()
{
    const SceneDoc doc = defaults();
    const QList<EdgeItem> edges = edgeItems(doc);
    const auto wire = std::find_if(edges.cbegin(), edges.cend(),
                                   [](const EdgeItem &e) { return e.fromNode == QLatin1String("spin"); });
    QVERIFY(wire != edges.cend());
    QCOMPARE(wire->toPort, QStringLiteral("geometry#0"));

    const QList<SceneOp> ops = disconnectOps(doc, QStringLiteral("out"), QStringLiteral("geometry#0"));
    QCOMPARE(ops.size(), 1);
    QCOMPARE(ops.first().to, QStringLiteral("out.geometry"));
    QCOMPARE(ops.first().from, QStringLiteral("spin.geometry"));
    QVERIFY(disconnectOps(doc, QStringLiteral("out"), QStringLiteral("geometry#1")).isEmpty());

    const SceneOp connect = connectOp(QStringLiteral("ball"), QStringLiteral("geometry"), QStringLiteral("out"),
                                      QStringLiteral("geometry#1"));
    QCOMPARE(connect.to, QStringLiteral("out.geometry"));
    QCOMPARE(connect.index.value_or(-1), 1);
}

void TestSceneGraphMapping::numberConnectsToVectorAndColor()
{
    QVERIFY(portsCompatible(QStringLiteral("float"), QStringLiteral("float")));
    QVERIFY(portsCompatible(QStringLiteral("float"), QStringLiteral("vec3")));
    QVERIFY(portsCompatible(QStringLiteral("float"), QStringLiteral("color")));
    QVERIFY(!portsCompatible(QStringLiteral("vec3"), QStringLiteral("float")));
    QVERIFY(!portsCompatible(QStringLiteral("geometry"), QStringLiteral("material")));
    QVERIFY(portsCompatible(portType(SocketType::Points), portType(SocketType::Clones)));
    QVERIFY(!portsCompatible(portType(SocketType::Clones), portType(SocketType::Points)));
    QVERIFY(!portsCompatible(portType(SocketType::Clones), portType(SocketType::Geometry)));
    QVERIFY(!portsCompatible(portType(SocketType::Number), portType(SocketType::Field)));
    QVERIFY(canWire(defaults(), QStringLiteral("clock"), QStringLiteral("time"), QStringLiteral("spin"),
                    QStringLiteral("scale")));
}

void TestSceneGraphMapping::unreachableNodesAreDimmed()
{
    SceneDoc doc = defaults();
    QVERIFY(unreachableNodes(doc).isEmpty());
    doc = applied(doc, disconnectOps(doc, QStringLiteral("painted"), QStringLiteral("material")));
    QCOMPARE(unreachableNodes(doc), QSet<QString>{QStringLiteral("paint")});
    const QList<NodeItem> items = nodeItems(doc, {});
    QVERIFY(item(items, QStringLiteral("paint"))->dimmed);
    QVERIFY(!item(items, QStringLiteral("ball"))->dimmed);
}

void TestSceneGraphMapping::cyclesAreRefused()
{
    const SceneDoc doc = defaults();
    QVERIFY(!canWire(doc, QStringLiteral("spin"), QStringLiteral("geometry"), QStringLiteral("painted"),
                     QStringLiteral("geometry")));
    QVERIFY(!canWire(doc, QStringLiteral("spin"), QStringLiteral("geometry"), QStringLiteral("spin"),
                     QStringLiteral("geometry")));
}

void TestSceneGraphMapping::pasteKeepsWiresWithNewIds()
{
    const SceneDoc doc = defaults();
    const Copied copied = copyNodes(doc, {QStringLiteral("ball"), QStringLiteral("painted")});
    QCOMPARE(copied.nodes.size(), 2);
    QCOMPARE(copied.links.size(), 1);
    QStringList created;
    const SceneDoc next = applied(doc, pasteOps(doc, copied, 30, 30, &created));
    QCOMPARE(created.size(), 2);
    QCOMPARE(next.nodes.size(), doc.nodes.size() + 2);
    QCOMPARE(next.links.size(), doc.links.size() + 1);
}

void TestSceneGraphMapping::outputIsNeitherRemovedNorCopied()
{
    const SceneDoc doc = defaults();
    QVERIFY(removeOps(doc, {QStringLiteral("out")}, false).isEmpty());
    QVERIFY(copyNodes(doc, {QStringLiteral("out")}).nodes.isEmpty());
}

void TestSceneGraphMapping::reorderKeepsKeys()
{
    const SceneDoc doc = defaults();
    const SceneDoc next = applied(doc, reorderExposedOps(doc, QStringLiteral("tint"), -2));
    QCOMPARE(next.exposed.size(), 3);
    QCOMPARE(next.exposed.at(0).key, QStringLiteral("tint"));
    QCOMPARE(next.exposed.at(1).key, QStringLiteral("radius"));
    QCOMPARE(next.exposed.at(1).max, doc.exposed.at(0).max);
    QVERIFY(reorderExposedOps(doc, QStringLiteral("radius"), -1).isEmpty());
}

void TestSceneGraphMapping::catalogHasNoOutput()
{
    const auto entries = catalogEntries();
    QVERIFY(!entries.isEmpty());
    for (const auto &entry : entries) {
        QVERIFY(entry.type != QLatin1String("output"));
        QVERIFY(!entry.category.isEmpty());
        QVERIFY(!entry.keywords.isEmpty() || nodeDef(entry.type)->keywords.isEmpty());
        for (const auto &ports : {entry.inputs, entry.outputs}) {
            for (const auto &port : ports)
                QVERIFY2(!portTypeLabel(port.type).isEmpty(), qPrintable(entry.type + QLatin1Char('.') + port.id));
        }
    }
}

QTEST_APPLESS_MAIN(TestSceneGraphMapping)

#include "tst_scenegraphmapping.moc"
