#pragma once

#include "core/project/sources/VectorSource.h"
#include "engine/media/FfmpegPtr.h"

#include <QList>

#include <atomic>
#include <QImage>
#include <QString>

namespace drift {
// An RGB888 copy of a decoded frame, scaled to width x height in display orientation and
// rotated by `rotation` (0/90/180/270). `swsCache` is reused across frames of one source.
QImage frameToImage(const AVFrame *frame, int width, int height, SwsContextPtr &swsCache, int rotation);
} // namespace drift

class MediaThumbnail
{
public:
    static constexpr int kFilmstripFrameWidth = 120;
    static constexpr int kFilmstripFrameHeight = 68;
    static constexpr int kFilmstripFrameCount = 8;

    // `rotationOverride` (0/90/180/270, or -1 to use the file's own probed display-matrix
    // rotation) lets a bin-level user correction land in the cached thumbnail/filmstrip.
    // `startUs` (cover thumbnail only, ignored by generateFilmstrip) seeks to that source time
    // before capturing the frame, so a trim's "Set In" point becomes the bin's cover image.
    static QString generate(const QString &sourcePath, const QString &kind, int rotationOverride = -1,
                            qint64 startUs = 0);
    // A vector clip's poster frame, keyed by the file or, for an inline document, by its hash.
    static QString generateVector(const drift::VectorSource &source);
    static QString generateFilmstrip(const QString &sourcePath, const QString &kind,
                                     int rotationOverride = -1);
    static QString generateAtTime(const QString &sourcePath, double sourceSeconds);

    // On-demand filmstrip tiles. The coarse strip above only ever holds 8 frames, so a long
    // clip repeats the same image for thousands of px; these fill in the real frame for a
    // given moment. A tile covers `2^level` source seconds starting at `index * 2^level`,
    // so zooming picks a finer level and panning reuses everything already cached.
    // `rotationCorrection` is the clip's (Clip::rotationCorrection), applied on top of the
    // file's own tag, so the strip shows frames the way the timeline does.
    static QString tilePath(const QString &sourcePath, int level, qint64 index,
                            int rotationCorrection = 0);

    // Drops the oldest tile files until the tile cache fits in `maxBytes`.
    static void pruneTileCache(qint64 maxBytes);

    // Deletes everything cached for `sourcePath`: cover thumbnails, strips, frames and tiles.
    // The cache is keyed by path alone, so a file replaced in place would otherwise keep
    // showing the old pictures. Call before regenerating, not after. `tilesOnly` leaves the
    // cover thumbnails and strips alone, for a caller racing a probe that is rewriting them.
    static void forgetSource(const QString &sourcePath, bool tilesOnly = false);
    // The start of every cached file's name for `sourcePath`, for dropping in-memory copies by prefix.
    static QString cachePrefixFor(const QString &sourcePath);

    // A decoder held open across batches of tiles.
    //
    // Opening a decoder is the expensive part: even at 1080p libavcodec allocates a full
    // decoded-picture buffer, and doing that per batch — on a different pool thread each
    // time, so glibc cannot reuse the arena the last one freed — is what makes panning the
    // timeline ratchet RSS up. One instance, pinned to one thread, holds a single working
    // set for as long as tiles keep coming.
    //
    // Not thread-safe: own it from a single thread.
    class TileDecoder
    {
    public:
        TileDecoder() = default;
        ~TileDecoder();

        TileDecoder(const TileDecoder &) = delete;
        TileDecoder &operator=(const TileDecoder &) = delete;

        // Decodes the missing tiles among `indices`, in ascending time order so seeking stays
        // near-sequential. Returns the indices that are now on disk. Reopens only when
        // `sourcePath` differs from the file already open. A set `abort` stops before the next
        // tile; the tiles already written are still returned.
        QList<qint64> generateTiles(const QString &sourcePath, int level,
                                    const QList<qint64> &indices, int rotationCorrection = 0,
                                    const std::atomic<bool> *abort = nullptr);

        // Releases the decoder and its scaler. Safe to call when nothing is open; the next
        // generateTiles() reopens on demand.
        void close();

    private:
        bool ensureOpen(const QString &absolutePath);

        QString m_path;
        drift::AvFormatInputPtr m_fmt;
        drift::AvCodecContextPtr m_codecCtx;
        drift::SwsContextPtr m_sws;
        int m_videoStreamIndex = -1;
    };
};
