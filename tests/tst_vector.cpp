#include <QtTest>
#include "TestClipLayout.h"

#include <QFile>
#include <QThread>
#include <QVector>

#include "core/project/Project.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/render2d/vector/VectorClipRenderer.h"
#include "engine/render2d/vector/VectorInspect.h"

using namespace drift;

namespace {

QByteArray fixture(const QString &name)
{
    QFile file(QStringLiteral(DRIFT_TEST_DATA_DIR "/vector/") + name);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    // Normalised rather than raw: inspectReportsExpressions patches the document by searching for
    // a literal that spans a newline, and a CRLF working tree turns that into a silent no-op.
    // .gitattributes pins these fixtures to LF now; this keeps the test honest in a checkout that
    // predates it.
    return file.readAll().replace("\r\n", "\n");
}

VectorSource slideSource()
{
    VectorSource source;
    source.kind = VectorKind::Lottie;
    source.source = QString::fromUtf8(fixture(QStringLiteral("slide.json")));
    return source;
}

// Straight-alpha view of the renderer's premultiplied output.
QImage straight(const QImage &image)
{
    return image.convertToFormat(QImage::Format_RGBA8888);
}

bool isColor(QRgb p, int r, int g, int b, int tol = 8)
{
    return qAlpha(p) > 200 && qAbs(qRed(p) - r) <= tol && qAbs(qGreen(p) - g) <= tol
        && qAbs(qBlue(p) - b) <= tol;
}

// Bounding box of pixels matching a colour; invalid when none do.
QRect boundsOf(const QImage &image, int r, int g, int b)
{
    int minX = image.width(), minY = image.height(), maxX = -1, maxY = -1;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (!isColor(image.pixel(x, y), r, g, b))
                continue;
            minX = qMin(minX, x);
            minY = qMin(minY, y);
            maxX = qMax(maxX, x);
            maxY = qMax(maxY, y);
        }
    }
    return maxX < 0 ? QRect() : QRect(QPoint(minX, minY), QPoint(maxX, maxY));
}

QImage renderAt(const VectorSource &source, double seconds, const QSize &size)
{
    vec::RenderRequest request;
    request.source = source;
    request.animUs = secondsToUs(seconds);
    request.size = size;
    return straight(vec::renderToImage(request));
}

} // namespace

class VectorTest : public QObject
{
    Q_OBJECT

private slots:
    void inspectLottieReportsDocument();
    void inspectReportsExpressions();
    void inspectRejectsGarbage();
    void inspectSvgReportsSizeAndSmil();
    void probeFillsSource();
    void framesFollowTime();
    void slotOverrideRecolours();
    void fitModes();
    void loopModes();
    void foldStopsOnTheLastDrawnFrame();
    void svgStillRenders();
    void svgScalesToLayer();
    void svgIllustratorExport();
    void svgScanListsElementsAndMintsIds();
    void svgOverridesRecolour();
    void svgOverridesShareDocument();
    void svgOverrideKeyframes();
    void concurrentRenders();
    void thumbnailIsMidAnimation();
    void compositorRendersVectorClip();
    void compositorFollowsSpeedAndReverse();
};

void VectorTest::inspectLottieReportsDocument()
{
    const vec::InspectReport report = vec::inspectVector(fixture(QStringLiteral("slide.json")), VectorKind::Lottie);
    QVERIFY2(report.ok, qPrintable(report.error));
    QCOMPARE(report.kind, VectorKind::Lottie);
    QCOMPARE(report.version, QStringLiteral("5.12.1"));
    QCOMPARE(report.title, QStringLiteral("Slide"));
    QCOMPARE(report.fps, 30.0);
    QCOMPARE(report.durationUs, secondsToUs(2.0));
    QCOMPARE(report.width, 200);
    QCOMPARE(report.height, 100);
    QCOMPARE(report.layers.size(), 1);
    QCOMPARE(report.layers[0].name, QStringLiteral("Box"));
    QCOMPARE(report.layers[0].outSec, 2.0);
    QCOMPARE(report.slotInfos.size(), 1);
    QCOMPARE(report.slotInfos[0].id, QStringLiteral("accent"));
    QCOMPARE(report.slotInfos[0].type, VectorSlotValue::Type::Color);
    QCOMPARE(report.markers.size(), 2);
    QCOMPARE(report.markers[0].name, QStringLiteral("start"));
    QCOMPARE(report.markers[1].name, QStringLiteral("end"));
    QVERIFY(report.markers[1].t0 > 1.4 && report.markers[1].t0 < 1.6);
    QVERIFY(report.expressions.isEmpty());
    QVERIFY2(report.unsupported.isEmpty(), qPrintable(report.unsupported.join(QLatin1String("; "))));
    bool sawFill = false;
    for (const vec::VectorNamedProperty &p : report.namedProperties)
        sawFill = sawFill || (p.node == QStringLiteral("Fill") && p.type == QStringLiteral("color"));
    QVERIFY(sawFill);

    const QJsonObject json = report.toJson();
    QCOMPARE(json.value(QStringLiteral("durationSec")).toDouble(), 2.0);
    QCOMPARE(json.value(QStringLiteral("slots")).toArray().size(), 1);
    QCOMPARE(json.value(QStringLiteral("layers")).toArray().at(0).toObject().value(QStringLiteral("name")).toString(), QStringLiteral("Box"));
}

