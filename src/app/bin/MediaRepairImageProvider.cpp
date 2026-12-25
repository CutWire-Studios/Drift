#include "app/bin/MediaRepairImageProvider.h"

#include "app/bin/MediaRepairFrameStore.h"

MediaRepairImageProvider::MediaRepairImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage MediaRepairImageProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    QImage image = MediaRepairFrameStore::get(id.section(QLatin1Char('?'), 0, 0).toInt());
    if (image.isNull()) {
        if (size)
            *size = QSize();
        return {};
    }
    if (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0)
        image = image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (size)
        *size = image.size();
    return image;
}
