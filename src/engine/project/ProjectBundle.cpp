#include "engine/project/ProjectBundle.h"

#include "core/base/Json.h"
#include "core/base/ZipArchive.h"
#include "core/project/media/ImageSequence.h"
#include "core/project/parts/Manifest.h"
#include "core/project/parts/SaveParts.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDebug>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <zstd.h>

#include <algorithm>
#include <filesystem>
#include <optional>

#ifdef Q_OS_WIN
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

template <>
struct glz::meta<drift::bundle::AddonRef>
{
    using T = drift::bundle::AddonRef;
    static constexpr auto value = glz::object(
        "fontFamilies",
        glz::custom<[](T &self, const QStringList &in) { self.fontFamilies = in; },
                    [](const T &self) -> std::optional<QStringList> {
                        if (self.fontFamilies.isEmpty())
                            return std::nullopt;
                        return self.fontFamilies;
                    }>,
        "id", &T::id, "kinds", &T::kinds, "name", &T::name, "version", &T::version);
};

namespace drift::bundle {
namespace {

constexpr char kMagic[8] = {'D', 'R', 'I', 'F', 'T', 'P', 'R', 'J'};
constexpr quint32 kContainerVersion = 1;
constexpr int kHeaderSize = 52; // magic + containerVersion + 2 lengths + manifest digest
constexpr int kDigestSize = 32;
constexpr qint64 kChunkSize = 1 << 20;
// A zstd blob is decompressed in one shot, so its raw size is an allocation an untrusted file
// controls. Anything above this is stored raw instead, and rejected on read.
constexpr quint64 kMaxCompressedBlobSize = 256ull * 1024 * 1024;

quint32 readU32(const char *p)
{
    const auto *b = reinterpret_cast<const quint8 *>(p);
    return quint32(b[0]) | (quint32(b[1]) << 8) | (quint32(b[2]) << 16) | (quint32(b[3]) << 24);
}

// The extraction directory is joined with these, so a bundle must not be able to name anything
// outside it.
bool safeFileName(const QString &name)
{
    if (name.isEmpty() || name.size() > 255)
        return false;
    if (name == QLatin1String(".") || name == QLatin1String(".."))
        return false;
    return !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\'))
           && !name.contains(QLatin1Char(':'));
}

bool safeRelativePath(const QString &path)
{
    if (path.size() > 4096)
        return false;
    const QStringList segments = path.split(QLatin1Char('/'));
    return std::all_of(segments.begin(), segments.end(), safeFileName);
}

// An image sequence has no file at its recorded path: its first frame stands in for it, and its
// "folder name" comes from the pattern rather than the "#start=..&fps=.." suffix.
QString documentFile(const QString &path)
{
    const auto sequence = parseImageSequencePath(path);
    return sequence ? sequence->pattern : path;
}

// The folder a document's files land in. A sequence's pattern must stay the only '%d' in the path.
QString documentFolderName(const QString &path)
{
    const auto sequence = parseImageSequencePath(path);
    return sequence ? imageSequenceFolderName(*sequence) : QFileInfo(path).completeBaseName();
}

QString backingFile(const QString &path)
{
    const auto sequence = parseImageSequencePath(path);
    return sequence ? imageSequenceFramePath(*sequence, sequence->start) : path;
}

bool isSequenceEntry(const MediaEntry &entry)
{
    return entry.resourceOf.isEmpty() && isImageSequencePath(entry.originalPath);
}

// `used` holds case-folded names: "A.mp4" and "a.mp4" are one file once unpacked on Windows or macOS.
QString uniqueName(const QFileInfo &info, const QSet<QString> &used)
{
    QString name = info.fileName();
    if (name.isEmpty())
        name = QStringLiteral("media");
    // Two clips can carry the same basename from different directories.
    if (used.contains(name.toCaseFolded())) {
        const QString base = info.completeBaseName();
        const QString suffix = info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix();
        int n = 2;
        do {
            name = QStringLiteral("%1-%2%3").arg(base).arg(n++).arg(suffix);
        } while (used.contains(name.toCaseFolded()));
    }
    return name;
}

// Already-compressed media gains nothing from zstd and costs a full CPU pass over gigabytes, so
// only text and uncompressed formats are worth it.
bool shouldCompress(MediaRole role, const QString &path, quint64 size)
{
    if (size > kMaxCompressedBlobSize)
        return false;
    if (role == MediaRole::FaceTrack)
        return true;
    static const QSet<QString> kCompressible = {
        QStringLiteral("json"), QStringLiteral("txt"),  QStringLiteral("srt"),
        QStringLiteral("vtt"),  QStringLiteral("xml"),  QStringLiteral("svg"),
        QStringLiteral("wav"),  QStringLiteral("aiff"), QStringLiteral("bmp"),
        QStringLiteral("lua"),  QStringLiteral("glsl"), QStringLiteral("vert"),
        QStringLiteral("frag"),
    };
    return kCompressible.contains(QFileInfo(path).suffix().toLower());
}

// The project's packages unpack into this folder, beside the media; no media may land in it.
bool inPackageFolder(const QString &fileName)
{
    return fileName.section(QLatin1Char('/'), 0, 0).startsWith(ProceduralPackageStore::folderName(), Qt::CaseInsensitive);
}

// The Package entries as a whole: "procedurals/<folder>/<file>", each part a name a package may use.
[[nodiscard]] Expected<> checkPackageEntries(const QList<MediaEntry> &media, const QList<quint64> &blobSizes)
{
    QHash<QString, std::pair<int, quint64>> packages;
    for (const MediaEntry &entry : media) {
        if (entry.role != MediaRole::Package || !entry.embedded)
            continue;
        if (!ProceduralPackageStore::isPackagePath(entry.fileName))
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "unsafe file name in project: %1")
                                       .arg(entry.fileName));
        auto &[files, bytes] = packages[entry.fileName.section(QLatin1Char('/'), 1, 1).toCaseFolded()];
        ++files;
        bytes += blobSizes.at(entry.blob);
        if (packages.size() > ProceduralPackageStore::kMaxPackages || files > ProceduralPackageStore::kMaxPackageFiles
            || bytes > quint64(ProceduralPackageStore::kMaxPackageBytes))
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "the 3D scene packages in this project are too large"));
    }
    return {};
}

struct BlobRecord
{
    QString path;       // ZIP only: the entry
    QString hash;       // ZIP: hex SHA-256 of files the manifest has one for. DRIFTPRJ: of every blob
    quint64 offset = 0; // DRIFTPRJ only, relative to the blob region
    quint64 storedSize = 0;
    quint64 size = 0;
    bool compressed = false;
};

// One stored file of a bundle being written.
struct BlobSource
{
    QString path;       // the ZIP entry
    QString sourcePath; // read from here when `data` is empty
    QByteArray data;
    qint64 size = 0;
    bool deflate = false;
};

QJsonObject addonToJson(const AddonRef &addon)
{
    return QJsonDocument::fromJson(drift::json::write(addon)).object();
}

