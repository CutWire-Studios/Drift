#include "app/bin/AssetLibrary.h"
#include "app/jobs/JobRegistry.h"

#include "core/project/media/ImageSequence.h"
#include "core/project/Project.h"

#include "engine/decode/probe/MediaProbe.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/media/thumbnails/MediaThumbnail.h"
#include "engine/render3d/models/ModelAsset.h"
#include "engine/render3d/models/ModelClipRenderer.h"
#include "engine/render3d/splats/SplatAsset.h"
#include "engine/render2d/pdf/PdfClipRenderer.h"
#include "engine/encode/proxies/PreviewProxyRenderer.h"
#include "engine/platform/AndroidUri.h"
#include "engine/encode/proxies/ProxyLocation.h"
#include "engine/encode/proxies/ProxyNaming.h"
#include "engine/encode/proxies/ReverseProxyCache.h"
#include "engine/render2d/vector/VectorInspect.h"
#include "core/project/sources/DotLottie.h"

#ifdef Q_OS_ANDROID
#include <QCryptographicHash>
#include <QStandardPaths>
#endif

#include <QDateTime>
#include <QScopedValueRollback>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageIOHandler>
#include "engine/decode/probe/StillImage.h"

#include <QImageReader>
#include <QJsonObject>
#include <QMetaObject>
#include <QScopeGuard>
#include <QSettings>
#include <QUrl>
#include <QUuid>
#include <QFutureWatcher>
#include <QtConcurrent>

#include <algorithm>
#include <optional>

namespace {

// Case-insensitive, with digit runs compared by value so "2" sorts before "10". Hand-rolled
// because QCollator's numeric mode is unsupported on Qt's non-ICU backend.
int naturalCompare(const QString &a, const QString &b)
{
    qsizetype i = 0;
    qsizetype j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i].isDigit() && b[j].isDigit()) {
            while (i < a.size() && a[i] == u'0')
                ++i;
            while (j < b.size() && b[j] == u'0')
                ++j;
            const qsizetype startA = i;
            const qsizetype startB = j;
            while (i < a.size() && a[i].isDigit())
                ++i;
            while (j < b.size() && b[j].isDigit())
                ++j;
            if (i - startA != j - startB)
                return i - startA < j - startB ? -1 : 1;
            const int cmp = QStringView(a).mid(startA, i - startA)
                                .compare(QStringView(b).mid(startB, j - startB));
            if (cmp != 0)
                return cmp;
            continue;
        }
        const int cmp = QStringView(a).mid(i, 1).compare(QStringView(b).mid(j, 1),
                                                          Qt::CaseInsensitive);
        if (cmp != 0)
            return cmp;
        ++i;
        ++j;
    }
    if (i < a.size() || j < b.size())
        return i < a.size() ? 1 : -1;
    return a.compare(b, Qt::CaseInsensitive);
}

#ifdef Q_OS_ANDROID

constexpr qint64 kImportChunkBytes = 1024 * 1024;

// Copies of SAF documents. AppDataLocation and not CacheLocation: a saved project points
// straight at these files, and Android reclaims the cache under storage pressure while
// Settings > Clear cache wipes it outright.
QString importsDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/imports");
}

// `name` with ` (n)` before its extension, for the rare case where two documents want the same
// copy. Matches how the platform's own file managers number a duplicate, so the bin row reads
// the way the user would expect rather than carrying a hash.
QString numberedImportFileName(const QString &name, int n)
{
    const QString suffix = QFileInfo(name).suffix();
    const QString stem = suffix.isEmpty() ? name : name.chopped(suffix.size() + 1);
    return QStringLiteral("%1 (%2)%3")
        .arg(stem)
        .arg(n)
        .arg(suffix.isEmpty() ? QString() : QLatin1Char('.') + suffix);
}

// FFmpeg and the rest of the media pipeline need real filesystem paths. On Android the SAF
// picker returns content:// URIs; Qt can read them via QFile, but avformat cannot. Copy into
// app storage once so the rest of the import pipeline stays path-based.
QString materializeImportUrl(const QUrl &url)
{
    if (!AndroidUri::isContentUri(url))
        return {};

    const QString uri = url.toString(QUrl::FullyEncoded);
    std::unique_ptr<QFile> src = AndroidUri::openForRead(url);
    if (!src) {
        qWarning("import: cannot open %s", qPrintable(uri));
        return {};
    }

    // The grant that came with the picker result dies with the process, which would make the URI
    // worthless if anything ever needs to re-read it after this session.
    AndroidUri::takePersistableReadPermission(url);

    // The same file picked through Photos, Files and a cloud provider arrives as three unrelated
    // URIs, so the URI cannot key the copy: the head of the stream and its length can, and the
    // head is a chunk of the copy that is about to happen anyway.
    const QByteArray head = src->read(kImportChunkBytes);
    if (head.isEmpty() && src->error() != QFile::NoError) {
        qWarning("import: read failed for %s (%s)", qPrintable(uri), qPrintable(src->errorString()));
        return {};
    }
    const qint64 sourceSize = src->size();
    QCryptographicHash key(QCryptographicHash::Sha1);
    key.addData(head);
    key.addData(QByteArray::number(sourceSize));

    // One directory per file so the copy can keep the document's real name — the bin, the clip
    // labels and the export default all show it, and provisionalKind reads the kind off its suffix.
    const QString destDir = importsDir() + QLatin1Char('/')
                            + QString::fromLatin1(key.result().left(8).toHex());
    const QString fileName =
        AssetLibrary::sanitizedImportFileName(AndroidUri::displayName(url));
    const QString destPath = destDir + QLatin1Char('/') + fileName;
    // A copy already under this name in a directory keyed on the document's own bytes is that
    // same document, picked again — which is exactly what the content key is for. That only
    // holds while the provider reported a length: plenty report none, and then the key is the
    // first megabyte alone, which two different documents can share. Those fall through to the
    // copy and are told apart by their finished size below.
    if (sourceSize > 0 && QFileInfo::exists(destPath))
        return destPath;

    if (!QDir().mkpath(destDir)) {
        qWarning("import: cannot create %s", qPrintable(destDir));
        return {};
    }

    // Copy aside and rename, so a process death mid-copy cannot leave a truncated file that a
    // later import of the same media would reuse.
    const QString partPath = destPath + QStringLiteral(".part");
    QFile dst(partPath);
    if (!dst.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning("import: cannot write %s (%s)", qPrintable(partPath), qPrintable(dst.errorString()));
        return {};
    }

    QByteArray chunk = head;
    while (!chunk.isEmpty()) {
        if (dst.write(chunk) != chunk.size()) {
            qWarning("import: write failed for %s (%s)", qPrintable(partPath),
                     qPrintable(dst.errorString()));
            dst.remove();
            return {};
        }
        chunk = src->read(kImportChunkBytes);
        if (chunk.isEmpty() && src->error() != QFile::NoError) {
            qWarning("import: read failed for %s (%s)", qPrintable(uri),
                     qPrintable(src->errorString()));
            dst.remove();
            return {};
        }
    }

    dst.close();

    // Nothing was reused above unless the length said so, so anything sitting on the name now is
    // either the same document (same size, same first megabyte — reuse it and drop the copy) or a
    // different one the weak key collided with, which gets a number rather than being overwritten.
    QString finalPath = destPath;
    for (int attempt = 2; QFileInfo::exists(finalPath); ++attempt) {
        if (QFileInfo(finalPath).size() == QFileInfo(partPath).size()) {
            dst.remove();
            return finalPath;
        }
        finalPath = destDir + QLatin1Char('/') + numberedImportFileName(fileName, attempt);
    }

    if (!dst.rename(finalPath)) {
        qWarning("import: cannot finish %s (%s)", qPrintable(finalPath), qPrintable(dst.errorString()));
        dst.remove();
        return {};
    }
    return finalPath;
}

#endif // Q_OS_ANDROID

// The one place that decides what counts as media. The picker's name filter, the folder-import
// walk and the provisional kind guess all read these lists, so a format can no longer be offered
// by one entry point and skipped by another.
// Containers FFmpeg demuxes, not everything it can be made to open: its own extension table is
// no help here, since half of these demuxers probe instead of matching on a suffix (mpegts and
// mpeg declare none at all) while the ones that do declare cover raw streams, subtitles and
// tracker music. Anything not here can still be dragged onto the bin, where the probe decides.
const QStringList &videoExtensions()
{
    static const QStringList extensions = {
        // MP4 / QuickTime family
        QStringLiteral("mp4"),  QStringLiteral("m4v"),  QStringLiteral("mov"),
        QStringLiteral("3gp"),  QStringLiteral("3g2"),
        // Matroska
        QStringLiteral("mkv"),  QStringLiteral("webm"),
        // AVI / ASF
        QStringLiteral("avi"),  QStringLiteral("wmv"),  QStringLiteral("asf"),
        QStringLiteral("divx"),
        // Flash
        QStringLiteral("flv"),  QStringLiteral("f4v"),
        // MPEG program and transport streams
        QStringLiteral("mpg"),  QStringLiteral("mpeg"), QStringLiteral("m2v"),
        QStringLiteral("ts"),   QStringLiteral("m2ts"), QStringLiteral("mts"),
        QStringLiteral("m2t"),  QStringLiteral("vob"),
        // Ogg, RealMedia
        QStringLiteral("ogv"),  QStringLiteral("rm"),   QStringLiteral("rmvb"),
        // Broadcast and camera
        QStringLiteral("mxf"),  QStringLiteral("dv"),   QStringLiteral("y4m"),
    };
    return extensions;
}

const QStringList &audioExtensions()
{
    static const QStringList extensions = {
        QStringLiteral("mp3"),  QStringLiteral("wav"),  QStringLiteral("aac"),
        QStringLiteral("flac"), QStringLiteral("ogg"),  QStringLiteral("m4a"),
        QStringLiteral("wma"),  QStringLiteral("aiff"), QStringLiteral("aif"),
    };
    return extensions;
}

// Canonical list lives in core so the engine and the project importers can share it.
const QStringList &imageExtensions()
{
    return drift::imageExtensions();
}

// An animated GIF goes through FFmpeg as video so it plays; a single-frame one stays a still that
// can be stretched to any length. Animated WebP is left out: the pinned FFmpeg 7.1 has no decoder
// for it, and newer ones report no duration.
bool isAnimatedImage(const QString &path)
{
    if (QFileInfo(path).suffix().toLower() != QLatin1String("gif"))
        return false;
    QImageReader reader(path);
    return reader.supportsAnimation() && reader.imageCount() != 1;
}

drift::MediaKind kindFrom(const MediaInfo &info, const QString &path)
{
    if (AssetLibrary::isImagePath(path) && !isAnimatedImage(path))
        return drift::MediaKind::Image;

    for (const StreamInfo &stream : info.streams) {
        if (stream.type == StreamInfo::Type::Video && !stream.attachedPicture)
            return drift::MediaKind::Video;
    }
    for (const StreamInfo &stream : info.streams) {
        if (stream.type == StreamInfo::Type::Audio)
            return drift::MediaKind::Audio;
    }
    return drift::MediaKind::Other;
}

drift::MediaKind provisionalKind(const QString &path)
{
    if (AssetLibrary::isModelPath(path))
        return drift::MediaKind::Model3d;
    if (AssetLibrary::isVectorPath(path))
        return drift::MediaKind::Vector;
    if (AssetLibrary::isPdfPath(path))
        return drift::MediaKind::Pdf;
    if (AssetLibrary::isImagePath(path))
        return drift::MediaKind::Image;
    if (AssetLibrary::isAudioPath(path))
        return drift::MediaKind::Audio;
    return drift::MediaKind::Video;
}

// The sizes Drift can generate; a proxy made at any of them is found by name alone.
constexpr int kGeneratedProxySides[] = {360, 540, 720, 1080};

QString formatDuration(drift::TimeUs durationUs)
{
    if (durationUs <= 0)
        return {};

    const int totalSeconds = static_cast<int>(durationUs / drift::kUsPerSecond);
    const int hours = totalSeconds / 3600;
    const int minutes = (totalSeconds % 3600) / 60;
    const int seconds = totalSeconds % 60;

    if (hours > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, QChar('0'))
            .arg(seconds, 2, 10, QChar('0'));
    }

    return QStringLiteral("%1:%2")
        .arg(minutes, 2, 10, QChar('0'))
        .arg(seconds, 2, 10, QChar('0'));
}

// The card's duration text: the file's full length, with the length a bin-preview trim actually
// places on the timeline in parentheses when one is set.
// What a bin-preview trim leaves of the file — the length a clip placed from this asset gets
// (AppController::applyAssetLayout). The full duration when there is no trim.
drift::TimeUs placedDurationUs(const drift::MediaAsset &asset)
{
    const drift::TimeUs trimOut = asset.trimOutUs < 0 ? asset.durationUs : asset.trimOutUs;
    return trimOut - qBound<drift::TimeUs>(0, asset.trimInUs, trimOut);
}

// The card's duration text: the file's full length, with the placed length in parentheses when
// a trim is set.
QString durationLabelFor(const drift::MediaAsset &asset)
{
    // A composite's length follows its sequence, so the label is derived rather than stored.
    if (asset.kind == drift::MediaKind::Composite)
        return formatDuration(asset.durationUs);
    const bool trimmed = asset.trimInUs > 0 || asset.trimOutUs >= 0;
    if (asset.durationLabel.isEmpty() || !trimmed)
        return asset.durationLabel;
    return QStringLiteral("%1 (%2)").arg(asset.durationLabel, formatDuration(placedDurationUs(asset)));
}

