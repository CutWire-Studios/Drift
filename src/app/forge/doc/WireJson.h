#pragma once

#include "core/base/Json.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <map>
#include <string>

// Glaze side of the forge documents: the in-memory model keeps QJsonObject for the free-form parts
// (node inputs, extra keys); the typed wire structs in each .cpp read and write the file shape and
// carry those parts as Map.
namespace drift::forge::wire {

using Map = std::map<std::string, QVariant>;

inline QJsonObject toObject(const Map &map)
{
    QJsonObject o;
    for (const auto &[key, value] : map)
        o.insert(QString::fromStdString(key), QJsonValue::fromVariant(value));
    return o;
}

inline Map fromObject(const QJsonObject &o)
{
    Map map;
    for (auto it = o.begin(); it != o.end(); ++it)
        map.emplace(it.key().toStdString(), it.value().toVariant());
    return map;
}

inline QByteArray compactBytes(const QJsonObject &o)
{
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

inline QJsonObject parseObject(const QByteArray &bytes)
{
    return QJsonDocument::fromJson(bytes).object();
}

}