Expected<AddonRef> addonFromJson(const QJsonObject &object)
{
    Expected<AddonRef> addon = drift::json::read<AddonRef>(QJsonDocument(object).toJson(QJsonDocument::Compact));
    if (!addon)
        qWarning().noquote() << "Unreadable addon record:" << addon.error();
    return addon;
}

// Long-distance matching lets the encoder see across a whole history of near-identical project
// states. The window stops at 2^27, the decoder's default ceiling, so no reader needs to opt in.
QByteArray compressBytes(const QByteArray &raw, int level, bool longRange = false)
{
    ZSTD_CCtx *ctx = ZSTD_createCCtx();
    if (!ctx)
        return {};
    ZSTD_CCtx_setParameter(ctx, ZSTD_c_compressionLevel, level);
    if (longRange) {
        int windowLog = 10;
        while (windowLog < 27 && (qint64(1) << windowLog) < raw.size())
            ++windowLog;
        ZSTD_CCtx_setParameter(ctx, ZSTD_c_windowLog, windowLog);
        ZSTD_CCtx_setParameter(ctx, ZSTD_c_enableLongDistanceMatching, 1);
    }
    const size_t bound = ZSTD_compressBound(size_t(raw.size()));
    QByteArray out(qsizetype(bound), Qt::Uninitialized);
    const size_t written =
        ZSTD_compress2(ctx, out.data(), bound, raw.constData(), size_t(raw.size()));
    ZSTD_freeCCtx(ctx);
    if (ZSTD_isError(written))
        return {};
    out.resize(qsizetype(written));
    return out;
}

[[nodiscard]] Expected<> decompressBytes(const QByteArray &stored, quint64 rawSize, QByteArray *out)
{
    QByteArray raw(qsizetype(rawSize), Qt::Uninitialized);
    const size_t written = ZSTD_decompress(raw.data(), size_t(rawSize), stored.constData(),
                                           size_t(stored.size()));
    if (ZSTD_isError(written) || written != size_t(rawSize))
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "compressed block is corrupt"));
    *out = raw;
    return {};
}

// Skip one JSON value starting at i. i advances past it. Strings, numbers and the literals are
// copied through unchanged, which is what keeps a spliced document byte-identical on read.
bool skipJsonValue(const QByteArray &json, qsizetype &i)
{
    const qsizetype n = json.size();
    if (i >= n)
        return false;
    const char c = json.at(i);
    if (c == '"') {
        ++i;
        bool escape = false;
        for (; i < n; ++i) {
            const char ch = json.at(i);
            if (escape) {
                escape = false;
                continue;
            }
            if (ch == '\\') {
                escape = true;
                continue;
            }
            if (ch == '"') {
                ++i;
                return true;
            }
        }
        return false;
    }
    if (c == '{' || c == '[') {
        const char close = c == '{' ? '}' : ']';
        int depth = 0;
        bool inString = false;
        bool escape = false;
        for (; i < n; ++i) {
            const char ch = json.at(i);
            if (inString) {
                if (escape)
                    escape = false;
                else if (ch == '\\')
                    escape = true;
                else if (ch == '"')
                    inString = false;
                continue;
            }
            if (ch == '"')
                inString = true;
            else if (ch == c)
                ++depth;
            else if (ch == close) {
                --depth;
                if (depth == 0) {
                    ++i;
                    return true;
                }
            }
        }
        return false;
    }
    if (json.mid(i, 4) == "true") {
        i += 4;
        return true;
    }
    if (json.mid(i, 5) == "false") {
        i += 5;
        return true;
    }
    if (json.mid(i, 4) == "null") {
        i += 4;
        return true;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        ++i;
        while (i < n) {
            const char ch = json.at(i);
            if ((ch >= '0' && ch <= '9') || ch == '+' || ch == '-' || ch == '.' || ch == 'e' || ch == 'E')
                ++i;
            else
                break;
        }
        return true;
    }
    return false;
}

// The raw bytes of a top-level member, so a document stored by splicing is returned unchanged.
QByteArray rawObjectMember(const QByteArray &json, const QByteArray &quotedKey)
{
    qsizetype i = 0;
    const qsizetype n = json.size();
    const auto skipWs = [&] {
        while (i < n && (json.at(i) == ' ' || json.at(i) == '\n' || json.at(i) == '\r' || json.at(i) == '\t'))
            ++i;
    };
    skipWs();
    if (i >= n || json.at(i) != '{')
        return {};
    ++i;
    while (i < n) {
        skipWs();
        if (i < n && json.at(i) == '}')
            return {};
        if (i >= n || json.at(i) != '"')
            return {};
        const qsizetype keyStart = i;
        if (!skipJsonValue(json, i))
            return {};
        const QByteArray key = json.mid(keyStart, i - keyStart);
        skipWs();
        if (i >= n || json.at(i) != ':')
            return {};
        ++i;
        skipWs();
        const qsizetype valueStart = i;
        if (!skipJsonValue(json, i))
            return {};
        if (key == quotedKey)
            return json.mid(valueStart, i - valueStart);
        skipWs();
        if (i < n && json.at(i) == ',') {
            ++i;
            continue;
        }
        break;
    }
    return {};
}

MediaEntry mediaEntryFromJson(const QJsonObject &object)
{
    MediaEntry entry;
    entry.originalPath = object.value(QStringLiteral("originalPath")).toString();
    entry.fileName = object.value(QStringLiteral("fileName")).toString();
    entry.role = mediaRoleFromString(object.value(QStringLiteral("role")).toString());
    entry.embedded = object.value(QStringLiteral("storage")).toString() == QLatin1String("embedded");
    entry.resourceOf = object.value(QStringLiteral("resourceOf")).toString();
    entry.family = object.value(QStringLiteral("family")).toString();
    entry.weight = object.value(QStringLiteral("weight")).toInt(400);
    entry.italic = object.value(QStringLiteral("italic")).toBool();
    entry.fontSource = object.value(QStringLiteral("fontSource")).toString();
    entry.ttcIndex = object.value(QStringLiteral("ttcIndex")).toInt();
    return entry;
}

