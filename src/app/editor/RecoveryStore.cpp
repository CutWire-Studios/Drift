#include "app/editor/RecoveryStore.h"
#include "core/storage/StorageManager.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>
#include <functional>

namespace drift {
namespace {

const QString kMetaName = QStringLiteral("session.json");
const QString kLockName = QStringLiteral("session.lock");
const QString kLegacyName = QStringLiteral("autosave.json");
const QString kPendingPrefix = QStringLiteral("pending-");

// Zero-padded so the names sort as the numbers do.
const QRegularExpression &snapshotName()
{
    static const QRegularExpression re(QStringLiteral("^(\\d{8})\\.[A-Za-z0-9]+$"));
    return re;
}

QJsonObject metaToJson(const RecoveryMeta &meta)
{
    return {{QStringLiteral("originalPath"), meta.originalPath},
            {QStringLiteral("projectName"), meta.projectName},
            {QStringLiteral("savedAt"), meta.savedAt},
            {QStringLiteral("packagesDir"), meta.packagesDir},
            {QStringLiteral("projectId"), meta.projectId},
            {QStringLiteral("pid"), meta.pid}};
}

RecoveryMeta metaFromJson(const QJsonObject &o)
{
    RecoveryMeta meta;
    meta.originalPath = o.value(QStringLiteral("originalPath")).toString();
    meta.projectName = o.value(QStringLiteral("projectName")).toString();
    meta.savedAt = o.value(QStringLiteral("savedAt")).toString();
    meta.packagesDir = o.value(QStringLiteral("packagesDir")).toString();
    meta.projectId = o.value(QStringLiteral("projectId")).toString();
    meta.pid = o.value(QStringLiteral("pid")).toInteger();
    return meta;
}

QJsonObject readJson(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool writeAtomically(const QString &path, const QByteArray &bytes)
{
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    if (out.write(bytes) != bytes.size()) {
        out.cancelWriting();
        return false;
    }
    return out.commit();
}

// Snapshot file names of a session directory, newest first.
QStringList snapshotNames(const QDir &dir)
{
    QStringList names;
    const QStringList all = dir.entryList(QDir::Files);
    for (const QString &name : all) {
        if (snapshotName().match(name).hasMatch())
            names.append(name);
    }
    std::sort(names.begin(), names.end(), std::greater<QString>());
    return names;
}

bool lockIsFree(const QString &lockPath)
{
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    return lock.tryLock(0);
}

} // namespace

RecoveryStore::RecoveryStore(const QString &appDataDir)
    : m_recovery(QDir(appDataDir).filePath(drift::storage::subfolder(drift::storage::Location::Recovery)))
    , m_pending(QDir(appDataDir).filePath(drift::storage::subfolder(drift::storage::Location::PendingSaves)))
{
}

QString RecoveryStore::newSessionId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

std::unique_ptr<QLockFile> RecoveryStore::claim(const QString &sessionId) const
{
    const QString dir = QDir(m_recovery).filePath(sessionId);
    if (!QDir().mkpath(dir))
        return nullptr;
    auto lock = std::make_unique<QLockFile>(QDir(dir).filePath(kLockName));
    // As RunningInstances does: no age limit, a holder that died is recognised by its pid.
    lock->setStaleLockTime(0);
    if (!lock->tryLock(0))
        return nullptr;
    return lock;
}

bool RecoveryStore::writeSnapshot(const QString &sessionId, const QByteArray &payload,
                                  const RecoveryMeta &meta, const QString &extension) const
{
    const QString dirPath = QDir(m_recovery).filePath(sessionId);
    if (!QDir().mkpath(dirPath))
        return false;
    const QDir dir(dirPath);
    if (!writeAtomically(dir.filePath(kMetaName), QJsonDocument(metaToJson(meta)).toJson(QJsonDocument::Compact)))
        return false;

    const QStringList existing = snapshotNames(dir);
    int next = 1;
    if (!existing.isEmpty())
        next = existing.constFirst().left(8).toInt() + 1;
    const QString name = QStringLiteral("%1.%2").arg(next, 8, 10, QLatin1Char('0')).arg(extension);
    if (!writeAtomically(dir.filePath(name), payload))
        return false;

    const QStringList now = snapshotNames(dir);
    for (qsizetype i = kKeep; i < now.size(); ++i)
        QFile::remove(dir.filePath(now.at(i)));
    // What a killed QSaveFile left behind: a snapshot's name plus a suffix.
    const QStringList leftovers = dir.entryList({QStringLiteral("0*.*.*")}, QDir::Files);
    for (const QString &name2 : leftovers)
        QFile::remove(dir.filePath(name2));
    return true;
}

QList<RecoverySession> RecoveryStore::allSessions() const
{
    QList<RecoverySession> sessions;

    const QDir root(m_recovery);
    const QStringList ids = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &id : ids) {
        QDir dir(root.filePath(id));
        const QStringList names = snapshotNames(dir);
        if (names.isEmpty())
            continue;
        RecoverySession session;
        session.id = id;
        session.kind = RecoverySession::Kind::Session;
        session.meta = metaFromJson(readJson(dir.filePath(kMetaName)));
        for (const QString &name : names)
            session.files.append(dir.filePath(name));
        session.modified = QFileInfo(session.files.constFirst()).lastModified();
        sessions.append(session);
    }