// MediaAsset carries one sampleRate/channels pair for the whole file, so a multi-stream source
// has to pick one. It describes the *first* audio stream, matching Clip::audioStreamIndex's
// default of 0 and ensureAudioPresence(), which also breaks on the first. This used to keep
// overwriting with each stream in turn and end up describing the last one, so the same asset
// reported different channel counts depending on which path had populated it.
void fillAudioPresence(drift::MediaAsset &asset, const MediaInfo &info)
{
    bool hasAudio = false;
    for (const StreamInfo &stream : info.streams) {
        if (stream.type != StreamInfo::Type::Audio)
            continue;
        hasAudio = true;
        asset.sampleRate = stream.sampleRate;
        asset.channels = stream.channels;
        if (asset.codecName.isEmpty())
            asset.codecName = stream.codecName;
        break;
    }
    asset.hasAudio = hasAudio;
    asset.hasAudioKnown = true;
}

drift::MediaAsset buildProbedAsset(const QString &absolutePath, const QString &name, const MediaInfo &info,
                                  bool generateThumbnails)
{
    drift::MediaAsset asset;
    asset.name = name;
    asset.path = absolutePath;
    asset.kind = kindFrom(info, absolutePath);
    asset.durationUs = info.durationUs;
    asset.durationLabel =
        asset.kind == drift::MediaKind::Image ? QString() : formatDuration(info.durationUs);

    for (const StreamInfo &stream : info.streams) {
        if (stream.type == StreamInfo::Type::Video && !stream.attachedPicture) {
            asset.width = stream.width;
            asset.height = stream.height;
            asset.fps = stream.fps;
            asset.rotationDegrees = stream.rotationDegrees;
            asset.codecName = stream.codecName;
            if (MediaProbe::isEditFriendlyCodec(stream.codecName)) {
                asset.editFriendly = true;
            }
        }
    }
    fillAudioPresence(asset, info);

    if (generateThumbnails) {
        const QString kindString = drift::mediaKindToString(asset.kind);
        asset.thumbnailPath = MediaThumbnail::generate(absolutePath, kindString);
        asset.filmstripPath = asset.kind == drift::MediaKind::Video
                                  ? MediaThumbnail::generateFilmstrip(absolutePath, kindString)
                                  : asset.thumbnailPath;
    }
    return asset;
}

// nullopt when neither Qt nor the FFmpeg fallback can read the file. The suffix is on the import
// whitelist, so reaching that means a format Drift claims to support has no decoder here at all.
// Returning a zero-sized asset instead, which is what this used to do, left a row in the bin that
// silently rendered as nothing.
std::optional<drift::MediaAsset> buildImageAsset(const QString &absolutePath, const QString &name)
{
    const QString kindString = drift::mediaKindToString(drift::MediaKind::Image);
    const QString thumb = MediaThumbnail::generate(absolutePath, kindString);
    const QSize size = drift::stillImageSize(absolutePath);

    if (size.isEmpty()) {
        qWarning("import: cannot read image %s. Qt decodes: %s", qPrintable(absolutePath),
                 QImageReader::supportedImageFormats().join(", ").constData());
        return std::nullopt;
    }

    drift::MediaAsset asset;
    asset.name = name;
    asset.path = absolutePath;
    asset.kind = drift::MediaKind::Image;
    asset.width = size.width();
    asset.height = size.height();
    asset.thumbnailPath = thumb;
    asset.filmstripPath = thumb;
    asset.hasAudio = false;
    asset.hasAudioKnown = true;
    return asset;
}

// A Lottie or SVG document: parsed by the vector renderer rather than probed by FFmpeg, which
// would only report "unknown format" for a .json.
std::optional<drift::MediaAsset> buildVectorAsset(const QString &absolutePath, const QString &name)
{
    drift::VectorSource source;
    source.path = absolutePath;
    source.kind = drift::vec::detectVectorKind(drift::vec::vectorSourceBytes(source));
    if (const auto probed = drift::vec::probeVectorSource(source); !probed) {
        qWarning("import: %s is not a Lottie/SVG document: %s", qPrintable(absolutePath), qPrintable(probed.error()));
        return std::nullopt;
    }
    const QString thumb =
        MediaThumbnail::generate(absolutePath, drift::mediaKindToString(drift::MediaKind::Vector));

    drift::MediaAsset asset;
    asset.name = source.title.isEmpty() ? name : source.title;
    asset.path = absolutePath;
    asset.kind = drift::MediaKind::Vector;
    asset.width = source.width;
    asset.height = source.height;
    asset.fps = source.fps;
    asset.durationUs = source.durationUs;
    asset.durationLabel = formatDuration(source.durationUs);
    asset.thumbnailPath = thumb;
    asset.filmstripPath = thumb;
    asset.hasAudio = false;
    asset.hasAudioKnown = true;
    return asset;
}

// A PDF: sized from its first page when the PDF viewer addon is installed, otherwise A4. The page
// count is not kept on the asset; the clip probes it when attached.
std::optional<drift::MediaAsset> buildPdfAsset(const QString &absolutePath, const QString &name)
{
    drift::PdfSource source;
    source.path = absolutePath;
    QSizeF firstPage(595.0, 842.0);
    if (drift::probePdfSource(source) && !source.pageSizes.first().isEmpty())
        firstPage = source.pageSizes.first();
    const QString thumb =
        MediaThumbnail::generate(absolutePath, drift::mediaKindToString(drift::MediaKind::Pdf));

    drift::MediaAsset asset;
    asset.name = name;
    asset.path = absolutePath;
    asset.kind = drift::MediaKind::Pdf;
    asset.width = qRound(firstPage.width() * 2.0);
    asset.height = qRound(firstPage.height() * 2.0);
    asset.thumbnailPath = thumb;
    asset.filmstripPath = thumb;
    asset.hasAudio = false;
    asset.hasAudioKnown = true;
    return asset;
}

// A glTF binary: parsed by the model loader. No thumbnail — the bin shows a placeholder icon.
// A Gaussian splat is loaded through the renderer's cache instead, which validates it and leaves
// it warm for the clip that is added next.
std::optional<drift::MediaAsset> buildModelAsset(const QString &absolutePath, const QString &name)
{
    if (drift::isSplatPath(absolutePath)) {
        if (const auto splat = drift::model3d::loadSplatSceneCached(absolutePath); !splat) {
            qWarning("import: %s is not a usable Gaussian splat: %s", qPrintable(absolutePath),
                     qPrintable(splat.error()));
            return std::nullopt;
        }
        drift::MediaAsset asset;
        asset.name = name;
        asset.path = absolutePath;
        asset.kind = drift::MediaKind::Model3d;
        asset.hasAudio = false;
        asset.hasAudioKnown = true;
        return asset;
    }
    const auto model = drift::loadModelAssetCached(absolutePath);
    if (!model) {
        qWarning("import: %s is not a usable glTF binary: %s", qPrintable(absolutePath),
                 qPrintable(drift::modelAssetWarning(absolutePath)));
        return std::nullopt;
    }
    drift::MediaAsset asset;
    asset.name = name;
    asset.path = absolutePath;
    asset.kind = drift::MediaKind::Model3d;
    asset.durationUs = model->animations.isEmpty() ? 0 : model->animations.first().durationUs;
    asset.durationLabel = formatDuration(asset.durationUs);
    asset.hasAudio = false;
    asset.hasAudioKnown = true;
    return asset;
}

// Reads everything the bin needs about a file. Blocking, so it only ever runs on a worker
// thread — shared by the import path and the replace path.
std::optional<drift::MediaAsset> probeAsset(const QString &absolutePath, bool imageOnly,
                                            MediaInfo *infoOut = nullptr, bool generateThumbnails = true)
{
    // A sequence path's file name is the whole pattern plus "#start=..."; the bin shows the
    // range instead.
    const std::optional<drift::ImageSequence> sequence = drift::parseImageSequencePath(absolutePath);
    const QString name = sequence
        ? drift::imageSequenceDisplayName(*sequence, drift::imageSequenceFrames(*sequence).size())
        : QFileInfo(absolutePath).fileName();
    if (AssetLibrary::isModelPath(absolutePath))
        return buildModelAsset(absolutePath, name);
    if (AssetLibrary::isVectorPath(absolutePath))
        return buildVectorAsset(absolutePath, name);
    if (AssetLibrary::isPdfPath(absolutePath))
        return buildPdfAsset(absolutePath, name);
    if (imageOnly && !isAnimatedImage(absolutePath))
        return buildImageAsset(absolutePath, name);

    const MediaInfo info = MediaProbe::probe(absolutePath);
    if (!info.ok)
        return std::nullopt;
    if (infoOut)
        *infoOut = info;
    return buildProbedAsset(absolutePath, name, info, generateThumbnails);
}

// Footage whose decode, not its composite, is what makes live preview stutter. The preview
// already decodes at canvas size, so plain resolution only counts well past 1080p.
bool wantsPreviewProxy(const MediaInfo &info)
{
    for (const StreamInfo &stream : info.streams) {
        if (stream.type != StreamInfo::Type::Video || stream.attachedPicture)
            continue;
        // A proxy is plain yuv420p, so it would preview the clip opaque.
        if (stream.hasAlpha)
            return false;
        const int shortSide = std::min(stream.width, stream.height);
        if (shortSide > 1080)
            return true;
#ifdef Q_OS_ANDROID
        if (shortSide >= 1080 && stream.fps > 60.5)
            return true;
#endif
        const bool heavyCodec = stream.codecName == QLatin1String("hevc")
            || stream.codecName == QLatin1String("av1") || stream.codecName == QLatin1String("vp9");
        if (!heavyCodec)
            return false;
        // 10-bit is where hardware decoders most often bow out and the CPU takes over.
        return stream.bitDepth > 8
            || QSettings().value(QStringLiteral("preview/decodeMode")).toString()
                   == QLatin1String("software");
    }
    return false;
}

} // namespace

bool AssetLibrary::isVideoPath(const QString &path)
{
    return videoExtensions().contains(QFileInfo(path).suffix().toLower());
}

bool AssetLibrary::isAudioPath(const QString &path)
{
    return audioExtensions().contains(QFileInfo(path).suffix().toLower());
}

bool AssetLibrary::isImagePath(const QString &path)
{
    return imageExtensions().contains(QFileInfo(path).suffix().toLower());
}

// Lottie and SVG. An asset's kind is persisted, so a project whose SVG was imported while it
// still counted as an image keeps its image clips; only new imports and relinks become vector
// clips, which is what gives them the svg.* restyling. A .lottie bundle is unpacked into plain
// .json on import (see importFilesReturningIds), so it never reaches the probe under its own name.
bool AssetLibrary::isVectorPath(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    return suffix == QLatin1String("json") || suffix == QLatin1String("svg") || drift::isDotLottiePath(path);
}

bool AssetLibrary::isPdfPath(const QString &path)
{
    return QFileInfo(path).suffix().toLower() == QLatin1String("pdf");
}

// A .glb, or a Gaussian splat input. For a .glb only the binary container counts: a .gltf
// references sidecar .bin/texture files that bundling and relink would not carry along. A .sog is
// claimed by its suffix; a .ply, .zip or meta.json only when the file exists and its content says
// splat, so plain zips and mesh PLYs stay out. Folders are not importable as splats.
bool AssetLibrary::isModelPath(const QString &path)
{
    const QFileInfo info(path);
    const QString suffix = info.suffix().toLower();
    if (suffix == QLatin1String("glb") || suffix == QLatin1String("sog"))
        return true;
    const QString name = info.fileName().toLower();
    const bool candidate = suffix == QLatin1String("ply") || suffix == QLatin1String("zip")
                           || name == QLatin1String("meta.json") || name == QLatin1String("lod-meta.json");
    return candidate && info.isFile() && drift::isSplatPath(path);
}

bool AssetLibrary::isMediaPath(const QString &path)
{
    return isVideoPath(path) || isAudioPath(path) || isImagePath(path) || isVectorPath(path)
        || isPdfPath(path) || isModelPath(path);
}

