#include "engine/compositor/FrameCompositor.h"
#include "engine/compositor/ScriptedText.h"
#include "engine/platform/AndroidUri.h"
#include "app/editor/appcontroller/AppControllerInternal.h"
#include "engine/render2d/text/TextLayout.h"
#include "app/mcp/ViewJson.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "app/mcp/McpController.h"

#include "core/text/TextPresetStore.h"
#include "ui/manip/SnapService.h"
#include "engine/packages/assets/FontCatalog.h"
// Engine-internal by its own header comment, and included here only for releaseCaches(): the GPU
// caches have no other owner outside src/engine to ask. A one-line forwarder on GpuCompositor
// would restore the boundary.
#include "engine/encode/proxies/ProxyLocation.h"
#include "engine/encode/proxies/ProxyNaming.h"
#include "engine/encode/proxies/ReverseProxyCache.h"
#include "engine/encode/proxies/ReverseRenderer.h"
#ifdef DRIFT_WITH_SKIA
#include "engine/render2d/text/SkiaTextPainter.h"
#endif


#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <QScopedValueRollback>

#include <algorithm>
#include <cmath>
using namespace drift::appdetail;
using drift::mcpdetail::findClipById;
using drift::mcpdetail::runBeatAnalysis;
using namespace drift::appcontroller_detail;

namespace {

void applyLegacyTextAnimationPatch(drift::TextAnimationSet *set, const QString &which, const QVariantMap &m)
{
    if (m.isEmpty())
        return;
    drift::TextAnimationSlot *slot = which == QLatin1String("animIn") ? &set->in : &set->out;
    QVariantMap current = drift::json::toVariant(legacyTextAnimationToView(*slot)).toMap();
    for (auto it = m.constBegin(); it != m.constEnd(); ++it)
        current.insert(it.key(), *it);
    const QString kind = current.value(QStringLiteral("kind")).toString();
    if (m.contains(QStringLiteral("kind")) || !slot->isActive()) {
        bool isLoop = false;
        drift::TextAnimationSlot rebuilt = drift::legacyTextAnimationSlot(
            kind, drift::secondsToUs(qBound(0.0, current.value(QStringLiteral("duration")).toDouble(), 10.0)),
            current.value(QStringLiteral("ease")).toString(), current.value(QStringLiteral("unit")).toString(),
            drift::secondsToUs(qBound(0.0, current.value(QStringLiteral("stagger")).toDouble(), 2.0)),
            current.value(QStringLiteral("order")).toString(), &isLoop);
        if (isLoop && which == QLatin1String("animIn")) {
            set->loop = rebuilt;
            *slot = drift::TextAnimationSlot{};
        } else {
            *slot = rebuilt;
        }
        return;
    }
    QVariantMap shortcuts;
    for (const char *key : {"duration", "stagger", "unit", "order", "ease"})
        if (m.contains(QLatin1String(key)))
            shortcuts.insert(QLatin1String(key), m.value(QLatin1String(key)));
    applyTextAnimationSlotPatch(slot, shortcuts);
}

// The well-known legacy layer, created with the legacy defaults when the style has none.
drift::TextShadingLayer *ensureLegacyLayer(drift::TextStyle &s, drift::TextLayerKind kind)
{
    if (drift::TextShadingLayer *existing = drift::firstTextLayerOfKind(s.layers, kind, false))
        return existing;
    drift::TextShadingLayer layer;
    switch (kind) {
    case drift::TextLayerKind::Fill:
        layer = drift::solidFillLayer(Qt::white);
        break;
    case drift::TextLayerKind::Stroke:
        layer = drift::strokeLayer(2.0, Qt::black);
        break;
    case drift::TextLayerKind::Shadow:
        layer = drift::shadowLayer(Qt::black, 0.0, 4.0, 8.0, 0.6);
        break;
    case drift::TextLayerKind::Glow:
        layer = drift::glowLayer(Qt::white, 18.0, 0.8);
        break;
    case drift::TextLayerKind::Extrude:
        layer = drift::solidFillLayer(QColor(40, 40, 40), QStringLiteral("extrude"));
        layer.kind = drift::TextLayerKind::Extrude;
        layer.width = 6.0;
        break;
    }
    layer.enabled = false;
    if (drift::findTextLayer(s.layers, layer.id))
        layer.id = drift::mintTextLayerId(s.layers);
    const int index = naturalLayerIndex(s.layers, kind);
    s.layers.insert(index, layer);
    return &s.layers[index];
}

void applyWordAccentPatch(drift::WordAccent *accent, const QVariantMap &m)
{
    if (m.contains(QStringLiteral("rule")))
        accent->rule = drift::wordAccentRuleFromString(m.value(QStringLiteral("rule")).toString());
    if (m.contains(QStringLiteral("n")))
        accent->n = qBound(1, m.value(QStringLiteral("n")).toInt(), 16);
    if (m.contains(QStringLiteral("phase")))
        accent->phase = qBound(0, m.value(QStringLiteral("phase")).toInt(), 16);
    if (m.contains(QStringLiteral("colorEnabled")))
        accent->colorEnabled = m.value(QStringLiteral("colorEnabled")).toBool();
    if (m.contains(QStringLiteral("color")))
        accent->color = QColor(m.value(QStringLiteral("color")).toString());
    if (m.contains(QStringLiteral("sizeScale")))
        accent->sizeScale = qBound(0.25, m.value(QStringLiteral("sizeScale")).toDouble(), 4.0);
    if (m.contains(QStringLiteral("outlineEnabled")))
        accent->outlineEnabled = m.value(QStringLiteral("outlineEnabled")).toBool();
    if (m.contains(QStringLiteral("outlineWidth")))
        accent->outlineWidth = qMax(0.0, m.value(QStringLiteral("outlineWidth")).toDouble());
    if (m.contains(QStringLiteral("outlineColor")))
        accent->outlineColor = QColor(m.value(QStringLiteral("outlineColor")).toString());
    applyTextHighlightPatch(&accent->highlight, m.value(QStringLiteral("highlight")).toMap());
}

void applyWordRolePatch(drift::WordRoleStyle *r, const QVariantMap &m)
{
    if (m.contains(QStringLiteral("colorEnabled")))
        r->colorEnabled = m.value(QStringLiteral("colorEnabled")).toBool();
    if (m.contains(QStringLiteral("color")))
        r->color = QColor(m.value(QStringLiteral("color")).toString());
    if (m.contains(QStringLiteral("scale")))
        r->scale = qBound(0.25, m.value(QStringLiteral("scale")).toDouble(), 4.0);
    if (m.contains(QStringLiteral("weight")))
        r->weight = qBound(0, m.value(QStringLiteral("weight")).toInt(), 1000);
    if (m.contains(QStringLiteral("italic")))
        r->italic = qBound(-1, m.value(QStringLiteral("italic")).toInt(), 1);
    if (m.contains(QStringLiteral("fontFamily")))
        r->fontFamily = m.value(QStringLiteral("fontFamily")).toString();
    if (m.contains(QStringLiteral("strokeEnabled")))
        r->strokeEnabled = m.value(QStringLiteral("strokeEnabled")).toBool();
    if (m.contains(QStringLiteral("strokeColor")))
        r->strokeColor = QColor(m.value(QStringLiteral("strokeColor")).toString());
    if (m.contains(QStringLiteral("strokeWidth")))
        r->strokeWidth = qMax(0.0, m.value(QStringLiteral("strokeWidth")).toDouble());
    if (m.contains(QStringLiteral("emphasisAnimation")))
        r->emphasisAnimation = m.value(QStringLiteral("emphasisAnimation")).toString();
    applyTextHighlightPatch(&r->highlight, m.value(QStringLiteral("highlight")).toMap());
    const QVariantMap u = m.value(QStringLiteral("underline")).toMap();
    if (u.contains(QStringLiteral("enabled")))
        r->underline.enabled = u.value(QStringLiteral("enabled")).toBool();
    if (u.contains(QStringLiteral("color")))
        r->underline.color = QColor(u.value(QStringLiteral("color")).toString());
    if (u.contains(QStringLiteral("width")))
        r->underline.width = qMax(0.0, u.value(QStringLiteral("width")).toDouble());
    if (u.contains(QStringLiteral("offset")))
        r->underline.offset = u.value(QStringLiteral("offset")).toDouble();
    if (u.contains(QStringLiteral("sweep")))
        r->underline.sweep = u.value(QStringLiteral("sweep")).toBool();
}

// Writes the palette out in full the first time a role is edited, so the roles the accent rule
// derived keep their look.
void materializeWordRoles(drift::TextStyle &s)
{
    if (s.roles.size() >= drift::kWordRoleCount)
        return;
    QList<drift::WordRoleStyle> full;
    for (int i = 0; i < drift::kWordRoleCount; ++i)
        full.append(drift::textRoleStyle(s, i));
    s.roles = full;
}

QList<drift::SubtitleCue> subtitleCuesFromViews(const QList<drift::SubtitleCueView> &views)
{
    QList<drift::SubtitleCue> cues;
    cues.reserve(views.size());
    for (const drift::SubtitleCueView &view : views) {
        drift::SubtitleCue cue;
        cue.startUs = drift::secondsToUs(view.start);
        cue.endUs = drift::secondsToUs(view.end);
        cue.text = view.text;
        cue.source = view.source;
        cue.words = drift::cueWordsFromViews(view.words);
        cue.styleId = view.styleId;
        cue.styleOverride = drift::styleOverrideFromEntries(view.styleOverride);
        drift::clampCueWords(cue);
        drift::syncCueWords(cue);
        cues.append(cue);
    }
    drift::sortSubtitleCues(cues);
    return cues;
}

constexpr drift::TimeUs kDefaultSubtitleCueDurationUs = 3 * drift::kUsPerSecond;

// Every key of `source` multiplied by the same gain, tangents included so the curve keeps its shape.
// An empty track is the implicit unity gain.
void writeOffsetVolume(drift::Clip &clip, const drift::Clip &source, double gainDb)
{
    // A drag to the bottom of the line asks for silence, which no finite offset reaches.
    const double factor = gainDb <= -120.0 ? 0.0 : std::pow(10.0, gainDb / 20.0);
    drift::KeyframeTrack<double> out;
    out.setEnabled(source.volume.enabled());
    if (source.volume.hasStaticValue())
        out.setStaticValue(std::clamp(source.volume.staticValue() * factor, 0.0, 2.0));
    else if (!source.volume.isAnimated() && !qFuzzyCompare(factor, 1.0))
        out.setStaticValue(std::clamp(factor, 0.0, 2.0));
    for (auto it = source.volume.keyframes().constBegin(); it != source.volume.keyframes().constEnd(); ++it) {
        drift::Keyframe<double> key = it.value();
        key.value = std::clamp(key.value * factor, 0.0, 2.0);
        key.inDy *= factor;
        key.outDy *= factor;
        out.setKeyframe(it.key(), key);
    }
    clip.volume = out;
}
} // namespace

void AppController::beginPreviewDrag(const QString &undoText)
{
    // A press straight after keyboard nudges would otherwise take their result as its "before"
    // and the nudges would lose their undo step.
    if (m_previewDragAuto)
        commitPreviewDrag();
    m_previewDragBefore = m_project;
    m_previewDragActive = true;
    m_previewDragDirty = false;
    m_previewDragText = undoText.isEmpty() ? tr("Edit clip") : undoText;
    emit previewDragActiveChanged();
}

void AppController::beginImplicitPreviewDrag(const QString &undoText)
{
    if (!m_previewDragActive) {
        beginPreviewDrag(undoText);
        m_previewDragAuto = true;
    }
    if (m_previewDragAuto)
        m_previewAutoCommit->start();
}

void AppController::emitPreviewFrame()
{
    // notifyTracksChanged() also notifies selectedClipDataChanged via connection, and the
    // tracksChanged handler already schedules the composite. No setPlayheadUs here: its
    // refreshFrame() raced the handler's and rendered every edit twice.
    notifyTracksChanged();
}

void AppController::emitPreviewEdit(int trackIndex, int clipIndex, const QStringList &keys)
{
    m_previewDragDirty = true;
    // Multicam refreshes its tiles off tracksChanged, and a batch owes one at its end anyway.
    if (m_multicamActive || m_tracksBatchDepth > 0) {
        emitPreviewFrame();
        return;
    }
    // Only the lazily rebuilt caches are dropped; the timeline models, selectedClipData and
    // every inspector catch up once in commitPreviewDrag. Per-move fan-out of tracksChanged was
    // what made these drags lag.
    m_tracksCacheValid = false;
    m_tracksCache.clear();
    m_durationCacheValid = false;
    m_playback.notifyProjectEdited();
    emit clipPropertiesPreviewed(trackIndex, clipIndex, keys);
}

void AppController::previewSetClipPosition(int trackIndex, int clipIndex, double xPixels, double yPixels)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    beginImplicitPreviewDrag(tr("Move clip"));
    const drift::TimeUs relative = clipRelativeUs(clip, m_playheadUs);
    const bool wroteX = writeKeyframeValue(clip.positionX, relative, xPixels, drift::KeyWrite::Edit, m_recordKeyframes);
    const bool wroteY = writeKeyframeValue(clip.positionY, relative, yPixels, drift::KeyWrite::Edit, m_recordKeyframes);
    if (!wroteX && !wroteY)
        return;

    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("positionX"), QStringLiteral("positionY")});
}

void AppController::previewSetClipScale(int trackIndex, int clipIndex, double scaleX, double scaleY)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    beginImplicitPreviewDrag(tr("Resize clip"));
    const drift::TimeUs relative = clipRelativeUs(clip, m_playheadUs);
    const bool wroteX = writeKeyframeValue(clip.scaleX, relative, scaleX, drift::KeyWrite::Edit, m_recordKeyframes);
    const bool wroteY = writeKeyframeValue(clip.scaleY, relative, scaleY, drift::KeyWrite::Edit, m_recordKeyframes);
    if (!wroteX && !wroteY)
        return;

    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("scaleX"), QStringLiteral("scaleY")});
}

void AppController::previewSetClipPlacement(int trackIndex, int clipIndex, double posX, double posY,
                                            double scaleX, double scaleY)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    beginImplicitPreviewDrag(tr("Transform clip"));
    const drift::TimeUs relative = clipRelativeUs(clip, m_playheadUs);
    // Each channel only keys if it moved: a resize about the centre leaves the position alone.
    bool wrote = false;
    wrote = writeKeyframeValue(clip.positionX, relative, posX, drift::KeyWrite::Edit, m_recordKeyframes) || wrote;
    wrote = writeKeyframeValue(clip.positionY, relative, posY, drift::KeyWrite::Edit, m_recordKeyframes) || wrote;
    wrote = writeKeyframeValue(clip.scaleX, relative, scaleX, drift::KeyWrite::Edit, m_recordKeyframes) || wrote;
    wrote = writeKeyframeValue(clip.scaleY, relative, scaleY, drift::KeyWrite::Edit, m_recordKeyframes) || wrote;
    if (!wrote)
        return;

    emitPreviewEdit(trackIndex, clipIndex,
                    {QStringLiteral("positionX"), QStringLiteral("positionY"), QStringLiteral("scaleX"),
                     QStringLiteral("scaleY")});
}

