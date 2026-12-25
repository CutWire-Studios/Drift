#include "core/text/TextStyle.h"

#include "core/effects/Effect.h"
#include "core/text/TextJson.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/text/TextLook.h"
#include "core/text/TextPresetStore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QRandomGenerator>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>

// Static-library resources are only pulled into the link when something references them.
static void initTextStyleResources()
{
    Q_INIT_RESOURCE(drift_text_styles);
}

namespace drift {

QString textAlignToString(TextAlign align)
{
    return json::enumName(align);
}

TextAlign textAlignFromString(const QString &align)
{
    return json::enumFromName<TextAlign>(align).value_or(TextAlign::Center);
}

QString textVAlignToString(TextVAlign valign)
{
    return json::enumName(valign);
}

TextVAlign textVAlignFromString(const QString &valign)
{
    return json::enumFromName<TextVAlign>(valign == QLatin1String("middle") ? QStringLiteral("center") : valign).value_or(TextVAlign::Middle);
}

QString textScrollToString(TextScroll scroll)
{
    return json::enumName(scroll);
}

TextScroll textScrollFromString(const QString &scroll)
{
    return json::enumFromName<TextScroll>(scroll).value_or(TextScroll::None);
}

QPointF textScrollOffset(const TextStyle &style, const QRectF &rest, const QSizeF &canvas,
                         TimeUs clipTimeUs, TimeUs clipDurationUs)
{
    if (style.scroll == TextScroll::None || clipDurationUs <= 0)
        return {};
    const double p = qBound(0.0, double(clipTimeUs) / double(clipDurationUs), 1.0);
    const auto along = [&](double from, double to) { return from + p * (to - from); };
    switch (style.scroll) {
    case TextScroll::RollUp:
        return {0.0, along(style.scrollEnterOffscreen ? canvas.height() - rest.top() : 0.0,
                           style.scrollExitOffscreen ? -rest.bottom() : 0.0)};
    case TextScroll::CrawlLeft:
        return {along(style.scrollEnterOffscreen ? canvas.width() - rest.left() : 0.0,
                      style.scrollExitOffscreen ? -rest.right() : 0.0), 0.0};
    case TextScroll::CrawlRight:
        return {along(style.scrollEnterOffscreen ? -rest.right() : 0.0,
                      style.scrollExitOffscreen ? canvas.width() - rest.left() : 0.0), 0.0};
    case TextScroll::None: break;
    }
    return {};
}

QString textCaseToString(TextCase textCase)
{
    return json::enumName(textCase);
}

TextCase textCaseFromString(const QString &textCase)
{
    return json::enumFromName<TextCase>(textCase).value_or(TextCase::None);
}

QString applyTextCase(const QString &text, TextCase textCase)
{
    QString out = text;
    switch (textCase) {
    case TextCase::None:
        break;
    case TextCase::Upper:
        for (int i = 0; i < out.size(); ++i)
            out[i] = out.at(i).toUpper();
        break;
    case TextCase::Lower:
        for (int i = 0; i < out.size(); ++i)
            out[i] = out.at(i).toLower();
        break;
    case TextCase::Title: {
        static const QString joiners = QStringLiteral("-/([\"'");
        bool wordStart = true;
        for (int i = 0; i < out.size(); ++i) {
            const QChar c = out.at(i);
            if (wordStart && c.isLetter())
                out[i] = c.toUpper();
            wordStart = c.isSpace() || joiners.contains(c);
        }
        break;
    }
    case TextCase::Sentence: {
        bool sentenceStart = true;
        for (int i = 0; i < out.size(); ++i) {
            const QChar c = out.at(i);
            if (c.isLetter()) {
                out[i] = sentenceStart ? c.toUpper() : c.toLower();
                sentenceStart = false;
            } else if (c == u'.' || c == u'!' || c == u'?') {
                // "3.5" keeps its decimal point; only a terminator followed by space starts a sentence.
                sentenceStart = i + 1 >= out.size() || out.at(i + 1).isSpace();
            }
        }
        break;
    }
    }
    return out;
}

QString wordAccentRuleToString(WordAccentRule rule)
{
    return json::enumName(rule);
}

WordAccentRule wordAccentRuleFromString(const QString &rule)
{
    return json::enumFromName<WordAccentRule>(rule).value_or(WordAccentRule::None);
}

// ---------------------------------------------------------------------------------------------
// Accessors

QColor TextStyle::primaryColor() const
{
    const TextShadingLayer *fill = firstTextLayerOfKind(layers, TextLayerKind::Fill, true);
    if (!fill)
        fill = firstTextLayerOfKind(layers, TextLayerKind::Fill, false);
    if (!fill)
        return Qt::white;
    if (fill->paint.kind == TextPaintKind::Gradient && !fill->paint.gradient.stops.isEmpty())
        return fill->paint.gradient.stops.first().color;
    return fill->paint.color;
}

void TextStyle::setPrimaryColor(const QColor &color)
{
    TextShadingLayer *fill = firstTextLayerOfKind(layers, TextLayerKind::Fill, true);
    if (!fill)
        fill = firstTextLayerOfKind(layers, TextLayerKind::Fill, false);
    if (!fill) {
        layers.append(solidFillLayer(color, mintTextLayerId(layers)));
        return;
    }
    if (fill->paint.kind == TextPaintKind::Gradient && !fill->paint.gradient.stops.isEmpty())
        fill->paint.gradient.stops.first().color = color;
    else
        fill->paint.color = color;
}

bool TextHighlight::operator==(const TextHighlight &o) const
{
    return enabled == o.enabled && color == o.color && qFuzzyCompare(padding + 1.0, o.padding + 1.0)
           && qFuzzyCompare(radius + 1.0, o.radius + 1.0) && tweenMs == o.tweenMs && ease.kind == o.ease.kind
           && ease.c1 == o.ease.c1 && ease.c2 == o.ease.c2;
}

bool TextWordUnderline::operator==(const TextWordUnderline &o) const
{
    return enabled == o.enabled && color == o.color && qFuzzyCompare(width + 1.0, o.width + 1.0)
           && qFuzzyCompare(offset + 1.0, o.offset + 1.0) && sweep == o.sweep;
}

bool WordRoleStyle::operator==(const WordRoleStyle &o) const
{
    const auto same = [](const TextHighlight &a, const TextHighlight &b) { return a == b; };
    return colorEnabled == o.colorEnabled && color == o.color && qFuzzyCompare(scale, o.scale)
           && weight == o.weight && italic == o.italic && fontFamily == o.fontFamily
           && strokeEnabled == o.strokeEnabled && strokeColor == o.strokeColor
           && qFuzzyCompare(strokeWidth + 1.0, o.strokeWidth + 1.0) && same(highlight, o.highlight)
           && underline == o.underline && emphasisAnimation == o.emphasisAnimation;
}

int wordAccentRuleRole(WordAccentRule rule)
{
    switch (rule) {
    case WordAccentRule::None:
        return -1;
    case WordAccentRule::Karaoke:
        return kRoleActive;
    default:
        return kRoleEmphasis1;
    }
}

WordRoleStyle roleStyleFromAccent(const WordAccent &accent)
{
    WordRoleStyle r;
    r.colorEnabled = accent.colorEnabled;
    r.color = accent.color;
    r.scale = accent.sizeScale > 0.0 ? accent.sizeScale : 1.0;
    r.strokeEnabled = accent.outlineEnabled;
    r.strokeColor = accent.outlineColor;
    r.strokeWidth = accent.outlineWidth;
    r.highlight = accent.highlight;
    return r;
}

WordRoleStyle textRoleStyle(const TextStyle &style, int role)
{
    if (role >= 0 && role < style.roles.size())
        return style.roles.at(role);
    if (role >= 0 && role == wordAccentRuleRole(style.accent.rule))
        return roleStyleFromAccent(style.accent);
    return {};
}

void syncAccentRole(TextStyle &style)
{
    const int role = wordAccentRuleRole(style.accent.rule);
    if (style.roles.isEmpty() || role < 0)
        return;
    while (style.roles.size() < kWordRoleCount)
        style.roles.append(WordRoleStyle{});
    style.roles[role] = roleStyleFromAccent(style.accent);
}

QColor textFillColor(const TextStyle &style, bool accent)
{
    if (accent && style.accent.colorEnabled)
        return style.accent.color;
    return style.primaryColor();
}

double textStrokeWidth(const TextStyle &style, bool accent)
{
    if (accent && style.accent.outlineEnabled)
        return style.accent.outlineWidth;
    const TextShadingLayer *stroke = firstTextLayerOfKind(style.layers, TextLayerKind::Stroke, true);
    return stroke ? stroke->width : 0.0;
}

QColor textStrokeColor(const TextStyle &style, bool accent)
{
    if (accent && style.accent.outlineEnabled)
        return style.accent.outlineColor;
    const TextShadingLayer *stroke = firstTextLayerOfKind(style.layers, TextLayerKind::Stroke, true);
    return stroke ? stroke->paint.color : QColor(Qt::black);
}

void setSolidFill(TextStyle &style, const QColor &color)
{
    TextShadingLayer *fill = firstTextLayerOfKind(style.layers, TextLayerKind::Fill, false);
    if (!fill) {
        style.layers.append(solidFillLayer(color, mintTextLayerId(style.layers)));
        return;
    }
    fill->enabled = true;
    fill->paint = TextPaint{};
    fill->paint.color = color;
}

QList<TextPreset> textPresets()
{
    return TextStyleCatalog::instance().presets();
}

std::optional<TextPreset> textPresetForId(const QString &id)
{
    if (isUserTextPresetId(id))
        return TextPresetStore::instance().presetForId(id);
    return TextStyleCatalog::instance().presetForId(id);
}

std::optional<TextStyle> textStyleForPresetId(const QString &id)
{
    const std::optional<TextPreset> preset = textPresetForId(id);
    if (!preset)
        return std::nullopt;
    return preset->style;
}

// ---------------------------------------------------------------------------------------------
// Highlight / accent JSON

namespace {

void migrateHighlightJson(json::Generic *highlight)
{
    auto *object = highlight ? highlight->get_if<json::text::Object>() : nullptr;
    if (!object)
        return;
    if (json::Generic *ease = json::text::member(*object, "ease"))
        migrateTextEaseJson(*ease);
}

// A role's underline block was read as enabled unless it said otherwise.
void migrateWordRolesJson(json::Generic &roles)
{
    auto *list = roles.get_if<json::Generic::array_t>();
    if (!list)
        return;
    for (json::Generic &role : *list) {
        auto *object = role.get_if<json::text::Object>();
        if (!object)
            continue;
        migrateHighlightJson(json::text::member(*object, "highlight"));
        json::text::enableByDefault(*object, "underline");
    }
}

} // namespace

QJsonObject textHighlightToJson(const TextHighlight &h)
{
    return json::writeTextObject(h);
}

Expected<TextHighlight> textHighlightFromJson(const QJsonObject &o, const TextHighlight &fallback)
{
    if (o.isEmpty())
        return fallback;
    json::Generic doc = json::toGeneric(o);
    migrateHighlightJson(&doc);
    TextHighlight h = fallback;
    if (!json::readTextOver(h, doc, "text highlight"))
        return std::unexpected(QStringLiteral("unreadable text highlight"));
    return h;
}

QJsonObject wordAccentToJson(const WordAccent &a)
{
    return json::writeTextObject(a);
}

Expected<WordAccent> wordAccentFromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return WordAccent{}; // projects predating style packs: no accent at all
    json::Generic doc = json::toGeneric(o);
    if (auto *object = doc.get_if<json::text::Object>())
        migrateHighlightJson(json::text::member(*object, "highlight"));
    return json::readTextGeneric<WordAccent>(doc, "word accent");
}