void VectorTest::inspectReportsExpressions()
{
    QByteArray json = fixture(QStringLiteral("slide.json"));
    json.replace("\"r\": { \"a\": 0, \"k\": 0 },\n        \"p\"",
                 "\"r\": { \"a\": 0, \"k\": 0, \"x\": \"var $bm_rt = time * 90;\" },\n        \"p\"");
    QVERIFY(json.contains("$bm_rt"));
    const vec::InspectReport report = vec::inspectVector(json, VectorKind::Lottie);
    QVERIFY2(report.ok, qPrintable(report.error));
    QCOMPARE(report.expressions.size(), 1);
    QCOMPARE(report.expressions[0], QStringLiteral("layers/Box/ks/r"));
    QVERIFY(!report.hints.isEmpty());
}

void VectorTest::inspectRejectsGarbage()
{
    QVERIFY(!vec::inspectVector(QByteArray("not json at all"), VectorKind::Lottie).ok);
    QVERIFY(!vec::inspectVector(QByteArray("{\"hello\":1}"), VectorKind::Lottie).ok);
    QVERIFY(!vec::inspectVector(QByteArray(), VectorKind::Lottie).ok);
    QVERIFY(!vec::inspectVector(QByteArray("<html><body/></html>"), VectorKind::Svg).ok);

    VectorSource bad;
    bad.source = QStringLiteral("{\"layers\": 3}");
    vec::RenderRequest request;
    request.source = bad;
    request.size = QSize(50, 50);
    QVERIFY(vec::renderToImage(request).isNull());
    QVERIFY(!vec::makePainter(request));

    QCOMPARE(vec::detectVectorKind(QByteArray("  <svg/>")), VectorKind::Svg);
    QCOMPARE(vec::detectVectorKind(QByteArray("{}")), VectorKind::Lottie);
}

void VectorTest::inspectSvgReportsSizeAndSmil()
{
    const vec::InspectReport still = vec::inspectVector(fixture(QStringLiteral("still.svg")), VectorKind::Svg);
    QVERIFY2(still.ok, qPrintable(still.error));
    QCOMPARE(still.width, 200);
    QCOMPARE(still.height, 100);
    QCOMPARE(still.durationUs, TimeUs(0));
    QVERIFY(still.unsupported.isEmpty());

    const QByteArray animated =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 40 20\" font-family=\"Inter\">"
        "<rect width=\"10\" height=\"10\"><animate attributeName=\"x\" from=\"0\" to=\"30\" dur=\"1s\"/></rect>"
        "<circle r=\"3\"><animateTransform attributeName=\"transform\" type=\"rotate\" from=\"0\" to=\"360\" dur=\"2s\"/></circle>"
        "</svg>";
    const vec::InspectReport report = vec::inspectVector(animated, VectorKind::Svg);
    QVERIFY2(report.ok, qPrintable(report.error));
    QCOMPARE(report.width, 40);
    QCOMPARE(report.height, 20);
    QCOMPARE(report.unsupported.size(), 2);
    QVERIFY(report.unsupported.join(QLatin1Char(' ')).contains(QStringLiteral("animateTransform")));
    QCOMPARE(report.fonts, QStringList{QStringLiteral("Inter")});
    QVERIFY(!report.hints.isEmpty());
}

void VectorTest::probeFillsSource()
{
    VectorSource source = slideSource();
    const auto probed = vec::probeVectorSource(source);
    QVERIFY2(probed, qPrintable(probed ? QString() : probed.error()));
    QCOMPARE(source.hash, vectorSourceHash(source.source.toUtf8()));
    QCOMPARE(source.width, 200);
    QCOMPARE(source.height, 100);
    QCOMPARE(source.fps, 30.0);
    QCOMPARE(source.durationUs, secondsToUs(2.0));
    QCOMPARE(source.title, QStringLiteral("Slide"));

    VectorSource file;
    file.kind = VectorKind::Svg;
    file.path = QStringLiteral(DRIFT_TEST_DATA_DIR "/vector/still.svg");
    const auto probedFile = vec::probeVectorSource(file);
    QVERIFY2(probedFile, qPrintable(probedFile ? QString() : probedFile.error()));
    QCOMPARE(file.width, 200);
    QCOMPARE(file.durationUs, TimeUs(0));

    VectorSource missing;
    missing.path = QStringLiteral("/nonexistent/x.json");
    const auto probedMissing = vec::probeVectorSource(missing);
    QVERIFY(!probedMissing);
    QVERIFY(!probedMissing.error().isEmpty());
}