// A picked document's DISPLAY_NAME is whatever its provider chose to report, and the import copy
// has to carry it as a real file name: the bin, the clip labels and the export default all show
// it, and the kind guess reads the extension off it. Four things in it are not storable:
//
//   - Path separators, which would write the copy outside its import directory entirely.
//   - Control characters and the reserved set `: * ? " < > |`. App data is not always a plain
//     ext4 directory — on the emulated and removable volumes it can land on, those are rejected
//     outright, and the copy fails with nothing to explain it.
//   - Trailing dots and spaces, which the same volumes silently drop rather than store, so the
//     name that comes back is not the name that was asked for.
//   - Length. A file-based-encryption volume — which is what a Samsung Secure Folder container
//     is — stores names encrypted, and it is the *encrypted* form that has to fit the 255-byte
//     limit, so the plaintext budget is far smaller than it looks.
//
// Truncation keeps the extension: everything downstream that decides what a file is reads it.
QString AssetLibrary::sanitizedImportFileName(const QString &displayName)
{
    // Room for the ".part" the copy is staged under, and for the " (2)" a collision adds, well
    // inside what an encrypted name expands to.
    constexpr int kMaxNameBytes = 120;
    static const QString reserved = QStringLiteral("/\\:*?\"<>|");

    QString name;
    name.reserve(displayName.size());
    for (const QChar ch : displayName)
        name.append(ch.unicode() < 0x20 || ch == QChar(0x7F) || reserved.contains(ch)
                        ? QLatin1Char('_')
                        : ch);

    name = name.trimmed();
    if (name.toUtf8().size() > kMaxNameBytes) {
        const QString suffix = QFileInfo(name).suffix();
        // A "suffix" that long is not one — it is a dot somewhere in a very long name, and
        // keeping it would leave no room for the name itself.
        QString tail = suffix.isEmpty() || suffix.toUtf8().size() > kMaxNameBytes / 2
                           ? QString()
                           : QLatin1Char('.') + suffix;
        QString stem = name.chopped(tail.size());
        const qsizetype budget = kMaxNameBytes - tail.toUtf8().size();
        while (!stem.isEmpty() && stem.toUtf8().size() > budget)
            stem.chop(1);
        // Chopping by code unit can strand the leading half of a surrogate pair.
        if (!stem.isEmpty() && stem.back().isHighSurrogate())
            stem.chop(1);
        name = stem + tail;
    }

    while (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
        name.chop(1);
    if (name.isEmpty())
        name = QStringLiteral("import.bin");
    return name;
}

QString AssetLibrary::mediaNameFilter() const
{
    static const QString pattern = [] {
        QStringList globs;
        for (const QStringList *group : {&videoExtensions(), &audioExtensions(), &imageExtensions()}) {
            for (const QString &extension : *group)
                globs.append(QStringLiteral("*.") + extension);
        }
        globs.append(QStringLiteral("*.json"));
        globs.append(QStringLiteral("*.lottie"));
        globs.append(QStringLiteral("*.glb"));
        globs.append(QStringLiteral("*.sog"));
        globs.append(QStringLiteral("*.ply"));
        globs.append(QStringLiteral("*.zip"));
        globs.append(QStringLiteral("*.pdf"));
        return globs.join(QLatin1Char(' '));
    }();
    return tr("Media files (%1)").arg(pattern);
}

bool AssetLibrary::sandboxed() const
{
#if defined(Q_OS_ANDROID)
    return false;
#else
    return qEnvironmentVariableIsSet("FLATPAK_ID") || QFile::exists(QStringLiteral("/.flatpak-info"))
        || qEnvironmentVariableIsSet("SNAP");
#endif
}

AssetLibrary::AssetLibrary(QObject *parent)
    : QAbstractListModel(parent)
{
    // Re-broadcast every row-count change as countChanged so QML bindings on
    // `count` stay live without each mutation site having to remember to emit.
    connect(this, &QAbstractItemModel::rowsInserted, this, &AssetLibrary::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &AssetLibrary::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &AssetLibrary::countChanged);

    connect(this, &QAbstractItemModel::rowsInserted, this, &AssetLibrary::snapshotAssets);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &AssetLibrary::snapshotAssets);
    connect(this, &QAbstractItemModel::modelReset, this, &AssetLibrary::snapshotAssets);

    // Probe and thumbnail jobs can each open a decoder and spawn FFmpeg threads.
    // Bound simultaneous imports so they do not compete with playback for every CPU core.
    m_jobs.setMaxThreadCount(qBound(1, QThread::idealThreadCount() / 4, 3));
    m_proxyPool.setMaxThreadCount(1);
    connect(this, &AssetLibrary::proxyStateChanged, this, &AssetLibrary::bumpBadges);
    // Path changes: a replace, a conversion landing, or an undo of either, each of which can
    // change whether a proxy, the VFR check or the edit-friendly mark apply.
    connect(this, &AssetLibrary::assetCardChanged, this, &AssetLibrary::bumpBadges);
}

// Every probe and thumbnail job captures `this` and posts its result back to this object, so
// none of them may outlive it. clear() drops the ones that have not started — an import of a
// few hundred files leaves a long queue, and there is no reason to run it to completion just
// to throw the answers away — and waitForDone() waits out the handful already running.
// Results that did get posted are ordinary queued events, which ~QObject discards.
AssetLibrary::~AssetLibrary()
{
    m_jobs.clear();
    m_jobs.waitForDone();
    m_proxyCancel.storeRelaxed(1);
    m_proxyPool.waitForDone();
}

QList<QString> AssetLibrary::currentPaths() const
{
    if (!m_project)
        return {};

    QList<QString> paths;
    paths.reserve(m_project->assetOrder().size());
    for (const QString &id : m_project->assetOrder()) {
        const drift::MediaAsset *asset = m_project->asset(id);
        paths.append(asset ? asset->path : QString{});
    }
    return paths;
}

QList<QString> AssetLibrary::currentFolderIds() const
{
    if (!m_project)
        return {};

    QList<QString> folderIds;
    folderIds.reserve(m_project->assetOrder().size());
    for (const QString &id : m_project->assetOrder()) {
        const drift::MediaAsset *asset = m_project->asset(id);
        folderIds.append(asset ? asset->folderId : QString{});
    }
    return folderIds;
}

QList<QString> AssetLibrary::currentEdits() const
{
    if (!m_project)
        return {};

    QList<QString> edits;
    edits.reserve(m_project->assetOrder().size());
    for (const QString &id : m_project->assetOrder()) {
        const drift::MediaAsset *asset = m_project->asset(id);
        edits.append(asset ? QStringLiteral("%1|%2|%3")
                                 .arg(asset->rotationOverride)
                                 .arg(asset->trimInUs)
                                 .arg(asset->trimOutUs)
                           : QString{});
    }
    return edits;
}

QList<QString> AssetLibrary::currentLabState() const
{
    if (!m_project)
        return {};

    QList<QString> state;
    state.reserve(m_project->assetOrder().size());
    for (const QString &id : m_project->assetOrder()) {
        const drift::MediaAsset *asset = m_project->asset(id);
        if (!asset) {
            state.append(QString{});
            continue;
        }
        int favorites = 0;
        for (const drift::SourceRange &range : asset->ranges)
            favorites += range.rating > 0 ? 1 : 0;
        state.append(QStringLiteral("%1|%2|%3").arg(asset->rating).arg(asset->ranges.size()).arg(favorites));
    }
    return state;
}

void AssetLibrary::refreshLabRoles()
{
    const QList<QString> state = currentLabState();
    if (state == m_syncedLab)
        return;
    for (int i = 0; i < state.size(); ++i) {
        if (i < m_syncedLab.size() && m_syncedLab.at(i) == state.at(i))
            continue;
        emitAssetRowChanged(i, {RatingRole, RangeCountRole, FavoriteRangeCountRole});
    }
    m_syncedLab = state;
}

void AssetLibrary::snapshotAssets()
{
    m_syncedOrder = m_project ? m_project->assetOrder() : QList<QString>{};
    m_syncedPaths = currentPaths();
    m_syncedFolderIds = currentFolderIds();
    m_syncedEdits = currentEdits();
    m_syncedLab = currentLabState();
}

void AssetLibrary::syncToProject()
{
    // An undo can bring back an asset without its preview: ensurePreview may try again.
    m_previewTried.clear();
    if (!m_project)
        return;

    // Undo/redo assigns the whole project behind this model's back. Resetting
    // unconditionally would rebuild every card on every unrelated timeline
    // undo, so only an actual order change is worth the churn.
    if (m_syncedOrder != m_project->assetOrder()) {
        beginResetModel();
        endResetModel();
        refreshSidecars();
        refreshMissing();
        m_syncedLab = currentLabState();
        return;
    }

    // An undone source replace or folder move leaves the order untouched — same row, same id,
    // different file or folder — so both have to be compared too or the card keeps showing stale
    // data. Only the rows that actually changed are re-read.
    refreshLabRoles();
    const QList<QString> paths = currentPaths();
    const QList<QString> folderIds = currentFolderIds();
    const QList<QString> edits = currentEdits();
    if (paths == m_syncedPaths && folderIds == m_syncedFolderIds && edits == m_syncedEdits)
        return;

    QStringList movedIds;
    for (int i = 0; i < paths.size(); ++i) {
        const bool pathChanged = i >= m_syncedPaths.size() || m_syncedPaths.at(i) != paths.at(i);
        const bool folderChanged =
            i >= m_syncedFolderIds.size() || m_syncedFolderIds.at(i) != folderIds.at(i);
        const bool editChanged = i >= m_syncedEdits.size() || m_syncedEdits.at(i) != edits.at(i);
        if (!pathChanged && !folderChanged && !editChanged)
            continue;
        // Empty roles: every role may have moved with the file. A folder-only change only
        // touches FolderIdRole.
        emitAssetRowChanged(i, pathChanged ? QList<int>{}
                               : folderChanged ? QList<int>{FolderIdRole}
                                               : QList<int>{DurationRole, ThumbnailPathRole, FilmstripPathRole});
        const QString assetId = m_project->assetIdAt(i);
        if (pathChanged)
            movedIds.append(assetId);
        if (pathChanged || editChanged) {
            emit assetMetadataChanged(assetId);
            emit assetCardChanged(assetId);
        }
        // The snapshot an undo/redo restored was taken with the thumbnail for that rotation/trim
        // still being generated (setAssetRotation/setAssetTrim clear it and kick a job), so it
        // may well hold an empty path — nothing else will fill it in.
        if (editChanged) {
            const drift::MediaAsset *asset = m_project->asset(assetId);
            if (asset && (asset->thumbnailPath.isEmpty() || asset->filmstripPath.isEmpty()))
                startThumbJob(assetId);
        }
    }
    m_syncedPaths = paths;
    m_syncedFolderIds = folderIds;
    m_syncedEdits = edits;
    refreshMissing();
    if (!movedIds.isEmpty())
        refreshSidecars(movedIds);
}

void AssetLibrary::setProject(drift::Project *project, bool newDocument)
{
    m_previewTried.clear();
    beginResetModel();
    if (newDocument || m_project != project) {
        m_probeToken.clear();
        m_refreshPending.clear();
        m_autoProxyPending.clear();
        m_proxyErrors.clear();
    }
    m_project = project;
    m_importPending.clear();
    m_thumbPending.clear();
    m_audioProbePending.clear();
    m_frameRateProbePending.clear();
    m_healthPending.clear();
    if (newDocument)
        m_health.clear();
    endResetModel();
    refreshSidecars();
    refreshMissing();
}

int AssetLibrary::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid() || !m_project)
        return 0;
    return m_project->assetOrder().size();
}

const drift::MediaAsset *AssetLibrary::assetAtIndex(int index) const
{
    if (!m_project || index < 0 || index >= m_project->assetOrder().size())
        return nullptr;
    return m_project->asset(m_project->assetIdAt(index));
}

drift::MediaAsset *AssetLibrary::assetAtIndex(int index)
{
    if (!m_project || index < 0 || index >= m_project->assetOrder().size())
        return nullptr;
    return m_project->asset(m_project->assetIdAt(index));
}

QVariant AssetLibrary::data(const QModelIndex &index, int role) const
{
    const drift::MediaAsset *asset = assetAtIndex(index.row());
    if (!index.isValid() || !asset)
        return {};

    switch (role) {
    case IdRole:
        return asset->id;
    case NameRole:
        return asset->name;
    case KindRole:
        return drift::mediaKindToString(asset->kind);
    case DurationRole:
        return durationLabelFor(*asset);
    case DurationSecondsRole:
        return drift::usToSeconds(asset->durationUs);
    case PathRole:
        return asset->path;
    case ThumbnailPathRole:
        return asset->thumbnailPath;
    case FilmstripPathRole:
        return asset->filmstripPath;
    case FolderIdRole:
        return asset->folderId;
    case RatingRole:
        return asset->rating;
    case RangeCountRole:
        return asset->ranges.size();
    case FavoriteRangeCountRole:
        return static_cast<int>(std::count_if(asset->ranges.cbegin(), asset->ranges.cend(),
                                              [](const drift::SourceRange &r) { return r.rating > 0; }));
    case MaskRoleRole:
        return asset->maskRole;
    case MediaHealthRole: {
        const auto it = m_health.constFind(asset->id);
        if (it == m_health.cend() || it->path != asset->path)
            return QString();
        return it->health.state == drift::repair::QuickHealth::State::Ok ? QStringLiteral("ok")
            : it->health.state == drift::repair::QuickHealth::State::Damaged ? QStringLiteral("damaged")
                                                                             : QString();
    }
    default:
        return {};
    }
}

QHash<int, QByteArray> AssetLibrary::roleNames() const
{
    return {
        {IdRole, "id"},
        {NameRole, "name"},
        {KindRole, "kind"},
        {DurationRole, "duration"},
        {DurationSecondsRole, "durationSeconds"},
        {PathRole, "path"},
        {ThumbnailPathRole, "thumbnailPath"},
        {FilmstripPathRole, "filmstripPath"},
        {FolderIdRole, "folderId"},
        {RatingRole, "rating"},
        {RangeCountRole, "rangeCount"},
        {FavoriteRangeCountRole, "favoriteRangeCount"},
        {MaskRoleRole, "maskRole"},
        {MediaHealthRole, "mediaHealth"},
    };
}

bool AssetLibrary::containsPath(const QString &path) const
{
    return indexOfPath(path) >= 0;
}

int AssetLibrary::indexOfPath(const QString &path) const
{
    if (!m_project)
        return -1;

    const QString normalized = QFileInfo(path).absoluteFilePath();
    for (int i = 0; i < m_project->assetOrder().size(); ++i) {
        const drift::MediaAsset *asset = assetAtIndex(i);
        if (asset && asset->path == normalized)
            return i;
    }
    return -1;
}

int AssetLibrary::indexOfId(const QString &id) const
{
    if (!m_project)
        return -1;
    return m_project->assetIndex(id);
}

QString AssetLibrary::assetIdAt(int index) const
{
    if (!m_project)
        return {};
    return m_project->assetIdAt(index);
}

void AssetLibrary::emitAssetRowChanged(int index, const QList<int> &roles)
{
    if (index < 0)
        return;
    const QModelIndex modelIndex = createIndex(index, 0);
    emit dataChanged(modelIndex, modelIndex, roles);
}

void AssetLibrary::ensurePreview(int index)
{
    const drift::MediaAsset *asset = assetAtIndex(index);
    // Audio has no thumbnail to make; composites get theirs elsewhere.
    if (!asset || asset->kind == drift::MediaKind::Composite || asset->kind == drift::MediaKind::Audio
        || m_thumbPending.contains(asset->id) || m_importPending.contains(asset->id)
        || m_previewTried.contains(asset->id))
        return;
    if (asset->thumbnailPath.isEmpty() || asset->filmstripPath.isEmpty()) {
        m_previewTried.insert(asset->id);
        startThumbJob(asset->id);
    }
}

