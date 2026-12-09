#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "core/base/Json.h"
#include "core/base/Time.h"

#include <optional>

// Not an anonymous namespace: Glaze's member-name reflection needs types with linkage (clang
// rejects internal-linkage aggregates).
namespace tst_json {

struct Everything
{
    QString name;
    QByteArray bytes;
    QStringList tags;
    QList<int> counts;
    QVector<double> weights;
    QMap<QString, int> byName;
    QHash<QString, QString> labels;
    QMap<drift::TimeUs, double> keyframes;
    QColor color;
    QPointF point;
    QSizeF size;
    QRectF rect;
    QVector3D vec;
    QDateTime when;
    QVariant any;
    QVariantMap anyMap;
    QVariantList anyList;
    std::optional<QString> note;
};

struct Optional
{
    int id = 0;
    std::optional<QString> note;
    std::optional<QPointF> at;
};

struct Described
{
    QString title;
    double opacity = 1.0;
    QColor color;
};

} // namespace tst_json

using namespace tst_json;

namespace {

template <class T>
T roundTrip(const T &value, QByteArray *json = nullptr)
{
    const QByteArray written = drift::json::write(value);
    if (json)
        *json = written;
    const auto read = drift::json::read<T>(written);
    if (!read) {
        qWarning().noquote() << read.error();
        return T{};
    }
    return *read;
}

} // namespace

template <>
struct glz::json_schema<tst_json::Described>
{
    schema title{.description = "Shown in the header"};
    schema opacity{.description = "0 is transparent", .minimum = 0.0, .maximum = 1.0};
};

class TestJson : public QObject
{
    Q_OBJECT

private slots:
    void strings()
    {
        QByteArray json;
        const QString s = QStringLiteral("héllo \"wörld\" ✓");
        QCOMPARE(roundTrip(s, &json), s);
        QCOMPARE(json, QByteArray("\"héllo \\\"wörld\\\" ✓\""));

        const QByteArray b("raw\nbytes");
        QCOMPARE(roundTrip(b, &json), b);
        QCOMPARE(json, QByteArray("\"raw\\nbytes\""));

        const QStringList list{QStringLiteral("a"), QStringLiteral("b")};
        QCOMPARE(roundTrip(list, &json), list);
        QCOMPARE(json, QByteArray(R"(["a","b"])"));
    }

    void lists()
    {
        const QList<int> ints{1, 2, 3};
        QCOMPARE(roundTrip(ints), ints);
        const QVector<double> doubles{0.5, -1.25};
        QCOMPARE(roundTrip(doubles), doubles);
    }

    void maps()
    {
        QByteArray json;
        const QMap<QString, int> m{{QStringLiteral("b"), 2}, {QStringLiteral("a"), 1}};
        QCOMPARE(roundTrip(m, &json), m);
        QCOMPARE(json, QByteArray(R"({"a":1,"b":2})"));

        const QHash<QString, double> h{{QStringLiteral("z"), 1.5}, {QStringLiteral("y"), 2.0}, {QStringLiteral("x"), 3.0}};
        QCOMPARE(roundTrip(h, &json), h);
        QCOMPARE(json, QByteArray(R"({"x":3,"y":2,"z":1.5})"));

        const QMap<drift::TimeUs, QString> t{{10, QStringLiteral("ten")}, {9, QStringLiteral("nine")},
                                             {-1'000'000'000'000, QStringLiteral("neg")}};
        QCOMPARE(roundTrip(t, &json), t);
        QCOMPARE(json, QByteArray(R"({"-1000000000000":"neg","9":"nine","10":"ten"})"));

        QVERIFY((!drift::json::read<QMap<drift::TimeUs, int>>(R"({"x":1})")));
    }

    void colour()
    {
        QByteArray json;
        const QColor c(0x12, 0x34, 0x56, 0x78);
        QCOMPARE(roundTrip(c, &json), c);
        QCOMPARE(json, QByteArray("\"#78123456\""));

        const auto rgb = drift::json::read<QColor>("\"#abcdef\"");
        QVERIFY(rgb);
        QCOMPARE(*rgb, QColor(0xab, 0xcd, 0xef));

        for (const char *bad : {"\"red\"", "\"#abc\"", "\"#gg0000\"", "\"abcdef0\"", "16711680"}) {
            const auto r = drift::json::read<QColor>(QByteArrayView(bad));
            QVERIFY2(!r, bad);
        }
        const auto r = drift::json::read<QColor>("\"#zzzzzz\"");
        QVERIFY(!r);
        QVERIFY2(r.error().contains(QLatin1String("#aarrggbb")), qPrintable(r.error()));
    }