void AppController::previewSetClipRotation(int trackIndex, int clipIndex, double degrees)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    beginImplicitPreviewDrag(tr("Rotate clip"));
    const drift::TimeUs relative = clipRelativeUs(clip, m_playheadUs);
    if (!writeKeyframeValue(clip.rotation, relative, degrees, drift::KeyWrite::Edit, m_recordKeyframes))
        return;

    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("rotation")});
}

void AppController::previewSetClipAnchor(int trackIndex, int clipIndex, double anchorX, double anchorY,
                                          double posX, double posY)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    beginImplicitPreviewDrag(tr("Move anchor"));
    const drift::TimeUs relative = clipRelativeUs(clip, m_playheadUs);
    // The position compensates the anchor so the clip stays put, so the four go in together or not
    // at all: an anchor key without its position key would move the clip everywhere else.
    const std::pair<drift::KeyframeTrack<double> *, double> writes[] = {
        {&clip.anchorX, anchorX}, {&clip.anchorY, anchorY}, {&clip.positionX, posX}, {&clip.positionY, posY}};
    const drift::ClipLayout layout = drift::clipLayoutAt(clip, relative, QSizeF(m_project.width(), m_project.height()));
    const double current[] = {layout.anchorX, layout.anchorY, layout.posX, layout.posY};
    bool changed = false;
    for (int i = 0; i < 4; ++i)
        changed = changed || qAbs(current[i] - writes[i].second) > 1e-6;
    if (!changed)
        return;
    for (const auto &[track, value] : writes) {
        if (!keyTrackValue(*track, relative, value, drift::KeyWrite::Edit, m_recordKeyframes))
            track->setStaticValue(value);
    }

    emitPreviewEdit(trackIndex, clipIndex,
                    {QStringLiteral("anchorX"), QStringLiteral("anchorY"), QStringLiteral("positionX"),
                     QStringLiteral("positionY")});
}

void AppController::previewSetClipKeyframe(int trackIndex, int clipIndex, const QString &prop,
                                           double atSeconds, double value)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    // Announced under the caller's indices: listeners address the clip they are showing, not
    // the adjustment the write lands on.
    const int announceTrack = trackIndex;
    const int announceClip = clipIndex;
    // "fx.<i>.<param>" addresses the effect stack, which now lives on the adjustment
    // linked to this clip. Transform props are untouched by this.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    beginImplicitPreviewDrag(tr("Edit keyframe"));
    const drift::TimeUs rel = clipRelativeUs(clip, drift::secondsToUs(atSeconds));
    if (!writeClipPropValue(clip, prop, rel, value, drift::KeyWrite::Edit, m_recordKeyframes))
        return;

    QStringList affected = {prop};
    // Linked position keys both axes together: when this edit keyed X, Y gets a key at the same
    // time holding the value it already has there.
    if (m_positionLinked && (prop == QLatin1String("positionX") || prop == QLatin1String("positionY"))) {
        const QString otherProp = (prop == QLatin1String("positionX")) ? QStringLiteral("positionY") : QStringLiteral("positionX");
        const drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop, false);
        drift::KeyframeTrack<double> *otherKt = keyframeTrackForProp(clip, otherProp, false);
        if (kt && otherKt && kt->nearestKeyframe(rel, drift::kKeyframeToleranceUs) >= 0
            && otherKt->nearestKeyframe(rel, drift::kKeyframeToleranceUs) < 0) {
            const double otherVal = propertyValueAt(trackIndex, clipIndex, otherProp,
                                                    drift::usToSeconds(clip.timelineStart + rel), 0.0);
            writeKeyframeValue(*otherKt, rel, otherVal, drift::KeyWrite::Explicit, m_recordKeyframes);
            affected.append(otherProp);
        }
    }

    emitPreviewEdit(announceTrack, announceClip, affected);
}

void AppController::previewSetEffectParam(int trackIndex, int clipIndex, int effectIndex,
                                          const QString &key, double value)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    const int announceTrack = trackIndex;
    const int announceClip = clipIndex;
    // The stack lives on the adjustment linked to this clip, not on the clip.
    if (!redirectToEffectHost(&trackIndex, &clipIndex, drift::AdjustmentKind::VideoEffects,
                              /*create=*/false)) {
        return;
    }

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (effectIndex < 0 || effectIndex >= clip.effects.size())
        return;
    if (key.isEmpty())
        return;

    beginImplicitPreviewDrag(tr("Edit effect"));

    const EffectPresetEntry *def = effectDefForId(clip.effects[effectIndex].catalogId);
    bool asBoolean = false;
    if (def) {
        for (const drift::EffectParamSpec &param : def->meta.parameters) {
            if (param.key == key) {
                asBoolean = param.isBoolean();
                break;
            }
        }
    }
    keyFamilyTrack(clip.effects[effectIndex].paramKeyframes, key, clipRelativeUs(clip, m_playheadUs), value,
                   drift::KeyWrite::Edit, m_recordKeyframes);
    if (asBoolean)
        clip.effects[effectIndex].parameters.insert(key, value > 0.5);
    else
        clip.effects[effectIndex].parameters.insert(key, value);
    emitPreviewEdit(announceTrack, announceClip,
                    {QStringLiteral("fx.%1.%2").arg(effectIndex).arg(key)});
}

void AppController::previewSetEffectEnabled(int trackIndex, int clipIndex, int effectIndex,
                                            bool enabled)
{
    if (!m_previewDragActive || trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    const int announceTrack = trackIndex;
    const int announceClip = clipIndex;
    if (!redirectToEffectHost(&trackIndex, &clipIndex, drift::AdjustmentKind::VideoEffects,
                              /*create=*/false)) {
        return;
    }

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;
    drift::Clip &clip = track.clips[clipIndex];
    if (effectIndex < 0 || effectIndex >= clip.effects.size()
        || clip.effects[effectIndex].enabled == enabled) {
        return;
    }

    clip.effects[effectIndex].enabled = enabled;
    emitPreviewEdit(announceTrack, announceClip,
                    {QStringLiteral("fx.%1.enabled").arg(effectIndex)});
}

QColor AppController::imagePixel(const QImage &image, int x, int y) const
{
    if (!image.valid(x, y))
        return Qt::transparent;
    return image.pixelColor(x, y);
}

void AppController::previewSetClipSpeed(int trackIndex, int clipIndex, double speed)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Video && clip.type != drift::ClipType::Audio
        && clip.type != drift::ClipType::Composite)
        return;

    if (!m_previewDragActive)
        beginPreviewDrag(tr("Speed changed"));

    const drift::Project before = m_project;
    clip.speed = qBound(0.25, speed, drift::kMaxCurveSpeed);
    clip.syncSrcOutFromSpeed(sourceDurationForClip(clip));
    syncLinkedPartnersFrom(m_project, clip);
    drift::retimeLinkedSubtitles(before, m_project);
    emitPreviewFrame();
}

void AppController::previewSetClipFade(int trackIndex, int clipIndex, double fadeInSeconds, double fadeOutSeconds)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    if (!m_previewDragActive)
        beginPreviewDrag(tr("Adjust fade"));

    drift::Clip &clip = track.clips[clipIndex];
    drift::TimeUs fin = qMax<drift::TimeUs>(0, drift::secondsToUs(fadeInSeconds));
    drift::TimeUs fout = qMax<drift::TimeUs>(0, drift::secondsToUs(fadeOutSeconds));
    fin = qMin(fin, clip.timelineDuration);
    fout = qMin(fout, clip.timelineDuration - fin);
    clip.fadeInUs = fin;
    clip.fadeOutUs = fout;
    syncLinkedPartnersFrom(m_project, clip);
    emitPreviewFrame();
}

void AppController::previewOffsetClipVolume(int trackIndex, int clipIndex, double gainDb)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    if (!m_previewDragActive)
        beginPreviewDrag(tr("Adjust volume"));

    drift::Clip &clip = track.clips[clipIndex];
    // Volume is per clip: a linked partner keeps its own level.
    const drift::Clip &original = m_previewDragBefore.tracks().at(trackIndex).clips.at(clipIndex);
    writeOffsetVolume(clip, original, gainDb);
    m_previewDragDirty = true;
    emitPreviewFrame();
}

bool AppController::offsetClipVolume(int trackIndex, int clipIndex, double gainDb)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return false;
    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return false;

    const drift::Project before = m_project;
    drift::Clip &clip = track.clips[clipIndex];
    writeOffsetVolume(clip, before.tracks().at(trackIndex).clips.at(clipIndex), gainDb);
    if (clip.volume == before.tracks().at(trackIndex).clips.at(clipIndex).volume)
        return false;
    pushProjectEdit(before, tr("Adjust volume"));
    finishEdit(tr("Adjust volume"));
    return true;
}

void AppController::previewSetClipMask(int trackIndex, int clipIndex, const drift::MaskView &mask)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    beginImplicitPreviewDrag(tr("Mask changed"));

    writeClipMask(trackIndex, clipIndex, maskFromView(mask));
    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("mask.*")});
}

void AppController::commitPreviewDrag()
{
    if (!m_previewDragActive)
        return;

    m_previewAutoCommit->stop();
    m_previewDragAuto = false;
    m_previewDragActive = false;
    emit previewDragActiveChanged();
    // A press that never moved, or a drag whose every write was refused.
    if (!m_previewDragDirty)
        return;
    m_previewDragDirty = false;

    const QString text = m_previewDragText.isEmpty() ? tr("Edit clip") : m_previewDragText;
    // A drag edits the selected clip in place; when the clip under the selection is the one that
    // was there at the press, nothing about the selection needs announcing.
    const auto selectedId = [this](const drift::Project &project) {
        if (m_selectedTrack < 0 || m_selectedTrack >= project.tracks().size())
            return QString();
        const drift::Track &track = project.tracks().at(m_selectedTrack);
        return m_selectedClip >= 0 && m_selectedClip < track.clips.size() ? track.clips.at(m_selectedClip).id
                                                                          : QString();
    };
    const QString before = selectedId(m_previewDragBefore);
    const QScopedValueRollback quietSelection(m_quietSelection, !before.isEmpty() && before == selectedId(m_project));
    // Same reason as pushProjectEdit: a drag that moved or resized a graded clip must record its
    // pinned adjustments on the clip, or a redo restores them at the old span.
    syncLinkedAdjustments(m_project);
    if (!m_mcpController->undoSuspended()) {
        const QScopedValueRollback quietPush(m_quietUndoPush, true);
        m_undoStack.push(new drift::ProjectSnapshotCommand(&m_project, m_previewDragBefore, m_project, text));
    }
    finishEdit(text);
}

void AppController::beginEditGroup()
{
    if (m_editGroupRevision >= 0)
        return;
    m_editGroupRevision = m_mcpController->revision();
    m_mcpController->beginBatch();
}

bool AppController::endEditGroup(const QString &undoText)
{
    if (m_editGroupRevision < 0)
        return false;
    const bool changed = m_mcpController->revision() != m_editGroupRevision;
    m_editGroupRevision = -1;
    m_mcpController->endBatch(undoText.isEmpty() ? tr("Edit value") : undoText, changed);
    return changed;
}

void AppController::cancelPreviewDrag()
{
    if (!m_previewDragActive)
        return;

    m_previewAutoCommit->stop();
    m_previewDragAuto = false;
    m_previewDragDirty = false;
    const auto transcripts = m_project.transcripts();
    m_project = m_previewDragBefore;
    m_project.setTranscripts(transcripts);
    m_previewDragActive = false;
    emit previewDragActiveChanged();
    emitPreviewFrame();
}

void AppController::setClipStart(int trackIndex, int clipIndex, double start)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    const drift::Project before = m_project;
    drift::Clip &clip = track.clips[clipIndex];
    const drift::TimeUs oldStart = clip.timelineStart;
    clip.timelineStart = drift::resolveClipStart(m_project, track, clipIndex, drift::secondsToUs(start),
                                                 clip.timelineDuration, m_snapEnabled, m_playheadUs,
                                                 extraSnapTargets());
    applyRippleShift(track, clipIndex, clip.timelineStart - oldStart);
    pushProjectEdit(before, tr("Start updated"));
    finishEdit(tr("Start updated"));
}

void AppController::setClipDuration(int trackIndex, int clipIndex, double duration)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    const drift::Project before = m_project;
    drift::Clip &clip = track.clips[clipIndex];
    const drift::TimeUs maxSource = sourceDurationForClip(clip);
    const bool syntheticVisual = isSyntheticTimelineClip(clip.type);
    const drift::TimeUs maxSourceSpan =
        syntheticVisual ? syntheticClipMaxDurationUs()
                        : (clip.reverse ? clip.srcOut : (maxSource > clip.srcIn ? maxSource - clip.srcIn : 0));
    const drift::TimeUs maxDuration =
        syntheticVisual
            ? maxSourceSpan
            : (clip.effectiveSpeed() > 0.0
                   ? static_cast<drift::TimeUs>(
                         llround(static_cast<double>(maxSourceSpan) / clip.effectiveSpeed()))
                   : maxSourceSpan);
    clip.timelineDuration = qBound(drift::minClipDurationUs(m_project.fps()), drift::secondsToUs(duration),
                                   clip.loops() ? syntheticClipMaxDurationUs() : maxDuration);
    if (clip.loops()) {
        // More or fewer passes through the same range.
    } else if (syntheticVisual) {
        syncSyntheticSourceRange(clip);
    } else {
        const drift::TimeUs span = clip.sourceSpanUs();
        if (clip.reverse)
            clip.srcIn = qMax<drift::TimeUs>(0, clip.srcOut - span);
        else
            clip.srcOut = qMin(clip.srcIn + span, maxSource);
    }
    if (editCreatesCompleteOverlap(before, m_project)) {
        m_project = before;
        setLastMessage(tr("A clip can't completely cover another"), QStringLiteral("warning"));
        return;
    }
    pushProjectEdit(before, tr("Duration updated"));
    finishEdit(tr("Duration updated"));
}

// roles: {"<word index>": role}; a role below 0 clears the word back to the style's accent rule.
void AppController::setClipWordRoles(int trackIndex, int clipIndex, const QList<drift::KeyValueEntry> &roles)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Text)
        return;
    QMap<int, int> next = clip.textWordRoles;
    for (const drift::KeyValueEntry &entry : roles) {
        const int role = entry.value.toInt();
        if (role < 0)
            next.remove(entry.key.toInt());
        else
            next.insert(entry.key.toInt(), qMin(role, drift::kWordRoleCount - 1));
    }
    if (next == clip.textWordRoles)
        return;

    const drift::Project before = m_project;
    clip.textWordRoles = next;
    pushProjectEdit(before, tr("Word styles updated"));
    finishEdit(tr("Word styles updated"));
}

void AppController::setClipTextContent(int trackIndex, int clipIndex, const QString &text)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Text)
        return;
    const QString trimmed = text.trimmed();
    if (clip.textContent == trimmed && clip.name == trimmed.left(32))
        return;

    const drift::Project before = m_project;
    clip.textContent = trimmed;
    clip.name = clip.textContent.left(32);
    settleAutoSizedText(clip);
    pushProjectEdit(before, tr("Text updated"));
    finishEdit(tr("Text updated"));
}

