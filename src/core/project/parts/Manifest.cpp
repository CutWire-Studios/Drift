#include "core/project/parts/Manifest.h"

#include "core/project/folder/ProjectFolder.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>

namespace drift::parts {

namespace {

QString dateText(const QDateTime &date)
{
    return date.isValid() ? date.toUTC().toString(Qt::ISODateWithMs) : QString();
}

QDateTime dateFrom(const QJsonValue &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

} // namespace

ManifestFile ManifestFile::of(const QString &path, const QByteArray &bytes)
{
    return {path, qint64(bytes.size()),
            QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())};
}

bool ManifestFile::matches(const QByteArray &bytes) const
{
    return bytes.size() == size && of(path, bytes).sha256 == sha256;
}

QByteArray writeManifest(const Manifest &manifest)
{
    QJsonArray parts;
    for (const ManifestFile &file : manifest.parts) {
        parts.append(QJsonObject{{QStringLiteral("path"), file.path},
                                 {QStringLiteral("size"), file.size},
                                 {QStringLiteral("sha256"), file.sha256}});
    }
    return projdir::canonicalJson(QJsonObject{
        {QStringLiteral("format"), Manifest::kFormat},
        {QStringLiteral("app"), manifest.app},
        {QStringLiteral("appVersion"), manifest.appVersion},
        {QStringLiteral("project"),
         QJsonObject{{QStringLiteral("id"), manifest.projectId},
                     {QStringLiteral("title"), manifest.title},
                     {QStringLiteral("author"), manifest.author},
                     {QStringLiteral("description"), manifest.description},
                     {QStringLiteral("createdAt"), dateText(manifest.createdAt)},
                     {QStringLiteral("modifiedAt"), dateText(manifest.modifiedAt)}}},
        {QStringLiteral("addons"), manifest.addons},
        {QStringLiteral("parts"), parts},
        {QStringLiteral("media"), manifest.media},
    });
}

Expected<Manifest> readManifest(const QByteArray &bytes)
{
    const QJsonObject root = QJsonDocument::fromJson(bytes).object();
    const int format = root.value(QStringLiteral("format")).toInt();
    if (format < 1)
        return std::unexpected(QCoreApplication::translate("Project", "The project's manifest cannot be read."));
    if (format > Manifest::kFormat) {
        return std::unexpected(QCoreApplication::translate(
            "Project", "This project was saved by a newer version of Drift. Update Drift to open it."));
    }
    Manifest manifest;
    manifest.app = root.value(QStringLiteral("app")).toString();
    manifest.appVersion = root.value(QStringLiteral("appVersion")).toString();
    const QJsonObject project = root.value(QStringLiteral("project")).toObject();
    manifest.projectId = project.value(QStringLiteral("id")).toString();
    manifest.title = project.value(QStringLiteral("title")).toString();
    manifest.author = project.value(QStringLiteral("author")).toString();
    manifest.description = project.value(QStringLiteral("description")).toString();
    manifest.createdAt = dateFrom(project.value(QStringLiteral("createdAt")));
    manifest.modifiedAt = dateFrom(project.value(QStringLiteral("modifiedAt")));
    const auto objects = [&root](const QString &key) {
        QJsonArray out;
        for (const QJsonValue &value : root.value(key).toArray()) {
            if (value.isObject())
                out.append(value);
        }
        return out;
    };
    manifest.addons = objects(QStringLiteral("addons"));
    manifest.media = objects(QStringLiteral("media"));
    for (const QJsonValue &value : objects(QStringLiteral("parts"))) {
        const QJsonObject file = value.toObject();
        const QString path = file.value(QStringLiteral("path")).toString();
        if (!path.isEmpty())
            manifest.parts.append({path, file.value(QStringLiteral("size")).toInteger(-1),
                                   file.value(QStringLiteral("sha256")).toString()});
    }
    return manifest;
}

QList<ManifestFile> manifestFiles(const PartSet &parts)
{
    QList<ManifestFile> files;
    files.reserve(parts.size());
    for (auto it = parts.constBegin(); it != parts.constEnd(); ++it)
        files.append(ManifestFile::of(it.key(), it.value()));
    return files;
}

QStringList removeDamaged(PartSet &parts, const QList<ManifestFile> &listed)
{
    QStringList missing;
    for (const ManifestFile &file : listed) {
        const auto it = parts.constFind(file.path);
        if (it != parts.cend() && file.matches(*it))
            continue;
        parts.remove(file.path);
        missing.append(file.path);
    }
    return missing;
}

} // namespace drift::parts
