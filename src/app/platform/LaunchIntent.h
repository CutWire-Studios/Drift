#pragma once

#include <QList>
#include <QString>
#include <QUrl>
#include <QtCore/qobjectdefs.h>

namespace drift {

// The launch or share intent QML routes on (FileDialogs::takeLaunchIntent). An empty kind means
// there was nothing to act on; kind is "view", "sendMedia" or "sendText".
struct LaunchIntent
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QList<QUrl> urls MEMBER urls FINAL)
    Q_PROPERTY(QString text MEMBER text FINAL)
    Q_PROPERTY(QString mimeType MEMBER mimeType FINAL)
public:
    QString kind;
    QList<QUrl> urls;
    QString text;
    QString mimeType;
    bool operator==(const LaunchIntent &) const = default;
};

} // namespace drift
