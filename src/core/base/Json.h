#pragma once

#include "core/base/Expected.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QColor>
#include <QDateTime>
#include <QHash>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVariant>
#include <QVector3D>

#include <glaze/json.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

// Glaze adapters for the Qt types Drift structs hold, and strict read / write helpers.
// QList<T> (so QStringList and QVariantList) is a Glaze array and QByteArray a Glaze string
// (through its implicit const char * conversion); each needs only the read fix below.
// Geometry is written as arrays, the shape most existing call sites use: QPointF [x, y],
// QSizeF [w, h], QRectF [x, y, w, h], QVector3D [x, y, z]. QColor is "#aarrggbb", QDateTime
// ISO 8601 UTC with milliseconds ("" for an invalid one), QVariant any JSON value.
// See docs/dev-notes-glaze.md for the Glaze APIs these build on.

namespace drift::json {

namespace detail {

bool colorFromJson(const std::string &text, QColor &out);
QDateTime dateTimeFromJson(const std::string &text, bool &ok);
std::string dateTimeToJson(const QDateTime &value);
QVariant variantFromJson(const glz::generic_i64 &value);
glz::generic_i64 variantToJson(const QVariant &value);

// Key order is the QMap's, so written objects stay stable; a QHash is sorted first for the same reason.
template <class Map>
auto entriesForWrite(const Map &map)
{
    std::vector<std::pair<std::string, const typename Map::mapped_type *>> out;
    out.reserve(size_t(map.size()));
    for (auto it = map.cbegin(); it != map.cend(); ++it)
        out.emplace_back(it.key().toStdString(), &it.value());
    if constexpr (!std::same_as<Map, QMap<QString, typename Map::mapped_type>>)
        std::ranges::sort(out, {}, &std::pair<std::string, const typename Map::mapped_type *>::first);
    return out;
}

// glz::opts members beyond the base struct are opt-in fields on a derived options struct.
struct ReadOpts : glz::opts
{
    // Reject [1] for a QPointF (read as a tuple) instead of reading it as [1, 0].
    bool error_on_missing_array_elements = true;
    bool validate_trailing_whitespace = true;
};

struct WriteOpts : glz::opts
{
    // QJsonDocument::Indented uses four spaces; matching it keeps existing files diffing cleanly.
    uint8_t indentation_width = 4;
};

inline constexpr ReadOpts kReadOpts = [] {
    ReadOpts o{};
    // A QByteArrayView need not be null terminated.
    o.null_terminated = false;
    return o;
}();

inline constexpr ReadOpts kTolerantReadOpts = [] {
    ReadOpts o = kReadOpts;
    o.error_on_unknown_keys = false;
    return o;
}();

inline constexpr WriteOpts kPrettyOpts = [] {
    WriteOpts o{};
    o.prettify = true;
    return o;
}();

} // namespace detail

// Strict: unknown keys, wrong types, malformed values and trailing garbage are errors. The error
// names the Glaze error and shows the offending line with a caret.
template <class T>
[[nodiscard]] Expected<T> read(QByteArrayView json)
{
    T value{};
    const std::string_view text(json.data(), size_t(json.size()));
    if (const auto ec = glz::read<detail::kReadOpts>(value, text))
        return std::unexpected(QString::fromStdString(glz::format_error(ec, text)));
    return value;
}

// For files and manifests Drift does not own the writer of (older or newer Drift versions, a
// server, an addon author): unknown keys are skipped so a newer writer adding a field does not
// break this reader. Everything else is as strict as read().
template <class T>
[[nodiscard]] Expected<T> readTolerant(QByteArrayView json)
{
    T value{};
    const std::string_view text(json.data(), size_t(json.size()));
    if (const auto ec = glz::read<detail::kTolerantReadOpts>(value, text))
        return std::unexpected(QString::fromStdString(glz::format_error(ec, text)));
    return value;
}

template <class T>
[[nodiscard]] QByteArray write(const T &value)
{
    std::string out;
    // Compact path avoids instantiating the pretty-printer templates for the common call sites.
    (void)glz::write<glz::opts{}>(value, out);
    return QByteArray::fromStdString(out);
}

template <class T>
[[nodiscard]] QByteArray write(const T &value, bool pretty)
{
    std::string out;
    // No adapter here reports a write error, and a std::string buffer grows as needed.
    if (pretty)
        (void)glz::write<detail::kPrettyOpts>(value, out);
    else
        (void)glz::write<glz::opts{}>(value, out);
    return QByteArray::fromStdString(out);
}

} // namespace drift::json

