#include "app/editor/sessions/MaskingController.h"
#include "app/editor/ProjectFileController.h"

#include "app/bin/AssetLibrary.h"
#include "app/bin/MediaBinController.h"
#include "app/editor/AppController.h"
#include "app/editor/AppControllerDetail.h"
#include "app/editor/sessions/MaskEditSession.h"
#include "app/editor/sessions/MaskStackModel.h"
#include "app/jobs/vision/TrackingController.h"
#include "app/mcp/McpController.h"
#include "app/mcp/McpDetail.h"
#include "core/edit/MaskSpace.h"
#include "engine/compositor/FrameCompositor.h"
#include "core/edit/TimelineOps.h"
#include "core/effects/Mask.h"
#include "core/project/Project.h"
#include "core/project/Track.h"
#include "engine/decode/probe/StillImage.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/encode/writers/MatteWriter.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QList>
#include <QPair>
#include <QScopeGuard>
#include <QSet>
#include <QStringList>
#include <QUuid>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {

// Where a media mask came from, so the panel offers "refine" only on an AI object matte: "brush"
// (painted PNG), "people" (RVM cutout, the only backend writing a foreground pass), "object" (a
// SAM2 matte video in the matte cache) or "file" (anything the user pointed at).
QString mediaSourceKind(const drift::Mask &mask)
{
    if (mask.isSequence())
        return QStringLiteral("sequence");
    if (!mask.isMedia())
        return {};
    const QString mattes = QDir(drift::matteCacheDir()).absolutePath() + QLatin1Char('/');
    if (!QFileInfo(mask.mediaPath).absoluteFilePath().startsWith(mattes))
        return QStringLiteral("file");
    if (mask.mediaPath.endsWith(QStringLiteral(".png")))
        return QStringLiteral("brush");
    if (!mask.mediaFgrPath.isEmpty())
        return QStringLiteral("people");
    return QStringLiteral("object");
}


drift::Mask mediaMask(const QString &path, drift::TimeUs srcOffsetUs, drift::MaskMediaChannel channel,
                      const QString &name)
{
    drift::Mask mask = drift::fullFrameMediaMask(path, srcOffsetUs);
    mask.mediaChannel = channel;
    mask.mediaTimeBase = drift::MaskMediaTimeBase::Adjustment;
    mask.name = name;
    return mask;
}

// The picture a matte on `trackIndex` acts on: the nearest video track below it, i.e. the next
// higher index.
int trackBelow(const drift::Project &project, int trackIndex)
{
    const QList<drift::Track> &tracks = project.tracks();
    for (int t = trackIndex + 1; t < tracks.size(); ++t) {
        if (tracks.at(t).type == drift::TrackType::Video)
            return t;
    }
    return -1;
}

// AppController::deleteSelectedClip's removal, minus the ripple: the matte takes the span the clip
// held, so the clips after it must stay where they are.
void removeClipWithPartners(drift::Project &project, int trackIndex, int clipIndex)
{
    QList<QPair<int, int>> pairs{{trackIndex, clipIndex}};
    const drift::Clip &clip = project.tracks().at(trackIndex).clips.at(clipIndex);
    for (const drift::ClipRef &ref : drift::linkedPartners(project, clip)) {
        const QPair<int, int> partner(ref.trackIndex, ref.clipIndex);
        if (!pairs.contains(partner))
            pairs.append(partner);
    }
    std::sort(pairs.begin(), pairs.end(), [](const QPair<int, int> &a, const QPair<int, int> &b) {
        if (a.first != b.first)
            return a.first > b.first;
        return a.second > b.second;
    });

    QSet<QString> removedClipIds;
    for (const QPair<int, int> &pair : std::as_const(pairs)) {
        removedClipIds.insert(project.tracks().at(pair.first).clips.at(pair.second).id);
        project.tracks()[pair.first].clips.removeAt(pair.second);
    }
    for (drift::Track &track : project.tracks()) {
        for (int i = track.transitions.size() - 1; i >= 0; --i) {
            const drift::Transition &transition = track.transitions.at(i);
            if (removedClipIds.contains(transition.fromClipId) || removedClipIds.contains(transition.toClipId))
                track.transitions.removeAt(i);
        }
    }
}

bool canBecomeSequenceMask(const drift::Clip &clip)
{
    switch (clip.type) {
    case drift::ClipType::Video:
    case drift::ClipType::Image:
    case drift::ClipType::Text:
    case drift::ClipType::Shape:
    case drift::ClipType::Vector:
    case drift::ClipType::Pdf:
    case drift::ClipType::Generator:
    case drift::ClipType::Composite:
        return true;
    case drift::ClipType::Audio:
    case drift::ClipType::Subtitle:
    case drift::ClipType::Adjustment:
    case drift::ClipType::Model3d:
    case drift::ClipType::Procedural:
        break;
    }
    return false;
}

QVector<QPointF> verticesFrom(const QVariantList &points)
{
    QVector<QPointF> vertices;
    vertices.reserve(points.size());
    for (const QVariant &point : points) {
        const QVariantMap map = point.toMap();
        vertices.append(QPointF(map.value(QStringLiteral("x")).toDouble(),
                                map.value(QStringLiteral("y")).toDouble()));
    }
    return vertices;
}

// The closed loops of a stroke worth filling, in the pixels of a matte `matteWidth` wide.
QVector<QVector<QPointF>> strokeLoops(const BrushPreviewStroke &stroke, const QVector<QPointF> &pixels, int matteWidth)
{
    if (!stroke.fillLoops || pixels.size() < 3)
        return {};
    const double diameter = stroke.size * matteWidth;
    return drift::masking::findStrokeLoops(pixels, std::max(diameter, 0.01 * matteWidth), diameter * diameter);
}

// Writes `vertices` as the key at mask time `maskUs`. A key within half a frame of it is the same
// key, so it is replaced rather than duplicated.
void writePathKey(drift::Mask &mask, drift::TimeUs maskUs, drift::TimeUs halfFrameUs,
                  const QVector<drift::ShapeVertex> &vertices)
{
    const auto candidate = mask.pathKeys.lowerBound(maskUs - halfFrameUs);
    if (candidate != mask.pathKeys.end() && qAbs(candidate.key() - maskUs) <= halfFrameUs)
        candidate.value() = vertices;
    else
        mask.pathKeys.insert(maskUs, vertices);
    if (mask.pathKeys.size() == 1)
        mask.vertices = vertices;
}

const QStringList kMaskKeys{QStringLiteral("name"), QStringLiteral("op"), QStringLiteral("invert"),
                            QStringLiteral("enabled"), QStringLiteral("feather"),
                            QStringLiteral("roundness"),
                            QStringLiteral("mediaChannel"), QStringLiteral("lockAspect")};

QVariantMap targetMap(const QString &kind, int trackIndex, int clipIndex, const QString &name)
{
    return QVariantMap{{QStringLiteral("kind"), kind},
                       {QStringLiteral("track"), trackIndex},
                       {QStringLiteral("clip"), clipIndex},
                       {QStringLiteral("name"), name}};
}

} // namespace

namespace drift::masking {

void paintBrushStroke(QImage &image, const QVector<QPointF> &pixelPoints, double radiusPx, double hardness,
                      double opacity, bool erase)
{
    paintBrushStroke(image, pixelPoints, QVector<double>(pixelPoints.size(), radiusPx), hardness, opacity, erase);
}

void paintBrushStroke(QImage &image, const QVector<QPointF> &pixelPoints, const QVector<double> &radiiPx,
                      double hardness, double opacity, bool erase)
{
    if (image.isNull() || pixelPoints.isEmpty() || radiiPx.size() != pixelPoints.size())
        return;
    if (image.format() != QImage::Format_Grayscale8)
        image = image.convertToFormat(QImage::Format_Grayscale8);

    // Dabs accumulate by max into a per-stroke coverage map, so overlapping dabs never build past
    // the stroke's own shape; opacity is applied once when the map is composited.
    QImage coverage(image.size(), QImage::Format_Grayscale8);
    coverage.fill(0);
    // Below 1 so the falloff keeps a ramp at full hardness.
    const double solidStop = std::clamp(hardness, 0.0, 0.99);
    const int width = image.width();
    const int height = image.height();

    int minX = width;
    int minY = height;
    int maxX = -1;
    int maxY = -1;
    const auto dab = [&](const QPointF &centre, double radiusPx) {
        if (radiusPx <= 0)
            return;
        const int x0 = std::max(0, static_cast<int>(std::floor(centre.x() - radiusPx)));
        const int x1 = std::min(width - 1, static_cast<int>(std::ceil(centre.x() + radiusPx)));
        const int y0 = std::max(0, static_cast<int>(std::floor(centre.y() - radiusPx)));
        const int y1 = std::min(height - 1, static_cast<int>(std::ceil(centre.y() + radiusPx)));
        if (x0 > x1 || y0 > y1)
            return;
        minX = std::min(minX, x0);
        maxX = std::max(maxX, x1);
        minY = std::min(minY, y0);
        maxY = std::max(maxY, y1);
        for (int y = y0; y <= y1; ++y) {
            uchar *row = coverage.scanLine(y);
            const double dy = y + 0.5 - centre.y();
            for (int x = x0; x <= x1; ++x) {
                const double dx = x + 0.5 - centre.x();
                const double distance = std::hypot(dx, dy);
                const double d = distance / radiusPx;
                if (d >= 1.0)
                    continue;
                double v = d <= solidStop ? 1.0 : 1.0 - (d - solidStop) / (1.0 - solidStop);
                v *= std::clamp(radiusPx - distance + 0.5, 0.0, 1.0);
                const uchar value = static_cast<uchar>(std::lround(v * 255.0));
                if (value > row[x])
                    row[x] = value;
            }
        }
    };

    dab(pixelPoints.constFirst(), radiiPx.constFirst());
    for (int i = 1; i < pixelPoints.size(); ++i) {
        const QPointF from = pixelPoints.at(i - 1);
        const QPointF to = pixelPoints.at(i);
        const double r0 = radiiPx.at(i - 1);
        const double r1 = radiiPx.at(i);
        const double spacing = std::max(1.0, std::min(r0, r1) * 0.25);
        const double length = std::hypot(to.x() - from.x(), to.y() - from.y());
        const int steps = std::max(1, static_cast<int>(std::ceil(length / spacing)));
        for (int s = 1; s <= steps; ++s) {
            const double t = static_cast<double>(s) / steps;
            dab(from + (to - from) * t, r0 + (r1 - r0) * t);
        }
    }
    if (maxX < 0)
        return;

    const double strength = std::clamp(opacity, 0.0, 1.0) / 255.0;
    for (int y = minY; y <= maxY; ++y) {
        const uchar *src = coverage.constScanLine(y);
        uchar *dst = image.scanLine(y);
        for (int x = minX; x <= maxX; ++x) {
            if (src[x] == 0)
                continue;
            const double a = src[x] * strength;
            dst[x] = static_cast<uchar>(std::lround(erase ? dst[x] * (1.0 - a) : dst[x] + (255 - dst[x]) * a));
        }
    }
}

} // namespace drift::masking

