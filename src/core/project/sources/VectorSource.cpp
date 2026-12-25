#include "core/project/sources/SourcesJson.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>

namespace drift {

QString vectorKindToString(VectorKind kind)
{
    return json::enumName(kind);
}

VectorKind vectorKindFromString(const QString &kind)
{
    return json::enumFromName<VectorKind>(kind).value_or(VectorKind::Lottie);
}

QString vectorFitToString(VectorFit fit)
{
    return json::enumName(fit);
}

VectorFit vectorFitFromString(const QString &fit)
{
    return json::enumFromName<VectorFit>(fit).value_or(VectorFit::Contain);
}

QString vectorLoopToString(VectorLoop loop)
{
    return json::enumName(loop);
}

VectorLoop vectorLoopFromString(const QString &loop)
{
    return json::enumFromName<VectorLoop>(loop).value_or(VectorLoop::Hold);
}

QString vectorSlotTypeToString(VectorSlotValue::Type type)
{
    return json::enumName(type);
}

VectorSlotValue::Type vectorSlotTypeFromString(const QString &type)
{
    return json::enumFromName<VectorSlotValue::Type>(type).value_or(VectorSlotValue::Type::Scalar);
}

VectorSlotValue VectorSlotValue::fromColor(const QColor &c)
{
    VectorSlotValue v;
    v.type = Type::Color;
    v.color = c;
    return v;
}

VectorSlotValue VectorSlotValue::fromScalar(double s)
{
    VectorSlotValue v;
    v.type = Type::Scalar;
    v.scalar = s;
    return v;
}

VectorSlotValue VectorSlotValue::fromVec2(const QPointF &p)
{
    VectorSlotValue v;
    v.type = Type::Vec2;
    v.vec2 = p;
    return v;
}

VectorSlotValue VectorSlotValue::fromText(const QString &t)
{
    VectorSlotValue v;
    v.type = Type::Text;
    v.text = t;
    return v;
}

VectorSlotValue VectorSlotValue::fromImage(const QString &path)
{
    VectorSlotValue v;
    v.type = Type::Image;
    v.image = path;
    return v;
}

QJsonObject VectorSlotValue::toJson() const
{
    return QJsonDocument::fromJson(json::write(*this)).object();
}

Expected<VectorSlotValue> VectorSlotValue::fromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return VectorSlotValue{};
    Expected<VectorSlotValue> v = json::readGeneric<VectorSlotValue>(json::toGeneric(o));
    if (!v)
        qWarning().noquote() << "Unreadable vector slot value:" << v.error();
    return v;
}

namespace json::wire {

SlotParams slotParamsToWire(const QMap<QString, VectorSlotValue> &params)
{
    SlotParams out;
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
        out.emplace(it.key().toStdString(), toGeneric(*it));
    return out;
}

Expected<QMap<QString, VectorSlotValue>> slotParamsFromWire(const SlotParams &in)
{
    QMap<QString, VectorSlotValue> out;
    for (const auto &[key, value] : in) {
        Expected<VectorSlotValue> slot = readGeneric<VectorSlotValue>(value);
        if (!slot)
            return std::unexpected(slot.error());
        out.insert(QString::fromStdString(key), std::move(*slot));
    }
    return out;
}

} // namespace json::wire

namespace json::wire {

bool vectorSlotFromWire(VectorSlotValue &v, const VectorSlotJson &in)
{
    v = VectorSlotValue{};
    v.type = in.type;
    const Generic &value = in.value;
    // A missing value keeps the type's zero, as it always has.
    if (value.is_null())
        return true;
    switch (v.type) {
    case VectorSlotValue::Type::Color:
        return value.is_string() && detail::colorFromJson(value.get_string(), v.color);
    case VectorSlotValue::Type::Scalar:
        if (!value.is_number())
            return false;
        v.scalar = value.as_number();
        return true;
    case VectorSlotValue::Type::Vec2: {
        const auto *a = value.get_if<Generic::array_t>();
        if (!a || a->size() != 2 || !(*a)[0].is_number() || !(*a)[1].is_number())
            return false;
        v.vec2 = QPointF((*a)[0].as_number(), (*a)[1].as_number());
        return true;
    }
    case VectorSlotValue::Type::Text:
        if (!value.is_string())
            return false;
        v.text = QString::fromStdString(value.get_string());
        return true;
    case VectorSlotValue::Type::Image:
        if (!value.is_string())
            return false;
        v.image = QString::fromStdString(value.get_string());
        return true;
    }
    return false;
}

VectorSlotJson vectorSlotToWire(const VectorSlotValue &v)
{
    VectorSlotJson out;
    out.type = v.type;
    switch (v.type) {
    case VectorSlotValue::Type::Color:
        out.value.data = v.color.name(QColor::HexArgb).toStdString();
        break;
    case VectorSlotValue::Type::Scalar:
        out.value.data = v.scalar;
        break;
    case VectorSlotValue::Type::Vec2: {
        Generic::array_t point(2);
        point[0].data = v.vec2.x();
        point[1].data = v.vec2.y();
        out.value.data = std::move(point);
        break;
    }
    case VectorSlotValue::Type::Text:
        out.value.data = v.text.toStdString();
        break;
    case VectorSlotValue::Type::Image:
        out.value.data = v.image.toStdString();
        break;
    }
    return out;
}

} // namespace json::wire

