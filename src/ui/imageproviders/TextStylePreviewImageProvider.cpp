#include "ui/imageproviders/TextStylePreviewImageProvider.h"

#include "core/animation/ClipAnimation.h"
#include "core/project/clip/Clip.h"
#include "core/text/CaptionPages.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/text/TextLook.h"
#include "core/text/TextStyle.h"
#include "core/text/TitleTemplate.h"
#include "core/storage/StorageManager.h"
#ifdef DRIFT_WITH_SKIA
#include "engine/render2d/shapes/SkiaShapePainter.h"
#include "engine/render2d/skia/SkiaRuntime.h"
#include "engine/render2d/text/SkiaTextPainter.h"
#endif

#include <QCache>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QtMath>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

#include <optional>

namespace {

// Fallback when a pack has no sampleText (should not happen for built-in packs).
const QString kFallbackSample = QStringLiteral("Your text here");

// Preview cards are sized in project pixels against a 1080-wide canvas, which is what maps a pack's
// pixelSize onto the card at the same relative scale the compositor uses.
constexpr double kReferenceWidth = 1080.0;
constexpr int kDefaultWidth = 240;
constexpr int kDefaultHeight = 108;

// Animation and look tiles are small; their canned text is sized against a 150 px tall card so
// the preset's px values (blur, rise) read at thumbnail scale.
constexpr double kTileReferenceHeight = 150.0;
constexpr int kTilePixelSize = 58;

QMutex g_cardMutex;
QCache<QString, QImage> g_cardCache(96);

QImage cachedCard(const QString &key)
{
    QMutexLocker lock(&g_cardMutex);
    const QImage *hit = g_cardCache.object(key);
    return hit ? *hit : QImage();
}

void storeCard(const QString &key, const QImage &image)
{
    QMutexLocker lock(&g_cardMutex);
    // Counted per card: a byte cost against a max of 96 held at most one card.
    g_cardCache.insert(key, new QImage(image));
}

drift::Clip tileClip(const QString &fontFamily, int weight, bool italic, drift::TimeUs durationUs)
{
    drift::Clip clip;
    clip.type = drift::ClipType::Text;
    clip.timelineDuration = durationUs;
    clip.textStyle.fontFamily = fontFamily.isEmpty() ? QStringLiteral("Inter") : fontFamily;
    clip.textStyle.fontWeight = weight > 0 ? weight : 700;
    clip.textStyle.italic = italic;
    clip.textStyle.pixelSize = kTilePixelSize;
    clip.textStyle.wordWrap = true;
    return clip;
}

} // namespace