    // An older Drift wrote one file per user. The temp sibling it renamed from is only worth
    // listing when the real file is not there.
    const QString legacy = root.filePath(kLegacyName);
    const QString legacyTmp = legacy + QStringLiteral(".tmp");
    const QString legacyFile = QFileInfo::exists(legacy) ? legacy : legacyTmp;
    if (QFileInfo(legacyFile).isFile()) {
        RecoverySession session;
        session.id = kLegacyId;
        session.kind = RecoverySession::Kind::Legacy;
        session.files = {legacyFile};
        if (legacyFile == legacy && QFileInfo(legacyTmp).isFile())
            session.files.append(legacyTmp);
        session.modified = QFileInfo(legacyFile).lastModified();
        sessions.append(session);
    }

    const QDir pending(m_pending);
    const QStringList notes = pending.entryList({QStringLiteral("*.json")}, QDir::Files);
    for (const QString &note : notes) {
        const QString uuid = QFileInfo(note).completeBaseName();
        const QString bundle = pending.filePath(uuid + QStringLiteral(".drift"));
        const QJsonObject o = readJson(pending.filePath(note));
        if (o.value(QStringLiteral("settled")).toBool() || !QFileInfo(bundle).isFile())
            continue;
        RecoverySession session;
        session.id = kPendingPrefix + uuid;
        session.kind = RecoverySession::Kind::PendingSave;
        session.destination = o.value(QStringLiteral("destination")).toString();
        session.meta.originalPath.clear();
        session.meta.projectName = o.value(QStringLiteral("projectName")).toString();
        session.meta.savedAt = o.value(QStringLiteral("startedAt")).toString();
        session.meta.pid = o.value(QStringLiteral("pid")).toInteger();
        session.files = {bundle};
        session.modified = QFileInfo(bundle).lastModified();
        sessions.append(session);
    }

    std::sort(sessions.begin(), sessions.end(),
              [](const RecoverySession &a, const RecoverySession &b) { return a.modified > b.modified; });
    return sessions;
}

QList<RecoverySession> RecoveryStore::deadSessions(const QString &ownId) const
{
    // Emptied sessions of dead processes are debris (a clean quit removes its own, a kill cannot).
    const QDir root(m_recovery);
    const QStringList ids = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &id : ids) {
        QDir dir(root.filePath(id));
        if (id != ownId && snapshotNames(dir).isEmpty() && lockIsFree(dir.filePath(kLockName)))
            dir.removeRecursively();
    }

