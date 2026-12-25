#pragma once

#include <QString>
#include <QVariant>
#include <QVariantMap>
#include <QtCore/qobjectdefs.h>

namespace drift {

// One entry of id-keyed data whose keys are not known at compile time (effect and transition
// parameters, look params, features). QML iterates a QList<KeyValueEntry>; drift::json writes the
// list as a JSON object keyed by `key`, so MCP output keeps its object shape.
struct KeyValueEntry
{
    Q_GADGET
    Q_CLASSINFO("DriftJsonKey", "key")
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QVariant value MEMBER value FINAL)
public:
    KeyValueEntry() = default;
    KeyValueEntry(QString key, QVariant value) : key(std::move(key)), value(std::move(value)) {}
    // QML builds entries from {key, value} literals through this constructor. As a structured value
    // type, Qt 6.11 rejects every JS value for the QVariant member ("Could not convert 25 to
    // QVariant"), so setters called from QML received empty values.
    Q_INVOKABLE explicit KeyValueEntry(const QVariantMap &map)
        : key(map.value(QStringLiteral("key")).toString()), value(map.value(QStringLiteral("value")))
    {
    }

    QString key;
    QVariant value;
    bool operator==(const KeyValueEntry &) const = default;
};

} // namespace drift