QJsonArray wordRolesToJson(const QList<WordRoleStyle> &roles)
{
    return QJsonDocument::fromJson(json::write(roles)).array();
}

Expected<QList<WordRoleStyle>> wordRolesFromJson(const QJsonArray &array)
{
    json::Generic doc = json::toGeneric(array);
    migrateWordRolesJson(doc);
    return json::readTextGeneric<QList<WordRoleStyle>>(doc, "word roles");
}

// ---------------------------------------------------------------------------------------------
// Keyframe keys

namespace {

const QStringList &flatKeyframeKeys()
{
    static const QStringList keys{QStringLiteral("pixelSize"), QStringLiteral("letterSpacing"),
                                  QStringLiteral("lineHeight"), QStringLiteral("boxPadding"),
                                  QStringLiteral("pathBend"), QStringLiteral("fontWeight")};
    return keys;
}

// Legacy flat names → the layer path they map to on a migrated style.
const QMap<QString, QString> &legacyKeyAliases()
{
    static const QMap<QString, QString> aliases{
        {QStringLiteral("outlineWidth"), QStringLiteral("layer.stroke.width")},
        {QStringLiteral("shadowOffsetX"), QStringLiteral("layer.shadow.offsetX")},
        {QStringLiteral("shadowOffsetY"), QStringLiteral("layer.shadow.offsetY")},
        {QStringLiteral("shadowBlur"), QStringLiteral("layer.shadow.blur")},
        {QStringLiteral("shadowOpacity"), QStringLiteral("layer.shadow.opacity")},
        {QStringLiteral("glowRadius"), QStringLiteral("layer.glow.blur")},
        {QStringLiteral("glowOpacity"), QStringLiteral("layer.glow.opacity")},
        {QStringLiteral("gradientAngle"), QStringLiteral("layer.fill.gradient.angle")},
        {QStringLiteral("color.r"), QStringLiteral("layer.fill.color.r")},
        {QStringLiteral("color.g"), QStringLiteral("layer.fill.color.g")},
        {QStringLiteral("color.b"), QStringLiteral("layer.fill.color.b")},
        {QStringLiteral("color.a"), QStringLiteral("layer.fill.color.a")},
    };
    return aliases;
}

} // namespace

