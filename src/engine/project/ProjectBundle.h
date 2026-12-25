#pragma once

#include "core/base/Expected.h"

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

// The .drift container: a whole project as one transferable file.
//
//   0    "DRIFTPRJ"          8   magic
//   8    containerVersion    4   uint32 LE, currently 1 — framing revision, not the format semver
//   12   manifestStored      4   uint32 LE
//   16   manifestRaw         4   uint32 LE
//   20   manifestSha256     32   over the *uncompressed* manifest
//   52   manifest            n   one zstd frame: UTF-8 JSON (see BundleInfo)
//        blobs               …   concatenated, each raw or its own zstd frame
//        blobHashes        32*N  SHA-256 of each blob's uncompressed bytes, in manifest order
//
// Blob offsets in the manifest are relative to the start of the blob region (52 + manifestStored),
// not to the file. Absolute offsets would be circular: the manifest states them, and its own
// compressed length is what shifts them.
//
// Unlike .driftpkg this is not signed — a user document is not distributed code — and it does not
// compress solidly: H.264/FLAC/JPEG bytes gain nothing from zstd, so media is stored raw at
// absolute offsets and only text (the manifest, face-track JSON) is compressed. Storing raw at
// known offsets also keeps a future read-in-place AVIO path possible.
//
// Hashes live in a trailer rather than the manifest so writing is a single pass: the layout only
// needs each file's size, which stat gives, while the digest falls out of the copy.

namespace drift::bundle {

// Bumped only by this file. Major is the compatibility gate: a reader refuses a larger major and
// warns on a larger minor.
inline constexpr int kFormatMajor = 1;
inline constexpr int kFormatMinor = 5;
inline constexpr int kFormatPatch = 0;

QString formatVersionString();

// An addon the project depends on at render time, recorded so opening elsewhere can offer to
// install it instead of silently dropping the effect.
struct AddonRef
{
    QString id;
    QString version;
    QString name;
    QStringList kinds;
    // For an addon providing fonts: the families this project uses from it. The addon's own
    // family list is not known when it is not installed, so this is how a project opened without
    // it can still say which families it supplies. Empty in bundles written before 1.4.
    QStringList fontFamilies;
};

// Source media is the only thing that can be referenced instead of embedded; derived artifacts are
// always embedded, because they live in a volatile app-data cache the user never backs up.
//
// Package is one file of a procedural package the project carries: always embedded, under
// procedurals/<folder>/<file>, and unpacked apart from the media (see extract).
enum class MediaRole { Source, Matte, FaceTrack, Model3d, Depth, Stabilized, Font, Package };

QString mediaRoleToString(MediaRole role);
MediaRole mediaRoleFromString(const QString &role);

struct MediaEntry
{
    QString originalPath; // the path as the document records it; the remap key on load
    QString fileName;     // relative path inside the extraction dir; unique across the bundle
    // A file a document (Lottie image, SVG <image>, Lottie font) loads relative to its own
    // directory: the originalPath of that document. Such a file is embedded only alongside the
    // document, and both land in one folder with the same relative layout, since the document's
    // bytes name it by that relative path. It gets no pathRemap entry of its own.
    QString resourceOf;
    MediaRole role = MediaRole::Source;
    bool embedded = false;
    int blob = -1; // index into the blob table, -1 when referenced. Assigned by write().

    // The file's bytes, read when the entry was made: a font, or the text of a procedural package, which
    // may be edited while the bundle is written. Empty: read from originalPath.
    QByteArray data;

    // Font only: one face a text style asked for. The file is held in `data` (a system font has no
    // file of ours to point at) and lands under fonts/. originalPath is a stable key, not a path, and `fileName` is only an extension hint
    // until write() names the file.
    // `fontSource` is "user" or "system". A variable font serves every weight from one file, so
    // several entries can share it.
    QString family;
    int weight = 400;
    bool italic = false;
    QString fontSource;
    int ttcIndex = 0;
};

struct BundleInfo
{
    QString formatVersion;
    QString appVersion;

    QString projectId;
    QString title;
    QString author;
    QString description;
    QDateTime createdAt;
    QDateTime modifiedAt;

    QList<AddonRef> addons;
    QList<MediaEntry> media;
    // Raw JSON of the timeline: a save file from writeProjectFile, or a legacy flat document.
    QByteArray document;
    quint64 embeddedBytes = 0;
};

struct WriteRequest
{
    // Raw JSON object spliced into the manifest, so the writer's bytes are stored as-is.
    QByteArray document;

    QString projectId;
    QString title;
    QString author;
    QString description;
    QDateTime createdAt;
    QDateTime modifiedAt;

    QList<AddonRef> addons;
    // `blob` and `fileName` are assigned by write(); callers set originalPath, role and embedded,
    // and a Package entry's fileName.
    QList<MediaEntry> media;
};

// Return false to abort. Aborting a write leaves any previous file at `path` untouched.
using ProgressFn = std::function<bool(qint64 done, qint64 total)>;

// Stored (compressed) size ceiling and a larger decompressed ceiling for the manifest and for any
// text compressed with compressText; both are enforced when reading.
inline constexpr quint64 kMaxStoredSize = 256ull * 1024 * 1024;
inline constexpr quint64 kMaxDecompressedSize = 1024ull * 1024 * 1024;

// One zstd frame with long-distance matching and a window of at most 2^27, for text with long
// range redundancy (the manifest, the recovery snapshot). Empty on failure.
QByteArray compressText(const QByteArray &raw, int level = 10);
bool isCompressedText(const QByteArray &data);
// Needs the frame to state its content size, as compressText's frames do.
[[nodiscard]] Expected<> decompressText(const QByteArray &stored, QByteArray *out);

// Streams every embedded entry through a QSaveFile, so a cancel, a full disk or a crash cannot
// destroy the bundle being overwritten. Entries whose originalPath resolves to the same file share
// one blob.
[[nodiscard]] Expected<> write(const QString &path, const WriteRequest &request,
                               const ProgressFn &progress);

// Header + manifest only: cheap, and does not touch the blobs.
[[nodiscard]] Expected<BundleInfo> readManifest(const QString &path);

// Unpacks every embedded blob into destDir, verifying each against the trailer as it lands, and
// fills pathRemap with originalPath -> extracted path for them. A blob already present at the
// right size is left alone, so reopening the same bundle is cheap.
//
// Package files go to packagesDir/<folder>/<file> instead, and to nowhere without one; they get no
// pathRemap entry. They hold scripts and shaders from whoever made the bundle, so an entry whose
// name, type, count or size a package could not have fails the extraction. packagesDir should be
// empty: what is there is overwritten, never trusted to match.
[[nodiscard]] Expected<> extract(const QString &path, const QString &destDir,
                                 const ProgressFn &progress, QHash<QString, QString> *pathRemap,
                                 const QString &packagesDir = {});

} // namespace drift::bundle
