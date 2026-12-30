#include "app/editor/appcontroller/AppControllerInternal.h"
#include "core/storage/StorageManager.h"
#include "core/text/CaptionEmphasis.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "app/editor/sessions/MaskingController.h"
#include "app/mcp/McpController.h"
#include "app/editor/PreferencesController.h"

#include "engine/packages/assets/EmojiCatalog.h"
// Engine-internal by its own header comment, and included here only for releaseCaches(): the GPU
// caches have no other owner outside src/engine to ask. A one-line forwarder on GpuCompositor
// would restore the boundary.
#include "engine/ml/vision/detection/ObjectDetector.h"
#include "engine/packages/assets/StickerCatalog.h"
#include "engine/packages/assets/StickerPackImport.h"
#include "engine/platform/AndroidUri.h"

#include "engine/render2d/shapes/UserShapeStore.h"
#include "engine/render3d/scene/SceneCamera3d.h"
#include <QTemporaryFile>

#include <algorithm>
#include <cmath>
#include <limits>


using namespace drift::appdetail;
using drift::mcpdetail::findClipById;
using drift::mcpdetail::runBeatAnalysis;
using namespace drift::appcontroller_detail;

namespace {


drift::ShapeStyle shapeStyleForKind(const QString &shapeId)
{
    if (const drift::ShapeCatalogEntry *entry = drift::shapeCatalogEntry(shapeId))
        return entry->style;

    drift::ShapeStyle style;
    style.kind = drift::shapeKindFromString(shapeId);
    return style;
}
} // namespace

// --- scene detection --------------------------------------------------------

bool AppController::objectDetectionAvailable() const
{
    return drift::ObjectDetector::modelPresent();
}

void AppController::finalizeGeneratedSubtitles(drift::TimeUs timelineStart,
                                               drift::TimeUs timelineDuration,
                                               const QList<drift::SubtitleCue> &cues)
{
    const drift::Project before = m_project;
    const int trackIndex = drift::ensureTrackForClipType(m_project, drift::ClipType::Subtitle, true);
    qWarning() << "[subtitles] finalize: trackIndex" << trackIndex << "cues" << cues.size()
               << "start" << timelineStart << "dur" << timelineDuration;
    if (trackIndex < 0)
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    drift::Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.type = drift::ClipType::Subtitle;
    clip.timelineStart = timelineStart;
    clip.timelineDuration = timelineDuration;
    clip.srcIn = 0;
    clip.srcOut = timelineDuration;
    if (const std::optional<drift::TextStyle> preset = drift::textStyleForPresetId(QStringLiteral("subtitle")))
        clip.textStyle = *preset;
    applyDefaultVisualLayout(clip, m_project.width(), m_project.height());
    clip.subtitleCues = cues;
    if (m_generateEmphasis || m_generateEmoji) {
        drift::applyCaptionEmphasis(clip.subtitleCues, clip.textStyle, -1, -1, m_generateEmoji, m_generateEmphasis);
        clip.textStyle.caption.autoEmphasis = m_generateEmphasis;
        if (m_generateEmoji && clip.textStyle.caption.emoji == drift::CaptionEmoji::Off)
            clip.textStyle.caption.emoji = drift::CaptionEmoji::Above;
        m_generateEmphasis = m_generateEmoji = false;
    }
    clip.name = drift::subtitleClipName(cues);

    track.clips.append(clip);
    const int newClipIndex = track.clips.size() - 1;
    pushProjectEdit(before, tr("Subtitles generated"));
    finishEdit(tr("Subtitles generated"));
    selectClip(trackIndex, newClipIndex);
    setLastMessage(tr("Subtitles generated"), QStringLiteral("success"));
    emit subtitleGenerationFinished(true, QStringLiteral("Subtitles generated"));
}


QList<drift::StickerView> AppController::builtinStickers() const
{
    QList<drift::StickerView> out;
    for (const StickerEntry &entry : ::stickers())
        out.append(drift::StickerView{entry.id, entry.label, entry.category, entry.path});
    return out;
}

QList<drift::StickerCategoryView> AppController::builtinStickerCategories() const
{
    QList<drift::StickerCategoryView> out;
    for (const StickerCategory &category : ::stickerCategories())
        out.append(drift::StickerCategoryView{category.id, category.label, category.packId, category.custom});
    return out;
}

QList<drift::StickerPackView> AppController::customStickerPacks() const
{
    QList<drift::StickerPackView> out;
    for (const StickerPack &pack : ::stickerPacks()) {
        if (!pack.custom)
            continue;
        out.append(drift::StickerPackView{pack.id, pack.name, int(pack.stickers.size())});
    }
    return out;
}

drift::StickerPackImportView AppController::importStickerPack(const QUrl &url)
{
    QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
#ifdef Q_OS_ANDROID
    // The zip reader seeks around the archive, so a SAF document is copied to a real file first.
    QTemporaryFile copy(QDir::temp().filePath(QStringLiteral("drift-stickers-XXXXXX.zip")));
    if (AndroidUri::isContentUri(url)) {
        std::unique_ptr<QFile> src = AndroidUri::openForRead(url);
        if (!src || !copy.open()) {
            setLastMessage(tr("Could not read the selected file"), QStringLiteral("error"));
            return {};
        }
        for (;;) {
            const QByteArray chunk = src->read(1 << 20);
            if (chunk.isEmpty())
                break;
            if (copy.write(chunk) != chunk.size()) {
                setLastMessage(tr("Could not read the selected file"), QStringLiteral("error"));
                return {};
            }
        }
        copy.close();
        path = copy.fileName();
    }
#endif
    if (path.isEmpty())
        return {};

    const StickerPackImportResult result = QFileInfo(path).isDir()
        ? importStickerPackFromDirectory(path, drift::storage::dir(drift::storage::Location::Stickers))
        : importStickerPackFromZip(path, drift::storage::dir(drift::storage::Location::Stickers));
    if (!result.error.isEmpty()) {
        setLastMessage(result.error, QStringLiteral("error"));
        return {};
    }

    reloadStickerCatalog();
    emit stickersChanged();
    setLastMessage(tr("Imported “%1” (%n sticker(s))", "", result.count).arg(result.name),
                   QStringLiteral("success"));
    return drift::StickerPackImportView{result.packId, result.count};
}

bool AppController::removeStickerPack(const QString &packId)
{
    if (const auto removed = removeUserStickerPack(packId, drift::storage::dir(drift::storage::Location::Stickers)); !removed) {
        setLastMessage(removed.error(), QStringLiteral("error"));
        return false;
    }
    reloadStickerCatalog();
    emit stickersChanged();
    setLastMessage(tr("Sticker pack removed"), QStringLiteral("success"));
    emitPreviewFrame();
    return true;
}

QList<drift::ShapeView> AppController::builtinShapes() const
{
    QList<drift::ShapeView> out;
    for (const drift::ShapeCatalogEntry &entry : drift::shapeCatalog()) {
        // Several ids share a kind, so the inspector matches a clip's stored kind on this.
        out.append(drift::ShapeView{entry.id, entry.label, entry.category,
                                    drift::shapeKindToString(entry.style.kind), entry.aspect, false, {}});
    }
    for (const drift::UserShape &shape : drift::UserShapeStore::instance().all()) {
        // image://shape/<thumbnail> is what a card loads; the revision keeps a deleted and
        // re-saved shape of the same name from showing its predecessor's cached card.
        out.append(drift::ShapeView{shape.id, shape.name, QStringLiteral("mine"),
                                    drift::shapeKindToString(drift::ShapeKind::Path), shape.aspect,
                                    true, QStringLiteral("%1?r=%2").arg(shape.id).arg(shape.revision)});
    }
    return out;
}

QList<drift::ShapeCategoryView> AppController::builtinShapeCategories() const
{
    QList<drift::ShapeCategoryView> out;
    for (const drift::ShapeCategory &category : drift::shapeCategories())
        out.append(drift::ShapeCategoryView{category.id, category.label});
    // Always listed, even when empty: the Shapes tab shows its own empty state for it.
    out.append(drift::ShapeCategoryView{QStringLiteral("mine"), tr("My shapes")});
    return out;
}

void AppController::addShapeClip(const QString &shapeKind, double atSeconds)
{
    addShapeClipAt(shapeKind, -1, atSeconds);
}

void AppController::addShapeClipAt(const QString &shapeId, int trackIndex, double atSeconds)
{
    if (drift::UserShapeStore::isUserId(shapeId)) {
        const std::optional<drift::UserShape> shape = drift::UserShapeStore::instance().find(shapeId);
        if (!shape)
            return;
        placeShapeClip(drift::pathShapeStyle(shape->contours, shape->fillRule), shape->name, shape->aspect, {}, trackIndex,
                       atSeconds, tr("Shape added"));
        return;
    }
    const drift::ShapeCatalogEntry *entry = drift::shapeCatalogEntry(shapeId);
    const drift::ShapeStyle style = entry ? entry->style : shapeStyleForKind(shapeId);
    placeShapeClip(style, entry ? entry->label : drift::shapeKindToString(style.kind), entry ? entry->aspect : 1.6, {},
                   trackIndex, atSeconds, tr("Shape added"));
}