QStringList textKeyframeProperties(const TextStyle &s)
{
    QStringList out = flatKeyframeKeys();
    for (const TextShadingLayer &layer : s.layers) {
        for (const QString &field : shadingLayerKeyframeFields(layer))
            out.append(QStringLiteral("layer.%1.%2").arg(layer.id, field));
    }
    return out;
}

QString textKeyframeCanonicalKey(const QString &key, const TextStyle &s)
{
    if (flatKeyframeKeys().contains(key))
        return key;
    QString candidate = key;
    const auto alias = legacyKeyAliases().constFind(key);
    if (alias != legacyKeyAliases().constEnd())
        candidate = *alias;
    LayerKeyPath path;
    if (!parseLayerKey(candidate, &path))
        return {};
    const TextShadingLayer *layer = findTextLayer(s.layers, path.layerId);
    if (!layer)
        return {};
    double probe = 0.0;
    return shadingLayerScalar(*layer, path.field, &probe) ? candidate : QString();
}

QString textKeyframeLabel(const QString &key, const TextStyle &s)
{
    const QString canonical = textKeyframeCanonicalKey(key, s);
    if (canonical == QLatin1String("pixelSize"))
        return QCoreApplication::translate("TextStyle", "Text size");
    if (canonical == QLatin1String("letterSpacing"))
        return QCoreApplication::translate("TextStyle", "Letter spacing");
    if (canonical == QLatin1String("lineHeight"))
        return QCoreApplication::translate("TextStyle", "Line height");
    if (canonical == QLatin1String("boxPadding"))
        return QCoreApplication::translate("TextStyle", "Box padding");
    if (canonical == QLatin1String("pathBend"))
        return QCoreApplication::translate("TextStyle", "Bend");
    if (canonical == QLatin1String("fontWeight"))
        return QCoreApplication::translate("TextStyle", "Font weight");
    return shadingLayerKeyframeLabel(s.layers, canonical.isEmpty() ? key : canonical);
}

