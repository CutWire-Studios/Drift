#include "core/text/TextSolid.h"

#include "core/text/TextJson.h"

#include <QtGlobal>

namespace drift {

namespace {
// Qt's darker(): 200 halves the lightness.
constexpr int kSideDarker = 160;
constexpr int kBevelDarker = 125;
} // namespace

QString textBevelProfileToString(TextBevelProfile profile)
{
    return json::enumName(profile);
}

TextBevelProfile textBevelProfileFromString(const QString &profile)
{
    return json::enumFromName<TextBevelProfile>(profile).value_or(TextBevelProfile::Round);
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
    return json::writeTextObject(s);
}

Expected<TextSolid> textSolidFromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return TextSolid{};
    return json::readTextGeneric<TextSolid>(json::toGeneric(o), "text solid");
}

} // namespace drift