drift::ClipRef AppController::placeShapeClip(const drift::ShapeStyle &style, const QString &name, double aspect,
                                             const QRectF &canvasBox, int trackIndex, double atSeconds,
                                             const QString &undoText)
{
    const drift::Project before = m_project;

    const drift::TimeUs wantStart = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    int target = trackIndex;
    if (target < 0 || target >= m_project.tracks().size()
        || !m_project.tracks().at(target).allowsClipType(drift::ClipType::Shape)) {
        target = drift::ensureFreeTrackForClipType(m_project, drift::ClipType::Shape, wantStart,
                                                   drift::imageClipDurationUs(), true);
    }
    if (target < 0)
        return {-1, -1};

    drift::Track &track = m_project.tracks()[target];
    const drift::TimeUs start = drift::resolveClipStart(m_project, track, -1, wantStart,
                                                        drift::imageClipDurationUs(), m_snapEnabled, m_playheadUs);

    drift::Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.type = drift::ClipType::Shape;
    clip.name = name;
    clip.shapeStyle = style;
    clip.timelineStart = start;
    clip.timelineDuration = drift::imageClipDurationUs();
    clip.srcIn = 0;
    clip.srcOut = drift::imageClipDurationUs();
    if (canvasBox.isValid())
        setClipFrameBox(clip, canvasBox.x(), canvasBox.y(), canvasBox.width(), canvasBox.height());
    else
        applyDefaultVisualLayout(clip, m_project.width(), m_project.height(), aspect);

    track.clips.append(clip);
    const int newClipIndex = track.clips.size() - 1;
    pushProjectEdit(before, undoText);
    finishEdit(undoText);
    selectClip(target, newClipIndex);
    return {target, newClipIndex};
}

int AppController::ensureAdjustmentLaneFor(int parentTrackIndex, drift::AdjustmentKind kind,
                                           drift::TimeUs startUs, drift::TimeUs durationUs)
{
    return drift::ensureAdjustmentLane(m_project, parentTrackIndex, kind, startUs, durationUs);
}

drift::ClipRef AppController::createLinkedAdjustment(int trackIndex, int clipIndex,
                                                     drift::AdjustmentKind kind)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return {};
    if (clipIndex < 0 || clipIndex >= m_project.tracks().at(trackIndex).clips.size())
        return {};

    // Copied, not referenced: ensureAdjustmentLaneFor may insert a track and invalidate it.
    const drift::Clip source = m_project.tracks().at(trackIndex).clips.at(clipIndex);

    drift::Clip adjustment;
    adjustment.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    adjustment.type = drift::ClipType::Adjustment;
    adjustment.adjustmentKind = kind;
    adjustment.linkedClipId = source.id;
    adjustment.timelineStart = source.timelineStart;
    adjustment.timelineDuration = source.timelineDuration;
    adjustment.srcIn = 0;
    adjustment.srcOut = source.timelineDuration;

    const int laneIndex = ensureAdjustmentLaneFor(trackIndex, kind, adjustment.timelineStart,
                                                  adjustment.timelineDuration);
    if (laneIndex < 0)
        return {};

    drift::Track &lane = m_project.tracks()[laneIndex];
    lane.clips.append(adjustment);
    return {laneIndex, static_cast<int>(lane.clips.size()) - 1};
}

drift::ClipRef AppController::sourceClipRef(int trackIndex, int clipIndex) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return {};
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return {};

    const drift::Clip &clip = track.clips.at(clipIndex);
    if (clip.type != drift::ClipType::Adjustment || clip.linkedClipId.isEmpty())
        return {trackIndex, clipIndex};

    int foundTrack = -1;
    int foundClip = -1;
    if (findClipById(m_project, clip.linkedClipId, &foundTrack, &foundClip))
        return {foundTrack, foundClip};
    // A link whose clip is gone; syncLinkedAdjustments clears these, so this is a transient.
    return {};
}

drift::ClipRef AppController::effectHostRef(int trackIndex, int clipIndex,
                                            drift::AdjustmentKind kind, bool create)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return {};
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return {};

    const drift::Clip &clip = track.clips.at(clipIndex);
    if (clip.type == drift::ClipType::Adjustment) {
        // An adjustment hosts its own stack, but only the one it is for — an audio stack must not
        // land on a video adjustment.
        return clip.adjustmentKind == kind ? drift::ClipRef{trackIndex, clipIndex} : drift::ClipRef{};
    }

    const QString clipId = clip.id;
    for (const int laneIndex : drift::adjustmentLaneIndexes(m_project, trackIndex)) {
        const drift::Track &lane = m_project.tracks().at(laneIndex);
        for (int c = 0; c < lane.clips.size(); ++c) {
            const drift::Clip &adjustment = lane.clips.at(c);
            if (adjustment.adjustmentKind == kind && adjustment.linkedClipId == clipId)
                return {laneIndex, c};
        }
    }

    if (!create)
        return {};
    return createLinkedAdjustment(trackIndex, clipIndex, kind);
}

const drift::Clip *AppController::effectHostClip(int trackIndex, int clipIndex,
                                                 drift::AdjustmentKind kind) const
{
    const drift::ClipRef ref =
        const_cast<AppController *>(this)->effectHostRef(trackIndex, clipIndex, kind,
                                                         /*create=*/false);
    if (ref.trackIndex < 0)
        return nullptr;
    return &m_project.tracks().at(ref.trackIndex).clips.at(ref.clipIndex);
}

bool AppController::redirectToEffectHost(int *trackIndex, int *clipIndex,
                                         drift::AdjustmentKind kind, bool create)
{
    if (!trackIndex || !clipIndex)
        return false;
    const drift::ClipRef ref = effectHostRef(*trackIndex, *clipIndex, kind, create);
    if (ref.trackIndex < 0)
        return false;
    *trackIndex = ref.trackIndex;
    *clipIndex = ref.clipIndex;
    return true;
}

void AppController::redirectToKeyframeHost(int *trackIndex, int *clipIndex,
                                           const QString &prop) const
{
    if (!trackIndex || !clipIndex)
        return;
    // Three kinds of payload live on an adjustment rather than on the clip the user selected: a
    // video effect's params, an audio effect's params, and a mask's scalars.
    const bool isEffect = prop.startsWith(QLatin1String("fx."));
    const bool isAudioEffect = prop.startsWith(QLatin1String("afx."));
    const bool isMask = prop.startsWith(QLatin1String("mask."));
    if (!isEffect && !isAudioEffect && !isMask)
        return;
    const drift::ClipRef ref =
        const_cast<AppController *>(this)->effectHostRef(*trackIndex, *clipIndex,
                                                         isMask           ? drift::AdjustmentKind::Mask
                                                         : isAudioEffect ? drift::AdjustmentKind::AudioEffects
                                                                          : drift::AdjustmentKind::VideoEffects,
                                                         /*create=*/false);
    if (ref.trackIndex < 0)
        return;
    *trackIndex = ref.trackIndex;
    *clipIndex = ref.clipIndex;
}

void AppController::syncLinkedAdjustments(drift::Project &project) const
{
    // One pass over every clip to build the span table, then one over the adjustments. Scanning
    // per adjustment instead would be quadratic on a timeline with many effects.
    QHash<QString, QPair<drift::TimeUs, drift::TimeUs>> spans;
    for (const drift::Track &track : project.tracks()) {
        if (track.isAdjustment())
            continue;
        for (const drift::Clip &clip : track.clips)
            spans.insert(clip.id, {clip.timelineStart, clip.timelineDuration});
    }

    for (drift::Track &track : project.tracks()) {
        if (!track.isAdjustment())
            continue;
        for (drift::Clip &adjustment : track.clips) {
            if (adjustment.linkedClipId.isEmpty()
                || adjustment.adjustmentKind == drift::AdjustmentKind::Transform)
                continue;
            const auto it = spans.constFind(adjustment.linkedClipId);
            if (it == spans.constEnd()) {
                // The clip it was pinned to is gone. Unlink rather than delete: the effects are
                // the user's work, and a stranded adjustment is visible and recoverable.
                adjustment.linkedClipId.clear();
                continue;
            }
            adjustment.timelineStart = it->first;
            adjustment.timelineDuration = it->second;
            adjustment.srcIn = 0;
            adjustment.srcOut = it->second;
        }
    }
}

void AppController::normalizeProjectStructure(const drift::Project *before)
{
    m_project.ensureTrackIds();
    const QList<QPair<QString, int>> selection = captureSelectionByTrackId();
    const QString transitionTrackId = trackIdAt(m_selectedTransitionTrack);
    // Belt and braces for anything that hands the editor a project built the old way — an
    // importer, a tool, a test. Both passes are cheap no-ops once the shape is right.
    drift::liftAdjustmentClipsToOwnTracks(m_project);
    drift::hoistClipEffectsToAdjustmentLanes(m_project);
    normalizeAdjustmentLanes(m_project);
    drift::normalizeTransformLayers(m_project.tracks(), before ? &before->tracks() : nullptr);
    drift::normalizeCameraLayers(m_project.tracks());
    drift::normalizeLightLayers(m_project.tracks());
    m_project.ensureTrackIds();
    clampStoredTransitionDurations(m_project);
    restoreSelectionByTrackId(selection);
    if (m_selectedTransitionTrack >= 0)
        m_selectedTransitionTrack = m_project.trackIndexById(transitionTrackId);
}