// The DRIFTPRJ container. Reads the header and manifest, verifies the manifest digest, and parses both the info and the
// blob table. `blobRegion` is where blob offsets are measured from.
[[nodiscard]] Expected<> readLegacy(QIODevice *file, BundleInfo *info, QList<BlobRecord> *blobs, qint64 *blobRegion)
{
    file->seek(0);
    const QByteArray header = file->read(kHeaderSize);
    if (header.size() != kHeaderSize)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "file is too short to be a Drift project"));
    if (memcmp(header.constData(), kMagic, sizeof(kMagic)) != 0)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "not a Drift project (bad magic)"));
    if (readU32(header.constData() + 8) != kContainerVersion)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "unsupported container revision"));

    const quint32 storedSize = readU32(header.constData() + 12);
    const quint32 rawSize = readU32(header.constData() + 16);
    if (storedSize == 0 || storedSize > kMaxStoredSize || rawSize > kMaxDecompressedSize)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "project manifest has an implausible size"));
    const QByteArray expectedDigest = header.mid(20, kDigestSize);

    const QByteArray stored = file->read(storedSize);
    if (stored.size() != qsizetype(storedSize))
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "project file is truncated"));
    *blobRegion = kHeaderSize + qint64(storedSize);

    QByteArray manifestJson;
    if (const auto r = decompressBytes(stored, rawSize, &manifestJson); !r)
        return r;
    if (QCryptographicHash::hash(manifestJson, QCryptographicHash::Sha256) != expectedDigest)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "project manifest is corrupt"));

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(manifestJson, &parseError);
    if (!document.isObject())
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "project manifest is not valid JSON: %1")
                               .arg(parseError.errorString()));
    const QJsonObject root = document.object();

    const QJsonObject format = root.value(QStringLiteral("format")).toObject();
    info->formatVersion = format.value(QStringLiteral("version")).toString();
    info->appVersion = format.value(QStringLiteral("appVersion")).toString();
    const int major = info->formatVersion.section(QLatin1Char('.'), 0, 0).toInt();
    if (major <= 0)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "project manifest has no format version"));
    if (major > kFormatMajor) {
        return std::unexpected(QCoreApplication::translate(
                               "ProjectBundle",
                               "this project was saved by a newer version of Drift "
                               "(format %1) — update to open it")
                               .arg(info->formatVersion));
    }

    const QJsonObject project = root.value(QStringLiteral("project")).toObject();
    info->projectId = project.value(QStringLiteral("id")).toString();
    info->title = project.value(QStringLiteral("title")).toString();
    info->author = project.value(QStringLiteral("author")).toString();
    info->description = project.value(QStringLiteral("description")).toString();
    info->createdAt =
        QDateTime::fromString(project.value(QStringLiteral("createdAt")).toString(), Qt::ISODate);
    info->modifiedAt =
        QDateTime::fromString(project.value(QStringLiteral("modifiedAt")).toString(), Qt::ISODate);

    for (const QJsonValue &value : root.value(QStringLiteral("addons")).toArray()) {
        if (!value.isObject())
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "project manifest has an addon that is not an object"));
        auto addon = addonFromJson(value.toObject());
        if (!addon)
            return std::unexpected(addon.error());
        info->addons.append(std::move(*addon));
    }

    // Entries are contiguous and ascending: extraction walks the file forward.
    quint64 expectedOffset = 0;
    for (const QJsonValue &value : root.value(QStringLiteral("blobs")).toArray()) {
        const QJsonObject object = value.toObject();
        BlobRecord blob;
        blob.offset = quint64(object.value(QStringLiteral("offset")).toDouble());
        blob.storedSize = quint64(object.value(QStringLiteral("storedSize")).toDouble());
        blob.size = quint64(object.value(QStringLiteral("size")).toDouble());
        blob.compressed =
            object.value(QStringLiteral("codec")).toString() == QLatin1String("zstd");
        if (blob.offset != expectedOffset)
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "project blob table is not contiguous"));
        if (blob.compressed && blob.size > kMaxCompressedBlobSize)
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "project blob table is implausible"));
        expectedOffset += blob.storedSize;
        blobs->append(blob);
    }

    for (const QJsonValue &value : root.value(QStringLiteral("media")).toArray()) {
        const QJsonObject object = value.toObject();
        MediaEntry entry = mediaEntryFromJson(object);
        entry.blob = object.value(QStringLiteral("blob")).toInt(-1);
        if (entry.embedded) {
            if (entry.blob < 0 || entry.blob >= blobs->size())
                return std::unexpected(QCoreApplication::translate("ProjectBundle", "project media entry names no blob"));
            if (!safeRelativePath(entry.fileName))
                return std::unexpected(QCoreApplication::translate("ProjectBundle", "unsafe file name in project: %1")
                                       .arg(entry.fileName));
            info->embeddedBytes += blobs->at(entry.blob).size;
        }
        info->media.append(entry);
    }

    info->document = rawObjectMember(manifestJson, QByteArrayLiteral("\"document\""));
    if (info->document.isEmpty() || info->document == "{}")
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "project file contains no timeline"));

    // The trailer must account for exactly one digest per blob.
    const qint64 hashesAt = *blobRegion + qint64(expectedOffset);
    const qint64 hashesSize = qint64(blobs->size()) * kDigestSize;
    if (file->size() != hashesAt + hashesSize)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "project file is truncated or has trailing data"));
    file->seek(hashesAt);
    const QByteArray hashes = file->read(hashesSize);
    if (hashes.size() != hashesSize)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "project file is truncated"));
    for (qsizetype i = 0; i < blobs->size(); ++i)
        (*blobs)[i].hash = QString::fromLatin1(hashes.mid(i * kDigestSize, kDigestSize).toHex());

    return {};
}

const QString kManifestPath = QStringLiteral("manifest.json");
const QString kMirror = QStringLiteral("mirror/");
const QString kHistory = QStringLiteral("history/");
const QString kMedia = QStringLiteral("media/");

QString notAProject()
{
    return QCoreApplication::translate("ProjectBundle", "This is not a Drift project file, or it is damaged beyond reading.");
}

// The ZIP container, read as far as it can be: every entry is looked up in the central directory, and in
// a scan of the local headers when that fails. The scan reads the whole file, so it only happens then.
class ZipReader
{
public:
    explicit ZipReader(QIODevice &file) : m_file(file) {}

    // Finds the entries and the manifest. Fails when this is no project, or one of a newer container.
    Expected<> open()
    {
        bool complete = false;
        if (const auto entries = zip::readEntries(m_file, &complete)) {
            for (const zip::Entry &entry : *entries)
                m_entries.insert(entry.path, entry);
        }
        indexDamaged = !complete;

        QByteArray bytes;
        if (!readAt(m_entries, kManifestPath, &bytes)) {
            indexDamaged = true;
            // It is the first entry, so a file cut short still has it without a scan.
            zip::Entry first;
            qsizetype length = 0;
            m_file.seek(0);
            const bool atStart = zip::detail::decodeLocalHeader(m_file.read(256), &first, &length)
                && first.path == kManifestPath && zip::extractEntry(m_file, first, bytes, qint64(kMaxDecompressedSize));
            if (!atStart && !readAt(m_entries, kMirror + kManifestPath, &bytes) && !read(kManifestPath, &bytes)
                && !read(kMirror + kManifestPath, &bytes)) {
                const QStringList found = paths();
                if (std::none_of(found.begin(), found.end(), [](const QString &path) { return !parts::partTypeForPath(path).isEmpty(); }))
                    return std::unexpected(notAProject());
                return {};
            }
        }
        auto read = parts::readManifest(bytes);
        if (!read)
            return std::unexpected(read.error());
        manifest = std::move(*read);
        hasManifest = true;
        return {};
    }