MaskingController::MaskingController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
{
    m_brushPool.setMaxThreadCount(1);
    m_editSession = new MaskEditSession(app, this);
    m_pathEdit = new PathEditSession(app, this);
    m_stackModel = new MaskStackModel(app, this);
}

MaskingController::~MaskingController()
{
    m_brushPool.waitForDone();
}

void MaskingController::setBrushSize(double size)
{
    const double clamped = std::clamp(size, 0.002, 0.5);
    if (clamped == m_brushSize)
        return;
    m_brushSize = clamped;
    emit brushSettingsChanged();
}

void MaskingController::setBrushHardness(double hardness)
{
    const double clamped = std::clamp(hardness, 0.0, 1.0);
    if (clamped == m_brushHardness)
        return;
    m_brushHardness = clamped;
    emit brushSettingsChanged();
}

void MaskingController::setBrushOpacity(double opacity)
{
    const double clamped = std::clamp(opacity, 0.05, 1.0);
    if (clamped == m_brushOpacity)
        return;
    m_brushOpacity = clamped;
    emit brushSettingsChanged();
}

void MaskingController::setBrushSmoothing(double smoothing)
{
    const double clamped = std::clamp(smoothing, 0.0, 1.0);
    if (clamped == m_brushSmoothing)
        return;
    m_brushSmoothing = clamped;
    emit brushSettingsChanged();
}

namespace {

struct BrushPreset
{
    const char *id;
    double size;
    double hardness;
};

constexpr BrushPreset kBrushPresets[] = {
    {"hard", 0.05, 1.0},
    {"soft", 0.12, 0.2},
    {"detail", 0.012, 0.9},
};

} // namespace

QString MaskingController::brushPreset() const
{
    for (const BrushPreset &p : kBrushPresets) {
        if (qFuzzyCompare(m_brushSize, p.size) && qFuzzyCompare(m_brushHardness, p.hardness))
            return QString::fromLatin1(p.id);
    }
    return {};
}

QVariantList MaskingController::brushPresets() const
{
    const QStringList names = {tr("Hard"), tr("Soft"), tr("Detail")};
    QVariantList out;
    int i = 0;
    for (const BrushPreset &p : kBrushPresets) {
        out.append(QVariantMap{{QStringLiteral("id"), QString::fromLatin1(p.id)},
                               {QStringLiteral("name"), names.at(i++)},
                               {QStringLiteral("size"), p.size},
                               {QStringLiteral("hardness"), p.hardness}});
    }
    return out;
}

void MaskingController::applyBrushPreset(const QString &id)
{
    for (const BrushPreset &p : kBrushPresets) {
        if (id == QLatin1String(p.id)) {
            setBrushSize(p.size);
            setBrushHardness(p.hardness);
            return;
        }
    }
}

void MaskingController::setBrushPressureSize(bool on)
{
    if (on == m_brushPressureSize)
        return;
    m_brushPressureSize = on;
    emit brushSettingsChanged();
}

void MaskingController::setBrushFillLoops(bool on)
{
    if (on == m_brushFillLoops)
        return;
    m_brushFillLoops = on;
    emit selectionSettingsChanged();
}

void MaskingController::setWandTolerance(double tolerance)
{
    tolerance = qBound(0.0, tolerance, 100.0);
    if (qFuzzyCompare(tolerance, m_wandTolerance))
        return;
    m_wandTolerance = tolerance;
    emit selectionSettingsChanged();
}

void MaskingController::setWandContiguous(bool on)
{
    if (on == m_wandContiguous)
        return;
    m_wandContiguous = on;
    emit selectionSettingsChanged();
}

void MaskingController::setBrushErase(bool erase)
{
    if (erase == m_brushErase)
        return;
    m_brushErase = erase;
    emit brushSettingsChanged();
}

const drift::MediaAsset *MaskingController::assetAt(int assetIndex) const
{
    const QString id = m_app->m_assetLibrary ? m_app->m_assetLibrary->assetIdAt(assetIndex) : QString{};
    return id.isEmpty() ? nullptr : m_app->m_project.asset(id);
}

QString MaskingController::assetMaskRole(int assetIndex) const
{
    const drift::MediaAsset *asset = assetAt(assetIndex);
    return asset ? asset->maskRole : QString{};
}

void MaskingController::setAssetMaskRole(int assetIndex, const QString &role)
{
    const bool knownRole = role.isEmpty() || role == QLatin1String("luma") || role == QLatin1String("alpha");
    if (!m_app->m_assetLibrary || !knownRole)
        return;

    const drift::Project before = m_app->m_project.detachedCopy();
    if (!m_app->m_assetLibrary->setAssetMaskRole(assetIndex, role))
        return;

    m_app->pushProjectEdit(before, tr("Use as mask"));
    m_app->finishEdit(tr("Mask source updated"));
}

void MaskingController::addAssetMaskToClip(int trackIndex, int clipIndex, int assetIndex)
{
    const drift::MediaAsset *asset = assetAt(assetIndex);
    if (!asset)
        return;

    const drift::Mask mask = mediaMask(asset->path, 0,
                                       asset->maskRole == QLatin1String("alpha")
                                           ? drift::MaskMediaChannel::Alpha
                                           : drift::MaskMediaChannel::Luma,
                                       asset->name);
    const drift::Project before = m_app->m_project;
    const drift::ClipRef added = drift::addLinkedMask(m_app->m_project, trackIndex, clipIndex, mask);
    if (added.trackIndex < 0)
        return;
    const QString addedId = m_app->m_project.tracks().at(added.trackIndex).clips.at(added.clipIndex).id;

    m_app->pushProjectEdit(before, tr("Add mask"));
    m_app->finishEdit(tr("Mask added"));
    m_app->selectClipById(addedId);
}

void MaskingController::addAssetLaneMask(int trackIndex, int assetIndex, double atSeconds)
{
    const drift::MediaAsset *asset = assetAt(assetIndex);
    if (!asset)
        return;

    const drift::Mask mask = mediaMask(asset->path, 0,
                                       asset->maskRole == QLatin1String("alpha")
                                           ? drift::MaskMediaChannel::Alpha
                                           : drift::MaskMediaChannel::Luma,
                                       asset->name);
    const drift::Project before = m_app->m_project;
    const drift::ClipRef added = drift::addLaneMask(m_app->m_project, trackIndex, mask,
                                                    drift::secondsToUs(atSeconds),
                                                    assetMaskDurationUs(assetIndex));
    if (added.trackIndex < 0)
        return;
    const QString addedId = m_app->m_project.tracks().at(added.trackIndex).clips.at(added.clipIndex).id;

    m_app->pushProjectEdit(before, tr("Add mask"));
    m_app->finishEdit(tr("Mask added"));
    m_app->selectClipById(addedId);
}

drift::TimeUs MaskingController::assetMaskDurationUs(int assetIndex) const
{
    const drift::MediaAsset *asset = assetAt(assetIndex);
    if (asset && asset->kind == drift::MediaKind::Video && asset->durationUs > 0)
        return asset->durationUs;
    return drift::imageClipDurationUs();
}

bool MaskingController::canConvertClipToMask(int trackIndex, int clipIndex) const
{
    const drift::Project &project = m_app->m_project;
    if (trackIndex < 0 || trackIndex >= project.tracks().size())
        return false;
    const QList<drift::Clip> &clips = project.tracks().at(trackIndex).clips;
    if (clipIndex < 0 || clipIndex >= clips.size())
        return false;
    const drift::Clip &clip = clips.at(clipIndex);
    if (clip.type != drift::ClipType::Video && clip.type != drift::ClipType::Image)
        return false;
    // The matte plays at 1x forward from srcIn, so a retimed clip would convert to different timing.
    if (clip.effectiveSpeed() != 1.0 || clip.reverse || clip.hasSpeedCurve())
        return false;
    return trackBelow(project, trackIndex) >= 0;
}

QString MaskingController::convertClipToMaskBlocker(int trackIndex, int clipIndex) const
{
    if (canConvertClipToMask(trackIndex, clipIndex))
        return {};
    const drift::Project &project = m_app->m_project;
    if (trackIndex < 0 || trackIndex >= project.tracks().size())
        return {};
    const QList<drift::Clip> &clips = project.tracks().at(trackIndex).clips;
    if (clipIndex < 0 || clipIndex >= clips.size())
        return {};
    const drift::Clip &clip = clips.at(clipIndex);
    if (clip.type != drift::ClipType::Video && clip.type != drift::ClipType::Image)
        return {};
    if (clip.effectiveSpeed() != 1.0 || clip.reverse || clip.hasSpeedCurve())
        return tr("Remove speed changes first");
    return tr("Needs a video track below");
}

void MaskingController::convertClipToMask(int trackIndex, int clipIndex)
{
    if (!canConvertClipToMask(trackIndex, clipIndex))
        return;

    const drift::Clip clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::Mask mask = mediaMask(clip.path, clip.srcIn, drift::MaskMediaChannel::Luma, clip.name);

    const drift::Project before = m_app->m_project;
    removeClipWithPartners(m_app->m_project, trackIndex, clipIndex);
    const int matteTrack = trackBelow(m_app->m_project, trackIndex);
    const drift::ClipRef added = drift::addLaneMask(m_app->m_project, matteTrack, mask,
                                                    clip.timelineStart, clip.timelineDuration);
    if (added.trackIndex < 0)
        return;
    const QString addedId = m_app->m_project.tracks().at(added.trackIndex).clips.at(added.clipIndex).id;

    m_app->pushProjectEdit(before, tr("Convert to mask"));
    m_app->finishEdit(tr("Clip converted to mask"));
    m_app->selectClipById(addedId);
}

QList<QPair<int, int>> MaskingController::sequenceMaskSources(const QVariantList &clipRefs) const
{
    const drift::Project &project = m_app->m_project;
    QList<QPair<int, int>> pairs;
    for (const QVariant &ref : clipRefs) {
        const QVariantMap map = ref.toMap();
        pairs.append(qMakePair(map.value(QStringLiteral("track"), -1).toInt(),
                               map.value(QStringLiteral("clip"), -1).toInt()));
    }
    if (clipRefs.isEmpty()) {
        pairs = m_app->m_selection;
        if (pairs.isEmpty() && m_app->m_selectedTrack >= 0 && m_app->m_selectedClip >= 0)
            pairs.append(qMakePair(m_app->m_selectedTrack, m_app->m_selectedClip));
    }

    QList<QPair<int, int>> valid;
    for (const QPair<int, int> &pair : std::as_const(pairs)) {
        if (!m_app->isValidClipIndex(pair.first, pair.second))
            return {};
        const drift::Clip &source = project.tracks().at(pair.first).clips.at(pair.second);
        if (!canBecomeSequenceMask(source) || !source.sequenceId.isEmpty())
            return {};
        if (!valid.contains(pair))
            valid.append(pair);
    }
    return valid;
}

