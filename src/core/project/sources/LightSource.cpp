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

QString environmentRigToString(EnvironmentRig v)
{
    return json::enumName(v);
}

std::optional<EnvironmentRig> environmentRigFromString(const QString &s)
{
    return json::enumFromName<EnvironmentRig>(s);
}

} // namespace drift
