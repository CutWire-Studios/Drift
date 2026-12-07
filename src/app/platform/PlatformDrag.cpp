#include "app/platform/PlatformDrag.h"

#include <QDrag>
#include <QGuiApplication>
#include <QMimeData>
#include <QPointer>

namespace drift {

PlatformDrag::PlatformDrag(QObject *parent)
    : QObject(parent)
{
}

void PlatformDrag::start(const QList<KeyValueEntry> &mimeData, QPointF hotSpot)
{
    if (m_active)
        return;
    m_active = true;
    QMetaObject::invokeMethod(this, [this, mimeData, hotSpot] { exec(mimeData, hotSpot); },
                              Qt::QueuedConnection);
}

void PlatformDrag::exec(const QList<KeyValueEntry> &mimeData, QPointF hotSpot)
{
    // The release can be delivered before this queued call; xcb and Wayland would then hold the
    // drag until the next click.
    if (QGuiApplication::mouseButtons() & Qt::LeftButton) {
        auto *mime = new QMimeData;
        for (const KeyValueEntry &entry : mimeData) {
            if (entry.key == QLatin1String("text/plain"))
                mime->setText(entry.value.toString());
            else
                mime->setData(entry.key, entry.value.toString().toUtf8());
        }
        auto *drag = new QDrag(this);
        drag->setMimeData(mime);
        drag->setHotSpot(hotSpot.toPoint());
        const QPointer<QDrag> guard(drag);
        drag->exec(Qt::CopyAction);
        // Some platforms delete the drag themselves; deleteLater on one already queued is harmless.
        if (guard)
            guard->deleteLater();
    }
    m_active = false;
}

} // namespace drift