QImage renderTextCard(const drift::Clip &clip, const QString &text, const QSize &size, double renderScale,
                      drift::TimeUs clipTimeUs, int activeWordIndex, int margin)
{
    QImage card(size + QSize(2 * margin, 2 * margin), QImage::Format_ARGB32_Premultiplied);
    card.fill(Qt::transparent);
#ifdef DRIFT_WITH_SKIA
    const QRectF layoutRect(margin, margin, size.width(), size.height());
    // Same painter the compositor draws, rasterised on the CPU: no GL on the image provider.
    const drift::skia::TextPainterResult painted =
        drift::skia::makeTextPainter(clip, text, layoutRect, renderScale, activeWordIndex, clipTimeUs);
    if (painted.painter) {
        QImage raster = drift::skia::SkiaRuntime::rasterize(*painted.painter);
        // The whole-block motion (fade, slide, pop, zoom...) rides on the GPU layer in playback;
        // a card has no layer, so it applies the same offset/scale/rotation/opacity here. Blur
        // is approximated by a down/up-scale, which is all a thumbnail needs.
        const drift::textanim::BlockProps &block = painted.block;
        if (block.opacity <= 0.001)
            return card;
        if (block.blurPx > 0.5 && !raster.isNull()) {
            const double shrink = 1.0 + block.blurPx / 2.0;
            const QSize small(qMax(1, int(raster.width() / shrink)), qMax(1, int(raster.height() / shrink)));
            raster = raster.scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                         .scaled(raster.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        QPainter p(&card);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setOpacity(block.opacity);
        const QPointF centre = painted.rect.center() + QPointF(block.dx, block.dy);
        p.translate(centre);
        p.rotate(block.rotation);
        p.scale(block.scale, block.scale);
        p.translate(-painted.rect.center());
        p.drawImage(painted.rect.topLeft(), raster);
    }
#else
    Q_UNUSED(clip); Q_UNUSED(text); Q_UNUSED(renderScale); Q_UNUSED(clipTimeUs); Q_UNUSED(activeWordIndex);
#endif
    return card;
}

TextStylePreviewImageProvider::TextStylePreviewImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage TextStylePreviewImageProvider::requestImage(const QString &id, QSize *size,
                                                   const QSize &requestedSize)
{
    // "<presetId>?t=<ms>&word=<n>": a gallery cell on hover asks for the pack at a moment of its
    // animation, with the n-th word of the sample spoken.
    const int queryAt = id.indexOf(QLatin1Char('?'));
    const QUrlQuery query(queryAt >= 0 ? id.mid(queryAt + 1) : QString());
    const std::optional<drift::TextPreset> preset = drift::textPresetForId(id.left(queryAt >= 0 ? queryAt : id.size()));
    if (!preset) {
        if (size)
            *size = QSize();
        return {};
    }

    const int width = requestedSize.width() > 0 ? requestedSize.width() : kDefaultWidth;
    const int height = requestedSize.height() > 0 ? requestedSize.height() : kDefaultHeight;

    drift::Clip clip;
    clip.type = drift::ClipType::Text;
    clip.textStyle = drift::captionCueStyle(preset->style, drift::SubtitleCue{});
    const bool timed = query.hasQueryItem(QStringLiteral("t"));
    drift::TimeUs timeUs = -1;
    if (timed) {
        clip.timelineDuration = 3 * drift::kUsPerSecond;
        timeUs = static_cast<drift::TimeUs>(query.queryItemValue(QStringLiteral("t")).toInt()) * 1000;
    }

    const QString sample = preset->sampleText.isEmpty() ? kFallbackSample : preset->sampleText;
    // A karaoke pack accents nothing at all without a playhead, so the card borrows the second word.
    int activeWord = preset->style.accent.rule == drift::WordAccentRule::Karaoke ? 1 : -1;
    if (query.hasQueryItem(QStringLiteral("word")))
        activeWord = query.queryItemValue(QStringLiteral("word")).toInt();
    const QImage card = renderTextCard(clip, sample, QSize(width, height), width / kReferenceWidth, timeUs, activeWord);
    if (size)
        *size = card.size();
    return card;
}

// ---------------------------------------------------------------------------------------------

TextAnimPreviewImageProvider::TextAnimPreviewImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage TextAnimPreviewImageProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    Q_UNUSED(requestedSize);
    const QUrl url(QStringLiteral("image://textanim/") + id);
    const QUrlQuery query(url);
    const QStringList path = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (path.size() < 2) {
        if (size)
            *size = QSize();
        return {};
    }
    const QString slot = path.at(0);
    const QString presetId = path.at(1);
    const int frameW = qBound(16, query.queryItemValue(QStringLiteral("w")).toInt(), 512);
    const int frameH = qBound(16, query.queryItemValue(QStringLiteral("h")).toInt(), 512);
    const int frames = qBound(1, query.queryItemValue(QStringLiteral("frames")).toInt(), 60);
    // `still` asks for the gallery's parked pose instead of a sprite sheet.
    const bool still = query.hasQueryItem(QStringLiteral("still"));
    const int columns = qMin(6, frames);
    const int rows = (frames + columns - 1) / columns;

    const QString key = QStringLiteral("anim|") + id;
    if (const QImage hit = cachedCard(key); !hit.isNull()) {
        if (size)
            *size = hit.size();
        return hit;
    }

    const std::optional<drift::TextAnimationPreset> preset =
        drift::TextAnimationPresetCatalog::instance().presetForId(presetId);
    if (!preset) {
        if (size)
            *size = QSize();
        return {};
    }

    // The window the frames span: an entrance plus a short hold, a hold then the exit, or one
    // loop period. Reveals are timed from the preset's own defaults over the sample's units.
    const QMap<QString, drift::VectorSlotValue> defaults = preset->defaultParams();
    const double duration = drift::scalarParam(defaults, QStringLiteral("duration"), 0.4);
    const double stagger = drift::scalarParam(defaults, QStringLiteral("stagger"), 0.0);
    const QString sample = preset->sampleText.isEmpty() ? QStringLiteral("Your text") : preset->sampleText;
    const int units = qMax(1, sample.size());
    const double reveal = duration + stagger * qMin(units, 12);
    double windowS = 2.0;
    double t0 = 0.0, t1 = 2.0;
    if (slot == QLatin1String("loop")) {
        const double period = drift::scalarParam(defaults, QStringLiteral("period"), 0.0);
        windowS = period > 0.0 ? period : 2.0;
        t0 = 0.0;
        t1 = windowS;
    } else if (slot == QLatin1String("out")) {
        windowS = reveal + 0.6;
        t0 = 0.0;
        t1 = windowS;
    } else {
        windowS = reveal + 0.6;
        t0 = 0.0;
        t1 = windowS;
    }

    drift::Clip clip = tileClip(QString(), 700, false, drift::secondsToUs(windowS));
    drift::TextAnimationSlot animation;
    animation.presetId = presetId;
    if (slot == QLatin1String("out"))
        clip.textStyle.animation.out = animation;
    else if (slot == QLatin1String("loop"))
        clip.textStyle.animation.loop = animation;
    else
        clip.textStyle.animation.in = animation;

    const double scale = frameH / kTileReferenceHeight;
    // A long sample or word would wrap mid-word and run off a 104 px tile; shrink until the longest
    // word fits the width and the wrapped lines fit the height (average glyph about 0.6 em, bold).
    {
        const double availW = frameW * 0.88;
        const double availH = frameH * 0.88;
        int longest = 1;
        for (const QString &word : sample.split(QLatin1Char(' '), Qt::SkipEmptyParts))
            longest = qMax(longest, int(word.size()));
        double px = clip.textStyle.pixelSize;
        while (px > 12) {
            const double em = px * scale;
            const double lines = qCeil(sample.size() * em * 0.6 / availW);
            if (longest * em * 0.6 <= availW && qMax(1.0, lines) * em * 1.2 <= availH)
                break;
            px *= 0.92;
        }
        clip.textStyle.pixelSize = px;
    }
    if (still) {
        // Text fully in for an entrance; not yet leaving for an exit; the rest pose for a loop.
        const bool settledAtEnd = slot != QLatin1String("out") && slot != QLatin1String("loop");
        const QImage frame = renderTextCard(clip, sample, QSize(frameW, frameH), scale,
                                            drift::secondsToUs(settledAtEnd ? t1 : t0));
        storeCard(key, frame);
        if (size)
            *size = frame.size();
        return frame;
    }

    QImage sheet(frameW * columns, frameH * rows, QImage::Format_ARGB32_Premultiplied);
    sheet.fill(Qt::transparent);
    QPainter p(&sheet);
    for (int i = 0; i < frames; ++i) {
        const double t = frames > 1 ? t0 + (t1 - t0) * i / (frames - 1) : t0;
        const QImage frame = renderTextCard(clip, sample, QSize(frameW, frameH), scale, drift::secondsToUs(t));
        p.drawImage((i % columns) * frameW, (i / columns) * frameH, frame);
    }
    p.end();
    storeCard(key, sheet);
    if (size)
        *size = sheet.size();
    return sheet;
}

// ---------------------------------------------------------------------------------------------

TextLookPreviewImageProvider::TextLookPreviewImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage TextLookPreviewImageProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    const QUrl url(QStringLiteral("image://textlook/") + id);
    const QUrlQuery query(url);
    const QString lookId = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts).value(0);
    if (!drift::textLookForId(lookId)) {
        if (size)
            *size = QSize();
        return {};
    }
    const int width = requestedSize.width() > 0 ? requestedSize.width() : 144;
    const int height = requestedSize.height() > 0 ? requestedSize.height() : 80;
    const QString key = QStringLiteral("look|%1|%2x%3").arg(id).arg(width).arg(height);
    if (const QImage hit = cachedCard(key); !hit.isNull()) {
        if (size)
            *size = hit.size();
        return hit;
    }

    QString text = query.queryItemValue(QStringLiteral("text"), QUrl::FullyDecoded).trimmed();
    if (text.isEmpty())
        text = QStringLiteral("Aa");
    drift::Clip clip = tileClip(query.queryItemValue(QStringLiteral("font"), QUrl::FullyDecoded),
                                query.queryItemValue(QStringLiteral("weight")).toInt(),
                                query.queryItemValue(QStringLiteral("italic")).toInt() != 0, drift::secondsToUs(1.0));
    clip.textStyle.wordWrap = false;
    drift::applyTextLook(clip.textStyle, lookId, {});
    const QImage card = renderTextCard(clip, text, QSize(width, height), height / kTileReferenceHeight);
    storeCard(key, card);
    if (size)
        *size = card.size();
    return card;
}

