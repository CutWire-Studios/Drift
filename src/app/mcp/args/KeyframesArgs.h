#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>
#include <variant>
#include <vector>

// Args of the keyframes toolbox's ops, registered in KeyframesOps.cpp.

namespace drift::mcp {

enum class KeyframeInterpolation { linear, hold, ease, smooth };
enum class KeyframeDirection { prev, next };
enum class KeyframeEasingFn { elasticIn, elasticOut, elasticInOut, bounceIn, bounceOut, bounceInOut };

// The name an enum has on the wire.
QString toName(KeyframeInterpolation value);

// For the ops that take no arguments.
struct KeyframesNoArgs
{
};

struct ListAnimatedPropertiesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct ListKeyframesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString prop;
};

struct SeekKeyframeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    KeyframeDirection direction{};
};

struct KeyframesAtArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<std::vector<QString>> props;
    std::optional<double> at;
};

struct OffsetKeyframesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QMap<QString, double> deltas;
};

struct SetKeyframeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString prop;
    double at{};
    double value{};
};

// One key of set_keyframes: [seconds, value] or {at, value}.
struct KeyframeAtValue
{
    double at{};
    double value{};
};
using KeyframeEntry = std::variant<std::array<double, 2>, KeyframeAtValue>;

struct SetKeyframesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QMap<QString, QList<KeyframeEntry>> keys;
    std::optional<bool> replace;
    std::optional<KeyframeInterpolation> interpolation;
};

struct RemoveKeyframeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString prop;
    double at{};
};

struct SetKeyframeInterpolationArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString prop;
    double at{};
    KeyframeInterpolation mode{};
};

struct SetKeyframeEasingArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString prop;
    std::optional<double> at;
    std::optional<QString> preset;
    std::optional<std::vector<double>> bezier;
    std::optional<KeyframeEasingFn> fn;
    std::optional<double> amplitude;
    std::optional<double> period;
    std::optional<bool> smooth;
    std::optional<bool> all;
};

struct SetKeyframeTangentsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString prop;
    double at{};
    std::optional<double> inDx;
    std::optional<double> inDy;
    std::optional<double> outDx;
    std::optional<double> outDy;
    std::optional<bool> corner;
    std::optional<bool> linked;
};

struct SetKeyframeHoldArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString prop;
    double at{};
    bool hold{};
};

struct SetPropertyKeyframesEnabledArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString prop;
    bool enabled{};
};

struct MoveKeyframeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString prop;
    double from{};
    double to{};
    std::optional<double> value;
};

} // namespace drift::mcp
