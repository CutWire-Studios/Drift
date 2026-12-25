#pragma once

#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

namespace drift {

// One detected shot as the Scenes tab and MCP read it. Times are source seconds; index is the
// shot's place in time order.
struct SceneRow
{
    Q_GADGET
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(double sourceStart MEMBER sourceStart FINAL)
    Q_PROPERTY(double sourceEnd MEMBER sourceEnd FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(double thumbnailSeconds MEMBER thumbnailSeconds FINAL)
    Q_PROPERTY(double motion MEMBER motion FINAL)
    Q_PROPERTY(double loudness MEMBER loudness FINAL)
    Q_PROPERTY(double objects MEMBER objects FINAL)
    Q_PROPERTY(double score MEMBER score FINAL)
    Q_PROPERTY(QStringList labels MEMBER labels FINAL)
public:
    int index = 0;
    double sourceStart = 0.0;
    double sourceEnd = 0.0;
    double duration = 0.0;
    double thumbnailSeconds = 0.0;
    double motion = 0.0;
    double loudness = 0.0;
    double objects = 0.0;
    double score = 0.0;
    QStringList labels;
    bool operator==(const SceneRow &) const = default;
};

} // namespace drift
