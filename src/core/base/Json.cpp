#include "core/base/Json.h"

#include <QStringList>
#include <QVariantHash>
#include <QVariantList>
#include <QVariantMap>

namespace drift::json::detail {

bool colorFromJson(const std::string &text, QColor &out)
{
    // QColor::fromString also takes SVG names and #rgb; the format is hex only.
    if (text.size() != 7 && text.size() != 9)
        return false;
    if (text.front() != '#')
        return false;
    out = QColor::fromString(QLatin1StringView(text.data(), qsizetype(text.size())));
    return out.isValid();
}

QDateTime dateTimeFromJson(const std::string &text, bool &ok)
{
    if (text.empty()) {
        ok = true;
        return {};
    }
    // ISODateWithMs is what we write. Files from before that are local ISODate with no milliseconds;
    // Qt does not accept that spelling under ISODateWithMs.
    QDateTime d = QDateTime::fromString(QString::fromStdString(text), Qt::ISODateWithMs);
    if (!d.isValid())
        d = QDateTime::fromString(QString::fromStdString(text), Qt::ISODate);
    ok = d.isValid();
    return d;
}

std::string dateTimeToJson(const QDateTime &value)
{
    if (!value.isValid())
        return {};
    return value.toUTC().toString(Qt::ISODateWithMs).toStdString();
}

QVariant variantFromJson(const glz::generic_i64 &value)
{
    using G = glz::generic_i64;
    return std::visit(
        [](const auto &v) -> QVariant {
            using V = std::decay_t<decltype(v)>;
            if constexpr (std::same_as<V, std::nullptr_t>) {
                return QVariant::fromValue(nullptr);
            } else if constexpr (std::same_as<V, int64_t>) {
                return QVariant(qlonglong(v));
            } else if constexpr (std::same_as<V, std::string>) {
                return QString::fromStdString(v);
            } else if constexpr (std::same_as<V, G::array_t>) {
                QVariantList list;
                list.reserve(qsizetype(v.size()));
                for (const G &item : v)
                    list.append(variantFromJson(item));
                return list;
            } else if constexpr (std::same_as<V, G::object_t>) {
                QVariantMap map;
                for (const auto &[key, item] : v)
                    map.insert(QString::fromStdString(key), variantFromJson(item));
                return map;
            } else {
                return QVariant(v); // double, bool
            }
        },
        value.data);
}

glz::generic_i64 variantToJson(const QVariant &value)
{
    using G = glz::generic_i64;
    G out;
    switch (value.typeId()) {
    case QMetaType::UnknownType:
    case QMetaType::Nullptr:
        out.data = nullptr;
        break;
    case QMetaType::Bool:
        out.data = value.toBool();
        break;
    case QMetaType::Char:
    case QMetaType::SChar:
    case QMetaType::UChar:
    case QMetaType::Short:
    case QMetaType::UShort:
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::Long:
    case QMetaType::ULong:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
        out.data = int64_t(value.toLongLong());
        break;
    case QMetaType::Float:
    case QMetaType::Float16:
    case QMetaType::Double:
        out.data = value.toDouble();
        break;
    case QMetaType::QString:
        out.data = value.toString().toStdString();
        break;
    case QMetaType::QByteArray: {
        const QByteArray bytes = value.toByteArray();
        out.data = std::string(bytes.constData(), size_t(bytes.size()));
        break;
    }
    case QMetaType::QStringList:
    case QMetaType::QVariantList: {
        const QVariantList list = value.toList();
        auto &array = out.data.emplace<G::array_t>();
        array.reserve(size_t(list.size()));
        for (const QVariant &item : list)
            array.push_back(variantToJson(item));
        break;
    }
    case QMetaType::QVariantMap: {
        const QVariantMap map = value.toMap();
        auto &object = out.data.emplace<G::object_t>();
        for (auto it = map.cbegin(); it != map.cend(); ++it)
            object[it.key().toStdString()] = variantToJson(it.value());
        break;
    }
    case QMetaType::QVariantHash: {
        // Sorted like a QVariantMap so the written object is stable.
        const QVariantHash hash = value.toHash();
        QStringList keys = hash.keys();
        keys.sort();
        auto &object = out.data.emplace<G::object_t>();
        for (const QString &key : keys)
            object[key.toStdString()] = variantToJson(hash.value(key));
        break;
    }
    default:
        // QJsonValue::fromVariant's rule: anything else that has a string form is written as one.
        if (value.canConvert<QString>())
            out.data = value.toString().toStdString();
        else
            out.data = nullptr;
        break;
    }
    return out;
}

} // namespace drift::json::detail