void AppController::setClipLabel(int trackIndex, int clipIndex, const QString &label)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    QString trimmed = label.trimmed();
    // A trailing dot would read as a number separator on the copies ("intro..2").
    while (trimmed.endsWith(QLatin1Char('.')))
        trimmed.chop(1);
    if (m_project.tracks().at(trackIndex).clips.at(clipIndex).label == trimmed)
        return;
    const drift::Project before = m_project.detachedCopy();
    m_project.tracks()[trackIndex].clips[clipIndex].label = trimmed;
    pushProjectEdit(before, trimmed.isEmpty() ? tr("Clear clip label") : tr("Label clip"));
    finishEdit(trimmed.isEmpty() ? tr("Clip label cleared") : tr("Clip labelled"));
}

void AppController::setClipName(int trackIndex, int clipIndex, const QString &name)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.name == trimmed)
        return;

    // Clip nests Qt-implicitly-shared maps (keyframes, effects). A plain Project
    // copy can still alias those payloads across undo snapshots; detach first.
    const drift::Project before = m_project.detachedCopy();
    clip.name = trimmed;
    // A composite is named after its sequence everywhere else (the bin, the timeline switcher),
    // so renaming its clip renames the composite itself.
    bool renamedComposite = false;
    if (clip.type == drift::ClipType::Composite && m_assetLibrary) {
        const int assetIndex = m_assetLibrary->indexOfId(clip.assetId);
        renamedComposite = assetIndex >= 0 && m_assetLibrary->setAssetName(assetIndex, trimmed);
    }
    pushProjectEdit(before, tr("Rename clip"));
    finishEdit(tr("Clip renamed"));
    if (renamedComposite)
        emit sequenceTabsChanged();
}

void AppController::commitTextEdit(int trackIndex, int clipIndex, const QString &text)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Text)
        return;

    const QString trimmed = text.trimmed();
    if (m_previewDragActive) {
        clip.textContent = trimmed;
        clip.name = trimmed.left(32);
        settleAutoSizedText(clip);
        m_previewDragDirty = true;
        commitPreviewDrag();
        return;
    }

    if (clip.textContent == trimmed && clip.name == trimmed.left(32))
        return;

    const drift::Project before = m_project;
    clip.textContent = trimmed;
    clip.name = trimmed.left(32);
    settleAutoSizedText(clip);
    pushProjectEdit(before, tr("Text updated"));
    finishEdit(tr("Text updated"));
}

drift::Clip *AppController::inlineEditClip()
{
    return const_cast<drift::Clip *>(std::as_const(*this).inlineEditClip());
}

const drift::Clip *AppController::inlineEditClip() const
{
    if (!m_inlineEdit.active)
        return nullptr;
    const auto &tracks = m_project.tracks();
    if (m_inlineEdit.track >= 0 && m_inlineEdit.track < tracks.size()) {
        const drift::Track &track = tracks.at(m_inlineEdit.track);
        if (m_inlineEdit.clip >= 0 && m_inlineEdit.clip < track.clips.size()
            && track.clips.at(m_inlineEdit.clip).id == m_inlineEdit.clipId)
            return &track.clips.at(m_inlineEdit.clip);
    }
    return nullptr;
}

int AppController::inlineRenderedPos(int modelPos) const
{
    return modelPos >= m_inlineEdit.cursor ? modelPos + int(m_inlineEdit.preedit.size()) : modelPos;
}

int AppController::inlineModelPos(int renderedPos) const
{
    const int at = m_inlineEdit.cursor;
    const int length = int(m_inlineEdit.preedit.size());
    if (renderedPos <= at)
        return renderedPos;
    return renderedPos >= at + length ? renderedPos - length : at;
}

bool AppController::inlineEditLayout(FrameCompositor::TextEditGeometry *geometry, QTransform *toCanvas,
                                     double *scale) const
{
    const drift::Clip *clip = inlineEditClip();
    if (!clip)
        return false;
    // The preview's scale, so the layout is the one already cached for the render.
    *scale = m_playback.previewRenderScale();
    *geometry = FrameCompositor::textEditGeometry(*clip, clip->textContent, m_playheadUs, m_project.width(),
                                                  m_project.height(), *scale);
    if (!geometry->set)
        return false;
    // Block-local render px -> canvas project px: into the layout rect, turned about its centre
    // the way the layer is, then back from render scale.
    const QPointF centre = geometry->boundsRect.center();
    QTransform transform;
    transform.scale(1.0 / *scale, 1.0 / *scale);
    transform.translate(centre.x(), centre.y());
    transform.rotate(geometry->rotation);
    transform.translate(-centre.x(), -centre.y());
    transform.translate(geometry->layoutRect.x(), geometry->layoutRect.y());
    *toCanvas = transform;
    return true;
}

void AppController::beginInlineTextEdit(int trackIndex, int clipIndex)
{
    drift::Clip *clip = textClipAt(trackIndex, clipIndex);
    if (!clip || clip->type != drift::ClipType::Text)
        return;
    if (m_inlineEdit.active)
        endInlineTextEdit(true);

    if (!m_previewDragActive)
        beginPreviewDrag(tr("Edit text"));

    m_inlineEdit = InlineTextEdit{};
    m_inlineEdit.active = true;
    m_inlineEdit.track = trackIndex;
    m_inlineEdit.clip = clipIndex;
    m_inlineEdit.clipId = clip->id;
    m_inlineEdit.original = clip->textContent;
    m_inlineEdit.text = clip->textContent;
    m_inlineEdit.cursor = int(clip->textContent.size());
    if (!m_inlineTextEditing) {
        m_inlineTextEditing = true;
        emit inlineTextEditingChanged();
    }

    FrameCompositor::RenderOptions::TextEditDecor decor;
    decor.clipId = clip->id;
    decor.cursor = m_inlineEdit.cursor;
    m_playback.setTextEditDecor(decor);
    emit inlineEditGeometryChanged();
}

void AppController::updateInlineTextEdit(int trackIndex, int clipIndex, const QString &text, int cursor,
                                         int selStart, int selEnd, const QString &preeditText)
{
    drift::Clip *clip = inlineEditClip();
    if (!clip || trackIndex != m_inlineEdit.track || clipIndex != m_inlineEdit.clip)
        return;

    const int size = int(text.size());
    cursor = qBound(0, cursor, size);
    const bool selected = selStart >= 0 && selEnd >= 0 && selStart != selEnd;
    const int low = selected ? qBound(0, qMin(selStart, selEnd), size) : -1;
    const int high = selected ? qBound(0, qMax(selStart, selEnd), size) : -1;
    selStart = low;
    selEnd = high;
    m_inlineEdit.text = text;
    m_inlineEdit.cursor = cursor;
    m_inlineEdit.selStart = selStart;
    m_inlineEdit.selEnd = selEnd;
    m_inlineEdit.preedit = preeditText;

    // The preedit goes into the rendered text only; the model text stays the editor's.
    const QString rendered = text.left(cursor) + preeditText + text.mid(cursor);
    const bool textChanged = clip->textContent != rendered;
    if (textChanged) {
        clip->textContent = rendered;
        clip->name = rendered.left(32);
    }

    FrameCompositor::RenderOptions::TextEditDecor decor;
    decor.clipId = clip->id;
    decor.cursor = inlineRenderedPos(cursor);
    if (selected) {
        decor.selStart = inlineRenderedPos(selStart);
        decor.selEnd = inlineRenderedPos(selEnd);
    }
    if (!preeditText.isEmpty()) {
        decor.preeditStart = cursor;
        decor.preeditLength = int(preeditText.size());
    }
    // One render: a text change goes out with the project edit, a caret move on its own.
    m_playback.setTextEditDecor(decor, !textChanged);
    if (textChanged)
        emitPreviewFrame();
    emit inlineEditGeometryChanged();
}

void AppController::endInlineTextEdit(bool commit)
{
    if (!m_inlineEdit.active)
        return;

    drift::Clip *clip = inlineEditClip();
    const int track = m_inlineEdit.track;
    const int clipIndex = m_inlineEdit.clip;
    const QString text = m_inlineEdit.text;
    const QString original = m_inlineEdit.original;
    m_inlineEdit = InlineTextEdit{};

    m_playback.setTextEditDecor({}, false);
    if (m_inlineTextEditing) {
        m_inlineTextEditing = false;
        emit inlineTextEditingChanged();
    }

    if (clip && commit && text != original) {
        commitTextEdit(track, clipIndex, text);
    } else if (m_previewDragActive) {
        // Nothing changed or the edit was abandoned: the snapshot taken at the start is the
        // original, and no undo step is pushed.
        cancelPreviewDrag();
    } else if (clip) {
        clip->textContent = original;
        clip->name = original.left(32);
        emitPreviewFrame();
    }
    emit inlineEditGeometryChanged();
}

QList<QPointF> AppController::inlineCaretQuad() const
{
    FrameCompositor::TextEditGeometry geometry;
    QTransform toCanvas;
    double scale = 1.0;
    if (!inlineEditLayout(&geometry, &toCanvas, &scale))
        return {};
    const QRectF caret = drift::text::caretRect(*geometry.set, inlineRenderedPos(m_inlineEdit.cursor));
    if (caret.height() <= 0.0)
        return {};
    // The bar the painter draws: 2 project px or 0.06 em, whichever is wider.
    const double width = qMax(2.0 * scale, 0.06 * geometry.set->paragraph->emPx);
    const QRectF bar(caret.x() - width * 0.5, caret.y(), width, caret.height());
    QList<QPointF> quad;
    for (const QPointF &corner : {bar.topLeft(), bar.topRight(), bar.bottomRight(), bar.bottomLeft()})
        quad.append(toCanvas.map(corner));
    return quad;
}

QList<QPolygonF> AppController::inlineSelectionQuads() const
{
    FrameCompositor::TextEditGeometry geometry;
    QTransform toCanvas;
    double scale = 1.0;
    if (m_inlineEdit.selStart < 0 || !inlineEditLayout(&geometry, &toCanvas, &scale))
        return {};
    QList<QPolygonF> quads;
    for (const QRectF &rect : drift::text::selectionRects(*geometry.set, inlineRenderedPos(m_inlineEdit.selStart),
                                                          inlineRenderedPos(m_inlineEdit.selEnd))) {
        QPolygonF quad;
        for (const QPointF &corner : {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()})
            quad.append(toCanvas.map(corner));
        quads.append(quad);
    }
    return quads;
}

int AppController::inlineHitTest(const QPointF &canvasPoint) const
{
    FrameCompositor::TextEditGeometry geometry;
    QTransform toCanvas;
    double scale = 1.0;
    if (!inlineEditLayout(&geometry, &toCanvas, &scale))
        return m_inlineEdit.cursor;
    bool invertible = false;
    const QTransform toLocal = toCanvas.inverted(&invertible);
    if (!invertible)
        return m_inlineEdit.cursor;
    return inlineModelPos(drift::text::hitTest(*geometry.set, toLocal.map(canvasPoint)));
}

drift::InlineWordView AppController::inlineWordAt(int pos) const
{
    FrameCompositor::TextEditGeometry geometry;
    QTransform toCanvas;
    double scale = 1.0;
    drift::InlineWordView out{pos, pos};
    if (!inlineEditLayout(&geometry, &toCanvas, &scale))
        return out;
    const std::pair<int, int> word = drift::text::wordAt(*geometry.set, inlineRenderedPos(pos));
    out.start = inlineModelPos(word.first);
    out.end = inlineModelPos(word.second);
    return out;
}

int AppController::inlineMoveCaretLines(int pos, int deltaLines)
{
    FrameCompositor::TextEditGeometry geometry;
    QTransform toCanvas;
    double scale = 1.0;
    if (!inlineEditLayout(&geometry, &toCanvas, &scale))
        return pos;
    const int rendered = inlineRenderedPos(pos);
    // Consecutive moves keep the column they started from, as a text field does.
    if (pos != m_inlineEdit.preferredFor)
        m_inlineEdit.preferredX = drift::text::caretRect(*geometry.set, rendered).x();
    const int moved = inlineModelPos(drift::text::lineMoveCaret(*geometry.set, rendered, deltaLines,
                                                                m_inlineEdit.preferredX));
    m_inlineEdit.preferredFor = moved;
    return moved;
}

int AppController::inlineLineEdge(int pos, bool toEnd) const
{
    FrameCompositor::TextEditGeometry geometry;
    QTransform toCanvas;
    double scale = 1.0;
    if (!inlineEditLayout(&geometry, &toCanvas, &scale))
        return pos;
    return inlineModelPos(drift::text::lineEdge(*geometry.set, inlineRenderedPos(pos), toEnd));
}

void AppController::setSubtitleCues(int trackIndex, int clipIndex, const QList<drift::SubtitleCueView> &cues)
{
    QList<drift::SubtitleCue> next = subtitleCuesFromViews(cues);
    if (isValidClipIndex(trackIndex, clipIndex)) {
        for (drift::SubtitleCue &cue : next) {
            for (const drift::SubtitleCue &old : m_project.tracks().at(trackIndex).clips.at(clipIndex).subtitleCues) {
                if (old.startUs == cue.startUs && old.endUs == cue.endUs) {
                    drift::lockEditedCueWords(old.words, cue.words);
                    break;
                }
            }
        }
    }
    commitSubtitleCues(trackIndex, clipIndex, std::move(next), tr("Subtitles updated"));
}

void AppController::commitSubtitleCues(int trackIndex, int clipIndex, QList<drift::SubtitleCue> cues,
                                       const QString &undoText)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Subtitle)
        return;

    const drift::Project before = m_project;
    clip.subtitleCues = std::move(cues);
    drift::refreshSubtitleClipName(clip.name, clip.subtitleCues);
    pushProjectEdit(before, undoText);
    finishEdit(undoText);
}

void AppController::previewSetSubtitleCues(int trackIndex, int clipIndex, const QList<drift::SubtitleCueView> &cues)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Subtitle)
        return;

    if (!m_previewDragActive)
        beginPreviewDrag(tr("Adjust subtitle timing"));

    clip.subtitleCues = subtitleCuesFromViews(cues);
    drift::refreshSubtitleClipName(clip.name, clip.subtitleCues);
    emitPreviewFrame();
}

double AppController::subtitleLocalPlayheadSeconds(int trackIndex, int clipIndex) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return -1.0;

    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return -1.0;

    const drift::Clip &clip = track.clips.at(clipIndex);
    if (clip.type != drift::ClipType::Subtitle || !clip.containsTime(m_playheadUs))
        return -1.0;

    return drift::usToSeconds(m_playheadUs - clip.timelineStart);
}

