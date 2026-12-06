#pragma once

#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// An output device for the audio settings combo. The first entry is the system default, with an
// empty id.
struct AudioOutputDevice
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const AudioOutputDevice &) const = default;
};

// A capture device for the microphone pickers.
struct MicrophoneDevice
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(bool isDefault MEMBER isDefault FINAL)
public:
    QString id;
    QString name;
    bool isDefault = false;
    bool operator==(const MicrophoneDevice &) const = default;
};

} // namespace drift