// The read lambdas take a concrete input type: Glaze derives the JSON schema type and the
// std::variant alternative (string, number, ...) from it. Geometry reads a std::tuple, not a
// std::array, because only tuples honour error_on_missing_array_elements (and get prefixItems).

// Glaze's string writer builds string_view{data(), size()}, and QByteArray::size() is a signed
// qsizetype: MSVC rejects that brace-init as a narrowing conversion (C2398).
template <>
struct glz::to<glz::JSON, QByteArray>
{
    static constexpr bool can_error = false;

    template <auto Opts>
    static void op(const QByteArray &value, glz::is_context auto &&ctx, auto &&b, auto &ix)
    {
        glz::to<glz::JSON, std::string_view>::op<Opts>(
            std::string_view(value.constData(), size_t(value.size())), ctx, b, ix);
    }
};

// Glaze reads QByteArray through assign(ptr, size), which QByteArray lacks. A full glz::meta
// adapter would be ambiguous with Glaze's string writer.
template <>
struct glz::from<glz::JSON, QByteArray>
{
    template <auto Opts>
    static void op(QByteArray &value, glz::is_context auto &&ctx, auto &&it, auto end)
    {
        std::string text;
        glz::parse<glz::JSON>::op<Opts>(text, ctx, it, end);
        if (!bool(ctx.error))
            value = QByteArray::fromStdString(text);
    }
};

// QList::emplace(qsizetype, args...) accepts an element convertible to qsizetype, so Glaze takes
// QList<int> or QList<double> for a set and finds no array reader. Read those via std::vector.
template <class T>
    requires std::convertible_to<T, qsizetype>
struct glz::from<glz::JSON, QList<T>>
{
    template <auto Opts>
    static void op(QList<T> &value, glz::is_context auto &&ctx, auto &&it, auto end)
    {
        std::vector<T> items;
        glz::parse<glz::JSON>::op<Opts>(items, ctx, it, end);
        if (!bool(ctx.error))
            value = QList<T>(items.begin(), items.end());
    }
};

template <>
struct glz::meta<QString>
{
    static constexpr std::string_view name = "QString";
    static constexpr auto value = glz::custom<[](QString &s, const std::string &in) { s = QString::fromStdString(in); },
                                              [](const QString &s) { return s.toStdString(); }>;
};

template <class T>
struct glz::meta<QMap<QString, T>>
{
    static constexpr auto value = glz::custom<
        [](QMap<QString, T> &m, std::map<std::string, T> &&in) {
            m.clear();
            for (auto &[key, v] : in)
                m.insert(QString::fromStdString(key), std::move(v));
        },
        [](const QMap<QString, T> &m) { return drift::json::detail::entriesForWrite(m); }>;
};

template <class T>
struct glz::meta<QHash<QString, T>>
{
    static constexpr auto value = glz::custom<
        [](QHash<QString, T> &m, std::map<std::string, T> &&in) {
            m.clear();
            m.reserve(qsizetype(in.size()));
            for (auto &[key, v] : in)
                m.insert(QString::fromStdString(key), std::move(v));
        },
        [](const QHash<QString, T> &m) { return drift::json::detail::entriesForWrite(m); }>;
};