// ---------------------------------------------------------------------------------------------

namespace {

QMutex g_templateMutex;
QCache<QString, QImage> g_templateCache(160);

QString templateDiskPath(const QString &key)
{
    const QString base = drift::storage::dir(drift::storage::Location::TitleTemplateThumbs);
    if (base.isEmpty())
        return {};
    const QByteArray digest =
        QCryptographicHash::hash((key + QCoreApplication::applicationVersion()).toUtf8(), QCryptographicHash::Sha1).toHex();
    return QDir(base).filePath(QString::fromLatin1(digest) + QStringLiteral(".png"));
}

QImage renderTitleTemplate(const drift::TitleTemplate &tpl, int width, int height, drift::TimeUs timeUs)
{
    constexpr int kCanvasW = 1920;
    constexpr int kCanvasH = 1080;
    const double scale = double(width) / kCanvasW;
    QImage out(width, height, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    const int margin = qRound(width * 0.15);
    for (const drift::Clip &clip : drift::instantiateTitleTemplate(tpl, kCanvasW, kCanvasH, 0)) {
        if (timeUs < clip.timelineStart || timeUs >= clip.timelineEnd())
            continue;
        const drift::TimeUs local = timeUs - clip.timelineStart;
        const QRectF box((clip.positionX.evaluateAt(0) - clip.frameW / 2.0) * scale,
                         (clip.positionY.evaluateAt(0) - clip.frameH / 2.0) * scale, clip.frameW * scale,
                         clip.frameH * scale);
        const double clipOpacity = clip.opacity.evaluateAt(0);

        if (clip.type == drift::ClipType::Text) {
            const QImage card = renderTextCard(clip, clip.textContent,
                                               QSize(qMax(1, qRound(box.width())), qMax(1, qRound(box.height()))), scale,
                                               local, -1, margin);
            p.setOpacity(clipOpacity);
            p.drawImage(box.topLeft() - QPointF(margin, margin), card);
            continue;
        }
#ifdef DRIFT_WITH_SKIA
        drift::skia::ShapePaintRequest request;
        request.style = clip.shapeStyle;
        request.layoutRect = box;
        request.renderScale = scale;
        request.timeSec = drift::usToSeconds(local);
        const drift::skia::ShapePainterResult painted = drift::skia::makeShapePainter(request);
        const QImage raster = drift::skia::SkiaRuntime::rasterize(*painted.painter);
        const drift::ClipAnimSample body = drift::evaluateClipAnimation(
            clip.timelineStart, clip.timelineDuration, clip.animIn, clip.animOut, timeUs, box.width(), box.height());
        double fade = 1.0;
        if (clip.fadeInUs > 0 && local < clip.fadeInUs)
            fade = double(local) / clip.fadeInUs;
        const drift::TimeUs untilEnd = clip.timelineDuration - local;
        if (clip.fadeOutUs > 0 && untilEnd < clip.fadeOutUs)
            fade = qMin(fade, double(untilEnd) / clip.fadeOutUs);
        p.save();
        p.setOpacity(clipOpacity * fade);
        p.translate(box.center() + QPointF(body.dx, body.dy));
        p.rotate(body.rotationDeg);
        p.scale(body.scale, body.scale);
        p.translate(-box.center());
        p.drawImage(painted.rect.topLeft(), raster);
        p.restore();
#endif
    }
    return out;
}

} // namespace

TitleTemplatePreviewImageProvider::TitleTemplatePreviewImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage TitleTemplatePreviewImageProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    Q_UNUSED(requestedSize);
    const int queryAt = id.indexOf(QLatin1Char('?'));
    const QUrlQuery query(queryAt >= 0 ? id.mid(queryAt + 1) : QString());
    const std::optional<drift::TitleTemplate> tpl =
        drift::TitleTemplateCatalog::instance().templateForId(id.left(queryAt >= 0 ? queryAt : id.size()));
    if (!tpl) {
        if (size)
            *size = QSize();
        return {};
    }