void AppController::upsertSubtitleCueAtPlayhead(int trackIndex, int clipIndex, const QString &text,
                                                const QVariantList &words)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Subtitle)
        return;

    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return;

    const drift::TimeUs localUs =
        qBound(drift::TimeUs{0}, m_playheadUs - clip.timelineStart, clip.timelineDuration);
    const int existingIndex = drift::subtitleCueIndexAt(clip.subtitleCues, localUs);

    const drift::Project before = m_project;
    if (existingIndex >= 0) {
        drift::SubtitleCue &cue = clip.subtitleCues[existingIndex];
        cue.text = trimmed;
        if (!words.isEmpty()) {
            const QList<drift::CueWord> old = cue.words;
            cue.words = drift::cueWordsFromVariants(words);
            drift::lockEditedCueWords(old, cue.words);
        }
        drift::clampCueWords(cue);
        drift::syncCueWords(cue);
    } else {
        drift::SubtitleCue cue;
        cue.startUs = localUs;

        drift::TimeUs nextStart = clip.timelineDuration;
        for (const drift::SubtitleCue &existing : clip.subtitleCues) {
            if (existing.startUs > localUs)
                nextStart = qMin(nextStart, existing.startUs);
        }
        cue.endUs = qMin(clip.timelineDuration, qMax(localUs + kDefaultSubtitleCueDurationUs, localUs + 1));
        cue.endUs = qMin(cue.endUs, nextStart);
        if (cue.endUs <= cue.startUs)
            cue.endUs = qMin(clip.timelineDuration, cue.startUs + 1);
        cue.text = trimmed;
        cue.words = drift::cueWordsFromVariants(words);
        drift::lockEditedCueWords({}, cue.words);
        drift::clampCueWords(cue);
        drift::syncCueWords(cue);
        clip.subtitleCues.append(cue);
        drift::sortSubtitleCues(clip.subtitleCues);
    }

    drift::refreshSubtitleClipName(clip.name, clip.subtitleCues);
    pushProjectEdit(before, tr("Subtitle cue updated"));
    finishEdit(tr("Subtitle cue updated"));
}

void AppController::seekToSubtitleCue(int trackIndex, int clipIndex, int cueIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    const drift::Clip &clip = track.clips.at(clipIndex);
    if (clip.type != drift::ClipType::Subtitle || cueIndex < 0 || cueIndex >= clip.subtitleCues.size())
        return;

    setPlayheadSeconds(drift::usToSeconds(clip.timelineStart + clip.subtitleCues.at(cueIndex).startUs));
}

FrameCompositor::TextEditGeometry AppController::textGeometryAtPlayhead(const drift::Clip &clip) const
{
    const QString text = !clip.textScript.isEmpty() ? drift::scriptedTextAt(m_project, clip, m_playheadUs).text
        : clip.textContent.isEmpty()                ? clip.name
                                                    : clip.textContent;
    return FrameCompositor::textEditGeometry(clip, text, m_playheadUs, m_project.width(), m_project.height(), 1.0);
}

namespace {

void offsetPosition(drift::KeyframeTrack<double> &track, double delta, double fallback)
{
    if (qFuzzyIsNull(delta))
        return;
    if (track.hasStaticValue())
        track.setStaticValue(track.staticValue() + delta);
    else if (!track.isAnimated())
        track.setStaticValue(fallback + delta);
    for (const drift::TimeUs time : track.keyframes().keys())
        track.keyframeRef(time)->value += delta;
}

} // namespace

// Makes the frame of a text clip that hugs its text the box drawn at the playhead, without moving it.
// The frame is the clip's pivot, and what other clips and tools measure it by.
void AppController::settleAutoSizedText(drift::Clip &clip)
{
    if (clip.type != drift::ClipType::Text || clip.textLayoutMode != drift::TextLayoutMode::AutoSize)
        return;
    const QRectF box = textGeometryAtPlayhead(clip).boundsRect;
    const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_playheadUs - clip.timelineStart);
    const auto layout = drift::clipLayoutAt(clip, relative, QSizeF(m_project.width(), m_project.height()));
    clip.frameW = qMax(1.0, box.width() / qMax(1e-6, qAbs(layout.scaleX)));
    clip.frameH = qMax(1.0, box.height() / qMax(1e-6, qAbs(layout.scaleY)));
    const QPointF moved = box.center() - textGeometryAtPlayhead(clip).boundsRect.center();
    offsetPosition(clip.positionX, moved.x(), m_project.width() * 0.5);
    offsetPosition(clip.positionY, moved.y(), m_project.height() * 0.5);
}

void AppController::setTextLayoutMode(int trackIndex, int clipIndex, const QString &mode)
{
    drift::Clip *clip = textClipAt(trackIndex, clipIndex);
    if (!clip || clip->type != drift::ClipType::Text)
        return;
    const drift::TextLayoutMode next = drift::textLayoutModeFromString(mode);
    const bool modeChanged = clip->textLayoutMode != next;
    const bool upgradeBounds = !clip->textPaddingInsideBounds;
    if (!modeChanged && !upgradeBounds)
        return;

    const drift::Project before = m_project;
    const auto baselineOnCanvas = [&]() {
        const auto geometry = textGeometryAtPlayhead(*clip);
        const auto *paragraph = geometry.set ? geometry.set->paragraph.get() : nullptr;
        const double baseline = paragraph && !paragraph->lineBaseline.isEmpty()
            ? paragraph->lineBaseline.first() : 0.0;
        const QPointF center = geometry.boundsRect.center();
        QTransform transform;
        transform.translate(center.x(), center.y());
        transform.rotate(geometry.rotation);
        transform.translate(-center.x(), -center.y());
        const double alignedEdge = clip->textStyle.align == drift::TextAlign::Left    ? 0.0
                                   : clip->textStyle.align == drift::TextAlign::Right ? geometry.layoutRect.width()
                                                                                      : geometry.layoutRect.width() * 0.5;
        return transform.map(geometry.layoutRect.topLeft() + QPointF(alignedEdge, baseline));
    };
    const QPointF beforeBaseline = baselineOnCanvas();
    if (upgradeBounds && clip->textStyle.boxEnabled) {
        const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_playheadUs - clip->timelineStart);
        const auto layout = drift::clipLayoutAt(*clip, relative, QSizeF(m_project.width(), m_project.height()));
        const double sx = qMax(1e-6, qAbs(layout.scaleX));
        const double sy = qMax(1e-6, qAbs(layout.scaleY));
        const double contentScale = qMin(sx, sy);
        const double left = qMax(0.0, clip->textStyle.boxPaddingInsets().left());
        const double top = qMax(0.0, clip->textStyle.boxPaddingInsets().top());
        const double right = qMax(0.0, clip->textStyle.boxPaddingInsets().right());
        const double bottom = qMax(0.0, clip->textStyle.boxPaddingInsets().bottom());
        clip->frameW = qMax(1.0, clip->frameW + (left + right) * contentScale / sx);
        clip->frameH = qMax(1.0, clip->frameH + (top + bottom) * contentScale / sy);
        offsetPosition(clip->positionX, (right - left) * 0.5 * contentScale, m_project.width() * 0.5);
        offsetPosition(clip->positionY, (bottom - top) * 0.5 * contentScale, m_project.height() * 0.5);
    }
    clip->textPaddingInsideBounds = true;
    if (modeChanged && clip->textLayoutMode == drift::TextLayoutMode::AutoSize) {
        settleAutoSizedText(*clip);
    } else if (modeChanged && next != drift::TextLayoutMode::AutoSize) {
        clip->frameH = textAutoHeight(trackIndex, clipIndex, clip->frameW);
    }
    clip->textLayoutMode = next;
    settleAutoSizedText(*clip);
    const QPointF correction = beforeBaseline - baselineOnCanvas();
    offsetPosition(clip->positionX, correction.x(), m_project.width() * 0.5);
    offsetPosition(clip->positionY, correction.y(), m_project.height() * 0.5);
    pushProjectEdit(before, tr("Change text box mode"));
    finishEdit(tr("Text box mode updated"));
}

void AppController::setTextStyle(int trackIndex, int clipIndex, const drift::TextStyleView &style)
{
    const drift::Clip *clip = textClipAt(trackIndex, clipIndex);
    if (!clip)
        return;
    const QVariantMap patch = textStyleViewPatch(textStyleToView(clip->textStyle, clip->timelineStart), style);
    if (!patch.isEmpty())
        patchTextStyle(trackIndex, clipIndex, patch);
}

void AppController::previewSetTextStyle(int trackIndex, int clipIndex, const drift::TextStyleView &style)
{
    const drift::Clip *clip = textClipAt(trackIndex, clipIndex);
    if (!clip)
        return;
    const QVariantMap patch = textStyleViewPatch(textStyleToView(clip->textStyle, clip->timelineStart), style);
    if (!patch.isEmpty())
        previewPatchTextStyle(trackIndex, clipIndex, patch);
}

void AppController::patchTextStyle(int trackIndex, int clipIndex, const QVariantMap &m)
{
    drift::Clip *clip = textClipAt(trackIndex, clipIndex);
    if (!clip)
        return;

    const drift::Project before = m_project;
    drift::TextStyle &s = clip->textStyle;
    const bool wasSolid = s.solid3d.enabled;
    applyTextStylePatch(s, m);
    tiltNewSolidText(*clip, wasSolid);
    lightNewSolidText(*clip, wasSolid);
    settleAutoSizedText(*clip);
    pushProjectEdit(before, tr("Edit text style"));
    finishEdit(tr("Text style updated"));
}

QString AppController::solid3dFallbackReason(int trackIndex, int clipIndex) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return {};
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return {};
    return FrameCompositor::solid3dFallbackReason(track.clips.at(clipIndex).id);
}

void AppController::setTextRoleKey(int trackIndex, int clipIndex, int role, const QVariantMap &patch)
{
    QVariantMap edit = patch;
    edit.insert(QStringLiteral("role"), role);
    patchTextStyle(trackIndex, clipIndex, QVariantMap{{QStringLiteral("roleEdit"), edit}});
}

void AppController::previewSetTextRoleKey(int trackIndex, int clipIndex, int role, const QVariantMap &patch)
{
    QVariantMap edit = patch;
    edit.insert(QStringLiteral("role"), role);
    previewPatchTextStyle(trackIndex, clipIndex, QVariantMap{{QStringLiteral("roleEdit"), edit}});
}

QList<drift::TextRoleStyleView> AppController::textRoleStyles(int trackIndex, int clipIndex) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return {};
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return {};
    const drift::TextStyle &style = track.clips.at(clipIndex).textStyle;
    QList<drift::TextRoleStyleView> out;
    for (int i = 0; i < drift::kWordRoleCount; ++i) {
        const drift::WordRoleStyle r = drift::textRoleStyle(style, i);
        drift::TextRoleStyleView v;
        v.colorEnabled = r.colorEnabled;
        v.color = r.color.name(QColor::HexArgb);
        v.scale = r.scale;
        v.weight = r.weight;
        v.italic = r.italic;
        v.fontFamily = r.fontFamily;
        v.strokeEnabled = r.strokeEnabled;
        v.strokeColor = r.strokeColor.name(QColor::HexArgb);
        v.strokeWidth = r.strokeWidth;
        v.highlight = textHighlightToView(r.highlight);
        v.underline.enabled = r.underline.enabled;
        v.underline.color = r.underline.color.name(QColor::HexArgb);
        v.underline.width = r.underline.width;
        v.underline.offset = r.underline.offset;
        v.underline.sweep = r.underline.sweep;
        v.emphasisAnimation = r.emphasisAnimation;
        out.append(v);
    }
    return out;
}

void AppController::previewPatchTextStyle(int trackIndex, int clipIndex, const QVariantMap &m)
{
    drift::Clip *clip = textClipAt(trackIndex, clipIndex);
    if (!clip)
        return;
    beginImplicitPreviewDrag(tr("Edit text style"));
    const bool wasSolid = clip->textStyle.solid3d.enabled;
    applyTextStylePatch(clip->textStyle, m);
    lightNewSolidText(*clip, wasSolid);
    settleAutoSizedText(*clip);
    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("style.*")});
}