    void geometry()
    {
        QByteArray json;
        QCOMPARE(roundTrip(QPointF(1.5, -2), &json), QPointF(1.5, -2));
        QCOMPARE(json, QByteArray("[1.5,-2]"));
        QCOMPARE(roundTrip(QSizeF(1920, 1080), &json), QSizeF(1920, 1080));
        QCOMPARE(json, QByteArray("[1920,1080]"));
        QCOMPARE(roundTrip(QRectF(0.1, 0.2, 0.5, 0.25), &json), QRectF(0.1, 0.2, 0.5, 0.25));
        QCOMPARE(json, QByteArray("[0.1,0.2,0.5,0.25]"));
        QCOMPARE(roundTrip(QVector3D(0.1f, 2, -3), &json), QVector3D(0.1f, 2, -3));
        QCOMPARE(json, QByteArray("[0.1,2,-3]"));

        QVERIFY(!drift::json::read<QPointF>("[1]"));
        QVERIFY(!drift::json::read<QPointF>("[1,2,3]"));
        QVERIFY(!drift::json::read<QPointF>(R"({"x":1,"y":2})"));
    }

    void dateTime()
    {
        QByteArray json;
        const QDateTime utc(QDate(2026, 3, 4), QTime(5, 6, 7, 89), QTimeZone::UTC);
        QCOMPARE(roundTrip(utc, &json), utc);
        QCOMPARE(json, QByteArray(R"("2026-03-04T05:06:07.089Z")"));

        const QDateTime offset(QDate(2026, 3, 4), QTime(7, 6, 7, 89), QTimeZone::fromSecondsAheadOfUtc(7200));
        QCOMPARE(roundTrip(offset, &json), utc);
        QCOMPARE(json, QByteArray(R"("2026-03-04T05:06:07.089Z")"));

        QCOMPARE(roundTrip(QDateTime(), &json), QDateTime());
        QCOMPARE(json, QByteArray(R"("")"));
        QVERIFY(!drift::json::read<QDateTime>(R"("yesterday")"));
    }