bool MaskingController::canConvertClipsToSequenceMask(const QVariantList &clipRefs) const
{
    const drift::Project &project = m_app->m_project;
    if (!project.activeSequenceId().isEmpty())
        return false;
    const QList<QPair<int, int>> pairs = sequenceMaskSources(clipRefs);
    if (pairs.isEmpty())
        return false;
    int lowest = 0;
    for (const QPair<int, int> &pair : pairs)
        lowest = qMax(lowest, pair.first);
    return trackBelow(project, lowest) >= 0;
}

bool MaskingController::convertClipsToSequenceMask(const QVariantList &clipRefs)
{
    if (!canConvertClipsToSequenceMask(clipRefs))
        return false;

    drift::Project &project = m_app->m_project;
    const QList<QPair<int, int>> pairs = sequenceMaskSources(clipRefs);
    const QSet<QString> ids = m_app->clipIdsWithPartners(pairs);

    int lowestTrack = 0;
    for (const QPair<int, int> &pair : pairs)
        lowestTrack = qMax(lowestTrack, pair.first);
    QString name = project.tracks().at(pairs.constFirst().first).clips.at(pairs.constFirst().second).name;
    if (name.isEmpty())
        name = tr("Clip");

    drift::TimeUs startUs = std::numeric_limits<drift::TimeUs>::max();
    drift::TimeUs endUs = 0;
    for (const drift::Track &track : project.tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (!ids.contains(clip.id))
                continue;
            startUs = qMin(startUs, clip.timelineStart);
            endUs = qMax(endUs, clip.timelineEnd());
        }
    }
    if (endUs <= startUs)
        return false;

    m_app->setPlaying(false);
    const drift::Project before = project.detachedCopy();

    const QString sequenceId = m_app->moveClipsToNewSequence(ids, startUs);

    drift::MediaAsset asset;
    asset.kind = drift::MediaKind::Composite;
    asset.name = tr("%1 mask").arg(name);
    asset.sequenceId = sequenceId;
    asset.durationUs = endUs - startUs;
    asset.width = project.width();
    asset.height = project.height();
    asset.fps = project.fps();
    asset.folderId = m_app->m_bin->currentFolderId();
    project.addAsset(asset);

    drift::Mask mask;
    mask.shape = drift::MaskShape::Sequence;
    mask.sequenceId = sequenceId;
    mask.mediaChannel = drift::MaskMediaChannel::Alpha;
    mask.mediaTimeBase = drift::MaskMediaTimeBase::Adjustment;
    mask.w = 1.0;
    mask.h = 1.0;
    mask.name = asset.name;
    const drift::ClipRef added = drift::addLaneMask(project, trackBelow(project, lowestTrack), mask,
                                                    startUs, endUs - startUs);
    if (added.trackIndex < 0) {
        project = before.detachedCopy();
        return false;
    }
    const QString addedId = project.tracks().at(added.trackIndex).clips.at(added.clipIndex).id;

    if (m_app->m_assetLibrary)
        m_app->m_assetLibrary->syncToProject();
    m_app->pushProjectEdit(before, tr("Use as mask"));
    m_app->finishEdit(tr("Clips used as mask"));
    m_app->selectClipById(addedId);
    emit m_app->sequenceTabsChanged();
    return true;
}

QString MaskingController::maskSequenceId(int trackIndex, int clipIndex) const
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return {};
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    return clip.adjustmentKind == drift::AdjustmentKind::Mask && clip.mask.isSequence()
               ? clip.mask.sequenceId
               : QString();
}

QString MaskingController::moveMaskToEffectLayer(const QString &maskAdjustmentId, const QString &effectId)
{
    drift::Project &project = m_app->m_project;
    int maskTrack = -1;
    int maskIndex = -1;
    if (!drift::mcpdetail::findClipById(project, maskAdjustmentId, &maskTrack, &maskIndex))
        return {};
    const drift::Clip pinned = project.tracks().at(maskTrack).clips.at(maskIndex);
    int hostTrack = -1;
    int hostIndex = -1;
    if (pinned.adjustmentKind != drift::AdjustmentKind::Mask || pinned.linkedClipId.isEmpty()
        || !drift::mcpdetail::findClipById(project, pinned.linkedClipId, &hostTrack, &hostIndex))
        return {};
    if (pinned.mask.isMedia()) {
        m_app->setLastMessage(tr("Cutouts can't be moved yet"), QStringLiteral("warning"));
        return {};
    }
    if (const auto fits = m_app->effectFitsTrack(-1, effectId); !fits) {
        m_app->setLastMessage(fits.error(), QStringLiteral("warning"));
        return {};
    }
    const drift::Clip host = project.tracks().at(hostTrack).clips.at(hostIndex);

    const drift::Project before = project;
    drift::Clip layer = m_app->buildAdjustmentClip(effectId, host.timelineStart, host.timelineDuration);
    const QString layerId = layer.id;

    drift::Mask mask = pinned.mask;
    const drift::TimeUs rest = qBound(host.timelineStart, m_app->m_playheadUs, host.timelineEnd() - 1);
    const auto canvasPoint = [&](drift::TimeUs at, QPointF p) {
        return drift::hostFrameToCanvas(project, host, at, p);
    };

    const QPointF centre = canvasPoint(rest, QPointF(pinned.mask.valueAt(QStringLiteral("x"), rest - pinned.timelineStart),
                                                     pinned.mask.valueAt(QStringLiteral("y"), rest - pinned.timelineStart)));
    const QSizeF size = drift::hostFrameSizeToCanvas(
        project, host, rest,
        QSizeF(pinned.mask.valueAt(QStringLiteral("w"), rest - pinned.timelineStart),
               pinned.mask.valueAt(QStringLiteral("h"), rest - pinned.timelineStart)));
    mask.x = centre.x();
    mask.y = centre.y();
    mask.w = size.width();
    mask.h = size.height();

    const bool animated = std::any_of(pinned.mask.keyframes.begin(), pinned.mask.keyframes.end(),
                                      [](const drift::KeyframeTrack<double> &k) { return !k.isEmpty(); });
    if (animated) {
        QSet<drift::TimeUs> centreKeys;
        QSet<drift::TimeUs> sizeKeys;
        for (const QString &key : {QStringLiteral("x"), QStringLiteral("y")}) {
            for (auto it = pinned.mask.keyframes.value(key).keyframes().constBegin();
                 it != pinned.mask.keyframes.value(key).keyframes().constEnd(); ++it)
                centreKeys.insert(it.key());
        }
        for (const QString &key : {QStringLiteral("w"), QStringLiteral("h")}) {
            for (auto it = pinned.mask.keyframes.value(key).keyframes().constBegin();
                 it != pinned.mask.keyframes.value(key).keyframes().constEnd(); ++it)
                sizeKeys.insert(it.key());
        }
        for (const drift::TimeUs t : std::as_const(centreKeys)) {
            const QPointF p = canvasPoint(host.timelineStart + t,
                                          QPointF(pinned.mask.valueAt(QStringLiteral("x"), t),
                                                  pinned.mask.valueAt(QStringLiteral("y"), t)));
            mask.keyframes[QStringLiteral("x")].setKeyframe(t, p.x());
            mask.keyframes[QStringLiteral("y")].setKeyframe(t, p.y());
        }
        for (const drift::TimeUs t : std::as_const(sizeKeys)) {
            const QSizeF s = drift::hostFrameSizeToCanvas(project, host, host.timelineStart + t,
                                                          QSizeF(pinned.mask.valueAt(QStringLiteral("w"), t),
                                                                 pinned.mask.valueAt(QStringLiteral("h"), t)));
            mask.keyframes[QStringLiteral("w")].setKeyframe(t, s.width());
            mask.keyframes[QStringLiteral("h")].setKeyframe(t, s.height());
        }
    }

    for (drift::ShapeVertex &v : mask.vertices)
        v = drift::mapVertex(v, [&](const QPointF &p) { return canvasPoint(rest, p); });
    for (auto it = mask.pathKeys.begin(); it != mask.pathKeys.end(); ++it) {
        for (drift::ShapeVertex &v : it.value())
            v = drift::mapVertex(v, [&](const QPointF &p) { return canvasPoint(host.timelineStart + it.key(), p); });
    }

    layer.mask = mask;
    const int at = drift::insertTrackAboveForClipType(project, hostTrack, drift::ClipType::Adjustment);
    project.tracks()[at].clips.append(layer);

    m_app->m_tracking->retargetMask(maskAdjustmentId, layerId);

    int removeTrack = -1;
    int removeIndex = -1;
    if (drift::mcpdetail::findClipById(project, maskAdjustmentId, &removeTrack, &removeIndex))
        removeClipWithPartners(project, removeTrack, removeIndex);

    m_app->pushProjectEdit(before, tr("Blur area"));
    m_app->finishEdit(tr("Mask moved to an effect layer"));
    m_app->selectClipById(layerId);
    return layerId;
}

QVariantMap MaskingController::maskTarget() const
{
    const drift::Project &project = m_app->m_project;
    const int trackIndex = m_app->m_selectedTrack;
    const int clipIndex = m_app->m_selectedClip;
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return targetMap(QStringLiteral("none"), -1, -1, {});

    const drift::Track &track = project.tracks().at(trackIndex);
    const drift::Clip &clip = track.clips.at(clipIndex);
    if (clip.type != drift::ClipType::Adjustment) {
        if (track.type != drift::TrackType::Video)
            return targetMap(QStringLiteral("none"), -1, -1, {});
        return targetMap(QStringLiteral("clip"), trackIndex, clipIndex, clip.name);
    }

    if (track.isAdjustmentLane()) {
        if (clip.adjustmentKind != drift::AdjustmentKind::Mask)
            return targetMap(QStringLiteral("none"), -1, -1, {});
        const int parent = drift::adjustmentLaneParentIndex(project, trackIndex);
        if (parent < 0)
            return targetMap(QStringLiteral("none"), -1, -1, {});
        const drift::Track &host = project.tracks().at(parent);
        if (!clip.linkedClipId.isEmpty()) {
            for (int c = 0; c < host.clips.size(); ++c) {
                if (host.clips.at(c).id == clip.linkedClipId)
                    return targetMap(QStringLiteral("clip"), parent, c, host.clips.at(c).name);
            }
            return targetMap(QStringLiteral("none"), -1, -1, {});
        }
        for (int c = 0; c < host.clips.size(); ++c) {
            const drift::Clip &media = host.clips.at(c);
            if (media.type != drift::ClipType::Adjustment && media.containsTime(m_app->m_playheadUs))
                return targetMap(QStringLiteral("clip"), parent, c, media.name);
        }
        return targetMap(QStringLiteral("none"), -1, -1, {});
    }

    if (clip.adjustmentKind != drift::AdjustmentKind::Mask
        && clip.adjustmentKind != drift::AdjustmentKind::VideoEffects) {
        return targetMap(QStringLiteral("none"), -1, -1, {});
    }
    return targetMap(QStringLiteral("adjustment"), trackIndex, clipIndex, maskLabel(clip.mask));
}

