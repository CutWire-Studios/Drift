#include "core/text/TextStyle.h"

#include "core/effects/Effect.h"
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
    switch (align) {
    case TextAlign::Left:
        return QStringLiteral("left");
    case TextAlign::Right:
        return QStringLiteral("right");
    case TextAlign::Center:
        return QStringLiteral("center");
    }
    return QStringLiteral("center");
}

TextAlign textAlignFromString(const QString &align)
{
    if (align == QStringLiteral("left"))
        return TextAlign::Left;
    if (align == QStringLiteral("right"))
        return TextAlign::Right;
    return TextAlign::Center;
}

QString textVAlignToString(TextVAlign valign)
{
    switch (valign) {
    case TextVAlign::Top:
        return QStringLiteral("top");
    case TextVAlign::Bottom:
        return QStringLiteral("bottom");
    case TextVAlign::Middle:
        return QStringLiteral("center");
    }
    return QStringLiteral("center");
}

TextVAlign textVAlignFromString(const QString &valign)
{
    if (valign == QStringLiteral("top"))
        return TextVAlign::Top;
    if (valign == QStringLiteral("bottom"))
        return TextVAlign::Bottom;
    return TextVAlign::Middle;
}

QString textScrollToString(TextScroll scroll)
{
    switch (scroll) {
    case TextScroll::RollUp: return QStringLiteral("rollUp");
    case TextScroll::CrawlLeft: return QStringLiteral("crawlLeft");
    case TextScroll::CrawlRight: return QStringLiteral("crawlRight");
    case TextScroll::None: break;
    }
    return QStringLiteral("none");
}

TextScroll textScrollFromString(const QString &scroll)
{
    if (scroll == QLatin1String("rollUp"))
        return TextScroll::RollUp;
    if (scroll == QLatin1String("crawlLeft"))
        return TextScroll::CrawlLeft;
    if (scroll == QLatin1String("crawlRight"))
        return TextScroll::CrawlRight;
    return TextScroll::None;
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
    switch (textCase) {
    case TextCase::None:
        return QStringLiteral("none");
    case TextCase::Upper:
        return QStringLiteral("upper");
    case TextCase::Lower:
        return QStringLiteral("lower");
    case TextCase::Title:
        return QStringLiteral("title");
    case TextCase::Sentence:
        return QStringLiteral("sentence");
    }
    return QStringLiteral("none");
}

TextCase textCaseFromString(const QString &textCase)
{
    if (textCase == QStringLiteral("upper"))
        return TextCase::Upper;
    if (textCase == QStringLiteral("lower"))
        return TextCase::Lower;
    if (textCase == QStringLiteral("title"))
        return TextCase::Title;
    if (textCase == QStringLiteral("sentence"))
        return TextCase::Sentence;
    return TextCase::None;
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
    switch (rule) {
    case WordAccentRule::FirstWord:
        return QStringLiteral("firstWord");
    case WordAccentRule::LastWord:
        return QStringLiteral("lastWord");
    case WordAccentRule::EveryOther:
        return QStringLiteral("everyOther");
    case WordAccentRule::EveryNth:
        return QStringLiteral("everyNth");
    case WordAccentRule::LongestWord:
        return QStringLiteral("longestWord");
    case WordAccentRule::RandomStable:
        return QStringLiteral("randomStable");
    case WordAccentRule::Karaoke:
        return QStringLiteral("karaoke");
    case WordAccentRule::None:
        return QStringLiteral("none");
    }
    return QStringLiteral("none");
}

