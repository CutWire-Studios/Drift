#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>
#include <QVariant>
#include <QVariantMap>

#include <optional>

// Args of the motion toolbox's ops (Lottie / SVG vector clips), registered in MotionOps.cpp.

namespace drift::mcp {

enum class VectorFit { contain, cover, stretch };
enum class VectorLoop { hold, loop, pingpong, hide };

// The name an enum has on the wire.
QString toName(VectorFit value);
QString toName(VectorLoop value);

struct AddLottieArgs
{
    QString json;
    std::optional<double> at;
    std::optional<int> track;
    std::optional<double> duration;
    std::optional<VectorFit> fit;
    std::optional<VectorLoop> loop;
    std::optional<double> offset;
    std::optional<QVariantMap> slots_;
    std::optional<QString> name;
};

struct AddSvgArgs
{
    QString svg;
    std::optional<double> at;
    std::optional<int> track;
    std::optional<double> duration;
    std::optional<VectorFit> fit;
    std::optional<QVariantMap> slots_;
    std::optional<QString> name;
};

struct InspectLottieArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> json;
    std::optional<QString> svg;
    std::optional<QString> path;
};

struct SetLottieSourceArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> json;
    std::optional<QString> svg;
    std::optional<QString> path;
};

struct SetLottieOptionsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<VectorFit> fit;
    std::optional<VectorLoop> loop;
    std::optional<double> offset;
    std::optional<QString> name;
};

struct SetLottieSlotArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString name;
    std::optional<QVariant> value;
};

struct ListLottieSlotsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct GetLottieSourceArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

} // namespace drift::mcp