// The box slides from x=30 to x=170 over two seconds: the red bounds must move right with time
// and stay vertically centred.
void VectorTest::framesFollowTime()
{
    const VectorSource source = slideSource();
    const QImage t0 = renderAt(source, 0.0, QSize(200, 100));
    const QImage t1 = renderAt(source, 1.0, QSize(200, 100));
    QCOMPARE(t0.size(), QSize(200, 100));
    const QRect b0 = boundsOf(t0, 255, 0, 0);
    const QRect b1 = boundsOf(t1, 255, 0, 0);
    QVERIFY2(b0.isValid(), "no red at t=0");
    QVERIFY2(b1.isValid(), "no red at t=1");
    QVERIFY2(qAbs(b0.center().x() - 30) <= 2, qPrintable(QString::number(b0.center().x())));
    QVERIFY2(qAbs(b1.center().x() - 100) <= 2, qPrintable(QString::number(b1.center().x())));
    QVERIFY(qAbs(b0.center().y() - 50) <= 2 && qAbs(b1.center().y() - 50) <= 2);
    QVERIFY(qAbs(b0.width() - 40) <= 2 && qAbs(b0.height() - 40) <= 2);
    QVERIFY(qAlpha(t0.pixel(150, 50)) == 0);
}

void VectorTest::slotOverrideRecolours()
{
    VectorSource source = slideSource();
    source.slotValues.insert(QStringLiteral("accent"), VectorSlotValue::fromColor(QColor(0, 0, 255)));
    const QImage blue = renderAt(source, 0.0, QSize(200, 100));
    QVERIFY(boundsOf(blue, 0, 0, 255).isValid());
    QVERIFY(!boundsOf(blue, 255, 0, 0).isValid());

    // The plain document is a different cache entry and stays red.
    const QImage red = renderAt(slideSource(), 0.0, QSize(200, 100));
    QVERIFY(boundsOf(red, 255, 0, 0).isValid());

    // A mismatched type is ignored, not applied.
    VectorSource wrong = slideSource();
    wrong.slotValues.insert(QStringLiteral("accent"), VectorSlotValue::fromScalar(3.0));
    QVERIFY(boundsOf(renderAt(wrong, 0.0, QSize(200, 100)), 255, 0, 0).isValid());
}

// A 200×100 document into a 200×200 layer. Contain letterboxes to the middle band, cover scales
// ×2 and clips the sides, stretch doubles the height of everything.
void VectorTest::fitModes()
{
    VectorSource source = slideSource();
    source.fit = VectorFit::Contain;
    const QRect contain = boundsOf(renderAt(source, 0.0, QSize(200, 200)), 255, 0, 0);
    QVERIFY(contain.isValid());
    QVERIFY2(qAbs(contain.center().y() - 100) <= 2 && qAbs(contain.width() - 40) <= 2 && qAbs(contain.height() - 40) <= 2,
             qPrintable(QStringLiteral("%1,%2 %3x%4").arg(contain.x()).arg(contain.y()).arg(contain.width()).arg(contain.height())));

    source.fit = VectorFit::Cover;
    // Scale 2 with the document centred, so at t=0 the box (doc x 10..50) is off the left edge;
    // at t=1 its centre (100,50) lands on the layer centre as an 80 px square.
    QVERIFY(!boundsOf(renderAt(source, 0.0, QSize(200, 200)), 255, 0, 0).isValid());
    const QRect cover = boundsOf(renderAt(source, 1.0, QSize(200, 200)), 255, 0, 0);
    QVERIFY(cover.isValid());
    QVERIFY2(qAbs(cover.width() - 80) <= 2 && qAbs(cover.height() - 80) <= 2
                 && qAbs(cover.center().x() - 100) <= 2 && qAbs(cover.center().y() - 100) <= 2,
             qPrintable(QStringLiteral("%1,%2 %3x%4").arg(cover.x()).arg(cover.y()).arg(cover.width()).arg(cover.height())));

    source.fit = VectorFit::Stretch;
    const QRect stretch = boundsOf(renderAt(source, 0.0, QSize(200, 200)), 255, 0, 0);
    QVERIFY(stretch.isValid());
    QVERIFY2(qAbs(stretch.width() - 40) <= 2 && qAbs(stretch.height() - 80) <= 2 && qAbs(stretch.center().x() - 30) <= 2,
             qPrintable(QStringLiteral("%1,%2 %3x%4").arg(stretch.x()).arg(stretch.y()).arg(stretch.width()).arg(stretch.height())));
}

