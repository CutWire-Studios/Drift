#include "engine/packages/procedurals/ProceduralTrust.h"
#include "core/storage/StorageManager.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#include <QStandardPaths>

namespace {

QMutex g_mutex;
QSet<QString> g_stored;
QSet<QString> g_unsaved; // accepted, but the file could not be written: until Drift quits
QString g_path;
qint64 g_size = -1;
QDateTime g_modified;

// Another Drift process may have added to the file.
void refreshLocked()
{
    const QFileInfo info(ProceduralTrust::storePath());
    const qint64 size = info.exists() ? info.size() : -1;
    const QDateTime modified = info.exists() ? info.lastModified() : QDateTime();
    if (info.filePath() == g_path && size == g_size && modified == g_modified)
        return;
    g_stored.clear();
    g_path = info.filePath();
    g_size = size;
    g_modified = modified;
    QFile file(g_path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QList<QByteArray> lines = file.readAll().split('\n');
    for (const QByteArray &line : lines) {
        if (const QByteArray hash = line.trimmed(); hash.size() == 64)
            g_stored.insert(QString::fromLatin1(hash));
    }
}

} // namespace

QString ProceduralTrust::storePath()
{
    return QDir(drift::storage::dir(drift::storage::Location::AppDataRoot)).filePath(QStringLiteral("trusted-scenes.txt"));
}

bool ProceduralTrust::isTrusted(const QString &contentHash)
{
    if (contentHash.isEmpty())
        return false;
    QMutexLocker lock(&g_mutex);
    refreshLocked();
    return g_stored.contains(contentHash) || g_unsaved.contains(contentHash);
}

void ProceduralTrust::trust(const QStringList &contentHashes)
{
    QMutexLocker lock(&g_mutex);
    refreshLocked();
    QByteArray lines;
    QStringList added;
    for (const QString &hash : contentHashes) {
        if (hash.isEmpty() || g_stored.contains(hash) || added.contains(hash))
            continue;
        added.append(hash);
        lines += hash.toLatin1() + '\n';
    }
    if (added.isEmpty())
        return;
    // Appended in one write, so two processes adding at once both keep their lines.
    const QString path = storePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Unbuffered)
        || file.write(lines) != lines.size()) {
        qWarning("ProceduralTrust: cannot write %s: %s", qPrintable(path), qPrintable(file.errorString()));
        for (const QString &hash : std::as_const(added))
            g_unsaved.insert(hash);
        return;
    }
    for (const QString &hash : std::as_const(added))
        g_stored.insert(hash);
    g_path.clear(); // the next look reads the file, other processes' lines included
}
