#include <QtTest>

#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "app/mcp/GadgetJson.h"
#include "app/qmldata/KeyValueEntry.h"

namespace {

struct Point
{
    Q_GADGET
    Q_PROPERTY(double t MEMBER t FINAL)
    Q_PROPERTY(double value MEMBER value FINAL)
public:
    double t = 0.0;
    double value = 0.0;
    bool operator==(const Point &) const = default;
};

struct Track
{
    Q_GADGET
    Q_CLASSINFO("DriftJsonKey", "prop")
    Q_PROPERTY(QString prop MEMBER prop FINAL)
    Q_PROPERTY(QList<Point> points MEMBER points FINAL)
public:
    QString prop;
    QList<Point> points;
    bool operator==(const Track &) const = default;
};

struct Inner
{
    Q_GADGET
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
public:
    QString label;
    int count = 0;
    bool operator==(const Inner &) const = default;
};

enum class Kind { Video, Text };

struct Row
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString kind READ kindName FINAL)
    Q_PROPERTY(double start READ start FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(qint64 bytes MEMBER bytes FINAL)
    Q_PROPERTY(double opacity MEMBER opacity FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(QStringList tags MEMBER tags FINAL)
    Q_PROPERTY(QColor color MEMBER color FINAL)
    Q_PROPERTY(Inner inner MEMBER inner FINAL)
    Q_PROPERTY(QList<Inner> list MEMBER list FINAL)
    Q_PROPERTY(QList<Inner> empty MEMBER empty FINAL)
    Q_PROPERTY(QList<Track> keyframes MEMBER keyframes FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> params MEMBER params FINAL)
public:
    QString id;
    Kind kindValue = Kind::Text;
    qint64 startUs = 1'500'000;
    int width = 1920;
    qint64 bytes = qint64(1) << 40;
    double opacity = 0.25;
    bool enabled = true;
    QStringList tags;
    QColor color;
    Inner inner;
    QList<Inner> list;
    QList<Inner> empty;
    QList<Track> keyframes;
    QList<drift::KeyValueEntry> params;

    QString kindName() const { return kindValue == Kind::Text ? QStringLiteral("text") : QStringLiteral("video"); }
    double start() const { return double(startUs) / 1e6; }
    bool operator==(const Row &) const = default;
};

QByteArray compact(const QVariantMap &map)
{
    return QJsonDocument(QJsonObject::fromVariantMap(map)).toJson(QJsonDocument::Compact);
}

QByteArray compact(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

Row sampleRow()
{
    Row row;
    row.id = QStringLiteral("c1");
    row.tags = {QStringLiteral("a"), QStringLiteral("b")};
    row.color = QColor(QStringLiteral("#ff8000"));
    row.inner = {QStringLiteral("in"), 3};
    row.list = {{QStringLiteral("x"), 1}, {QStringLiteral("y"), 2}};
    row.keyframes = {{QStringLiteral("opacity"), {{0.0, 1.0}, {0.5, 0.25}}},
                     {QStringLiteral("rotation"), {{1.0, 90.0}}}};
    row.params = {{QStringLiteral("amount"), 0.5}, {QStringLiteral("mode"), QStringLiteral("soft")}};
    return row;
}

} // namespace

class GadgetJsonTest : public QObject
{
    Q_OBJECT

private slots:
    void matchesHandBuiltMap();
    void emptyKeyedListIsEmptyObject();
    void patchWritesOnlyPresentKeys();
};

// The map a producer would have built by hand for the same row: the serializer must give the
// same bytes, which is what keeps MCP output unchanged when a producer moves to a gadget.
void GadgetJsonTest::matchesHandBuiltMap()
{
    const Row row = sampleRow();
    const QVariantMap expected{
        {QStringLiteral("id"), QStringLiteral("c1")},
        {QStringLiteral("kind"), QStringLiteral("text")},
        {QStringLiteral("start"), 1.5},
        {QStringLiteral("width"), 1920},
        {QStringLiteral("bytes"), qint64(1) << 40},
        {QStringLiteral("opacity"), 0.25},
        {QStringLiteral("enabled"), true},
        {QStringLiteral("tags"), QStringList{QStringLiteral("a"), QStringLiteral("b")}},
        {QStringLiteral("color"), QColor(QStringLiteral("#ff8000"))},
        {QStringLiteral("inner"), QVariantMap{{QStringLiteral("label"), QStringLiteral("in")}, {QStringLiteral("count"), 3}}},
        {QStringLiteral("list"),
         QVariantList{QVariantMap{{QStringLiteral("label"), QStringLiteral("x")}, {QStringLiteral("count"), 1}},
                      QVariantMap{{QStringLiteral("label"), QStringLiteral("y")}, {QStringLiteral("count"), 2}}}},
        {QStringLiteral("empty"), QVariantList{}},
        {QStringLiteral("keyframes"),
         QVariantMap{{QStringLiteral("opacity"),
                      QVariantMap{{QStringLiteral("points"),
                                   QVariantList{QVariantMap{{QStringLiteral("t"), 0.0}, {QStringLiteral("value"), 1.0}},
                                                QVariantMap{{QStringLiteral("t"), 0.5}, {QStringLiteral("value"), 0.25}}}}}},
                     {QStringLiteral("rotation"),
                      QVariantMap{{QStringLiteral("points"),
                                   QVariantList{QVariantMap{{QStringLiteral("t"), 1.0}, {QStringLiteral("value"), 90.0}}}}}}}},
        {QStringLiteral("params"),
         QVariantMap{{QStringLiteral("amount"), QVariantMap{{QStringLiteral("value"), 0.5}}},
                     {QStringLiteral("mode"), QVariantMap{{QStringLiteral("value"), QStringLiteral("soft")}}}}},
    };
    const QByteArray got = compact(drift::mcp::gadgetToJson(row));
    QCOMPARE(got, compact(expected));
    QCOMPARE(compact(drift::mcp::gadgetToVariant(row).toMap()), got);
    QVERIFY(got.contains("\"color\":\"#ff8000\""));
    QVERIFY(got.contains("\"bytes\":1099511627776"));
}

void GadgetJsonTest::emptyKeyedListIsEmptyObject()
{
    Row row;
    const QJsonObject json = drift::mcp::gadgetToJson(row);
    QVERIFY(json.value(QStringLiteral("keyframes")).isObject());
    QVERIFY(json.value(QStringLiteral("keyframes")).toObject().isEmpty());
    QVERIFY(json.value(QStringLiteral("params")).isObject());
    QVERIFY(json.value(QStringLiteral("empty")).isArray());
    QVERIFY(json.value(QStringLiteral("empty")).toArray().isEmpty());
}

void GadgetJsonTest::patchWritesOnlyPresentKeys()
{
    Row row = sampleRow();
    const Row before = row;
    drift::mcp::gadgetPatchFromJson(&Row::staticMetaObject, &row,
                                    QJsonObject{{QStringLiteral("width"), 1280},
                                                {QStringLiteral("opacity"), 0.75},
                                                {QStringLiteral("color"), QStringLiteral("#0000ff")},
                                                {QStringLiteral("inner"), QJsonObject{{QStringLiteral("count"), 9}}},
                                                {QStringLiteral("unknown"), 1}});
    QCOMPARE(row.width, 1280);
    QCOMPARE(row.opacity, 0.75);
    QCOMPARE(row.color, QColor(Qt::blue));
    QCOMPARE(row.inner.count, 9);
    // Keys the patch leaves out keep their value, inside a nested gadget too.
    QCOMPARE(row.inner.label, QStringLiteral("in"));
    QCOMPARE(row.id, before.id);
    QCOMPARE(row.bytes, before.bytes);
    QCOMPARE(row.enabled, before.enabled);
    QCOMPARE(row.tags, before.tags);
    QCOMPARE(row.list, before.list);
    QCOMPARE(row.keyframes, before.keyframes);

    drift::mcp::gadgetPatchFromJson(&Row::staticMetaObject, &row, {});
    Row expected = before;
    expected.width = 1280;
    expected.opacity = 0.75;
    expected.color = QColor(Qt::blue);
    expected.inner.count = 9;
    QCOMPARE(row, expected);
}

QTEST_GUILESS_MAIN(GadgetJsonTest)
#include "tst_gadgetjson.moc"
