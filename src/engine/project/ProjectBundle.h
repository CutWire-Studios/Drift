#pragma once

#include "core/base/Expected.h"
#include "core/project/parts/Manifest.h"

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

// The .drift file: a whole project as one transferable file. A ZIP of the project's parts
// (core/project/parts), a manifest and the embedded media; docs/save-format.md has the layout and what
// is read when a part of it is damaged.
//
// Files written before that are read, never written:
//
//   0    "DRIFTPRJ"          8   magic
//   8    containerVersion    4   uint32 LE, 1
//   12   manifestStored      4   uint32 LE
//   16   manifestRaw         4   uint32 LE
//   20   manifestSha256     32   over the *uncompressed* manifest
//   52   manifest            n   one zstd frame: UTF-8 JSON (see BundleInfo)
//        blobs               …   concatenated, each raw or its own zstd frame; offsets in the manifest
//                                are from here
//        blobHashes        32*N  SHA-256 of each blob's uncompressed bytes, in manifest order
//
// Unlike .driftpkg neither is signed — a user document is not distributed code.

namespace drift {
class Project;
}

namespace drift::parts {
struct LoadedParts;
}

namespace drift::bundle {

// The newest DRIFTPRJ manifest version there is; a file that claims a larger one is refused.
inline constexpr int kFormatMajor = 1;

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
    int blob = -1; // which stored file it is, shared by entries with the same bytes; -1 when referenced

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
    QString formatVersion; // DRIFTPRJ only
    QString appVersion;

    QString projectId;
    QString title;
    QString author;
    QString description;
    QDateTime createdAt;
    QDateTime modifiedAt;

    QList<AddonRef> addons;
    QList<MediaEntry> media;
    // DRIFTPRJ only: raw JSON of the project. readProject() reads either container.
    QByteArray document;
    quint64 embeddedBytes = 0;
};

struct WriteRequest
{
    parts::PartSet parts;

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

// Ceilings on what a file can make the reader allocate: compressed text, and the parts of a project
// together. The writer refuses a project over the second.
inline constexpr quint64 kMaxStoredSize = 256ull * 1024 * 1024;
inline constexpr quint64 kMaxDecompressedSize = 1024ull * 1024 * 1024;

// One zstd frame with long-distance matching and a window of at most 2^27, for text with long
// range redundancy. Empty on failure.
QByteArray compressText(const QByteArray &raw, int level = 10);
bool isCompressedText(const QByteArray &data);
// Needs the frame to state its content size, as compressText's frames do.
[[nodiscard]] Expected<> decompressText(const QByteArray &stored, QByteArray *out);

// Writes a temporary sibling, reads its parts back and compares them, and renames it over `path`, so a
// cancel, a full disk or a crash cannot destroy the file being overwritten. Entries whose originalPath
// resolves to the same file are stored once. Never writes `path` in place: when the sibling cannot be
// made it fails with *atomicUnavailable set (if given) and the caller decides how to get the file there.
[[nodiscard]] Expected<> write(const QString &path, const WriteRequest &request,
                               const ProgressFn &progress, bool *atomicUnavailable = nullptr);
// The same file without its media, in memory: a recovery snapshot.
[[nodiscard]] Expected<QByteArray> writeDocument(const WriteRequest &request);
// Of the project alone, without session or history: a history snapshot or a render job.
[[nodiscard]] Expected<QByteArray> writeDocument(const Project &project);

// What File > Restore previous version keeps of a project: no media and no undo history.
struct Backup
{
    QString projectId;
    QByteArray payload; // for readProject
    QString extension;
};
[[nodiscard]] Expected<Backup> backupOf(const WriteRequest &request);
// Of the file at `path`, either container. The same bytes as for the request it was written from.
[[nodiscard]] Expected<Backup> backupOf(const QString &path);

// What the file says about itself. Reads no part and no media, so it is cheap unless the file is damaged.
[[nodiscard]] Expected<BundleInfo> readManifest(const QString &path);

// The parts in a ZIP container.
struct StoredParts
{
    parts::Manifest manifest;
    parts::PartSet parts;   // the sound ones
    parts::PartSet mirror;  // second copies of those in `damaged` that have one
    QStringList damaged;
    bool indexDamaged = false; // the central directory or the manifest could not be used
};
[[nodiscard]] Expected<StoredParts> readStoredParts(QIODevice &file);

// The project in a .drift file of either container, or in a document on its own: a snapshot or a backup,
// or project JSON, plain or compressed with compressText. Media paths are as they were saved.
[[nodiscard]] Expected<parts::LoadedParts> readProject(QIODevice &file);
[[nodiscard]] Expected<parts::LoadedParts> readProject(const QString &path);

// Unpacks every embedded blob into destDir, verifying each as it lands, and
// fills pathRemap with originalPath -> extracted path for them. A blob already there is left alone
// only when <destDir>/.extracted.json records the bundle's hash for it and the file still has the
// recorded size and modification time, so reopening the same bundle is cheap and a changed file
// is replaced.
//
// A media file whose bytes fail their hash is skipped, not extracted, left out of pathRemap and
// named in `damaged` (when given; without it the whole extraction fails as before).
//
// Package files go to packagesDir/<folder>/<file> instead, and to nowhere without one; they get no
// pathRemap entry. They hold scripts and shaders from whoever made the bundle, so an entry whose
// name, type, count or size a package could not have fails the extraction. packagesDir should be
// empty: what is there is overwritten, never trusted to match.
[[nodiscard]] Expected<> extract(const QString &path, const QString &destDir,
                                 const ProgressFn &progress, QHash<QString, QString> *pathRemap,
                                 const QString &packagesDir = {}, QStringList *damaged = nullptr);

} // namespace drift::bundle
