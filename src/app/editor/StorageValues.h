#pragma once

#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// One kind of file Drift keeps, as the storage view and storage_usage show it.
struct StorageCategory
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(qint64 bytes MEMBER bytes FINAL)
    // Part of the total, 0..1, and the sum of the shares before it: where its arc starts.
    Q_PROPERTY(double share MEMBER share FINAL)
    Q_PROPERTY(double startShare MEMBER startShare FINAL)
    Q_PROPERTY(QString percentText MEMBER percentText FINAL)
    Q_PROPERTY(bool clearable MEMBER clearable FINAL)
    Q_PROPERTY(bool selected MEMBER selected FINAL)
    // What clearing it costs, for the confirmation. Empty for a plain cache.
    Q_PROPERTY(QString warning MEMBER warning FINAL)
public:
    QString id;
    QString name;
    QString description;
    qint64 bytes = 0;
    double share = 0.0;
    double startShare = 0.0;
    QString percentText;
    bool clearable = false;
    bool selected = false;
    QString warning;
    bool operator==(const StorageCategory &) const = default;
};

} // namespace drift