bool textStyleScalar(const TextStyle &s, const QString &rawKey, double *out)
{
    const QString key = textKeyframeCanonicalKey(rawKey, s);
    if (key.isEmpty())
        return false;
    if (key == QStringLiteral("pixelSize"))
        *out = s.pixelSize;
    else if (key == QStringLiteral("letterSpacing"))
        *out = s.letterSpacing;
    else if (key == QStringLiteral("lineHeight"))
        *out = s.lineHeight;
    else if (key == QStringLiteral("boxPadding"))
        *out = s.boxPadding;
    else if (key == QStringLiteral("pathBend"))
        *out = s.pathBend;
    else if (key == QStringLiteral("fontWeight"))
        *out = s.fontWeight;
    else {
        LayerKeyPath path;
        parseLayerKey(key, &path);
        return shadingLayerScalar(*findTextLayer(s.layers, path.layerId), path.field, out);
    }
    return true;
}

bool setTextStyleScalar(TextStyle &s, const QString &rawKey, double value)
{
    const QString key = textKeyframeCanonicalKey(rawKey, s);
    if (key.isEmpty())
        return false;
    if (key == QStringLiteral("pixelSize"))
        s.pixelSize = qMax(1, qRound(value));
    else if (key == QStringLiteral("letterSpacing"))
        s.letterSpacing = value;
    else if (key == QStringLiteral("lineHeight"))
        s.lineHeight = value;
    else if (key == QStringLiteral("boxPadding"))
        s.boxPadding = qMax(0.0, value);
    else if (key == QStringLiteral("pathBend"))
        s.pathBend = qBound(-100.0, value, 100.0);
    else if (key == QStringLiteral("fontWeight"))
        s.fontWeight = qBound(1, qRound(value), 1000);
    else {
        LayerKeyPath path;
        parseLayerKey(key, &path);
        return setShadingLayerScalar(*findTextLayer(s.layers, path.layerId), path.field, value);
    }
    return true;
}