QVariantList MaskingController::maskStack(int trackIndex, int clipIndex) const
{
    const drift::Project &project = m_app->m_project;
    QVariantList out;
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return out;
    const drift::Clip &target = project.tracks().at(trackIndex).clips.at(clipIndex);

    const auto entry = [this](const drift::Clip &adjustment, int t, int c, bool pinned) {
        const drift::Mask &mask = adjustment.mask;
        const bool selected = t == m_app->m_selectedTrack && c == m_app->m_selectedClip;
        return QVariantMap{
            {QStringLiteral("track"), t},
            {QStringLiteral("clip"), c},
            {QStringLiteral("id"), adjustment.id},
            {QStringLiteral("name"), maskLabel(mask)},
            {QStringLiteral("shape"), drift::maskShapeToString(mask.shape)},
            {QStringLiteral("op"), drift::maskOpToString(mask.op)},
            {QStringLiteral("invert"), mask.invert},
            {QStringLiteral("enabled"), mask.enabled},
            {QStringLiteral("feather"), mask.feather},
            {QStringLiteral("roundness"), mask.roundness},
            {QStringLiteral("mediaChannel"), drift::maskMediaChannelToString(mask.mediaChannel)},
            {QStringLiteral("isMedia"), mask.isMedia()},
            {QStringLiteral("mediaSource"), mediaSourceKind(mask)},
            {QStringLiteral("pinned"), pinned},
            {QStringLiteral("pathAnimated"), !mask.pathKeys.isEmpty()},
            {QStringLiteral("pathKeyCount"), int(mask.pathKeys.size())},
            {QStringLiteral("selected"), selected},
        };
    };

    if (target.type != drift::ClipType::Adjustment) {
        for (const int laneIndex : drift::adjustmentLaneIndexes(project, trackIndex)) {
            const drift::Track &lane = project.tracks().at(laneIndex);
            for (int c = 0; c < lane.clips.size(); ++c) {
                const drift::Clip &adjustment = lane.clips.at(c);
                if (adjustment.adjustmentKind != drift::AdjustmentKind::Mask)
                    continue;
                const bool pinned = !adjustment.linkedClipId.isEmpty() && adjustment.linkedClipId == target.id;
                const bool unpinnedOverlap = adjustment.linkedClipId.isEmpty()
                                             && adjustment.timelineStart < target.timelineEnd()
                                             && adjustment.timelineEnd() > target.timelineStart;
                if (pinned || unpinnedOverlap)
                    out.append(entry(adjustment, laneIndex, c, pinned));
            }
        }
        return out;
    }

    if (target.mask.shape != drift::MaskShape::None)
        out.append(entry(target, trackIndex, clipIndex, false));
    return out;
}

void MaskingController::addShapeMask(int trackIndex, int clipIndex, const QString &shape, double x, double y,
                                     double w, double h)
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return;
    if (shape != QLatin1String("rectangle") && shape != QLatin1String("ellipse"))
        return;

    drift::Mask mask = m_app->maskFromCatalogId(shape);
    mask.x = x;
    mask.y = y;
    mask.w = std::max(0.01, w);
    mask.h = std::max(0.01, h);

    const drift::Project before = m_app->m_project;
    if (m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).type == drift::ClipType::Adjustment) {
        // Assigned directly: writeClipMask would carry the replaced mask's keyframes onto the new one.
        m_app->m_project.tracks()[trackIndex].clips[clipIndex].mask = mask;
        m_app->pushProjectEdit(before, tr("Draw mask"));
        m_app->finishEdit(tr("Mask added"));
        return;
    }

    const drift::ClipRef added = drift::addLinkedMask(m_app->m_project, trackIndex, clipIndex, mask);
    if (added.trackIndex < 0)
        return;
    const QString addedId = m_app->m_project.tracks().at(added.trackIndex).clips.at(added.clipIndex).id;

    m_app->pushProjectEdit(before, tr("Draw mask"));
    m_app->finishEdit(tr("Mask added"));
    m_app->selectClipById(addedId);
}

void MaskingController::brushStroke(int trackIndex, int clipIndex, const QVariantList &points, bool erase)
{
    if (!isBrushTarget(trackIndex, clipIndex) || points.isEmpty())
        return;

    BrushPreviewStroke stroke;
    stroke.points = verticesFrom(points);
    stroke.pressures = QVector<double>(stroke.points.size(), 1.0);
    stroke.erase = erase;
    stroke.size = m_brushSize;
    stroke.hardness = m_brushHardness;
    stroke.opacity = m_brushOpacity;
    paintStroke(trackIndex, clipIndex, stroke, 0);
}

void MaskingController::paintStroke(int trackIndex, int clipIndex, const BrushPreviewStroke &stroke,
                                    quint64 strokeSeq)
{
    const QPair<int, int> cutout = selectedCutoutMask(trackIndex, clipIndex);
    if (cutout.first >= 0) {
        paintCutoutPatch(m_app->m_project.tracks().at(cutout.first).clips.at(cutout.second).id, stroke, strokeSeq);
        return;
    }
    QImage image = brushImage(trackIndex, clipIndex);
    QVector<QPointF> pixels;
    QVector<double> radii;
    pixels.reserve(stroke.points.size());
    radii.reserve(stroke.points.size());
    for (int i = 0; i < stroke.points.size(); ++i) {
        pixels.append(QPointF(stroke.points.at(i).x() * image.width(), stroke.points.at(i).y() * image.height()));
        radii.append(stroke.size * image.width() / 2.0
                     * brushPressureScale(stroke.pressures.value(i, 1.0), stroke.pressureSize));
    }
    drift::masking::paintBrushStroke(image, pixels, radii, stroke.hardness, stroke.opacity, stroke.erase);
    for (const QVector<QPointF> &loop : strokeLoops(stroke, pixels, image.width()))
        drift::masking::fillPolygon(image, loop, stroke.erase, stroke.opacity);
    commitBrushMatte(trackIndex, clipIndex, image, tr("Brush stroke"), strokeSeq);
}

const BrushPreviewStroke *MaskingController::previewStroke(int index) const
{
    if (index < 0)
        return m_stroke.active ? &m_stroke.preview : nullptr;
    return index < m_pendingStrokes.size() ? &m_pendingStrokes.at(index) : nullptr;
}

QString MaskingController::clipIdAt(int trackIndex, int clipIndex) const
{
    return m_app->isValidClipIndex(trackIndex, clipIndex)
               ? m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).id
               : QString();
}

bool MaskingController::strokeBegin(const QString &clipId, double x, double y, double frameW, double frameH,
                                    bool erase, double pressure)
{
    strokeCancel();
    bool target = false;
    const QList<drift::Track> &tracks = m_app->m_project.tracks();
    for (int t = 0; t < tracks.size() && !target; ++t) {
        for (int c = 0; c < tracks.at(t).clips.size(); ++c) {
            if (tracks.at(t).clips.at(c).id == clipId) {
                target = isBrushTarget(t, c);
                break;
            }
        }
    }
    if (!target)
        return false;
    m_stroke = LiveStroke();
    m_stroke.active = true;
    m_stroke.clipId = clipId;
    m_stroke.frameW = std::max(1.0, frameW);
    m_stroke.frameH = std::max(1.0, frameH);
    BrushPreviewStroke &p = m_stroke.preview;
    p.erase = erase;
    p.pressureSize = m_brushPressureSize;
    p.size = m_brushSize;
    p.hardness = m_brushHardness;
    p.opacity = m_brushOpacity;
    p.fillLoops = m_brushFillLoops;
    p.points.append(QPointF(x / m_stroke.frameW, y / m_stroke.frameH));
    p.pressures.append(pressure);
    emit strokePreviewChanged();
    return true;
}

void MaskingController::strokeAdd(double x, double y, double pressure)
{
    if (!m_stroke.active)
        return;
    BrushPreviewStroke &p = m_stroke.preview;
    const QPointF last = p.points.constLast();
    if (std::hypot(x - last.x() * m_stroke.frameW, y - last.y() * m_stroke.frameH) < 2.0)
        return;
    p.points.append(QPointF(x / m_stroke.frameW, y / m_stroke.frameH));
    p.pressures.append(pressure);
    emit strokePreviewChanged();
}

void MaskingController::strokeEnd()
{
    if (!m_stroke.active)
        return;
    BrushPreviewStroke stroke = std::move(m_stroke.preview);
    const QString clipId = m_stroke.clipId;
    m_stroke = LiveStroke();

    int trackIndex = -1;
    int clipIndex = -1;
    const QList<drift::Track> &tracks = m_app->m_project.tracks();
    for (int t = 0; t < tracks.size() && trackIndex < 0; ++t) {
        for (int c = 0; c < tracks.at(t).clips.size(); ++c) {
            if (tracks.at(t).clips.at(c).id == clipId) {
                trackIndex = t;
                clipIndex = c;
                break;
            }
        }
    }
    if (trackIndex < 0 || !isBrushTarget(trackIndex, clipIndex)) {
        emit strokePreviewChanged();
        return;
    }
    stroke.seq = m_nextStrokeSeq++;
    m_pendingStrokes.append(stroke);
    emit strokePreviewChanged();
    paintStroke(trackIndex, clipIndex, stroke, stroke.seq);
}

void MaskingController::strokeCancel()
{
    if (!m_stroke.active)
        return;
    m_stroke = LiveStroke();
    emit strokePreviewChanged();
}

void MaskingController::clearStrokePreview()
{
    if (m_pendingStrokes.isEmpty())
        return;
    m_pendingStrokes.clear();
    emit strokePreviewChanged();
}

bool MaskingController::hasSelectedBrushMask(int trackIndex, int clipIndex) const
{
    if (!isBrushTarget(trackIndex, clipIndex))
        return false;
    return selectedBrushMask(trackIndex, clipIndex).first >= 0;
}

void MaskingController::brushFill(int trackIndex, int clipIndex, bool clear)
{
    if (!isBrushTarget(trackIndex, clipIndex))
        return;
    // Clearing a mask that does not exist would create one that hides the whole clip.
    if (clear && !hasSelectedBrushMask(trackIndex, clipIndex))
        return;

    QImage image = brushImage(trackIndex, clipIndex);
    image.fill(clear ? 0 : 255);
    commitBrushMatte(trackIndex, clipIndex, image, clear ? tr("Clear mask") : tr("Fill mask"));
}

bool MaskingController::isBrushTarget(int trackIndex, int clipIndex) const
{
    return m_app->isValidClipIndex(trackIndex, clipIndex)
           && m_app->m_project.tracks().at(trackIndex).type == drift::TrackType::Video
           && m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Adjustment;
}

