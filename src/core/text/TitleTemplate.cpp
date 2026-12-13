#include "core/text/TitleTemplate.h"

#include "core/animation/ClipAnimation.h"
#include "core/base/Json.h"
#include "core/shapes/ShapeStyle.h"
#include "core/text/TextStyle.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMutex>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>

static void initTitleTemplateResources()
{
    Q_INIT_RESOURCE(drift_title_templates);
}

namespace drift::title_template_wire {

// The recipe's metadata; the elements stay free-form JSON.
struct File
{
    std::optional<QString> id;
    std::optional<QString> label;
    std::optional<QString> category;
    std::optional<double> order;
    std::optional<double> duration;
    QVariantList elements;
};

}

template <>
struct glz::meta<drift::title_template_wire::File>
{
    using T = drift::title_template_wire::File;
    static constexpr auto value = glz::object("id", &T::id, "label", &T::label, "category", &T::category, "order",
                                              &T::order, "duration", &T::duration, "elements", &T::elements);
};

namespace drift {

namespace {

QMutex g_catalogMutex;

QRectF boxOf(const QJsonObject &e, int canvasW, int canvasH)
{
    const QJsonArray b = e.value(QStringLiteral("box")).toArray();
    if (b.size() != 4)
        return QRectF(0.0, 0.35 * canvasH, canvasW, 0.30 * canvasH);
    return QRectF(b.at(0).toDouble() * canvasW, b.at(1).toDouble() * canvasH, b.at(2).toDouble() * canvasW,
                  b.at(3).toDouble() * canvasH);
}

QColor colorOf(const QJsonValue &v, const QColor &fallback)
{
    const QColor c(v.toString());
    return c.isValid() ? c : fallback;
}

QMap<QString, VectorSlotValue> slotParams(const QJsonObject &o)
{
    QMap<QString, VectorSlotValue> params;
    for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
        if (it.key() == QLatin1String("preset"))
            continue;
        if (it.value().isString())
            params.insert(it.key(), VectorSlotValue::fromText(it.value().toString()));
        else if (it.value().isDouble())
            params.insert(it.key(), VectorSlotValue::fromScalar(it.value().toDouble()));
    }
    return params;
}

TextAnimationSlot textSlot(const QJsonObject &o)
{
    TextAnimationSlot slot;
    slot.presetId = o.value(QStringLiteral("preset")).toString();
    slot.params = slotParams(o);
    return slot;
}

ClipAnimation clipAnimation(const QJsonObject &o)
{
    ClipAnimation anim;
    anim.kindId = o.value(QStringLiteral("anim")).toString();
    anim.durationUs = secondsToUs(o.value(QStringLiteral("duration")).toDouble(0.5));
    anim.curve = clipAnimEaseToCurve(clipAnimEaseFromString(o.value(QStringLiteral("ease")).toString(QStringLiteral("easeOut"))));
    return anim;
}

void setFrame(Clip &clip, const QRectF &box)
{
    clip.frameW = qMax(1.0, box.width());
    clip.frameH = qMax(1.0, box.height());
    clip.positionX.setKeyframe(0, box.x() + clip.frameW / 2.0);
    clip.positionY.setKeyframe(0, box.y() + clip.frameH / 2.0);
}

TextStyle textStyleOf(const QJsonObject &e, double refH)
{
    TextStyle s;
    s.fontFamily = e.value(QStringLiteral("font")).toString(s.fontFamily);
    s.fontWeight = qBound(1, e.value(QStringLiteral("weight")).toInt(700), 1000);
    s.italic = e.value(QStringLiteral("italic")).toBool(false);
    s.pixelSize = qBound(8, qRound(e.value(QStringLiteral("size")).toDouble(0.06) * refH), 800);
    s.align = textAlignFromString(e.value(QStringLiteral("align")).toString(QStringLiteral("center")));
    s.valign = textVAlignFromString(e.value(QStringLiteral("valign")).toString(QStringLiteral("middle")));
    s.textCase = textCaseFromString(e.value(QStringLiteral("case")).toString());
    s.letterSpacing = e.value(QStringLiteral("letterSpacing")).toDouble(0.0) * s.pixelSize;
    s.lineHeight = e.value(QStringLiteral("lineHeight")).toDouble(1.2);
    s.wordWrap = e.value(QStringLiteral("wrap")).toBool(true);

    QList<TextShadingLayer> layers;
    const QJsonObject shadow = e.value(QStringLiteral("shadow")).toObject();
    if (!shadow.isEmpty()) {
        layers.append(shadowLayer(colorOf(shadow.value(QStringLiteral("color")), Qt::black),
                                  shadow.value(QStringLiteral("x")).toDouble(0.0) * s.pixelSize,
                                  shadow.value(QStringLiteral("y")).toDouble(0.08) * s.pixelSize,
                                  shadow.value(QStringLiteral("blur")).toDouble(0.15) * s.pixelSize,
                                  shadow.value(QStringLiteral("opacity")).toDouble(0.5)));
        if (shadow.value(QStringLiteral("glow")).toBool(false)) {
            layers.last().kind = TextLayerKind::Glow;
            layers.last().id = QStringLiteral("glow");
        }
    }
    const QJsonObject stroke = e.value(QStringLiteral("stroke")).toObject();
    if (!stroke.isEmpty()) {
        layers.append(strokeLayer(stroke.value(QStringLiteral("width")).toDouble(0.05) * s.pixelSize,
                                  colorOf(stroke.value(QStringLiteral("color")), Qt::black)));
    }
    layers.append(solidFillLayer(colorOf(e.value(QStringLiteral("color")), Qt::white)));
    layers.last().knockout = e.value(QStringLiteral("knockout")).toBool(false);
    s.layers = layers;

    const QJsonObject back = e.value(QStringLiteral("background")).toObject();
    if (!back.isEmpty()) {
        s.boxEnabled = true;
        s.boxColor = colorOf(back.value(QStringLiteral("color")), QColor(0, 0, 0, 160));
        s.boxPadding = back.value(QStringLiteral("padding")).toDouble(0.3) * s.pixelSize;
        s.boxRadius = back.value(QStringLiteral("radius")).toDouble(0.0) * s.pixelSize;
        s.boxFrame = back.value(QStringLiteral("frame")).toBool(false);
    }

    if (e.contains(QStringLiteral("in")))
        s.animation.in = textSlot(e.value(QStringLiteral("in")).toObject());
    if (e.contains(QStringLiteral("out")))
        s.animation.out = textSlot(e.value(QStringLiteral("out")).toObject());
    if (e.contains(QStringLiteral("loop")))
        s.animation.loop = textSlot(e.value(QStringLiteral("loop")).toObject());

    s.scroll = textScrollFromString(e.value(QStringLiteral("scroll")).toString());
    s.scrollEnterOffscreen = e.value(QStringLiteral("scrollEnter")).toBool(true);
    s.scrollExitOffscreen = e.value(QStringLiteral("scrollExit")).toBool(true);
    return s;
}

ShapeStyle shapeStyleOf(const QJsonObject &e, const QRectF &box)
{
    ShapeStyle s;
    s.kind = shapeKindFromString(e.value(QStringLiteral("shape")).toString(QStringLiteral("rectangle")));
    const QColor fill = colorOf(e.value(QStringLiteral("fill")), Qt::white);
    const QJsonObject stroke = e.value(QStringLiteral("stroke")).toObject();
    s.layers = defaultShapeLayers(fill, QColor(), colorOf(stroke.value(QStringLiteral("color")), Qt::white),
                                  stroke.value(QStringLiteral("width")).toDouble(0.0));
    s.setSolidFill(fill);
    if (!stroke.isEmpty())
        s.setStroke(stroke.value(QStringLiteral("width")).toDouble(0.01) * qMin(box.width(), box.height()),
                    colorOf(stroke.value(QStringLiteral("color")), Qt::white));
    s.cornerRadius = e.value(QStringLiteral("radius")).toDouble(0.0) * qMin(box.width(), box.height());
    return s;
}

} // namespace

