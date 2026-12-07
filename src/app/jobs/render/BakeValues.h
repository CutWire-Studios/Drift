#pragma once

#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// One bake (or the running bake's pending row) as the timeline and the bakes dialog show it.
// progress is only meaningful while state is "baking".
struct BakeEntry
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(qint64 startFrame MEMBER startFrame FINAL)
    Q_PROPERTY(qint64 endFrame MEMBER endFrame FINAL)
    Q_PROPERTY(QString state MEMBER state FINAL)
    Q_PROPERTY(double progress MEMBER progress FINAL)
    Q_PROPERTY(double bytes MEMBER bytes FINAL)
    Q_PROPERTY(int quality MEMBER quality FINAL)
    Q_PROPERTY(QString qualityLabel MEMBER qualityLabel FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
public:
    QString id;
    double start = 0.0;
    double end = 0.0;
    qint64 startFrame = 0;
    qint64 endFrame = 0;
    QString state;
    double progress = 0.0;
    double bytes = 0.0;
    int quality = 1;
    QString qualityLabel;
    int width = 0;
    int height = 0;
    bool operator==(const BakeEntry &) const = default;
};

} // namespace drift