QPair<int, int> MaskingController::selectedCutoutMask(int trackIndex, int clipIndex) const
{
    const int selTrack = m_app->m_selectedTrack;
    const int selClip = m_app->m_selectedClip;
    if (!m_app->isValidClipIndex(selTrack, selClip) || !m_app->isValidClipIndex(trackIndex, clipIndex))
        return {-1, -1};
    const drift::Project &project = m_app->m_project;
    const drift::Clip &adjustment = project.tracks().at(selTrack).clips.at(selClip);
    if (adjustment.type != drift::ClipType::Adjustment || adjustment.adjustmentKind != drift::AdjustmentKind::Mask
        || adjustment.linkedClipId.isEmpty()
        || adjustment.linkedClipId != project.tracks().at(trackIndex).clips.at(clipIndex).id)
        return {-1, -1};
    const QString kind = mediaSourceKind(adjustment.mask);
    return kind == QLatin1String("object") || kind == QLatin1String("people") ? QPair<int, int>(selTrack, selClip)
                                                                              : QPair<int, int>(-1, -1);
}

bool MaskingController::hasSelectedCutoutMask(int trackIndex, int clipIndex) const
{
    return isBrushTarget(trackIndex, clipIndex) && selectedCutoutMask(trackIndex, clipIndex).first >= 0;
}

drift::TimeUs MaskingController::cutoutMediaUs(const QString &maskClipId) const
{
    const drift::Project &project = m_app->m_project;
    int t = -1;
    int c = -1;
    if (!drift::mcpdetail::findClipById(project, maskClipId, &t, &c))
        return -1;
    const drift::Clip &adjustment = project.tracks().at(t).clips.at(c);
    int ht = -1;
    int hc = -1;
    if (!drift::mcpdetail::findClipById(project, adjustment.linkedClipId, &ht, &hc))
        return -1;
    return FrameCompositor::maskMediaSourceTimeUs(project.tracks().at(ht).clips.at(hc), adjustment.mask,
                                                  adjustment.timelineStart, adjustment.srcIn, m_app->m_playheadUs);
}

bool MaskingController::hasCutoutPatchAtPlayhead(const QString &maskClipId) const
{
    int t = -1;
    int c = -1;
    const drift::TimeUs mediaUs = cutoutMediaUs(maskClipId);
    if (mediaUs < 0 || !drift::mcpdetail::findClipById(m_app->m_project, maskClipId, &t, &c))
        return false;
    return m_app->m_project.tracks().at(t).clips.at(c).mask.patchKeyAt(mediaUs, halfFrameUs()) >= 0;
}

void MaskingController::clearCutoutPatch(const QString &maskClipId)
{
    int t = -1;
    int c = -1;
    const drift::TimeUs mediaUs = cutoutMediaUs(maskClipId);
    if (mediaUs < 0 || !drift::mcpdetail::findClipById(m_app->m_project, maskClipId, &t, &c))
        return;
    const drift::TimeUs key = m_app->m_project.tracks().at(t).clips.at(c).mask.patchKeyAt(mediaUs, halfFrameUs());
    if (key < 0)
        return;
    const drift::Project before = m_app->m_project;
    // Straight into the clip: writeClipMask hands an emptied set back from the previous mask.
    m_app->m_project.tracks()[t].clips[c].mask.mediaPatches.remove(key);
    m_app->pushProjectEdit(before, tr("Clear cutout fix"));
    m_app->finishEdit(tr("Cutout fix cleared"));
}

void MaskingController::paintCutoutPatch(const QString &maskClipId, const BrushPreviewStroke &stroke,
                                         quint64 strokeSeq)
{
    paintCutoutCover(maskClipId, [&stroke](const QSize &size) {
        QVector<QPointF> pixels;
        QVector<double> radii;
        for (int i = 0; i < stroke.points.size(); ++i) {
            pixels.append(QPointF(stroke.points.at(i).x() * size.width(), stroke.points.at(i).y() * size.height()));
            radii.append(stroke.size * size.width() / 2.0
                         * brushPressureScale(stroke.pressures.value(i, 1.0), stroke.pressureSize));
        }
        QImage cover(size, QImage::Format_Grayscale8);
        cover.fill(0);
        drift::masking::paintBrushStroke(cover, pixels, radii, stroke.hardness, stroke.opacity, false);
        for (const QVector<QPointF> &loop : strokeLoops(stroke, pixels, size.width()))
            drift::masking::fillPolygon(cover, loop, false, stroke.opacity);
        return cover;
    }, stroke.erase, strokeSeq);
}

void MaskingController::paintCutoutCover(const QString &maskClipId,
                                         const std::function<QImage(const QSize &)> &makeCover, bool erase,
                                         quint64 strokeSeq)
{
    int t = -1;
    int c = -1;
    const drift::TimeUs mediaUs = cutoutMediaUs(maskClipId);
    if (mediaUs < 0 || !drift::mcpdetail::findClipById(m_app->m_project, maskClipId, &t, &c))
        return;
    const drift::Mask &mask = m_app->m_project.tracks().at(t).clips.at(c).mask;
    int ht = -1;
    int hc = -1;
    drift::mcpdetail::findClipById(m_app->m_project, m_app->m_project.tracks().at(t).clips.at(c).linkedClipId, &ht, &hc);

    QImage image;
    if ((m_brushSavesInFlight > 0 || m_patchSaveFailed) && !m_patchImage.isNull() && m_patchMaskId == maskClipId
        && m_patchMediaUs == mediaUs) {
        image = m_patchImage;
    } else {
        const QString existing = mask.patchAt(mediaUs, halfFrameUs());
        if (!existing.isEmpty())
            image = QImage(existing).convertToFormat(QImage::Format_ARGB32);
    }
    if (image.isNull()) {
        image = QImage(brushMatteSize(ht, hc), QImage::Format_ARGB32);
        image.fill(Qt::transparent);
    }

    QImage cover = makeCover(image.size()).convertToFormat(QImage::Format_Grayscale8);
    if (cover.size() != image.size())
        cover = cover.scaled(image.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    // The stroke goes over the fix: alpha unions and the gray becomes the alpha-weighted mix of the
    // old fix and the stroke's target value.
    const int target = erase ? 0 : 255;
    for (int y = 0; y < image.height(); ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(image.scanLine(y));
        const uchar *coverRow = cover.constScanLine(y);
        for (int x = 0; x < image.width(); ++x) {
            const double s = coverRow[x] / 255.0;
            if (s <= 0.0)
                continue;
            const double a = qAlpha(row[x]) / 255.0;
            const double merged = 1.0 - (1.0 - a) * (1.0 - s);
            const double gray = (qGray(row[x]) * a * (1.0 - s) + target * s) / merged;
            const int g = qBound(0, int(std::lround(gray)), 255);
            row[x] = qRgba(g, g, g, qBound(0, int(std::lround(merged * 255.0)), 255));
        }
    }

    const QString path = QDir(drift::matteCacheDir())
                             .filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".png"));
    m_patchImage = image;
    m_patchPendingPath = path;
    m_patchMaskId = maskClipId;
    m_patchMediaUs = mediaUs;
    m_sessionBrushMattes.insert(QFileInfo(path).absoluteFilePath());
    setBrushSavesInFlight(m_brushSavesInFlight + 1);
    (void)QtConcurrent::run(&m_brushPool, [this, image, path, maskClipId, mediaUs, strokeSeq] {
        const bool ok = image.save(path, "PNG");
        QMetaObject::invokeMethod(this, [this, ok, path, maskClipId, mediaUs, strokeSeq] {
            finishPatchSave(ok, path, maskClipId, mediaUs, strokeSeq);
        }, Qt::QueuedConnection);
    });
}

void MaskingController::finishPatchSave(bool ok, const QString &path, const QString &maskClipId,
                                        drift::TimeUs mediaUs, quint64 strokeSeq)
{
    setBrushSavesInFlight(m_brushSavesInFlight - 1);
    const auto applied = qScopeGuard([this, &maskClipId, strokeSeq] {
        for (int i = 0; strokeSeq != 0 && i < m_pendingStrokes.size(); ++i) {
            if (m_pendingStrokes.at(i).seq == strokeSeq) {
                m_pendingStrokes.removeAt(i);
                emit strokePreviewChanged();
                break;
            }
        }
        emit brushApplied(maskClipId);
    });
    if (path == m_patchPendingPath)
        m_patchSaveFailed = !ok;
    if (!ok) {
        qWarning() << "Could not save cutout fix" << path;
        m_app->setLastMessage(tr("Could not save the cutout fix. The next stroke will try again"),
                              QStringLiteral("error"));
        return;
    }

    int t = -1;
    int c = -1;
    if (!drift::mcpdetail::findClipById(m_app->m_project, maskClipId, &t, &c))
        return;
    const drift::Project before = m_app->m_project;
    drift::Mask mask = m_app->m_project.tracks().at(t).clips.at(c).mask;
    const drift::TimeUs old = mask.patchKeyAt(mediaUs, halfFrameUs());
    if (old >= 0)
        mask.mediaPatches.remove(old);
    mask.mediaPatches.insert(mediaUs, path);
    m_app->writeClipMask(t, c, mask);
    m_app->pushProjectEdit(before, tr("Fix cutout frame"));
    m_app->finishEdit(tr("Cutout frame fixed"));
}

double MaskingController::featherLimit(int trackIndex, int clipIndex) const
{
    const drift::Project &project = m_app->m_project;
    double frameW = project.width();
    double frameH = project.height();
    if (m_app->isValidClipIndex(trackIndex, clipIndex)) {
        const drift::Clip &clip = project.tracks().at(trackIndex).clips.at(clipIndex);
        if (clip.type != drift::ClipType::Adjustment) {
            const drift::ClipLayout layout = drift::clipLayoutAt(
                clip, m_app->m_playheadUs - clip.timelineStart, QSizeF(project.width(), project.height()));
            const double w = std::abs(layout.frameW * layout.scaleX);
            const double h = std::abs(layout.frameH * layout.scaleY);
            if (w > 0.0 && h > 0.0) {
                frameW = w;
                frameH = h;
            }
        }
    }
    return std::max(1.0, std::round(std::max(frameW, frameH) * 0.5));
}

bool MaskingController::findBrushTarget(const QString &clipId, int *trackIndex, int *clipIndex) const
{
    const QList<drift::Track> &tracks = m_app->m_project.tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        for (int c = 0; c < tracks.at(t).clips.size(); ++c) {
            if (tracks.at(t).clips.at(c).id == clipId && isBrushTarget(t, c)) {
                *trackIndex = t;
                *clipIndex = c;
                return true;
            }
        }
    }
    return false;
}

void MaskingController::applyCover(int trackIndex, int clipIndex,
                                   const std::function<QImage(const QSize &)> &makeCover, bool erase,
                                   const QString &undoText)
{
    const QPair<int, int> cutout = selectedCutoutMask(trackIndex, clipIndex);
    if (cutout.first >= 0) {
        paintCutoutCover(m_app->m_project.tracks().at(cutout.first).clips.at(cutout.second).id, makeCover, erase, 0);
        return;
    }
    QImage image = brushImage(trackIndex, clipIndex);
    drift::masking::applyCover(image, makeCover(image.size()), erase);
    commitBrushMatte(trackIndex, clipIndex, image, undoText);
}

