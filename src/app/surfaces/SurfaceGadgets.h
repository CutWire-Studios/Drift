#pragma once

#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

struct SurfaceDeviceControl
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
public:
    QString id;
    QString label;
    QString kind;
    bool operator==(const SurfaceDeviceControl &) const = default;
};

// A control surface the editor knows about, connected or remembered.
struct SurfaceDeviceEntry
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(bool connected MEMBER connected FINAL)
    Q_PROPERTY(int bindingCount MEMBER bindingCount FINAL)
    Q_PROPERTY(QList<drift::SurfaceDeviceControl> controls MEMBER controls FINAL)
public:
    QString id;
    QString name;
    bool connected = false;
    int bindingCount = 0;
    QList<SurfaceDeviceControl> controls;
    bool operator==(const SurfaceDeviceEntry &) const = default;
};

struct SurfaceBindingEntry
{
    Q_GADGET
    Q_PROPERTY(QString control MEMBER control FINAL)
    Q_PROPERTY(QString controlLabel MEMBER controlLabel FINAL)
    Q_PROPERTY(QString controlKind MEMBER controlKind FINAL)
    Q_PROPERTY(QString target MEMBER target FINAL)
    Q_PROPERTY(QString targetLabel MEMBER targetLabel FINAL)
    Q_PROPERTY(bool invert MEMBER invert FINAL)
    Q_PROPERTY(double sensitivity MEMBER sensitivity FINAL)
    Q_PROPERTY(QString encoder MEMBER encoder FINAL)
public:
    QString control;
    QString controlLabel;
    QString controlKind;
    QString target;
    QString targetLabel;
    bool invert = false;
    double sensitivity = 1.0;
    QString encoder;
    bool operator==(const SurfaceBindingEntry &) const = default;
};

struct SurfaceTargetEntry
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString group MEMBER group FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
public:
    QString id;
    QString label;
    QString group;
    QString kind;
    bool operator==(const SurfaceTargetEntry &) const = default;
};

struct MidiProtocolEntry
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const MidiProtocolEntry &) const = default;
};

struct MidiPortEntry
{
    Q_GADGET
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString protocol MEMBER protocol FINAL)
    Q_PROPERTY(QString protocolLabel MEMBER protocolLabel FINAL)
    Q_PROPERTY(bool open MEMBER open FINAL)
public:
    QString name;
    QString protocol;
    QString protocolLabel;
    bool open = false;
    bool operator==(const MidiPortEntry &) const = default;
};

struct PhoneEntry
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(bool connected MEMBER connected FINAL)
public:
    QString id;
    QString name;
    bool connected = false;
    bool operator==(const PhoneEntry &) const = default;
};

} // namespace drift