// A Lottie layer is live over [ip, op): the out point is one past the last frame that draws. So a
// fold that lands exactly on the duration asks Skottie for a frame outside every layer's range.
// With the document's frame length supplied, no loop mode may return that time.
void VectorTest::foldStopsOnTheLastDrawnFrame()
{
    using namespace drift;
    const TimeUs duration = secondsToUs(2.0); // 60 frames at 30fps
    const TimeUs frame = secondsToUs(1.0 / 30.0);
    const TimeUs lastDrawn = duration - frame;
    TimeUs out = -1;

    // Hold parks on the last drawn frame, not one past the end.
    QVERIFY(foldVectorTime(secondsToUs(5.0), duration, VectorLoop::Hold, &out, frame));
    QCOMPARE(out, lastDrawn);

    // Without a frame length the old behaviour stands, for continuously sampled sources such as a
    // 3D rig's pose, where there is no "last frame" to stop on.
    QVERIFY(foldVectorTime(secondsToUs(5.0), duration, VectorLoop::Hold, &out));
    QCOMPARE(out, duration);

    // The loop still cycles on the full duration; only the final sliver is pulled back.
    QVERIFY(foldVectorTime(secondsToUs(2.5), duration, VectorLoop::Loop, &out, frame));
    QCOMPARE(out, secondsToUs(0.5));
    QVERIFY(foldVectorTime(duration - 1, duration, VectorLoop::Loop, &out, frame));
    QCOMPARE(out, lastDrawn);

    // Ping-pong keeps its turn on the duration, so the bounce timing is unchanged.
    QVERIFY(foldVectorTime(secondsToUs(3.0), duration, VectorLoop::PingPong, &out, frame));
    QCOMPARE(out, secondsToUs(1.0));
    QVERIFY(foldVectorTime(duration, duration, VectorLoop::PingPong, &out, frame));
    QCOMPARE(out, lastDrawn);

    // Hide still refuses anything past the end, and clamps what it accepts.
    QVERIFY(!foldVectorTime(duration + 1, duration, VectorLoop::Hide, &out, frame));
    QVERIFY(foldVectorTime(duration, duration, VectorLoop::Hide, &out, frame));
    QCOMPARE(out, lastDrawn);
}

void VectorTest::loopModes()
{
    VectorSource source = slideSource();
    source.loop = VectorLoop::Hold;
    QVERIFY(qAbs(boundsOf(renderAt(source, 5.0, QSize(200, 100)), 255, 0, 0).center().x() - 170) <= 2);
    source.loop = VectorLoop::Loop;
    QVERIFY(qAbs(boundsOf(renderAt(source, 5.0, QSize(200, 100)), 255, 0, 0).center().x() - 100) <= 2);
    source.loop = VectorLoop::PingPong;
    QVERIFY(qAbs(boundsOf(renderAt(source, 3.0, QSize(200, 100)), 255, 0, 0).center().x() - 100) <= 2);
    source.loop = VectorLoop::Hide;
    QVERIFY(renderAt(source, 5.0, QSize(200, 100)).isNull());
    QVERIFY(!renderAt(source, 1.0, QSize(200, 100)).isNull());
    // The offset shifts where the animation starts.
    source.loop = VectorLoop::Hold;
    source.startOffsetUs = secondsToUs(1.0);
    QVERIFY(qAbs(boundsOf(renderAt(source, 0.0, QSize(200, 100)), 255, 0, 0).center().x() - 100) <= 2);
}

void VectorTest::svgScalesToLayer()
{
    // still.svg declares width/height, which Skia honours over the container size; it used to
    // draw at 200x100 in the corner of any larger layer.
    VectorSource source;
    source.kind = VectorKind::Svg;
    source.path = QStringLiteral(DRIFT_TEST_DATA_DIR "/vector/still.svg");
    const QImage image = renderAt(source, 0.0, QSize(400, 200));
    QVERIFY(isColor(image.pixel(100, 100), 0, 255, 0));
    QVERIFY(isColor(image.pixel(300, 100), 0, 0, 255));
    QVERIFY(isColor(image.pixel(300, 30), 0, 0, 255));
}

void VectorTest::svgIllustratorExport()
{
    // Illustrator's SVG 1.1 export: an entity-declaring DTD, which Skia refuses to parse, and
    // fills in a <style> sheet, which Skia ignores.
    const QByteArray doc =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<!DOCTYPE svg PUBLIC \"-//W3C//DTD SVG 1.1//EN\" \"http://www.w3.org/Graphics/SVG/1.1/DTD/svg11.dtd\" [\n"
        "\t<!ENTITY ns_ai \"http://ns.adobe.com/AdobeIllustrator/10.0/\">\n"
        "]>\n"
        "<svg version=\"1.1\" xmlns:i=\"&ns_ai;\" xmlns=\"http://www.w3.org/2000/svg\" width=\"200px\" height=\"100px\" viewBox=\"0 0 200 100\">\n"
        "<style type=\"text/css\">\n"
        "\t/* comment { fill: #000 } */\n"
        "\t.st0{fill:#FF0000;}\n"
        "\t.st1{fill:#00FF00;}\n"
        "\trect.st1.big, #c{fill:#0000FF !important;}\n"
        "\t@media print { .st0 { fill: #000000; } }\n"
        "</style>\n"
        "<rect x=\"0\" y=\"0\" class=\"st0\" fill=\"#000000\" width=\"50\" height=\"50\"/>\n"
        "<rect x=\"50\" y=\"0\" class=\"st1\" width=\"50\" height=\"50\"/>\n"
        "<rect x=\"100\" y=\"0\" class=\"st1 big\" width=\"50\" height=\"50\"/>\n"
        "<rect x=\"150\" y=\"0\" class=\"st0\" style=\"fill:#00FF00\" width=\"50\" height=\"50\"/>\n"
        "<circle id=\"c\" class=\"st0\" cx=\"100\" cy=\"75\" r=\"20\"/>\n"
        "</svg>\n";
    const vec::InspectReport report = vec::inspectVector(doc, VectorKind::Svg);
    QVERIFY2(report.ok, qPrintable(report.error));
    QCOMPARE(report.width, 200);

    VectorSource source;
    source.kind = VectorKind::Svg;
    source.source = QString::fromUtf8(doc);
    const QImage image = renderAt(source, 0.0, QSize(200, 100));
    QVERIFY(isColor(image.pixel(25, 25), 255, 0, 0));  // the sheet beats a presentation attribute
    QVERIFY(isColor(image.pixel(75, 25), 0, 255, 0));
    QVERIFY(isColor(image.pixel(125, 25), 0, 0, 255)); // more classes, more specific
    QVERIFY(isColor(image.pixel(175, 25), 0, 255, 0)); // style="" beats the sheet
    QVERIFY(isColor(image.pixel(100, 75), 0, 0, 255)); // #id beats a class
}

