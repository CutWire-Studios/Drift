#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

namespace drift {

// Per-channel peaks of one audio stream over a window (AppController::waveformChannelPeaksRange).
// Channel-major: peaks[c * buckets + b]. channels is 0 while nothing has decoded yet, and then
// the other fields are empty.
struct WaveformChannelPeaks
{
    Q_GADGET
    Q_PROPERTY(int channels MEMBER channels FINAL)
    Q_PROPERTY(int buckets MEMBER buckets FINAL)
    Q_PROPERTY(QStringList names MEMBER names FINAL)
    Q_PROPERTY(QList<double> peaks MEMBER peaks FINAL)
public:
    int channels = 0;
    int buckets = 0;
    QStringList names;
    QList<double> peaks;
    bool operator==(const WaveformChannelPeaks &) const = default;
};

} // namespace drift
