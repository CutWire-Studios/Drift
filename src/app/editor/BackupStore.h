#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>

#include <optional>

namespace drift {

struct BackupEntry
{
    // The file name: <UTC yyyyMMddTHHmmsszzz>.<ext>. Pass it to read().
    QString id;
    QDateTime time;
    qint64 size = 0;
};

// The last saves of each project, under <AppData>/backups/<key>/. Files only; the payloads are
// opaque. Safe from any thread.
class BackupStore
{
public:
    static constexpr int kKeep = 10;

    explicit BackupStore(const QString &appDataDir);

    // Atomic. True when the backup is there: written, or skipped because the newest holds the same
    // bytes. False when writing failed.
    [[nodiscard]] bool write(const QString &key, const QByteArray &payload, const QString &extension) const;
    // Newest first.
    QList<BackupEntry> list(const QString &key) const;
    std::optional<QByteArray> read(const QString &key, const QString &id) const;
    void prune(const QString &key, int keep = kKeep) const;

private:
    QString m_root;
};

} // namespace drift