void VectorTest::svgStillRenders()
{
    VectorSource source;
    source.kind = VectorKind::Svg;
    source.path = QStringLiteral(DRIFT_TEST_DATA_DIR "/vector/still.svg");
    const QImage image = renderAt(source, 0.0, QSize(200, 100));
    QCOMPARE(image.size(), QSize(200, 100));
    QVERIFY(isColor(image.pixel(50, 50), 0, 255, 0));
    QVERIFY(isColor(image.pixel(150, 50), 0, 0, 255));
    QVERIFY(qAlpha(image.pixel(199, 2)) == 0);
    // Time is irrelevant for a still, and a still painter is cacheable.
    QCOMPARE(renderAt(source, 7.0, QSize(200, 100)), image);
    vec::RenderRequest request;
    request.source = source;
    request.size = QSize(200, 100);
    QVERIFY(vec::makePainter(request)->cacheKey() != 0);
    request.source = slideSource();
    QCOMPARE(vec::makePainter(request)->cacheKey(), quint64(0));

    // Contain into a square: the drawing sits in the middle band.
    source.fit = VectorFit::Contain;
    const QImage square = renderAt(source, 0.0, QSize(100, 100));
    QVERIFY(isColor(square.pixel(25, 50), 0, 255, 0));
    QVERIFY(qAlpha(square.pixel(25, 10)) == 0);
}

namespace {

Project vectorProject(VectorSource source, double speed, bool reverse);

VectorSource styledSource()
{
    VectorSource source;
    source.kind = VectorKind::Svg;
    source.path = QStringLiteral(DRIFT_TEST_DATA_DIR "/vector/styled.svg");
    return source;
}

} // namespace

// The scan lists the ids the file names (not the <symbol>, which Skia drops) with their own
// paints, and the rewritten document carries a minted id on every id-less paintable element so
// the renderer can reach them all.
void VectorTest::svgScanListsElementsAndMintsIds()
{
    const QByteArray data = fixture(QStringLiteral("styled.svg"));
    const vec::SvgScan scan = vec::scanSvg(data);
    QStringList ids;
    for (const vec::VectorSvgElement &e : scan.elements)
        ids.append(e.id);
    QCOMPARE(ids, (QStringList{QStringLiteral("unit"), QStringLiteral("hidden-symbol"), QStringLiteral("left"),
                               QStringLiteral("group"), QStringLiteral("outline"), QStringLiteral("stamp")}));
    QCOMPARE(scan.elements[0].inDefs, true);
    QCOMPARE(scan.elements[2].tag, QStringLiteral("rect"));
    QCOMPARE(scan.elements[2].classes, (QStringList{QStringLiteral("panel"), QStringLiteral("primary")}));
    QCOMPARE(scan.elements[2].fill, QStringLiteral("#00ff00"));
    QCOMPARE(scan.elements[3].fill, QStringLiteral("#ff0000")); // from style=""
    QCOMPARE(scan.elements[4].fill, QStringLiteral("none"));
    QCOMPARE(scan.elements[4].strokeWidth, QStringLiteral("4"));
    // The blue rect, the two grouped rects and the symbol's circle had no id.
    QCOMPARE(scan.injectedIds.size(), 4);
    QVERIFY(scan.rewritten.contains("r=\"5\" id=\"drift-1\"/>"));
    QVERIFY(scan.rewritten.contains("width=\"60\" height=\"100\" fill=\"#0000ff\" id=\"drift-2\"/>"));
    QVERIFY(vec::inspectVector(scan.rewritten, VectorKind::Svg).ok);

    // inspect keeps only what the DOM can find: the symbol's id is gone.
    const vec::InspectReport report = vec::inspectVector(data, VectorKind::Svg);
    QVERIFY2(report.ok, qPrintable(report.error));
    QStringList reported;
    for (const vec::VectorSvgElement &e : report.svgElements)
        reported.append(e.id);
    QVERIFY(reported.contains(QStringLiteral("left")));
    QVERIFY(reported.contains(QStringLiteral("group")));
    QVERIFY(!reported.contains(QStringLiteral("hidden-symbol")));
    QVERIFY(report.toJson().value(QStringLiteral("elements")).toArray().size() == report.svgElements.size());
}

