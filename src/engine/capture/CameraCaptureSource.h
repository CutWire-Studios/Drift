#pragma once

#include "engine/capture/ScreenCaptureSource.h"

#include <memory>

namespace drift {

// Webcam recording, as a ScreenCaptureSource so it runs through the same encoder as the screen.
//
// The camera is read with libavdevice (v4l2, dshow, avfoundation, android_camera) rather than Qt
// Multimedia's camera classes, which only work with its FFmpeg media plugin, and Drift does not
// ship that plugin. Encoding the frames here rather than in a recorder of the platform's also keeps one codec
// and one notion of time for both kinds of recording.
//
// The device is opened, read and decoded on a thread of its own: av_read_frame waits on the
// camera, and opening one can take a second. Frames reach the caller's thread as queued calls.
class CameraCaptureSource : public ScreenCaptureSource
{
    Q_OBJECT

public:
    explicit CameraCaptureSource(QObject *parent = nullptr);
    ~CameraCaptureSource() override;

    Capabilities capabilities() const override;
    void start(const CaptureRequest &request) override;
    void stop() override;
    bool active() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace drift
