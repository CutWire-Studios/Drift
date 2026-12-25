#pragma once

#include <QObject>

namespace drift {

class ControlSurfaceManager;

class MidiSurfaceService;
class OscSurfaceService;
class PhoneRemoteServer;
class PhoneRemoteClient;

// The transports that feed ControlSurfaceManager, for the settings page. A transport that is not
// created on this platform (the remote server on Android, say) is null and its flag false. They
// are forward-declared and only moc includes their headers, so this header stays light.
class SurfaceHub : public QObject {
    Q_OBJECT
    Q_MOC_INCLUDE("app/surfaces/midi/MidiSurfaceService.h")
    Q_MOC_INCLUDE("app/surfaces/osc/OscSurfaceService.h")
    Q_MOC_INCLUDE("app/surfaces/remote/PhoneRemoteServer.h")
    Q_MOC_INCLUDE("app/surfaces/remote/PhoneRemoteClient.h")
    Q_PROPERTY(bool hasMidi READ hasMidi CONSTANT FINAL)
    Q_PROPERTY(MidiSurfaceService *midi READ midi CONSTANT FINAL)
    Q_PROPERTY(bool hasOsc READ hasOsc CONSTANT FINAL)
    Q_PROPERTY(OscSurfaceService *osc READ osc CONSTANT FINAL)
    Q_PROPERTY(bool hasRemoteServer READ hasRemoteServer CONSTANT FINAL)
    Q_PROPERTY(PhoneRemoteServer *remoteServer READ remoteServer CONSTANT FINAL)
    Q_PROPERTY(bool hasRemoteClient READ hasRemoteClient CONSTANT FINAL)
    Q_PROPERTY(PhoneRemoteClient *remoteClient READ remoteClient CONSTANT FINAL)

public:
    explicit SurfaceHub(ControlSurfaceManager *manager, QObject *parent = nullptr);

    bool hasMidi() const { return m_midi != nullptr; }
    MidiSurfaceService *midi() const { return m_midi; }
    bool hasOsc() const { return m_osc != nullptr; }
    OscSurfaceService *osc() const { return m_osc; }
    // The desktop side of the phone remote, and the phone side (Android only).
    bool hasRemoteServer() const { return m_remoteServer != nullptr; }
    PhoneRemoteServer *remoteServer() const { return m_remoteServer; }
    bool hasRemoteClient() const { return m_remoteClient != nullptr; }
    PhoneRemoteClient *remoteClient() const { return m_remoteClient; }

    // Asks the phone shell to open its Remote page.
    Q_INVOKABLE void openRemote() { emit remoteRequested(); }

signals:
    void remoteRequested();

private:
    MidiSurfaceService *m_midi = nullptr;
    OscSurfaceService *m_osc = nullptr;
    PhoneRemoteServer *m_remoteServer = nullptr;
    PhoneRemoteClient *m_remoteClient = nullptr;
};

} // namespace drift
