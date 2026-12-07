#include "core/interchange/ZipEntries.h"

#include "core/base/ZipArchive.h"

#include <QFile>
#include <QObject>

namespace drift::interchange {

QStringList zipEntryNames(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QStringList names;
    for (const zip::Entry &entry : zip::readEntries(file).value_or(QList<zip::Entry>()))
        names.append(entry.path);
    return names;
}

Expected<QList<ZipEntryData>> readZipEntries(const QString &path,
                                             const std::function<bool(const QString &name)> &wanted)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(QObject::tr("Cannot open file: %1").arg(path));
    }

    const auto zipEntries = zip::readEntries(file);
    if (!zipEntries)
        return std::unexpected(zipEntries.error());
    const QList<zip::Entry> &entries = *zipEntries;
    if (entries.isEmpty())
        return std::unexpected(QObject::tr("ZIP archive is empty"));

    QList<ZipEntryData> out;
    for (const zip::Entry &entry : entries) {
        if (entry.isDir || !wanted(entry.path))
            continue;

        QByteArray data;
        if (zip::extractEntry(file, entry, data))
            out.append({entry.path, data});
    }
    return out;
}

} // namespace drift::interchange