    QList<RecoverySession> dead;
    const QList<RecoverySession> all = allSessions();
    for (const RecoverySession &session : all) {
        if (session.id == ownId)
            continue;
        switch (session.kind) {
        case RecoverySession::Kind::Legacy:
            break;
        case RecoverySession::Kind::Session:
            if (!lockIsFree(QDir(m_recovery).filePath(session.id + QLatin1Char('/') + kLockName)))
                continue;
            break;
        case RecoverySession::Kind::PendingSave:
            if (!lockIsFree(QDir(m_pending).filePath(session.id.mid(kPendingPrefix.size()) + QStringLiteral(".lock"))))
                continue;
            break;
        }
        dead.append(session);
    }
    return dead;
}

std::optional<QByteArray> RecoveryStore::read(const QString &id,
                                              const std::function<bool(const QByteArray &)> &accept) const
{
    QStringList files;
    const QList<RecoverySession> all = allSessions();
    for (const RecoverySession &session : all) {
        if (session.id == id)
            files = session.files;
    }
    for (const QString &path : std::as_const(files)) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QByteArray bytes = file.readAll();
        if (!bytes.isEmpty() && accept(bytes))
            return bytes;
    }
    return std::nullopt;
}

void RecoveryStore::clearSnapshots(const QString &sessionId) const
{
    const QDir dir(QDir(m_recovery).filePath(sessionId));
    const QStringList files = dir.entryList(QDir::Files);
    for (const QString &name : files) {
        if (name != kLockName)
            QFile::remove(dir.filePath(name));
    }
}

void RecoveryStore::remove(const QString &id) const
{
    if (id == kLegacyId) {
        const QString legacy = QDir(m_recovery).filePath(kLegacyName);
        QFile::remove(legacy);
        QFile::remove(legacy + QStringLiteral(".tmp"));
    } else if (id.startsWith(kPendingPrefix)) {
        completePendingSave(id.mid(kPendingPrefix.size()));
    } else if (!id.isEmpty()) {
        QDir(QDir(m_recovery).filePath(id)).removeRecursively();
    }
}

void RecoveryStore::removeIfEmpty(const QString &sessionId) const
{
    QDir dir(QDir(m_recovery).filePath(sessionId));
    if (snapshotNames(dir).isEmpty())
        dir.removeRecursively();
}

std::optional<RecoveryStore::PendingTicket>
RecoveryStore::beginPendingSave(const QString &destination, const QString &projectName) const
{
    if (!QDir().mkpath(m_pending))
        return std::nullopt;
    PendingTicket ticket;
    ticket.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QDir dir(m_pending);
    ticket.bundlePath = dir.filePath(ticket.id + QStringLiteral(".drift"));
    ticket.lock = std::make_unique<QLockFile>(dir.filePath(ticket.id + QStringLiteral(".lock")));
    ticket.lock->setStaleLockTime(0);
    if (!ticket.lock->tryLock(0))
        return std::nullopt;
    const QJsonObject note{{QStringLiteral("destination"), destination},
                           {QStringLiteral("projectName"), projectName},
                           {QStringLiteral("startedAt"), QDateTime::currentDateTime().toString(Qt::ISODate)},
                           {QStringLiteral("pid"), QCoreApplication::applicationPid()}};
    if (!writeAtomically(dir.filePath(ticket.id + QStringLiteral(".json")),
                         QJsonDocument(note).toJson(QJsonDocument::Compact)))
        return std::nullopt;
    return ticket;
}

void RecoveryStore::completePendingSave(const QString &id) const
{
    const QDir dir(m_pending);
    QFile::remove(dir.filePath(id + QStringLiteral(".drift")));
    QFile::remove(dir.filePath(id + QStringLiteral(".json")));
    QFile::remove(dir.filePath(id + QStringLiteral(".lock")));
}