    void variant()
    {
        QByteArray json;
        const QVariantMap nested{{QStringLiteral("n"), QVariant::fromValue(nullptr)},
                                 {QStringLiteral("b"), true},
                                 {QStringLiteral("i"), qlonglong(9'007'199'254'740'993)},
                                 {QStringLiteral("d"), 0.25},
                                 {QStringLiteral("s"), QStringLiteral("x")},
                                 {QStringLiteral("l"), QVariantList{1, QStringLiteral("two")}}};
        const QVariant v = nested;
        const QVariant back = roundTrip(v, &json);
        QCOMPARE(json, QByteArray(R"({"b":true,"d":0.25,"i":9007199254740993,"l":[1,"two"],"n":null,"s":"x"})"));
        const QVariantMap m = back.toMap();
        QCOMPARE(m.value(QStringLiteral("n")).typeId(), int(QMetaType::Nullptr));
        QCOMPARE(m.value(QStringLiteral("b")), QVariant(true));
        QCOMPARE(m.value(QStringLiteral("i")).typeId(), int(QMetaType::LongLong));
        QCOMPARE(m.value(QStringLiteral("i")).toLongLong(), qlonglong(9'007'199'254'740'993));
        QCOMPARE(m.value(QStringLiteral("d")).typeId(), int(QMetaType::Double));
        QCOMPARE(m.value(QStringLiteral("d")).toDouble(), 0.25);
        QCOMPARE(m.value(QStringLiteral("s")), QVariant(QStringLiteral("x")));
        QCOMPARE(m.value(QStringLiteral("l")).toList(), (QVariantList{qlonglong(1), QStringLiteral("two")}));

        QCOMPARE(roundTrip(nested), back.toMap());
        const QVariantList list{1.5, QStringLiteral("s"), QVariantMap{{QStringLiteral("k"), false}}};
        QCOMPARE(roundTrip(list, &json), list);
        QCOMPARE(json, QByteArray(R"([1.5,"s",{"k":false}])"));

        const QVariantHash hash{{QStringLiteral("b"), 2}, {QStringLiteral("a"), 1}};
        QCOMPARE(drift::json::write(QVariant(hash)), QByteArray(R"({"a":1,"b":2})"));
        QCOMPARE(drift::json::write(QVariant(QStringList{QStringLiteral("a")})), QByteArray(R"(["a"])"));
        QCOMPARE(drift::json::write(QVariant()), QByteArray("null"));
    }

    void everything()
    {
        Everything e;
        e.name = QStringLiteral("clip");
        e.bytes = "abc";
        e.tags = {QStringLiteral("t1"), QStringLiteral("t2")};
        e.counts = {1, 2};
        e.weights = {0.5};
        e.byName = {{QStringLiteral("a"), 1}};
        e.labels = {{QStringLiteral("k"), QStringLiteral("v")}};
        e.keyframes = {{0, 0.0}, {1'000'000, 1.0}};
        e.color = QColor(Qt::red);
        e.point = {1, 2};
        e.size = {3, 4};
        e.rect = {5, 6, 7, 8};
        e.vec = {1, 2, 3};
        e.when = QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5, 6), QTimeZone::UTC);
        e.any = 42;
        e.anyMap = {{QStringLiteral("x"), QStringLiteral("y")}};
        e.anyList = {true, QStringLiteral("z")};
        e.note = QStringLiteral("hi");

        const QByteArray pretty = drift::json::write(e, true);
        QVERIFY2(pretty.contains("\n    \"name\": \"clip\""), pretty.constData());
        const auto back = drift::json::read<Everything>(pretty);
        QVERIFY2(back, back ? "" : qPrintable(back.error()));
        QCOMPARE(back->name, e.name);
        QCOMPARE(back->bytes, e.bytes);
        QCOMPARE(back->tags, e.tags);
        QCOMPARE(back->counts, e.counts);
        QCOMPARE(back->weights, e.weights);
        QCOMPARE(back->byName, e.byName);
        QCOMPARE(back->labels, e.labels);
        QCOMPARE(back->keyframes, e.keyframes);
        QCOMPARE(back->color, e.color);
        QCOMPARE(back->point, e.point);
        QCOMPARE(back->size, e.size);
        QCOMPARE(back->rect, e.rect);
        QCOMPARE(back->vec, e.vec);
        QCOMPARE(back->when, e.when);
        QCOMPARE(back->any.toLongLong(), 42);
        QCOMPARE(back->anyMap, e.anyMap);
        QCOMPARE(back->anyList, e.anyList);
        QCOMPARE(back->note, e.note);
        QCOMPARE(drift::json::write(*back), drift::json::write(e));
    }

    void optionalSkipped()
    {
        Optional o;
        o.id = 3;
        QCOMPARE(drift::json::write(o), QByteArray(R"({"id":3})"));
        o.at = QPointF(1, 2);
        QCOMPARE(drift::json::write(o), QByteArray(R"({"id":3,"at":[1,2]})"));

        const auto missing = drift::json::read<Optional>(R"({"id":4})");
        QVERIFY(missing);
        QVERIFY(!missing->note);
        const auto present = drift::json::read<Optional>(R"({"id":4,"note":"n"})");
        QVERIFY(present);
        QCOMPARE(present->note, std::optional<QString>(QStringLiteral("n")));
    }

    void unknownKeyRejected()
    {
        const auto r = drift::json::read<Optional>("{\"id\": 1,\n \"bogus\": 2}");
        QVERIFY(!r);
        qInfo().noquote() << "unknown key error:" << r.error();
        QVERIFY2(r.error().contains(QLatin1String("unknown_key")), qPrintable(r.error()));
        QVERIFY2(r.error().contains(QLatin1String("bogus")), qPrintable(r.error()));
        QVERIFY2(r.error().contains(QLatin1Char('2')), qPrintable(r.error())); // line number
    }

    void tolerantReadSkipsUnknownKeys()
    {
        const auto r = drift::json::readTolerant<Optional>(R"({"id":1,"bogus":{"a":[1,2]},"note":"n"})");
        QVERIFY2(r, r ? "" : qPrintable(r.error()));
        QCOMPARE(r->id, 1);
        QCOMPARE(r->note, std::optional<QString>(QStringLiteral("n")));
        QVERIFY(!drift::json::readTolerant<Optional>(R"({"id":"three"})"));
    }

    void malformed()
    {
        const auto wrongType = drift::json::read<Optional>(R"({"id":"three"})");
        QVERIFY(!wrongType);
        qInfo().noquote() << "wrong type error:" << wrongType.error();

        const auto badColour = drift::json::read<Described>(R"({"title":"t","color":"blue"})");
        QVERIFY(!badColour);
        qInfo().noquote() << "bad colour error:" << badColour.error();
        QVERIFY2(badColour.error().contains(QLatin1String("constraint_violated")), qPrintable(badColour.error()));

        QVERIFY(!drift::json::read<Optional>("{\"id\":1"));
        QVERIFY(!drift::json::read<Optional>(R"({"id":1} x)"));
        QVERIFY(!drift::json::read<Optional>(""));
        QVERIFY(!drift::json::read<QString>("42"));
        QVERIFY(!drift::json::read<QStringList>(R"(["a",1])"));

        // A view into a larger buffer must not be read past its end.
        const QByteArray buffer = R"({"id":5}{"id":6})";
        const auto first = drift::json::read<Optional>(QByteArrayView(buffer).first(8));
        QVERIFY2(first, first ? "" : qPrintable(first.error()));
        QCOMPARE(first->id, 5);
    }

    void schema()
    {
        const auto s = glz::write_json_schema<Everything>();
        QVERIFY(s);
        const QJsonObject root = QJsonDocument::fromJson(QByteArray::fromStdString(*s)).object();
        const QJsonObject props = root.value(QStringLiteral("properties")).toObject();
        const QJsonObject defs = root.value(QStringLiteral("$defs")).toObject();
        // Fields may be inlined or a $ref into $defs; resolve either way.
        const auto resolve = [&](const QString &field) {
            QJsonObject o = props.value(field).toObject();
            if (o.contains(QStringLiteral("anyOf"))) // std::optional: [schema, {"type": "null"}]
                o = o.value(QStringLiteral("anyOf")).toArray().first().toObject();
            const QString ref = o.value(QStringLiteral("$ref")).toString();
            if (!ref.isEmpty())
                o = defs.value(ref.section(QLatin1Char('/'), -1)).toObject();
            return o;
        };
        const auto typeOf = [&](const QString &field) {
            const QJsonValue t = resolve(field).value(QStringLiteral("type"));
            return t.isArray() ? t.toArray().first().toString() : t.toString();
        };
        QCOMPARE(typeOf(QStringLiteral("name")), QStringLiteral("string"));
        QCOMPARE(typeOf(QStringLiteral("bytes")), QStringLiteral("string"));
        QCOMPARE(typeOf(QStringLiteral("tags")), QStringLiteral("array"));
        QCOMPARE(typeOf(QStringLiteral("counts")), QStringLiteral("array"));
        QCOMPARE(typeOf(QStringLiteral("byName")), QStringLiteral("object"));
        QCOMPARE(typeOf(QStringLiteral("labels")), QStringLiteral("object"));
        QCOMPARE(typeOf(QStringLiteral("keyframes")), QStringLiteral("object"));
        QCOMPARE(typeOf(QStringLiteral("color")), QStringLiteral("string"));
        QCOMPARE(typeOf(QStringLiteral("point")), QStringLiteral("array"));
        QCOMPARE(resolve(QStringLiteral("point")).value(QStringLiteral("maxItems")).toInt(), 2);
        QCOMPARE(typeOf(QStringLiteral("rect")), QStringLiteral("array"));
        QCOMPARE(typeOf(QStringLiteral("vec")), QStringLiteral("array"));
        QCOMPARE(typeOf(QStringLiteral("when")), QStringLiteral("string"));
        QCOMPARE(typeOf(QStringLiteral("note")), QStringLiteral("string"));
        QCOMPARE(resolve(QStringLiteral("any")).value(QStringLiteral("type")).toArray().size(), 6);
        QCOMPARE(typeOf(QStringLiteral("anyMap")), QStringLiteral("object"));
        QCOMPARE(typeOf(QStringLiteral("anyList")), QStringLiteral("array"));
        QCOMPARE(defs.keys(), (QStringList{QStringLiteral("QString"), QStringLiteral("QVariant"), QStringLiteral("double"),
                                           QStringLiteral("int32_t")}));

        const auto d = glz::write_json_schema<Described>();
        QVERIFY(d);
        const QJsonObject dprops =
            QJsonDocument::fromJson(QByteArray::fromStdString(*d)).object().value(QStringLiteral("properties")).toObject();
        const QJsonObject opacity = dprops.value(QStringLiteral("opacity")).toObject();
        // Numbers stay a $ref to their $defs range; the field's own metadata sits beside it.
        QCOMPARE(opacity.value(QStringLiteral("$ref")).toString(), QStringLiteral("#/$defs/double"));
        QCOMPARE(opacity.value(QStringLiteral("minimum")).toDouble(), 0.0);
        QCOMPARE(opacity.value(QStringLiteral("maximum")).toDouble(), 1.0);
        QCOMPARE(opacity.value(QStringLiteral("description")).toString(), QStringLiteral("0 is transparent"));
        QCOMPARE(dprops.value(QStringLiteral("title")).toObject().value(QStringLiteral("description")).toString(),
                 QStringLiteral("Shown in the header"));
    }
};

QTEST_GUILESS_MAIN(TestJson)
#include "tst_json.moc"