    // From the central directory only.
    bool readListed(const QString &path, QByteArray *out, qint64 maxSize = qint64(kMaxDecompressedSize))
    {
        return readAt(m_entries, path, out, maxSize);
    }
    bool read(const QString &path, QByteArray *out, qint64 maxSize = qint64(kMaxDecompressedSize))
    {
        return readListed(path, out, maxSize) || readAt(scanned(), path, out, maxSize);
    }

    // The entries `path` may be read from, best first.
    QList<zip::Entry> candidates(const QString &path, bool scan)
    {
        QList<zip::Entry> out;
        const QHash<QString, zip::Entry> &entries = scan ? scanned() : m_entries;
        if (const auto it = entries.constFind(path); it != entries.cend())
            out.append(*it);
        return out;
    }

    QStringList paths()
    {
        QSet<QString> all(m_entries.keyBegin(), m_entries.keyEnd());
        if (indexDamaged) {
            const QHash<QString, zip::Entry> &more = scanned();
            all.unite(QSet<QString>(more.keyBegin(), more.keyEnd()));
        }
        QStringList sorted(all.begin(), all.end());
        sorted.sort();
        return sorted;
    }

    parts::Manifest manifest;
    bool hasManifest = false;
    bool indexDamaged = false; // the central directory or the manifest had to be done without

private:
    bool readAt(const QHash<QString, zip::Entry> &entries, const QString &path, QByteArray *out,
                qint64 maxSize = qint64(kMaxDecompressedSize))
    {
        const auto it = entries.constFind(path);
        return it != entries.cend() && !it->isDir && zip::extractEntry(m_file, *it, *out, maxSize);
    }

    const QHash<QString, zip::Entry> &scanned()
    {
        if (!m_didScan) {
            m_didScan = true;
            for (const zip::Entry &entry : zip::scanEntries(m_file))
                m_scanned.insert(entry.path, entry);
        }
        return m_scanned;
    }

    QIODevice &m_file;
    QHash<QString, zip::Entry> m_entries;
    QHash<QString, zip::Entry> m_scanned;
    bool m_didScan = false;
};

StoredParts partsOf(ZipReader &zip)
{
    StoredParts out;
    out.manifest = zip.manifest;
    out.indexDamaged = zip.indexDamaged;

    QList<parts::ManifestFile> listed = zip.manifest.parts;
    if (!zip.hasManifest) {
        // Without it there is nothing to compare with but the CRCs, and every name found counts.
        QSet<QString> names;
        for (QString path : zip.paths()) {
            if (path.startsWith(kMirror))
                path.remove(0, kMirror.size());
            if (path.endsWith(QLatin1String(".json")) && path != kManifestPath && !path.startsWith(kMedia)
                && !path.startsWith(ProceduralPackageStore::folderName() + QLatin1Char('/')) && !names.contains(path)) {
                names.insert(path);
                listed.append({path, -1, {}});
            }
        }
    }

    // The sizes come from the file, so together they may not ask for more than a project can be.
    qint64 budget = qint64(kMaxDecompressedSize);
    const auto sound = [&](const parts::ManifestFile &file, const QByteArray &bytes) {
        return !zip.hasManifest || file.matches(bytes);
    };
    for (const parts::ManifestFile &file : std::as_const(listed)) {
        QByteArray bytes;
        if (zip.readListed(file.path, &bytes, budget) && sound(file, bytes)) {
            budget -= bytes.size();
            out.parts.insert(file.path, bytes);
            continue;
        }
        const QString mirror = kMirror + file.path;
        if (zip.readListed(mirror, &bytes, budget) && sound(file, bytes)) {
            budget -= bytes.size();
            out.mirror.insert(file.path, bytes);
        } else if (zip.read(file.path, &bytes, budget) && sound(file, bytes)) {
            budget -= bytes.size();
            out.parts.insert(file.path, bytes);
            continue;
        } else if (zip.read(mirror, &bytes, budget) && sound(file, bytes)) {
            budget -= bytes.size();
            out.mirror.insert(file.path, bytes);
        }
        out.damaged.append(file.path);
    }
    return out;
}

// What the DRIFTPRJ manifest and the ZIP one have in common, for the callers that ask about media.
[[nodiscard]] Expected<> infoOf(ZipReader &zip, BundleInfo *info, QList<BlobRecord> *blobs)
{
    info->appVersion = zip.manifest.appVersion;
    info->projectId = zip.manifest.projectId;
    info->title = zip.manifest.title;
    info->author = zip.manifest.author;
    info->description = zip.manifest.description;
    info->createdAt = zip.manifest.createdAt;
    info->modifiedAt = zip.manifest.modifiedAt;
    if (!zip.hasManifest) {
        QByteArray bytes;
        const QString path = QStringLiteral("project.json");
        if (zip.read(path, &bytes) || zip.read(kMirror + path, &bytes)) {
            const QJsonObject project = QJsonDocument::fromJson(bytes).object();
            info->projectId = project.value(QStringLiteral("id")).toString();
            info->title = project.value(QStringLiteral("projectName")).toString();
        }
    }
    for (const QJsonValue &value : std::as_const(zip.manifest.addons)) {
        // One that cannot be read only costs the offer to install it.
        if (auto addon = addonFromJson(value.toObject()))
            info->addons.append(std::move(*addon));
    }
    QHash<QString, int> blobByPath;
    for (const QJsonValue &value : std::as_const(zip.manifest.media)) {
        const QJsonObject object = value.toObject();
        MediaEntry entry = mediaEntryFromJson(object);
        if (entry.embedded) {
            if (!safeRelativePath(entry.fileName))
                return std::unexpected(QCoreApplication::translate("ProjectBundle", "unsafe file name in project: %1")
                                       .arg(entry.fileName));
            const QString path = object.value(QStringLiteral("path")).toString();
            const auto known = blobByPath.constFind(path);
            if (known == blobByPath.cend()) {
                BlobRecord blob;
                blob.path = path;
                blob.hash = object.value(QStringLiteral("sha256")).toString();
                blob.size = quint64(qMax<qint64>(0, object.value(QStringLiteral("size")).toInteger()));
                blobByPath.insert(path, int(blobs->size()));
                entry.blob = int(blobs->size());
                blobs->append(blob);
            } else {
                entry.blob = *known;
            }
            info->embeddedBytes += blobs->at(entry.blob).size;
        }
        info->media.append(entry);
    }
    return {};
}

bool isLegacy(QIODevice &file)
{
    file.seek(0);
    return file.read(sizeof(kMagic)) == QByteArrayView(kMagic, sizeof(kMagic));
}

struct OpenedFile
{
    QFile file;
    std::optional<ZipReader> zip; // unset for DRIFTPRJ
    BundleInfo info;
    QList<BlobRecord> blobs;
    qint64 blobRegion = 0;

    Expected<> open(const QString &path)
    {
        file.setFileName(path);
        if (!file.open(QIODevice::ReadOnly))
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "cannot open %1").arg(QFileInfo(path).fileName()));
        if (isLegacy(file))
            return readLegacy(&file, &info, &blobs, &blobRegion);
        zip.emplace(file);
        if (const auto r = zip->open(); !r)
            return r;
        return infoOf(*zip, &info, &blobs);
    }
};

