#pragma once

#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// A camera the machine can record from.
struct CameraDevice
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(bool isDefault MEMBER isDefault FINAL)
public:
    QString id;
    QString description;
    bool isDefault = false;
    bool operator==(const CameraDevice &) const = default;
};

// An audio input the machine can record from. `loopback` marks a device that hears what the
// computer is playing rather than a microphone (see audioInputs()).
struct AudioInputDevice
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(bool isDefault MEMBER isDefault FINAL)
    Q_PROPERTY(bool loopback MEMBER loopback FINAL)
public:
    QString id;
    QString description;
    bool isDefault = false;
    bool loopback = false;
    bool operator==(const AudioInputDevice &) const = default;
};

// What this machine can record from. Enumeration only — starting a capture is the job of a
// ScreenCaptureSource.
namespace CaptureDevices {

// Blocks while it opens or binds each device (dshow binds every one on Windows), so call it off
// the GUI thread; CaptureController keeps the list the UI reads.
QList<CameraDevice> cameras();

// The audio inputs. `loopback` marks a device that hears what the computer is playing rather than
// a microphone.
//
// In practice no loopback device is listed on a stock Linux, Windows or macOS install: PipeWire
// and PulseAudio do publish a monitor source for every sink, but Qt filters monitors out of its
// input enumeration, and the other two platforms have nothing of the kind without a virtual cable
// the user installs. Recording the machine's own sound properly needs a client that talks to
// PipeWire, WASAPI loopback or ScreenCaptureKit directly.
QList<AudioInputDevice> audioInputs();

// The id of the first loopback input, or empty when there is none. Empty is the normal answer —
// see audioInputs().
QString firstLoopbackInput();

} // namespace CaptureDevices

} // namespace drift