bool TextStyle::isAnimated() const
{
    for (auto it = keyframes.constBegin(); it != keyframes.constEnd(); ++it) {
        if (!it->isEmpty() && it->enabled())
            return true;
    }
    return false;
}

TextStyle TextStyle::resolvedAt(TimeUs clipTimeUs) const
{
    TextStyle out = *this;
    for (auto it = keyframes.constBegin(); it != keyframes.constEnd(); ++it) {
        if (!it->isEmpty())
            setTextStyleScalar(out, it.key(), it->evaluateAt(clipTimeUs));
    }
    return out;
}

// ---------------------------------------------------------------------------------------------
// JSON

QJsonObject textStyleToJson(const TextStyle &s)
{
    return json::writeTextObject(s);
}

namespace {

// The v6 flat look, migrated into the four well-known layers in their painting order. Disabled
// layers are still created so toggling one back on restores the old width or blur.
QList<TextShadingLayer> legacyLayersFromJson(const QJsonObject &o)
{
    const auto color = [&](const char *key, const QColor &fallback) {
        return QColor(o.value(QLatin1String(key)).toString(fallback.name(QColor::HexArgb)));
    };
    const auto number = [&](const char *key, double fallback) { return o.value(QLatin1String(key)).toDouble(fallback); };

    TextShadingLayer shadow = shadowLayer(color("shadowColor", QColor(0, 0, 0)), number("shadowOffsetX", 0.0),
                                          number("shadowOffsetY", 4.0), number("shadowBlur", 8.0),
                                          number("shadowOpacity", 0.6));
    shadow.enabled = o.value(QStringLiteral("shadowEnabled")).toBool(false);

    TextShadingLayer glow = glowLayer(color("glowColor", QColor(255, 255, 255)), number("glowRadius", 18.0),
                                      number("glowOpacity", 0.8));
    glow.enabled = o.value(QStringLiteral("glowEnabled")).toBool(false);

    TextShadingLayer stroke = strokeLayer(number("outlineWidth", 2.0), color("outlineColor", QColor(Qt::black)));
    // Projects written before outlineEnabled treated any positive width as on.
    stroke.enabled = o.contains(QStringLiteral("outlineEnabled")) ? o.value(QStringLiteral("outlineEnabled")).toBool()
                                                                  : stroke.width > 0.0;

    TextShadingLayer fill = solidFillLayer(color("color", QColor(Qt::white)));
    const QString fillKind = o.value(QStringLiteral("fillKind")).toString();
    if (fillKind == QLatin1String("linearGradient") || fillKind == QLatin1String("radialGradient")) {
        fill.paint.kind = TextPaintKind::Gradient;
        fill.paint.gradient.kind = fillKind == QLatin1String("radialGradient") ? TextGradientKind::Radial
                                                                                : TextGradientKind::Linear;
        fill.paint.gradient.stops = {{0.0, fill.paint.color}, {1.0, color("colorSecondary", QColor(255, 120, 0))}};
        fill.paint.gradient.angle = number("gradientAngle", 90.0);
    }
    return {shadow, glow, stroke, fill};
}

TextAnimationSet legacyAnimationFromJson(const QJsonObject &o)
{
    TextAnimationSet set;
    bool inIsLoop = false;
    const TextAnimationSlot in = legacyTextAnimationSlot(
        o.value(QStringLiteral("animInKind")).toString(), o.value(QStringLiteral("animInDurationUs")).toInteger(400000),
        o.value(QStringLiteral("animInEase")).toString(), o.value(QStringLiteral("animInUnit")).toString(),
        o.value(QStringLiteral("animInStaggerUs")).toInteger(60000), o.value(QStringLiteral("animInOrder")).toString(),
        &inIsLoop);
    if (inIsLoop)
        set.loop = in;
    else
        set.in = in;
    bool outIsLoop = false;
    const TextAnimationSlot out = legacyTextAnimationSlot(
        o.value(QStringLiteral("animOutKind")).toString(), o.value(QStringLiteral("animOutDurationUs")).toInteger(400000),
        o.value(QStringLiteral("animOutEase")).toString(), o.value(QStringLiteral("animOutUnit")).toString(),
        o.value(QStringLiteral("animOutStaggerUs")).toInteger(60000), o.value(QStringLiteral("animOutOrder")).toString(),
        &outIsLoop);
    if (!outIsLoop) // an exiting Wave was never drawn
        set.out = out;
    return set;
}

} // namespace