// Decides where each embedded entry's bytes go, and turns what is gone into references.
QList<BlobSource> planMedia(QList<MediaEntry> &media)
{
    QList<BlobSource> blobs;
    QHash<QString, int> blobByPath; // same file named twice shares one blob
    QSet<QString> usedNames;
    QSet<QString> archivePaths;
    const auto addBlob = [&](MediaEntry &entry, const QString &key, BlobSource blob) {
        const bool ownFolder = entry.role == MediaRole::Font || entry.role == MediaRole::Package;
        const QString wanted = ownFolder ? entry.fileName : kMedia + entry.fileName;
        blob.path = wanted;
        for (int n = 2; archivePaths.contains(blob.path); ++n)
            blob.path = QStringLiteral("%1~%2").arg(wanted).arg(n);
        archivePaths.insert(blob.path);
        entry.blob = int(blobs.size());
        blobByPath.insert(key, entry.blob);
        blobs.append(std::move(blob));
    };

    // Media that is already gone cannot be embedded. Degrade to a reference rather than refusing
    // the save: the bytes are lost either way, and blocking the save loses the edit too.
    QSet<QString> embeddedDocuments;
    for (MediaEntry &entry : media) {
        if (entry.embedded && entry.data.isEmpty()
            && !(QFileInfo(backingFile(entry.originalPath)).isFile()
                 && QFileInfo(backingFile(entry.originalPath)).isReadable()))
            entry.embedded = false;
        if (entry.embedded && entry.resourceOf.isEmpty())
            embeddedDocuments.insert(entry.originalPath);
    }
    // A resource travels only with its document: a referenced document still finds it beside it.
    QHash<QString, QString> documentFolder;
    for (MediaEntry &entry : media) {
        if (entry.resourceOf.isEmpty())
            continue;
        entry.embedded = entry.embedded && embeddedDocuments.contains(entry.resourceOf);
        if (entry.embedded)
            documentFolder.insert(entry.resourceOf, QString());
    }
    // Each document with resources gets a folder of its own, so two documents that both name
    // "images/img_0.png" cannot collide. Reserved before any flat name is picked.
    for (auto it = documentFolder.begin(); it != documentFolder.end(); ++it) {
        const QString folder = uniqueName(QFileInfo(documentFolderName(it.key())), usedNames);
        usedNames.insert(folder.toCaseFolded());
        it.value() = folder;
    }

    for (MediaEntry &entry : media) {
        if (!entry.embedded)
            continue;

        if (entry.role == MediaRole::Font && !entry.data.isEmpty()) {
            const QByteArray digest = QCryptographicHash::hash(entry.data, QCryptographicHash::Sha256);
            const QString key = QStringLiteral("data:") + QString::fromLatin1(digest.toHex());
            const auto shared = blobByPath.constFind(key);
            if (shared != blobByPath.constEnd()) {
                entry.blob = shared.value();
                entry.fileName = blobs.at(entry.blob).path;
                continue;
            }
            QString stem = entry.family;
            stem.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]+")), QStringLiteral("_"));
            if (stem.isEmpty())
                stem = QStringLiteral("font");
            const QString suffix = QFileInfo(entry.fileName).suffix();
            const QString name = QStringLiteral("fonts/")
                                 + uniqueName(QFileInfo(QStringLiteral("%1-%2%3.%4")
                                                            .arg(stem).arg(entry.weight)
                                                            .arg(entry.italic ? QStringLiteral("-italic") : QString(),
                                                                 suffix.isEmpty() ? QStringLiteral("ttf") : suffix)),
                                              usedNames);
            usedNames.insert(QFileInfo(name).fileName().toCaseFolded());
            entry.fileName = name;
            addBlob(entry, key, {.path = {}, .sourcePath = {}, .data = entry.data, .size = entry.data.size(), .deflate = false});
            continue;
        }

        const QFileInfo info(backingFile(entry.originalPath));
        QString layoutName; // fixed by the document's layout rather than picked freely
        if (entry.role == MediaRole::Package)
            layoutName = entry.fileName;
        else if (!entry.resourceOf.isEmpty()) {
            layoutName = documentFolder.value(entry.resourceOf) + QLatin1Char('/')
                         + QDir(QFileInfo(documentFile(entry.resourceOf)).absolutePath())
                               .relativeFilePath(info.absoluteFilePath());
        } else if (documentFolder.contains(entry.originalPath)) {
            layoutName = documentFolder.value(entry.originalPath) + QLatin1Char('/')
                         + QFileInfo(documentFile(entry.originalPath)).fileName();
        }
        if (!layoutName.isEmpty() && !safeRelativePath(layoutName)) {
            entry.embedded = false;
            continue;
        }

        const QString key = entry.data.isEmpty() ? info.canonicalFilePath() : info.absoluteFilePath();
        const auto existing = blobByPath.constFind(key);
        if (existing != blobByPath.constEnd()) {
            entry.blob = existing.value();
            // The flat name the bytes already have, or a new one when a document's layout named them.
            QString name = layoutName;
            if (name.isEmpty()) {
                for (const MediaEntry &other : std::as_const(media)) {
                    if (&other != &entry && other.embedded && other.blob == entry.blob && !other.fileName.isEmpty()) {
                        name = other.fileName;
                        break;
                    }
                }
            }
            entry.fileName = name;
            continue;
        }

        BlobSource blob;
        blob.sourcePath = info.absoluteFilePath();
        blob.data = entry.data;
        blob.size = entry.data.isEmpty() ? info.size() : qint64(entry.data.size());
        blob.deflate = shouldCompress(entry.role, info.filePath(), quint64(blob.size));
        QString name = layoutName;
        if (name.isEmpty()) {
            name = uniqueName(info, usedNames);
            usedNames.insert(name.toCaseFolded());
        }
        entry.fileName = name;
        addBlob(entry, key, std::move(blob));
    }
    return blobs;
}

QJsonArray mediaJson(const QList<MediaEntry> &media, const QList<BlobSource> &blobs)
{
    QJsonArray out;
    for (const MediaEntry &entry : media) {
        QJsonObject object{
            {QStringLiteral("originalPath"), entry.originalPath},
            {QStringLiteral("role"), mediaRoleToString(entry.role)},
            {QStringLiteral("storage"),
             entry.embedded ? QStringLiteral("embedded") : QStringLiteral("reference")},
        };
        if (!entry.resourceOf.isEmpty())
            object.insert(QStringLiteral("resourceOf"), entry.resourceOf);
        if (entry.embedded) {
            const BlobSource &blob = blobs.at(entry.blob);
            object.insert(QStringLiteral("fileName"), entry.fileName);
            object.insert(QStringLiteral("path"), blob.path);
            object.insert(QStringLiteral("size"), blob.size);
            // The manifest comes first and media is read once, while it is copied, so a file on disk has
            // no digest yet here. The CRC of its entry covers it.
            if (!blob.data.isEmpty())
                object.insert(QStringLiteral("sha256"), parts::ManifestFile::of(blob.path, blob.data).sha256);
        }
        if (entry.role == MediaRole::Font) {
            object.insert(QStringLiteral("family"), entry.family);
            object.insert(QStringLiteral("weight"), entry.weight);
            object.insert(QStringLiteral("italic"), entry.italic);
            object.insert(QStringLiteral("fontSource"), entry.fontSource);
            object.insert(QStringLiteral("ttcIndex"), entry.ttcIndex);
        }
        out.append(object);
    }
    return out;
}