// Projects saved before overlap stopped minting crossfades can carry a transition whose stored
// duration is far longer than the clips it joins — one in the wild spanned 23 seconds across a cut.
// The window is clamped at render time now, but the stored number is what inspect reports and what
// the transition bar draws, so bring it back inside the clips on the way in.
void AppController::clampStoredTransitionDurations(drift::Project &project) const
{
    for (drift::Track &track : project.tracks()) {
        for (drift::Transition &transition : track.transitions) {
            if (transition.durationUs <= 0)
                continue;
            const drift::Clip *fromClip = drift::clipById(track, transition.fromClipId);
            const drift::Clip *toClip = drift::clipById(track, transition.toClipId);
            if (!fromClip || !toClip)
                continue;
            const drift::TimeUs longest =
                qMin(fromClip->timelineDuration, toClip->timelineDuration);
            if (longest > 0 && transition.durationUs > longest)
                transition.durationUs = longest;
        }
    }
}

void AppController::normalizeAdjustmentLanes(drift::Project &project) const
{
    bool hasLane = false;
    for (const drift::Track &track : project.tracks()) {
        if (track.type == drift::TrackType::Adjustment
            && track.adjustmentScope == drift::AdjustmentScope::ParentTrack) {
            hasLane = true;
            break;
        }
    }
    if (!hasLane)
        return;

    project.ensureTrackIds();

    // A lane whose parent became an adjustment track would have two scopes at once; demote it to
    // standalone rather than leave it ambiguous.
    for (drift::Track &track : project.tracks()) {
        if (!track.isAdjustmentLane())
            continue;
        const int parentIndex = project.trackIndexById(track.parentTrackId);
        if (parentIndex < 0 || project.tracks().at(parentIndex).isAdjustment()) {
            track.parentTrackId.clear();
            track.adjustmentScope = drift::AdjustmentScope::AllBelow;
        }
    }

    // A lane exists to hold effects; once its last clip is gone it is only clutter. Lanes are
    // empty only transiently while being created, and no normalize runs inside that window.
    for (int i = project.tracks().size() - 1; i >= 0; --i) {
        if (project.tracks().at(i).isAdjustmentLane() && project.tracks().at(i).clips.isEmpty())
            project.tracks().removeAt(i);
    }

    // Re-gather each parent's lanes directly below it. Lanes keep their relative order, so the
    // sequence their effects apply in survives a track move — and moving a track carries its
    // lanes along, which is what makes reordering behave.
    QList<drift::Track> ordered;
    ordered.reserve(project.tracks().size());
    QSet<QString> placed;
    for (const drift::Track &track : project.tracks()) {
        if (track.isAdjustmentLane())
            continue;
        ordered.append(track);
        placed.insert(track.id);
        for (const drift::Track &lane : project.tracks()) {
            if (lane.isAdjustmentLane() && lane.parentTrackId == track.id
                && !placed.contains(lane.id)) {
                ordered.append(lane);
                placed.insert(lane.id);
            }
        }
    }
    // Anything left is a lane whose parent vanished mid-pass; keep it rather than drop it.
    for (const drift::Track &track : project.tracks()) {
        if (!placed.contains(track.id))
            ordered.append(track);
    }
    project.tracks() = ordered;
}

QString AppController::trackIdAt(int trackIndex) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return {};
    return m_project.tracks().at(trackIndex).id;
}

QList<QPair<QString, int>> AppController::captureSelectionByTrackId() const
{
    QList<QPair<QString, int>> captured;
    captured.reserve(m_selection.size());
    m_capturedPrimaryClipId = isValidClipIndex(m_selectedTrack, m_selectedClip)
        ? m_project.tracks().at(m_selectedTrack).clips.at(m_selectedClip).id
        : QString();
    for (const QPair<int, int> &pair : m_selection) {
        const QString id = trackIdAt(pair.first);
        if (!id.isEmpty())
            captured.append({id, pair.second});
    }
    return captured;
}

void AppController::restoreSelectionByTrackId(const QList<QPair<QString, int>> &captured)
{
    m_selection.clear();
    for (const QPair<QString, int> &pair : captured) {
        const int trackIndex = m_project.trackIndexById(pair.first);
        if (trackIndex < 0)
            continue;
        if (pair.second < 0 || pair.second >= m_project.tracks().at(trackIndex).clips.size())
            continue;
        m_selection.append(qMakePair(trackIndex, pair.second));
    }
    if (m_selection.isEmpty()) {
        m_selectedTrack = -1;
        m_selectedClip = -1;
    } else {
        // The primary is not necessarily the last entry: a linked pair is [video, audio], and
        // falling back to the last would hand the inspector to the audio after every edit.
        const QPair<int, int> *primary = &m_selection.constLast();
        for (const QPair<int, int> &pair : std::as_const(m_selection)) {
            if (m_project.tracks().at(pair.first).clips.at(pair.second).id == m_capturedPrimaryClipId) {
                primary = &pair;
                break;
            }
        }
        m_selectedTrack = primary->first;
        m_selectedClip = primary->second;
    }
    m_capturedPrimaryClipId.clear();
}

void AppController::addAdjustmentClip(double atSeconds, double durationSeconds)
{
    addAdjustmentClipAt(-1, atSeconds, durationSeconds);
}

void AppController::addAdjustmentClipAt(int trackIndex, double atSeconds, double durationSeconds)
{
    addAdjustmentClipWithEffect(QString(), trackIndex, atSeconds, durationSeconds);
}

drift::Clip AppController::buildAdjustmentClip(const QString &effectId, drift::TimeUs start, drift::TimeUs durUs) const
{
    drift::Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.type = drift::ClipType::Adjustment;
    clip.name = tr("Adjustment Layer");
    clip.timelineStart = start;
    clip.timelineDuration = durUs;
    clip.srcIn = 0;
    clip.srcOut = durUs;

    if (!effectId.isEmpty()) {
        if (const EffectPresetEntry *def = effectDefForId(effectId)) {
            drift::Effect effect;
            effect.name = def->filterName;
            effect.catalogId = def->meta.id;
            for (auto it = def->fixedParams.constBegin(); it != def->fixedParams.constEnd(); ++it)
                effect.parameters.insert(it.key(), it.value());
            for (const drift::EffectParamSpec &p : def->meta.parameters)
                p.insertDefault(effect.parameters);
            clip.effects.append(effect);
            clip.name = tr("Adjustment (%1)").arg(def->filterName);
        }
    }
    return clip;
}

void AppController::addAdjustmentClipWithEffect(const QString &effectId, int trackIndex, double atSeconds, double durationSeconds)
{
    if (const auto fits = effectId.isEmpty() ? Expected<>() : effectFitsTrack(-1, effectId); !fits) {
        setLastMessage(fits.error(), QStringLiteral("warning"));
        return;
    }
    const drift::Project before = m_project;

    int target = trackIndex;
    const drift::TimeUs durUs = durationSeconds > 0.0
        ? drift::secondsToUs(durationSeconds)
        : drift::imageClipDurationUs();
    const drift::TimeUs startSeconds = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);

    // A free-standing adjustment goes on a standalone adjustment track — never into a nested
    // lane, which is scoped to somebody else's track and would silently change what it applies to.
    const auto usableTarget = [this](int index) {
        if (index < 0 || index >= m_project.tracks().size())
            return false;
        const drift::Track &t = m_project.tracks().at(index);
        return t.isAdjustment() && !t.isAdjustmentLane() && !t.isTransformLayer() && !t.isCameraLayer()
               && !t.isLightLayer();
    };

    if (!usableTarget(target)) {
        int candidateTrack = -1;
        for (int i = 0; i < m_project.tracks().size(); ++i) {
            if (!usableTarget(i) || m_project.tracks().at(i).locked)
                continue;
            const drift::Track &t = m_project.tracks().at(i);
            bool hasOverlap = false;
            for (const drift::Clip &c : t.clips) {
                if (startSeconds < c.timelineEnd() && startSeconds + durUs > c.timelineStart) {
                    hasOverlap = true;
                    break;
                }
            }
            if (!hasOverlap) {
                candidateTrack = i;
                break;
            }
        }
        if (candidateTrack >= 0) {
            target = candidateTrack;
        } else {
            target = drift::insertTrackAtTopForClipType(m_project, drift::ClipType::Adjustment);
        }
    }
    if (target < 0)
        return;

    drift::Track &track = m_project.tracks()[target];
    const drift::TimeUs start = drift::resolveClipStart(m_project, track, -1, startSeconds,
                                                        durUs, m_snapEnabled, m_playheadUs);

    track.clips.append(buildAdjustmentClip(effectId, start, durUs));
    const int newClipIndex = track.clips.size() - 1;
    pushProjectEdit(before, tr("Add adjustment layer"));
    finishEdit(tr("Adjustment layer added"));
    selectClip(target, newClipIndex);
}
namespace {


drift::AdjustmentKind adjustmentKindFromArg(const QString &kind)
{
    return drift::adjustmentKindFromString(kind.trimmed());
}

} // namespace

void AppController::addAdjustmentTrack(const QString &kind)
{
    if (kind.trimmed() == QLatin1String("transform")) {
        addTransformTrack();
        return;
    }
    const drift::Project before = m_project;

    drift::Track track;
    track.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    track.type = drift::TrackType::Adjustment;
    track.adjustmentScope = drift::AdjustmentScope::AllBelow;
    m_project.tracks().prepend(track);

    // Every stored index just moved down one.
    const QList<QPair<QString, int>> selection = captureSelectionByTrackId();
    restoreSelectionByTrackId(selection);
    if (m_selectedTransitionTrack >= 0)
        ++m_selectedTransitionTrack;

    // An audio adjustment track has nothing to show until it holds a clip, and nothing else
    // offers to make one, so it arrives with one at the playhead.
    QString newClipId;
    if (adjustmentKindFromArg(kind) == drift::AdjustmentKind::AudioEffects) {
        drift::Clip clip;
        clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        clip.type = drift::ClipType::Adjustment;
        clip.adjustmentKind = drift::AdjustmentKind::AudioEffects;
        clip.name = tr("Audio adjustment");
        clip.timelineStart = m_playheadUs;
        clip.timelineDuration = drift::imageClipDurationUs();
        clip.srcOut = clip.timelineDuration;
        m_project.tracks()[0].clips.append(clip);
        newClipId = clip.id;
    }
    pushProjectEdit(before, tr("Add adjustment track"));
    finishEdit(tr("Adjustment track added"));
    int trackIndex = -1;
    int clipIndex = -1;
    if (!newClipId.isEmpty() && findClipById(m_project, newClipId, &trackIndex, &clipIndex))
        selectClip(trackIndex, clipIndex);
}