bool MaskingController::fillOutline(const QString &clipId, const QVariantList &points, bool erase,
                                    const QString &undoText)
{
    int t = -1;
    int c = -1;
    const QVector<QPointF> outline = verticesFrom(points);
    if (outline.size() < 3 || !findBrushTarget(clipId, &t, &c))
        return false;
    applyCover(t, c, [&outline](const QSize &size) {
        QVector<QPointF> pixels;
        for (const QPointF &p : outline)
            pixels.append(QPointF(p.x() * size.width(), p.y() * size.height()));
        QImage cover(size, QImage::Format_Grayscale8);
        cover.fill(0);
        drift::masking::fillPolygon(cover, pixels, false);
        return cover;
    }, erase, undoText);
    return true;
}

bool MaskingController::lassoFill(const QString &clipId, const QVariantList &points, bool erase)
{
    return fillOutline(clipId, points, erase, tr("Lasso selection"));
}

bool MaskingController::scissorsFill(const QString &clipId, const QVariantList &points, bool erase)
{
    return fillOutline(clipId, points, erase, tr("Scissors selection"));
}

QImage MaskingController::clipFrameAtPlayhead(int trackIndex, int clipIndex, drift::TimeUs *sourceUs) const
{
    constexpr int kMaxSide = 1024;
    constexpr quint64 kSelectStreamId = 0xA5'11'5C'A4'00'00'00'21ull;
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::TimeUs timelineUs = qBound(clip.timelineStart, m_app->m_playheadUs,
                                            clip.timelineStart + std::max<drift::TimeUs>(1, clip.timelineDuration) - 1);
    const drift::TimeUs source = clip.timelineToSourceUs(timelineUs);
    if (sourceUs)
        *sourceUs = source;
    QImage frame;
    if (clip.type == drift::ClipType::Image)
        frame = drift::decodeStillImage(clip.path, kMaxSide, kMaxSide);
    else if (clip.type == drift::ClipType::Video)
        frame = ClipReaderPool::instance().readVideoFrame(clip.path, kSelectStreamId, source, kMaxSide, kMaxSide,
                                                          clip.rotationCorrection);
    if (frame.isNull())
        return {};
    if (clip.sourceFrame != QRectF(0, 0, 1, 1)) {
        const QRect crop = QRectF(clip.sourceFrame.x() * frame.width(), clip.sourceFrame.y() * frame.height(),
                                  clip.sourceFrame.width() * frame.width(), clip.sourceFrame.height() * frame.height())
                               .toAlignedRect()
                               .intersected(frame.rect());
        if (crop.width() > 1 && crop.height() > 1)
            frame = frame.copy(crop);
    }
    return frame;
}

bool MaskingController::scissorsPrepare(const QString &clipId)
{
    int t = -1;
    int c = -1;
    if (!findBrushTarget(clipId, &t, &c))
        return false;
    const drift::Clip &clip = m_app->m_project.tracks().at(t).clips.at(c);
    const drift::TimeUs timelineUs = qBound(clip.timelineStart, m_app->m_playheadUs,
                                            clip.timelineStart + std::max<drift::TimeUs>(1, clip.timelineDuration) - 1);
    const drift::TimeUs source = clip.timelineToSourceUs(timelineUs);
    if (!m_edgeMap.isNull() && m_edgeClipId == clipId && m_edgeSourceUs == source)
        return true;
    scissorsReset();
    const QImage frame = clipFrameAtPlayhead(t, c, &m_edgeSourceUs);
    if (frame.isNull()) {
        m_app->setLastMessage(tr("This clip has no picture to follow edges on"), QStringLiteral("error"));
        return false;
    }
    m_edgeMap = drift::masking::EdgeMap(frame);
    m_edgeClipId = clipId;
    return !m_edgeMap.isNull();
}

void MaskingController::scissorsReset()
{
    m_edgeMap = drift::masking::EdgeMap();
    m_edgeClipId.clear();
    m_edgeSourceUs = -1;
}

QPointF MaskingController::scissorsSnap(double x, double y) const
{
    if (m_edgeMap.isNull())
        return QPointF(x, y);
    const QSize size = m_edgeMap.size();
    const QPoint snapped = m_edgeMap.snap(QPoint(qRound(x * size.width()), qRound(y * size.height())), 6);
    return QPointF(snapped.x() / double(size.width()), snapped.y() / double(size.height()));
}

QVariantList MaskingController::scissorsPath(double x0, double y0, double x1, double y1) const
{
    QVariantList result;
    if (m_edgeMap.isNull())
        return result;
    const QSize size = m_edgeMap.size();
    const QVector<QPoint> path = m_edgeMap.path(QPoint(qRound(x0 * size.width()), qRound(y0 * size.height())),
                                                QPoint(qRound(x1 * size.width()), qRound(y1 * size.height())));
    result.reserve(path.size());
    for (const QPoint &p : path) {
        result.append(QVariantMap{{QStringLiteral("x"), p.x() / double(size.width())},
                                  {QStringLiteral("y"), p.y() / double(size.height())}});
    }
    return result;
}

bool MaskingController::wandSelect(const QString &clipId, double x, double y, bool erase)
{
    int t = -1;
    int c = -1;
    if (!findBrushTarget(clipId, &t, &c))
        return false;
    const QImage frame = clipFrameAtPlayhead(t, c);
    if (frame.isNull()) {
        m_app->setLastMessage(tr("This clip has no picture to select from"), QStringLiteral("error"));
        return false;
    }
    const QImage selection = drift::masking::magicWandCover(
        frame, QPoint(qRound(x * frame.width()), qRound(y * frame.height())), m_wandTolerance, m_wandContiguous);
    if (selection.isNull())
        return false;
    applyCover(t, c, [&selection](const QSize &) { return selection; }, erase, tr("Magic wand"));
    return true;
}

QSize MaskingController::brushMatteSize(int trackIndex, int clipIndex) const
{
    const drift::Project &project = m_app->m_project;
    const drift::Clip &clip = project.tracks().at(trackIndex).clips.at(clipIndex);
    // The matte is stretched over the clip's frame, not its media, so its aspect has to be the
    // frame's or round dabs come out oval. Same resolution as PreviewController::maskEditorState.
    const drift::TimeUs relative = m_app->m_playheadUs - clip.timelineStart;
    const drift::ClipLayout layout =
        drift::clipLayoutAt(clip, relative, QSizeF(project.width(), project.height()));
    double frameW = std::abs(layout.frameW * layout.scaleX);
    double frameH = std::abs(layout.frameH * layout.scaleY);
    if (frameW <= 0.0 || frameH <= 0.0) {
        frameW = project.width();
        frameH = project.height();
    }

    constexpr int kMaxSide = 2048;
    const int width = std::max(1, static_cast<int>(std::lround(std::min<double>(kMaxSide, frameW))));
    const int height = std::max(1, static_cast<int>(std::lround(width * frameH / frameW)));
    return QSize(width, height);
}

QPair<int, int> MaskingController::selectedBrushMask(int trackIndex, int clipIndex) const
{
    const QPair<int, int> none(-1, -1);
    const int selTrack = m_app->m_selectedTrack;
    const int selClip = m_app->m_selectedClip;
    if (!m_app->isValidClipIndex(selTrack, selClip))
        return none;

    const drift::Project &project = m_app->m_project;
    const drift::Clip &adjustment = project.tracks().at(selTrack).clips.at(selClip);
    if (adjustment.type != drift::ClipType::Adjustment || adjustment.adjustmentKind != drift::AdjustmentKind::Mask)
        return none;
    const drift::Clip &target = project.tracks().at(trackIndex).clips.at(clipIndex);
    if (adjustment.linkedClipId.isEmpty() || adjustment.linkedClipId != target.id)
        return none;
    if (!adjustment.mask.isMedia() || !adjustment.mask.mediaPath.endsWith(QStringLiteral(".png")))
        return none;

    const QString mattes = QDir(drift::matteCacheDir()).absolutePath() + QLatin1Char('/');
    if (!QFileInfo(adjustment.mask.mediaPath).absoluteFilePath().startsWith(mattes))
        return none;
    return {selTrack, selClip};
}

QImage MaskingController::brushImage(int trackIndex, int clipIndex) const
{
    // Saves in flight mean the project's mask still points at an older file, so m_brushImage is the
    // only up-to-date copy. It is also the only copy before the first save creates the mask.
    if ((m_brushSavesInFlight > 0 || m_brushSaveFailed) && !m_brushImage.isNull()
        && m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).id == m_brushClipId)
        return m_brushImage;

    const QPair<int, int> brush = selectedBrushMask(trackIndex, clipIndex);

    QImage image;
    if (brush.first >= 0) {
        const QString &path = m_app->m_project.tracks().at(brush.first).clips.at(brush.second).mask.mediaPath;
        if (path == m_brushPendingPath && !m_brushImage.isNull())
            image = m_brushImage;
        else
            image = QImage(path).convertToFormat(QImage::Format_Grayscale8);
    }
    // An existing matte keeps its own size: rescaling it on every stroke resamples the paint
    // whenever the clip's frame size is keyframed.
    if (image.isNull()) {
        image = QImage(brushMatteSize(trackIndex, clipIndex), QImage::Format_Grayscale8);
        image.fill(0);
    }
    return image;
}

void MaskingController::commitBrushMatte(int trackIndex, int clipIndex, const QImage &image, const QString &undoText,
                                         quint64 strokeSeq)
{
    const QString path = QDir(drift::matteCacheDir())
                             .filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".png"));
    const QString clipId = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).id;
    m_brushImage = image;
    m_brushPendingPath = path;
    m_brushClipId = clipId;
    m_sessionBrushMattes.insert(QFileInfo(path).absoluteFilePath());
    setBrushSavesInFlight(m_brushSavesInFlight + 1);
    (void)QtConcurrent::run(&m_brushPool, [this, image, path, clipId, undoText, strokeSeq] {
        const bool ok = image.convertToFormat(QImage::Format_Grayscale8).save(path, "PNG");
        QMetaObject::invokeMethod(this, [this, ok, path, clipId, undoText, strokeSeq] {
            finishBrushSave(ok, path, clipId, undoText, strokeSeq);
        }, Qt::QueuedConnection);
    });
}

void MaskingController::setBrushSavesInFlight(int count)
{
    const bool wasSaving = m_brushSavesInFlight > 0;
    m_brushSavesInFlight = count;
    if (wasSaving != (count > 0))
        emit brushSavingChanged();
}