[[nodiscard]] Expected<> writeArchive(QIODevice &out, const WriteRequest &request, const ProgressFn &progress)
{
    qint64 partBytes = 0;
    for (const QByteArray &bytes : request.parts)
        partBytes += bytes.size();
    if (partBytes > qint64(kMaxDecompressedSize))
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "project is too large to save"));

    QList<MediaEntry> media = request.media;
    const QList<BlobSource> blobs = planMedia(media);

    parts::Manifest manifest;
    manifest.app = QStringLiteral("Drift");
    manifest.appVersion = QStringLiteral(DRIFT_VERSION);
    manifest.projectId = request.projectId;
    manifest.title = request.title;
    manifest.author = request.author;
    manifest.description = request.description;
    manifest.createdAt = request.createdAt;
    manifest.modifiedAt = request.modifiedAt;
    for (const AddonRef &addon : request.addons)
        manifest.addons.append(addonToJson(addon));
    manifest.media = mediaJson(media, blobs);
    manifest.parts = parts::manifestFiles(request.parts);
    const QByteArray manifestBytes = parts::writeManifest(manifest);

    zip::Writer zip(&out);
    if (const auto r = zip.addFile(kManifestPath, manifestBytes); !r)
        return r;
    for (const bool history : {false, true}) {
        for (auto it = request.parts.cbegin(); it != request.parts.cend(); ++it) {
            if (it.key().startsWith(kHistory) != history)
                continue;
            if (const auto r = zip.addFile(it.key(), it.value()); !r)
                return r;
        }
    }

    qint64 total = 0;
    for (const BlobSource &blob : blobs)
        total += blob.size;
    qint64 done = 0;
    const auto cancelled = [] {
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "Cancelled"));
    };
    for (const BlobSource &blob : blobs) {
        if (blob.data.isEmpty()) {
            QFile source(blob.sourcePath);
            if (!source.open(QIODevice::ReadOnly))
                return std::unexpected(QCoreApplication::translate("ProjectBundle", "cannot read %1").arg(blob.sourcePath));
            if (blob.deflate) {
                if (const auto r = zip.addFile(blob.path, source.readAll()); !r)
                    return r;
            } else {
                bool stop = false;
                const auto step = [&](qint64 part, qint64) {
                    stop = progress && !progress(done + part, total);
                    return !stop;
                };
                const auto r = zip.addStream(blob.path, source, blob.size, step);
                if (stop)
                    return cancelled();
                if (!r)
                    return r;
            }
        } else if (const auto r = zip.addFile(blob.path, blob.data, blob.deflate); !r) {
            return r;
        }
        done += blob.size;
        if (progress && !progress(done, total))
            return cancelled();
    }

    // At the far end from the originals, so damage at one place does not reach both.
    if (const auto r = zip.addFile(kMirror + kManifestPath, manifestBytes); !r)
        return r;
    for (auto it = request.parts.cbegin(); it != request.parts.cend(); ++it) {
        if (it.key().startsWith(kHistory))
            continue;
        if (const auto r = zip.addFile(kMirror + it.key(), it.value()); !r)
            return r;
    }
    return zip.finish();
}

// Reads back what was just written: the directory, and every part against its hash.
bool verifyArchive(QIODevice &file, const WriteRequest &request)
{
    ZipReader zip(file);
    if (!zip.open() || zip.indexDamaged || !zip.hasManifest || zip.manifest.parts.size() != request.parts.size())
        return false;
    QByteArray bytes;
    return std::all_of(zip.manifest.parts.cbegin(), zip.manifest.parts.cend(), [&](const parts::ManifestFile &part) {
        return zip.readListed(part.path, &bytes) && bytes == request.parts.value(part.path);
    });
}

bool syncFile(QFile &file)
{
    if (!file.flush())
        return false;
#ifdef Q_OS_WIN
    return FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()))) != 0;
#else
    return ::fsync(file.handle()) == 0;
#endif
}

[[nodiscard]] Expected<parts::LoadedParts> loadDocument(const QByteArray &json)
{
    auto save = readProjectFile(json);
    if (!save)
        return std::unexpected(save.error());
    parts::LoadedParts loaded;
    loaded.project = std::move(save->project);
    loaded.session = std::move(save->session);
    loaded.history = std::move(save->history);
    loaded.recovery = std::move(save->recovery);
    return loaded;
}

} // namespace

QString mediaRoleToString(MediaRole role)
{
    switch (role) {
    case MediaRole::Matte:
        return QStringLiteral("matte");
    case MediaRole::FaceTrack:
        return QStringLiteral("facetrack");
    case MediaRole::Model3d:
        return QStringLiteral("model3d");
    case MediaRole::Depth:
        return QStringLiteral("depth");
    case MediaRole::Stabilized:
        return QStringLiteral("stabilized");
    case MediaRole::Font:
        return QStringLiteral("font");
    case MediaRole::Package:
        return QStringLiteral("package");
    case MediaRole::Source:
        break;
    }
    return QStringLiteral("source");
}

MediaRole mediaRoleFromString(const QString &role)
{
    if (role == QLatin1String("matte"))
        return MediaRole::Matte;
    if (role == QLatin1String("facetrack"))
        return MediaRole::FaceTrack;
    if (role == QLatin1String("model3d"))
        return MediaRole::Model3d;
    if (role == QLatin1String("depth"))
        return MediaRole::Depth;
    if (role == QLatin1String("stabilized"))
        return MediaRole::Stabilized;
    if (role == QLatin1String("font"))
        return MediaRole::Font;
    if (role == QLatin1String("package"))
        return MediaRole::Package;
    return MediaRole::Source;
}

QByteArray compressText(const QByteArray &raw, int level)
{
    return compressBytes(raw, level, true);
}

bool isCompressedText(const QByteArray &data)
{
    return data.size() >= 4 && quint8(data[0]) == 0x28 && quint8(data[1]) == 0xB5
        && quint8(data[2]) == 0x2F && quint8(data[3]) == 0xFD;
}

Expected<> decompressText(const QByteArray &stored, QByteArray *out)
{
    if (quint64(stored.size()) > kMaxStoredSize)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "compressed block is too large"));
    const unsigned long long rawSize = ZSTD_getFrameContentSize(stored.constData(), size_t(stored.size()));
    if (rawSize == ZSTD_CONTENTSIZE_UNKNOWN || rawSize == ZSTD_CONTENTSIZE_ERROR
        || rawSize > kMaxDecompressedSize)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "compressed block is corrupt"));
    return decompressBytes(stored, rawSize, out);
}