void AppController::moveAdjustmentToLane(int fromTrack, int fromClip, int parentTrackIndex,
                                         double atSeconds)
{
    if (fromTrack < 0 || fromTrack >= m_project.tracks().size())
        return;
    if (fromClip < 0 || fromClip >= m_project.tracks().at(fromTrack).clips.size())
        return;
    const drift::Clip &source = m_project.tracks().at(fromTrack).clips.at(fromClip);
    if (source.type != drift::ClipType::Adjustment
        || source.adjustmentKind == drift::AdjustmentKind::Transform || drift::isLightClip(source)
        || drift::isEnvironmentClip(source))
        return;
    if (parentTrackIndex < 0 || parentTrackIndex >= m_project.tracks().size())
        return;
    if (m_project.tracks().at(parentTrackIndex).isAdjustment())
        return;

    const drift::Project before = m_project;
    m_project.ensureTrackIds();

    // Copied before anything moves: creating the lane can insert a track and invalidate both the
    // reference and the indices the caller passed.
    drift::Clip adjustment = m_project.tracks().at(fromTrack).clips.at(fromClip);
    // Re-scoping breaks the pin: a linked adjustment belongs to its clip's track, so carrying the
    // link onto a different one would leave it following a clip it no longer applies to.
    adjustment.linkedClipId.clear();
    if (atSeconds >= 0.0)
        adjustment.timelineStart = drift::secondsToUs(atSeconds);

    const QString sourceTrackId = m_project.tracks().at(fromTrack).id;
    const QString parentTrackId = m_project.tracks().at(parentTrackIndex).id;

    const int laneIndex = ensureAdjustmentLaneFor(m_project.trackIndexById(parentTrackId),
                                                  adjustment.adjustmentKind,
                                                  adjustment.timelineStart,
                                                  adjustment.timelineDuration);
    if (laneIndex < 0)
        return;

    const int sourceIndex = m_project.trackIndexById(sourceTrackId);
    if (sourceIndex < 0)
        return;
    m_project.tracks()[sourceIndex].clips.removeAt(fromClip);
    m_project.tracks()[laneIndex].clips.append(adjustment);

    // A track that existed only to hold this adjustment is left empty; dropping it keeps the
    // timeline from accumulating dead rows every time one is dragged into a lane.
    if (m_project.tracks().at(sourceIndex).isAdjustment()
        && m_project.tracks().at(sourceIndex).clips.isEmpty()) {
        m_project.tracks().removeAt(sourceIndex);
    }

    normalizeAdjustmentLanes(m_project);
    clearSelection();
    pushProjectEdit(before, tr("Nest adjustment in track"));
    finishEdit(tr("Adjustment nested"));
}

void AppController::moveAdjustmentToOwnTrack(int fromTrack, int fromClip, double atSeconds)
{
    if (fromTrack < 0 || fromTrack >= m_project.tracks().size())
        return;
    if (fromClip < 0 || fromClip >= m_project.tracks().at(fromTrack).clips.size())
        return;
    if (m_project.tracks().at(fromTrack).clips.at(fromClip).type != drift::ClipType::Adjustment
        || m_project.tracks().at(fromTrack).clips.at(fromClip).adjustmentKind
               == drift::AdjustmentKind::Transform
        || drift::isLightClip(m_project.tracks().at(fromTrack).clips.at(fromClip))
        || drift::isEnvironmentClip(m_project.tracks().at(fromTrack).clips.at(fromClip)))
        return;

    const drift::Project before = m_project;
    m_project.ensureTrackIds();

    drift::Clip adjustment = m_project.tracks().at(fromTrack).clips.at(fromClip);
    // Standalone means "everything composited below", which is not something a clip can be
    // pinned to.
    adjustment.linkedClipId.clear();
    if (atSeconds >= 0.0)
        adjustment.timelineStart = drift::secondsToUs(atSeconds);

    const QString sourceTrackId = m_project.tracks().at(fromTrack).id;

    // Above the track it was nested in, so it keeps affecting that track and gains the ones
    // below it. A lane is stored *below* its parent, so the lane's own index is one slot too
    // low — landing there would put the new track under the one it came from, where it no
    // longer applies to it at all.
    const int laneParent = drift::adjustmentLaneParentIndex(m_project, fromTrack);
    const int insertAt = qMax(0, laneParent >= 0 ? laneParent : fromTrack);

    drift::Track track;
    track.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    track.type = drift::TrackType::Adjustment;
    track.adjustmentScope = drift::AdjustmentScope::AllBelow;
    track.clips.append(adjustment);
    m_project.tracks().insert(insertAt, track);

    const int sourceIndex = m_project.trackIndexById(sourceTrackId);
    if (sourceIndex >= 0) {
        m_project.tracks()[sourceIndex].clips.removeAt(fromClip);
        if (m_project.tracks().at(sourceIndex).isAdjustment()
            && m_project.tracks().at(sourceIndex).clips.isEmpty()) {
            m_project.tracks().removeAt(sourceIndex);
        }
    }

    normalizeAdjustmentLanes(m_project);
    clearSelection();
    pushProjectEdit(before, tr("Detach adjustment to its own track"));
    finishEdit(tr("Adjustment detached"));
}

void AppController::unlinkAdjustment(int trackIndex, int clipIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    if (clipIndex < 0 || clipIndex >= m_project.tracks().at(trackIndex).clips.size())
        return;
    const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (clip.type != drift::ClipType::Adjustment || clip.linkedClipId.isEmpty())
        return;

    const drift::Project before = m_project;
    m_project.tracks()[trackIndex].clips[clipIndex].linkedClipId.clear();
    pushProjectEdit(before, tr("Unlink adjustment"));
    finishEdit(tr("Adjustment unlinked"));
}

void AppController::relinkAdjustment(int trackIndex, int clipIndex, int mediaTrack, int mediaClip)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    if (clipIndex < 0 || clipIndex >= m_project.tracks().at(trackIndex).clips.size())
        return;
    if (m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Adjustment
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).adjustmentKind
               == drift::AdjustmentKind::Transform)
        return;
    if (mediaTrack < 0 || mediaTrack >= m_project.tracks().size())
        return;
    if (mediaClip < 0 || mediaClip >= m_project.tracks().at(mediaTrack).clips.size())
        return;

    const drift::Clip &target = m_project.tracks().at(mediaTrack).clips.at(mediaClip);
    if (target.type == drift::ClipType::Adjustment)
        return;
    // Pinning only means something for a lane nested in the target's own track — anywhere else
    // the adjustment would follow a clip it does not apply to.
    if (drift::adjustmentLaneParentIndex(m_project, trackIndex) != mediaTrack)
        return;

    const drift::Project before = m_project;
    m_project.tracks()[trackIndex].clips[clipIndex].linkedClipId = target.id;
    // finishEdit's sync pass is what actually snaps the span onto the clip.
    pushProjectEdit(before, tr("Link adjustment to clip"));
    finishEdit(tr("Adjustment linked"));
}

void AppController::addStickerClip(const QString &stickerId, double atSeconds, int trackIndex)
{
    QString path;
    QString label;
    for (const drift::StickerView &sticker : builtinStickers()) {
        if (sticker.id == stickerId) {
            path = sticker.path;
            label = sticker.label;
            break;
        }
    }
    if (path.isEmpty())
        return;

    addImageOverlayClip(path, label.isEmpty() ? stickerId : label, QString(), atSeconds,
                        QStringLiteral("Sticker added"), trackIndex);
}

QList<drift::EmojiView> AppController::emojiCatalog() const
{
    QList<drift::EmojiView> out;
    for (const EmojiEntry &entry : ::emojiCatalog())
        out.append(drift::EmojiView{entry.emoji, entry.name, entry.group, entry.keywords});
    return out;
}

QStringList AppController::emojiGroups() const
{
    return ::emojiGroups();
}

QString AppController::emojiFontFamily() const
{
    return ::emojiFontFamily();
}

void AppController::addEmojiClip(const QString &emoji, const QString &name, double atSeconds,
                                 int trackIndex)
{
    const QString path = emojiImagePath(emoji);
    if (path.isEmpty()) {
        setLastMessage(tr("Install the emoji sticker pack to add emoji"), QStringLiteral("warning"));
        return;
    }
    addImageOverlayClip(path, name.isEmpty() ? emoji : name, emoji, atSeconds,
                        QStringLiteral("Emoji added"), trackIndex);
}