// The partial patch both the inspector and set_text send: the canonical keys (layers, layer,
// animation, lookId) and, for one release, the flat v6 keys routed onto the well-known layers.
void AppController::applyTextStylePatch(drift::TextStyle &s, const QVariantMap &m)
{
    if (m.contains(QStringLiteral("fontFamily")))
        s.fontFamily = m.value(QStringLiteral("fontFamily")).toString();
    if (m.contains(QStringLiteral("pixelSize")))
        s.pixelSize = qBound(8, m.value(QStringLiteral("pixelSize")).toInt(), 800);
    if (m.contains(QStringLiteral("fontWeight")))
        s.fontWeight = qBound(1, m.value(QStringLiteral("fontWeight")).toInt(), 1000);
    if (m.contains(QStringLiteral("italic")))
        s.italic = m.value(QStringLiteral("italic")).toBool();
    if (m.contains(QStringLiteral("pathBend")))
        s.pathBend = qBound(-100.0, m.value(QStringLiteral("pathBend")).toDouble(), 100.0);
    if (m.contains(QStringLiteral("align")))
        s.align = drift::textAlignFromString(m.value(QStringLiteral("align")).toString());
    if (m.contains(QStringLiteral("valign")))
        s.valign = drift::textVAlignFromString(m.value(QStringLiteral("valign")).toString());
    if (m.contains(QStringLiteral("wordWrap")))
        s.wordWrap = m.value(QStringLiteral("wordWrap")).toBool();
    if (m.contains(QStringLiteral("scroll")))
        s.scroll = drift::textScrollFromString(m.value(QStringLiteral("scroll")).toString());
    if (m.contains(QStringLiteral("scrollEnterOffscreen")))
        s.scrollEnterOffscreen = m.value(QStringLiteral("scrollEnterOffscreen")).toBool();
    if (m.contains(QStringLiteral("scrollExitOffscreen")))
        s.scrollExitOffscreen = m.value(QStringLiteral("scrollExitOffscreen")).toBool();
    if (m.contains(QStringLiteral("lineHeight")))
        s.lineHeight = qBound(0.5, m.value(QStringLiteral("lineHeight")).toDouble(), 4.0);
    if (m.contains(QStringLiteral("letterSpacing")))
        s.letterSpacing = m.value(QStringLiteral("letterSpacing")).toDouble();
    if (m.contains(QStringLiteral("textCase")))
        s.textCase = drift::textCaseFromString(m.value(QStringLiteral("textCase")).toString());
    if (m.contains(QStringLiteral("boxEnabled")))
        s.boxEnabled = m.value(QStringLiteral("boxEnabled")).toBool();
    if (m.contains(QStringLiteral("boxColor")))
        s.boxColor = QColor(m.value(QStringLiteral("boxColor")).toString());
    if (m.contains(QStringLiteral("boxPadding"))) {
        s.boxPadding = qMax(0.0, m.value(QStringLiteral("boxPadding")).toDouble());
        s.boxPaddingLeft = s.boxPaddingTop = s.boxPaddingRight = s.boxPaddingBottom = -1.0;
    }
    if (m.contains(QStringLiteral("boxPaddingLeft")))
        s.boxPaddingLeft = qMax(0.0, m.value(QStringLiteral("boxPaddingLeft")).toDouble());
    if (m.contains(QStringLiteral("boxPaddingTop")))
        s.boxPaddingTop = qMax(0.0, m.value(QStringLiteral("boxPaddingTop")).toDouble());
    if (m.contains(QStringLiteral("boxPaddingRight")))
        s.boxPaddingRight = qMax(0.0, m.value(QStringLiteral("boxPaddingRight")).toDouble());
    if (m.contains(QStringLiteral("boxPaddingBottom")))
        s.boxPaddingBottom = qMax(0.0, m.value(QStringLiteral("boxPaddingBottom")).toDouble());
    if (m.contains(QStringLiteral("boxBorder")))
        applyTextLayerPatch(&s.boxBorder, m.value(QStringLiteral("boxBorder")).toMap());
    if (m.contains(QStringLiteral("boxFrame")))
        s.boxFrame = m.value(QStringLiteral("boxFrame")).toBool();
    if (m.contains(QStringLiteral("boxRadius")))
        s.boxRadius = qMax(0.0, m.value(QStringLiteral("boxRadius")).toDouble());
    if (m.contains(QStringLiteral("underlineEnabled")))
        s.underlineEnabled = m.value(QStringLiteral("underlineEnabled")).toBool();
    if (m.contains(QStringLiteral("underlineColor")))
        s.underlineColor = QColor(m.value(QStringLiteral("underlineColor")).toString());
    if (m.contains(QStringLiteral("underlineWidth")))
        s.underlineWidth = qMax(0.0, m.value(QStringLiteral("underlineWidth")).toDouble());
    if (m.contains(QStringLiteral("underlineOffset")))
        s.underlineOffset = m.value(QStringLiteral("underlineOffset")).toDouble();
    if (m.contains(QStringLiteral("strikethroughEnabled")))
        s.strikethroughEnabled = m.value(QStringLiteral("strikethroughEnabled")).toBool();
    applyTextHighlightPatch(&s.wordHighlight, m.value(QStringLiteral("wordHighlight")).toMap());
    applyWordAccentPatch(&s.accent, m.value(QStringLiteral("accent")).toMap());
    if (m.contains(QStringLiteral("accent")))
        drift::syncAccentRole(s);
    if (m.contains(QStringLiteral("caption"))) {
        QJsonObject caption = drift::captionLayoutToJson(s.caption);
        const QJsonObject patch = QJsonObject::fromVariantMap(m.value(QStringLiteral("caption")).toMap());
        for (auto it = patch.constBegin(); it != patch.constEnd(); ++it)
            caption.insert(it.key(), it.value());
        if (auto layout = drift::captionLayoutFromJson(caption))
            s.caption = std::move(*layout);
    }
    if (m.contains(QStringLiteral("solid3d"))) {
        QJsonObject solid = drift::textSolidToJson(s.solid3d);
        const QJsonObject patch = QJsonObject::fromVariantMap(m.value(QStringLiteral("solid3d")).toMap());
        for (auto it = patch.constBegin(); it != patch.constEnd(); ++it)
            solid.insert(it.key(), it.value());
        if (auto solid3d = drift::textSolidFromJson(solid))
            s.solid3d = std::move(*solid3d);
    }
    if (m.contains(QStringLiteral("roles")))
        if (auto roles = drift::wordRolesFromJson(QJsonArray::fromVariantList(m.value(QStringLiteral("roles")).toList())))
            s.roles = std::move(*roles);
    if (m.contains(QStringLiteral("roleEdit"))) {
        const QVariantMap edit = m.value(QStringLiteral("roleEdit")).toMap();
        const int role = edit.value(QStringLiteral("role")).toInt();
        if (role > drift::kRoleBase && role < drift::kWordRoleCount) {
            materializeWordRoles(s);
            applyWordRolePatch(&s.roles[role], edit);
        }
    }

    // The look: canonical layers first, then the flat v6 keys onto their well-known layers.
    bool lookEdited = applyLayerStackPatch(s.layers, m, drift::solidFillLayer(Qt::white));
    if (m.contains(QStringLiteral("color"))) {
        s.setPrimaryColor(QColor(m.value(QStringLiteral("color")).toString()));
        lookEdited = true;
    }
    if (m.contains(QStringLiteral("fillKind")) || m.contains(QStringLiteral("colorSecondary"))
        || m.contains(QStringLiteral("gradientAngle"))) {
        drift::TextShadingLayer *fill = ensureLegacyLayer(s, drift::TextLayerKind::Fill);
        fill->enabled = true;
        const QString kind = m.value(QStringLiteral("fillKind")).toString();
        if (kind == QLatin1String("solid")) {
            fill->paint.color = s.primaryColor();
            fill->paint.kind = drift::TextPaintKind::Solid;
        } else if (kind == QLatin1String("linearGradient") || kind == QLatin1String("radialGradient")
                   || (kind.isEmpty() && fill->paint.kind == drift::TextPaintKind::Gradient)) {
            const QColor primary = s.primaryColor();
            if (fill->paint.kind != drift::TextPaintKind::Gradient) {
                fill->paint.kind = drift::TextPaintKind::Gradient;
                fill->paint.gradient.stops = {{0.0, primary}, {1.0, QColor(255, 120, 0)}};
            }
            if (!kind.isEmpty())
                fill->paint.gradient.kind = kind == QLatin1String("radialGradient") ? drift::TextGradientKind::Radial
                                                                                    : drift::TextGradientKind::Linear;
            if (m.contains(QStringLiteral("colorSecondary")) && fill->paint.gradient.stops.size() >= 2)
                fill->paint.gradient.stops.last().color = QColor(m.value(QStringLiteral("colorSecondary")).toString());
            if (m.contains(QStringLiteral("gradientAngle")))
                fill->paint.gradient.angle = m.value(QStringLiteral("gradientAngle")).toDouble();
        }
        lookEdited = true;
    }
    if (m.contains(QStringLiteral("outlineEnabled")) || m.contains(QStringLiteral("outlineWidth"))
        || m.contains(QStringLiteral("outlineColor"))) {
        drift::TextShadingLayer *stroke = ensureLegacyLayer(s, drift::TextLayerKind::Stroke);
        if (m.contains(QStringLiteral("outlineEnabled")))
            stroke->enabled = m.value(QStringLiteral("outlineEnabled")).toBool();
        if (m.contains(QStringLiteral("outlineWidth")))
            stroke->width = qMax(0.0, m.value(QStringLiteral("outlineWidth")).toDouble());
        if (m.contains(QStringLiteral("outlineColor")))
            stroke->paint.color = QColor(m.value(QStringLiteral("outlineColor")).toString());
        lookEdited = true;
    }
    if (m.contains(QStringLiteral("shadowEnabled")) || m.contains(QStringLiteral("shadowOffsetX"))
        || m.contains(QStringLiteral("shadowOffsetY")) || m.contains(QStringLiteral("shadowBlur"))
        || m.contains(QStringLiteral("shadowOpacity")) || m.contains(QStringLiteral("shadowColor"))) {
        drift::TextShadingLayer *shadow = ensureLegacyLayer(s, drift::TextLayerKind::Shadow);
        if (m.contains(QStringLiteral("shadowEnabled")))
            shadow->enabled = m.value(QStringLiteral("shadowEnabled")).toBool();
        if (m.contains(QStringLiteral("shadowOffsetX")))
            shadow->offsetX = m.value(QStringLiteral("shadowOffsetX")).toDouble();
        if (m.contains(QStringLiteral("shadowOffsetY")))
            shadow->offsetY = m.value(QStringLiteral("shadowOffsetY")).toDouble();
        if (m.contains(QStringLiteral("shadowBlur")))
            shadow->blur = qMax(0.0, m.value(QStringLiteral("shadowBlur")).toDouble());
        if (m.contains(QStringLiteral("shadowOpacity")))
            shadow->opacity = qBound(0.0, m.value(QStringLiteral("shadowOpacity")).toDouble(), 1.0);
        if (m.contains(QStringLiteral("shadowColor")))
            shadow->paint.color = QColor(m.value(QStringLiteral("shadowColor")).toString());
        lookEdited = true;
    }
    if (m.contains(QStringLiteral("glowEnabled")) || m.contains(QStringLiteral("glowColor"))
        || m.contains(QStringLiteral("glowRadius")) || m.contains(QStringLiteral("glowOpacity"))) {
        drift::TextShadingLayer *glow = ensureLegacyLayer(s, drift::TextLayerKind::Glow);
        if (m.contains(QStringLiteral("glowEnabled")))
            glow->enabled = m.value(QStringLiteral("glowEnabled")).toBool();
        if (m.contains(QStringLiteral("glowColor")))
            glow->paint.color = QColor(m.value(QStringLiteral("glowColor")).toString());
        if (m.contains(QStringLiteral("glowRadius")))
            glow->blur = qMax(0.0, m.value(QStringLiteral("glowRadius")).toDouble());
        if (m.contains(QStringLiteral("glowOpacity")))
            glow->opacity = qBound(0.0, m.value(QStringLiteral("glowOpacity")).toDouble(), 1.0);
        lookEdited = true;
    }
    if (m.contains(QStringLiteral("lookId")) && m.value(QStringLiteral("lookId")).toString().isEmpty()) {
        s.lookId.clear();
        s.lookParams.clear();
    } else if (lookEdited) {
        s.lookId.clear();
        s.lookParams.clear();
    }
    // Layer keyframes whose layer is gone.
    for (auto it = s.keyframes.begin(); it != s.keyframes.end();) {
        if (drift::textKeyframeCanonicalKey(it.key(), s).isEmpty())
            it = s.keyframes.erase(it);
        else
            ++it;
    }

    if (m.contains(QStringLiteral("animation")))
        applyTextAnimationSetPatch(&s.animation, m.value(QStringLiteral("animation")).toMap());
    applyLegacyTextAnimationPatch(&s.animation, QStringLiteral("animIn"), m.value(QStringLiteral("animIn")).toMap());
    applyLegacyTextAnimationPatch(&s.animation, QStringLiteral("animOut"), m.value(QStringLiteral("animOut")).toMap());

    // Keep the originating preset so the inspector can show changes and update matching clips.
}

namespace {
QStringList styleEffectIds(const drift::TextPreset &preset)
{
    QStringList ids;
    for (const drift::TextPresetEffect &effect : preset.effects)
        ids.append(effect.id);
    return ids;
}
} // namespace

void AppController::applyTextPreset(int trackIndex, int clipIndex, const QString &presetId)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Text && clip.type != drift::ClipType::Subtitle)
        return;

    const std::optional<drift::TextPreset> preset = drift::textPresetForId(presetId);
    if (!preset)
        return;

    const drift::Project before = m_project;
    // Scrolling is motion, not look: a credits roll keeps rolling when its font changes.
    const drift::TextStyle old = clip.textStyle;
    clip.textStyle = preset->style;
    clip.textStyle.packId = presetId;
    clip.textStyle.presetStyleFingerprint = drift::textPresetStyleFingerprint(clip.textStyle);
    clip.textStyle.scroll = old.scroll;
    clip.textStyle.scrollEnterOffscreen = old.scrollEnterOffscreen;
    clip.textStyle.scrollExitOffscreen = old.scrollExitOffscreen;
    tiltNewSolidText(clip, old.solid3d.enabled);
    lightNewSolidText(clip, old.solid3d.enabled);
    settleAutoSizedText(clip);
    // May insert a lane, which invalidates `clip`.
    const QStringList missing = replaceStyleEffects(clip.id, preset->effects);
    pushProjectEdit(before, tr("Apply text preset"));
    finishEdit(tr("Text preset applied"));
    warnMissingStyleEffects(missing);
}

QList<drift::TextPresetView> AppController::textPresets() const
{
    QList<drift::TextPresetView> out;
    for (const drift::TextPreset &preset : drift::textPresets()) {
        if (preset.category == QLatin1String("caption"))
            continue;
        out.append({preset.id, preset.label, preset.sampleText, textStyleToView(preset.style, 0),
                    styleEffectIds(preset)});
    }
    return out;
}

QList<drift::TextPresetView> AppController::userTextPresets() const
{
    QList<drift::TextPresetView> out;
    for (const drift::TextPreset &preset : drift::TextPresetStore::instance().presets())
        out.append({preset.id, preset.label, QString(), textStyleToView(preset.style, 0), styleEffectIds(preset)});
    return out;
}

QString AppController::saveTextStyleAsPreset(int trackIndex, int clipIndex, const QString &label)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return {};

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return {};

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Text && clip.type != drift::ClipType::Subtitle)
        return {};

    // The card's thumbnail draws this, so the user's own words make the preset recognisable at a
    // glance. Long lines would render as a wall of tiny glyphs, hence the clamp.
    QString sample = clip.textContent.simplified();
    const QStringList words = sample.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.size() > 4)
        sample = words.mid(0, 4).join(QLatin1Char(' '));

    // Only what a style put there: the user's own effects are the clip's, not part of its style.
    QList<drift::TextPresetEffect> styleEffects;
    if (const drift::Clip *host = effectHostClip(trackIndex, clipIndex, drift::AdjustmentKind::VideoEffects)) {
        for (const drift::Effect &effect : host->effects) {
            if (effect.fromStyle)
                styleEffects.append({effect.catalogId, effect.parameters});
        }
    }

    const QString presetId =
        drift::TextPresetStore::instance().add(label, clip.textStyle, sample, styleEffects);
    if (presetId.isEmpty()) {
        setLastMessage(tr("Could not save the text style"), QStringLiteral("error"));
        return {};
    }
    emit userTextPresetsChanged();

    // Point the clip at the style it just minted, so the inspector's picker shows the new name
    // instead of continuing to read "Custom".
    const drift::Project before = m_project;
    clip.textStyle.packId = presetId;
    clip.textStyle.presetStyleFingerprint = drift::textPresetStyleFingerprint(clip.textStyle);
    pushProjectEdit(before, tr("Save text style"));
    finishEdit(tr("Text style saved"));
    return presetId;
}

bool AppController::renameUserTextPreset(const QString &presetId, const QString &label)
{
    if (!drift::TextPresetStore::instance().rename(presetId, label)) {
        setLastMessage(tr("Could not rename the text style"), QStringLiteral("error"));
        return false;
    }
    emit userTextPresetsChanged();
    setLastMessage(tr("Text style renamed"), QStringLiteral("success"));
    return true;
}

bool AppController::deleteUserTextPreset(const QString &presetId)
{
    // Clips keep their style; only the library entry goes, so a dangling packId just reads as
    // "Custom" in the picker.
    if (!drift::TextPresetStore::instance().remove(presetId)) {
        setLastMessage(tr("Could not delete the text style"), QStringLiteral("error"));
        return false;
    }
    emit userTextPresetsChanged();
    setLastMessage(tr("Text style deleted"), QStringLiteral("success"));
    return true;
}

bool AppController::exportUserTextPreset(const QString &presetId, const QUrl &fileUrl)
{
#ifdef Q_OS_ANDROID
    if (AndroidUri::isContentUri(fileUrl)) {
        const QString tmp = QDir::temp().filePath(QStringLiteral("drift-text-preset.json"));
        if (!drift::TextPresetStore::instance().exportToFile(presetId, tmp)) {
            setLastMessage(tr("Could not export the text style"), QStringLiteral("error"));
            return false;
        }
        QFile src(tmp);
        std::unique_ptr<QFile> sink = AndroidUri::openForWrite(fileUrl);
        if (!sink || !src.open(QIODevice::ReadOnly) || sink->write(src.readAll()) < 0) {
            setLastMessage(tr("Could not export the text style"), QStringLiteral("error"));
            return false;
        }
        QFile::remove(tmp);
        setLastMessage(tr("Text style exported"), QStringLiteral("success"));
        return true;
    }
#endif
    const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    if (path.isEmpty())
        return false;
    if (!drift::TextPresetStore::instance().exportToFile(presetId, path)) {
        setLastMessage(tr("Could not export the text style"), QStringLiteral("error"));
        return false;
    }
    setLastMessage(tr("Text style exported"), QStringLiteral("success"));
    return true;
}