namespace {

// The flat keys a style before the layer stack carried; the layers and the animation replace them.
const char *const kFlatStyleKeys[] = {
    "shadowEnabled", "shadowColor", "shadowOffsetX", "shadowOffsetY", "shadowBlur", "shadowOpacity",
    "glowEnabled", "glowColor", "glowRadius", "glowOpacity",
    "outlineEnabled", "outlineWidth", "outlineColor",
    "color", "fillKind", "colorSecondary", "gradientAngle",
    "animInKind", "animInDurationUs", "animInEase", "animInUnit", "animInStaggerUs", "animInOrder",
    "animOutKind", "animOutDurationUs", "animOutEase", "animOutUnit", "animOutStaggerUs", "animOutOrder",
    "lookId", "lookParams", "animation",
};

QString mintLayerId(const QSet<QString> &used)
{
    for (;;) {
        const QString id = QStringLiteral("l%1").arg(QRandomGenerator::global()->bounded(0x1000000u), 6, 16, QLatin1Char('0'));
        if (!used.contains(id))
            return id;
    }
}

} // namespace

void migrateTextStyleJson(json::Generic &style)
{
    using json::Generic;
    using json::text::Object;
    auto *object = style.get_if<Object>();
    if (!object || object->empty())
        return; // old projects: keep defaults

    // T1: projects written before the weight ladder only had a bold flag.
    if (!json::text::member(*object, "fontWeight")) {
        const Generic *bold = json::text::member(*object, "bold");
        const bool isBold = bold && bold->is_boolean() ? bold->get_boolean() : true;
        (*object)["fontWeight"] = json::text::integer(isBold ? 700 : 400);
    }
    object->erase(std::string_view("bold"));
    // The inspector and some packs spell the middle alignment "middle".
    json::text::renameValue(*object, "valign", "middle", "center");

    QList<TextShadingLayer> layers;
    if (!json::text::member(*object, "layers")) {
        // T2, T3: version 6 and older, the flat look and the animIn/animOut kinds.
        const QJsonObject legacy = json::toQJson(style).toObject();
        layers = legacyLayersFromJson(legacy);
        const TextAnimationSet animation = legacyAnimationFromJson(legacy);
        for (const char *key : kFlatStyleKeys)
            object->erase(std::string_view(key));
        (*object)["layers"] = json::toGeneric(layers);
        (*object)["animation"] = json::toGeneric(animation);
    } else {
        Generic *layersJson = json::text::member(*object, "layers");
        if (auto *list = layersJson->get_if<Generic::array_t>()) {
            for (Generic &layer : *list)
                migrateTextShadingLayerJson(layer);
            // Every reader before v48 turned an empty stack into one white fill; v48 keeps it empty.
            if (list->empty())
                list->push_back(json::toGeneric(solidFillLayer(Qt::white)));
            QSet<QString> used;
            for (Generic &layer : *list) {
                if (auto *fields = layer.get_if<Object>())
                    used.insert(QString::fromStdString(json::text::stringOf(json::text::member(*fields, "id"))).toLower());
            }
            used.remove(QString());
            for (Generic &layer : *list) {
                auto *fields = layer.get_if<Object>();
                if (fields && json::text::stringOf(json::text::member(*fields, "id")).empty()) {
                    const QString id = mintLayerId(used);
                    used.insert(id);
                    (*fields)["id"] = json::text::string(id.toStdString());
                }
            }
        }
        if (Generic *animation = json::text::member(*object, "animation"))
            migrateTextAnimationSetJson(*animation);
        Expected<QList<TextShadingLayer>> parsedLayers =
            json::readTolerant<QList<TextShadingLayer>>(json::writeGeneric(*layersJson));
        if (!parsedLayers)
            return;
        layers = std::move(*parsedLayers);
    }

    // T4: a keyframe key is a layer path; the flat names map onto the stack, and a key for a
    // field the style does not have is dropped.
    if (Object *keyframes = json::text::objectAt(*object, "keyframes")) {
        TextStyle probe;
        probe.layers = layers;
        Object kept;
        for (auto &[key, track] : *keyframes) {
            const QString canonical = textKeyframeCanonicalKey(QString::fromStdString(key), probe);
            if (canonical.isEmpty())
                continue;
            migrateKeyframesJson(track);
            kept[canonical.toStdString()] = std::move(track);
        }
        if (kept.empty())
            object->erase(std::string_view("keyframes"));
        else
            *keyframes = std::move(kept);
    }

    migrateHighlightJson(json::text::member(*object, "wordHighlight"));
    if (Object *accent = json::text::objectAt(*object, "accent"))
        migrateHighlightJson(json::text::member(*accent, "highlight"));
    if (Generic *roles = json::text::member(*object, "roles"))
        migrateWordRolesJson(*roles);
}

