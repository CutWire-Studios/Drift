#pragma once

#include <QImage>

// Media Repair's decoded preview frames, held between MediaRepairController (which decodes them on
// the Analysis lane) and the image provider that serves them as image://repairframe/<serial>.
// Split from the provider so driftapp does not have to pull in QtQuick for it.
namespace MediaRepairFrameStore {

// Keeps the few most recent frames, so an Image still showing the previous serial can reload it
// while the next one is on its way. Returns the new frame's serial. Thread-safe.
int put(const QImage &frame);
// Null once the serial has aged out.
QImage get(int serial);

} // namespace MediaRepairFrameStore
