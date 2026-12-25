#pragma once

#include "engine/capture/CaptureDevices.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QtGlobal>

#include <optional>
#include <utility>

namespace drift {

// How libavdevice opens one camera. Shared by CaptureDevices, which knows the platform's ids, and
// CameraCaptureSource, which opens the device.
struct CameraInput
{
    QByteArray format; // libavdevice input: v4l2, dshow, avfoundation or android_camera
    QByteArray url;
    QList<std::pair<QByteArray, QByteArray>> options;
    // Clockwise degrees that turn a frame upright. Only Android reports one: phone sensors are
    // mounted sideways, and android_camera hands the frames over as the sensor reads them.
    int rotation = 0;
};

// The camera with `id`, or the default camera when the id is empty or no longer connected. Nullopt
// when no camera is connected at all. Enumerates, so it can block: call it off the GUI thread.
std::optional<CameraInput> cameraInput(const QString &id, int fps);

#if defined(Q_OS_MACOS)
// avfoundation cannot list devices, so macOS asks AVFoundation itself (CameraInput_mac.mm).
QList<CameraDevice> macCameras();
std::optional<CameraInput> macCameraInput(const QString &id, int fps);
#endif

} // namespace drift