void AssetLibrary::startThumbJob(const QString &assetId)
{
    if (!m_project || assetId.isEmpty())
        return;
    if (m_thumbPending.contains(assetId)) {
        // A rotation/trim change landed while the previous job for this asset was still running.
        // That job was scheduled against the old settings, so its result (about to be accepted in
        // applyThumbResult purely because the source path still matches) would otherwise become a
        // permanently stale thumbnail with nothing left to trigger a redo. Remember to redo it
        // the moment the in-flight job lands instead of just dropping this request.
        m_thumbStale.insert(assetId);
        return;
    }

    drift::MediaAsset *asset = m_project->asset(assetId);
    // A composite has no file to probe or thumbnail.
    if (!asset || asset->kind == drift::MediaKind::Composite)
        return;

    const bool needThumb = asset->thumbnailPath.isEmpty() || !QFileInfo::exists(asset->thumbnailPath);
    const bool needStrip = asset->kind == drift::MediaKind::Video
                           && (asset->filmstripPath.isEmpty() || !QFileInfo::exists(asset->filmstripPath));
    if (!needThumb && !needStrip) {
        if (asset->kind != drift::MediaKind::Video && !asset->thumbnailPath.isEmpty()
            && asset->filmstripPath != asset->thumbnailPath) {
            asset->filmstripPath = asset->thumbnailPath;
            emitAssetRowChanged(indexOfId(assetId), {FilmstripPathRole});
        }
        return;
    }

    m_thumbPending.insert(assetId);
    const QString path = asset->path;
    const drift::MediaKind kind = asset->kind;
    const int rotationOverride = asset->rotationOverride;
    // The bin's cover thumbnail is the frame at a trim's "Set In" point, not always frame 0.
    const qint64 trimInUs = asset->trimInUs;

    (void)QtConcurrent::run(&m_jobs, [this, assetId, path, kind, needThumb, needStrip, rotationOverride,
                                      trimInUs]() {
        const QString kindString = drift::mediaKindToString(kind);
        QString thumb;
        QString strip;
        if (needThumb)
            thumb = MediaThumbnail::generate(path, kindString, rotationOverride, trimInUs);
        if (needStrip)
            strip = MediaThumbnail::generateFilmstrip(path, kindString, rotationOverride);
        else if (!thumb.isEmpty() && kind != drift::MediaKind::Video)
            strip = thumb;

        QMetaObject::invokeMethod(
            this,
            [this, assetId, path, thumb, strip]() { applyThumbResult(assetId, path, thumb, strip); },
            Qt::QueuedConnection);
    });
}

void AssetLibrary::applyThumbResult(const QString &assetId, const QString &sourcePath,
                                    const QString &thumb, const QString &strip)
{
    m_thumbPending.remove(assetId);
    // A rotation/trim change arrived while this job was in flight, so this result reflects
    // settings that are no longer current — apply it anyway (better than staying blank/stale a
    // moment longer) but immediately redo it against whatever the asset's settings are now.
    const bool wasStale = m_thumbStale.remove(assetId);

    if (!m_project) {
        return;
    }

    drift::MediaAsset *asset = m_project->asset(assetId);
    // The source was replaced while this job ran, so these frames are of a file the row no
    // longer points at.
    if (!asset || asset->path != sourcePath) {
        return;
    }

    // Discard rather than apply-then-immediately-redo: this result was generated against
    // settings that are already outdated, and briefly showing it would just be a flash.
    if (wasStale) {
        startThumbJob(assetId);
        return;
    }

    bool changed = false;
    if (!thumb.isEmpty() && asset->thumbnailPath != thumb) {
        asset->thumbnailPath = thumb;
        changed = true;
    }
    if (!strip.isEmpty() && asset->filmstripPath != strip) {
        asset->filmstripPath = strip;
        changed = true;
    } else if (asset->kind != drift::MediaKind::Video && !asset->thumbnailPath.isEmpty()
               && asset->filmstripPath != asset->thumbnailPath) {
        asset->filmstripPath = asset->thumbnailPath;
        changed = true;
    }

    if (!changed)
        return;

    emitAssetRowChanged(indexOfId(assetId), {ThumbnailPathRole, FilmstripPathRole});
    emit assetMetadataChanged(assetId);

    // Clips placed before this existed copied empty paths, and the timeline draws no filmstrip
    // without one: give them these.
    bool filled = false;
    m_project->forEachTrackList([&](QList<drift::Track> &tracks) {
        for (drift::Track &track : tracks)
            for (drift::Clip &clip : track.clips) {
                if (clip.assetId != assetId || clip.path != asset->path)
                    continue;
                if (clip.thumbnailPath.isEmpty() && !asset->thumbnailPath.isEmpty()) {
                    clip.thumbnailPath = asset->thumbnailPath;
                    filled = true;
                }
                if (clip.filmstripPath.isEmpty() && !asset->filmstripPath.isEmpty()) {
                    clip.filmstripPath = asset->filmstripPath;
                    filled = true;
                }
            }
    });
    if (filled)
        emit clipPreviewsFilled();
}

void AssetLibrary::refreshMediaAt(int index)
{
    drift::MediaAsset *asset = assetAtIndex(index);
    if (!asset)
        return;
    startThumbJob(asset->id);
}

void AssetLibrary::startImportJob(const QString &assetId, const QString &absolutePath, bool imageOnly)
{
    if (assetId.isEmpty() || m_importPending.contains(assetId))
        return;

    m_importPending.insert(assetId);
    if (m_deferPreviews)
        m_previewsDeferred.insert(assetId);

    (void)QtConcurrent::run(&m_jobs, [this, assetId, absolutePath, imageOnly]() {
        // Taken before the probe: a file still being written must not get its final size and
        // mtime recorded against a duration read from its partial contents.
        drift::MediaAsset fingerprint;
        fingerprint.path = absolutePath;
        drift::stampSourceFingerprint(fingerprint);
        MediaInfo info;
        const std::optional<drift::MediaAsset> probed = probeAsset(absolutePath, imageOnly, &info, false);
        drift::MediaAsset filled = probed.value_or(drift::MediaAsset{});
        filled.path = absolutePath;
        filled.sourceSize = fingerprint.sourceSize;
        filled.sourceModifiedMs = fingerprint.sourceModifiedMs;
        const bool ok = probed.has_value();
        const bool video = ok && filled.kind == drift::MediaKind::Video;
        const bool suggestProxy = video && wantsPreviewProxy(info);
        QMetaObject::invokeMethod(
            this,
            [this, assetId, filled, ok, suggestProxy]() {
                applyImportResult(assetId, filled, ok, suggestProxy);
            },
            Qt::QueuedConnection);
    });
}

bool AssetLibrary::startReplaceProbe(int index, const QString &absolutePath)
{
    const drift::MediaAsset *asset = assetAtIndex(index);
    if (!asset || absolutePath.isEmpty())
        return false;

    const QString assetId = asset->id;
    if (m_importPending.contains(assetId))
        return false;

    m_importPending.insert(assetId);
    const bool imageOnly = isImagePath(absolutePath);
    // Same path, new content: the probe's own thumbnail lookup would hit the old pictures.
    if (absolutePath == asset->path) {
        emit sourceContentChanging(absolutePath);
        m_health.remove(assetId);
    }

    const quint64 token = ++m_lastProbeToken;
    m_probeToken.insert(assetId, token);
    (void)QtConcurrent::run(&m_jobs, [this, assetId, absolutePath, imageOnly, token]() {
        drift::MediaAsset fingerprint;
        fingerprint.path = absolutePath;
        drift::stampSourceFingerprint(fingerprint);
        const std::optional<drift::MediaAsset> probed = probeAsset(absolutePath, imageOnly);
        drift::MediaAsset filled = probed.value_or(drift::MediaAsset{});
        filled.path = absolutePath;
        filled.sourceSize = fingerprint.sourceSize;
        filled.sourceModifiedMs = fingerprint.sourceModifiedMs;
        const bool ok = probed.has_value();

        QMetaObject::invokeMethod(
            this,
            [this, assetId, filled, ok, token]() {
                // Superseded by a newer probe of the same asset (see m_probeToken). Touching
                // anything here would clear that probe's pending flag and refresh mark, and hand
                // it this older result; it lands on its own and finishes the job.
                if (m_probeToken.value(assetId) != token)
                    return;
                m_probeToken.remove(assetId);
                m_importPending.remove(assetId);
                const QScopedValueRollback delivering(m_completingProbeToken, token);
                emit assetSourceProbed(assetId, filled, ok);
            },
            Qt::QueuedConnection);
    });
    return true;
}

bool AssetLibrary::startRefreshProbe(int index)
{
    const drift::MediaAsset *asset = assetAtIndex(index);
    if (!asset || !QFileInfo(asset->path).isFile())
        return false;
    const QString assetId = asset->id;
    if (!startReplaceProbe(index, asset->path))
        return false;
    m_refreshPending.insert(assetId);
    return true;
}

bool AssetLibrary::sourceNeedsRefresh(int index) const
{
    const drift::MediaAsset *asset = assetAtIndex(index);
    // Not a plain file (an image sequence, a composite): nothing to fingerprint or re-read.
    if (!asset || !QFileInfo(asset->path).isFile())
        return false;
    return !drift::sourceFingerprintKnown(*asset) || drift::sourceChangedOnDisk(*asset);
}

bool AssetLibrary::applyProbedSource(const QString &assetId, const drift::MediaAsset &filled)
{
    if (!m_project)
        return false;

    const int index = indexOfId(assetId);
    drift::MediaAsset *asset = index < 0 ? nullptr : m_project->asset(assetId);
    if (!asset)
        return false;

    const QString id = asset->id;
    const QString folderId = asset->folderId;
    *asset = filled;
    asset->id = id;
    asset->folderId = folderId;

    // Jobs still in flight were started against the old file. They drop themselves on landing
    // because the path they probed no longer matches; clearing the pending flags is what lets
    // the replacement start its own.
    m_thumbPending.remove(assetId);
    m_audioProbePending.remove(assetId);

    snapshotAssets();
    emitAssetRowChanged(index,
                        {NameRole, KindRole, DurationRole, DurationSecondsRole, PathRole,
                         ThumbnailPathRole, FilmstripPathRole});
    emit assetMetadataChanged(assetId);
    emit assetCardChanged(assetId);
    refreshSidecars({assetId});
    refreshMissing();
    return true;
}

void AssetLibrary::applyImportResult(const QString &assetId, const drift::MediaAsset &filled, bool ok,
                                     bool suggestProxy)
{
    m_importPending.remove(assetId);
    const bool previewsDeferred = m_previewsDeferred.remove(assetId);
    // Flushed on every way out below, so a failed or withdrawn last probe still delivers the
    // suggestions the rest of the batch collected.
    const auto flushSuggestions = qScopeGuard([this] {
        if (!m_importPending.isEmpty()
            || (m_suggestProxyIds.isEmpty() && m_suggestVfrIds.isEmpty()))
            return;
        // Here, not in the UI, so "always" also works for an import nobody is watching (an agent's).
        QStringList proxyIds = std::exchange(m_suggestProxyIds, {});
        if (m_proxySuggestionMode == QLatin1String("always")) {
            // Queued once a fresh sidecar scan has landed (see refreshSidecars), which finds a proxy
            // already on disk; this scan is the one guaranteed to finish after this point.
            for (const QString &id : std::as_const(proxyIds))
                m_autoProxyPending.insert(id);
            refreshSidecars(proxyIds);
            proxyIds.clear();
        } else if (m_proxySuggestionMode == QLatin1String("never")) {
            proxyIds.clear();
        }
        const QStringList vfrIds = std::exchange(m_suggestVfrIds, {});
        if (!proxyIds.isEmpty() || !vfrIds.isEmpty())
            emit importSuggestions(proxyIds, vfrIds);
    });
    if (!m_project)
        return;

    const int index = indexOfId(assetId);
    if (index < 0)
        return;

    if (!ok) {
        const drift::MediaAsset *failing = m_project->asset(assetId);
        const QString name = failing ? failing->name : QString();
        const QString path = failing ? failing->path : QString();
        beginRemoveRows({}, index, index);
        m_project->assets().remove(assetId);
        m_project->assetOrder().removeAll(assetId);
        endRemoveRows();
        // A phone or camera clip cut off before its index was written fails the probe outright;
        // that is the file Media Repair exists for, so find out whether this is one. The check
        // decides which of the two signals fires, so the user gets one message for the file.
        if (!path.isEmpty() && isVideoPath(path))
            checkFailedImport(path, name);
        else
            emit assetImportFailed(name);
        return;
    }

    drift::MediaAsset *asset = m_project->asset(assetId);
    if (!asset)
        return;

    asset->name = filled.name;
    asset->kind = filled.kind;
    asset->durationUs = filled.durationUs;
    asset->durationLabel = filled.durationLabel;
    asset->path = filled.path;
    asset->width = filled.width;
    asset->height = filled.height;
    asset->fps = filled.fps;
    asset->rotationDegrees = filled.rotationDegrees;
    asset->sampleRate = filled.sampleRate;
    asset->channels = filled.channels;
    asset->codecName = filled.codecName;
    asset->hasAudio = filled.hasAudio;
    asset->hasAudioKnown = filled.hasAudioKnown;
    asset->thumbnailPath = filled.thumbnailPath;
    asset->filmstripPath = filled.filmstripPath;
    asset->sourceSize = filled.sourceSize;
    asset->sourceModifiedMs = filled.sourceModifiedMs;

    // Re-importing a file whose proxy survived in the cache would otherwise suggest another.
    if (suggestProxy && drift::ReverseProxyCache::previewProxiesEnabled
        && drift::ReverseProxyCache::instance()
               .lookupPreview(asset->path, drift::ReverseProxyCache::previewProxyShortSide)
               .isEmpty())
        m_suggestProxyIds.append(assetId);
    if (asset->kind == drift::MediaKind::Video) {
        asset->frameRateKnown = false;
        asset->variableFrameRate = false;
    }

    emitAssetRowChanged(index,
                        {NameRole, KindRole, DurationRole, DurationSecondsRole, PathRole,
                         ThumbnailPathRole, FilmstripPathRole});
    emit assetMetadataChanged(assetId);
    emit assetCardChanged(assetId);
    refreshSidecars({assetId});
    // The bin/timeline can use the file as soon as its metadata is ready. Generating
    // thumbnails and scanning packets for VFR now happen independently in the job pool.
    // Not for an import that skipped previews: ensurePreview builds them when something shows it.
    if (!previewsDeferred)
        startThumbJob(assetId);
    if (asset->kind == drift::MediaKind::Video) {
        isVariableFrameRate(assetId);
        startHealthCheck(assetId, true);
    }
}

