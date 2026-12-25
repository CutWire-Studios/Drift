#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaProperty>

#include "app/editor/EffectCatalogViews.h"
#include "app/editor/EffectViews.h"
#include "app/editor/ExportGadgets.h"
#include "app/editor/MaskView.h"
#include "app/editor/TextStyleViews.h"
#include "app/editor/TimelineViews.h"
#include "app/mcp/ViewJson.h"

namespace {

QByteArray compact(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

template<typename T>
QStringList propertyNames()
{
    const QMetaObject &meta = T::staticMetaObject;
    QStringList names;
    for (int i = meta.propertyOffset(); i < meta.propertyCount(); ++i)
        names.append(QString::fromLatin1(meta.property(i).name()));
    names.sort();
    return names;
}

template<typename T>
void compareKeys()
{
    QStringList keys = drift::json::toObject(T{}).keys();
    keys.sort();
    QCOMPARE(keys, propertyNames<T>());
}

drift::MaskView sampleMask()
{
    drift::MaskView mask;
    mask.shape = QStringLiteral("freeform");
    mask.name = QStringLiteral("m");
    mask.x = 0.25;
    mask.mediaSrcOffsetUs = qint64(1) << 40;
    mask.lockAspect = true;
    mask.points = {{0.1, 0.2, 0, 0, 0, 0, QStringLiteral("corner")}, {0.5, 0.5, 0.1, 0.1, 0.2, 0.2, QStringLiteral("smooth")}};
    mask.animated = true;
    mask.pathKeyCount = 2;
    mask.keyframes = {{QStringLiteral("x"),
                       {{0.0, 0.5, 0, 0, 0, 0, false, false, {}, false, {}}, {1.0, 0.25, 0, 0, 0, 0, false, false, {}, false, {}}}},
                      {QStringLiteral("feather"), {{0.5, 3.0, 0, 0, 0, 0, false, false, {}, false, {}}}}};
    return mask;
}

} // namespace

class ViewJsonTest : public QObject
{
    Q_OBJECT

private slots:
    void keyedListIsObjectKeyedByEntry();
    void emptyKeyedListIsEmptyObject();
    void keyedListReadsBack();
    void maskViewRoundTrips();
    void keysMatchQProperties();
    void renamedKeys();
    void membersWithoutPropertyAreLeftOut();
    void variantAndListHelpers();
};

void ViewJsonTest::keyedListIsObjectKeyedByEntry()
{
    const QList<drift::KeyValueEntry> params = {{QStringLiteral("amount"), 0.5}, {QStringLiteral("mode"), QStringLiteral("soft")}};
    QCOMPARE(drift::json::write(params),
             QByteArray(R"({"amount":{"value":0.5},"mode":{"value":"soft"}})"));

    drift::MaskView mask = sampleMask();
    const QJsonObject keyframes = drift::json::toObject(mask).value(QStringLiteral("keyframes")).toObject();
    QCOMPARE(keyframes.keys(), (QStringList{QStringLiteral("feather"), QStringLiteral("x")}));
    const QJsonArray points = keyframes.value(QStringLiteral("x")).toObject().value(QStringLiteral("points")).toArray();
    QCOMPARE(points.size(), 2);
    QVERIFY(!keyframes.value(QStringLiteral("x")).toObject().contains(QStringLiteral("prop")));
}

void ViewJsonTest::emptyKeyedListIsEmptyObject()
{
    const QJsonObject json = drift::json::toObject(drift::MaskView{});
    QVERIFY(json.value(QStringLiteral("keyframes")).isObject());
    QVERIFY(json.value(QStringLiteral("keyframes")).toObject().isEmpty());
    QVERIFY(json.value(QStringLiteral("points")).isArray());
}

void ViewJsonTest::keyedListReadsBack()
{
    const auto read = drift::json::read<QList<drift::KeyValueEntry>>(R"({"amount":{"value":0.5},"mode":{"value":"soft"}})");
    QVERIFY(read.has_value());
    QCOMPARE(read->size(), 2);
    QCOMPARE(read->at(0).key, QStringLiteral("amount"));
    QCOMPARE(read->at(0).value, QVariant(0.5));
    QCOMPARE(read->at(1).key, QStringLiteral("mode"));
    QCOMPARE(read->at(1).value.toString(), QStringLiteral("soft"));
}

void ViewJsonTest::maskViewRoundTrips()
{
    const drift::MaskView mask = sampleMask();
    const QByteArray bytes = drift::json::write(mask);
    QVERIFY(bytes.contains("\"mediaSrcOffsetUs\":1099511627776"));
    const auto read = drift::json::read<drift::MaskView>(bytes);
    QVERIFY2(read.has_value(), qPrintable(read ? QString() : read.error()));
    drift::MaskView sorted = mask;
    std::ranges::sort(sorted.keyframes, {}, &drift::MaskKeyframeTrackEntry::prop);
    drift::MaskView readSorted = *read;
    std::ranges::sort(readSorted.keyframes, {}, &drift::MaskKeyframeTrackEntry::prop);
    QCOMPARE(readSorted == sorted, true);
}

// A gadget's JSON keys are its Q_PROPERTY names, which is what the old meta-object walk wrote.
void ViewJsonTest::keysMatchQProperties()
{
    compareKeys<drift::MaskView>();
    compareKeys<drift::MaskVertexView>();
    compareKeys<drift::KeyframePointView>();
    compareKeys<drift::ExportOptions>();
    compareKeys<drift::TextStyleView>();
    compareKeys<drift::TextAnimationSlotView>();
    compareKeys<drift::TextAnimationSetView>();
    compareKeys<drift::ShadingLayerView>();
    compareKeys<drift::TextPresetView>();
    compareKeys<EffectCatalogParam>();
    compareKeys<EffectCatalogItem>();
    compareKeys<EffectParamRow>();
    compareKeys<EffectView>();
    compareKeys<TransitionView>();
    compareKeys<TransitionHandles>();
    compareKeys<TransitionKindView>();
}

void ViewJsonTest::renamedKeys()
{
    EffectCatalogParam param;
    param.key = QStringLiteral("amount");
    param.defaultValue = 0.5;
    const QJsonObject paramJson = drift::json::toObject(param);
    QCOMPARE(paramJson.value(QStringLiteral("default")).toDouble(), 0.5);
    QVERIFY(!paramJson.contains(QStringLiteral("defaultValue")));

    TransitionHandles handles;
    handles.known = true;
    handles.handleOut = true;
    QCOMPARE(compact(drift::json::toObject(handles)), QByteArray(R"({"in":false,"known":true,"out":true})"));
    const auto read = drift::json::read<TransitionHandles>(R"({"known":true,"out":true,"in":false})");
    QVERIFY(read.has_value());
    QVERIFY(read->known && read->handleOut && !read->handleIn);
}

void ViewJsonTest::membersWithoutPropertyAreLeftOut()
{
    drift::TextAnimationSlotView slot;
    slot.animators = {QJsonObject{{QStringLiteral("kind"), QStringLiteral("x")}}};
    QVERIFY(!drift::json::toObject(slot).contains(QStringLiteral("animators")));

    EffectParamRow row;
    row.defaultValue = 3.0;
    const QJsonObject rowJson = drift::json::toObject(row);
    QVERIFY(!rowJson.contains(QStringLiteral("paramType")));
    QVERIFY(!rowJson.contains(QStringLiteral("defaultValue")));
}

void ViewJsonTest::variantAndListHelpers()
{
    drift::ExportOptions options;
    options.crf = 23;
    options.metadataTitle = QStringLiteral("t");
    options.endUs = qint64(1) << 40;
    const QVariantMap map = drift::json::toVariant(options).toMap();
    QCOMPARE(map.value(QStringLiteral("crf")).toInt(), 23);
    QCOMPARE(map.value(QStringLiteral("endUs")).toLongLong(), qint64(1) << 40);
    QCOMPARE(map.value(QStringLiteral("metadataTitle")).toString(), QStringLiteral("t"));
    QCOMPARE(map.value(QStringLiteral("useBakes")).toBool(), true);

    const auto read = drift::json::read<drift::ExportOptions>(drift::json::write(options));
    QVERIFY(read.has_value());
    QCOMPARE(*read == options, true);

    const QVariantList rows = drift::json::toVariantList(QList<drift::MaskCatalogEntry>{{QStringLiteral("a"), QStringLiteral("A")}});
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.at(0).toMap().value(QStringLiteral("label")).toString(), QStringLiteral("A"));
}

QTEST_GUILESS_MAIN(ViewJsonTest)
#include "tst_viewjson.moc"
