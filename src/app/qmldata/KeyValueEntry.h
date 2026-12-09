#pragma once

#include <QString>
#include <QVariant>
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
    QString key;
    QVariant value;
    bool operator==(const KeyValueEntry &) const = default;
};

} // namespace drift
