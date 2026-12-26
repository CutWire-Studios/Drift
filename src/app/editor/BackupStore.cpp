#include "app/editor/BackupStore.h"
#include "core/storage/StorageManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimeZone>

#include <algorithm>
#include <functional>

namespace drift {
namespace {

const QString kTimeFormat = QStringLiteral("yyyyMMdd'T'HHmmsszzz");

QStringList backupNames(const QDir &dir)
{
    static const QRegularExpression re(QStringLiteral("^\\d{8}T\\d{9}\\.[A-Za-z0-9]+$"));
    QStringList names;
    const QStringList all = dir.entryList(QDir::Files);
    for (const QString &name : all) {
        if (re.match(name).hasMatch())
            names.append(name);
    }
    std::sort(names.begin(), names.end(), std::greater<QString>());
    return names;
}

} // namespace

BackupStore::BackupStore(const QString &appDataDir)
    : m_root(QDir(appDataDir).filePath(drift::storage::subfolder(drift::storage::Location::Backups)))
{
}

bool BackupStore::write(const QString &key, const QByteArray &payload, const QString &extension) const
{
    if (key.isEmpty())
        return false;
    const QDir dir(QDir(m_root).filePath(key));
    if (!QDir().mkpath(dir.path()))
        return false;

    const QStringList names = backupNames(dir);
    if (!names.isEmpty()) {
        QFile newest(dir.filePath(names.constFirst()));
        if (newest.open(QIODevice::ReadOnly) && newest.size() == payload.size() && newest.readAll() == payload)
            return true;
    }

    // Two saves can land in one millisecond; the name must still sort after the newest.
    QDateTime when = QDateTime::currentDateTimeUtc();
    QString name = when.toString(kTimeFormat) + QLatin1Char('.') + extension;
    while (!names.isEmpty() && name <= names.constFirst()) {
        when = when.addMSecs(1);
        name = when.toString(kTimeFormat) + QLatin1Char('.') + extension;
    }

    QSaveFile out(dir.filePath(name));
    if (!out.open(QIODevice::WriteOnly))
        return false;
    if (out.write(payload) != payload.size()) {
        out.cancelWriting();
        return false;
    }
    if (!out.commit())
        return false;
    prune(key);
    return true;
}

QList<BackupEntry> BackupStore::list(const QString &key) const
{
    QList<BackupEntry> entries;
    const QDir dir(QDir(m_root).filePath(key));
    const QStringList names = backupNames(dir);
    for (const QString &name : names) {
        BackupEntry entry;
        entry.id = name;
        entry.time = QDateTime::fromString(name.left(name.indexOf(QLatin1Char('.'))), kTimeFormat);
        entry.time.setTimeZone(QTimeZone::UTC);
        entry.size = QFileInfo(dir.filePath(name)).size();
        entries.append(entry);
    }
    return entries;
}

std::optional<QByteArray> BackupStore::read(const QString &key, const QString &id) const
{
    // The id is a file name this store made; anything with a separator is not one.
    if (id.contains(QLatin1Char('/')) || id.contains(QLatin1Char('\\')) || id.contains(QStringLiteral("..")))
        return std::nullopt;
    QFile file(QDir(m_root).filePath(key + QLatin1Char('/') + id));
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    return file.readAll();
}

void BackupStore::prune(const QString &key, int keep) const
{
    const QDir dir(QDir(m_root).filePath(key));
    const QStringList names = backupNames(dir);
    for (qsizetype i = keep; i < names.size(); ++i)
        QFile::remove(dir.filePath(names.at(i)));
}

} // namespace drift
