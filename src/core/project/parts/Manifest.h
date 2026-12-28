#pragma once

#include "core/base/Expected.h"
#include "core/project/parts/PartTypes.h"

#include <QByteArray>
#include <QDateTime>
#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>

// manifest.json, the first entry of a .drift file: what the file holds, with hashes.
namespace drift::parts {

struct ManifestFile
{
    QString path;
    qint64 size = 0;
    QString sha256; // lower-case hex

    static ManifestFile of(const QString &path, const QByteArray &bytes);
    bool matches(const QByteArray &bytes) const;
};

struct Manifest
{
    // Version of the container, not of the parts. A larger one is refused.
    static constexpr int kFormat = 1;

    QString app;
    QString appVersion;

    QString projectId;
    QString title;
    QString author;
    QString description;
    QDateTime createdAt;
    QDateTime modifiedAt;

    // Objects of the container layer, kept as JSON: core knows neither add-ons nor packed media.
    QJsonArray addons;
    QJsonArray media; // with path, size and sha256 for each embedded file
    QList<ManifestFile> parts;
};

QByteArray writeManifest(const Manifest &manifest);
// Tolerant: unknown keys are skipped and an entry that makes no sense is left out. Fails when it is not a
// manifest at all or of a newer container format.
[[nodiscard]] Expected<Manifest> readManifest(const QByteArray &bytes);

QList<ManifestFile> manifestFiles(const PartSet &parts);
// Moves the parts whose bytes are not what the manifest says out of `parts`. Returns every listed part that
// `parts` does not have (any more).
QStringList removeDamaged(PartSet &parts, const QList<ManifestFile> &listed);

} // namespace drift::parts
