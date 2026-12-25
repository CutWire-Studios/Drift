#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>
#include <QVariantMap>

#include <optional>
#include <vector>

// Args of the model3d toolbox's ops, registered in Model3dOps.cpp.

namespace drift::mcp {

enum class Model3dLoop { hold, loop, pingpong, hide };

// The name an enum has on the wire.
QString toName(Model3dLoop value);

// One entry of a model clip's `lights`; the array's index is the light's (1..4).
struct Model3dLightArgs
{
    std::optional<bool> enabled;
    std::optional<double> x;
    std::optional<double> y;
    std::optional<double> z;
    std::optional<QString> color;
    std::optional<double> intensity;
    std::optional<double> radius;
    std::optional<double> cone;
    std::optional<double> aimX;
    std::optional<double> aimY;
};

// null entries leave that light alone.
using Model3dLights = std::vector<std::optional<Model3dLightArgs>>;

struct AddModel3dArgs
{
    QString path;
    std::optional<double> at;
    std::optional<int> track;
    std::optional<double> duration;
    std::optional<int> animation;
    std::optional<Model3dLoop> loop;
    std::optional<double> offset;
    std::optional<double> scale;
    std::optional<double> depth;
    std::optional<double> rotX;
    std::optional<double> rotY;
    std::optional<double> rotZ;
    std::optional<Model3dLights> lights;
    std::optional<double> ambient;
    std::optional<double> modelScale;
    std::optional<double> modelScaleZ;
    std::optional<QString> name;
};

struct InspectModel3dArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> path;
};

struct SetModel3dSourceArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString path;
};

struct SetModel3dOptionsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<int> animation;
    std::optional<Model3dLoop> loop;
    std::optional<double> offset;
    std::optional<double> scale;
    std::optional<double> depth;
    std::optional<double> rotX;
    std::optional<double> rotY;
    std::optional<double> rotZ;
    std::optional<Model3dLights> lights;
    std::optional<double> ambient;
    std::optional<double> modelScale;
    std::optional<double> modelScaleZ;
    std::optional<QString> name;
};

} // namespace drift::mcp