    const int width = qBound(64, query.hasQueryItem(QStringLiteral("w")) ? query.queryItemValue(QStringLiteral("w")).toInt() : 320, 1024);
    const int height = width * 9 / 16;
    // Quantised so a scrub of nearby instants shares cards.
    const int defaultMs = int(tpl->durationSec * 500.0);
    const int ms = qMax(0, (query.hasQueryItem(QStringLiteral("t")) ? query.queryItemValue(QStringLiteral("t")).toInt() : defaultMs) / 50 * 50);

    const QString key = QStringLiteral("%1|%2|%3x%4|%5").arg(tpl->id, tpl->contentHash()).arg(width).arg(height).arg(ms);
    {
        QMutexLocker lock(&g_templateMutex);
        if (const QImage *hit = g_templateCache.object(key)) {
            if (size)
                *size = hit->size();
            return *hit;
        }
    }

    const QString diskPath = templateDiskPath(key);
    QImage card;
    if (!diskPath.isEmpty() && card.load(diskPath))
        card = card.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    else {
        card = renderTitleTemplate(*tpl, width, height, drift::secondsToUs(ms / 1000.0));
        if (!diskPath.isEmpty()) {
            QDir().mkpath(QFileInfo(diskPath).absolutePath());
            QSaveFile file(diskPath);
            if (file.open(QIODevice::WriteOnly) && card.save(&file, "PNG"))
                file.commit();
        }
    }
    {
        QMutexLocker lock(&g_templateMutex);
        g_templateCache.insert(key, new QImage(card));
    }
    if (size)
        *size = card.size();
    return card;
}