bool MaskingController::waitForBrushSaves(int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    m_brushPool.waitForDone(timeoutMs);
    // The pump below delivers the user's input too; an agent call that is waiting here must not
    // have that input's notifications filtered as its own.
    McpController *mcp = m_app->mcp();
    if (mcp)
        mcp->pauseAgentCalls();
    const auto resume = qScopeGuard([mcp] {
        if (mcp)
            mcp->resumeAgentCalls();
    });
    while (m_brushSavesInFlight > 0 && timer.elapsed() < timeoutMs)
        QCoreApplication::processEvents();
    return m_brushSavesInFlight == 0;
}

void MaskingController::finishBrushSave(bool ok, const QString &path, const QString &clipId, const QString &undoText,
                                        quint64 strokeSeq)
{
    setBrushSavesInFlight(m_brushSavesInFlight - 1);
    const auto applied = qScopeGuard([this, &clipId, strokeSeq] {
        for (int i = 0; strokeSeq != 0 && i < m_pendingStrokes.size(); ++i) {
            if (m_pendingStrokes.at(i).seq == strokeSeq) {
                m_pendingStrokes.removeAt(i);
                emit strokePreviewChanged();
                break;
            }
        }
        emit brushApplied(clipId);
    });
    if (path == m_brushPendingPath)
        m_brushSaveFailed = !ok;
    if (!ok) {
        qWarning() << "Could not save brush matte" << path;
        m_app->setLastMessage(tr("Could not save the brush mask. The next stroke will try again"),
                              QStringLiteral("error"));
        return;
    }

    // The clip's indices may have moved since the stroke was made.
    int trackIndex = -1;
    int clipIndex = -1;
    const QList<drift::Track> &tracks = m_app->m_project.tracks();
    for (int t = 0; t < tracks.size() && trackIndex < 0; ++t) {
        for (int c = 0; c < tracks.at(t).clips.size(); ++c) {
            if (tracks.at(t).clips.at(c).id == clipId) {
                trackIndex = t;
                clipIndex = c;
                break;
            }
        }
    }
    if (trackIndex < 0)
        return;

    const drift::Project before = m_app->m_project;
    const QPair<int, int> brush = selectedBrushMask(trackIndex, clipIndex);
    if (brush.first >= 0) {
        drift::Mask mask = m_app->m_project.tracks().at(brush.first).clips.at(brush.second).mask;
        mask.mediaPath = path;
        m_app->writeClipMask(brush.first, brush.second, mask);
        m_app->pushProjectEdit(before, undoText);
        m_app->finishEdit(tr("Mask painted"));
        return;
    }

    drift::Mask mask = drift::fullFrameMediaMask(path);
    mask.name = tr("Brush");
    const drift::ClipRef added = drift::addLinkedMask(m_app->m_project, trackIndex, clipIndex, mask);
    if (added.trackIndex < 0)
        return;
    const QString addedId = m_app->m_project.tracks().at(added.trackIndex).clips.at(added.clipIndex).id;

    m_app->pushProjectEdit(before, undoText);
    m_app->finishEdit(tr("Mask added"));
    m_app->selectClipById(addedId);
}

void MaskingController::setMaskProperty(int trackIndex, int clipIndex, const QString &key, const QVariant &value)
{
    if (!canEditMask(trackIndex, clipIndex, key))
        return;
    const drift::Project before = m_app->m_project;
    applyMaskProperty(trackIndex, clipIndex, key, value);
    m_app->pushProjectEdit(before, tr("Edit mask"));
    m_app->finishEdit(tr("Mask changed"));
}

void MaskingController::previewSetMaskProperty(int trackIndex, int clipIndex, const QString &key,
                                               const QVariant &value)
{
    if (!canEditMask(trackIndex, clipIndex, key))
        return;
    if (!m_app->previewDragActive())
        m_app->beginPreviewDrag(tr("Edit mask"));
    applyMaskProperty(trackIndex, clipIndex, key, value);
    // Not emitPreviewFrame: a preview write has to mark the drag dirty, or commitPreviewDrag
    // drops it and the drag leaves no undo step.
    m_app->emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("mask.") + key});
}

void MaskingController::removeMask(int trackIndex, int clipIndex)
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return;
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (clip.type != drift::ClipType::Adjustment)
        return;

    const drift::Project before = m_app->m_project;
    if (clip.adjustmentKind == drift::AdjustmentKind::VideoEffects) {
        drift::Mask cleared = clip.mask;
        cleared.shape = drift::MaskShape::None;
        m_app->writeClipMask(trackIndex, clipIndex, cleared);
        m_app->pushProjectEdit(before, tr("Delete mask"));
        m_app->finishEdit(tr("Mask removed"));
        return;
    }
    if (clip.adjustmentKind != drift::AdjustmentKind::Mask)
        return;

    // Removing shifts the clips after it, so the selection is carried by id. A mask removed while
    // selected hands the selection to the clip it was pinned to, which is what the panel is showing.
    const QString removedId = clip.id;
    const QString linkedId = clip.linkedClipId;
    QString keepId;
    if (m_app->isValidClipIndex(m_app->m_selectedTrack, m_app->m_selectedClip)) {
        const QString selectedId =
            m_app->m_project.tracks().at(m_app->m_selectedTrack).clips.at(m_app->m_selectedClip).id;
        keepId = selectedId == removedId ? linkedId : selectedId;
    }

    m_app->m_project.tracks()[trackIndex].clips.removeAt(clipIndex);
    m_app->pushProjectEdit(before, tr("Delete mask"));
    m_app->finishEdit(tr("Mask deleted"));
    if (keepId.isEmpty())
        m_app->clearSelection();
    else
        m_app->selectClipById(keepId);
}

void MaskingController::resetMask(int trackIndex, int clipIndex)
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return;
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (clip.type != drift::ClipType::Adjustment || clip.mask.shape == drift::MaskShape::None)
        return;

    const drift::Mask &old = clip.mask;
    drift::Mask reset;
    reset.shape = old.shape;
    reset.name = old.name;
    reset.cropShape = old.cropShape;
    // The source is not a "value" the inspector edits: keep the matte it points at, its frame fixes
    // and its timing. Raster masks get the full-frame rect from fullFrameMediaMask(); the 0.6
    // parametric default would crop the coverage map.
    if (old.isMedia()) {
        reset.mediaPath = old.mediaPath;
        reset.mediaFgrPath = old.mediaFgrPath;
        reset.mediaSrcOffsetUs = old.mediaSrcOffsetUs;
        reset.mediaLoop = old.mediaLoop;
        reset.mediaTimeBase = old.mediaTimeBase;
        reset.mediaPatches = old.mediaPatches;
        reset.w = 1.0;
        reset.h = 1.0;
    } else if (old.isSequence()) {
        reset.sequenceId = old.sequenceId;
        reset.w = 1.0;
        reset.h = 1.0;
    }

    const drift::Project before = m_app->m_project;
    m_app->writeClipMask(trackIndex, clipIndex, reset);
    // writeClipMask merges the old animation back when an incoming scalar happens to match the
    // current one, so clearing the tracks has to happen on the written mask itself.
    drift::Clip &holder = m_app->m_project.tracks()[trackIndex].clips[clipIndex];
    holder.mask.keyframes.clear();
    holder.mask.pathKeys.clear();
    m_app->pushProjectEdit(before, tr("Reset mask"));
    m_app->finishEdit(tr("Mask reset"));
}

void MaskingController::addPolygonMask(int trackIndex, int clipIndex, const QVariantList &points)
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex) || points.size() < 3)
        return;

    drift::Mask mask;
    mask.shape = drift::MaskShape::Freeform;
    mask.vertices = drift::appdetail::maskVerticesFromVariant(points);

    const drift::Project before = m_app->m_project;
    if (m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).type == drift::ClipType::Adjustment) {
        // Assigned directly: writeClipMask would carry the replaced mask's keyframes onto the new one.
        m_app->m_project.tracks()[trackIndex].clips[clipIndex].mask = mask;
        m_app->pushProjectEdit(before, tr("Draw polygon mask"));
        m_app->finishEdit(tr("Mask added"));
        return;
    }

    const drift::ClipRef added = drift::addLinkedMask(m_app->m_project, trackIndex, clipIndex, mask);
    if (added.trackIndex < 0)
        return;
    const QString addedId = m_app->m_project.tracks().at(added.trackIndex).clips.at(added.clipIndex).id;

    m_app->pushProjectEdit(before, tr("Draw polygon mask"));
    m_app->finishEdit(tr("Mask added"));
    m_app->selectClipById(addedId);
}

QVariantList MaskingController::maskPathKeyTimes(int trackIndex, int clipIndex) const
{
    QVariantList out;
    if (!isPolygonAdjustment(trackIndex, clipIndex))
        return out;
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    for (auto it = clip.mask.pathKeys.constBegin(); it != clip.mask.pathKeys.constEnd(); ++it)
        out.append(drift::usToSeconds(clip.timelineStart + it.key()));
    return out;
}

void MaskingController::setMaskPathAnimated(int trackIndex, int clipIndex, bool animated)
{
    if (!isPolygonAdjustment(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_app->m_project.tracks()[trackIndex].clips[clipIndex];
    const bool alreadyAnimated = !clip.mask.pathKeys.isEmpty();
    if (animated == alreadyAnimated)
        return;

    const drift::Project before = m_app->m_project;
    const drift::TimeUs maskUs = m_app->m_playheadUs - clip.timelineStart;
    if (animated) {
        clip.mask.pathKeys.insert(maskUs, clip.mask.vertices);
    } else {
        clip.mask.vertices = clip.mask.resolvedAt(maskUs).vertices;
        clip.mask.pathKeys.clear();
    }

    m_app->pushProjectEdit(before, animated ? tr("Animate mask shape") : tr("Stop animating mask shape"));
    m_app->finishEdit(animated ? tr("Mask shape animated") : tr("Mask shape static"));
}

void MaskingController::setMaskPathKey(int trackIndex, int clipIndex, double atSeconds, const QVariantList &points)
{
    const QVector<drift::ShapeVertex> vertices = drift::appdetail::maskVerticesFromVariant(points);
    if (vertices.size() < 3 || !isPolygonAdjustment(trackIndex, clipIndex))
        return;

    const drift::Project before = m_app->m_project;
    drift::Clip &clip = m_app->m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::TimeUs maskUs = drift::secondsToUs(atSeconds) - clip.timelineStart;
    writePathKey(clip.mask, maskUs, halfFrameUs(), vertices);

    m_app->pushProjectEdit(before, tr("Edit mask shape"));
    m_app->finishEdit(tr("Mask shape changed"));
}

void MaskingController::previewSetMaskPathKey(int trackIndex, int clipIndex, double atSeconds,
                                              const QVariantList &points)
{
    const QVector<drift::ShapeVertex> vertices = drift::appdetail::maskVerticesFromVariant(points);
    if (vertices.size() < 3 || !isPolygonAdjustment(trackIndex, clipIndex))
        return;

    if (!m_app->previewDragActive())
        m_app->beginPreviewDrag(tr("Edit mask shape"));
    drift::Clip &clip = m_app->m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::TimeUs maskUs = drift::secondsToUs(atSeconds) - clip.timelineStart;
    writePathKey(clip.mask, maskUs, halfFrameUs(), vertices);
    // Not emitPreviewFrame: see previewSetMaskProperty.
    m_app->emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("mask.pathKeys")});
}