QString AssetLibrary::proxyCurrentName() const
{
    const drift::MediaAsset *asset = m_project ? m_project->asset(m_proxyBuilding) : nullptr;
    return asset ? asset->name : QString();
}

QString AssetLibrary::proxyState(const QString &assetId) const
{
    const drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
    if (!asset || asset->kind != drift::MediaKind::Video)
        return {};
    if (assetId == m_proxyBuilding)
        return QStringLiteral("building");
    if (m_proxyQueue.contains(assetId))
        return QStringLiteral("queued");
    const drift::ReverseProxyCache &cache = drift::ReverseProxyCache::instance();
    const int shortSide = drift::ReverseProxyCache::previewProxyShortSide;
    const QString active = cache.lookupPreview(asset->path, shortSide);
    if (active.isEmpty())
        return QStringLiteral("none");
    const drift::ReverseProxyCache::Sidecars sidecars = cache.sidecars(asset->path);
    return active == sidecars.external && !sidecars.generated.contains(shortSide)
        ? QStringLiteral("linked")
        : QStringLiteral("ready");
}

void AssetLibrary::bumpBadges()
{
    ++m_badgeRevision;
    emit badgeRevisionChanged();
}

void AssetLibrary::refreshMissing()
{
    QSet<QString> missing;
    if (m_project) {
        for (const QString &id : m_project->assetOrder()) {
            const drift::MediaAsset *asset = m_project->asset(id);
            if (!asset || asset->path.isEmpty() || asset->kind == drift::MediaKind::Composite)
                continue;
            // An image sequence's path is a pattern, not a file, so it has no single file to check.
            if (drift::parseImageSequencePath(asset->path) || QFileInfo::exists(asset->path))
                continue;
            missing.insert(id);
        }
    }
    if (missing == m_missing)
        return;
    m_missing = missing;
    bumpBadges();
}

QString AssetLibrary::assetIdForPath(const QString &path) const
{
    const int index = path.isEmpty() ? -1 : indexOfPath(path);
    return index < 0 ? QString() : assetIdAt(index);
}

bool AssetLibrary::isEditFriendly(const QString &assetId) const
{
    const drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
    return asset && asset->editFriendly;
}

bool AssetLibrary::isMissing(const QString &assetId) const
{
    return m_missing.contains(assetId);
}

QString AssetLibrary::mediaHealth(const QString &assetId)
{
    const drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
    if (!asset || asset->kind != drift::MediaKind::Video)
        return {};
    const auto it = m_health.constFind(assetId);
    if (it == m_health.cend() || it->path != asset->path) {
        startHealthCheck(assetId, false);
        return {};
    }
    switch (it->health.state) {
    case drift::repair::QuickHealth::State::Ok:
        return QStringLiteral("ok");
    case drift::repair::QuickHealth::State::Damaged:
        return QStringLiteral("damaged");
    case drift::repair::QuickHealth::State::Unknown:
        break;
    }
    return {};
}

QString AssetLibrary::mediaHealthReason(const QString &assetId) const
{
    const drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
    const auto it = m_health.constFind(assetId);
    if (!asset || it == m_health.cend() || it->path != asset->path)
        return {};
    return it->health.reason;
}

void AssetLibrary::startHealthCheck(const QString &assetId, bool announce)
{
    const drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
    if (!m_jobRegistry || !asset || asset->path.isEmpty() || m_healthPending.contains(assetId)
        || m_importPending.contains(assetId) || drift::parseImageSequencePath(asset->path))
        return;
    m_healthPending.insert(assetId);
    const QString path = asset->path;
    m_jobRegistry->run(JobRegistry::Lane::Analysis, [this, assetId, path, announce]() {
        const drift::repair::QuickHealth health = drift::repair::quickHealthCheck(path);
        QMetaObject::invokeMethod(
            this,
            [this, assetId, path, health, announce]() {
                m_healthPending.remove(assetId);
                const drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
                // Answered for a file the row no longer points at.
                if (!asset || asset->path != path)
                    return;
                const auto previous = m_health.constFind(assetId);
                const bool changed = previous == m_health.cend() || previous->path != path
                    || previous->health.state != health.state || previous->health.reason != health.reason;
                m_health.insert(assetId, {path, health});
                if (!changed)
                    return;
                const int index = indexOfId(assetId);
                if (index >= 0)
                    emitAssetRowChanged(index, {MediaHealthRole});
                bumpBadges();
                emit mediaHealthChanged(assetId);
                if (announce && health.state == drift::repair::QuickHealth::State::Damaged
                    && health.hasMedia && !health.hasIndex)
                    emit repairSuggested(assetId, path, asset->name, health.reason);
            },
            Qt::QueuedConnection);
    });
}

void AssetLibrary::checkFailedImport(const QString &path, const QString &name)
{
    if (!m_jobRegistry) {
        emit assetImportFailed(name);
        return;
    }
    m_jobRegistry->run(JobRegistry::Lane::Analysis, [this, path, name]() {
        const drift::repair::QuickHealth health = drift::repair::quickHealthCheck(path);
        const bool repairable = health.state == drift::repair::QuickHealth::State::Damaged
            && health.hasMedia && !health.hasIndex;
        QMetaObject::invokeMethod(
            this,
            [this, path, name, health, repairable]() {
                if (repairable)
                    emit repairSuggested(QString(), path, name, health.reason);
                else
                    emit assetImportFailed(name);
            },
            Qt::QueuedConnection);
    });
}

bool AssetLibrary::isVariableFrameRate(const QString &assetId)
{
    drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
    if (!asset || asset->kind != drift::MediaKind::Video)
        return false;
    if (asset->frameRateKnown)
        return asset->variableFrameRate;
    if (m_frameRateProbePending.contains(assetId) || m_importPending.contains(assetId))
        return false;

    m_frameRateProbePending.insert(assetId);
    const QString path = asset->path;
    (void)QtConcurrent::run(&m_jobs, [this, assetId, path]() {
        const bool variable = MediaProbe::isVariableFrameRate(path);
        QMetaObject::invokeMethod(
            this,
            [this, assetId, path, variable]() {
                m_frameRateProbePending.remove(assetId);
                drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
                // Answered for a file the row no longer points at.
                if (!asset || asset->path != path)
                    return;
                asset->frameRateKnown = true;
                asset->variableFrameRate = variable;
                if (variable) {
                    bumpBadges();
                    emit importSuggestions({}, {assetId});
                }
            },
            Qt::QueuedConnection);
    });
    return false;
}

bool AssetLibrary::hasProxyForPath(const QString &path) const
{
    return !drift::ReverseProxyCache::instance()
                .lookupPreview(path, drift::ReverseProxyCache::previewProxyShortSide)
                .isEmpty();
}

void AssetLibrary::createProxies(const QStringList &assetIds)
{
    for (const QString &id : assetIds) {
        // One cancelled while it builds is queued again, to start once its job winds down.
        if (proxyState(id) != QLatin1String("none")
            && !(proxyCancelling(id) && !m_proxyQueue.contains(id)))
            continue;
        m_proxyErrors.remove(id);
        m_proxyQueue.append(id);
        emit proxyStateChanged(id);
    }
    emit proxyJobsChanged();
    startNextProxy();
}

QFuture<QStringList> AssetLibrary::slowToPreview(const QStringList &assetIds) const
{
    QList<QPair<QString, QString>> videos;
    for (const QString &id : assetIds) {
        const drift::MediaAsset *asset = m_project ? m_project->asset(id) : nullptr;
        if (asset && asset->kind == drift::MediaKind::Video && !asset->path.isEmpty())
            videos.append({id, asset->path});
    }
    return QtConcurrent::run([videos]() {
        const QList<QPair<QString, QString>> slow = QtConcurrent::blockingFiltered(
            videos, [](const QPair<QString, QString> &video) {
                const MediaInfo info = MediaProbe::probe(video.second);
                return info.ok && wantsPreviewProxy(info);
            });
        QStringList ids;
        for (const auto &video : slow)
            ids.append(video.first);
        return ids;
    });
}

void AssetLibrary::removeProxies(const QStringList &assetIds)
{
    bool removedAny = false;
    for (const QString &id : assetIds) {
        m_autoProxyPending.remove(id);
        m_proxyErrors.remove(id);
        if (m_proxyQueue.removeAll(id) > 0)
            emit proxyStateChanged(id);
        if (id == m_proxyBuilding)
            m_proxyCancel.storeRelaxed(1);
        if (const drift::MediaAsset *asset = m_project ? m_project->asset(id) : nullptr;
            asset && proxyState(id) == QLatin1String("ready")) {
            drift::ReverseProxyCache &cache = drift::ReverseProxyCache::instance();
            const int shortSide = drift::ReverseProxyCache::previewProxyShortSide;
            const drift::ReverseProxyCache::Sidecars current = cache.sidecars(asset->path);
            if (const QString generated = current.generated.value(shortSide);
                !generated.isEmpty()) {
                cache.updateSidecars(asset->path, [shortSide](auto &sidecars) {
                    sidecars.generated.remove(shortSide);
                });
                // Windows won't delete a file a preview decoder still has open. Outside the
                // cache's mutex, as in ReverseProxyCache::removePreview.
                ClipReaderPool::instance().releasePath(generated);
                QFile::remove(generated);
                // The same size may also exist at the other Drift-named spot (beside the source
                // or in the chosen folder), e.g. made before the setting changed. Only those two
                // exact names are ever touched.
                const QStringList others{drift::generatedProxyPath(asset->path, shortSide),
                                         m_proxyFolder.isEmpty()
                                             ? QString()
                                             : drift::folderProxyPath(m_proxyFolder, asset->path, shortSide)};
                for (const QString &other : others) {
                    // Never the user's own file a name pattern linked as the external proxy.
                    if (other.isEmpty() || other == generated || other == current.external
                        || !QFileInfo(other).isFile())
                        continue;
                    ClipReaderPool::instance().releasePath(other);
                    QFile::remove(other);
                }
            } else {
                cache.removePreview(asset->path);
            }
            removedAny = true;
            emit proxyStateChanged(id);
        }
    }
    emit proxyJobsChanged();
    if (removedAny)
        emit proxiesChanged();
}

void AssetLibrary::cancelProxies()
{
    // Also the automatic ones still waiting for their sidecar scan, or they'd start after this.
    m_autoProxyPending.clear();
    const QStringList queued = m_proxyQueue;
    m_proxyQueue.clear();
    for (const QString &id : queued)
        emit proxyStateChanged(id);
    if (!m_proxyBuilding.isEmpty())
        m_proxyCancel.storeRelaxed(1);
    emit proxyJobsChanged();
}

void AssetLibrary::startNextProxy()
{
    if (!m_proxyBuilding.isEmpty())
        return;

    const drift::MediaAsset *asset = nullptr;
    while (!m_proxyQueue.isEmpty() && !asset) {
        const QString id = m_proxyQueue.takeFirst();
        asset = m_project ? m_project->asset(id) : nullptr;
        if (!asset)
            continue;
        m_proxyBuilding = id;
    }
    m_proxyProgress = 0.0;
    emit proxyJobsChanged();
    if (!asset) {
        if (!m_proxyFallbackFolders.isEmpty()) {
            const QStringList folders = std::exchange(m_proxyFallbackFolders, {});
            emit proxyLocationFallback(folders);
        }
        return;
    }
    emit proxyStateChanged(m_proxyBuilding);

    const QString assetId = m_proxyBuilding;
    const QString sourcePath = asset->path;
    const QString name = asset->name;
    const int shortSide = drift::ReverseProxyCache::previewProxyShortSide;
    m_proxyCancel.storeRelaxed(0);

    const drift::ProxyLocation mode = m_proxyLocation;
    const QString chosenFolder = m_proxyFolder;
    (void)QtConcurrent::run(&m_proxyPool, [this, assetId, sourcePath, name, shortSide, mode, chosenFolder]() {
        // Where the chosen setting says, else the app cache (never beside the source from the
        // folder mode). Tried by really creating a file because isWritable lies on network shares.
        const drift::ProxyTarget target = drift::chooseProxyTarget(
            mode, chosenFolder, sourcePath, drift::generatedProxyPath(sourcePath, shortSide),
            chosenFolder.isEmpty() ? QString() : drift::folderProxyPath(chosenFolder, sourcePath, shortSide));
        const QString outPath = target.path;
        const bool beside = target.where != drift::ProxyTarget::Where::Cache; // a sidecar file
        QString error;
        bool ok = false;
        if (!outPath.isEmpty()) {
            const auto rendered = drift::renderPreviewProxy(
                sourcePath, shortSide, outPath, [this, posted = -1.0](double fraction) mutable {
                    // Called per frame; the bar only needs percents.
                    if (fraction - posted >= 0.01) {
                        posted = fraction;
                        QMetaObject::invokeMethod(
                            this,
                            [this, fraction] {
                                m_proxyProgress = fraction;
                                emit proxyJobsChanged();
                            },
                            Qt::QueuedConnection);
                    }
                    return m_proxyCancel.loadRelaxed() == 0;
                });
            ok = rendered.has_value();
            if (!rendered)
                error = rendered.error();
        }
        const bool cancelled = m_proxyCancel.loadRelaxed() != 0;

        QMetaObject::invokeMethod(
            this,
            [this, assetId, sourcePath, name, shortSide, outPath, beside, target, chosenFolder, ok,
             cancelled, error]() {
                m_proxyBuilding.clear();
                if (target.besideRefused) {
                    const QString folder =
                        QDir::toNativeSeparators(QFileInfo(sourcePath).absolutePath());
                    if (!m_proxyFallbackFolders.contains(folder))
                        m_proxyFallbackFolders.append(folder);
                }
                if (target.folderUnavailable)
                    reportFolderUnavailable(chosenFolder);
                if (ok && cancelled && beside) {
                    // Cancelled or removed while the last frames landed; the user asked for
                    // no proxy, so don't leave one behind.
                    QFile::remove(outPath);
                } else if (ok && !cancelled) {
                    drift::ReverseProxyCache &cache = drift::ReverseProxyCache::instance();
                    if (beside) {
                        cache.updateSidecars(sourcePath, [&](auto &sidecars) {
                            sidecars.generated.insert(shortSide, outPath);
                        });
                    } else {
                        cache.insertPreview(sourcePath, shortSide, outPath);
                    }
                    // Asked for again after a cancel that came too late: it's made now.
                    m_proxyQueue.removeAll(assetId);
                    bumpBadges();
                    emit proxiesChanged();
                } else if (!cancelled) {
                    m_proxyErrors.insert(assetId, error.isEmpty() ? tr("The proxy could not be made") : error);
                    emit proxyFailed(name, error);
                }
                emit proxyStateChanged(assetId);
                startNextProxy();
            },
            Qt::QueuedConnection);
    });
}