void AppController::addImageOverlayClip(const QString &path, const QString &name,
                                        const QString &emoji, double atSeconds,
                                        const QString &undoText, int requestedTrack)
{
    const drift::Project before = m_project;
    const drift::TimeUs wantStart = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    int trackIndex = requestedTrack;
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size()
        || !m_project.tracks().at(trackIndex).allowsClipType(drift::ClipType::Image)) {
        trackIndex = drift::ensureFreeTrackForClipType(
            m_project, drift::ClipType::Image, wantStart, drift::imageClipDurationUs(), true);
    }
    if (trackIndex < 0)
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    const drift::TimeUs startSeconds = wantStart;
    const drift::TimeUs start = drift::resolveClipStart(m_project, track, -1, startSeconds,
                                                        drift::imageClipDurationUs(), m_snapEnabled, m_playheadUs);

    drift::Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.type = drift::ClipType::Image;
    clip.name = name;
    clip.path = path;
    clip.thumbnailPath = path;
    clip.filmstripPath = path;
    clip.emoji = emoji;
    clip.timelineStart = start;
    clip.timelineDuration = drift::imageClipDurationUs();
    clip.srcIn = 0;
    clip.srcOut = drift::imageClipDurationUs();
    applyDefaultVisualLayout(clip, m_project.width(), m_project.height());

    track.clips.append(clip);
    const int newClipIndex = track.clips.size() - 1;
    pushProjectEdit(before, undoText);
    finishEdit(undoText);
    selectClip(trackIndex, newClipIndex);
}
namespace drift::appdetail {


std::optional<drift::ClipType> placeableClipType(const QString &kind)
{
    if (kind == QLatin1String("shape"))
        return drift::ClipType::Shape;
    if (kind == QLatin1String("generator"))
        return drift::ClipType::Generator;
    if (kind == QLatin1String("sticker") || kind == QLatin1String("emoji"))
        return drift::ClipType::Image;
    if (kind == QLatin1String("textStyle"))
        return drift::ClipType::Text;
    if (kind == QLatin1String("adjustment"))
        return drift::ClipType::Adjustment;
    return std::nullopt;
}

bool isClipTargetedKind(const QString &kind)
{
    return kind == QLatin1String("effect") || kind == QLatin1String("audioEffect")
           || kind == QLatin1String("template") || kind == QLatin1String("effectStack")
           || kind == QLatin1String("mask") || kind == QLatin1String("maskMedia");
}

} // namespace drift::appdetail
namespace {


int clipIndexAtTime(const drift::Track &track, drift::TimeUs t)
{
    // Last match wins: with overlap allowed, the later clip is the one drawn on top.
    int found = -1;
    for (int i = 0; i < track.clips.size(); ++i) {
        const drift::Clip &clip = track.clips.at(i);
        if (t >= clip.timelineStart && t < clip.timelineEnd())
            found = i;
    }
    return found;
}

} // namespace
namespace drift::appdetail {


drift::AssetDropPlan rejectDrop(const QString &message)
{
    return {.mode = QStringLiteral("none"), .message = message};
}

} // namespace drift::appdetail

bool AppController::isPlaceableDropKind(const QString &kind) const
{
    return placeableClipType(kind).has_value();
}

bool AppController::trackAcceptsDropKind(int trackIndex, const QString &kind) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return false;
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (const std::optional<drift::ClipType> type = placeableClipType(kind))
        return track.allowsClipType(*type) && !track.isAdjustmentLane() && !track.isTransformLayer()
               && !track.isLightLayer();
    return true;
}

int AppController::transitionJunctionAt(int trackIndex, double seconds) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return -1;
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (track.type != drift::TrackType::Video && track.type != drift::TrackType::Shape
        && track.type != drift::TrackType::Text && track.type != drift::TrackType::Audio)
        return -1;
    // A cut is a target for a quarter second either side of it; an overlap for its whole length.
    constexpr double kCutReach = 0.25;
    constexpr double kTouching = 0.001;
    int best = -1;
    double bestDistance = 1e9;
    for (int i = 0; i < track.clips.size(); ++i) {
        const drift::Clip &left = track.clips.at(i);
        const double leftEnd = drift::usToSeconds(left.timelineEnd());
        for (int j = 0; j < track.clips.size(); ++j) {
            const drift::Clip &right = track.clips.at(j);
            if (i == j || right.timelineStart < left.timelineStart)
                continue;
            const double rightStart = drift::usToSeconds(right.timelineStart);
            if (rightStart - leftEnd > kTouching)
                continue;
            const double regionStart = rightStart < leftEnd ? rightStart : leftEnd - kCutReach;
            const double regionEnd = rightStart < leftEnd ? leftEnd : leftEnd + kCutReach;
            if (seconds < regionStart || seconds > regionEnd)
                continue;
            const double distance = qAbs(seconds - (regionStart + regionEnd) / 2.0);
            if (distance < bestDistance) {
                bestDistance = distance;
                best = i;
            }
        }
    }
    return best;
}

drift::AssetDropPlan AppController::planAssetDrop(const QString &kind, const QString &payload, int trackIndex,
                                                  double seconds, int newTrackIndex) const
{
    const double at = qMax(0.0, seconds);
    const int trackCount = int(m_project.tracks().size());
    const bool onTrack = trackIndex >= 0 && trackIndex < trackCount;

    if (const std::optional<drift::ClipType> type = placeableClipType(kind)) {
        double duration = drift::usToSeconds(*type == drift::ClipType::Text
                                                 ? drift::kTextClipDurationUs
                                                 : drift::imageClipDurationUs());
        if (*type == drift::ClipType::Generator) {
            const drift::GeneratorPreset *preset = drift::generatorPreset(payload);
            const drift::GeneratorKind *generator = drift::generatorKind(preset ? preset->kindId : payload);
            if (!generator)
                return rejectDrop(tr("unknown generator \"%1\"").arg(payload));
            duration = preset && preset->durationSec > 0.0 ? preset->durationSec : generator->defaultDurationSec;
        }
        drift::AssetDropPlan plan{.accepted = true,
                                  .mode = {},
                                  .message = {},
                                  .track = -1,
                                  .clip = -1,
                                  .newTrackIndex = -1,
                                  .landingStart = at,
                                  .landingDuration = duration};
        if (newTrackIndex >= 0 || !onTrack || !trackAcceptsDropKind(trackIndex, kind)) {
            plan.mode = QStringLiteral("newTrack");
            plan.newTrackIndex = newTrackIndex >= 0 ? qMin(newTrackIndex, trackCount) : 0;
            return plan;
        }
        plan.mode = QStringLiteral("gap");
        plan.track = trackIndex;
        return plan;
    }

    if (!onTrack)
        return rejectDrop();
    const drift::Track &track = m_project.tracks().at(trackIndex);

    if (kind == QLatin1String("transition")) {
        const int left = transitionJunctionAt(trackIndex, at);
        if (left < 0)
            return rejectDrop(tr("Drop a transition where two clips meet."));
        return {.accepted = true,
                .mode = QStringLiteral("junction"),
                .message = {},
                .track = trackIndex,
                .clip = left,
                .newTrackIndex = -1,
                .landingStart = 0.0,
                .landingDuration = 0.0};
    }

    if (!isClipTargetedKind(kind))
        return rejectDrop();
    // A transform layer carries a transform and nothing else; effects and masks belong on the
    // clips it moves, or on an adjustment layer.
    if (track.isTransformLayer())
        return rejectDrop(tr("Transform layers take no effects or masks."));
    if (track.isLightLayer())
        return rejectDrop(tr("Light layers take no effects or masks."));

    const bool audioTrack = track.type == drift::TrackType::Audio;
    const bool maskKind = kind == QLatin1String("mask") || kind == QLatin1String("maskMedia");
    const int clipIndex = clipIndexAtTime(track, drift::secondsToUs(at));
    if (clipIndex >= 0) {
        const bool fits = kind == QLatin1String("audioEffect")
                              ? (audioTrack || track.type == drift::TrackType::Video)
                              : !audioTrack && !(maskKind && track.isAdjustmentLane());
        if (!fits) {
            return rejectDrop(kind == QLatin1String("audioEffect")
                                  ? tr("Audio effects go on clips with sound.")
                                  : tr("That goes on a video, image, shape or text clip."));
        }
        return {.accepted = true,
                .mode = QStringLiteral("clip"),
                .message = {},
                .track = trackIndex,
                .clip = clipIndex,
                .newTrackIndex = -1,
                .landingStart = 0.0,
                .landingDuration = 0.0};
    }

    // Over empty track. An effect there becomes an adjustment layer over whatever is below it,
    // and a mask a mask lane — both only make sense over pictures.
    const bool pictureTrack = track.type == drift::TrackType::Video;
    if (pictureTrack && kind == QLatin1String("effect")) {
        if (const auto fits = effectFitsTrack(-1, payload); !fits)
            return rejectDrop(fits.error());
    }
    if (pictureTrack && (kind == QLatin1String("effect") || kind == QLatin1String("effectStack")
                         || maskKind)) {
        const drift::TimeUs duration = kind == QLatin1String("maskMedia")
                                           ? m_masking->assetMaskDurationUs(payload.toInt())
                                           : drift::imageClipDurationUs();
        return {.accepted = true,
                .mode = QStringLiteral("gap"),
                .message = {},
                .track = trackIndex,
                .clip = -1,
                .newTrackIndex = -1,
                .landingStart = at,
                .landingDuration = drift::usToSeconds(duration)};
    }
    return rejectDrop(tr("Drop that onto a clip to apply it."));
}

