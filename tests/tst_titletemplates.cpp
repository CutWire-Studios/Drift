#include <QtTest>

#include "core/text/TextStyle.h"
#include "core/text/TitleTemplate.h"

class TitleTemplatesTest : public QObject
{
    Q_OBJECT

private slots:
    void shipsTheBuiltInTemplates();
    void instantiatesBackToFrontOnTheCanvas();
    void textOverridesReplacePlaceholders();
    void clipsAreLooselyLinked();
    void creditsTemplateRolls();
    void scrollRollsBottomToTop();
    void scrollCrawlsAndSettles();
    void scrollSurvivesJson();
    void savedClipsRoundTrip();
    void savedFieldsAreKeyedAndUnique();
    void readsTemplateFileMetadata();
};

void TitleTemplatesTest::shipsTheBuiltInTemplates()
{
    const QList<drift::TitleTemplate> all = drift::TitleTemplateCatalog::instance().templates();
    QVERIFY2(all.size() >= 12, qPrintable(QString::number(all.size())));
    QSet<QString> ids;
    for (const drift::TitleTemplate &t : all) {
        QVERIFY2(!ids.contains(t.id), qPrintable(t.id));
        ids.insert(t.id);
        QVERIFY(!t.label.isEmpty());
        QVERIFY(t.durationSec > 0.0);
        QVERIFY2(!t.fields().isEmpty(), qPrintable(t.id));
    }
}

void TitleTemplatesTest::instantiatesBackToFrontOnTheCanvas()
{
    constexpr int kW = 1920;
    constexpr int kH = 1080;
    for (const drift::TitleTemplate &t : drift::TitleTemplateCatalog::instance().templates()) {
        const QList<drift::Clip> clips = drift::instantiateTitleTemplate(t, kW, kH, 2'000'000);
        QCOMPARE(clips.size(), t.elements.size());
        for (const drift::Clip &c : clips) {
            QVERIFY(c.type == drift::ClipType::Text || c.type == drift::ClipType::Shape);
            QVERIFY(c.timelineStart >= 2'000'000);
            QVERIFY(c.timelineEnd() <= 2'000'000 + drift::secondsToUs(t.durationSec) + 1);
            QVERIFY(c.timelineDuration > 0);
            const double cx = c.positionX.evaluateAt(0);
            const double cy = c.positionY.evaluateAt(0);
            QVERIFY2(cx > 0 && cx < kW && cy > 0 && cy < kH, qPrintable(t.id));
        }
    }
}

void TitleTemplatesTest::textOverridesReplacePlaceholders()
{
    const auto tpl = drift::TitleTemplateCatalog::instance().templateForId(QStringLiteral("lt-accent-bar"));
    QVERIFY(tpl);
    const QList<drift::Clip> clips =
        drift::instantiateTitleTemplate(*tpl, 1920, 1080, 0, {{QStringLiteral("name"), QStringLiteral("Ada Lovelace")}});
    QStringList texts;
    for (const drift::Clip &c : clips) {
        if (c.type == drift::ClipType::Text)
            texts.append(c.textContent);
    }
    QVERIFY(texts.contains(QStringLiteral("Ada Lovelace")));
    QVERIFY(texts.contains(QStringLiteral("Creative Director")));
}

void TitleTemplatesTest::clipsAreLooselyLinked()
{
    const auto tpl = drift::TitleTemplateCatalog::instance().templateForId(QStringLiteral("lt-solid-block"));
    QVERIFY(tpl);
    const QList<drift::Clip> clips = drift::instantiateTitleTemplate(*tpl, 1280, 720, 0);
    QVERIFY(clips.size() > 1);
    QSet<QString> ids;
    for (const drift::Clip &c : clips) {
        QVERIFY(!c.linkId.isEmpty());
        QCOMPARE(c.linkId, clips.first().linkId);
        QVERIFY(c.linkLoose);
        ids.insert(c.id);
    }
    QCOMPARE(ids.size(), clips.size());
}

void TitleTemplatesTest::creditsTemplateRolls()
{
    const auto tpl = drift::TitleTemplateCatalog::instance().templateForId(QStringLiteral("credits-roll"));
    QVERIFY(tpl);
    const QList<drift::Clip> clips = drift::instantiateTitleTemplate(*tpl, 1920, 1080, 0);
    QCOMPARE(clips.size(), 1);
    QCOMPARE(clips.first().textStyle.scroll, drift::TextScroll::RollUp);
}