QList<TitleTemplateField> TitleTemplate::fields() const
{
    QList<TitleTemplateField> out;
    for (const QJsonValue &v : elements) {
        const QJsonObject e = v.toObject();
        if (e.value(QStringLiteral("type")).toString() != QLatin1String("text"))
            continue;
        const QString key = e.value(QStringLiteral("key")).toString();
        if (key.isEmpty())
            continue;
        out.append({key, e.value(QStringLiteral("label")).toString(key), e.value(QStringLiteral("text")).toString()});
    }
    return out;
}

QString TitleTemplate::contentHash() const
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(QJsonDocument(toJson()).toJson(QJsonDocument::Compact));
    return QString::fromLatin1(hash.result().toHex().left(10));
}

QJsonObject TitleTemplate::toJson() const
{
    return QJsonObject{{QStringLiteral("format"), 1},
                       {QStringLiteral("id"), id},
                       {QStringLiteral("label"), label},
                       {QStringLiteral("category"), category},
                       {QStringLiteral("order"), order},
                       {QStringLiteral("duration"), durationSec},
                       {QStringLiteral("elements"), elements}};
}

Expected<TitleTemplate> TitleTemplate::fromJson(const QJsonObject &o)
{
    return fromJsonText(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

Expected<TitleTemplate> TitleTemplate::fromJsonText(const QByteArray &text)
{
    const auto fail = [](const QString &message) { return std::unexpected(message); };
    const auto file = json::readTolerant<title_template_wire::File>(text);
    if (!file)
        return fail(file.error());
    TitleTemplate t;
    t.id = file->id.value_or(QString());
    if (t.id.isEmpty())
        return fail(QStringLiteral("missing id"));
    t.label = file->label.value_or(t.id);
    t.category = file->category.value_or(QStringLiteral("title"));
    t.order = int(file->order.value_or(100));
    t.durationSec = qBound(0.5, file->duration.value_or(5.0), 600.0);
    t.elements = QJsonArray::fromVariantList(file->elements);
    if (t.elements.isEmpty())
        return fail(QStringLiteral("no elements"));
    for (const QJsonValue &v : std::as_const(t.elements)) {
        const QString type = v.toObject().value(QStringLiteral("type")).toString();
        if (type != QLatin1String("text") && type != QLatin1String("shape"))
            return fail(QStringLiteral("element type must be text or shape"));
    }
    return t;
}

TitleTemplateCatalog &TitleTemplateCatalog::instance()
{
    static TitleTemplateCatalog catalog;
    return catalog;
}

QString TitleTemplateCatalog::userDir()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return base.isEmpty() ? QString() : QDir(base).filePath(QStringLiteral("title-templates"));
}

void TitleTemplateCatalog::loadDir(const QString &dir, bool builtIn) const
{
    for (const QFileInfo &info : QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        auto tpl = TitleTemplate::fromJsonText(file.readAll());
        if (!tpl) {
            qWarning("title template %s: %s", qPrintable(info.fileName()), qPrintable(tpl.error()));
            continue;
        }
        tpl->builtIn = builtIn;
        tpl->path = builtIn ? QString() : info.absoluteFilePath();
        bool replaced = false;
        for (TitleTemplate &existing : m_templates) {
            if (existing.id == tpl->id) {
                existing = *tpl;
                replaced = true;
            }
        }
        if (!replaced)
            m_templates.append(*tpl);
    }
}

void TitleTemplateCatalog::ensureLoaded() const
{
    if (m_loaded)
        return;
    m_loaded = true;
    m_templates.clear();
    initTitleTemplateResources();
    loadDir(QStringLiteral(":/title-templates"), true);
    for (const QString &dir : qEnvironmentVariable("DRIFT_TITLE_TEMPLATES").split(QLatin1Char(':'), Qt::SkipEmptyParts))
        loadDir(dir, true);
    if (m_addonRoots) {
        for (const QString &dir : m_addonRoots())
            loadDir(dir, true);
    }
    if (!userDir().isEmpty())
        loadDir(userDir(), false);
    std::stable_sort(m_templates.begin(), m_templates.end(),
                     [](const TitleTemplate &a, const TitleTemplate &b) { return a.order < b.order; });
}

void TitleTemplateCatalog::setAddonRootsProvider(QStringList (*provider)())
{
    QMutexLocker lock(&g_catalogMutex);
    m_addonRoots = provider;
    m_loaded = false;
}

void TitleTemplateCatalog::reload()
{
    QMutexLocker lock(&g_catalogMutex);
    m_loaded = false;
    ensureLoaded();
}

QList<TitleTemplate> TitleTemplateCatalog::templates() const
{
    QMutexLocker lock(&g_catalogMutex);
    ensureLoaded();
    return m_templates;
}

std::optional<TitleTemplate> TitleTemplateCatalog::templateForId(const QString &id) const
{
    QMutexLocker lock(&g_catalogMutex);
    ensureLoaded();
    for (const TitleTemplate &t : m_templates) {
        if (t.id == id)
            return t;
    }
    return std::nullopt;
}

QList<Clip> instantiateTitleTemplate(const TitleTemplate &tpl, int canvasW, int canvasH, TimeUs startUs,
                                     const QMap<QString, QString> &texts)
{
    canvasW = qMax(1, canvasW);
    canvasH = qMax(1, canvasH);
    // Sizes follow a 16:9 frame of the same width, so a portrait project does not get type taller
    // than it is wide.
    const double refH = qMin<double>(canvasH, canvasW * 9.0 / 16.0);
    const QString linkId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const TimeUs total = secondsToUs(tpl.durationSec);

    QList<Clip> clips;
    for (const QJsonValue &v : tpl.elements) {
        const QJsonObject e = v.toObject();
        const TimeUs delay = secondsToUs(qMax(0.0, e.value(QStringLiteral("start")).toDouble(0.0)));
        const TimeUs trim = secondsToUs(qMax(0.0, e.value(QStringLiteral("end")).toDouble(0.0)));
        const TimeUs duration = qMax<TimeUs>(secondsToUs(0.2), total - delay - trim);
        const QRectF box = boxOf(e, canvasW, canvasH);

        Clip clip;
        clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        clip.linkId = linkId;
        clip.linkLoose = true;
        clip.timelineStart = startUs + delay;
        clip.timelineDuration = duration;
        clip.srcIn = 0;
        clip.srcOut = duration;
        clip.name = e.value(QStringLiteral("name")).toString();
        setFrame(clip, box);
        if (e.contains(QStringLiteral("opacity")))
            clip.opacity.setKeyframe(0, qBound(0.0, e.value(QStringLiteral("opacity")).toDouble(1.0), 1.0));

        if (e.value(QStringLiteral("type")).toString() == QLatin1String("text")) {
            clip.type = ClipType::Text;
            const QString key = e.value(QStringLiteral("key")).toString();
            const QString text = texts.value(key, e.value(QStringLiteral("text")).toString());
            clip.textContent = text;
            if (clip.name.isEmpty())
                clip.name = text.left(32);
            clip.textStyle = textStyleOf(e, refH);
        } else {
            clip.type = ClipType::Shape;
            if (clip.name.isEmpty())
                clip.name = e.value(QStringLiteral("shape")).toString(QStringLiteral("Shape"));
            clip.shapeStyle = shapeStyleOf(e, box);
            if (e.contains(QStringLiteral("in")))
                clip.animIn = clipAnimation(e.value(QStringLiteral("in")).toObject());
            if (e.contains(QStringLiteral("out")))
                clip.animOut = clipAnimation(e.value(QStringLiteral("out")).toObject());
            clip.fadeInUs = secondsToUs(e.value(QStringLiteral("fadeIn")).toDouble(0.0));
            clip.fadeOutUs = secondsToUs(e.value(QStringLiteral("fadeOut")).toDouble(0.0));
        }
        clips.append(clip);
    }
    return clips;
}

namespace {

double fraction(double v)
{
    return static_cast<double>(qRound64(v * 100000.0)) / 100000.0;
}

QString colorName(const QColor &c)
{
    return c.name(c.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb).toUpper();
}

QJsonObject slotJson(const TextAnimationSlot &slot)
{
    QJsonObject o{{QStringLiteral("preset"), slot.presetId}};
    for (auto it = slot.params.constBegin(); it != slot.params.constEnd(); ++it) {
        if (it.value().type == VectorSlotValue::Type::Text)
            o.insert(it.key(), it.value().text);
        else if (it.value().type == VectorSlotValue::Type::Scalar)
            o.insert(it.key(), it.value().scalar);
    }
    return o;
}

QJsonObject clipAnimationJson(const ClipAnimation &anim)
{
    const QString ease = anim.curve == FadeCurve::Linear ? QStringLiteral("linear")
                         : anim.curve == FadeCurve::Smooth ? QStringLiteral("easeInOut")
                                                           : QStringLiteral("easeOut");
    return QJsonObject{{QStringLiteral("anim"), anim.kindId},
                       {QStringLiteral("duration"), usToSeconds(anim.durationUs)},
                       {QStringLiteral("ease"), ease}};
}

QString slugOf(const QString &text)
{
    QString out;
    for (const QChar c : text.toLower()) {
        if (c.isLetterOrNumber() && c.unicode() < 128)
            out += c;
        else if (!out.isEmpty() && !out.endsWith(QLatin1Char('-')))
            out += QLatin1Char('-');
    }
    while (out.endsWith(QLatin1Char('-')))
        out.chop(1);
    return out;
}

} // namespace

std::optional<TitleTemplate> titleTemplateFromClips(const QList<Clip> &clips, int canvasW, int canvasH,
                                                    const QString &id, const QString &label,
                                                    const QString &category)
{
    canvasW = qMax(1, canvasW);
    canvasH = qMax(1, canvasH);
    const double refH = qMin<double>(canvasH, canvasW * 9.0 / 16.0);

    QList<const Clip *> usable;
    for (const Clip &c : clips) {
        if (c.type == ClipType::Text || c.type == ClipType::Shape)
            usable.append(&c);
    }
    if (usable.isEmpty())
        return std::nullopt;

    TimeUs first = usable.first()->timelineStart;
    TimeUs last = usable.first()->timelineEnd();
    for (const Clip *c : usable) {
        first = qMin(first, c->timelineStart);
        last = qMax(last, c->timelineEnd());
    }

    QJsonArray elements;
    QSet<QString> keys;
    for (const Clip *c : usable) {
        const double w = c->frameW > 0 ? c->frameW : canvasW;
        const double h = c->frameH > 0 ? c->frameH : canvasH;
        const double cx = c->positionX.evaluateAt(0);
        const double cy = c->positionY.evaluateAt(0);
        const TimeUs delay = c->timelineStart - first;
        const TimeUs trim = qMax<TimeUs>(0, last - c->timelineEnd());

        QJsonObject e;
        e.insert(QStringLiteral("box"), QJsonArray{fraction((cx - w / 2.0) / canvasW), fraction((cy - h / 2.0) / canvasH),
                                                  fraction(w / canvasW), fraction(h / canvasH)});
        if (delay > 0)
            e.insert(QStringLiteral("start"), fraction(usToSeconds(delay)));
        if (trim > 0)
            e.insert(QStringLiteral("end"), fraction(usToSeconds(trim)));
        const double opacity = c->opacity.evaluateAt(0);
        if (qAbs(opacity - 1.0) > 0.001)
            e.insert(QStringLiteral("opacity"), fraction(opacity));

        if (c->type == ClipType::Text) {
            const TextStyle &s = c->textStyle;
            const double px = qMax(1, s.pixelSize);
            e.insert(QStringLiteral("type"), QStringLiteral("text"));

            QString base = slugOf(c->name.isEmpty() ? c->textContent.left(24) : c->name);
            if (base.isEmpty())
                base = QStringLiteral("text");
            QString key = base;
            for (int n = 2; keys.contains(key); ++n)
                key = base + QLatin1Char('-') + QString::number(n);
            keys.insert(key);
            e.insert(QStringLiteral("key"), key);
            e.insert(QStringLiteral("label"), c->name.isEmpty() ? c->textContent.left(24) : c->name);
            e.insert(QStringLiteral("text"), c->textContent);
            if (!c->name.isEmpty() && c->name != c->textContent.left(32))
                e.insert(QStringLiteral("name"), c->name);

            e.insert(QStringLiteral("font"), s.fontFamily);
            e.insert(QStringLiteral("weight"), s.fontWeight);
            if (s.italic)
                e.insert(QStringLiteral("italic"), true);
            e.insert(QStringLiteral("size"), fraction(s.pixelSize / refH));
            e.insert(QStringLiteral("align"), textAlignToString(s.align));
            e.insert(QStringLiteral("valign"), textVAlignToString(s.valign));
            if (s.textCase != TextCase::None)
                e.insert(QStringLiteral("case"), textCaseToString(s.textCase));
            if (s.letterSpacing != 0.0)
                e.insert(QStringLiteral("letterSpacing"), fraction(s.letterSpacing / px));
            e.insert(QStringLiteral("lineHeight"), s.lineHeight);
            if (!s.wordWrap)
                e.insert(QStringLiteral("wrap"), false);
            e.insert(QStringLiteral("color"), colorName(s.primaryColor()));

            const TextShadingLayer *shadow = firstTextLayerOfKind(s.layers, TextLayerKind::Shadow);
            const bool glow = !shadow;
            if (glow)
                shadow = firstTextLayerOfKind(s.layers, TextLayerKind::Glow);
            if (shadow) {
                QJsonObject shadowJson{{QStringLiteral("color"), colorName(shadow->paint.color)},
                                       {QStringLiteral("x"), fraction(shadow->offsetX / px)},
                                       {QStringLiteral("y"), fraction(shadow->offsetY / px)},
                                       {QStringLiteral("blur"), fraction(shadow->blur / px)},
                                       {QStringLiteral("opacity"), fraction(shadow->opacity)}};
                if (glow)
                    shadowJson.insert(QStringLiteral("glow"), true);
                e.insert(QStringLiteral("shadow"), shadowJson);
            }
            if (const TextShadingLayer *stroke = firstTextLayerOfKind(s.layers, TextLayerKind::Stroke)) {
                e.insert(QStringLiteral("stroke"),
                         QJsonObject{{QStringLiteral("width"), fraction(stroke->width / px)},
                                     {QStringLiteral("color"), colorName(stroke->paint.color)}});
            }
            if (s.boxEnabled) {
                QJsonObject background{{QStringLiteral("color"), colorName(s.boxColor)},
                                       {QStringLiteral("padding"), fraction(s.boxPadding / px)},
                                       {QStringLiteral("radius"), fraction(s.boxRadius / px)}};
                if (s.boxFrame)
                    background.insert(QStringLiteral("frame"), true);
                e.insert(QStringLiteral("background"), background);
            }
            if (const TextShadingLayer *fill = firstTextLayerOfKind(s.layers, TextLayerKind::Fill); fill && fill->knockout)
                e.insert(QStringLiteral("knockout"), true);
            if (!s.animation.in.presetId.isEmpty())
                e.insert(QStringLiteral("in"), slotJson(s.animation.in));
            if (!s.animation.out.presetId.isEmpty())
                e.insert(QStringLiteral("out"), slotJson(s.animation.out));
            if (!s.animation.loop.presetId.isEmpty())
                e.insert(QStringLiteral("loop"), slotJson(s.animation.loop));
            if (s.scroll != TextScroll::None) {
                e.insert(QStringLiteral("scroll"), textScrollToString(s.scroll));
                e.insert(QStringLiteral("scrollEnter"), s.scrollEnterOffscreen);
                e.insert(QStringLiteral("scrollExit"), s.scrollExitOffscreen);
            }
        } else {
            const ShapeStyle &s = c->shapeStyle;
            const double minSide = qMax(1.0, qMin(w, h));
            e.insert(QStringLiteral("type"), QStringLiteral("shape"));
            e.insert(QStringLiteral("shape"), shapeKindToString(s.kind));
            if (!c->name.isEmpty())
                e.insert(QStringLiteral("name"), c->name);
            e.insert(QStringLiteral("fill"), colorName(s.primaryColor()));
            if (const TextShadingLayer *stroke = firstTextLayerOfKind(s.layers, TextLayerKind::Stroke)) {
                e.insert(QStringLiteral("stroke"),
                         QJsonObject{{QStringLiteral("width"), fraction(stroke->width / minSide)},
                                     {QStringLiteral("color"), colorName(stroke->paint.color)}});
            }
            if (s.cornerRadius > 0.0)
                e.insert(QStringLiteral("radius"), fraction(s.cornerRadius / minSide));
            if (!c->animIn.isNone())
                e.insert(QStringLiteral("in"), clipAnimationJson(c->animIn));
            if (!c->animOut.isNone())
                e.insert(QStringLiteral("out"), clipAnimationJson(c->animOut));
            if (c->fadeInUs > 0)
                e.insert(QStringLiteral("fadeIn"), fraction(usToSeconds(c->fadeInUs)));
            if (c->fadeOutUs > 0)
                e.insert(QStringLiteral("fadeOut"), fraction(usToSeconds(c->fadeOutUs)));
        }
        elements.append(e);
    }

    TitleTemplate t;
    t.id = id;
    t.label = label;
    t.category = category;
    t.order = 1000;
    t.durationSec = qBound(0.5, usToSeconds(last - first), 600.0);
    t.elements = elements;
    t.builtIn = false;
    return t;
}

} // namespace drift