bool AppController::importUserTextPreset(const QUrl &fileUrl)
{
#ifdef Q_OS_ANDROID
    if (AndroidUri::isContentUri(fileUrl)) {
        std::unique_ptr<QFile> src = AndroidUri::openForRead(fileUrl);
        if (!src) {
            setLastMessage(tr("Could not import the text style"), QStringLiteral("error"));
            return false;
        }
        const QString tmp = QDir::temp().filePath(QStringLiteral("drift-text-preset-import.json"));
        QFile dst(tmp);
        if (!dst.open(QIODevice::WriteOnly) || dst.write(src->readAll()) < 0) {
            setLastMessage(tr("Could not import the text style"), QStringLiteral("error"));
            return false;
        }
        dst.close();
        const QString id = drift::TextPresetStore::instance().importFromFile(tmp);
        QFile::remove(tmp);
        if (id.isEmpty()) {
            setLastMessage(tr("Could not import the text style"), QStringLiteral("error"));
            return false;
        }
        emit userTextPresetsChanged();
        setLastMessage(tr("Text style imported"), QStringLiteral("success"));
        return true;
    }
#endif
    const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    if (path.isEmpty())
        return false;
    if (drift::TextPresetStore::instance().importFromFile(path).isEmpty()) {
        setLastMessage(tr("Could not import the text style"), QStringLiteral("error"));
        return false;
    }
    emit userTextPresetsChanged();
    setLastMessage(tr("Text style imported"), QStringLiteral("success"));
    return true;
}

QList<drift::FontCategoryView> AppController::fontCategories() const
{
    QList<drift::FontCategoryView> out;
    for (const auto &category : ::fontCategories())
        out.append({category.first, category.second});
    return out;
}

QList<drift::FontFamilyView> AppController::fontCatalog() const
{
    QList<drift::FontFamilyView> out;
    QMap<QString, QString> labels;
    for (const auto &category : ::fontCategories())
        labels.insert(category.first, category.second);

    for (const FontFamilyEntry &entry : ::fontCatalog())
        out.append({entry.id, entry.family, entry.qtFamily, entry.category,
                    labels.value(entry.category, entry.category), entry.weights(), entry.hasItalic(),
                    fontVariableWeight(entry.family)});
    return out;
}

QStringList AppController::systemFontFamilies() const
{
    static QStringList cached;
    static bool ready = false;
    if (!ready) {
        for (const QString &family : ::systemFontFamilies()) {
            if (!::fontFamilyForName(family))
                cached.append(family);
        }
        ready = true;
    }
    return cached;
}

QStringList AppController::userFonts() const
{
    return ::userFontFamilies();
}

drift::FontVariableWeight AppController::fontVariableWeight(const QString &family) const
{
    const FontWeightRange range = fontWeightRange(family);
    if (!range.variable)
        return {};
    return {true, range.min, range.max, range.def};
}

QStringList AppController::importFontFile(const QUrl &fileUrl)
{
    QString path;
    std::unique_ptr<QTemporaryDir> staging;
#ifdef Q_OS_ANDROID
    if (AndroidUri::isContentUri(fileUrl)) {
        std::unique_ptr<QFile> src = AndroidUri::openForRead(fileUrl);
        staging = std::make_unique<QTemporaryDir>();
        const QString name = QFileInfo(AndroidUri::displayName(fileUrl)).fileName();
        QFile dst(staging->filePath(name));
        if (!src || !staging->isValid() || name.isEmpty() || !dst.open(QIODevice::WriteOnly)
            || dst.write(src->readAll()) < 0) {
            setLastMessage(tr("Could not import the font"), QStringLiteral("error"));
            return {};
        }
        dst.close();
        path = dst.fileName();
    } else
#endif
    {
        path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    }
    if (path.isEmpty())
        return {};

    const auto imported = ::importUserFontFile(path);
    const QStringList families = imported.value_or(QStringList());
    if (families.isEmpty()) {
        setLastMessage(!imported && !imported.error().isEmpty() ? imported.error() : tr("Could not import the font"),
                       QStringLiteral("error"));
        return {};
    }
    drift::text::clearLayoutCache();
#ifdef DRIFT_WITH_SKIA
    drift::skia::clearTextGeometryCache();
#endif
    emitPreviewFrame();
    emit userFontsChanged();
    setLastMessage(tr("Added %1").arg(families.join(QStringLiteral(", "))), QStringLiteral("success"));
    return families;
}

bool AppController::removeUserFont(const QString &family)
{
    if (!::removeUserFont(family))
        return false;
    drift::text::clearLayoutCache();
#ifdef DRIFT_WITH_SKIA
    drift::skia::clearTextGeometryCache();
#endif
    emitPreviewFrame();
    emit userFontsChanged();
    setLastMessage(tr("Removed %1").arg(family), QStringLiteral("success"));
    return true;
}

void AppController::previewSetTextRect(int trackIndex, int clipIndex, double posX, double posY,
                                       double frameW, double frameH)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Text && clip.type != drift::ClipType::Subtitle)
        return;

    // The frame is the wrap box and is not keyframed, so it is always applied; the position
    // follows the same edit rule as previewSetClipPlacement. Glyph size is not touched.
    beginImplicitPreviewDrag(tr("Resize text"));
    const drift::TimeUs relative = clipRelativeUs(clip, m_playheadUs);
    bool wrote = false;
    wrote = writeKeyframeValue(clip.positionX, relative, posX, drift::KeyWrite::Edit, m_recordKeyframes) || wrote;
    wrote = writeKeyframeValue(clip.positionY, relative, posY, drift::KeyWrite::Edit, m_recordKeyframes) || wrote;

    // A width of the user's own is one to wrap at.
    if (clip.textLayoutMode == drift::TextLayoutMode::AutoSize) {
        clip.textLayoutMode = drift::TextLayoutMode::AutoHeight;
        wrote = true;
    }
    const double nextW = qMax(1.0, frameW);
    const double nextH = qMax(1.0, frameH);
    if (clip.frameW != nextW || clip.frameH != nextH) {
        clip.frameW = nextW;
        clip.frameH = nextH;
        wrote = true;
    }
    if (!wrote)
        return;

    emitPreviewEdit(trackIndex, clipIndex,
                    {QStringLiteral("positionX"), QStringLiteral("positionY"), QStringLiteral("frameW"),
                     QStringLiteral("frameH")});
}

double AppController::textAutoHeight(int trackIndex, int clipIndex, double widthPixels) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return 1.0;
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return 1.0;
    const drift::Clip &clip = track.clips.at(clipIndex);
    if (clip.type != drift::ClipType::Text)
        return 1.0;
    const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_playheadUs - clip.timelineStart);
    const drift::TextStyle style = clip.textStyle.isAnimated() ? clip.textStyle.resolvedAt(relative)
                                                               : clip.textStyle;
    const QString renderedText = clip.textContent.isEmpty() ? clip.name : clip.textContent;
    const auto layout = drift::clipLayoutAt(clip, relative, QSizeF(m_project.width(), m_project.height()));
    const double sx = qMax(1e-6, qAbs(layout.scaleX));
    const double sy = qMax(1e-6, qAbs(layout.scaleY));
    return drift::text::naturalTextBoxSize(renderedText, style, qMax(1.0, widthPixels) * sx,
        clip.textPaddingInsideBounds, qMin(sx, sy), drift::text::wordMarksFromRoles(clip.textWordRoles)).height() / sy;
}

namespace {

bool usesTextPreset(const drift::Clip &clip, const QString &presetId)
{
    return (clip.type == drift::ClipType::Text || clip.type == drift::ClipType::Subtitle)
           && clip.textStyle.packId == presetId;
}

void copySavedLook(drift::Clip &clip, const drift::TextStyle &look, const QString &fingerprint)
{
    drift::TextStyle next = look;
    next.packId = clip.textStyle.packId;
    next.presetStyleFingerprint = fingerprint;
    next.keyframes = clip.textStyle.keyframes;
    next.scroll = clip.textStyle.scroll;
    next.scrollEnterOffscreen = clip.textStyle.scrollEnterOffscreen;
    next.scrollExitOffscreen = clip.textStyle.scrollExitOffscreen;
    const bool wasSolid = clip.textStyle.solid3d.enabled;
    clip.textStyle = std::move(next);
    lightNewSolidText(clip, wasSolid);
}

struct PresetTargetCounts
{
    int update = 0;
    int local = 0;
};

PresetTargetCounts applyLookToReferences(drift::Project &project, const drift::TextPreset &previous,
                                        const drift::TextStyle &look, const QString &sourceId,
                                        bool skipLocalChanges)
{
    const QString previousFingerprint = drift::textPresetStyleFingerprint(previous.style);
    const QString nextFingerprint = drift::textPresetStyleFingerprint(look);
    PresetTargetCounts counts;
    project.forEachTrackList([&](QList<drift::Track> &tracks) {
        for (drift::Track &track : tracks) {
            for (drift::Clip &clip : track.clips) {
                if (clip.id == sourceId || !usesTextPreset(clip, previous.id))
                    continue;
                const auto state = drift::textPresetReferenceState(clip.textStyle, previous,
                                                                  previousFingerprint);
                if (skipLocalChanges && state == drift::TextPresetReferenceState::Modified) {
                    ++counts.local;
                    continue;
                }
                if (drift::textPresetStyleFingerprint(clip.textStyle) == nextFingerprint)
                    continue;
                copySavedLook(clip, look, nextFingerprint);
                ++counts.update;
            }
        }
    });
    return counts;
}

} // namespace

QVariantMap AppController::textPresetStatus(int trackIndex, int clipIndex) const
{
    const drift::Clip *clip = textClipAt(trackIndex, clipIndex);
    if (!clip)
        return {};
    const auto preset = drift::textPresetForId(clip->textStyle.packId);
    if (!preset)
        return {};
    const auto state = drift::textPresetReferenceState(clip->textStyle, *preset,
                                                      drift::textPresetStyleFingerprint(preset->style));
    return {{QStringLiteral("id"), preset->id},
            {QStringLiteral("label"), preset->label},
            {QStringLiteral("hasOrigin"), true},
            {QStringLiteral("isUser"), drift::isUserTextPresetId(preset->id)},
            {QStringLiteral("modified"), state == drift::TextPresetReferenceState::Modified},
            {QStringLiteral("outdated"), state == drift::TextPresetReferenceState::Outdated}};
}

QVariantMap AppController::textPresetTargets(const QString &id, int trackIndex, int clipIndex) const
{
    const auto preset = drift::TextPresetStore::instance().presetForId(id);
    if (!preset)
        return {};
    const drift::Clip *source = textClipAt(trackIndex, clipIndex);
    const QString oldFingerprint = drift::textPresetStyleFingerprint(preset->style);
    const QString nextFingerprint = source ? drift::textPresetStyleFingerprint(source->textStyle)
                                          : oldFingerprint;
    PresetTargetCounts counts;
    m_project.forEachTrackList([&](const QList<drift::Track> &tracks) {
        for (const drift::Track &track : tracks) {
            for (const drift::Clip &clip : track.clips) {
                if (&clip == source || !usesTextPreset(clip, id))
                    continue;
                const auto state = drift::textPresetReferenceState(clip.textStyle, *preset, oldFingerprint);
                if (state == drift::TextPresetReferenceState::Modified)
                    ++counts.local;
                else if (drift::textPresetStyleFingerprint(clip.textStyle) != nextFingerprint)
                    ++counts.update;
            }
        }
    });
    return {{QStringLiteral("label"), preset->label},
            {QStringLiteral("matchingCount"), counts.update},
            {QStringLiteral("modifiedCount"), counts.local}};
}

QVariantMap AppController::applySavedTextPreset(const QString &id, bool skipLocalChanges)
{
    const auto preset = drift::TextPresetStore::instance().presetForId(id);
    if (!preset)
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("This is not a saved style")}};
    const drift::Project before = m_project;
    const auto counts = applyLookToReferences(m_project, *preset, preset->style, {}, skipLocalChanges);
    if (counts.update > 0) {
        pushProjectEdit(before, tr("Apply saved text style"));
        finishEdit(tr("Text style applied"));
    }
    return {{QStringLiteral("ok"), true},
            {QStringLiteral("updatedCount"), counts.update},
            {QStringLiteral("preservedCount"), counts.local}};
}

bool AppController::refreshTextStyle(int trackIndex, int clipIndex, bool resetLocalChanges)
{
    drift::Clip *clip = textClipAt(trackIndex, clipIndex);
    if (!clip)
        return false;
    const auto preset = drift::textPresetForId(clip->textStyle.packId);
    if (!preset)
        return false;
    const QString latest = drift::textPresetStyleFingerprint(preset->style);
    const auto state = drift::textPresetReferenceState(clip->textStyle, *preset, latest);
    if (state == drift::TextPresetReferenceState::Current
        || (!resetLocalChanges && state == drift::TextPresetReferenceState::Modified))
        return false;

    const drift::Project before = m_project;
    // The snapshot shares the track storage; get a writable pointer after copying it.
    clip = textClipAt(trackIndex, clipIndex);
    copySavedLook(*clip, preset->style, latest);
    pushProjectEdit(before, resetLocalChanges ? tr("Reset to saved text style") : tr("Update text style"));
    finishEdit(tr("Text style applied"));
    return true;
}

QVariantMap AppController::updateTextStylePreset(int trackIndex, int clipIndex, const QString &scope)
{
    if (scope != QLatin1String("matching") && scope != QLatin1String("all")
        && scope != QLatin1String("preset"))
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("Unknown update scope")}};
    const drift::Clip *source = textClipAt(trackIndex, clipIndex);
    if (!source)
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("No text element selected")}};

    const QString sourceId = source->id;
    const QString presetId = source->textStyle.packId;
    const auto previous = drift::TextPresetStore::instance().presetForId(presetId);
    if (!previous)
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("This is not a saved style")}};

    const drift::TextStyle savedStyle = drift::savedTextPresetStyle(source->textStyle);
    if (!drift::TextPresetStore::instance().update(presetId, savedStyle)) {
        setLastMessage(tr("Could not update the text style"), QStringLiteral("error"));
        return {{QStringLiteral("ok"), false},
                {QStringLiteral("error"), tr("Could not update the text style")}};
    }

    const drift::Project before = m_project;
    textClipAt(trackIndex, clipIndex)->textStyle.presetStyleFingerprint
        = drift::textPresetStyleFingerprint(savedStyle);
    const auto counts = scope == QLatin1String("preset")
        ? PresetTargetCounts{}
        : applyLookToReferences(m_project, *previous, savedStyle, sourceId, scope == QLatin1String("matching"));

    emit userTextPresetsChanged();
    pushProjectEdit(before, tr("Update text style"));
    finishEdit(tr("Text style updated"));
    return {{QStringLiteral("ok"), true},
            {QStringLiteral("updatedCount"), counts.update},
            {QStringLiteral("preservedCount"), counts.local}};
}

void AppController::setClipBlendMode(int trackIndex, int clipIndex, const QString &mode)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    const drift::BlendMode next = drift::blendModeFromString(mode);
    if (track.clips[clipIndex].blendMode == next)
        return;

    const drift::Project before = m_project;
    track.clips[clipIndex].blendMode = next;
    pushProjectEdit(before, tr("Blend mode changed"));
    finishEdit(tr("Blend mode updated"));
}

bool AppController::setClipPreservePitch(int trackIndex, int clipIndex, bool preservePitch)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;

    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (clip.type != drift::ClipType::Audio && clip.type != drift::ClipType::Video)
        return false;
    if (clip.preservePitch == preservePitch)
        return true;

    const drift::Project before = m_project;
    clip.preservePitch = preservePitch;
    pushProjectEdit(before, tr("Preserve pitch changed"));
    finishEdit(tr("Preserve pitch changed"));
    return true;
}

