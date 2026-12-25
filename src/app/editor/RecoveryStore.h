#pragma once

#include "core/base/Expected.h"

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>

class QFile;
class QLockFile;

namespace drift {

struct RecoveryMeta
{
    QString originalPath;
    QString projectName;
    QString savedAt;
    QString packagesDir;
    QString projectId;
    qint64 pid = 0;
};

// One thing the user can be offered after a crash: a session's snapshots, the single file an
// older Drift left, or a save that was copied into its destination in place and never finished.
struct RecoverySession
{
    enum class Kind { Session, Legacy, PendingSave };

    QString id;
    Kind kind = Kind::Session;
    RecoveryMeta meta;
    QDateTime modified;
    // Newest first. A PendingSave has the one bundle.
    QStringList files;
    // PendingSave only: where the copy was headed.
    QString destination;
};

// Crash-recovery files and in-place-save notes under <AppData>, and nothing else: no controller
// state, so any thread may use one. The payloads are opaque bytes; the caller decides what they are.
//
//   recovery/<sessionId>/<n>.<ext>   the newest kKeep snapshots, n zero-padded and rising
//   recovery/<sessionId>/session.json   RecoveryMeta, written before the snapshot it describes
//   recovery/<sessionId>/session.lock   held by the running process that owns the session
//   recovery/autosave.json[.tmp]        a single file from before sessions; listed as "legacy"
//   pending-saves/<uuid>.drift, .json, .lock   a finished bundle waiting to be copied in place
//
// A session is "dead" when its lock can be taken. QLockFile reads the pid in the lock file and
// checks it, so a pid reused by another program still counts as dead, which a bare pid would not.
class RecoveryStore
{
public:
    static constexpr int kKeep = 3;
    static constexpr int kPendingKeepDays = 7;
    static inline const QString kLegacyId = QStringLiteral("legacy");

    explicit RecoveryStore(const QString &appDataDir);

    static QString newSessionId();

    // Marks the session as owned by this process for as long as the result lives. Null when the lock
    // cannot be taken (no writable AppData, or another live process holds it).
    std::unique_ptr<QLockFile> claim(const QString &sessionId) const;

    // Atomic (QSaveFile syncs and renames), then older snapshots beyond kKeep go.
    [[nodiscard]] bool writeSnapshot(const QString &sessionId, const QByteArray &payload,
                                     const RecoveryMeta &meta, const QString &extension) const;

    // Sessions whose owner is gone, newest first. `ownId` is never listed. A dead session with
    // nothing in it is removed on the way.
    QList<RecoverySession> deadSessions(const QString &ownId) const;
    // Every session, live or dead, own included: what the sweeps must treat as referenced.
    QList<RecoverySession> allSessions() const;

    // The newest payload `accept` takes, trying the older snapshots after a bad one.
    std::optional<QByteArray> read(const QString &id,
                                   const std::function<bool(const QByteArray &)> &accept) const;

    // The snapshots only: the lock stays, so the session is still owned.
    void clearSnapshots(const QString &sessionId) const;
    // Everything of the session (or the pending save) with this id.
    void remove(const QString &id) const;
    // For a process that is quitting: removes the directory when nothing is left in it.
    void removeIfEmpty(const QString &sessionId) const;

    struct PendingTicket
    {
        QString id;
        QString bundlePath;
        std::unique_ptr<QLockFile> lock;
    };
    // Reserves <pending-saves>/<uuid>.drift for a bundle that is about to be written, with a note of
    // where it goes. Nullopt when the directory cannot be made.
    std::optional<PendingTicket> beginPendingSave(const QString &destination,
                                                  const QString &projectName) const;
    // The copy is in place and verified: both files go.
    void completePendingSave(const QString &id) const;
    // The copy is in place but could not be read back (some providers lag): it is no longer offered,
    // and stays for removePendingFor() or kPendingKeepDays.
    void settlePendingSave(const QString &id) const;
    // A later save to this destination made every earlier pending copy of it obsolete.
    void removePendingFor(const QString &destination) const;
    // Settled copies older than kPendingKeepDays.
    void sweepSettledPending() const;

    enum class CopyResult { Verified, Unverified };
    // Streams `source` into the file `open(true)` returns, then reads it back through `open(false)`
    // and compares SHA-256. Unverified: the read-back could not be opened, which is not a failed write.
    [[nodiscard]] static Expected<CopyResult>
    copyVerified(const QString &source, const std::function<std::unique_ptr<QFile>(bool forWrite)> &open,
                 const std::function<bool(qint64, qint64)> &progress = {});

private:
    QString m_recovery;
    QString m_pending;
};

} // namespace drift
