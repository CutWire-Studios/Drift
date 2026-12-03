#include "core/text/TextSolid.h"

#include <QtGlobal>

namespace drift {

namespace {
// Qt's darker(): 200 halves the lightness.
constexpr int kSideDarker = 160;
constexpr int kBevelDarker = 125;
} // namespace

QString textBevelProfileToString(TextBevelProfile profile)
{
    return profile == TextBevelProfile::Chamfer ? QStringLiteral("chamfer") : QStringLiteral("round");
}

TextBevelProfile textBevelProfileFromString(const QString &profile)
{
    return profile == QLatin1String("chamfer") ? TextBevelProfile::Chamfer : TextBevelProfile::Round;
}

QColor TextSolid::sideFor(const QColor &front) const
{
    return sideColor.isValid() ? sideColor : front.darker(kSideDarker);
}

QColor TextSolid::bevelFor(const QColor &front) const
{
    return bevelColor.isValid() ? bevelColor : front.darker(kBevelDarker);
}

QJsonObject textSolidToJson(const TextSolid &s)
{
    QJsonObject json{
        {QStringLiteral("enabled"), s.enabled},
        {QStringLiteral("depth"), s.depth},
        {QStringLiteral("bevelSize"), s.bevelSize},
        {QStringLiteral("bevelSegments"), s.bevelSegments},
        {QStringLiteral("bevelProfile"), textBevelProfileToString(s.bevelProfile)},
        {QStringLiteral("metallic"), s.metallic},
        {QStringLiteral("roughness"), s.roughness},
        {QStringLiteral("lightYaw"), s.lightYaw},
        {QStringLiteral("lightPitch"), s.lightPitch},
        {QStringLiteral("lightIntensity"), s.lightIntensity},
        {QStringLiteral("ambient"), s.ambient},
    };
    if (s.sideColor.isValid())
        json.insert(QStringLiteral("sideColor"), s.sideColor.name(QColor::HexArgb));
    if (s.bevelColor.isValid())
        json.insert(QStringLiteral("bevelColor"), s.bevelColor.name(QColor::HexArgb));
    return json;
}

TextSolid textSolidFromJson(const QJsonObject &o)
{
    TextSolid s;
    s.enabled = o.value(QStringLiteral("enabled")).toBool(s.enabled);
    s.depth = qBound(0.0, o.value(QStringLiteral("depth")).toDouble(s.depth), 4.0);
    s.bevelSize = qBound(0.0, o.value(QStringLiteral("bevelSize")).toDouble(s.bevelSize), 2.0);
    s.bevelSegments = qBound(0, o.value(QStringLiteral("bevelSegments")).toInt(s.bevelSegments), 8);
    s.bevelProfile = textBevelProfileFromString(o.value(QStringLiteral("bevelProfile")).toString());
    if (o.contains(QStringLiteral("sideColor")))
        s.sideColor = QColor(o.value(QStringLiteral("sideColor")).toString());
    if (o.contains(QStringLiteral("bevelColor")))
        s.bevelColor = QColor(o.value(QStringLiteral("bevelColor")).toString());
    s.metallic = qBound(0.0, o.value(QStringLiteral("metallic")).toDouble(s.metallic), 1.0);
    s.roughness = qBound(0.0, o.value(QStringLiteral("roughness")).toDouble(s.roughness), 1.0);
    s.lightYaw = qBound(-180.0, o.value(QStringLiteral("lightYaw")).toDouble(s.lightYaw), 180.0);
    s.lightPitch = qBound(-90.0, o.value(QStringLiteral("lightPitch")).toDouble(s.lightPitch), 90.0);
    s.lightIntensity = qBound(0.0, o.value(QStringLiteral("lightIntensity")).toDouble(s.lightIntensity), 4.0);
    s.ambient = qBound(0.0, o.value(QStringLiteral("ambient")).toDouble(s.ambient), 1.0);
    return s;
}

} // namespace drift
