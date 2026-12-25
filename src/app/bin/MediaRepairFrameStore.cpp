#include "app/bin/MediaRepairFrameStore.h"

#include <QList>
#include <QMutex>
#include <QPair>

namespace {

constexpr int kKept = 4;

QMutex g_mutex;
int g_serial = 0;
QList<QPair<int, QImage>> g_frames;

} // namespace

namespace MediaRepairFrameStore {

int put(const QImage &frame)
{
    QMutexLocker lock(&g_mutex);
    g_frames.append({++g_serial, frame});
    while (g_frames.size() > kKept)
        g_frames.removeFirst();
    return g_serial;
}

QImage get(int serial)
{
    QMutexLocker lock(&g_mutex);
    for (const auto &[s, image] : std::as_const(g_frames)) {
        if (s == serial)
            return image;
    }
    return {};
}

} // namespace MediaRepairFrameStore