// Drawing-wide colours recolour every painted shape but leave a fill="none" outline hollow;
// element overrides hit their element only; alpha in an override colour comes through.
void VectorTest::svgOverridesRecolour()
{
    VectorSource plain = styledSource();
    const QImage original = renderAt(plain, 0.0, QSize(200, 100));
    QVERIFY(isColor(original.pixel(30, 50), 0, 255, 0));
    QVERIFY(isColor(original.pixel(90, 50), 0, 0, 255));
    QVERIFY(isColor(original.pixel(140, 25), 255, 0, 0));
    QVERIFY(qAlpha(original.pixel(180, 50)) == 0); // hollow outline interior
    QVERIFY(isColor(original.pixel(166, 50), 0, 0, 0)); // its stroke

    VectorSource recoloured = plain;
    recoloured.slotValues.insert(QStringLiteral("svg.fill"), VectorSlotValue::fromColor(QColor(255, 0, 255)));
    const QImage magenta = renderAt(recoloured, 0.0, QSize(200, 100));
    QVERIFY(isColor(magenta.pixel(30, 50), 255, 0, 255));
    QVERIFY(isColor(magenta.pixel(90, 50), 255, 0, 255));
    QVERIFY(isColor(magenta.pixel(140, 25), 255, 0, 255));
    QVERIFY(isColor(magenta.pixel(140, 75), 255, 0, 255));
    QVERIFY(qAlpha(magenta.pixel(180, 50)) == 0);
    QVERIFY(isColor(magenta.pixel(166, 50), 0, 0, 0));

    VectorSource strokes = plain;
    strokes.slotValues.insert(QStringLiteral("svg.stroke"), VectorSlotValue::fromColor(QColor(0, 255, 255)));
    strokes.slotValues.insert(QStringLiteral("svg.strokeWidth"), VectorSlotValue::fromScalar(12.0));
    const QImage cyan = renderAt(strokes, 0.0, QSize(200, 100));
    QVERIFY(isColor(cyan.pixel(166, 50), 0, 255, 255));
    QVERIFY(isColor(cyan.pixel(170, 50), 0, 255, 255)); // wider than 4 now
    QVERIFY(isColor(cyan.pixel(30, 50), 0, 255, 0));     // no stroke was added to the plain rect

    VectorSource element = plain;
    element.slotValues.insert(QStringLiteral("svg.left.fill"), VectorSlotValue::fromColor(QColor(255, 255, 0)));
    element.slotValues.insert(QStringLiteral("svg.group.opacity"), VectorSlotValue::fromScalar(0.5));
    element.slotValues.insert(QStringLiteral("svg.outline.fill"), VectorSlotValue::fromColor(QColor(0, 0, 255)));
    const QImage picked = renderAt(element, 0.0, QSize(200, 100));
    QVERIFY(isColor(picked.pixel(30, 50), 255, 255, 0));
    QVERIFY(isColor(picked.pixel(90, 50), 0, 0, 255));
    QVERIFY2(qAbs(qAlpha(picked.pixel(140, 25)) - 128) <= 3, qPrintable(QString::number(qAlpha(picked.pixel(140, 25)))));
    QVERIFY(isColor(picked.pixel(180, 50), 0, 0, 255)); // an element override does fill the outline

    VectorSource hidden = plain;
    hidden.slotValues.insert(QStringLiteral("svg.group.visible"), VectorSlotValue::fromScalar(0.0));
    const QImage gone = renderAt(hidden, 0.0, QSize(200, 100));
    QVERIFY(qAlpha(gone.pixel(140, 25)) == 0);
    QVERIFY(qAlpha(gone.pixel(140, 75)) == 0);
    QVERIFY(isColor(gone.pixel(30, 50), 0, 255, 0));

    VectorSource translucent = plain;
    translucent.slotValues.insert(QStringLiteral("svg.left.fill"), VectorSlotValue::fromColor(QColor(255, 0, 0, 128)));
    const QImage half = renderAt(translucent, 0.0, QSize(200, 100));
    QVERIFY2(qAbs(qAlpha(half.pixel(30, 50)) - 128) <= 3, qPrintable(QString::number(qAlpha(half.pixel(30, 50)))));

    // The document was shared and mutated in place; the plain source still draws the original.
    QCOMPARE(renderAt(plain, 0.0, QSize(200, 100)), original);

    // Distinct override sets are distinct cache entries; the same set is one.
    vec::RenderRequest a;
    a.source = recoloured;
    a.size = QSize(200, 100);
    vec::RenderRequest b = a;
    b.source = element;
    vec::RenderRequest c = a;
    c.source = plain;
    QVERIFY(vec::makePainter(a)->cacheKey() != 0);
    QVERIFY(vec::makePainter(a)->cacheKey() != vec::makePainter(b)->cacheKey());
    QVERIFY(vec::makePainter(a)->cacheKey() != vec::makePainter(c)->cacheKey());
    QCOMPARE(vec::makePainter(a)->cacheKey(), vec::makePainter(a)->cacheKey());
}