void MaskingController::removeMaskPathKey(int trackIndex, int clipIndex, double atSeconds)
{
    if (!isPolygonAdjustment(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_app->m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::TimeUs halfFrame = halfFrameUs();
    const drift::TimeUs maskUs = drift::secondsToUs(atSeconds) - clip.timelineStart;
    const auto key = clip.mask.pathKeys.lowerBound(maskUs - halfFrame);
    if (key == clip.mask.pathKeys.end() || qAbs(key.key() - maskUs) > halfFrame)
        return;

    const drift::Project before = m_app->m_project;
    // Deleting the last key would otherwise snap the shape back to the stale static points.
    if (clip.mask.pathKeys.size() == 1)
        clip.mask.vertices = key.value();
    clip.mask.pathKeys.erase(key);

    m_app->pushProjectEdit(before, tr("Delete shape key"));
    m_app->finishEdit(tr("Mask shape key removed"));
}

void MaskingController::toggleMaskPathKeyAtPlayhead(const QString &clipId)
{
    const drift::Project &project = m_app->m_project;
    for (int t = 0; t < project.tracks().size(); ++t) {
        const auto &clips = project.tracks().at(t).clips;
        for (int c = 0; c < clips.size(); ++c) {
            if (clips.at(c).id != clipId)
                continue;
            if (!isPolygonAdjustment(t, c))
                return;
            const drift::Clip &clip = clips.at(c);
            const drift::TimeUs maskUs = m_app->m_playheadUs - clip.timelineStart;
            const drift::TimeUs half = halfFrameUs();
            const auto key = clip.mask.pathKeys.lowerBound(maskUs - half);
            if (key != clip.mask.pathKeys.end() && qAbs(key.key() - maskUs) <= half) {
                removeMaskPathKey(t, c, m_app->playheadSeconds());
                return;
            }
            setMaskPathKey(t, c, m_app->playheadSeconds(),
                           drift::appdetail::maskVerticesToVariant(clip.mask.resolvedAt(maskUs).vertices));
            return;
        }
    }
}

drift::TimeUs MaskingController::halfFrameUs() const
{
    return drift::frameDurationUs(m_app->m_projectFile->projectFps()) / 2;
}

bool MaskingController::isPolygonAdjustment(int trackIndex, int clipIndex) const
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return false;
    const drift::Clip &clip = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    return clip.type == drift::ClipType::Adjustment && clip.mask.shape == drift::MaskShape::Freeform;
}

QString MaskingController::maskLabel(const drift::Mask &mask) const
{
    if (!mask.name.isEmpty())
        return mask.name;
    switch (mask.shape) {
    case drift::MaskShape::Rectangle:
        return tr("Rectangle");
    case drift::MaskShape::Ellipse:
        return tr("Ellipse");
    case drift::MaskShape::Freeform:
        return tr("Polygon");
    case drift::MaskShape::Star:
        return tr("Star");
    case drift::MaskShape::Heart:
        return tr("Heart");
    case drift::MaskShape::Bars:
        return tr("Bars");
    case drift::MaskShape::Split:
        return tr("Split");
    case drift::MaskShape::Media:
        return tr("Matte");
    case drift::MaskShape::Sequence:
        return tr("Sequence matte");
    case drift::MaskShape::None:
        break;
    }
    return tr("Mask");
}

bool MaskingController::canEditMask(int trackIndex, int clipIndex, const QString &key) const
{
    return kMaskKeys.contains(key) && m_app->isValidClipIndex(trackIndex, clipIndex)
           && m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).type == drift::ClipType::Adjustment;
}

void MaskingController::applyMaskProperty(int trackIndex, int clipIndex, const QString &key, const QVariant &value)
{
    drift::Mask mask = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).mask;
    if (key == QLatin1String("name"))
        mask.name = value.toString();
    else if (key == QLatin1String("op"))
        mask.op = drift::maskOpFromString(value.toString());
    else if (key == QLatin1String("invert"))
        mask.invert = value.toBool();
    else if (key == QLatin1String("lockAspect"))
        mask.lockAspect = value.toBool();
    else if (key == QLatin1String("enabled"))
        mask.enabled = value.toBool();
    else if (key == QLatin1String("feather"))
        mask.feather = value.toDouble();
    else if (key == QLatin1String("roundness"))
        mask.roundness = value.toDouble();
    else
        mask.mediaChannel = drift::maskMediaChannelFromString(value.toString());
    m_app->writeClipMask(trackIndex, clipIndex, mask);
}

namespace {

constexpr double kMaxReframeZoom = 8.0;

// The largest window with `frame`'s shape that fits the source; zoom is measured against it, so a
// clip cropped to a 4:3 box still reads 1x at its widest 4:3 window.
QSizeF widestWindow(const QRectF &frame)
{
    const double ratio = frame.width() / frame.height();
    return ratio >= 1.0 ? QSizeF(1.0, 1.0 / ratio) : QSizeF(ratio, 1.0);
}

} // namespace

bool MaskingController::isFramedClip(int trackIndex, int clipIndex) const
{
    if (!m_app->isValidClipIndex(trackIndex, clipIndex))
        return false;
    const drift::ClipType type = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).type;
    return type == drift::ClipType::Video || type == drift::ClipType::Image;
}

QString MaskingController::clipShape(int trackIndex, int clipIndex) const
{
    if (!isFramedClip(trackIndex, clipIndex))
        return QStringLiteral("original");
    return drift::linkedClipShape(m_app->m_project, trackIndex, clipIndex);
}

void MaskingController::setClipShape(int trackIndex, int clipIndex, const QString &shape)
{
    if (!isFramedClip(trackIndex, clipIndex) || !drift::clipShapeIds().contains(shape)
        || shape == clipShape(trackIndex, clipIndex))
        return;

    const QString hostId = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).id;
    const drift::Project before = m_app->m_project;
    drift::setLinkedClipShape(m_app->m_project, trackIndex, clipIndex, shape);
    m_app->pushProjectEdit(before, tr("Set clip shape"));
    m_app->finishEdit(tr("Shape changed"));
    m_app->selectClipById(hostId);
}

QVariantMap MaskingController::reframe(int trackIndex, int clipIndex) const
{
    QVariantMap out{{QStringLiteral("zoom"), 1.0}, {QStringLiteral("x"), 0.5}, {QStringLiteral("y"), 0.5}};
    if (!isFramedClip(trackIndex, clipIndex))
        return out;
    const QRectF frame = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).sourceFrame;
    const QSizeF widest = widestWindow(frame);
    const double freeX = 1.0 - frame.width();
    const double freeY = 1.0 - frame.height();
    out[QStringLiteral("zoom")] = std::clamp(widest.width() / frame.width(), 1.0, kMaxReframeZoom);
    out[QStringLiteral("x")] = freeX > 1e-6 ? 1.0 - frame.x() / freeX : 0.5;
    out[QStringLiteral("y")] = freeY > 1e-6 ? 1.0 - frame.y() / freeY : 0.5;
    return out;
}

bool MaskingController::writeReframe(int trackIndex, int clipIndex, double zoom, double x, double y)
{
    if (!isFramedClip(trackIndex, clipIndex) || !std::isfinite(zoom))
        return false;
    drift::Clip &clip = m_app->m_project.tracks()[trackIndex].clips[clipIndex];
    const QRectF old = clip.sourceFrame;
    const QSizeF widest = widestWindow(old);
    zoom = std::clamp(zoom, 1.0, kMaxReframeZoom);
    const double w = widest.width() / zoom;
    const double h = widest.height() / zoom;

    double left = old.center().x() - w / 2.0;
    double top = old.center().y() - h / 2.0;
    if (std::isfinite(x))
        left = (1.0 - std::clamp(x, 0.0, 1.0)) * (1.0 - w);
    if (std::isfinite(y))
        top = (1.0 - std::clamp(y, 0.0, 1.0)) * (1.0 - h);

    const QRectF frame = drift::normalizedSourceFrame(left, top, w, h);
    if (frame == old)
        return false;
    clip.sourceFrame = frame;
    return true;
}

void MaskingController::previewReframe(int trackIndex, int clipIndex, double zoom, double x, double y)
{
    if (!isFramedClip(trackIndex, clipIndex))
        return;
    if (!m_app->previewDragActive())
        m_app->beginPreviewDrag(tr("Reframe clip"));
    if (writeReframe(trackIndex, clipIndex, zoom, x, y))
        m_app->emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("sourceFrame")});
}

void MaskingController::setReframe(int trackIndex, int clipIndex, double zoom, double x, double y)
{
    if (!isFramedClip(trackIndex, clipIndex))
        return;
    const drift::Project before = m_app->m_project;
    if (!writeReframe(trackIndex, clipIndex, zoom, x, y))
        return;
    m_app->pushProjectEdit(before, tr("Reframe clip"));
    m_app->finishEdit(tr("Reframed"));
}

void MaskingController::nudgeReframe(int trackIndex, int clipIndex, double dx, double dy)
{
    if (!isFramedClip(trackIndex, clipIndex))
        return;
    const QRectF frame = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).sourceFrame;
    const QVariantMap state = reframe(trackIndex, clipIndex);
    const double freeX = 1.0 - frame.width();
    const double freeY = 1.0 - frame.height();
    const double x = freeX > 1e-6 ? state.value(QStringLiteral("x")).toDouble() + dx * frame.width() / freeX : 0.5;
    const double y = freeY > 1e-6 ? state.value(QStringLiteral("y")).toDouble() + dy * frame.height() / freeY : 0.5;
    setReframe(trackIndex, clipIndex, state.value(QStringLiteral("zoom")).toDouble(), x, y);
}

void MaskingController::centerReframe(int trackIndex, int clipIndex)
{
    setReframe(trackIndex, clipIndex, reframe(trackIndex, clipIndex).value(QStringLiteral("zoom")).toDouble(), 0.5, 0.5);
}

void MaskingController::showWholeVideo(int trackIndex, int clipIndex)
{
    if (!isFramedClip(trackIndex, clipIndex)
        || m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).sourceFrame == QRectF(0, 0, 1, 1))
        return;

    const QString hostId = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).id;
    const QString shape = clipShape(trackIndex, clipIndex);
    const drift::Project before = m_app->m_project;
    const double turn = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex).sourceFrameAngle;
    m_app->writeClipSourceFrame(trackIndex, clipIndex, QRectF(0, 0, 1, 1), turn);
    if (shape != QLatin1String("original"))
        drift::setLinkedClipShape(m_app->m_project, trackIndex, clipIndex, shape);
    m_app->pushProjectEdit(before, tr("Show whole video"));
    m_app->finishEdit(tr("Showing whole video"));
    m_app->selectClipById(hostId);
}

#include "moc_MaskingController.cpp"
