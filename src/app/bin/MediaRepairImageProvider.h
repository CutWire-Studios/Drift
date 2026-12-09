#pragma once

#include <QQuickImageProvider>

// Serves MediaRepairFrameStore frames as image://repairframe/<serial> (the URLs
// EditorState.mediaRepair.previewUrl hands out).
class MediaRepairImageProvider : public QQuickImageProvider
{
public:
    MediaRepairImageProvider();

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};