Expected<> write(const QString &path, const WriteRequest &request, const ProgressFn &progress,
                 bool *atomicUnavailable)
{
    const auto cannotWrite = [&path] {
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "cannot write %1").arg(QFileInfo(path).fileName()));
    };
    // The file a link points at is replaced, not the link.
    const QFileInfo existing(path);
    const QString target = existing.isSymLink() && existing.exists() ? existing.canonicalFilePath() : path;

    // Not QSaveFile: it cannot be read back before it replaces the file. Never written in place either: a
    // crash halfway would leave a truncated file and no other copy. Where the sibling temp file is refused
    // (the documents portal), the caller makes a complete copy elsewhere first and copies that over.
    QFile out(target + QLatin1Char('.') + QUuid::createUuid().toString(QUuid::Id128).left(8) + QStringLiteral(".tmp"));
    if ((existing.exists() && !existing.isWritable()) || !out.open(QIODevice::ReadWrite | QIODevice::NewOnly)) {
        if (atomicUnavailable)
            *atomicUnavailable = true;
        return cannotWrite();
    }
    struct RemoveUnlessDone
    {
        QFile &file;
        bool done = false;
        ~RemoveUnlessDone()
        {
            if (!done) {
                file.close();
                file.remove();
            }
        }
    } guard{out};

    if (const auto r = writeArchive(out, request, progress); !r)
        return r;
    if (!syncFile(out))
        return cannotWrite();
    if (!verifyArchive(out, request))
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "%1 did not read back as it was written; the disk may be failing")
                                   .arg(QFileInfo(path).fileName()));
    if (existing.exists())
        (void)out.setPermissions(QFile::permissions(target));
    out.close();
    std::error_code error;
    std::filesystem::rename(QFileInfo(out.fileName()).filesystemFilePath(), QFileInfo(target).filesystemFilePath(), error);
    if (error)
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "cannot finish writing %1").arg(QFileInfo(path).fileName()));
    guard.done = true;
    return {};
}

Expected<QByteArray> writeDocument(const WriteRequest &request)
{
    WriteRequest document = request;
    document.media.clear();
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadWrite);
    if (const auto r = writeArchive(buffer, document, {}); !r)
        return std::unexpected(r.error());
    buffer.close();
    return bytes;
}

Expected<QByteArray> writeDocument(const Project &project)
{
    WriteRequest request;
    request.parts = parts::writeParts(project, {});
    request.projectId = project.id();
    request.title = project.name();
    request.author = project.author();
    request.description = project.description();
    request.createdAt = project.createdAt();
    request.modifiedAt = project.modifiedAt();
    return writeDocument(request);
}

Expected<Backup> backupOf(const WriteRequest &request)
{
    WriteRequest document = request;
    document.parts.removeIf([](const auto &part) {
        return part.key().startsWith(kHistory) || part.key() == QLatin1String("recovery.json");
    });
    auto payload = writeDocument(document);
    if (!payload)
        return std::unexpected(payload.error());
    return Backup{request.projectId, std::move(*payload), QStringLiteral("drift")};
}

Expected<Backup> backupOf(const QString &path)
{
    OpenedFile opened;
    if (const auto r = opened.open(path); !r)
        return std::unexpected(r.error());
    const BundleInfo &info = opened.info;
    if (!opened.zip)
        return Backup{info.projectId, compressText(info.document, 3), QStringLiteral("snap")};
    const StoredParts stored = partsOf(*opened.zip);
    WriteRequest request;
    request.parts = stored.parts;
    request.parts.insert(stored.mirror);
    request.projectId = info.projectId;
    request.title = info.title;
    request.author = info.author;
    request.description = info.description;
    request.createdAt = info.createdAt;
    request.modifiedAt = info.modifiedAt;
    request.addons = info.addons;
    return backupOf(request);
}

Expected<BundleInfo> readManifest(const QString &path)
{
    OpenedFile opened;
    if (const auto r = opened.open(path); !r)
        return std::unexpected(r.error());
    return opened.info;
}

Expected<StoredParts> readStoredParts(QIODevice &file)
{
    ZipReader zip(file);
    if (const auto r = zip.open(); !r)
        return std::unexpected(r.error());
    return partsOf(zip);
}

Expected<parts::LoadedParts> readProject(QIODevice &file)
{
    if (isLegacy(file)) {
        BundleInfo info;
        QList<BlobRecord> blobs;
        qint64 blobRegion = 0;
        if (const auto r = readLegacy(&file, &info, &blobs, &blobRegion); !r)
            return std::unexpected(r.error());
        return loadDocument(info.document);
    }
    file.seek(0);
    const QByteArray head = file.peek(64);
    if (isCompressedText(head)) {
        QByteArray json;
        if (const auto r = decompressText(file.readAll(), &json); !r)
            return std::unexpected(r.error());
        return loadDocument(json);
    }
    if (head.trimmed().startsWith('{'))
        return loadDocument(file.readAll());

    const auto stored = readStoredParts(file);
    if (!stored)
        return std::unexpected(stored.error());
    parts::ReadOptions options;
    options.mirror = stored->mirror;
    options.damaged = stored->damaged;
    options.projectName = stored->manifest.title;
    options.projectId = stored->manifest.projectId;
    auto loaded = parts::readParts(stored->parts, options);
    if (loaded && stored->indexDamaged)
        loaded->report.repaired.prepend(kManifestPath);
    return loaded;
}

Expected<parts::LoadedParts> readProject(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "cannot open %1").arg(QFileInfo(path).fileName()));
    return readProject(file);
}