void RecoveryStore::settlePendingSave(const QString &id) const
{
    const QString path = QDir(m_pending).filePath(id + QStringLiteral(".json"));
    QJsonObject note = readJson(path);
    if (note.isEmpty())
        return;
    note.insert(QStringLiteral("settled"), true);
    note.insert(QStringLiteral("settledAt"), QDateTime::currentDateTime().toString(Qt::ISODate));
    (void)writeAtomically(path, QJsonDocument(note).toJson(QJsonDocument::Compact));
}

void RecoveryStore::removePendingFor(const QString &destination) const
{
    const QDir dir(m_pending);
    const QStringList notes = dir.entryList({QStringLiteral("*.json")}, QDir::Files);
    for (const QString &note : notes) {
        const QString id = QFileInfo(note).completeBaseName();
        if (readJson(dir.filePath(note)).value(QStringLiteral("destination")).toString() != destination)
            continue;
        // One a running save still owns is not obsolete.
        if (!lockIsFree(dir.filePath(id + QStringLiteral(".lock"))))
            continue;
        completePendingSave(id);
    }
}

void RecoveryStore::sweepSettledPending() const
{
    const QDir dir(m_pending);
    const QStringList notes = dir.entryList({QStringLiteral("*.json")}, QDir::Files);
    const QDateTime staleBefore = QDateTime::currentDateTime().addDays(-kPendingKeepDays);
    for (const QString &note : notes) {
        const QJsonObject o = readJson(dir.filePath(note));
        if (!o.value(QStringLiteral("settled")).toBool())
            continue;
        const QDateTime at = QDateTime::fromString(o.value(QStringLiteral("settledAt")).toString(), Qt::ISODate);
        if (!at.isValid() || at < staleBefore)
            completePendingSave(QFileInfo(note).completeBaseName());
    }
}

Expected<RecoveryStore::CopyResult>
RecoveryStore::copyVerified(const QString &source,
                            const std::function<std::unique_ptr<QFile>(bool)> &open,
                            const std::function<bool(qint64, qint64)> &progress)
{
    constexpr qint64 kChunk = 1024 * 1024;
    QFile src(source);
    if (!src.open(QIODevice::ReadOnly))
        return std::unexpected(QCoreApplication::translate("RecoveryStore", "Couldn’t read the saved copy"));
    std::unique_ptr<QFile> dst = open(true);
    if (!dst)
        return std::unexpected(QCoreApplication::translate("RecoveryStore", "Could not write to the location you picked"));

    const qint64 total = src.size();
    qint64 done = 0;
    QCryptographicHash expected(QCryptographicHash::Sha256);
    for (QByteArray chunk = src.read(kChunk); !chunk.isEmpty(); chunk = src.read(kChunk)) {
        expected.addData(chunk);
        if (dst->write(chunk) != chunk.size())
            return std::unexpected(dst->errorString());
        done += chunk.size();
        if (progress && !progress(done, total))
            return std::unexpected(QCoreApplication::translate("RecoveryStore", "Cancelled"));
    }
    if (src.error() != QFile::NoError || done != total)
        return std::unexpected(src.errorString());
    // A cloud-backed provider commits the upload when the descriptor closes, so a failure can only
    // show up here.
    if (!dst->flush())
        return std::unexpected(dst->errorString());
    dst->close();
    if (dst->error() != QFile::NoError)
        return std::unexpected(dst->errorString());
    dst.reset();

    std::unique_ptr<QFile> back = open(false);
    if (!back)
        return CopyResult::Unverified;
    QCryptographicHash actual(QCryptographicHash::Sha256);
    qint64 read = 0;
    for (QByteArray chunk = back->read(kChunk); !chunk.isEmpty(); chunk = back->read(kChunk)) {
        actual.addData(chunk);
        read += chunk.size();
    }
    if (read != total || actual.result() != expected.result())
        return std::unexpected(QCoreApplication::translate(
            "RecoveryStore", "The saved file does not match what was written. Your project is safe in the recovery list."));
    return CopyResult::Verified;
}

} // namespace drift