bool AppController::setClipSpeed(int trackIndex, int clipIndex, double speed)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return false;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return false;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Video && clip.type != drift::ClipType::Audio
        && clip.type != drift::ClipType::Composite)
        return false;

    const drift::Project before = m_project;
    clip.speed = qBound(0.25, speed, drift::kMaxCurveSpeed);
    clip.syncSrcOutFromSpeed(sourceDurationForClip(clip));
    syncLinkedPartnersFrom(m_project, clip);
    drift::retimeLinkedSubtitles(before, m_project);
    pushProjectEdit(before, tr("Speed changed"));
    finishEdit(tr("Clip speed updated"));
    return true;
}

void AppController::setClipReverse(int trackIndex, int clipIndex, bool reverse)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type != drift::ClipType::Video && clip.type != drift::ClipType::Audio)
        return;
    if (clip.reverse == reverse)
        return;

    const drift::Project before = m_project;
    clip.reverse = reverse;
    drift::retimeLinkedSubtitles(before, m_project);
    pushProjectEdit(before, reverse ? tr("Reverse on") : tr("Reverse off"));
    finishEdit(reverse ? tr("Clip reversed") : tr("Clip forward"));
}

bool AppController::setClipLoop(int trackIndex, int clipIndex, bool loop)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (clip.type != drift::ClipType::Video && clip.type != drift::ClipType::Audio)
        return false;
    if (clip.loop == loop)
        return true;
    if (loop && clip.hasSpeedCurve()) {
        setLastMessage(tr("A clip with a speed ramp can't loop"), QStringLiteral("warning"));
        return false;
    }

    const drift::Project before = m_project;
    clip.loop = loop;
    if (!loop) {
        // Back to a plain clip: at most one pass of the range, starting at its head, so the
        // duration is derived from the range again.
        clip.loopOffsetUs = 0;
        clip.timelineDuration = qMin(clip.timelineDuration, clip.loopPeriodUs());
        const drift::TimeUs span = qMin(clip.sourceSpanUs(), clip.srcOut - clip.srcIn);
        if (clip.reverse)
            clip.srcIn = clip.srcOut - span;
        else
            clip.srcOut = clip.srcIn + span;
    }
    syncLinkedPartnersFrom(m_project, clip);
    pushProjectEdit(before, loop ? tr("Loop on") : tr("Loop off"));
    finishEdit(loop ? tr("Clip looping") : tr("Clip not looping"));
    return true;
}

void AppController::requestClipReverse(int trackIndex, int clipIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    const drift::Clip clip = track.clips.at(clipIndex);
    const bool needsRender =
        clip.type == drift::ClipType::Video && !clip.path.isEmpty() && clip.srcOut > clip.srcIn
        && drift::ReverseProxyCache::instance()
               .lookup(clip.path, clip.srcIn, clip.srcOut, nullptr)
               .isEmpty();
    if (!needsRender) {
        setClipReverse(trackIndex, clipIndex, true);
        return;
    }

    emit reverseConfirmRequested(trackIndex, clipIndex,
                                 drift::usToSeconds(clip.srcOut - clip.srcIn));
}

void AppController::applyClipReverse(int trackIndex, int clipIndex)
{
    if (m_reverseRendering) {
        setLastMessage(tr("A clip is already being reversed"), QStringLiteral("warning"));
        return;
    }
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    // By value: setClipReverse below runs a full edit cycle, and reading the clip back out of the
    // project afterwards would mean trusting indices across it.
    const drift::Clip clip = track.clips.at(clipIndex);
    const drift::TimeUs sourceDuration = sourceDurationForClip(clip);

    setClipReverse(trackIndex, clipIndex, true);

    // Audio reverses by flipping decoded blocks, which is already cheap. Only video pays the
    // per-frame keyframe seek a proxy exists to avoid.
    if (clip.type != drift::ClipType::Video || clip.path.isEmpty() || clip.srcOut <= clip.srcIn)
        return;
    if (!drift::ReverseProxyCache::instance()
             .lookup(clip.path, clip.srcIn, clip.srcOut, nullptr)
             .isEmpty())
        return;

    // Padding either side so ordinary trim-handle nudges stay inside the rendered range instead
    // of dropping the clip back onto the live path.
    constexpr drift::TimeUs kPadUs = 2 * drift::kUsPerSecond;
    drift::TimeUs coverIn = qMax<drift::TimeUs>(0, clip.srcIn - kPadUs);
    drift::TimeUs coverOut = clip.srcOut + kPadUs;
    if (sourceDuration > 0)
        coverOut = qMin(coverOut, sourceDuration);
    coverOut = qMax(coverOut, clip.srcOut);

    // Whole milliseconds, rounded outward, because the range is the rendered file's name and the
    // render must match it exactly for the file to be found again by name alone.
    coverIn = coverIn / 1000 * 1000;
    coverOut = (coverOut + 999) / 1000 * 1000;

    startReverseRender(clip.path, coverIn, coverOut);
}

void AppController::startReverseRender(const QString &sourcePath, drift::TimeUs coverInUs,
                                       drift::TimeUs coverOutUs)
{
    m_reverseCancel.storeRelaxed(0);
    m_reverseProgress = 0.0;
    emit reverseRenderProgressChanged();
    m_reverseStatus = QStringLiteral("Getting ready…");
    emit reverseRenderStatusChanged();
    m_reverseRendering = true;
    emit reverseRenderingChanged();

    // Playback deliberately keeps running: renderReversed opens its own demuxer rather than
    // driving the shared decode pool, so the clip stays watchable (on the slow path) meanwhile.
    const drift::ProxyLocation mode = m_assetLibrary ? m_assetLibrary->proxyLocation() : drift::ProxyLocation::Beside;
    const QString chosenFolder = m_assetLibrary ? m_assetLibrary->proxyFolder() : QString();
    (void)QtConcurrent::run([this, sourcePath, coverInUs, coverOutUs, mode, chosenFolder]() {
        auto setProgress = [this](double fraction, const QString &status) {
            QMetaObject::invokeMethod(
                this,
                [this, fraction, status]() {
                    m_reverseProgress = fraction;
                    emit reverseRenderProgressChanged();
                    if (!status.isEmpty() && status != m_reverseStatus) {
                        m_reverseStatus = status;
                        emit reverseRenderStatusChanged();
                    }
                },
                Qt::QueuedConnection);
        };

        auto finish = [this, sourcePath, coverInUs, coverOutUs, chosenFolder](
                          bool ok, const QString &message, const QString &proxyPath,
                          const drift::ProxyTarget &target) {
            const bool beside = target.where != drift::ProxyTarget::Where::Cache; // a sidecar file
            QMetaObject::invokeMethod(
                this,
                [this, ok, message, proxyPath, beside, target, chosenFolder, sourcePath, coverInUs,
                 coverOutUs]() {
                    m_reverseRendering = false;
                    emit reverseRenderingChanged();
                    m_reverseProgress = ok ? 1.0 : 0.0;
                    emit reverseRenderProgressChanged();
                    m_reverseStatus = ok ? QStringLiteral("Done") : message;
                    emit reverseRenderStatusChanged();
                    if (ok && beside) {
                        drift::ReverseProxyCache::instance().addReversedSidecar(
                            sourcePath, coverInUs, coverOutUs, proxyPath);
                    } else if (ok) {
                        drift::ReverseProxyCache::instance().insert(sourcePath, coverInUs,
                                                                    coverOutUs, proxyPath);
                        if (m_assetLibrary && target.besideRefused)
                            m_assetLibrary->reportProxyFallback(sourcePath);
                        if (m_assetLibrary && target.folderUnavailable)
                            m_assetLibrary->reportFolderUnavailable(chosenFolder);
                    }
                    setLastMessage(message, ok ? QStringLiteral("info")
                                              : QStringLiteral("error"));
                    // No pushProjectEdit: the proxy is a cache, not project content, and it must
                    // not land in the undo stack. This only asks the compositor to re-read, which
                    // now resolves to the proxy.
                    emitPreviewFrame();
                    emit reverseRenderFinished(ok, message);
                },
                Qt::QueuedConnection);
        };

        // Where the setting says (beside the source, the chosen folder, or the app cache); the
        // cache when that place takes no write.
        const drift::ProxyTarget target = drift::chooseProxyTarget(
            mode, chosenFolder, sourcePath, drift::reversedSidecarPath(sourcePath, coverInUs, coverOutUs),
            chosenFolder.isEmpty() ? QString()
                                   : drift::folderReversedPath(chosenFolder, sourcePath, coverInUs, coverOutUs));
        const QString proxyPath = target.path;
        if (proxyPath.isEmpty()) {
            finish(false, tr("Could not create a reversed file"), {}, target);
            return;
        }

        const auto rendered = drift::renderReversed(
            sourcePath, coverInUs, coverOutUs, proxyPath, [&](double fraction) {
                setProgress(fraction, tr("Reversing video…"));
                return m_reverseCancel.loadRelaxed() == 0;
            });
        finish(rendered.has_value(), rendered ? QStringLiteral("Reversed clip ready") : rendered.error(),
               proxyPath, target);
    });
}

void AppController::cancelReverseRender()
{
    if (m_reverseRendering)
        m_reverseCancel.storeRelaxed(1);
}

bool AppController::clipHasReverseProxy(int trackIndex, int clipIndex) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return true;
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return true;

    // Anything with nothing to render reports true, so the "not rendered" hint stays hidden for
    // clips a proxy would do nothing for.
    const drift::Clip &clip = track.clips.at(clipIndex);
    if (!clip.reverse || clip.type != drift::ClipType::Video || clip.path.isEmpty())
        return true;
    return !drift::ReverseProxyCache::instance()
                .lookup(clip.path, clip.srcIn, clip.srcOut, nullptr)
                .isEmpty();
}

void AppController::setClipLayer3d(int trackIndex, int clipIndex, bool enabled)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (clip.type == drift::ClipType::Audio || clip.type == drift::ClipType::Model3d
        || clip.type == drift::ClipType::Procedural || clip.layer3d == enabled)
        return;
    const drift::Project before = m_project;
    clip.layer3d = enabled;
    if (!enabled)
        clearClipPose3d(clip);
    pushProjectEdit(before, enabled ? tr("Enable 3D") : tr("Disable 3D"));
    finishEdit(enabled ? tr("Clip is a 3D layer") : tr("Clip is flat"));
}

void AppController::setClipDepthOcclude(int trackIndex, int clipIndex, bool enabled)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    // Needs a pose to sort by, and the dest-reading blend modes copy the canvas aside before they
    // draw, which a depth test cannot see through — so those are refused rather than silently
    // ignored. The inspector greys the control for the same two reasons.
    if (!clip.layer3d || clip.blendMode != drift::BlendMode::Normal || clip.depthOcclude == enabled)
        return;
    const drift::Project before = m_project;
    clip.depthOcclude = enabled;
    pushProjectEdit(before, enabled ? tr("Enable depth occlusion") : tr("Disable depth occlusion"));
    finishEdit(enabled ? tr("Clip is occluded by depth") : tr("Clip uses track order"));
}

void AppController::setClipIgnoreCamera(int trackIndex, int clipIndex, bool enabled)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    // Adjustment clips draw no pixels of their own, so there is nothing for the camera to move.
    if (clip.type == drift::ClipType::Audio || clip.type == drift::ClipType::Adjustment
        || clip.ignoreCamera == enabled)
        return;
    const drift::Project before = m_project;
    clip.ignoreCamera = enabled;
    pushProjectEdit(before, enabled ? tr("Ignore camera") : tr("Follow camera"));
    finishEdit(enabled ? tr("Clip ignores the camera") : tr("Clip follows the camera"));
}

void AppController::setClipMotionBlur(int trackIndex, int clipIndex, bool enabled, double shutterAngle,
                                      const QString &quality)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    // A model is not drawn at sub-frame instants; the others draw nothing of their own to blur.
    if (clip.type == drift::ClipType::Audio || clip.type == drift::ClipType::Model3d
        || (clip.type == drift::ClipType::Adjustment
            && (clip.adjustmentKind == drift::AdjustmentKind::Camera
                || clip.adjustmentKind == drift::AdjustmentKind::Transform
                || clip.adjustmentKind == drift::AdjustmentKind::Light
                || clip.adjustmentKind == drift::AdjustmentKind::Environment)))
        return;
    drift::ClipMotionBlur next;
    next.enabled = enabled;
    next.shutterAngle = qBound(0.0, shutterAngle, 360.0);
    next.quality = drift::motionBlurQualityFromString(quality);
    if (clip.motionBlur == next)
        return;
    const drift::Project before = m_project;
    clip.motionBlur = next;
    pushProjectEdit(before, tr("Change motion blur"));
    finishEdit(enabled ? tr("Motion blur on") : tr("Motion blur off"));
}

void AppController::setClipFlip(int trackIndex, int clipIndex, bool flipH, bool flipV)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type == drift::ClipType::Audio)
        return;
    if (clip.flipH == flipH && clip.flipV == flipV)
        return;

    const drift::Project before = m_project;
    clip.flipH = flipH;
    clip.flipV = flipV;
    pushProjectEdit(before, tr("Flip changed"));
    finishEdit(tr("Clip flip updated"));
}

namespace {
QList<QPair<int, int>> withPartners(const drift::Project &project, const QList<QPair<int, int>> &seeds)
{
    QList<QPair<int, int>> out;
    for (const QPair<int, int> &seed : seeds) {
        for (const QPair<int, int> &pair : selectionWithLinkedPartners(project, seed.first, seed.second)) {
            if (!out.contains(pair))
                out.append(pair);
        }
    }
    return out;
}
} // namespace

void AppController::setClipEnabled(int trackIndex, int clipIndex, bool enabled)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    const QPair<int, int> self(trackIndex, clipIndex);
    const QList<QPair<int, int>> targets = withPartners(m_project, m_selection.contains(self) ? m_selection : QList{self});

    const drift::Project before = m_project;
    bool changed = false;
    for (const QPair<int, int> &pair : targets) {
        if (!isValidClipIndex(pair.first, pair.second))
            continue;
        drift::Clip &clip = m_project.tracks()[pair.first].clips[pair.second];
        if (clip.enabled == enabled)
            continue;
        clip.enabled = enabled;
        changed = true;
    }
    if (!changed)
        return;
    pushProjectEdit(before, enabled ? tr("Enable clips") : tr("Disable clips"));
    finishEdit(enabled ? tr("Clips enabled") : tr("Clips disabled"));
}

void AppController::toggleSelectedClipsEnabled()
{
    QList<QPair<int, int>> pairs = m_selection;
    if (pairs.isEmpty() && m_selectedTrack >= 0 && m_selectedClip >= 0)
        pairs.append(qMakePair(m_selectedTrack, m_selectedClip));
    pairs = withPartners(m_project, pairs);
    if (pairs.isEmpty())
        return;

    bool anyEnabled = false;
    for (const QPair<int, int> &pair : std::as_const(pairs))
        anyEnabled = anyEnabled || m_project.tracks().at(pair.first).clips.at(pair.second).enabled;
    setClipEnabled(pairs.first().first, pairs.first().second, !anyEnabled);
}

