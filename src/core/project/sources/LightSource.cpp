#include "core/project/sources/LightSource.h"

#include "core/project/sources/SourcesJson.h"

namespace drift {

QString lightTypeToString(LightType v)
{
    return json::enumName(v);
}

LightType lightTypeFromString(const QString &s)
{
    return json::enumFromName<LightType>(s).value_or(LightType::Spot);
}

} // namespace drift
