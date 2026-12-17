#include "core/tracking/TrackingJson.h"

namespace drift::json {

template Expected<MotionTracker> read<MotionTracker>(QByteArrayView);
template Expected<MotionTracker> readTolerant<MotionTracker>(QByteArrayView);
template QByteArray write<MotionTracker>(const MotionTracker &, bool);
template QByteArray write<QList<MotionTracker>>(const QList<MotionTracker> &, bool);

} // namespace drift::json
