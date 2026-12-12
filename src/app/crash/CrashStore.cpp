#include "app/crash/CrashStore.h"

#include "core/base/Json.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <optional>

namespace drift::crash {

// Not in the anonymous namespace: Glaze's member-name reflection needs types with linkage.
struct CrashFile
{
    QString code;
    QString module;
    QString modulePath;
    QString moduleVersion;
    QString offset;
    QString appVersion;
    QString crashedAt;
    int uptimeSeconds = 0;
};

struct UploadState
{
    int attempts = 0;
    std::optional<bool> done;
};

namespace {

template <class T>
Expected<T> readJson(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return T{};
    auto parsed = drift::json::readTolerant<T>(file.readAll());
    if (!parsed) {
        qWarning().noquote() << "Could not read" << path << ":" << parsed.error();
        return std::unexpected(parsed.error());
    }
    return std::move(*parsed);
}

void writeJson(const QString &path, const UploadState &state)
{
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(drift::json::write(state));
}

void touch(const QString &path)
{
    QFile file(path);
    if (file.open(QIODevice::WriteOnly))
        file.close();
}

} // namespace

CrashInfo readCrashInfo(const QString &crashDir)
{
    const auto file = readJson<CrashFile>(crashDir + QStringLiteral("/crash.json")).value_or(CrashFile{});
    CrashInfo info;
    info.dir = crashDir;
    info.id = QFileInfo(crashDir).fileName();
    info.code = file.code;
    info.module = file.module;
    info.modulePath = file.modulePath;
    info.moduleVersion = file.moduleVersion;
    info.offset = file.offset;
    info.appVersion = file.appVersion;
    info.crashedAt = QDateTime::fromString(file.crashedAt, Qt::ISODate);
    info.uptimeSeconds = file.uptimeSeconds;
    return info;
}

CrashStore::CrashStore(const QString &root)
    : m_root(root)
{
}

void CrashStore::beginSession(qint64 pid) const
{
    QDir().mkpath(sessionsDir());
    touch(sessionsDir() + QLatin1Char('/') + QString::number(pid) + QStringLiteral(".running"));
}

void CrashStore::endSession(qint64 pid) const
{
    QFile::remove(sessionsDir() + QLatin1Char('/') + QString::number(pid) + QStringLiteral(".running"));
}

CrashStore::Startup CrashStore::scan(const std::function<bool(qint64)> &alive) const
{
    Startup result;

    const QFileInfoList markers = QDir(sessionsDir()).entryInfoList({QStringLiteral("*.running")}, QDir::Files);
    for (const QFileInfo &marker : markers) {
        if (alive(marker.baseName().toLongLong()))
            continue;
        QFile::remove(marker.absoluteFilePath());
        ++result.uncleanSessions;
    }

    const QFileInfoList dirs = QDir(crashesDir()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &dir : dirs) {
        if (QFile::exists(dir.absoluteFilePath() + QStringLiteral("/shown")))
            continue;
        const CrashInfo info = readCrashInfo(dir.absoluteFilePath());
        if (info.valid())
            result.crashes.append(info);
    }
    std::sort(result.crashes.begin(), result.crashes.end(),
              [](const CrashInfo &a, const CrashInfo &b) { return a.crashedAt > b.crashedAt; });
    return result;
}

void CrashStore::markShown(const CrashInfo &crash) const
{
    touch(crash.dir + QStringLiteral("/shown"));
}

int CrashStore::attempts(const CrashInfo &crash) const
{
    const auto state = readJson<UploadState>(crash.dir + QStringLiteral("/upload.json"));
    return state ? state->attempts : 0;
}

void CrashStore::recordAttempt(const CrashInfo &crash) const
{
    auto state = readJson<UploadState>(crash.dir + QStringLiteral("/upload.json"));
    if (!state)
        return;
    ++state->attempts;
    writeJson(crash.dir + QStringLiteral("/upload.json"), *state);
}

void CrashStore::markDone(const CrashInfo &crash) const
{
    auto state = readJson<UploadState>(crash.dir + QStringLiteral("/upload.json"));
    if (!state)
        return;
    state->done = true;
    writeJson(crash.dir + QStringLiteral("/upload.json"), *state);
}

bool CrashStore::finished(const CrashInfo &crash, const QDateTime &now) const
{
    const auto state = readJson<UploadState>(crash.dir + QStringLiteral("/upload.json"));
    if (!state)
        return false;
    if (state->done.value_or(false))
        return true;
    if (state->attempts >= kMaxUploadAttempts)
        return true;
    return crash.crashedAt.isValid() && crash.crashedAt.daysTo(now) >= kUploadGiveUpDays;
}

QList<CrashInfo> CrashStore::pendingUploads(const QDateTime &now) const
{
    QList<CrashInfo> pending;
    const QFileInfoList dirs = QDir(crashesDir()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &dir : dirs) {
        const CrashInfo info = readCrashInfo(dir.absoluteFilePath());
        if (info.valid() && !finished(info, now))
            pending.append(info);
    }
    std::sort(pending.begin(), pending.end(),
              [](const CrashInfo &a, const CrashInfo &b) { return a.crashedAt < b.crashedAt; });
    return pending;
}

void CrashStore::sweep(const QDateTime &now) const
{
    const QFileInfoList dirs = QDir(crashesDir()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &dir : dirs) {
        const CrashInfo info = readCrashInfo(dir.absoluteFilePath());
        const bool shown = QFile::exists(dir.absoluteFilePath() + QStringLiteral("/shown"));
        if (!info.valid() || (shown && finished(info, now)))
            QDir(dir.absoluteFilePath()).removeRecursively();
    }
}

} // namespace drift::crash