Expected<TextStyle> textStyleFromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return TextStyle{}; // old projects: keep defaults
    json::Generic doc = json::toGeneric(o);
    migrateTextStyleJson(doc);
    return json::readTextGeneric<TextStyle>(doc, "text style");
}

// ---------------------------------------------------------------------------------------------
// Caption layout and the pack catalog

QString captionChunkingToString(CaptionChunking chunking)
{
    return json::enumName(chunking);
}

CaptionChunking captionChunkingFromString(const QString &chunking)
{
    return json::enumFromName<CaptionChunking>(chunking).value_or(CaptionChunking::Cues);
}

QString captionEmojiToString(CaptionEmoji emoji)
{
    return json::enumName(emoji);
}

CaptionEmoji captionEmojiFromString(const QString &emoji)
{
    return json::enumFromName<CaptionEmoji>(emoji).value_or(CaptionEmoji::Off);
}

QJsonObject captionLayoutToJson(const CaptionLayout &l)
{
    return json::writeTextObject(l);
}

Expected<CaptionLayout> captionLayoutFromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return CaptionLayout{};
    return json::readTextGeneric<CaptionLayout>(json::toGeneric(o), "caption layout");
}

bool textPresetIsCaption(const TextPreset &preset)
{
    return preset.category == QLatin1String("caption") || preset.category == QLatin1String("both");
}

QJsonArray textPresetEffectsToJson(const QList<TextPresetEffect> &effects)
{
    return QJsonDocument::fromJson(json::write(effects)).array();
}

Expected<QList<TextPresetEffect>> textPresetEffectsFromJson(const QJsonArray &array)
{
    Expected<QList<TextPresetEffect>> effects =
        json::readTextGeneric<QList<TextPresetEffect>>(json::toGeneric(array), "preset effects");
    if (!effects)
        return effects;
    effects->removeIf([](const TextPresetEffect &effect) { return effect.id.isEmpty(); });
    return effects;
}

QJsonObject textPresetToJson(const TextPreset &p)
{
    QJsonObject o{
        {QStringLiteral("id"), p.id},
        {QStringLiteral("label"), p.label},
        {QStringLiteral("sampleText"), p.sampleText},
        {QStringLiteral("category"), p.category},
        {QStringLiteral("order"), p.order},
        {QStringLiteral("tags"), QJsonArray::fromStringList(p.tags)},
        {QStringLiteral("style"), textStyleToJson(p.style)},
    };
    if (!p.effects.isEmpty())
        o.insert(QStringLiteral("effects"), textPresetEffectsToJson(p.effects));
    return o;
}