drift::AssetDropPlan AppController::dropAsset(const QString &kind, const QString &payload, const QString &label,
                                              int trackIndex, double seconds, int newTrackIndex)
{
    const drift::AssetDropPlan plan = planAssetDrop(kind, payload, trackIndex, seconds, newTrackIndex);
    // A refusal's message is the caller's to show: it knows whether a toast fits.
    if (!plan.accepted)
        return plan;
    const QString &mode = plan.mode;
    const int track = plan.track;
    const int clip = plan.clip;
    const double at = plan.landingStart;

    if (const std::optional<drift::ClipType> type = placeableClipType(kind)) {
        // A new track and the clip on it are one edit, so one undo takes both away.
        const bool newTrack = mode == QLatin1String("newTrack");
        int target = track;
        if (newTrack) {
            m_mcpController->beginBatch();
            target = drift::insertTrackAboveForClipType(m_project, plan.newTrackIndex, *type);
        }
        if (kind == QLatin1String("shape"))
            addShapeClipAt(payload, target, at);
        else if (kind == QLatin1String("generator"))
            addGeneratorClip(payload, target, at);
        else if (kind == QLatin1String("sticker"))
            addStickerClip(payload, at, target);
        else if (kind == QLatin1String("emoji"))
            addEmojiClip(payload, label, at, target);
        else if (kind == QLatin1String("textStyle"))
            addTextClip(QString(), at, payload, target);
        else if (kind == QLatin1String("adjustment"))
            addAdjustmentClipAt(target, at);
        if (newTrack)
            m_mcpController->endBatch(tr("Add to new track"), true);
        return plan;
    }

    if (mode == QLatin1String("junction")) {
        QString transition = QStringLiteral("crossfade");
        for (const TransitionKindView &entry : transitionKindsForTrack(track)) {
            if (entry.kind == payload)
                transition = payload;
        }
        addTransition(track, clip, transition, m_preferences->transitionDurationSeconds());
        return plan;
    }

    if (mode == QLatin1String("clip")) {
        if (kind == QLatin1String("effect"))
            addEffect(track, clip, payload);
        else if (kind == QLatin1String("audioEffect"))
            addAudioEffect(track, clip, payload);
        else if (kind == QLatin1String("template"))
            applyEffectTemplate(track, clip, payload);
        else if (kind == QLatin1String("effectStack"))
            applyEffectPreset(track, clip, payload);
        else if (kind == QLatin1String("mask"))
            addMaskToClip(track, clip, payload);
        else if (kind == QLatin1String("maskMedia"))
            m_masking->addAssetMaskToClip(track, clip, payload.toInt());
        // Effects and masks select what they made (the stack's host, the mask clip), which is
        // where their inspector lives; the rest leave the target selected.
        if (kind != QLatin1String("effect") && kind != QLatin1String("mask")
            && kind != QLatin1String("maskMedia"))
            selectClip(track, clip);
        return plan;
    }

    // mode == "gap". An effect dropped on a track's empty space grades what is under that track,
    // so its adjustment goes directly above it: reusing a free standalone adjustment track that
    // already sits there, else a new one. Any other placement changes what it applies to.
    const auto adjustmentTrackAbove = [this, at](int trackIndex) {
        const drift::TimeUs start = drift::secondsToUs(at);
        const drift::TimeUs end = start + drift::imageClipDurationUs();
        if (trackIndex > 0) {
            const drift::Track &above = m_project.tracks().at(trackIndex - 1);
            bool free = above.isAdjustment() && !above.isAdjustmentLane() && !above.isTransformLayer()
                        && !above.isLightLayer();
            for (const drift::Clip &clip : above.clips)
                free = free && (clip.timelineEnd() <= start || clip.timelineStart >= end);
            if (free)
                return trackIndex - 1;
        }
        return drift::insertTrackAboveForClipType(m_project, trackIndex, drift::ClipType::Adjustment);
    };
    if (kind == QLatin1String("effect")) {
        m_mcpController->beginBatch();
        addAdjustmentClipWithEffect(payload, adjustmentTrackAbove(track), at);
        m_mcpController->endBatch(tr("Add adjustment layer"), true);
    } else if (kind == QLatin1String("mask")) {
        addMaskLaneClip(track, payload, at);
    } else if (kind == QLatin1String("maskMedia")) {
        m_masking->addAssetLaneMask(track, payload.toInt(), at);
    } else if (kind == QLatin1String("effectStack")) {
        m_mcpController->beginBatch();
        addAdjustmentClipWithEffect(QString(), adjustmentTrackAbove(track), at);
        if (m_selectedTrack >= 0 && m_selectedClip >= 0)
            applyEffectPreset(m_selectedTrack, m_selectedClip, payload);
        m_mcpController->endBatch(tr("Add adjustment layer"), true);
    }
    return plan;
}

CameraState AppController::cameraStateAtPlayhead() const
{
    return cameraStateAt(drift::usToSeconds(m_playheadUs));
}

CameraState AppController::cameraStateAt(double seconds, int trackIndex, int clipIndex) const
{
    const QList<drift::Track> &tracks = m_project.tracks();
    const drift::TimeUs timeUs = drift::secondsToUs(seconds);
    const drift::Clip *found = nullptr;
    if (trackIndex >= 0 && isValidClipIndex(trackIndex, clipIndex)) {
        const drift::Clip &clip = tracks.at(trackIndex).clips.at(clipIndex);
        if (drift::isCameraClip(clip)) {
            found = &clip;
        }
    } else {
        trackIndex = drift::cameraTrackIndex(tracks);
        if (trackIndex >= 0 && !tracks.at(trackIndex).hidden) {
            for (int c = 0; c < tracks.at(trackIndex).clips.size(); ++c) {
                const drift::Clip &clip = tracks.at(trackIndex).clips.at(c);
                if (drift::isCameraClip(clip) && clip.activeAt(timeUs)) {
                    found = &clip;
                    clipIndex = c;
                    break;
                }
            }
        }
    }
    if (!found)
        return {};
    const QSizeF project(m_project.width(), m_project.height());
    const drift::SceneCamera3d camera = drift::sceneCameraFromClip(*found, timeUs, 1.0, project);
    const QVector3D eye = drift::sceneCameraEye(camera);
    CameraState state;
    state.active = true;
    state.track = trackIndex;
    state.clip = clipIndex;
    state.start = drift::usToSeconds(found->timelineStart);
    state.dur = drift::usToSeconds(found->timelineDuration);
    state.x = camera.positionX;
    state.y = camera.positionY;
    state.z = camera.positionZ;
    state.rotationX = camera.rotationX;
    state.rotationY = camera.rotationY;
    state.rotation = camera.rotationZ;
    state.aim = camera.aimAtTarget;
    state.poiX = camera.targetX;
    state.poiY = camera.targetY;
    state.poiZ = camera.targetZ;
    state.zoom = camera.zoom;
    state.focalLength = drift::focalLengthFromZoom(camera.zoom, project.height());
    state.fov = drift::fovFromZoom(camera.zoom, project.height());
    state.eye = {double(eye.x()), double(eye.y()), double(eye.z())};
    return state;
}

double AppController::cameraZoomFromFocalLength(double millimetres) const
{
    return drift::zoomFromFocalLength(millimetres, m_project.height());
}

double AppController::cameraZoomFromFov(double degrees) const
{
    return drift::zoomFromFov(degrees, m_project.height());
}

void AppController::setCameraAimAtTarget(int trackIndex, int clipIndex, bool enabled)
{
    if (!isValidClipIndex(trackIndex, clipIndex)
        || !drift::isCameraClip(m_project.tracks().at(trackIndex).clips.at(clipIndex))
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).aimAtTarget == enabled) {
        return;
    }
    const drift::Project before = m_project;
    m_project.tracks()[trackIndex].clips[clipIndex].aimAtTarget = enabled;
    pushProjectEdit(before, enabled ? tr("Aim camera at target") : tr("Free camera"));
    finishEdit(enabled ? tr("Camera aims at its point of interest") : tr("Camera uses its own rotation"));
}

Expected<bool> AppController::setCameraLens(int trackIndex, int clipIndex, const LensPatch &patch, double atSeconds,
                                            bool keyframe, const QString &undoText)
{
    if (!isValidClipIndex(trackIndex, clipIndex) || !drift::isCameraClip(m_project.tracks().at(trackIndex).clips.at(clipIndex)))
        return std::unexpected(tr("That is not a camera clip"));
    const drift::Clip &now = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::TimeUs atUs = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    drift::Clip next = now;
    const drift::KeyWrite mode = keyframe ? drift::KeyWrite::Explicit : drift::KeyWrite::Edit;
    bool outside = false;
    const auto write = [&](drift::KeyframeTrack<double> &track, const std::optional<double> &value, double lo,
                           double hi) {
        if (!value)
            return;
        // A parked track takes the value on its first key whatever the time (keyTrackValue).
        const bool keys = keyframe || ((track.isAnimated() || m_recordKeyframes) && track.enabled());
        if (keys && (atUs < next.timelineStart || atUs > next.timelineEnd())) {
            outside = true;
            return;
        }
        writeKeyframeValue(track, clipRelativeUs(next, atUs), std::clamp(*value, lo, hi), mode, m_recordKeyframes);
    };
    constexpr double far = std::numeric_limits<double>::max();
    write(next.lens.focusDistance, patch.focusDistance, drift::kMinLensFocusDistance, far);
    write(next.lens.fStop, patch.fStop, drift::kMinLensFStop, drift::kMaxLensFStop);
    write(next.lens.fogStart, patch.fogStart, 0.0, far);
    write(next.lens.fogDensity, patch.fogDensity, 0.0, drift::kMaxFogDensity);
    if (outside)
        return std::unexpected(tr("The time is outside the camera clip, so no key can be set there"));
    if (patch.depthOfField)
        next.lens.depthOfField = *patch.depthOfField;
    if (patch.fog)
        next.lens.fog = *patch.fog;
    if (patch.fogColor)
        next.lens.fogColor = QColor(patch.fogColor->rgb());
    if (next.lens == now.lens)
        return false;
    const drift::Project before = m_project;
    m_project.tracks()[trackIndex].clips[clipIndex] = next;
    pushProjectEdit(before, undoText);
    finishEdit(undoText);
    return true;
}