// Two clips of the same SVG with different overrides share one parsed document; each paint
// re-establishes its own overrides under the lock, so eight threads alternating between them
// always get their own colours.
void VectorTest::svgOverridesShareDocument()
{
    VectorSource red = styledSource();
    red.slotValues.insert(QStringLiteral("svg.fill"), VectorSlotValue::fromColor(QColor(255, 0, 0)));
    VectorSource blue = styledSource();
    blue.slotValues.insert(QStringLiteral("svg.left.fill"), VectorSlotValue::fromColor(QColor(0, 0, 255)));
    const QImage expectRed = renderAt(red, 0.0, QSize(200, 100));
    const QImage expectBlue = renderAt(blue, 0.0, QSize(200, 100));
    QVERIFY(isColor(expectRed.pixel(30, 50), 255, 0, 0));
    QVERIFY(isColor(expectBlue.pixel(30, 50), 0, 0, 255));
    QVERIFY(isColor(expectBlue.pixel(90, 50), 0, 0, 255));
    QVector<QThread *> threads;
    std::atomic<int> failures{0};
    for (int i = 0; i < 8; ++i) {
        QThread *thread = QThread::create([&, i] {
            for (int n = 0; n < 20; ++n) {
                const bool odd = (i + n) % 2 == 1;
                const QImage got = renderAt(odd ? blue : red, 0.0, QSize(200, 100));
                if (got != (odd ? expectBlue : expectRed))
                    ++failures;
            }
        });
        threads.append(thread);
        thread->start();
    }
    for (QThread *thread : threads) {
        thread->wait();
        delete thread;
    }
    QCOMPARE(failures.load(), 0);
}

// Keyframed overrides resolve per instant, round-trip through JSON, and drive the compositor.
void VectorTest::svgOverrideKeyframes()
{
    VectorSource source = styledSource();
    source.keyframes[QStringLiteral("svg.left.fill.r")].setKeyframe(0, 0.0);
    source.keyframes[QStringLiteral("svg.left.fill.r")].setKeyframe(secondsToUs(1.0), 1.0);
    source.keyframes[QStringLiteral("svg.left.fill.g")].setKeyframe(0, 0.0);
    source.keyframes[QStringLiteral("svg.left.fill.b")].setKeyframe(0, 0.0);
    source.keyframes[QStringLiteral("svg.left.fill.a")].setKeyframe(0, 1.0);
    source.keyframes[QStringLiteral("svg.strokeWidth")].setKeyframe(0, 4.0);
    source.keyframes[QStringLiteral("svg.strokeWidth")].setKeyframe(secondsToUs(1.0), 20.0);
    QVERIFY(source.isAnimated());

    const VectorSource mid = source.resolvedAt(secondsToUs(0.5));
    double r = 0.0;
    QVERIFY(vectorSlotScalar(mid, QStringLiteral("svg.left.fill.r"), &r));
    QVERIFY2(qAbs(r - 0.5) < 0.02, qPrintable(QString::number(r)));
    QCOMPARE(mid.slotValues.value(QStringLiteral("svg.strokeWidth")).scalar, 12.0);
    QVERIFY(mid.keyframes.isEmpty());
    const VectorSource end = source.resolvedAt(secondsToUs(1.0));
    QVERIFY(isColor(renderAt(end, 0.0, QSize(200, 100)).pixel(30, 50), 255, 0, 0));
    QVERIFY(isColor(renderAt(source.resolvedAt(0), 0.0, QSize(200, 100)).pixel(30, 50), 0, 0, 0));

    const VectorSource loaded = VectorSource::fromJson(source.toJson()).value();
    QCOMPARE(loaded.keyframes.size(), source.keyframes.size());
    QCOMPARE(loaded.keyframes.value(QStringLiteral("svg.strokeWidth")).evaluateAt(secondsToUs(1.0)), 20.0);
    QVERIFY(!VectorSource::fromJson(styledSource().toJson()).value().isAnimated());
    QVERIFY(!styledSource().toJson().contains(QStringLiteral("keyframes")));

    // Unknown keys and the non-scalar visible are refused.
    double probe = 0.0;
    QVERIFY(!vectorSlotScalar(source, QStringLiteral("svg.left.fill"), &probe));
    QVERIFY(!vectorSlotScalar(source, QStringLiteral("svg.left.visible"), &probe));
    QVERIFY(!vectorSlotScalar(source, QStringLiteral("svg.left.nope.r"), &probe));
    QVERIFY(vectorSlotScalar(source, QStringLiteral("svg.opacity"), &probe));
    SvgOverrideKey key;
    QVERIFY(parseSvgOverrideKey(QStringLiteral("svg.a.b.c.fill"), &key));
    QCOMPARE(key.elementId, QStringLiteral("a.b.c"));
    QVERIFY(!parseSvgOverrideKey(QStringLiteral("svg.visible"), &key));
    QVERIFY(!parseSvgOverrideKey(QStringLiteral("accent"), &key));

    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    const Project project = vectorProject(source, 1.0, false);
    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage t0 = compositor.compositeAt(0);
    const QImage t1 = compositor.compositeAt(secondsToUs(1.0) - 1);
    QVERIFY(isColor(t0.pixel(30, 50) | 0xff000000u, 0, 0, 0, 12));
    QVERIFY(isColor(t1.pixel(30, 50) | 0xff000000u, 255, 0, 0, 12));
}