WordAccentRule wordAccentRuleFromString(const QString &rule)
{
    if (rule == QStringLiteral("firstWord"))
        return WordAccentRule::FirstWord;
    if (rule == QStringLiteral("lastWord"))
        return WordAccentRule::LastWord;
    if (rule == QStringLiteral("everyOther"))
        return WordAccentRule::EveryOther;
    if (rule == QStringLiteral("everyNth"))
        return WordAccentRule::EveryNth;
    if (rule == QStringLiteral("longestWord"))
        return WordAccentRule::LongestWord;
    if (rule == QStringLiteral("randomStable"))
        return WordAccentRule::RandomStable;
    if (rule == QStringLiteral("karaoke"))
        return WordAccentRule::Karaoke;
    return WordAccentRule::None;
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

QJsonObject textHighlightToJson(const TextHighlight &h)
{
    QJsonObject o{
        {QStringLiteral("enabled"), h.enabled},
        {QStringLiteral("color"), h.color.name(QColor::HexArgb)},
        {QStringLiteral("padding"), h.padding},
        {QStringLiteral("radius"), h.radius},
    };
    if (h.tweenMs > 0) {
        o.insert(QStringLiteral("tweenMs"), h.tweenMs);
        o.insert(QStringLiteral("ease"), textEaseSpecToJson(h.ease));
    }
    return o;
}

TextHighlight textHighlightFromJson(const QJsonObject &o, const TextHighlight &fallback)
{
    TextHighlight h = fallback;
    if (o.isEmpty())
        return h;
    h.enabled = o.value(QStringLiteral("enabled")).toBool(h.enabled);
    h.color = QColor(o.value(QStringLiteral("color")).toString(h.color.name(QColor::HexArgb)));
    h.padding = o.value(QStringLiteral("padding")).toDouble(h.padding);
    h.radius = o.value(QStringLiteral("radius")).toDouble(h.radius);
    h.tweenMs = qMax(0, o.value(QStringLiteral("tweenMs")).toInt(h.tweenMs));
    if (o.contains(QStringLiteral("ease")))
        h.ease = textEaseSpecFromJson(o.value(QStringLiteral("ease")));
    return h;
}

QJsonObject wordAccentToJson(const WordAccent &a)
{
    return QJsonObject{
        {QStringLiteral("rule"), wordAccentRuleToString(a.rule)},
        {QStringLiteral("n"), a.n},
        {QStringLiteral("phase"), a.phase},
        {QStringLiteral("colorEnabled"), a.colorEnabled},
        {QStringLiteral("color"), a.color.name(QColor::HexArgb)},
        {QStringLiteral("sizeScale"), a.sizeScale},
        {QStringLiteral("outlineEnabled"), a.outlineEnabled},
        {QStringLiteral("outlineWidth"), a.outlineWidth},
        {QStringLiteral("outlineColor"), a.outlineColor.name(QColor::HexArgb)},
        {QStringLiteral("highlight"), textHighlightToJson(a.highlight)},
    };
}

WordAccent wordAccentFromJson(const QJsonObject &o)
{
    WordAccent a;
    if (o.isEmpty())
        return a; // projects predating style packs: no accent at all
    a.rule = wordAccentRuleFromString(o.value(QStringLiteral("rule")).toString());
    a.n = o.value(QStringLiteral("n")).toInt(a.n);
    a.phase = o.value(QStringLiteral("phase")).toInt(a.phase);
    a.colorEnabled = o.value(QStringLiteral("colorEnabled")).toBool(a.colorEnabled);
    a.color = QColor(o.value(QStringLiteral("color")).toString(a.color.name(QColor::HexArgb)));
    a.sizeScale = o.value(QStringLiteral("sizeScale")).toDouble(a.sizeScale);
    a.outlineEnabled = o.value(QStringLiteral("outlineEnabled")).toBool(a.outlineEnabled);
    a.outlineWidth = o.value(QStringLiteral("outlineWidth")).toDouble(a.outlineWidth);
    a.outlineColor = QColor(o.value(QStringLiteral("outlineColor")).toString(a.outlineColor.name(QColor::HexArgb)));
    a.highlight = textHighlightFromJson(o.value(QStringLiteral("highlight")).toObject(), a.highlight);
    return a;
}

QJsonArray wordRolesToJson(const QList<WordRoleStyle> &roles)
{
    QJsonArray array;
    for (const WordRoleStyle &r : roles) {
        QJsonObject o{
            {QStringLiteral("colorEnabled"), r.colorEnabled},
            {QStringLiteral("color"), r.color.name(QColor::HexArgb)},
            {QStringLiteral("scale"), r.scale},
            {QStringLiteral("strokeEnabled"), r.strokeEnabled},
            {QStringLiteral("strokeColor"), r.strokeColor.name(QColor::HexArgb)},
            {QStringLiteral("strokeWidth"), r.strokeWidth},
            {QStringLiteral("highlight"), textHighlightToJson(r.highlight)},
        };
        if (r.weight > 0)
            o.insert(QStringLiteral("weight"), r.weight);
        if (r.italic >= 0)
            o.insert(QStringLiteral("italic"), r.italic == 1);
        if (!r.fontFamily.isEmpty())
            o.insert(QStringLiteral("fontFamily"), r.fontFamily);
        if (r.underline.enabled)
            o.insert(QStringLiteral("underline"),
                     QJsonObject{{QStringLiteral("enabled"), true},
                                 {QStringLiteral("color"), r.underline.color.name(QColor::HexArgb)},
                                 {QStringLiteral("width"), r.underline.width},
                                 {QStringLiteral("offset"), r.underline.offset},
                                 {QStringLiteral("sweep"), r.underline.sweep}});
        if (!r.emphasisAnimation.isEmpty())
            o.insert(QStringLiteral("emphasisAnimation"), r.emphasisAnimation);
        array.append(o);
    }
    return array;
}

QList<WordRoleStyle> wordRolesFromJson(const QJsonArray &array)
{
    QList<WordRoleStyle> roles;
    for (const QJsonValue &v : array) {
        const QJsonObject o = v.toObject();
        WordRoleStyle r;
        r.colorEnabled = o.value(QStringLiteral("colorEnabled")).toBool(r.colorEnabled);
        r.color = QColor(o.value(QStringLiteral("color")).toString(r.color.name(QColor::HexArgb)));
        r.scale = o.value(QStringLiteral("scale")).toDouble(r.scale);
        r.weight = o.value(QStringLiteral("weight")).toInt(0);
        r.italic = o.contains(QStringLiteral("italic")) ? (o.value(QStringLiteral("italic")).toBool() ? 1 : 0) : -1;
        r.fontFamily = o.value(QStringLiteral("fontFamily")).toString();
        r.strokeEnabled = o.value(QStringLiteral("strokeEnabled")).toBool(r.strokeEnabled);
        r.strokeColor = QColor(o.value(QStringLiteral("strokeColor")).toString(r.strokeColor.name(QColor::HexArgb)));
        r.strokeWidth = o.value(QStringLiteral("strokeWidth")).toDouble(r.strokeWidth);
        r.highlight = textHighlightFromJson(o.value(QStringLiteral("highlight")).toObject(), r.highlight);
        const QJsonObject underline = o.value(QStringLiteral("underline")).toObject();
        if (!underline.isEmpty()) {
            r.underline.enabled = underline.value(QStringLiteral("enabled")).toBool(true);
            r.underline.color = QColor(underline.value(QStringLiteral("color")).toString(r.underline.color.name(QColor::HexArgb)));
            r.underline.width = underline.value(QStringLiteral("width")).toDouble(r.underline.width);
            r.underline.offset = underline.value(QStringLiteral("offset")).toDouble(r.underline.offset);
            r.underline.sweep = underline.value(QStringLiteral("sweep")).toBool(false);
        }
        r.emphasisAnimation = o.value(QStringLiteral("emphasisAnimation")).toString();
        roles.append(r);
    }
    return roles;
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
    QJsonObject keyframesJson;
    for (auto it = s.keyframes.constBegin(); it != s.keyframes.constEnd(); ++it) {
        if (!it->isEmpty())
            keyframesJson.insert(it.key(), keyframesToJson(it.value()));
    }
    QJsonArray layers;
    for (const TextShadingLayer &layer : s.layers)
        layers.append(textShadingLayerToJson(layer));
    QJsonObject lookParams;
    for (auto it = s.lookParams.constBegin(); it != s.lookParams.constEnd(); ++it)
        lookParams.insert(it.key(), it->toJson());
    QJsonObject json{
        {QStringLiteral("packId"), s.packId},
        {QStringLiteral("fontFamily"), s.fontFamily},
        {QStringLiteral("pixelSize"), s.pixelSize},
        {QStringLiteral("fontWeight"), s.fontWeight},
        {QStringLiteral("italic"), s.italic},
        {QStringLiteral("layers"), layers},
        {QStringLiteral("pathBend"), s.pathBend},
        {QStringLiteral("align"), textAlignToString(s.align)},
        {QStringLiteral("valign"), textVAlignToString(s.valign)},
        {QStringLiteral("wordWrap"), s.wordWrap},
        {QStringLiteral("lineHeight"), s.lineHeight},
        {QStringLiteral("letterSpacing"), s.letterSpacing},
        {QStringLiteral("textCase"), textCaseToString(s.textCase)},
        {QStringLiteral("boxEnabled"), s.boxEnabled},
        {QStringLiteral("boxColor"), s.boxColor.name(QColor::HexArgb)},
        {QStringLiteral("boxPadding"), s.boxPadding},
        {QStringLiteral("boxRadius"), s.boxRadius},
        {QStringLiteral("boxFrame"), s.boxFrame},
        {QStringLiteral("wordHighlight"), textHighlightToJson(s.wordHighlight)},
        {QStringLiteral("underlineEnabled"), s.underlineEnabled},
        {QStringLiteral("underlineColor"), s.underlineColor.name(QColor::HexArgb)},
        {QStringLiteral("underlineWidth"), s.underlineWidth},
        {QStringLiteral("underlineOffset"), s.underlineOffset},
        {QStringLiteral("strikethroughEnabled"), s.strikethroughEnabled},
        {QStringLiteral("accent"), wordAccentToJson(s.accent)},
        {QStringLiteral("animation"), textAnimationSetToJson(s.animation)},
    };
    if (!s.roles.isEmpty())
        json.insert(QStringLiteral("roles"), wordRolesToJson(s.roles));
    if (!s.caption.isDefault())
        json.insert(QStringLiteral("caption"), captionLayoutToJson(s.caption));
    if (s.solid3d != TextSolid{})
        json.insert(QStringLiteral("solid3d"), textSolidToJson(s.solid3d));
    // Only scrolling styles carry the keys: projects without a scroll stay byte-identical.
    if (s.scroll != TextScroll::None) {
        json.insert(QStringLiteral("scroll"), textScrollToString(s.scroll));
        json.insert(QStringLiteral("scrollEnterOffscreen"), s.scrollEnterOffscreen);
        json.insert(QStringLiteral("scrollExitOffscreen"), s.scrollExitOffscreen);
    }
    if (!s.lookId.isEmpty()) {
        json.insert(QStringLiteral("lookId"), s.lookId);
        json.insert(QStringLiteral("lookParams"), lookParams);
    }
    // Only animated styles carry the key: projects without text animation stay byte-identical.
    if (!keyframesJson.isEmpty())
        json.insert(QStringLiteral("keyframes"), keyframesJson);
    return json;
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

TextStyle textStyleFromJson(const QJsonObject &o)
{
    TextStyle s;
    if (o.isEmpty())
        return s; // old projects: keep defaults
    s.packId = o.value(QStringLiteral("packId")).toString(s.packId);
    s.fontFamily = o.value(QStringLiteral("fontFamily")).toString(s.fontFamily);
    s.pixelSize = o.value(QStringLiteral("pixelSize")).toInt(s.pixelSize);
    // Projects written before the weight ladder only had a bold flag.
    if (o.contains(QStringLiteral("fontWeight")))
        s.fontWeight = qBound(1, o.value(QStringLiteral("fontWeight")).toInt(s.fontWeight), 1000);
    else
        s.fontWeight = o.value(QStringLiteral("bold")).toBool(true) ? 700 : 400;
    s.italic = o.value(QStringLiteral("italic")).toBool(s.italic);
    s.pathBend = o.value(QStringLiteral("pathBend")).toDouble(s.pathBend);
    s.align = textAlignFromString(o.value(QStringLiteral("align")).toString());
    s.valign = textVAlignFromString(o.value(QStringLiteral("valign")).toString());
    s.wordWrap = o.value(QStringLiteral("wordWrap")).toBool(s.wordWrap);
    s.scroll = textScrollFromString(o.value(QStringLiteral("scroll")).toString());
    s.scrollEnterOffscreen = o.value(QStringLiteral("scrollEnterOffscreen")).toBool(s.scrollEnterOffscreen);
    s.scrollExitOffscreen = o.value(QStringLiteral("scrollExitOffscreen")).toBool(s.scrollExitOffscreen);
    s.lineHeight = o.value(QStringLiteral("lineHeight")).toDouble(s.lineHeight);
    s.letterSpacing = o.value(QStringLiteral("letterSpacing")).toDouble(s.letterSpacing);
    s.textCase = textCaseFromString(o.value(QStringLiteral("textCase")).toString());
    s.boxEnabled = o.value(QStringLiteral("boxEnabled")).toBool(s.boxEnabled);
    s.boxColor = QColor(o.value(QStringLiteral("boxColor")).toString(s.boxColor.name(QColor::HexArgb)));
    s.boxPadding = o.value(QStringLiteral("boxPadding")).toDouble(s.boxPadding);
    s.boxRadius = o.value(QStringLiteral("boxRadius")).toDouble(s.boxRadius);
    s.boxFrame = o.value(QStringLiteral("boxFrame")).toBool(s.boxFrame);
    s.wordHighlight =
        textHighlightFromJson(o.value(QStringLiteral("wordHighlight")).toObject(), s.wordHighlight);
    s.underlineEnabled = o.value(QStringLiteral("underlineEnabled")).toBool(s.underlineEnabled);
    s.underlineColor = QColor(o.value(QStringLiteral("underlineColor")).toString(s.underlineColor.name(QColor::HexArgb)));
    s.underlineWidth = o.value(QStringLiteral("underlineWidth")).toDouble(s.underlineWidth);
    s.underlineOffset = o.value(QStringLiteral("underlineOffset")).toDouble(s.underlineOffset);
    s.strikethroughEnabled = o.value(QStringLiteral("strikethroughEnabled")).toBool(s.strikethroughEnabled);
    s.accent =wordAccentFromJson(o.value(QStringLiteral("accent")).toObject());
    s.roles = wordRolesFromJson(o.value(QStringLiteral("roles")).toArray());
    s.caption = captionLayoutFromJson(o.value(QStringLiteral("caption")).toObject());
    s.solid3d = textSolidFromJson(o.value(QStringLiteral("solid3d")).toObject());

    if (o.contains(QStringLiteral("layers"))) {
        s.layers.clear();
        for (const QJsonValue &v : o.value(QStringLiteral("layers")).toArray())
            s.layers.append(textShadingLayerFromJson(v.toObject()));
        if (s.layers.isEmpty())
            s.layers = {solidFillLayer(Qt::white)};
        for (TextShadingLayer &layer : s.layers) {
            if (layer.id.isEmpty())
                layer.id = mintTextLayerId(s.layers);
        }
        s.lookId = o.value(QStringLiteral("lookId")).toString();
        const QJsonObject lookParams = o.value(QStringLiteral("lookParams")).toObject();
        for (auto it = lookParams.constBegin(); it != lookParams.constEnd(); ++it)
            s.lookParams.insert(it.key(), VectorSlotValue::fromJson(it->toObject()));
        s.animation = textAnimationSetFromJson(o.value(QStringLiteral("animation")).toObject());
    } else {
        // Version 6 and older: the flat look and the animIn/animOut kinds. Kept for good — the
        // user preset library and exported style files share this reader.
        s.layers = legacyLayersFromJson(o);
        s.animation = legacyAnimationFromJson(o);
    }

    const QJsonObject keyframesJson = o.value(QStringLiteral("keyframes")).toObject();
    for (auto it = keyframesJson.constBegin(); it != keyframesJson.constEnd(); ++it) {
        const QString canonical = textKeyframeCanonicalKey(it.key(), s);
        if (!canonical.isEmpty())
            s.keyframes.insert(canonical, keyframesFromJson(it.value().toObject()));
    }
    return s;
}

// ---------------------------------------------------------------------------------------------
// Caption layout and the pack catalog

QString captionChunkingToString(CaptionChunking chunking)
{
    switch (chunking) {
    case CaptionChunking::Page:
        return QStringLiteral("page");
    case CaptionChunking::Accumulate:
        return QStringLiteral("accumulate");
    case CaptionChunking::SingleWord:
        return QStringLiteral("singleWord");
    case CaptionChunking::KaraokeLine:
        return QStringLiteral("karaokeLine");
    case CaptionChunking::Cues:
        break;
    }
    return QStringLiteral("cues");
}

CaptionChunking captionChunkingFromString(const QString &chunking)
{
    if (chunking == QLatin1String("page"))
        return CaptionChunking::Page;
    if (chunking == QLatin1String("accumulate"))
        return CaptionChunking::Accumulate;
    if (chunking == QLatin1String("singleWord"))
        return CaptionChunking::SingleWord;
    if (chunking == QLatin1String("karaokeLine"))
        return CaptionChunking::KaraokeLine;
    return CaptionChunking::Cues;
}

QString captionEmojiToString(CaptionEmoji emoji)
{
    switch (emoji) {
    case CaptionEmoji::Above:
        return QStringLiteral("above");
    case CaptionEmoji::Inline:
        return QStringLiteral("inline");
    case CaptionEmoji::Off:
        break;
    }
    return QStringLiteral("off");
}

CaptionEmoji captionEmojiFromString(const QString &emoji)
{
    if (emoji == QLatin1String("above"))
        return CaptionEmoji::Above;
    if (emoji == QLatin1String("inline"))
        return CaptionEmoji::Inline;
    return CaptionEmoji::Off;
}

QJsonObject captionLayoutToJson(const CaptionLayout &l)
{
    return QJsonObject{
        {QStringLiteral("chunking"), captionChunkingToString(l.chunking)},
        {QStringLiteral("wordsPerLine"), l.wordsPerLine},
        {QStringLiteral("linesPerPage"), l.linesPerPage},
        {QStringLiteral("maxChars"), l.maxChars},
        {QStringLiteral("pauseBreakMs"), l.pauseBreakMs},
        {QStringLiteral("positionY"), l.positionY},
        {QStringLiteral("caseOverride"), textCaseToString(l.caseOverride)},
        {QStringLiteral("hidePunctuation"), l.hidePunctuation},
        {QStringLiteral("emoji"), captionEmojiToString(l.emoji)},
        {QStringLiteral("autoEmphasis"), l.autoEmphasis},
    };
}

CaptionLayout captionLayoutFromJson(const QJsonObject &o)
{
    CaptionLayout l;
    l.chunking = captionChunkingFromString(o.value(QStringLiteral("chunking")).toString());
    l.wordsPerLine = qBound(0, o.value(QStringLiteral("wordsPerLine")).toInt(l.wordsPerLine), 32);
    l.linesPerPage = qBound(1, o.value(QStringLiteral("linesPerPage")).toInt(l.linesPerPage), 8);
    l.maxChars = qBound(1, o.value(QStringLiteral("maxChars")).toInt(l.maxChars), 200);
    l.pauseBreakMs = qBound(0, o.value(QStringLiteral("pauseBreakMs")).toInt(l.pauseBreakMs), 60000);
    l.positionY = o.value(QStringLiteral("positionY")).toDouble(l.positionY);
    l.caseOverride = textCaseFromString(o.value(QStringLiteral("caseOverride")).toString());
    l.hidePunctuation = o.value(QStringLiteral("hidePunctuation")).toBool(l.hidePunctuation);
    l.emoji = captionEmojiFromString(o.value(QStringLiteral("emoji")).toString());
    l.autoEmphasis = o.value(QStringLiteral("autoEmphasis")).toBool(l.autoEmphasis);
    return l;
}

bool textPresetIsCaption(const TextPreset &preset)
{
    return preset.category == QLatin1String("caption") || preset.category == QLatin1String("both");
}

QJsonArray textPresetEffectsToJson(const QList<TextPresetEffect> &effects)
{
    QJsonArray array;
    for (const TextPresetEffect &effect : effects) {
        QJsonObject params;
        for (auto it = effect.params.constBegin(); it != effect.params.constEnd(); ++it)
            params.insert(it.key(), QJsonValue::fromVariant(it.value()));
        array.append(QJsonObject{{QStringLiteral("id"), effect.id}, {QStringLiteral("params"), params}});
    }
    return array;
}

QList<TextPresetEffect> textPresetEffectsFromJson(const QJsonArray &array)
{
    QList<TextPresetEffect> effects;
    for (const QJsonValue &value : array) {
        const QJsonObject o = value.toObject();
        TextPresetEffect effect;
        effect.id = o.value(QStringLiteral("id")).toString();
        if (effect.id.isEmpty())
            continue;
        const QJsonObject params = o.value(QStringLiteral("params")).toObject();
        for (auto it = params.constBegin(); it != params.constEnd(); ++it)
            effect.params.insert(it.key(), it.value().toVariant());
        effects.append(effect);
    }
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
    p.style = textStyleFromJson(o.value(QStringLiteral("style")).toObject());
    p.effects = textPresetEffectsFromJson(o.value(QStringLiteral("effects")).toArray());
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