void TitleTemplatesTest::scrollRollsBottomToTop()
{
    drift::TextStyle s;
    s.scroll = drift::TextScroll::RollUp;
    const QRectF rest(300, 100, 1200, 2000); // taller than the canvas
    const QSizeF canvas(1920, 1080);
    const drift::TimeUs dur = 10'000'000;

    // Start: the top edge sits on the canvas bottom.
    const QPointF start = drift::textScrollOffset(s, rest, canvas, 0, dur);
    QCOMPARE(start.x(), 0.0);
    QCOMPARE(rest.top() + start.y(), 1080.0);
    // End: the bottom edge has just left the top.
    const QPointF end = drift::textScrollOffset(s, rest, canvas, dur, dur);
    QCOMPARE(rest.bottom() + end.y(), 0.0);
    // Linear and exact: the midpoint is the mean, and scrubbing past the ends clamps.
    const QPointF mid = drift::textScrollOffset(s, rest, canvas, dur / 2, dur);
    QVERIFY(qAbs(mid.y() - (start.y() + end.y()) / 2) < 1e-6);
    QCOMPARE(drift::textScrollOffset(s, rest, canvas, dur * 3, dur), end);
    QCOMPARE(drift::textScrollOffset(s, rest, canvas, -5, dur), start);

    s.scroll = drift::TextScroll::None;
    QCOMPARE(drift::textScrollOffset(s, rest, canvas, dur / 2, dur), QPointF());
}

void TitleTemplatesTest::scrollCrawlsAndSettles()
{
    drift::TextStyle s;
    s.scroll = drift::TextScroll::CrawlLeft;
    const QRectF rest(-500, 900, 3000, 100);
    const QSizeF canvas(1920, 1080);
    const drift::TimeUs dur = 4'000'000;

    QPointF p = drift::textScrollOffset(s, rest, canvas, 0, dur);
    QCOMPARE(rest.left() + p.x(), 1920.0);
    QCOMPARE(p.y(), 0.0);
    p = drift::textScrollOffset(s, rest, canvas, dur, dur);
    QCOMPARE(rest.right() + p.x(), 0.0);

    s.scroll = drift::TextScroll::CrawlRight;
    p = drift::textScrollOffset(s, rest, canvas, 0, dur);
    QCOMPARE(rest.right() + p.x(), 0.0);
    p = drift::textScrollOffset(s, rest, canvas, dur, dur);
    QCOMPARE(rest.left() + p.x(), 1920.0);

    // Exit on screen: it comes to rest where the frame lays the text out.
    s.scroll = drift::TextScroll::RollUp;
    s.scrollExitOffscreen = false;
    p = drift::textScrollOffset(s, QRectF(0, 200, 800, 400), canvas, dur, dur);
    QCOMPARE(p, QPointF());
}

void TitleTemplatesTest::scrollSurvivesJson()
{
    drift::TextStyle s;
    s.scroll = drift::TextScroll::CrawlRight;
    s.scrollEnterOffscreen = false;
    const drift::TextStyle back = drift::textStyleFromJson(drift::textStyleToJson(s)).value();
    QCOMPARE(back.scroll, drift::TextScroll::CrawlRight);
    QVERIFY(!back.scrollEnterOffscreen);
    QVERIFY(back.scrollExitOffscreen);
    QVERIFY(back.isCrawl());
    QVERIFY(!back.wraps());

    // A style that does not scroll writes nothing extra.
    QVERIFY(!drift::textStyleToJson(drift::TextStyle{}).contains(QStringLiteral("scroll")));
}

