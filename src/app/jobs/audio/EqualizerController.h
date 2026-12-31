#pragma once

#include "core/project/Project.h"
#include "engine/audio/analysis/EqAdvice.h"
#include "engine/audio/dsp/ParametricEq.h"

#include <QObject>
#include <QString>

#include <optional>

class AppController;

namespace drift {
struct Effect;
}

// The equaliser's helpers and its live spectrum, reached from QML as EditorState.equalizer. An
// equaliser is addressed like any audio effect: the clip, and its place in the clip's stack.
class EqualizerController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)

public:
    explicit EqualizerController(AppController *app, QObject *parent = nullptr);

    AppController *app() const { return m_app; }
    bool busy() const { return m_busy; }

    // Listen to the clip off the GUI thread, then turn one or two bands by a few dB where the clip
    // needs it (see drift::adviseEq), as one undo step. False when there is no equaliser there or
    // another request is still running.
    Q_INVOKABLE bool reduceMud(int track, int clip, int effectIndex);
    Q_INVOKABLE bool addClarity(int track, int clip, int effectIndex);

    // The effect, or null unless it is an equaliser.
    const drift::Effect *equalizerAt(int track, int clip, int effectIndex) const;

    // What the last helper did to this equaliser, in one line. Empty once those values are gone
    // again (an undo, or a hand edit of the same band).
    QString messageFor(int track, int clip, int effectIndex) const;

    // Points the mixer's spectrum tap at the sound this equaliser works on at the playhead.
    void followSpectrum(int track, int clip);
    void stopSpectrum();

    // The helper in two halves, for a caller that waits in between (MCP).
    struct Request
    {
        drift::EqHelp help = drift::EqHelp::ReduceMud;
        QString hostId; // the clip holding the stack
        int effectIndex = -1;
        QString catalogId;
        QString sourceId; // empty listens to everything in the snapshot
        drift::Project snapshot;
        drift::TimeUs startUs = 0;
        drift::TimeUs durationUs = 0;
    };
    std::optional<Request> prepare(drift::EqHelp help, int track, int clip, int effectIndex) const;
    // False when the equaliser went away while the clip was being measured.
    bool apply(const Request &request, const drift::LongTermSpectrum &spectrum);
    const QList<drift::EqMove> &lastMoves() const { return m_moves; }
    QString lastMessage() const { return m_message; }

signals:
    void changed();

private:
    bool start(drift::EqHelp help, int track, int clip, int effectIndex);

    AppController *m_app = nullptr;
    bool m_busy = false;
    QString m_hostId;
    int m_effectIndex = -1;
    QList<drift::EqMove> m_moves;
    QString m_message;
};