void AppController::setCameraDepthOfField(int trackIndex, int clipIndex, bool enabled)
{
    (void)setCameraLens(trackIndex, clipIndex, {.depthOfField = enabled}, -1.0, false,
                        enabled ? tr("Depth of field on") : tr("Depth of field off"));
}

void AppController::setCameraFog(int trackIndex, int clipIndex, bool enabled)
{
    (void)setCameraLens(trackIndex, clipIndex, {.fog = enabled}, -1.0, false, enabled ? tr("Fog on") : tr("Fog off"));
}

void AppController::setCameraFogColor(int trackIndex, int clipIndex, const QString &color)
{
    if (const QColor parsed(color); parsed.isValid())
        (void)setCameraLens(trackIndex, clipIndex, {.fogColor = parsed}, -1.0, false, tr("Fog colour"));
}

void AppController::previewSetCameraFogColor(int trackIndex, int clipIndex, const QString &color)
{
    const QColor parsed(color);
    if (!parsed.isValid() || !isValidClipIndex(trackIndex, clipIndex)
        || !drift::isCameraClip(m_project.tracks().at(trackIndex).clips.at(clipIndex)))
        return;
    beginImplicitPreviewDrag(tr("Fog colour"));
    m_project.tracks()[trackIndex].clips[clipIndex].lens.fogColor = QColor(parsed.rgb());
    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("fogColor")});
}

std::optional<double> AppController::cameraFocusDistanceTo(int cameraTrack, int cameraClip, int targetTrack,
                                                           int targetClip, double seconds) const
{
    if (!isValidClipIndex(cameraTrack, cameraClip) || !isValidClipIndex(targetTrack, targetClip)
        || !drift::isCameraClip(m_project.tracks().at(cameraTrack).clips.at(cameraClip))
        || (cameraTrack == targetTrack && cameraClip == targetClip))
        return std::nullopt;
    const drift::TimeUs timeUs = drift::secondsToUs(seconds);
    const QVariantList c = clipWorldCentreAt(targetTrack, targetClip, seconds);
    // The camera is not under any transform layer; the clip is seen through the layers over its track.
    const QVector3D centre = layersOverTrack(targetTrack, timeUs)
                                 .map(QVector3D(float(c.value(0).toDouble()), float(c.value(1).toDouble()),
                                                float(c.value(2).toDouble())));
    const drift::SceneCamera3d camera = drift::sceneCameraFromClip(
        m_project.tracks().at(cameraTrack).clips.at(cameraClip), timeUs, 1.0,
        QSizeF(m_project.width(), m_project.height()));
    const QVector3D ahead = drift::sceneCameraRotation(camera).mapVector(QVector3D(0.f, 0.f, 1.f));
    const double distance = QVector3D::dotProduct(centre - drift::sceneCameraEye(camera), ahead);
    if (!(distance > 0.0))
        return std::nullopt;
    return distance;
}

bool AppController::focusCameraOn(int trackIndex, int clipIndex, int targetTrack, int targetClip)
{
    const std::optional<double> distance =
        cameraFocusDistanceTo(trackIndex, clipIndex, targetTrack, targetClip, drift::usToSeconds(m_playheadUs));
    if (!distance) {
        if (isValidClipIndex(targetTrack, targetClip))
            setLastMessage(tr("That clip is not in front of the camera here"), QStringLiteral("warning"));
        return false;
    }
    const Expected<bool> set =
        setCameraLens(trackIndex, clipIndex, {.focusDistance = distance}, -1.0, false, tr("Focus on clip"));
    if (!set)
        setLastMessage(set.error(), QStringLiteral("warning"));
    return set.value_or(false);
}

QString AppController::cameraSharpRangeText(int trackIndex, int clipIndex, double atSeconds) const
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return {};
    const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (!drift::isCameraClip(clip) || !clip.lens.depthOfField)
        return {};
    const drift::TimeUs timeUs = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    const drift::LensSharpRange range = drift::lensSharpRange(
        drift::lensFromClip(clip, timeUs, 1.0, QSizeF(m_project.width(), m_project.height())));
    const QString nearest = QString::number(qRound(range.nearest));
    if (!std::isfinite(range.farthest))
        return tr("Sharp from %1 px to infinity").arg(nearest);
    return tr("Sharp from %1 to %2 px").arg(nearest, QString::number(qRound(range.farthest)));
}

namespace {

drift::SceneCamera3d cameraFromMoveState(const CameraState &state)
{
    drift::SceneCamera3d camera;
    camera.positionX = state.x;
    camera.positionY = state.y;
    camera.positionZ = state.z;
    camera.rotationX = state.rotationX;
    camera.rotationY = state.rotationY;
    camera.rotationZ = state.rotation;
    camera.aimAtTarget = state.aim;
    camera.targetX = state.poiX;
    camera.targetY = state.poiY;
    camera.targetZ = state.poiZ;
    camera.zoom = state.zoom;
    return camera;
}

QVariantMap cameraMoveEnd(const drift::SceneCamera3d &camera)
{
    const QVector3D eye = drift::sceneCameraEye(camera);
    return QVariantMap{{QStringLiteral("eye"), QVariantList{double(eye.x()), double(eye.y()), double(eye.z())}},
                       {QStringLiteral("rotationX"), camera.rotationX},
                       {QStringLiteral("rotationY"), camera.rotationY},
                       {QStringLiteral("zoom"), camera.zoom}};
}

struct CameraMoveProp
{
    const char *name;
    double drift::SceneCamera3d::*field;
};
constexpr CameraMoveProp kCameraMoveProps[] = {
    {"positionX", &drift::SceneCamera3d::positionX}, {"positionY", &drift::SceneCamera3d::positionY},
    {"z", &drift::SceneCamera3d::positionZ},       {"rotationX", &drift::SceneCamera3d::rotationX},
    {"rotationY", &drift::SceneCamera3d::rotationY}, {"rotation", &drift::SceneCamera3d::rotationZ},
    {"perspective", &drift::SceneCamera3d::zoom},
    {"anchorX", &drift::SceneCamera3d::targetX},   {"anchorY", &drift::SceneCamera3d::targetY},
    {"anchorZ", &drift::SceneCamera3d::targetZ},
};

} // namespace

QStringList AppController::cameraMoveIds()
{
    return {QStringLiteral("dolly_in"),    QStringLiteral("dolly_out"),   QStringLiteral("push_in"),
            QStringLiteral("pull_out"),    QStringLiteral("pan_left"),    QStringLiteral("pan_right"),
            QStringLiteral("tilt_up"),     QStringLiteral("tilt_down"),   QStringLiteral("truck_left"),
            QStringLiteral("truck_right"), QStringLiteral("crane_up"),    QStringLiteral("crane_down"),
            QStringLiteral("orbit_left"),  QStringLiteral("orbit_right")};
}

QList<CameraMovePreset> AppController::cameraMovePresets() const
{
    const QStringList labels = {tr("Dolly in"),    tr("Dolly out"),   tr("Push in (zoom)"), tr("Pull out (zoom)"),
                                tr("Pan left"),    tr("Pan right"),   tr("Tilt up"),        tr("Tilt down"),
                                tr("Truck left"),  tr("Truck right"), tr("Crane up"),       tr("Crane down"),
                                tr("Orbit left"),  tr("Orbit right")};
    const QStringList ids = cameraMoveIds();
    QList<CameraMovePreset> out;
    for (int i = 0; i < ids.size(); ++i)
        out.append({ids.at(i), labels.at(i)});
    return out;
}

