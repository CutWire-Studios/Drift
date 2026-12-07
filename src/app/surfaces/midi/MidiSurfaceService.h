#pragma once

#include "app/surfaces/ControlSurfaceManager.h"
#include "app/surfaces/midi/MidiIo.h"
#include "app/surfaces/midi/MidiProtocols.h"

#include <QHash>
#include <QTimer>
#include "app/surfaces/SurfaceGadgets.h"

#include <map>
#include <memory>

namespace drift {

// Opens every MIDI controller that is plugged in, registers it as a control surface and follows
// hot-plugging by rescanning the port list.
class MidiSurfaceService : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed FINAL)
    // [{name, protocol, protocolLabel, open}]
    Q_PROPERTY(QList<drift::MidiPortEntry> ports READ ports NOTIFY changed FINAL)
    Q_PROPERTY(QList<drift::MidiProtocolEntry> protocols READ protocols CONSTANT FINAL)

public:
    MidiSurfaceService(ControlSurfaceManager *manager, MidiIo *io, QObject *parent = nullptr);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    QList<drift::MidiPortEntry> ports() const;
    QList<drift::MidiProtocolEntry> protocols() const;

    Q_INVOKABLE void setProtocol(const QString &portName, const QString &protocol);
    QString protocolFor(const QString &portName) const;
    void poll();

signals:
    void changed();

private:
    struct Session {
        std::unique_ptr<MidiProtocol> protocol;
        QString protocolId;
    };

    static QString deviceId(const QString &portName) { return QStringLiteral("midi:") + portName; }
    void openSession(const QString &name);
    void closeSession(const QString &name);
    void onFeedback(const QString &deviceId, const QString &controlId, double value);

    ControlSurfaceManager *m_manager;
    MidiIo *m_io;
    QTimer m_timer;
    std::map<QString, Session> m_sessions;
    QStringList m_available;
    bool m_enabled = true;
};

} // namespace drift