std::optional<TextPreset> textPresetFromJson(const QJsonObject &o)
{
    TextPreset p;
    p.id = o.value(QStringLiteral("id")).toString();
    if (p.id.isEmpty() || !o.value(QStringLiteral("style")).isObject())
        return std::nullopt;
    p.label = o.value(QStringLiteral("label")).toString(p.id);
    p.sampleText = o.value(QStringLiteral("sampleText")).toString();
    p.category = o.value(QStringLiteral("category")).toString(p.category);
    p.order = o.value(QStringLiteral("order")).toInt();
    for (const QJsonValue &tag : o.value(QStringLiteral("tags")).toArray())
        p.tags.append(tag.toString());
    Expected<TextStyle> style = textStyleFromJson(o.value(QStringLiteral("style")).toObject());
    if (!style)
        return std::nullopt;
    p.style = std::move(*style);
    if (o.contains(QStringLiteral("effects"))) {
        Expected<QList<TextPresetEffect>> effects = textPresetEffectsFromJson(o.value(QStringLiteral("effects")).toArray());
        if (!effects)
            return std::nullopt;
        p.effects = std::move(*effects);
    }
    return p;
}

namespace {
QRecursiveMutex g_styleCatalogMutex;
}

TextStyleCatalog &TextStyleCatalog::instance()
{
    static TextStyleCatalog catalog;
    return catalog;
}

QString TextStyleCatalog::userDir()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return base.isEmpty() ? QString() : QDir(base).filePath(QStringLiteral("text-styles"));
}

void TextStyleCatalog::loadDir(const QString &dir, bool builtIn, bool fromAddon) const
{
    const QDir d(dir);
    for (const QFileInfo &info : d.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        std::optional<TextPreset> preset = textPresetFromJson(QJsonDocument::fromJson(file.readAll()).object());
        if (!preset) {
            qWarning("text style %s: not a style pack", qPrintable(info.fileName()));
            continue;
        }
        preset->builtIn = builtIn;
        preset->fromAddon = fromAddon;
        preset->label = QCoreApplication::translate("TextStyle", preset->label.toUtf8().constData());
        preset->sampleText = QCoreApplication::translate("TextStyle", preset->sampleText.toUtf8().constData());
        bool replaced = false;
        for (TextPreset &existing : m_presets) {
            if (existing.id == preset->id) {
                existing = *preset;
                replaced = true;
            }
        }
        if (!replaced)
            m_presets.append(*preset);
    }
}

void TextStyleCatalog::ensureLoaded() const
{
    if (m_loaded)
        return;
    m_loaded = true;
    m_presets.clear();
    initTextStyleResources();
    loadDir(QStringLiteral(":/text-styles"), true, false);
    for (const QString &dir : qEnvironmentVariable("DRIFT_TEXT_STYLES").split(QLatin1Char(':'), Qt::SkipEmptyParts))
        loadDir(dir, true, false);
    if (m_addonRoots) {
        for (const QString &dir : m_addonRoots())
            loadDir(dir, true, true);
    }
    if (!userDir().isEmpty())
        loadDir(userDir(), false, false);
    std::stable_sort(m_presets.begin(), m_presets.end(),
                     [](const TextPreset &a, const TextPreset &b) { return a.order < b.order; });
}

void TextStyleCatalog::setAddonRootsProvider(QStringList (*provider)())
{
    QMutexLocker lock(&g_styleCatalogMutex);
    m_addonRoots = provider;
    m_loaded = false;
    ++m_generation;
}

void TextStyleCatalog::reload()
{
    QMutexLocker lock(&g_styleCatalogMutex);
    m_loaded = false;
    ++m_generation;
    ensureLoaded();
}

int TextStyleCatalog::generation() const
{
    QMutexLocker lock(&g_styleCatalogMutex);
    return m_generation;
}

QList<TextPreset> TextStyleCatalog::presets() const
{
    QMutexLocker lock(&g_styleCatalogMutex);
    ensureLoaded();
    return m_presets;
}

std::optional<TextPreset> TextStyleCatalog::presetForId(const QString &id) const
{
    QMutexLocker lock(&g_styleCatalogMutex);
    ensureLoaded();
    for (const TextPreset &preset : m_presets) {
        if (preset.id == id)
            return preset;
    }
    return std::nullopt;
}

} // namespace drift

namespace drift::json {

template Expected<TextStyle> read<TextStyle>(QByteArrayView);
template Expected<TextStyle> readTolerant<TextStyle>(QByteArrayView);
template QByteArray write<TextStyle>(const TextStyle &, bool);

} // namespace drift::json
