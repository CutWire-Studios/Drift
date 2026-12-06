#pragma once

#include <QList>
#include <QString>
#include <QUrl>
#include <QtCore/qobjectdefs.h>

namespace drift {

// A numbered still-image run the bin offers to import as one sequence (AssetLibrary::detectImageSequences).
struct ImageSequenceView
{
    Q_GADGET
    Q_PROPERTY(QString displayName MEMBER displayName FINAL)
    Q_PROPERTY(int frameCount MEMBER frameCount FINAL)
    Q_PROPERTY(int skippedAfterGap MEMBER skippedAfterGap FINAL)
    Q_PROPERTY(QString pattern MEMBER pattern FINAL)
    Q_PROPERTY(int start MEMBER start FINAL)
    Q_PROPERTY(QList<QUrl> consumedUrls MEMBER consumedUrls FINAL)
public:
    QString displayName;
    int frameCount = 0;
    int skippedAfterGap = 0;
    QString pattern;
    int start = 0;
    QList<QUrl> consumedUrls;
    bool operator==(const ImageSequenceView &) const = default;
};

} // namespace drift