bool VectorSlotValue::operator==(const VectorSlotValue &other) const
{
    if (type != other.type)
        return false;
    switch (type) {
    case Type::Color:
        return color == other.color;
    case Type::Scalar:
        return scalar == other.scalar;
    case Type::Vec2:
        return vec2 == other.vec2;
    case Type::Text:
        return text == other.text;
    case Type::Image:
        return image == other.image;
    }
    return false;
}

QJsonObject VectorSource::toJson() const
{
    return QJsonDocument::fromJson(json::write(*this)).object();
}

Expected<VectorSource> VectorSource::fromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return VectorSource{};
    json::Generic doc = json::toGeneric(o);
    migrateVectorJson(doc);
    Expected<VectorSource> v = json::readGeneric<VectorSource>(doc);
    if (!v)
        qWarning().noquote() << "Unreadable vector source:" << v.error();
    return v;
}

// E1
void migrateVectorJson(json::Generic &source)
{
    auto *object = source.get_if<json::Generic::object_t>();
    if (!object)
        return;
    const auto it = object->find(std::string_view("keyframes"));
    auto *tracks = it != object->end() ? it->second.get_if<json::Generic::object_t>() : nullptr;
    if (!tracks)
        return;
    for (auto &entry : *tracks)
        migrateKeyframesJson(entry.second);
}

bool VectorSource::isAnimated() const
{
    for (auto it = keyframes.constBegin(); it != keyframes.constEnd(); ++it) {
        if (!it->isEmpty() && it->enabled())
            return true;
    }
    return false;
}

VectorSource VectorSource::resolvedAt(TimeUs clipTimeUs) const
{
    VectorSource out = *this;
    for (auto it = keyframes.constBegin(); it != keyframes.constEnd(); ++it) {
        if (!it->isEmpty())
            setVectorSlotScalar(out, it.key(), it->evaluateAt(clipTimeUs));
    }
    out.keyframes.clear();
    return out;
}

// ---------------------------------------------------------------------------------------------
// SVG overrides

namespace {

const QStringList &svgOverrideProps()
{
    static const QStringList props{QStringLiteral("fill"), QStringLiteral("stroke"), QStringLiteral("strokeWidth"),
                                   QStringLiteral("opacity"), QStringLiteral("visible")};
    return props;
}

} // namespace

bool parseSvgOverrideKey(const QString &slot, SvgOverrideKey *out)
{
    if (!slot.startsWith(QLatin1String("svg.")))
        return false;
    const qsizetype dot = slot.lastIndexOf(QLatin1Char('.'));
    const QString prop = slot.mid(dot + 1);
    if (!svgOverrideProps().contains(prop))
        return false;
    const QString elementId = dot > 3 ? slot.mid(4, dot - 4) : QString();
    if (elementId.isEmpty() && prop == QLatin1String("visible"))
        return false;
    out->elementId = elementId;
    out->prop = prop;
    return true;
}

VectorSlotValue::Type svgOverrideType(const QString &prop)
{
    return prop == QLatin1String("fill") || prop == QLatin1String("stroke") ? VectorSlotValue::Type::Color
                                                                              : VectorSlotValue::Type::Scalar;
}

QString svgOverrideLabel(const SvgOverrideKey &key)
{
    QString prop;
    if (key.prop == QLatin1String("fill"))
        prop = QCoreApplication::translate("VectorSource", "Fill");
    else if (key.prop == QLatin1String("stroke"))
        prop = QCoreApplication::translate("VectorSource", "Stroke");
    else if (key.prop == QLatin1String("strokeWidth"))
        prop = QCoreApplication::translate("VectorSource", "Stroke width");
    else if (key.prop == QLatin1String("opacity"))
        prop = QCoreApplication::translate("VectorSource", "Opacity");
    else if (key.prop == QLatin1String("visible"))
        prop = QCoreApplication::translate("VectorSource", "Visible");
    else
        prop = key.prop;
    return key.elementId.isEmpty() ? prop : QStringLiteral("#%1 · %2").arg(key.elementId, prop);
}