// Integral keys (TimeUs, ints) are written as quoted numbers, as JSON object keys must be strings.
template <std::integral K, class T>
struct glz::meta<QMap<K, T>>
{
    static constexpr auto value = glz::custom<
        [](QMap<K, T> &m, std::map<K, T> &&in) {
            m.clear();
            for (auto &[key, v] : in)
                m.insert(key, std::move(v));
        },
        [](const QMap<K, T> &m) {
            std::vector<std::pair<K, const T *>> out;
            out.reserve(size_t(m.size()));
            for (auto it = m.cbegin(); it != m.cend(); ++it)
                out.emplace_back(it.key(), &it.value());
            return out;
        }>;
};

template <>
struct glz::meta<QColor>
{
    static constexpr std::string_view name = "QColor";
    static constexpr auto value = glz::custom<
        [](QColor &c, const std::string &in, glz::context &ctx) {
            if (!drift::json::detail::colorFromJson(in, c)) {
                ctx.error = glz::error_code::constraint_violated;
                ctx.custom_error_message = "expected a colour as \"#rrggbb\" or \"#aarrggbb\"";
            }
        },
        [](const QColor &c) { return c.name(QColor::HexArgb).toStdString(); }>;
};

template <>
struct glz::meta<QDateTime>
{
    static constexpr std::string_view name = "QDateTime";
    static constexpr auto value = glz::custom<
        [](QDateTime &d, const std::string &in, glz::context &ctx) {
            bool ok = false;
            d = drift::json::detail::dateTimeFromJson(in, ok);
            if (!ok) {
                ctx.error = glz::error_code::constraint_violated;
                ctx.custom_error_message = "expected an ISO 8601 date-time";
            }
        },
        [](const QDateTime &d) { return drift::json::detail::dateTimeToJson(d); }>;
};

template <>
struct glz::meta<QPointF>
{
    static constexpr std::string_view name = "QPointF";
    static constexpr auto value =
        glz::custom<[](QPointF &p, const std::tuple<double, double> &in) { p = std::make_from_tuple<QPointF>(in); },
                    [](const QPointF &p) { return std::array<double, 2>{p.x(), p.y()}; }>;
};

template <>
struct glz::meta<QSizeF>
{
    static constexpr std::string_view name = "QSizeF";
    static constexpr auto value =
        glz::custom<[](QSizeF &s, const std::tuple<double, double> &in) { s = std::make_from_tuple<QSizeF>(in); },
                    [](const QSizeF &s) { return std::array<double, 2>{s.width(), s.height()}; }>;
};

template <>
struct glz::meta<QRectF>
{
    static constexpr std::string_view name = "QRectF";
    static constexpr auto value = glz::custom<
        [](QRectF &r, const std::tuple<double, double, double, double> &in) { r = std::make_from_tuple<QRectF>(in); },
        [](const QRectF &r) { return std::array<double, 4>{r.x(), r.y(), r.width(), r.height()}; }>;
};

template <>
struct glz::meta<QVector3D>
{
    static constexpr std::string_view name = "QVector3D";
    static constexpr auto value =
        glz::custom<[](QVector3D &v, const std::tuple<float, float, float> &in) { v = std::make_from_tuple<QVector3D>(in); },
                    [](const QVector3D &v) { return std::array<float, 3>{v.x(), v.y(), v.z()}; }>;
};

template <>
struct glz::meta<QVariant>
{
    static constexpr std::string_view name = "QVariant";
    static constexpr auto value =
        glz::custom<[](QVariant &v, const glz::generic_i64 &in) { v = drift::json::detail::variantFromJson(in); },
                    [](const QVariant &v) { return drift::json::detail::variantToJson(v); }>;
};

// Glaze would derive the QVariant schema from glz::generic_i64: a oneOf whose nested $defs are
// named after Glaze internals ("std::vector<glz::generic>", with '<' and spaces in the $ref).
// to_json_schema is in glz::detail but is the class template Glaze itself specialises per type.
template <>
struct glz::detail::to_json_schema<QVariant>
{
    template <auto Opts>
    static void op(auto &s, auto &)
    {
        s.type = std::vector<std::string_view>{"number", "string", "boolean", "object", "array", "null"};
    }
};
