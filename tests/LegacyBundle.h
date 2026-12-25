#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>

#include <zstd.h>

// Files in the DRIFTPRJ container, which Drift reads and no longer writes (ProjectBundle.h).

struct LegacyMedia
{
    QString originalPath;
    QString fileName;
    QByteArray bytes;
};

inline QByteArray legacyBundle(const QJsonObject &document, const QList<LegacyMedia> &media = {},
                               const QString &version = QStringLiteral("1.5.0"))
{
    const auto sha256 = [](const QByteArray &bytes) { return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256); };
    QJsonArray blobs;
    QJsonArray entries;
    QByteArray data;
    QByteArray hashes;
    for (const LegacyMedia &file : media) {
        entries.append(QJsonObject{{QStringLiteral("originalPath"), file.originalPath},
                                   {QStringLiteral("role"), QStringLiteral("source")},
                                   {QStringLiteral("storage"), QStringLiteral("embedded")},
                                   {QStringLiteral("fileName"), file.fileName},
                                   {QStringLiteral("blob"), blobs.size()}});
        blobs.append(QJsonObject{{QStringLiteral("offset"), data.size()},
                                 {QStringLiteral("storedSize"), file.bytes.size()},
                                 {QStringLiteral("size"), file.bytes.size()},
                                 {QStringLiteral("codec"), QStringLiteral("raw")}});
        data += file.bytes;
        hashes += sha256(file.bytes);
    }
    const QJsonObject project = document.contains(QStringLiteral("project"))
        ? document.value(QStringLiteral("project")).toObject()
        : document;
    const QByteArray manifest =
        QJsonDocument(QJsonObject{
                          {QStringLiteral("format"), QJsonObject{{QStringLiteral("version"), version}}},
                          {QStringLiteral("project"), QJsonObject{{QStringLiteral("id"), project.value(QStringLiteral("id"))}}},
                          {QStringLiteral("blobs"), blobs},
                          {QStringLiteral("media"), entries},
                          {QStringLiteral("document"), document},
                      })
            .toJson(QJsonDocument::Compact);
    QByteArray stored(qsizetype(ZSTD_compressBound(size_t(manifest.size()))), Qt::Uninitialized);
    stored.resize(qsizetype(ZSTD_compress(stored.data(), size_t(stored.size()), manifest.constData(), size_t(manifest.size()), 3)));

    const auto u32 = [](qsizetype value) {
        QByteArray out;
        for (int i = 0; i < 4; ++i)
            out.append(char((quint32(value) >> (8 * i)) & 0xff));
        return out;
    };
    return QByteArray("DRIFTPRJ") + u32(1) + u32(stored.size()) + u32(manifest.size()) + sha256(manifest) + stored + data + hashes;
}