void TitleTemplatesTest::savedClipsRoundTrip()
{
    constexpr int kW = 1920;
    constexpr int kH = 1080;
    constexpr drift::TimeUs kStart = 3'000'000;
    for (const drift::TitleTemplate &t : drift::TitleTemplateCatalog::instance().templates()) {
        const QList<drift::Clip> first = drift::instantiateTitleTemplate(t, kW, kH, kStart);
        const auto saved = drift::titleTemplateFromClips(first, kW, kH, QStringLiteral("round-trip"), QStringLiteral("Round trip"),
                                                         QStringLiteral("title"));
        QVERIFY2(saved, qPrintable(t.id));
        QVERIFY(!saved->builtIn);
        // Through the file format, as a user template is.
        const auto reread = drift::TitleTemplate::fromJson(QJsonDocument::fromJson(QJsonDocument(saved->toJson()).toJson()).object());
        QVERIFY2(reread, qPrintable(t.id));
        const QList<drift::Clip> second = drift::instantiateTitleTemplate(*reread, kW, kH, kStart);
        QCOMPARE(second.size(), first.size());
        QVERIFY2(reread->durationSec <= t.durationSec + 1e-3, qPrintable(t.id));

        // The saved template starts at its earliest clip, so a recipe whose first element has a delay
        // lands that much earlier; relative timing is what must survive.
        drift::TimeUs lead = first.first().timelineStart;
        for (const drift::Clip &c : first)
            lead = qMin(lead, c.timelineStart);
        lead -= kStart;
        for (int i = 0; i < first.size(); ++i) {
            const drift::Clip &a = first.at(i);
            const drift::Clip &b = second.at(i);
            const QByteArray where = (t.id + QStringLiteral(" #%1").arg(i)).toUtf8();
            QVERIFY2(a.type == b.type, where);
            QVERIFY2(qAbs(a.timelineStart - lead - b.timelineStart) < 200, where);
            QVERIFY2(qAbs(a.timelineDuration - b.timelineDuration) < 200, where);
            QVERIFY2(qAbs(a.frameW - b.frameW) < 0.1 && qAbs(a.frameH - b.frameH) < 0.1, where);
            QVERIFY2(qAbs(a.positionX.evaluateAt(0) - b.positionX.evaluateAt(0)) < 0.1, where);
            QVERIFY2(qAbs(a.positionY.evaluateAt(0) - b.positionY.evaluateAt(0)) < 0.1, where);
            QVERIFY2(qAbs(a.opacity.evaluateAt(0) - b.opacity.evaluateAt(0)) < 1e-3, where);
            if (a.type == drift::ClipType::Text) {
                const drift::TextStyle &x = a.textStyle;
                const drift::TextStyle &y = b.textStyle;
                QVERIFY2(a.textContent == b.textContent, where);
                QVERIFY2(x.fontFamily == y.fontFamily && x.fontWeight == y.fontWeight && x.italic == y.italic, where);
                QVERIFY2(x.pixelSize == y.pixelSize && x.align == y.align && x.valign == y.valign, where);
                QVERIFY2(x.textCase == y.textCase && x.wordWrap == y.wordWrap && x.scroll == y.scroll, where);
                QVERIFY2(qAbs(x.letterSpacing - y.letterSpacing) < 0.05 && qAbs(x.lineHeight - y.lineHeight) < 1e-3, where);
                QVERIFY2(x.primaryColor() == y.primaryColor(), where);
                QVERIFY2(x.boxEnabled == y.boxEnabled && x.boxColor == y.boxColor, where);
                QVERIFY2(qAbs(x.boxPadding - y.boxPadding) < 0.05 && qAbs(x.boxRadius - y.boxRadius) < 0.05, where);
                QVERIFY2(x.layers.size() == y.layers.size(), where);
                QVERIFY2(x.animation.in.presetId == y.animation.in.presetId, where);
                QVERIFY2(x.animation.out.presetId == y.animation.out.presetId, where);
                QVERIFY2(x.animation.loop.presetId == y.animation.loop.presetId, where);
                QVERIFY2(x.animation.in.params == y.animation.in.params, where);
            } else {
                QVERIFY2(a.shapeStyle.kind == b.shapeStyle.kind, where);
                QVERIFY2(a.shapeStyle.primaryColor() == b.shapeStyle.primaryColor(), where);
                QVERIFY2(qAbs(a.shapeStyle.cornerRadius - b.shapeStyle.cornerRadius) < 0.05, where);
                QVERIFY2(a.animIn.kindId == b.animIn.kindId && a.animOut.kindId == b.animOut.kindId, where);
                QVERIFY2(qAbs(a.animIn.durationUs - b.animIn.durationUs) < 200, where);
                QVERIFY2(qAbs(a.fadeInUs - b.fadeInUs) < 200 && qAbs(a.fadeOutUs - b.fadeOutUs) < 200, where);
            }
        }
    }
}

void TitleTemplatesTest::savedFieldsAreKeyedAndUnique()
{
    const auto tpl = drift::TitleTemplateCatalog::instance().templateForId(QStringLiteral("lt-accent-bar"));
    QVERIFY(tpl);
    QList<drift::Clip> clips = drift::instantiateTitleTemplate(*tpl, 1920, 1080, 0);
    for (drift::Clip &c : clips) {
        if (c.type == drift::ClipType::Text)
            c.name = QStringLiteral("Line One");
    }
    const auto saved = drift::titleTemplateFromClips(clips, 1920, 1080, QStringLiteral("x"), QStringLiteral("X"), QStringLiteral("title"));
    QVERIFY(saved);
    const QList<drift::TitleTemplateField> fields = saved->fields();
    QCOMPARE(fields.size(), 2);
    QCOMPARE(fields.at(0).key, QStringLiteral("line-one"));
    QCOMPARE(fields.at(1).key, QStringLiteral("line-one-2"));
    QCOMPARE(fields.at(0).text, QStringLiteral("Alex Morgan"));

    // Nothing to save from clips the recipe cannot hold.
    QVERIFY(!drift::titleTemplateFromClips({}, 1920, 1080, QStringLiteral("x"), QStringLiteral("X"), QStringLiteral("title")));
}

void TitleTemplatesTest::readsTemplateFileMetadata()
{
    const auto t = drift::TitleTemplate::fromJsonText(
        R"({"format":1,"id":"x","order":7,"duration":99999,"future":true,"elements":[{"type":"text","key":"a","text":"Hi","size":0.05}]})");
    QVERIFY(t.has_value());
    QCOMPARE(t->id, QStringLiteral("x"));
    QCOMPARE(t->label, QStringLiteral("x"));
    QCOMPARE(t->category, QStringLiteral("title"));
    QCOMPARE(t->order, 7);
    QCOMPARE(t->durationSec, 600.0);
    QCOMPARE(t->elements.size(), 1);
    QCOMPARE(t->elements.at(0).toObject().value(QStringLiteral("size")).toDouble(), 0.05);
    QVERIFY(!drift::TitleTemplate::fromJsonText(R"({"elements":[{"type":"text"}]})"));
    QVERIFY(!drift::TitleTemplate::fromJsonText(R"({"id":"x","elements":[{"type":"clip"}]})"));
}

QTEST_MAIN(TitleTemplatesTest)
#include "tst_titletemplates.moc"