namespace {

// Splits "svg.logo.fill.r" into the slot key and the channel; channel is empty for a scalar.
bool splitSlotChannel(const VectorSource &source, const QString &key, QString *slot, QChar *channel)
{
    static const QString channels = QStringLiteral("rgba");
    SvgOverrideKey parsed;
    if (parseSvgOverrideKey(key, &parsed)) {
        if (parsed.prop == QLatin1String("visible"))
            return false;
        if (svgOverrideType(parsed.prop) == VectorSlotValue::Type::Color)
            return false; // a colour needs a channel
        *slot = key;
        *channel = QChar();
        return true;
    }
    const qsizetype dot = key.lastIndexOf(QLatin1Char('.'));
    if (dot < 0 || dot + 2 != key.size() || !channels.contains(key.at(dot + 1)))
        return false;
    const QString base = key.left(dot);
    VectorSlotValue::Type type;
    if (parseSvgOverrideKey(base, &parsed)) {
        type = svgOverrideType(parsed.prop);
    } else {
        const auto it = source.slotValues.constFind(base);
        if (it == source.slotValues.constEnd())
            return false;
        type = it->type;
    }
    if (type != VectorSlotValue::Type::Color)
        return false;
    *slot = base;
    *channel = key.at(dot + 1);
    return true;
}

} // namespace

bool vectorSlotScalar(const VectorSource &source, const QString &key, double *out)
{
    QString slot;
    QChar channel;
    if (!splitSlotChannel(source, key, &slot, &channel))
        return false;
    const auto it = source.slotValues.constFind(slot);
    if (channel.isNull()) {
        if (it != source.slotValues.constEnd() && it->type != VectorSlotValue::Type::Scalar)
            return false;
        *out = it == source.slotValues.constEnd() ? 0.0 : it->scalar;
        return true;
    }
    const QColor c = it == source.slotValues.constEnd() ? QColor(Qt::black) : it->color;
    switch (channel.toLatin1()) {
    case 'r':
        *out = c.redF();
        break;
    case 'g':
        *out = c.greenF();
        break;
    case 'b':
        *out = c.blueF();
        break;
    default:
        *out = c.alphaF();
        break;
    }
    return true;
}

bool setVectorSlotScalar(VectorSource &source, const QString &key, double value)
{
    QString slot;
    QChar channel;
    if (!splitSlotChannel(source, key, &slot, &channel))
        return false;
    if (channel.isNull()) {
        VectorSlotValue &v = source.slotValues[slot];
        if (v.type != VectorSlotValue::Type::Scalar)
            v = VectorSlotValue::fromScalar(0.0);
        v.scalar = value;
        return true;
    }
    VectorSlotValue &v = source.slotValues[slot];
    if (v.type != VectorSlotValue::Type::Color)
        v = VectorSlotValue::fromColor(Qt::black);
    const double clamped = qBound(0.0, value, 1.0);
    switch (channel.toLatin1()) {
    case 'r':
        v.color.setRedF(static_cast<float>(clamped));
        break;
    case 'g':
        v.color.setGreenF(static_cast<float>(clamped));
        break;
    case 'b':
        v.color.setBlueF(static_cast<float>(clamped));
        break;
    default:
        v.color.setAlphaF(static_cast<float>(clamped));
        break;
    }
    return true;
}

QString vectorSourceHash(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

bool foldVectorTime(TimeUs animUs, TimeUs durationUs, VectorLoop loop, TimeUs *out, TimeUs frameUs)
{
    if (durationUs <= 0) {
        *out = 0;
        return true;
    }
    // A Lottie layer is live over [ip, op) — the out point is one past the last frame that draws
    // anything. Seeking exactly to the duration therefore lands on the comp's post-roll, which is
    // usually blank, so "hold the last frame" held nothing. Stop a frame short of the end instead.
    const TimeUs lastDrawn =
        frameUs > 0 ? qMax(TimeUs{0}, durationUs - frameUs) : durationUs;
    switch (loop) {
    case VectorLoop::Hold:
        *out = qBound(TimeUs{0}, animUs, lastDrawn);
        return true;
    case VectorLoop::Loop: {
        // C++ % keeps the sign of the dividend; a negative offset must still land inside the cycle.
        TimeUs t = animUs % durationUs;
        if (t < 0)
            t += durationUs;
        // The cycle is still the full duration; only the seek is pulled back off the out point, so
        // the last sliver of the loop shows the final frame rather than blanking.
        *out = qMin(t, lastDrawn);
        return true;
    }
    case VectorLoop::PingPong: {
        // The turn stays on the document's own duration so the bounce keeps its timing; only the
        // seek at the apex is pulled back off the out point.
        const TimeUs period = 2 * durationUs;
        TimeUs t = animUs % period;
        if (t < 0)
            t += period;
        *out = qMin(t > durationUs ? period - t : t, lastDrawn);
        return true;
    }
    case VectorLoop::Hide:
        if (animUs < 0 || animUs > durationUs)
            return false;
        *out = qMin(animUs, lastDrawn);
        return true;
    }
    *out = 0;
    return true;
}

} // namespace drift

namespace drift::json {

template Expected<VectorSource> read<VectorSource>(QByteArrayView);
template Expected<VectorSource> readTolerant<VectorSource>(QByteArrayView);
template QByteArray write<VectorSource>(const VectorSource &, bool);

} // namespace drift::json