void AssetLibrary::reportProxyFallback(const QString &sourcePath)
{
    emit proxyLocationFallback(
        {QDir::toNativeSeparators(QFileInfo(sourcePath).absolutePath())});
}

void AssetLibrary::setProxyNamePatterns(const QStringList &patterns)
{
    if (patterns == m_proxyNamePatterns)
        return;
    m_proxyNamePatterns = patterns;
    refreshSidecars();
}

void AssetLibrary::setProxyLocation(drift::ProxyLocation location, const QString &folder)
{
    const bool folderChanged = folder != m_proxyFolder;
    m_proxyLocation = location;
    if (!folderChanged)
        return;
    m_proxyFolder = folder;
    m_proxyFolderWarned.clear();
    refreshSidecars();
}

void AssetLibrary::reportFolderUnavailable(const QString &folder)
{
    if (folder.isEmpty() || m_proxyFolderWarned.contains(folder))
        return;
    m_proxyFolderWarned.insert(folder);
    emit proxyFolderUnavailable(QDir::toNativeSeparators(folder));
}

QString AssetLibrary::proxyPath(const QString &assetId) const
{
    const drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
    if (!asset || asset->kind != drift::MediaKind::Video)
        return {};
    return drift::ReverseProxyCache::instance().lookupPreview(asset->path,
                                                              drift::ReverseProxyCache::previewProxyShortSide);
}

QString AssetLibrary::proxyWhere(const QString &assetId) const
{
    const drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
    const QString state = proxyState(assetId);
    if (!asset || (state != QLatin1String("ready") && state != QLatin1String("linked")))
        return {};
    const QString active = proxyPath(assetId);
    const drift::ReverseProxyCache::Sidecars sidecars =
        drift::ReverseProxyCache::instance().sidecars(asset->path);
    const int shortSide = drift::ReverseProxyCache::previewProxyShortSide;
    if (active.isEmpty())
        return {};
    if (active == sidecars.external && !sidecars.generated.contains(shortSide))
        return QStringLiteral("linked");
    const auto under = [&active](const QString &dir) {
        if (dir.isEmpty())
            return false;
        const QString base = QDir::cleanPath(dir);
        return QDir::cleanPath(active).startsWith(base + QLatin1Char('/'));
    };
    if (under(drift::reverseCacheDir()))
        return QStringLiteral("cache");
    // Compare the exact name: a beside proxy is "under" the chosen folder when that is the
    // source's own folder or an ancestor of it.
    if (!m_proxyFolder.isEmpty()
        && QDir::cleanPath(active) == QDir::cleanPath(drift::folderProxyPath(m_proxyFolder, asset->path, shortSide)))
        return QStringLiteral("folder");
    return QStringLiteral("beside");
}

void AssetLibrary::refreshSidecars()
{
    refreshSidecars(m_project ? m_project->assetOrder() : QStringList{});
}

void AssetLibrary::refreshSidecars(const QStringList &assetIds)
{
    if (!m_project) {
        for (const QString &id : assetIds)
            m_autoProxyPending.remove(id);
        return;
    }

    QList<QPair<QString, QString>> targets;
    for (const QString &id : assetIds) {
        const drift::MediaAsset *asset = m_project->asset(id);
        if (asset && asset->kind == drift::MediaKind::Video && drift::isLocalSourcePath(asset->path))
            targets.append({id, asset->path});
        else
            // Not scanned (not a local video file), so the scan that would create its proxy never
            // lands: it would wait forever (jmn8718/Drift#74).
            m_autoProxyPending.remove(id);
    }
    if (targets.isEmpty())
        return;

    const QStringList patterns = m_proxyNamePatterns;
    const QString folder = m_proxyFolder; // kept whatever the mode, so what is in the chosen folder is still found when the mode changes
    (void)QtConcurrent::run(&m_jobs, [this, targets, patterns, folder]() {
        QList<drift::ProxyNameRule> rules;
        for (const QString &pattern : patterns) {
            if (const auto rule = drift::proxyRuleFromString(pattern))
                rules.append(*rule);
        }

        QHash<QString, QFileInfoList> reversedByDir;
        const QFileInfoList folderReversed =
            folder.isEmpty() ? QFileInfoList()
                             : QDir(folder).entryInfoList({QStringLiteral("*_reversed_*.mp4")}, QDir::Files);
        QList<drift::ReverseProxyCache::Sidecars> found;
        for (const auto &[id, path] : targets) {
            drift::ReverseProxyCache::Sidecars sidecars;
            const QDateTime sourceModified = QFileInfo(path).lastModified();
            for (const int side : kGeneratedProxySides) {
                // The chosen folder first, then beside the source.
                QFileInfo generated;
                if (!folder.isEmpty()) {
                    generated.setFile(drift::folderProxyPath(folder, path, side));
                    if (generated.isFile() && generated.lastModified() >= sourceModified) {
                        sidecars.generated.insert(side, generated.absoluteFilePath());
                        continue;
                    }
                }
                generated.setFile(drift::generatedProxyPath(path, side));
                // Same rule as the reversed renders below: a proxy Drift rendered before the
                // source was replaced in place shows the old footage. An external proxy is the
                // user's own file, so it is left to them.
                if (generated.isFile() && generated.lastModified() >= sourceModified)
                    sidecars.generated.insert(side, generated.absoluteFilePath());
            }
            for (const drift::ProxyNameRule &rule : rules) {
                const QString candidate = drift::proxyCandidatePath(rule, path);
                if (candidate != path && QFileInfo(candidate).isFile()) {
                    sidecars.external = candidate;
                    break;
                }
            }

            // The chosen folder first, then beside the source (lookup takes the first match).
            const QString folderHead =
                folderReversed.isEmpty() ? QString() : drift::folderReversedHead(path);
            for (const QFileInfo &file : folderReversed) {
                if (file.lastModified() < sourceModified)
                    continue;
                if (const auto range = drift::parseFolderReversedNameWithHead(folderHead, file.fileName()))
                    sidecars.reversed.append({range->inUs, range->outUs, file.absoluteFilePath()});
            }
            const QFileInfo source(path);
            auto listed = reversedByDir.find(source.absolutePath());
            if (listed == reversedByDir.end()) {
                listed = reversedByDir.insert(
                    source.absolutePath(),
                    QDir(source.absolutePath())
                        .entryInfoList({QStringLiteral("*_reversed_*.mp4")}, QDir::Files));
            }
            for (const QFileInfo &file : *listed) {
                // Older than the source means the source was replaced in place since the render.
                if (file.lastModified() < sourceModified)
                    continue;
                if (const auto range = drift::parseReversedSidecarName(path, file.fileName()))
                    sidecars.reversed.append({range->inUs, range->outUs, file.absoluteFilePath()});
            }
            found.append(sidecars);
        }

        QMetaObject::invokeMethod(
            this,
            [this, targets, found, folder]() {
                if (!m_project)
                    return;
                // Scans run on up to three threads and can land out of order: one made for a
                // folder that is no longer chosen would put its proxies back. The scan made when
                // the folder changed covers every asset (and any still pending auto-create).
                if (folder != m_proxyFolder)
                    return;
                drift::ReverseProxyCache &cache = drift::ReverseProxyCache::instance();
                QStringList changed;
                for (int i = 0; i < targets.size(); ++i) {
                    const auto &[id, path] = targets.at(i);
                    // Re-pointed at another file while the scan ran.
                    const drift::MediaAsset *asset = m_project->asset(id);
                    if (!asset || asset->path != path)
                        continue;
                    // Field by field: a reversed render may have finished while the scan ran.
                    const auto &scanned = found.at(i);
                    if (cache.updateSidecars(path, [&scanned](auto &sidecars) {
                            sidecars.generated = scanned.generated;
                            sidecars.external = scanned.external;
                            sidecars.reversed = scanned.reversed;
                        }))
                        changed.append(id);
                }
                // Imports set to create proxies automatically, now that any proxy already on disk
                // is known: only the ones still without one.
                QStringList autoCreate;
                for (const auto &[id, path] : targets) {
                    // A scan of a file the asset no longer points at says nothing about its
                    // current source: leave it pending for that source's own scan.
                    const drift::MediaAsset *asset = m_project->asset(id);
                    if (!asset) {
                        m_autoProxyPending.remove(id); // deleted meanwhile: nothing to create
                        continue;
                    }
                    if (asset->path != path || !m_autoProxyPending.contains(id))
                        continue;
                    m_autoProxyPending.remove(id);
                    if (proxyState(id) == QLatin1String("none"))
                        autoCreate.append(id);
                }
                if (!autoCreate.isEmpty())
                    createProxies(autoCreate);
                emit sidecarScanFinished();
                if (changed.isEmpty())
                    return;
                bumpBadges();
                emit proxiesChanged();
                for (const QString &id : changed)
                    emit proxyStateChanged(id);
            },
            Qt::QueuedConnection);
    });
}

void AssetLibrary::linkProxy(const QString &assetId, const QUrl &file)
{
    const drift::MediaAsset *asset = m_project ? m_project->asset(assetId) : nullptr;
    if (!asset || asset->kind != drift::MediaKind::Video)
        return;

    const QString proxyPath = AndroidUri::localPath(file);
    const QString sourcePath = asset->path;
    const drift::TimeUs sourceDurationUs = asset->durationUs;
    const double fps = asset->fps;
    QList<QString> otherPaths;
    for (const QString &id : m_project->assetOrder()) {
        const drift::MediaAsset *other = m_project->asset(id);
        if (other && id != assetId && other->kind == drift::MediaKind::Video
            && drift::isLocalSourcePath(other->path))
            otherPaths.append(other->path);
    }

    (void)QtConcurrent::run(&m_jobs, [this, assetId, proxyPath, sourcePath, sourceDurationUs, fps,
                                      otherPaths]() {
        QString pattern;
        QString error;
        int otherMatches = 0;
        const auto seconds = [this](drift::TimeUs us) {
            return tr("%1 s").arg(QString::number(drift::usToSeconds(us), 'f', 2));
        };

        const MediaInfo info = proxyPath.isEmpty() ? MediaInfo{} : MediaProbe::probe(proxyPath);
        const bool video = info.ok
            && std::any_of(info.streams.begin(), info.streams.end(), [](const StreamInfo &s) {
                   return s.type == StreamInfo::Type::Video && !s.attachedPicture;
               });
        if (!video) {
            error = tr("That file isn’t a video.");
        } else {
            const drift::TimeUs frameUs =
                fps > 0.0 ? static_cast<drift::TimeUs>(drift::kUsPerSecond / fps) : 0;
            const drift::TimeUs tolerance = std::max<drift::TimeUs>(frameUs, 50000);
            if (std::abs(info.durationUs - sourceDurationUs) > tolerance) {
                error = tr("“%1” is %2 long but the source is %3 — it can’t be its proxy.")
                            .arg(QFileInfo(proxyPath).fileName(), seconds(info.durationUs),
                                 seconds(sourceDurationUs));
            } else {
                const auto rule = QFileInfo(proxyPath).canonicalFilePath()
                        == QFileInfo(sourcePath).canonicalFilePath()
                    ? std::nullopt
                    : drift::learnProxyRule(sourcePath, proxyPath);
                if (!rule) {
                    error = tr("The proxy’s name must contain “%1” and sit in the source’s folder "
                               "or a subfolder of it.")
                                .arg(QFileInfo(sourcePath).completeBaseName());
                } else {
                    pattern = drift::proxyRuleToString(*rule);
                    for (const QString &other : otherPaths) {
                        const QString candidate = drift::proxyCandidatePath(*rule, other);
                        if (candidate != other && QFileInfo(candidate).isFile())
                            ++otherMatches;
                    }
                }
            }
        }

        QMetaObject::invokeMethod(
            this,
            [this, assetId, pattern, otherMatches, error]() {
                emit proxyLinkProbed(assetId, pattern, otherMatches, error);
            },
            Qt::QueuedConnection);
    });
}

void AssetLibrary::commitProxyRule(const QString &pattern)
{
    if (drift::proxyRuleFromString(pattern))
        emit proxyRuleLearned(pattern);
}