// Skottie animations are not thread-safe; the renderer serialises per document. Eight threads
// hammering the same document at different times must all get the frame they asked for.
void VectorTest::concurrentRenders()
{
    const VectorSource source = slideSource();
    const QImage expect0 = renderAt(source, 0.0, QSize(200, 100));
    const QImage expect1 = renderAt(source, 1.0, QSize(200, 100));
    QVector<QThread *> threads;
    std::atomic<int> failures{0};
    for (int i = 0; i < 8; ++i) {
        QThread *thread = QThread::create([&, i] {
            for (int n = 0; n < 20; ++n) {
                const bool odd = (i + n) % 2 == 1;
                const QImage got = renderAt(source, odd ? 1.0 : 0.0, QSize(200, 100));
                if (got != (odd ? expect1 : expect0))
                    ++failures;
            }
        });
        threads.append(thread);
        thread->start();
    }
    for (QThread *thread : threads) {
        thread->wait();
        delete thread;
    }
    QCOMPARE(failures.load(), 0);
}

void VectorTest::thumbnailIsMidAnimation()
{
    const QImage thumb = straight(vec::renderThumbnail(slideSource(), QSize(100, 50), 0.5));
    QCOMPARE(thumb.size(), QSize(100, 50));
    const QRect box = boundsOf(thumb, 255, 0, 0);
    QVERIFY(box.isValid());
    QVERIFY2(qAbs(box.center().x() - 50) <= 2, qPrintable(QString::number(box.center().x())));
}

namespace {

Project vectorProject(VectorSource source, double speed, bool reverse)
{
    Project project;
    project.setResolution(200, 100);
    project.tracks().clear();
    project.tracks().append(Track{.id = {}, .type = TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    Clip clip;
    clip.id = QStringLiteral("vec");
    clip.type = ClipType::Vector;
    clip.timelineStart = 0;
    clip.timelineDuration = secondsToUs(2.0);
    clip.srcIn = 0;
    clip.srcOut = static_cast<TimeUs>(secondsToUs(2.0) * speed);
    clip.speed = speed;
    clip.reverse = reverse;
    clip.vector = std::move(source);
    setTestRect(clip, 0.0, 0.0, 200.0, 100.0);
    project.tracks()[0].clips.append(clip);
    return project;
}

int redCentreX(const QImage &frame)
{
    return boundsOf(frame.convertToFormat(QImage::Format_RGBA8888), 255, 0, 0).center().x();
}

} // namespace

void VectorTest::compositorRendersVectorClip()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    // File-backed, so the .json path is on the clip: the decoders must leave it alone.
    VectorSource source;
    source.kind = VectorKind::Lottie;
    source.path = QStringLiteral(DRIFT_TEST_DATA_DIR "/vector/slide.json");
    const Project project = vectorProject(source, 1.0, false);
    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage t0 = compositor.compositeAt(0);
    const QImage t1 = compositor.compositeAt(secondsToUs(1.0));
    QCOMPARE(t0.size(), QSize(200, 100));
    QVERIFY2(qAbs(redCentreX(t0) - 30) <= 2, qPrintable(QString::number(redCentreX(t0))));
    QVERIFY2(qAbs(redCentreX(t1) - 100) <= 2, qPrintable(QString::number(redCentreX(t1))));
}

void VectorTest::compositorFollowsSpeedAndReverse()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    {
        VectorSource source = slideSource();
        source.loop = VectorLoop::Hold;
        // 2× speed: half a second in reaches the animation's one-second mark.
        const Project fast = vectorProject(source, 2.0, false);
        FrameCompositor compositor;
        compositor.setProject(&fast);
        QVERIFY2(qAbs(redCentreX(compositor.compositeAt(secondsToUs(0.5))) - 100) <= 2,
                 qPrintable(QString::number(redCentreX(compositor.compositeAt(secondsToUs(0.5))))));
    }
    {
        // Reversed: the clip starts at the animation's end.
        const Project back = vectorProject(slideSource(), 1.0, true);
        FrameCompositor compositor;
        compositor.setProject(&back);
        QVERIFY2(qAbs(redCentreX(compositor.compositeAt(0)) - 170) <= 2,
                 qPrintable(QString::number(redCentreX(compositor.compositeAt(0)))));
        QVERIFY2(qAbs(redCentreX(compositor.compositeAt(secondsToUs(1.0))) - 100) <= 2,
                 qPrintable(QString::number(redCentreX(compositor.compositeAt(secondsToUs(1.0))))));
    }
}

QTEST_MAIN(VectorTest)
#include "tst_vector.moc"