// Snapshot first, then index: Project's tracks deep-detach on copy (see drift::TrackList), so
// aliasing a snapshot is no longer possible either way, but taking the reference after the copy
// keeps that independent of the container's copy semantics.
void AppController::previewSetClipPan(int trackIndex, int clipIndex, double pan)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    const drift::ClipType type = m_project.tracks().at(trackIndex).clips.at(clipIndex).type;
    if (type != drift::ClipType::Video && type != drift::ClipType::Audio)
        return;

    beginImplicitPreviewDrag(tr("Pan changed"));

    m_project.tracks()[trackIndex].clips[clipIndex].pan = qBound(-1.0, pan, 1.0);
    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("pan")});
}

void AppController::setClipPan(int trackIndex, int clipIndex, double pan)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;

    const drift::Clip &existing = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (existing.type != drift::ClipType::Video && existing.type != drift::ClipType::Audio)
        return;

    const double clamped = qBound(-1.0, pan, 1.0);
    if (qFuzzyCompare(existing.pan + 2.0, clamped + 2.0))
        return;

    const drift::Project before = m_project;
    m_project.tracks()[trackIndex].clips[clipIndex].pan = clamped;
    pushProjectEdit(before, tr("Pan changed"));
    finishEdit(tr("Clip pan updated"));
}

namespace {
// Below this a position leaves its direction (on the listener) or its azimuth (straight overhead) open.
constexpr double kSpatialOpenMetres = 1e-3;
constexpr double kSpatialMinDistance = 0.2;
constexpr double kSpatialMaxDistance = 30.0;

std::optional<SpatialPatch> spatialPatchForKey(const QString &key, double value)
{
    SpatialPatch patch;
    if (key == QLatin1String("direction"))
        patch.direction = value;
    else if (key == QLatin1String("height"))
        patch.height = value;
    else if (key == QLatin1String("distance"))
        patch.distance = value;
    else if (key == QLatin1String("width"))
        patch.width = value;
    else if (key == QLatin1String("roomSend"))
        patch.roomSend = value;
    else if (key == QLatin1String("orbitSecondsPerTurn"))
        patch.orbitSecondsPerTurn = value;
    else
        return std::nullopt;
    return patch;
}
} // namespace

bool AppController::clipCarriesAudio(const drift::Clip &clip)
{
    return clip.type == drift::ClipType::Audio
           || ((clip.type == drift::ClipType::Video || clip.type == drift::ClipType::Composite)
               && !clip.suppressEmbeddedAudio);
}

drift::SphericalPosition AppController::spatialAimAt(const drift::Clip &clip, drift::TimeUs relativeUs) const
{
    const drift::Vec3 position{
        static_cast<float>(drift::spatialValueAt(clip.spatial, drift::kSpatialParams[0], relativeUs)),
        static_cast<float>(drift::spatialValueAt(clip.spatial, drift::kSpatialParams[1], relativeUs)),
        static_cast<float>(drift::spatialValueAt(clip.spatial, drift::kSpatialParams[2], relativeUs))};
    drift::SphericalPosition aim = drift::toSpherical(position);
    if (m_spatialAim.clipId != clip.id)
        m_spatialAim = {clip.id, 0.0, 0.0};
    if (std::hypot(position.x, position.z) < kSpatialOpenMetres)
        aim.azimuthDegrees = static_cast<float>(m_spatialAim.azimuth);
    else
        m_spatialAim.azimuth = aim.azimuthDegrees;
    if (aim.distance < kSpatialOpenMetres)
        aim.elevationDegrees = static_cast<float>(m_spatialAim.elevation);
    else
        m_spatialAim.elevation = aim.elevationDegrees;
    return aim;
}

QString AppController::applySpatialPatch(drift::Clip &clip, const SpatialPatch &patch, drift::TimeUs relativeUs,
                                         drift::KeyWrite mode)
{
    const bool cartesian = patch.x || patch.y || patch.z;
    const bool spherical = patch.direction || patch.height || patch.distance;
    if (cartesian && spherical)
        return tr("Give the position as x, y, z or as direction, height, distance, not both.");
    for (const std::optional<double> &number :
         {patch.x, patch.y, patch.z, patch.direction, patch.height, patch.distance, patch.width, patch.roomSend,
          patch.orbitSecondsPerTurn, patch.orbitPhaseDegrees}) {
        if (number && !std::isfinite(*number))
            return tr("3D sound values must be numbers.");
    }

    drift::ClipSpatial &spatial = clip.spatial;
    if (patch.enabled)
        spatial.enabled = *patch.enabled;

    if (cartesian || spherical) {
        double position[3];
        for (int i = 0; i < 3; ++i)
            position[i] = drift::spatialValueAt(spatial, drift::kSpatialParams[i], relativeUs);
        if (cartesian) {
            if (patch.x)
                position[0] = *patch.x;
            if (patch.y)
                position[1] = *patch.y;
            if (patch.z)
                position[2] = *patch.z;
        } else {
            drift::SphericalPosition aim = spatialAimAt(clip, relativeUs);
            if (patch.direction)
                aim.azimuthDegrees = static_cast<float>(std::clamp(*patch.direction, -180.0, 180.0));
            if (patch.height)
                aim.elevationDegrees = static_cast<float>(std::clamp(*patch.height, -90.0, 90.0));
            if (patch.distance)
                aim.distance = static_cast<float>(std::clamp(*patch.distance, kSpatialMinDistance, kSpatialMaxDistance));
            m_spatialAim = {clip.id, aim.azimuthDegrees, aim.elevationDegrees};
            const drift::Vec3 cartesianPosition = drift::toCartesian(aim);
            position[0] = cartesianPosition.x;
            position[1] = cartesianPosition.y;
            position[2] = cartesianPosition.z;
        }
        // Once any of the three is keyed, all three are: a position with one axis on keys and the
        // others loose would move on a key the user never set.
        const bool keyed = spatial.x.isAnimated() || spatial.y.isAnimated() || spatial.z.isAnimated()
                           || (mode == drift::KeyWrite::Edit && m_recordKeyframes);
        for (int i = 0; i < 3; ++i) {
            const drift::SpatialParam &param = drift::kSpatialParams[i];
            const drift::KeyframeTrack<double> &track = spatial.*param.track;
            const drift::KeyWrite axisMode =
                keyed && !(track.isAnimated() && !track.enabled()) ? drift::KeyWrite::Explicit : mode;
            writeClipPropValue(clip, spatialPropName(param), relativeUs, position[i], axisMode, m_recordKeyframes);
        }
    }
    if (patch.width)
        writeClipPropValue(clip, QStringLiteral("spatialWidth"), relativeUs, *patch.width, mode, m_recordKeyframes);
    if (patch.roomSend)
        writeClipPropValue(clip, QStringLiteral("spatialRoomSend"), relativeUs, *patch.roomSend, mode,
                           m_recordKeyframes);

    if (patch.orbitEnabled)
        spatial.orbit.enabled = *patch.orbitEnabled;
    if (patch.orbitSecondsPerTurn) {
        spatial.orbit.secondsPerTurn = std::clamp(*patch.orbitSecondsPerTurn, drift::SpatialOrbitMotion::kMinSecondsPerTurn,
                                                  drift::SpatialOrbitMotion::kMaxSecondsPerTurn);
    }
    if (patch.orbitClockwise)
        spatial.orbit.clockwise = *patch.orbitClockwise;
    if (patch.orbitPhaseDegrees)
        spatial.orbit.phaseDegrees = std::remainder(*patch.orbitPhaseDegrees, 360.0);
    return {};
}

QString AppController::editClipSpatial(int trackIndex, int clipIndex, const SpatialPatch &patch,
                                       std::optional<double> atSeconds)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return tr("No such clip");
    if (!clipCarriesAudio(m_project.tracks().at(trackIndex).clips.at(clipIndex)))
        return tr("This clip has no audio to place in 3D.");

    const bool position = patch.x || patch.y || patch.z || patch.direction || patch.height || patch.distance;
    const bool orbit = patch.orbitEnabled || patch.orbitSecondsPerTurn || patch.orbitClockwise || patch.orbitPhaseDegrees;
    const int groups = int(patch.enabled.has_value()) + int(position) + int(patch.width.has_value())
                       + int(patch.roomSend.has_value()) + int(orbit);
    QString text = tr("Edit 3D sound");
    if (groups == 1) {
        if (patch.enabled)
            text = *patch.enabled ? tr("Turn on 3D sound") : tr("Turn off 3D sound");
        else if (position)
            text = tr("Move sound");
        else if (patch.width)
            text = tr("Sound width");
        else if (patch.roomSend)
            text = tr("Room amount");
        else
            text = tr("Sound motion");
    }

    const drift::Project before = m_project;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::TimeUs relative =
        clipRelativeUs(clip, atSeconds ? drift::secondsToUs(*atSeconds) : m_playheadUs);
    const QString error =
        applySpatialPatch(clip, patch, relative, atSeconds ? drift::KeyWrite::Explicit : drift::KeyWrite::Edit);
    if (!error.isEmpty()) {
        m_project = before;
        return error;
    }
    if (clip.spatial == before.tracks().at(trackIndex).clips.at(clipIndex).spatial)
        return {};
    pushProjectEdit(before, text);
    const bool refusedByLock = m_editRefusedByLock;
    finishEdit(text);
    return refusedByLock ? tr("Track is locked") : QString();
}

void AppController::setClipSpatialEnabled(int trackIndex, int clipIndex, bool enabled)
{
    SpatialPatch patch;
    patch.enabled = enabled;
    const QString error = editClipSpatial(trackIndex, clipIndex, patch);
    if (!error.isEmpty())
        setLastMessage(error, QStringLiteral("warning"));
}

void AppController::previewSetClipSpatialValue(int trackIndex, int clipIndex, const QString &key, double value)
{
    const std::optional<SpatialPatch> patch = spatialPatchForKey(key, value);
    if (!patch || !isValidClipIndex(trackIndex, clipIndex)
        || !clipCarriesAudio(m_project.tracks().at(trackIndex).clips.at(clipIndex)))
        return;

    beginImplicitPreviewDrag(tr("3D sound changed"));
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (!applySpatialPatch(clip, *patch, clipRelativeUs(clip, m_playheadUs), drift::KeyWrite::Edit).isEmpty())
        return;
    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("spatial")});
}

void AppController::setClipSpatialValue(int trackIndex, int clipIndex, const QString &key, double value)
{
    const std::optional<SpatialPatch> patch = spatialPatchForKey(key, value);
    if (!patch)
        return;
    const QString error = editClipSpatial(trackIndex, clipIndex, *patch);
    if (!error.isEmpty())
        setLastMessage(error, QStringLiteral("warning"));
}

void AppController::setClipSpatialOrbit(int trackIndex, int clipIndex, bool enabled, double secondsPerTurn,
                                        bool clockwise)
{
    SpatialPatch patch;
    patch.orbitEnabled = enabled;
    patch.orbitSecondsPerTurn = secondsPerTurn;
    patch.orbitClockwise = clockwise;
    const QString error = editClipSpatial(trackIndex, clipIndex, patch);
    if (!error.isEmpty())
        setLastMessage(error, QStringLiteral("warning"));
}

void AppController::toggleClipSpatialKey(int trackIndex, int clipIndex, const QString &which)
{
    if (!isValidClipIndex(trackIndex, clipIndex)
        || !clipCarriesAudio(m_project.tracks().at(trackIndex).clips.at(clipIndex)))
        return;
    QList<const drift::SpatialParam *> params;
    if (which == QLatin1String("position"))
        params = {&drift::kSpatialParams[0], &drift::kSpatialParams[1], &drift::kSpatialParams[2]};
    else if (which == QLatin1String("width"))
        params = {&drift::kSpatialParams[3]};
    else if (which == QLatin1String("roomSend"))
        params = {&drift::kSpatialParams[4]};
    else
        return;

    const drift::Project before = m_project;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::TimeUs relative = clipRelativeUs(clip, m_playheadUs);
    bool keyHere = false;
    for (const drift::SpatialParam *param : params)
        keyHere = keyHere || (clip.spatial.*param->track).nearestKeyframe(relative, drift::kKeyframeToleranceUs) >= 0;

    for (const drift::SpatialParam *param : params) {
        drift::KeyframeTrack<double> &track = clip.spatial.*param->track;
        if (keyHere) {
            const drift::TimeUs at = track.nearestKeyframe(relative, drift::kKeyframeToleranceUs);
            if (at < 0)
                continue;
            // The last key going takes the animation with it; the value stays where it was.
            if (track.keyframes().size() == 1)
                track.setStaticValue(track.keyframes().first().value);
            track.removeKeyframe(at);
        } else {
            writeClipPropValue(clip, spatialPropName(*param), relative,
                               drift::spatialValueAt(clip.spatial, *param, relative), drift::KeyWrite::Explicit,
                               m_recordKeyframes);
        }
    }
    const QString text = keyHere ? tr("Remove keyframe") : tr("Add keyframe");
    pushProjectEdit(before, text);
    finishEdit(text);
}

void AppController::setClipRotationSnap(int trackIndex, int clipIndex, double degrees)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type == drift::ClipType::Audio)
        return;

    // The chip sets the orientation within the clip's current turn, so a spin keeps its turn count.
    double snapped = std::remainder(degrees, 360.0);
    const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_playheadUs - clip.timelineStart);
    const double turns = drift::manip::rotationTurns(clipTransformValue(clip.rotation, relative, 0.0));
    if (turns < 0.0 && snapped == 180.0)
        snapped = -180.0;
    snapped += turns * 360.0;

    const drift::Project before = m_project;
    // Snap replaces the rotation curve with a static value so inspector chips and preview stay in
    // lockstep (no leftover mid-curve keys).
    clip.rotation = {};
    clip.rotation.setStaticValue(snapped);
    pushProjectEdit(before, tr("Rotation snapped"));
    finishEdit(tr("Rotation set to %1°").arg(snapped, 0, 'f', 0));
}

int AppController::clipOrientation(const drift::Clip &clip) const
{
    const drift::MediaAsset *asset = m_project.asset(clip.assetId);
    const int probed = asset ? asset->rotationDegrees : 0;
    return ((probed + clip.rotationCorrection) % 360 + 360) % 360;
}

void AppController::setClipOrientationTo(drift::Clip &clip, int degrees)
{
    const drift::MediaAsset *asset = m_project.asset(clip.assetId);
    const int probed = asset ? asset->rotationDegrees : 0;
    const int correction = ((degrees - probed) % 360 + 360) % 360;
    // Depth is estimated on upright frames; turned, it would no longer line up with them.
    if (correction != clip.rotationCorrection)
        clip.depthPath.clear();
    clip.rotationCorrection = correction;
    refreshClipFrame(m_project, clip);
}

void AppController::setClipOrientation(int trackIndex, int clipIndex, int degrees)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    // Images and text/shape clips do not carry a source display-matrix rotation to correct — only
    // a decoded video frame does.
    if (clip.type != drift::ClipType::Video)
        return;

    int normalized = ((degrees % 360) + 360) % 360;
    normalized = ((normalized + 45) / 90 * 90) % 360;

    const int oldRotation = clipOrientation(clip);
    if (oldRotation == normalized)
        return;

    const drift::Project before = m_project;

    setClipOrientationTo(clip, normalized);
    pushProjectEdit(before, tr("Orientation changed"));
    finishEdit(tr("Clip orientation set to %1°").arg(normalized));
}