Expected<> extract(const QString &path, const QString &destDir, const ProgressFn &progress,
                   QHash<QString, QString> *pathRemap, const QString &packagesDir,
                   QStringList *damaged)
{
    OpenedFile opened;
    if (const auto r = opened.open(path); !r)
        return r;
    const BundleInfo &info = opened.info;
    const QList<BlobRecord> &blobs = opened.blobs;

    QList<quint64> blobSizes;
    for (const BlobRecord &blob : blobs)
        blobSizes.append(blob.size);
    if (const auto r = checkPackageEntries(info.media, blobSizes); !r)
        return r;

    if (!QDir().mkpath(destDir))
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "cannot create %1").arg(destDir));

    // One blob can land under several names: a file that is both standalone media and a
    // document's resource has to exist in both places.
    qint64 total = 0;
    QSet<QString> targets;
    for (const MediaEntry &entry : info.media) {
        if (entry.embedded && !isSequenceEntry(entry) && !targets.contains(entry.fileName)) {
            targets.insert(entry.fileName);
            total += qint64(blobs.at(entry.blob).size);
        }
    }

    // What an earlier extraction put here, so a file is trusted for more than its size: a name
    // counts only when the bundle's hash for it is the one that was extracted, and the file still
    // has the size and modification time it was left with.
    const QString indexPath = QDir(destDir).filePath(QStringLiteral(".extracted.json"));
    QJsonObject index;
    {
        QFile indexFile(indexPath);
        if (indexFile.open(QIODevice::ReadOnly))
            index = QJsonDocument::fromJson(indexFile.readAll()).object();
    }
    QJsonObject newIndex;
    QSet<QString> damagedTargets;

    const auto cancelled = [] {
        return std::unexpected(QCoreApplication::translate("ProjectBundle", "Cancelled"));
    };
    qint64 done = 0;
    QSet<QString> extracted;
    for (const MediaEntry &entry : info.media) {
        const bool package = entry.role == MediaRole::Package;
        if (!entry.embedded || (package && packagesDir.isEmpty()))
            continue;

        const BlobRecord &blob = blobs.at(entry.blob);
        const QString target = package
            ? QDir(packagesDir).filePath(entry.fileName.section(QLatin1Char('/'), 1))
            : QDir(destDir).filePath(inPackageFolder(entry.fileName) ? QLatin1Char('_') + entry.fileName : entry.fileName);
        if (isSequenceEntry(entry)) {
            // Only the path is remapped; the frames land through their own resource entries.
            if (pathRemap) {
                ImageSequence sequence = *parseImageSequencePath(entry.originalPath);
                sequence.pattern = target;
                pathRemap->insert(entry.originalPath, imageSequencePath(sequence));
            }
            continue;
        }
        if (pathRemap && entry.resourceOf.isEmpty() && entry.role != MediaRole::Font && !package)
            pathRemap->insert(entry.originalPath, target);
        if (extracted.contains(entry.fileName))
            continue;
        extracted.insert(entry.fileName);

        // The entry in the central directory, then the one a scan finds.
        QList<zip::Entry> candidates;
        if (opened.zip)
            candidates = opened.zip->candidates(blob.path, false);

        // Reopening the same bundle should not re-extract gigabytes it already unpacked.
        const auto identity = [&]() -> QString {
            if (!opened.zip)
                return blob.hash;
            return candidates.isEmpty() ? QString()
                                        : QStringLiteral("crc32:%1:%2").arg(candidates.constFirst().crc, 8, 16, QLatin1Char('0'))
                                              .arg(candidates.constFirst().uncompressedSize);
        };
        const QFileInfo before(target);
        const QJsonObject known = index.value(entry.fileName).toObject();
        if (!package && before.isFile() && !identity().isEmpty()
            && known.value(QStringLiteral("hash")).toString() == identity()
            && known.value(QStringLiteral("size")).toInteger() == before.size()
            && known.value(QStringLiteral("mtime")).toInteger() == before.lastModified().toMSecsSinceEpoch()) {
            newIndex.insert(entry.fileName, known);
            done += qint64(blob.size);
            if (progress && !progress(done, total))
                return cancelled();
            continue;
        }

        if (!QDir().mkpath(QFileInfo(target).absolutePath()))
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "cannot create %1").arg(QFileInfo(target).absolutePath()));

        bool stop = false;
        bool landed = false;
        const auto cannotWrite = [&entry] {
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "cannot write %1").arg(entry.fileName));
        };
        const auto step = [&](qint64 part, qint64) {
            stop = progress && !progress(done + part, total);
            return !stop;
        };
        if (opened.zip) {
            for (const bool scan : {false, true}) {
                if (scan)
                    candidates = opened.zip->candidates(blob.path, true);
                if (landed || candidates.isEmpty())
                    continue;
                QSaveFile out(target);
                if (!out.open(QIODevice::WriteOnly))
                    return cannotWrite();
                const auto r = zip::extractEntryTo(opened.file, candidates.constFirst(), out, step);
                if (stop)
                    return cancelled();
                if (!r && out.error() != QFileDevice::NoError)
                    return cannotWrite();
                bool sound = r.has_value();
                if (sound && !blob.hash.isEmpty()) {
                    // Only small files held in memory at the save have one: fonts and packages.
                    QByteArray bytes;
                    sound = zip::extractEntry(opened.file, candidates.constFirst(), bytes)
                        && parts::ManifestFile::of(blob.path, bytes).sha256 == blob.hash;
                }
                if (!sound) {
                    out.cancelWriting();
                    continue;
                }
                if (!out.commit())
                    return std::unexpected(QCoreApplication::translate("ProjectBundle", "cannot finish writing %1").arg(entry.fileName));
                landed = true;
                break;
            }
        } else {
            QSaveFile out(target);
            if (!out.open(QIODevice::WriteOnly))
                return cannotWrite();
            opened.file.seek(opened.blobRegion + qint64(blob.offset));
            QCryptographicHash digest(QCryptographicHash::Sha256);
            bool whole = true;
            if (blob.compressed) {
                QByteArray raw;
                whole = decompressBytes(opened.file.read(qint64(blob.storedSize)), blob.size, &raw).has_value();
                digest.addData(raw);
                if (out.write(raw) != raw.size())
                    return cannotWrite();
            } else {
                qint64 copied = 0;
                while (copied < qint64(blob.size)) {
                    const QByteArray chunk = opened.file.read(qMin<qint64>(kChunkSize, qint64(blob.size) - copied));
                    if (chunk.isEmpty()) {
                        whole = false;
                        break;
                    }
                    digest.addData(chunk);
                    if (out.write(chunk) != chunk.size())
                        return cannotWrite();
                    copied += chunk.size();
                    if (!step(copied, 0))
                        return cancelled();
                }
            }
            landed = whole && QString::fromLatin1(digest.result().toHex()) == blob.hash;
            if (!landed)
                out.cancelWriting();
            else if (!out.commit())
                return std::unexpected(QCoreApplication::translate("ProjectBundle", "cannot finish writing %1").arg(entry.fileName));
        }
        done += qint64(blob.size);
        if (progress && !progress(done, total))
            return cancelled();

        if (!landed) {
            // Packages hold code: nothing of one is used unless it is exactly what was packed. Media
            // that fails is that file lost, and the rest of the project still opens.
            if (package || !damaged)
                return std::unexpected(QCoreApplication::translate("ProjectBundle", "%1 is corrupt in this project").arg(entry.fileName));
            damaged->append(entry.fileName);
            damagedTargets.insert(target);
            continue;
        }
        if (!package) {
            const QFileInfo written(target);
            newIndex.insert(entry.fileName,
                            QJsonObject{{QStringLiteral("size"), written.size()},
                                        {QStringLiteral("mtime"), written.lastModified().toMSecsSinceEpoch()},
                                        {QStringLiteral("hash"), identity()}});
        }
    }

    if (pathRemap && !damagedTargets.isEmpty()) {
        for (auto it = pathRemap->begin(); it != pathRemap->end();) {
            if (damagedTargets.contains(it.value()))
                it = pathRemap->erase(it);
            else
                ++it;
        }
    }

    // A failed index only costs the next open a re-extraction.
    QSaveFile indexOut(indexPath);
    if (indexOut.open(QIODevice::WriteOnly)) {
        indexOut.write(QJsonDocument(newIndex).toJson(QJsonDocument::Compact));
        (void)indexOut.commit();
    }
    return {};
}

} // namespace drift::bundle