drift::AssetView AssetLibrary::assetAt(int index) const
{
    const drift::MediaAsset *asset = assetAtIndex(index);
    if (!asset)
        return {};

    drift::AssetView view;
    view.id = asset->id;
    view.name = asset->name;
    view.kind = drift::mediaKindToString(asset->kind);
    view.duration = durationLabelFor(*asset);
    view.durationSeconds = drift::usToSeconds(asset->durationUs);
    view.placedDurationSeconds = drift::usToSeconds(placedDurationUs(*asset));
    view.path = asset->path;
    view.sourceFrame = asset->sourceFrame;
    view.width = asset->width;
    view.height = asset->height;
    view.fps = asset->fps;
    view.sampleRate = asset->sampleRate;
    view.rotationDegrees = asset->rotationDegrees;
    view.rotationOverride = asset->rotationOverride;
    view.effectiveRotation = drift::effectiveRotation(*asset);
    view.rotationCorrection = drift::rotationCorrectionOf(*asset);
    view.trimInSeconds = drift::usToSeconds(asset->trimInUs);
    view.trimOutSeconds = asset->trimOutUs < 0 ? -1.0 : drift::usToSeconds(asset->trimOutUs);
    view.thumbnailPath = asset->thumbnailPath;
    view.filmstripPath = asset->filmstripPath;
    view.assetIndex = index;
    view.folderId = asset->folderId;
    view.sequenceId = asset->sequenceId;
    view.rating = asset->rating;
    view.maskRole = asset->maskRole;
    view.rangeCount = static_cast<int>(asset->ranges.size());
    view.favoriteRangeCount = static_cast<int>(std::count_if(
        asset->ranges.cbegin(), asset->ranges.cend(), [](const drift::SourceRange &r) { return r.rating > 0; }));
    return view;
}

QString AssetLibrary::thumbnailAt(int index) const
{
    const drift::MediaAsset *asset = assetAtIndex(index);
    return asset ? asset->thumbnailPath : QString{};
}

QString AssetLibrary::filmstripAt(int index) const
{
    const drift::MediaAsset *asset = assetAtIndex(index);
    return asset ? asset->filmstripPath : QString{};
}

void AssetLibrary::ensureMedia(int index)
{
    refreshMediaAt(index);
}

void AssetLibrary::ensureAllMedia()
{
    if (!m_project)
        return;
    for (int i = 0; i < m_project->assetOrder().size(); ++i)
        refreshMediaAt(i);
}

void AssetLibrary::ensureAudioPresence(const QString &assetId)
{
    if (!m_project || assetId.isEmpty() || m_audioProbePending.contains(assetId))
        return;

    drift::MediaAsset *asset = m_project->asset(assetId);
    if (!asset || asset->hasAudioKnown || asset->kind == drift::MediaKind::Composite)
        return;

    if (asset->channels > 0 || asset->sampleRate > 0) {
        asset->hasAudio = true;
        asset->hasAudioKnown = true;
        emit assetMetadataChanged(assetId);
        return;
    }

    m_audioProbePending.insert(assetId);
    const QString path = asset->path;

    (void)QtConcurrent::run(&m_jobs, [this, assetId, path]() {
        const MediaInfo info = MediaProbe::probe(path);
        bool hasAudio = false;
        int sampleRate = 0;
        int channels = 0;
        if (info.ok) {
            for (const StreamInfo &stream : info.streams) {
                if (stream.type == StreamInfo::Type::Audio) {
                    hasAudio = true;
                    sampleRate = stream.sampleRate;
                    channels = stream.channels;
                    break;
                }
            }
        }
        QMetaObject::invokeMethod(
            this,
            [this, assetId, path, hasAudio, sampleRate, channels]() {
                applyAudioPresence(assetId, path, hasAudio, sampleRate, channels);
            },
            Qt::QueuedConnection);
    });
}

void AssetLibrary::applyAudioPresence(const QString &assetId, const QString &sourcePath,
                                      bool hasAudio, int sampleRate, int channels)
{
    m_audioProbePending.remove(assetId);
    if (!m_project)
        return;

    drift::MediaAsset *asset = m_project->asset(assetId);
    // Answered for a file the row no longer points at; the replacement brought its own.
    if (!asset || asset->path != sourcePath)
        return;

    asset->hasAudio = hasAudio;
    asset->hasAudioKnown = true;
    if (hasAudio) {
        if (sampleRate > 0)
            asset->sampleRate = sampleRate;
        if (channels > 0)
            asset->channels = channels;
    }
    emit assetMetadataChanged(assetId);
}

void AssetLibrary::sortByName()
{
    if (!m_project || m_project->assetOrder().size() < 2)
        return;

    beginResetModel();
    QList<QString> order = m_project->assetOrder();
    std::sort(order.begin(), order.end(), [this](const QString &a, const QString &b) {
        const drift::MediaAsset *assetA = m_project->asset(a);
        const drift::MediaAsset *assetB = m_project->asset(b);
        if (!assetA || !assetB)
            return a < b;
        return naturalCompare(assetA->name, assetB->name) < 0;
    });
    m_project->assetOrder() = order;
    endResetModel();
}

bool AssetLibrary::setAssetName(int index, const QString &name)
{
    drift::MediaAsset *asset = assetAtIndex(index);
    if (!asset)
        return false;

    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || asset->name == trimmed)
        return false;

    asset->name = trimmed;
    emitAssetRowChanged(index, {NameRole});
    snapshotAssets();
    return true;
}

bool AssetLibrary::setAssetMaskRole(int index, const QString &role)
{
    drift::MediaAsset *asset = assetAtIndex(index);
    if (!asset || asset->maskRole == role)
        return false;

    asset->maskRole = role;
    emitAssetRowChanged(index, {MaskRoleRole});
    snapshotAssets();
    return true;
}

bool AssetLibrary::setAssetRotation(int index, int degrees)
{
    drift::MediaAsset *asset = assetAtIndex(index);
    if (!asset)
        return false;

    // -1 resets to the file's own probed rotation; anything else snaps to the nearest
    // quarter-turn, matching how the source display-matrix tag is normalized.
    int normalized = -1;
    if (degrees >= 0) {
        normalized = (((degrees + 45) / 90) * 90) % 360;
        if (normalized < 0)
            normalized += 360;
    }
    if (asset->rotationOverride == normalized)
        return false;

    asset->rotationOverride = normalized;
    // The cached thumbnail/filmstrip are keyed by rotation (see MediaThumbnail::generate), so the
    // previous files simply stay on disk unreferenced — only the pointers need clearing here.
    asset->thumbnailPath.clear();
    asset->filmstripPath.clear();
    emitAssetRowChanged(index, {ThumbnailPathRole, FilmstripPathRole});
    emit assetMetadataChanged(asset->id);
    startThumbJob(asset->id);
    snapshotAssets();
    return true;
}

void AssetLibrary::refreshPdfThumbnails()
{
    if (!m_project)
        return;
    for (int i = 0; i < m_project->assetOrder().size(); ++i) {
        drift::MediaAsset *asset = assetAtIndex(i);
        if (!asset || asset->kind != drift::MediaKind::Pdf)
            continue;
        asset->thumbnailPath.clear();
        asset->filmstripPath.clear();
        emitAssetRowChanged(i, {ThumbnailPathRole, FilmstripPathRole});
        startThumbJob(asset->id);
    }
}

bool AssetLibrary::setAssetTrim(int index, qint64 trimInUs, qint64 trimOutUs)
{
    drift::MediaAsset *asset = assetAtIndex(index);
    if (!asset)
        return false;

    const drift::TimeUs wantedIn = static_cast<drift::TimeUs>(trimInUs);
    const drift::TimeUs wantedOut = static_cast<drift::TimeUs>(trimOutUs);
    drift::TimeUs normalizedIn =
        qBound<drift::TimeUs>(static_cast<drift::TimeUs>(0), wantedIn, asset->durationUs);
    // -1, or an out point spanning to (or past) the end of the file, is the "no explicit out"
    // sentinel — "trim from normalizedIn to the end" is exactly what that means, and it must
    // keep whatever in point was asked for (only a truly empty/degenerate selection collapses
    // the in point too, below).
    drift::TimeUs normalizedOut = wantedOut;
    if (normalizedOut < 0 || normalizedOut >= asset->durationUs)
        normalizedOut = -1;
    else
        normalizedOut = qBound<drift::TimeUs>(normalizedIn, normalizedOut, asset->durationUs);
    // A degenerate (zero-length) selection is "no trim" at all — reset both to the defaults so a
    // later re-open reads back a clean, unambiguous baseline.
    if (normalizedOut >= 0 && normalizedOut <= normalizedIn) {
        normalizedIn = 0;
        normalizedOut = -1;
    }

    if (asset->trimInUs == normalizedIn && asset->trimOutUs == normalizedOut)
        return false;

    const bool inPointMoved = asset->trimInUs != normalizedIn;
    asset->trimInUs = normalizedIn;
    asset->trimOutUs = normalizedOut;
    // The source file is untouched by a plain trim, so no re-encode is needed — but the bin's
    // cover thumbnail is the frame at the trim's "Set In" point, which just moved.
    if (inPointMoved) {
        asset->thumbnailPath.clear();
        emitAssetRowChanged(index, {ThumbnailPathRole, DurationRole});
        startThumbJob(asset->id);
    } else {
        emitAssetRowChanged(index, {DurationRole});
    }
    emit assetMetadataChanged(asset->id);
    // The card's duration text carries the trimmed length, so the grid's snapshot is stale.
    emit assetCardChanged(asset->id);
    snapshotAssets();
    return true;
}

bool AssetLibrary::moveAssetToFolder(int index, const QString &folderId)
{
    drift::MediaAsset *asset = assetAtIndex(index);
    if (!asset || asset->folderId == folderId)
        return false;

    asset->folderId = folderId;
    emitAssetRowChanged(index, {FolderIdRole});
    snapshotAssets();
    return true;
}

int AssetLibrary::reparentAssetsInFolder(const QString &folderId, const QString &newFolderId)
{
    if (!m_project)
        return 0;

    int moved = 0;
    for (int i = 0; i < m_project->assetOrder().size(); ++i) {
        drift::MediaAsset *asset = assetAtIndex(i);
        if (!asset || asset->folderId != folderId)
            continue;
        asset->folderId = newFolderId;
        emitAssetRowChanged(i, {FolderIdRole});
        ++moved;
    }
    if (moved > 0)
        snapshotAssets();
    return moved;
}

