#pragma once

#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// What the Audio Mixer shows after a focused-clip loudness measure or normalize. Empty strings and
// zeros are the "not set" values: the mixer tests detail and error for "" before showing them.
struct LoudnessOutcome
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(double lufs MEMBER lufs FINAL)
    Q_PROPERTY(double truePeakDb MEMBER truePeakDb FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(double targetLufs MEMBER targetLufs FINAL)
    Q_PROPERTY(bool clipping MEMBER clipping FINAL)
public:
    bool ok = false;
    QString detail;
    QString error;
    double lufs = 0.0;
    double truePeakDb = 0.0;
    double duration = 0.0;
    double targetLufs = 0.0;
    bool clipping = false;
    bool operator==(const LoudnessOutcome &) const = default;
};

} // namespace drift
