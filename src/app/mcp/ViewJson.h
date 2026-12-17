#pragma once

#include "app/editor/EffectCatalogViews.h"
#include "app/editor/EffectViews.h"
#include "app/editor/MaskView.h"
#include "app/editor/TimelineViews.h"
#include "app/editor/TextStyleViews.h"
#include "app/editor/sessions/KeyframePointView.h"
#include "app/qmldata/KeyValueEntry.h"
#include "core/base/Json.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QVariant>

#include <map>
#include <string>
#include <utility>
#include <vector>

// The editor's view gadgets as MCP JSON. A gadget whose Q_PROPERTYs are its public members, under
// the same names, is an aggregate Glaze reflects as it is; one that is not has a glz::meta in this
// file. A QList of the four keyed entry types below is written as an object keyed by the entry's
// key field, the field itself left out of each value.

namespace drift::json {

template <class T>
QVariant toVariant(const T &view)
{
    return *read<QVariant>(write(view));
}

template <class T>
QVariantList toVariantList(const QList<T> &views)
{
    QVariantList out;
    out.reserve(views.size());
    for (const T &view : views)
        out.append(toVariant(view));
    return out;
}

template <class T>
QJsonObject toObject(const T &view)
{
    return QJsonDocument::fromJson(write(view)).object();
}

namespace detail {

template <class T, auto Key>
struct KeyedListMeta
{
    static constexpr auto value = glz::custom<
        [](QList<T> &list, std::map<std::string, T> &&in) {
            list.clear();
            for (auto &[key, entry] : in) {
                entry.*Key = QString::fromStdString(key);
                list.append(std::move(entry));
            }
        },
        [](const QList<T> &list) {
            std::vector<std::pair<std::string, const T *>> out;
            out.reserve(size_t(list.size()));
            for (const T &entry : list)
                out.emplace_back((entry.*Key).toStdString(), &entry);
            return out;
        }>;
};

} // namespace detail

} // namespace drift::json

// Listed explicitly: the QML constructors make KeyValueEntry a non-aggregate, which Glaze cannot
// reflect.
template <>
struct glz::meta<drift::KeyValueEntry>
{
    using T = drift::KeyValueEntry;
    static constexpr auto value = glz::object("key", &T::key, "value", &T::value);
    static constexpr bool skip(std::string_view field, const glz::meta_context &ctx)
    {
        return ctx.op == glz::operation::serialize && field == "key";
    }
};

template <>
struct glz::meta<drift::TextEffectParamEntry>
{
    static constexpr bool skip(std::string_view field, const glz::meta_context &ctx)
    {
        return ctx.op == glz::operation::serialize && field == "key";
    }
};

template <>
struct glz::meta<drift::MaskKeyframeTrackEntry>
{
    static constexpr bool skip(std::string_view field, const glz::meta_context &ctx)
    {
        return ctx.op == glz::operation::serialize && field == "prop";
    }
};

template <>
struct glz::meta<drift::KeyframeTrackEntry>
{
    static constexpr bool skip(std::string_view field, const glz::meta_context &ctx)
    {
        return ctx.op == glz::operation::serialize && field == "prop";
    }
};

template <>
struct glz::meta<QList<drift::KeyValueEntry>>
    : drift::json::detail::KeyedListMeta<drift::KeyValueEntry, &drift::KeyValueEntry::key>
{};

template <>
struct glz::meta<QList<drift::TextEffectParamEntry>>
    : drift::json::detail::KeyedListMeta<drift::TextEffectParamEntry, &drift::TextEffectParamEntry::key>
{};

template <>
struct glz::meta<QList<drift::MaskKeyframeTrackEntry>>
    : drift::json::detail::KeyedListMeta<drift::MaskKeyframeTrackEntry, &drift::MaskKeyframeTrackEntry::prop>
{};

template <>
struct glz::meta<QList<drift::KeyframeTrackEntry>>
    : drift::json::detail::KeyedListMeta<drift::KeyframeTrackEntry, &drift::KeyframeTrackEntry::prop>
{};

template <>
struct glz::meta<drift::TextAnimationSlotView>
{
    static constexpr bool skip(std::string_view field, const glz::meta_context &)
    {
        return field == "animators";
    }
};

template <>
struct glz::meta<EffectParamRow>
{
    static constexpr bool skip(std::string_view field, const glz::meta_context &)
    {
        return field == "paramType" || field == "defaultValue";
    }
};

template <>
struct glz::meta<TransitionHandles>
{
    using T = TransitionHandles;
    static constexpr auto modify = glz::object("out", &T::handleOut, "in", &T::handleIn);
};

template <>
struct glz::meta<EffectCatalogParam>
{
    using T = EffectCatalogParam;
    static constexpr auto modify = glz::object("default", &T::defaultValue);
};