void AssetLibrary::sortByKind()
{
    if (!m_project || m_project->assetOrder().size() < 2)
        return;

    beginResetModel();
    QList<QString> order = m_project->assetOrder();
    std::sort(order.begin(), order.end(), [this](const QString &a, const QString &b) {
        const drift::MediaAsset *assetA = m_project->asset(a);
        const drift::MediaAsset *assetB = m_project->asset(b);
        if (!assetA || !assetB)
            return a < b;
        const int cmp = drift::mediaKindToString(assetA->kind)
                            .compare(drift::mediaKindToString(assetB->kind), Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : naturalCompare(assetA->name, assetB->name) < 0;
    });
    m_project->assetOrder() = order;
    endResetModel();
}

bool AssetLibrary::removeAssetAt(int index)
{
    if (!m_project || index < 0 || index >= m_project->assetOrder().size())
        return false;

    const QString assetId = m_project->assetIdAt(index);
    beginRemoveRows({}, index, index);
    m_project->assets().remove(assetId);
    m_project->assetOrder().removeAll(assetId);
    endRemoveRows();

    // In-flight probe/thumb jobs already no-op when the id is gone; this just
    // keeps the pending sets from retaining ids nothing will ever clear.
    m_importPending.remove(assetId);
    m_thumbPending.remove(assetId);
    m_audioProbePending.remove(assetId);
    m_autoProxyPending.remove(assetId);
    return true;
}

void AssetLibrary::clear()
{
    if (!m_project || m_project->assetOrder().isEmpty())
        return;

    beginResetModel();
    m_project->assets().clear();
    m_project->assetOrder().clear();
    m_importPending.clear();
    m_autoProxyPending.clear();
    m_probeToken.clear();
    m_refreshPending.clear();
    m_thumbPending.clear();
    m_audioProbePending.clear();
    endResetModel();
    refreshMissing();
}

QJsonArray AssetLibrary::toJsonArray() const
{
    if (!m_project)
        return {};

    QJsonArray assets;
    for (const QString &id : m_project->assetOrder()) {
        const drift::MediaAsset *asset = m_project->asset(id);
        if (!asset)
            continue;
        QJsonObject object{
            {QStringLiteral("id"), asset->id},
            {QStringLiteral("name"), asset->name},
            {QStringLiteral("kind"), drift::mediaKindToString(asset->kind)},
            {QStringLiteral("durationUs"), static_cast<double>(asset->durationUs)},
            {QStringLiteral("duration"), asset->durationLabel},
            {QStringLiteral("path"), asset->path},
            {QStringLiteral("width"), asset->width},
            {QStringLiteral("height"), asset->height},
            {QStringLiteral("fps"), asset->fps},
            {QStringLiteral("rotationDegrees"), asset->rotationDegrees},
            {QStringLiteral("rotationOverride"), asset->rotationOverride},
            {QStringLiteral("trimInUs"), static_cast<double>(asset->trimInUs)},
            {QStringLiteral("trimOutUs"), static_cast<double>(asset->trimOutUs)},
            {QStringLiteral("sampleRate"), asset->sampleRate},
            {QStringLiteral("channels"), asset->channels},
            {QStringLiteral("codecName"), asset->codecName},
            {QStringLiteral("thumbnailPath"), asset->thumbnailPath},
            {QStringLiteral("filmstripPath"), asset->filmstripPath},
        };
        if (asset->hasAudioKnown)
            object.insert(QStringLiteral("hasAudio"), asset->hasAudio);
        if (asset->sourceFrame != QRectF(0, 0, 1, 1))
            object.insert(QStringLiteral("sourceFrame"), drift::sourceFrameToJson(asset->sourceFrame));
        assets.append(object);
    }
    return assets;
}

void AssetLibrary::loadFromJsonArray(const QJsonArray &assets)
{
    if (!m_project)
        return;

    beginResetModel();
    m_project->assets().clear();
    m_project->assetOrder().clear();
    m_importPending.clear();
    m_autoProxyPending.clear();
    m_probeToken.clear();
    m_refreshPending.clear();
    m_thumbPending.clear();
    m_audioProbePending.clear();

    for (const QJsonValue &value : assets) {
        const QJsonObject object = value.toObject();
        drift::MediaAsset asset;
        asset.id = object.value(QStringLiteral("id")).toString(QUuid::createUuid().toString(QUuid::WithoutBraces));
        asset.name = object.value(QStringLiteral("name")).toString();
        asset.kind = drift::mediaKindFromString(object.value(QStringLiteral("kind")).toString());
        asset.durationLabel = object.value(QStringLiteral("duration")).toString();
        if (object.contains(QStringLiteral("durationUs"))) {
            asset.durationUs = static_cast<drift::TimeUs>(object.value(QStringLiteral("durationUs")).toDouble());
        } else {
            asset.durationUs = drift::secondsToUs(object.value(QStringLiteral("durationSeconds")).toDouble());
        }
        asset.path = object.value(QStringLiteral("path")).toString();
        asset.sourceFrame = drift::sourceFrameFromJson(object.value(QStringLiteral("sourceFrame")).toArray());
        asset.width = object.value(QStringLiteral("width")).toInt();
        asset.height = object.value(QStringLiteral("height")).toInt();
        asset.fps = object.value(QStringLiteral("fps")).toDouble();
        asset.rotationDegrees = object.value(QStringLiteral("rotationDegrees")).toInt();
        asset.rotationOverride = object.value(QStringLiteral("rotationOverride")).toInt(-1);
        asset.trimInUs = static_cast<drift::TimeUs>(object.value(QStringLiteral("trimInUs")).toDouble(0));
        asset.trimOutUs = static_cast<drift::TimeUs>(object.value(QStringLiteral("trimOutUs")).toDouble(-1));
        asset.sampleRate = object.value(QStringLiteral("sampleRate")).toInt();
        asset.channels = object.value(QStringLiteral("channels")).toInt();
        asset.codecName = object.value(QStringLiteral("codecName")).toString();
        asset.thumbnailPath = object.value(QStringLiteral("thumbnailPath")).toString();
        asset.filmstripPath = object.value(QStringLiteral("filmstripPath")).toString();
        if (object.contains(QStringLiteral("hasAudio"))) {
            asset.hasAudioKnown = true;
            asset.hasAudio = object.value(QStringLiteral("hasAudio")).toBool();
        } else if (asset.channels > 0 || asset.sampleRate > 0) {
            asset.hasAudioKnown = true;
            asset.hasAudio = true;
        }
        m_project->addAsset(asset);
    }

    endResetModel();

    for (int i = 0; i < m_project->assetOrder().size(); ++i)
        refreshMediaAt(i);
}

// One URL through the copy stage. Returns the path the rest of the import pipeline should use,
// or empty when the document could not be read. `sourceUri` comes back set only for a SAF
// document, which is the only case that has anything to rehydrate from later.
//
// Free function rather than a member because importUrlsAsync runs it on a worker thread, where
// touching the model would be a data race.
namespace {

// What the off-thread copy stage hands back to the GUI thread.
struct Materialized
{
    QStringList paths;
    // Absolute path -> the content:// URI it was copied out of.
    QHash<QString, QString> sourceUris;
    int failed = 0;
};

// Host path that this process can actually open. A Flatpak drop hands us file:// of a path
// outside the sandbox: QUrl::toLocalFile() succeeds, then every later open fails. Returning
// empty here is what lets importFinished report `failed` instead of a silent skip.
QString readableLocalPath(const QString &path)
{
    if (path.isEmpty())
        return {};
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable()) {
        qWarning("import: cannot read %s", qPrintable(path));
        return {};
    }
    return path;
}

QString materializeOne(const QUrl &url, QString *sourceUri)
{
    sourceUri->clear();
    if (url.isLocalFile())
        return readableLocalPath(url.toLocalFile());
    if (url.isEmpty())
        return {};

#ifdef Q_OS_ANDROID
    // SAF hands back content:// URIs, which FFmpeg cannot open directly — materialize a
    // real file first so the rest of the import pipeline stays path-based.
    if (AndroidUri::isContentUri(url)) {
        const QString materialized = materializeImportUrl(url);
        if (materialized.isEmpty()) {
            qWarning("import: skipped unreadable URL %s", qPrintable(url.toString()));
            return {};
        }
        *sourceUri = url.toString(QUrl::FullyEncoded);
        return materialized;
    }
#endif

    const QString asString = url.toString();
    if (asString.startsWith(QLatin1String("file://"), Qt::CaseInsensitive))
        return readableLocalPath(QUrl(asString).toLocalFile());
    return asString;
}
// What to show while this URL is being copied. A SAF document's URI carries only an opaque id,
// so the provider has to be asked for the name the user knows the file by.
QString importLabel(const QUrl &url)
{
#ifdef Q_OS_ANDROID
    if (AndroidUri::isContentUri(url))
        return AndroidUri::displayName(url);
#endif
    return url.fileName();
}

} // namespace

QString AssetLibrary::provisionalKindForUrl(const QUrl &url) const
{
    // The name, not the path: materializing a content:// URI means copying it, and this runs on
    // every drag move. Both isMediaPath() and provisionalKind() look at the suffix alone, so the
    // display name answers them exactly as the eventual local path would.
    const QString name = importLabel(url);
    if (!isMediaPath(name))
        return {};
    return drift::mediaKindToString(provisionalKind(name));
}

void AssetLibrary::importUrls(const QList<QUrl> &urls)
{
    QStringList paths;
    QHash<QString, QString> sourceUris;
    paths.reserve(urls.size());
    for (const QUrl &url : urls) {
        QString sourceUri;
        const QString path = materializeOne(url, &sourceUri);
        if (path.isEmpty())
            continue;
        paths.append(path);
        if (!sourceUri.isEmpty())
            sourceUris.insert(QFileInfo(path).absoluteFilePath(), sourceUri);
    }
    importFiles(paths, sourceUris, m_importFolderId);
}

bool AssetLibrary::importUrlsAsync(const QList<QUrl> &urls, const QStringList &sequencePaths)
{
    if (m_importing)
        return false;
    if (urls.isEmpty() && sequencePaths.isEmpty()) {
        emit importFinished(0, 0);
        return true;
    }

    m_importing = true;
    emit importingChanged();

    // Captured now, not read from m_importFolderId when the copy finishes: the user can
    // navigate to a different folder while a large/slow copy is still running, and the import
    // should land wherever they were when they started it, not wherever they ended up.
    const QString destinationFolderId = m_importFolderId;
    const int total = urls.size();
    auto *watcher = new QFutureWatcher<Materialized>(this);
    connect(watcher, &QFutureWatcher<Materialized>::finished, this,
            [this, watcher, destinationFolderId, sequencePaths]() {
        watcher->deleteLater();
        Materialized result = watcher->result();
        result.paths.append(sequencePaths);

        // The rows have to exist before importFinished lands: AndroidHome walks countBefore..count
        // and turns every new asset into a clip the moment it sees the signal.
        importFiles(result.paths, result.sourceUris, destinationFolderId);

        m_importing = false;
        emit importingChanged();
        emit importFinished(result.paths.size(), result.failed);
    });

    watcher->setFuture(QtConcurrent::run([this, urls, total]() {
        Materialized out;
        out.paths.reserve(total);
        for (int i = 0; i < total; ++i) {
            const QUrl &url = urls.at(i);
            // Reported before the copy, not after, so the name on screen is the file being worked
            // on rather than the one that just finished.
            const QString label = importLabel(url);
            QMetaObject::invokeMethod(
                this, [this, i, total, label]() { emit importProgress(i, total, label); },
                Qt::QueuedConnection);

            QString sourceUri;
            const QString path = materializeOne(url, &sourceUri);
            if (path.isEmpty()) {
                ++out.failed;
                continue;
            }
            out.paths.append(path);
            if (!sourceUri.isEmpty())
                out.sourceUris.insert(QFileInfo(path).absoluteFilePath(), sourceUri);
        }
        return out;
    }));
    return true;
}

QList<drift::ImageSequenceView> AssetLibrary::detectImageSequences(const QList<QUrl> &urls) const
{
    QStringList paths;
    QHash<QString, QUrl> urlByPath;
    for (const QUrl &url : urls) {
        if (!url.isLocalFile())
            continue;
        const QString path = QFileInfo(url.toLocalFile()).absoluteFilePath();
        paths.append(path);
        urlByPath.insert(path, url);
    }

    QList<drift::ImageSequenceView> out;
    for (const drift::DetectedImageSequence &found : drift::detectImageSequences(paths)) {
        drift::ImageSequenceView view;
        view.displayName = found.displayName;
        view.frameCount = found.frameCount;
        view.skippedAfterGap = found.skippedAfterGap;
        view.pattern = found.sequence.pattern;
        view.start = found.sequence.start;
        for (const QString &path : found.consumedPaths)
            view.consumedUrls.append(urlByPath.value(path));
        out.append(view);
    }
    return out;
}

QString AssetLibrary::imageSequenceImportPath(const QString &pattern, int start, double fps) const
{
    drift::ImageSequence seq;
    seq.pattern = pattern;
    seq.start = start;
    drift::setImageSequenceFps(seq, fps);
    return drift::imageSequencePath(seq);
}

QString AssetLibrary::importOne(const QUrl &url)
{
    QString sourceUri;
    const QString path = materializeOne(url, &sourceUri);
    if (path.isEmpty())
        return {};
    QHash<QString, QString> sourceUris;
    if (!sourceUri.isEmpty())
        sourceUris.insert(QFileInfo(path).absoluteFilePath(), sourceUri);
    return importFilesReturningIds({path}, sourceUris, m_importFolderId).value(0);
}

QStringList AssetLibrary::importLocalPaths(const QStringList &paths)
{
    return importFilesReturningIds(paths, {}, m_importFolderId);
}

bool AssetLibrary::isImportPending(const QString &assetId) const
{
    return m_importPending.contains(assetId);
}

QString AssetLibrary::addGeneratedAsset(drift::MediaAsset asset)
{
    if (!m_project || asset.path.isEmpty())
        return {};

    if (asset.id.isEmpty())
        asset.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    asset.path = QFileInfo(asset.path).absoluteFilePath();
    drift::stampSourceFingerprint(asset);

    const int row = m_project->assetOrder().size();
    beginInsertRows({}, row, row);
    const QString id = m_project->addAsset(asset);
    endInsertRows();
    return id;
}

void AssetLibrary::importFiles(const QStringList &paths, const QHash<QString, QString> &sourceUris,
                               const QString &destinationFolderId)
{
    importFilesReturningIds(paths, sourceUris, destinationFolderId);
}

QStringList AssetLibrary::importFilesReturningIds(const QStringList &paths,
                                                  const QHash<QString, QString> &sourceUris,
                                                  const QString &destinationFolderId)
{
    QStringList ids;
    if (!m_project)
        return ids;

    // The destination was captured when the import started, but completion can land well after
    // that — long enough for the folder to have been deleted, or for the whole project to have
    // been replaced by a load. An asset filed under an id that no longer names a folder would be
    // unreachable from the bin (nothing lists "every asset regardless of folder"), so re-check
    // against the project as it stands now and fall back to root rather than orphan it.
    const QString validatedFolderId =
        (destinationFolderId.isEmpty() || m_project->binFolder(destinationFolderId))
            ? destinationFolderId
            : QString();

    // A .lottie bundle becomes one plain Lottie .json per animation it holds, unpacked once into
    // app data (content-addressed, so the same bundle always maps to the same files).
    QStringList expanded;
    for (const QString &path : paths) {
        if (!drift::isDotLottiePath(path)) {
            expanded.append(path);
            continue;
        }
        const auto animations = drift::unpackDotLottie(
            path, QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/lottie"));
        if (!animations)
            qWarning("import: %s: %s", qPrintable(path), qPrintable(animations.error()));
        else
            expanded.append(*animations);
    }

    for (const QString &path : std::as_const(expanded)) {
        const QFileInfo fileInfo(path);
        const QString absolutePath = fileInfo.absoluteFilePath();
        // A sequence path names no file; its first frame stands in for the existence check.
        const std::optional<drift::ImageSequence> sequence = drift::parseImageSequencePath(path);
        if (sequence ? !QFileInfo::exists(drift::imageSequenceFramePath(*sequence, sequence->start))
                     : !fileInfo.isFile())
            continue;

        const int existingIndex = indexOfPath(absolutePath);
        if (existingIndex >= 0) {
            // A file replaced in place keeps its path, so the row has to be re-probed rather
            // than handed back as-is — otherwise new clips get the old duration and media.
            if (!(sourceNeedsRefresh(existingIndex) && startRefreshProbe(existingIndex)))
                refreshMediaAt(existingIndex);
            ids.append(assetIdAt(existingIndex));
            continue;
        }

        drift::MediaAsset placeholder;
        placeholder.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        placeholder.name = sequence
            ? drift::imageSequenceDisplayName(*sequence, drift::imageSequenceFrames(*sequence).size())
            : fileInfo.fileName();
        placeholder.path = absolutePath;
        placeholder.sourceUri = sourceUris.value(absolutePath);
        placeholder.kind = provisionalKind(absolutePath);
        placeholder.folderId = validatedFolderId;

        const int row = m_project->assetOrder().size();
        beginInsertRows({}, row, row);
        m_project->addAsset(placeholder);
        endInsertRows();

        startImportJob(placeholder.id, absolutePath, !sequence && isImagePath(path));
        ids.append(placeholder.id);
    }
    return ids;
}

#include "moc_AssetLibrary.cpp"