QVariantMap AppController::applyCameraMove(int track, int index, const QString &move, double start, double end,
                                           const QString &easing, bool hasAmount, double amountArg,
                                           bool hasCentre, const QVector3D &orbitCentre)
{
    const CameraState state = cameraStateAt(start, track, index);
    auto amountOr = [&](double fallback) { return hasAmount ? amountArg : fallback; };

    const drift::SceneCamera3d from = cameraFromMoveState(state);
    drift::SceneCamera3d to = from;
    const QMatrix4x4 turn = drift::sceneCameraRotation(from);
    const auto along = [&](const QVector3D &axis, double amount) {
        const QVector3D step = turn.mapVector(axis) * float(amount);
        to.positionX += step.x();
        to.positionY += step.y();
        to.positionZ += step.z();
    };
    if (move == QLatin1String("dolly_in") || move == QLatin1String("dolly_out")) {
        along({0.f, 0.f, 1.f}, (move == QLatin1String("dolly_in") ? 1.0 : -1.0) * amountOr(300.0));
    } else if (move == QLatin1String("push_in") || move == QLatin1String("pull_out")) {
        const double fraction = qBound(0.0, amountOr(0.35), 0.9);
        to.zoom = from.zoom * (move == QLatin1String("push_in") ? 1.0 + fraction : 1.0 - fraction);
    } else if (move == QLatin1String("pan_left") || move == QLatin1String("pan_right")) {
        to = drift::rotatedKeepingEye(from, from.rotationX,
                                      from.rotationY + (move == QLatin1String("pan_right") ? 1.0 : -1.0) * amountOr(20.0));
    } else if (move == QLatin1String("tilt_up") || move == QLatin1String("tilt_down")) {
        to = drift::rotatedKeepingEye(from, from.rotationX + (move == QLatin1String("tilt_up") ? 1.0 : -1.0) * amountOr(15.0),
                                      from.rotationY);
    } else if (move == QLatin1String("truck_left") || move == QLatin1String("truck_right")) {
        along({1.f, 0.f, 0.f}, (move == QLatin1String("truck_right") ? 1.0 : -1.0) * amountOr(200.0));
    } else if (move == QLatin1String("crane_up") || move == QLatin1String("crane_down")) {
        along({0.f, 1.f, 0.f}, (move == QLatin1String("crane_down") ? 1.0 : -1.0) * amountOr(200.0));
    } else {
        const QVector3D centre = hasCentre ? orbitCentre
                                           : QVector3D(float(m_project.width() * 0.5), float(m_project.height() * 0.5), 0.f);
        // Circle the target about the vertical axis; + degrees swings the eye toward +x (right). The
        // eye sits at -z of its target and a right-handed turn about y takes -z toward -x, hence the sign.
        const double degrees = (move == QLatin1String("orbit_left") ? -1.0 : 1.0) * amountOr(45.0);
        QMatrix4x4 swing;
        swing.rotate(float(-degrees), 0.f, 1.f, 0.f);
        const QVector3D eye = centre + swing.map(drift::sceneCameraEye(from) - centre);
        if (from.aimAtTarget) {
            to = drift::aimAt(from, eye, centre);
        } else {
            // Turn the whole camera about the axis, rather than re-aiming it at the centre: aiming
            // writes the pitch the centre happens to sit at, so a camera not level with it came out
            // tilted and orbiting back left after right kept that tilt instead of undoing it.
            // Rotating eye and gaze by the same angle keeps the framing and reverses exactly.
            to.positionX = eye.x();
            to.positionY = eye.y();
            to.positionZ = eye.z();
            // swing is Ry(-degrees), and Ry(a) adds a to atan2(f.x, f.z), which is rotationY.
            to.rotationY = from.rotationY - degrees;
        }
    }

    const double playhead = drift::usToSeconds(m_playheadUs);
    m_mcpController->beginBatch();
    QStringList written;
    for (const CameraMoveProp &p : kCameraMoveProps) {
        if (qFuzzyCompare(1.0 + from.*p.field, 1.0 + to.*p.field))
            continue;
        const QString prop = QString::fromLatin1(p.name);
        setClipKeyframe(track, index, prop, start, from.*p.field);
        setClipKeyframe(track, index, prop, end, to.*p.field);
        // Easing lives on the segment's first key, and the preset acts on the key at the playhead.
        setPlayheadSeconds(start);
        setKeyframeInterpolation(track, index, prop, easing);
        written.append(prop);
    }
    setPlayheadSeconds(playhead);
    m_mcpController->endBatch(tr("Camera move"), !written.isEmpty());
    if (written.isEmpty())
        return {{QStringLiteral("error"), tr("That move changes nothing")}};
    return {{QStringLiteral("props"), written},
            {QStringLiteral("from"), cameraMoveEnd(from)},
            {QStringLiteral("to"), cameraMoveEnd(to)}};
}

bool AppController::addCameraMove(const QString &move)
{
    if (!cameraMoveIds().contains(move))
        return false;
    CameraState state;
    if (isValidClipIndex(m_selectedTrack, m_selectedClip))
        state = cameraStateAt(drift::usToSeconds(m_playheadUs), m_selectedTrack, m_selectedClip);
    if (!state.active)
        state = cameraStateAt(drift::usToSeconds(m_playheadUs));
    if (!state.active) {
        setLastMessage(tr("Select a camera clip first"));
        return false;
    }
    const int track = state.track;
    const int index = state.clip;
    const double clipStart = state.start;
    const double clipEnd = clipStart + state.dur;

    double start = drift::usToSeconds(m_playheadUs);
    double end = start + 2.0;
    if (m_project.hasWorkArea()) {
        start = workAreaInSeconds();
        end = workAreaOutSeconds();
    } else if (isValidClipIndex(m_selectedTrack, m_selectedClip)) {
        const drift::Clip &selected = m_project.tracks().at(m_selectedTrack).clips.at(m_selectedClip);
        start = drift::usToSeconds(selected.timelineStart);
        end = drift::usToSeconds(selected.timelineEnd());
    }
    start = qMax(start, clipStart);
    end = qMin(end, clipEnd);
    if (!(end > start)) {
        setLastMessage(tr("The camera clip does not cover that span"));
        return false;
    }
    const QVariantMap result = applyCameraMove(track, index, move, start, end, QStringLiteral("ease"),
                                               false, 0.0, false, QVector3D());
    if (result.contains(QStringLiteral("error"))) {
        setLastMessage(result.value(QStringLiteral("error")).toString());
        return false;
    }
    return true;
}

QVariantList AppController::clipWorldCentreAt(int trackIndex, int clipIndex, double seconds) const
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return {};
    const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::TimeUs relative = qBound<drift::TimeUs>(0, drift::secondsToUs(seconds) - clip.timelineStart,
                                                          clip.timelineDuration);
    const QPointF centre =
        drift::clipLayoutAt(clip, relative, QSizeF(m_project.width(), m_project.height())).box().center();
    return QVariantList{centre.x(), centre.y(),
                        clip.positionZ.isEmpty() ? 0.0 : clip.positionZ.evaluateAt(relative)};
}

// Crop rect is given in current-canvas pixels; it may extend outside the canvas
// (negative origin / oversized extent) to grow the frame on that side.
void AppController::applyCanvasCrop(double x, double y, double width, double height)
{
    const int newWidth = qBound(16, qRound(width), 7680);
    const int newHeight = qBound(16, qRound(height), 4320);
    if (newWidth == m_project.width() && newHeight == m_project.height()
        && qFuzzyIsNull(x) && qFuzzyIsNull(y))
        return;

    const drift::Project before = m_project;
    drift::rebaseClipLayout(m_project, m_project.width(), m_project.height(), newWidth, newHeight, x, y);
    m_project.setResolution(newWidth, newHeight);
    pushProjectEdit(before, tr("Crop canvas"));
    finishEdit(tr("Video size cropped to %1×%2").arg(newWidth).arg(newHeight));
}

bool AppController::timelineHasVisualClips() const
{
    for (const drift::Track &track : m_project.tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (clip.type == drift::ClipType::Video || clip.type == drift::ClipType::Image
                || clip.type == drift::ClipType::Text || clip.type == drift::ClipType::Subtitle
                || clip.type == drift::ClipType::Shape) {
                return true;
            }
        }
    }
    return false;
}

bool AppController::shouldConfigureProjectForAsset(int assetIndex) const
{
    if (m_projectLayoutChosen)
        return false;
    if (!m_assetLibrary)
        return false;
    const drift::AssetView asset = m_assetLibrary->assetAt(assetIndex);
    if (asset.id.isEmpty())
        return false;
    const QString kind = asset.kind;
    if (kind != QStringLiteral("video") && kind != QStringLiteral("image"))
        return false;

    // Offer setup only for the first video/image clip (text/shapes alone don't count).
    for (const drift::Track &track : m_project.tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (clip.type == drift::ClipType::Video || clip.type == drift::ClipType::Image)
                return false;
        }
    }
    return true;
}

void AppController::markProjectLayoutChosen()
{
    setProjectLayoutChosen(true);
}

void AppController::setProjectLayoutChosen(bool chosen)
{
    if (m_projectLayoutChosen == chosen)
        return;
    m_projectLayoutChosen = chosen;
    emit projectLayoutChosenChanged();
}

drift::AssetSetupSuggestion AppController::suggestedProjectSetupForAsset(int assetIndex) const
{
    drift::AssetSetupSuggestion out{.width = m_project.width(),
                                    .height = m_project.height(),
                                    .fps = double(m_project.fps()),
                                    .aspect = QStringLiteral("custom"),
                                    .name = {},
                                    .kind = {}};
    if (!m_assetLibrary)
        return out;

    const drift::AssetView asset = m_assetLibrary->assetAt(assetIndex);
    if (asset.id.isEmpty())
        return out;

    int w = asset.width;
    int h = asset.height;
    const int rotation = asset.effectiveRotation;
    if (rotation == 90 || rotation == 270)
        std::swap(w, h);
    if (w > 0 && h > 0) {
        out.width = w;
        out.height = h;
        const double ratio = static_cast<double>(w) / static_cast<double>(h);
        if (qAbs(ratio - 16.0 / 9.0) < 0.02)
            out.aspect = QStringLiteral("16:9");
        else if (qAbs(ratio - 9.0 / 16.0) < 0.02)
            out.aspect = QStringLiteral("9:16");
        else if (qAbs(ratio - 4.0 / 3.0) < 0.02)
            out.aspect = QStringLiteral("4:3");
        else if (qAbs(ratio - 1.0) < 0.02)
            out.aspect = QStringLiteral("1:1");
        else
            out.aspect = QStringLiteral("source");
    }
    const double fps = asset.fps;
    if (fps >= 1.0)
        out.fps = qRound(fps);
    out.name = asset.name;
    out.kind = asset.kind;
    return out;
}
