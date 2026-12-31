#include "app/editor/appcontroller/AppControllerInternal.h"
#include "app/mcp/McpController.h"
#include "engine/face/tracking/FaceTrack.h"
#include "core/edit/TimelineOps.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/render3d/scene/SceneLights.h"

#include "core/animation/EasingPresetStore.h"
// Engine-internal by its own header comment, and included here only for releaseCaches(): the GPU
// caches have no other owner outside src/engine to ask. A one-line forwarder on GpuCompositor
// would restore the boundary.

#include <QClipboard>
#include <QGuiApplication>

using namespace drift::appdetail;
using drift::mcpdetail::findClipById;
using drift::mcpdetail::runBeatAnalysis;
using namespace drift::appcontroller_detail;

namespace {

// A colour animates as "<key>.r/.g/.b/.a" in 0..1, but its static value is one "#rrggbb[aa]" hex
// on the base key. This is the static channel the unkeyed curve starts from.
bool staticColorChannel(const QMap<QString, QVariant> &params, const QString &paramKey, double *out)
{
    if (paramKey.size() < 3 || paramKey.at(paramKey.size() - 2) != QLatin1Char('.'))
        return false;
    const QString hex = params.value(paramKey.chopped(2)).toString();
    if (!hex.startsWith(QLatin1Char('#')) || (hex.size() != 7 && hex.size() != 9))
        return false;
    const QColor color(hex.left(7));
    switch (paramKey.back().toLatin1()) {
    case 'r':
        *out = color.redF();
        return true;
    case 'g':
        *out = color.greenF();
        return true;
    case 'b':
        *out = color.blueF();
        return true;
    case 'a':
        *out = hex.size() == 9 ? hex.right(2).toInt(nullptr, 16) / 255.0 : 1.0;
        return true;
    }
    return false;
}

static QList<QPointF> easingSamplesList(const drift::EasingSpec &spec, int n)
{
    const QVector<QPointF> samples = drift::sampleEasing(spec, n);
    return QList<QPointF>(samples.cbegin(), samples.cend());
}
} // namespace

bool AppController::setClipKeyframe(int trackIndex, int clipIndex, const QString &prop, double atSeconds,
                                    double value)
{
    return writeClipValueAt(trackIndex, clipIndex, prop, atSeconds, value, drift::KeyWrite::Explicit);
}

bool AppController::setClipPropertyValue(int trackIndex, int clipIndex, const QString &prop, double atSeconds,
                                         double value)
{
    return writeClipValueAt(trackIndex, clipIndex, prop, atSeconds, value, drift::KeyWrite::Edit);
}

bool AppController::writeClipValueAt(int trackIndex, int clipIndex, const QString &prop, double atSeconds,
                                     double value, drift::KeyWrite mode)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return false;
    // "fx.<i>.<param>" addresses the effect stack, which now lives on the adjustment
    // linked to this clip. Transform props are untouched by this.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return false;

    drift::Clip &clip = track.clips[clipIndex];
    const drift::Project before = m_project;
    const drift::TimeUs rel = clipRelativeUs(clip, drift::secondsToUs(atSeconds));
    if (prop.startsWith(QLatin1String("model3d.")) && isLegacyModel3dPoseKey(prop.mid(8))) {
        bool wrote = false;
        for (const auto &write : legacyModel3dPoseWrites(clip, prop.mid(8), value, rel, m_project.height()))
            wrote = writeClipPropValue(clip, write.first, rel, write.second, mode, m_recordKeyframes) || wrote;
        if (!wrote)
            return false;
    } else if (!writeClipPropValue(clip, prop, rel, value, mode, m_recordKeyframes)) {
        return false;
    }

    // Linked position keys both axes together: whenever this keyed X, Y gets a key at the same time
    // holding the value it already has there.
    const drift::KeyframeTrack<double> *keyed = keyframeTrackForProp(clip, prop, false);
    if (m_positionLinked && (prop == QLatin1String("positionX") || prop == QLatin1String("positionY"))
        && keyed && keyed->nearestKeyframe(rel, drift::kKeyframeToleranceUs) >= 0) {
        const QString otherProp = (prop == QLatin1String("positionX")) ? QStringLiteral("positionY") : QStringLiteral("positionX");
        drift::KeyframeTrack<double> *otherKt = keyframeTrackForProp(clip, otherProp, /*createIfMissing=*/true);
        if (otherKt) {
            const drift::TimeUs otherNearest = otherKt->nearestKeyframe(rel, drift::kKeyframeToleranceUs);
            if (otherNearest < 0) {
                const double otherVal = otherKt->isEmpty() ? propertyBaseValue(trackIndex, clipIndex, otherProp, 0.0)
                                                           : otherKt->evaluateAt(rel);
                writeClipPropValue(clip, otherProp, rel, otherVal, drift::KeyWrite::Explicit, m_recordKeyframes);
                drift::KeyframeTrack<double> *srcKt = keyframeTrackForProp(clip, prop, false);
                if (srcKt)
                    otherKt->setEasing(rel, srcKt->easingAt(rel));
            }
        }
    }
    if (mode == drift::KeyWrite::Explicit) {
        pushProjectEdit(before, tr("Add keyframe"));
        finishEdit(tr("Keyframe set"));
    } else {
        pushProjectEdit(before, tr("Change value"));
        finishEdit(tr("Value changed"));
    }
    return true;
}

void AppController::setClipColorKeyframe(int trackIndex, int clipIndex, const QString &prop,
                                         double atSeconds, const QColor &color)
{
    if (!isValidClipIndex(trackIndex, clipIndex) || !color.isValid())
        return;
    // "fx.<i>.<param>" lives on the adjustment linked to this clip; other props are untouched.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::Project before = m_project;
    const drift::TimeUs rel = clipRelativeUs(clip, drift::secondsToUs(atSeconds));
    const double channels[4] = {color.redF(), color.greenF(), color.blueF(), color.alphaF()};
    const char *suffixes[4] = {".r", ".g", ".b", ".a"};
    bool any = false;
    for (int i = 0; i < 4; ++i)
        any = writeClipPropValue(clip, prop + QLatin1String(suffixes[i]), rel, channels[i], drift::KeyWrite::Explicit, m_recordKeyframes) || any;
    if (!any)
        return;
    pushProjectEdit(before, tr("Add keyframe"));
    finishEdit(tr("Keyframe set"));
}

void AppController::setClipVec2Keyframe(int trackIndex, int clipIndex, const QString &prop,
                                        double atSeconds, double x, double y)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::Project before = m_project;
    const drift::TimeUs rel = qBound<drift::TimeUs>(
        0, drift::secondsToUs(atSeconds) - clip.timelineStart, clip.timelineDuration);
    const bool wroteX = writeClipPropValue(clip, prop + QLatin1String(".x"), rel, x, drift::KeyWrite::Explicit, m_recordKeyframes);
    const bool wroteY = writeClipPropValue(clip, prop + QLatin1String(".y"), rel, y, drift::KeyWrite::Explicit, m_recordKeyframes);
    if (!wroteX && !wroteY)
        return;
    pushProjectEdit(before, tr("Add keyframe"));
    finishEdit(tr("Keyframe set"));
}

void AppController::removeClipChannelKeyframes(int trackIndex, int clipIndex, const QString &prop,
                                               double atSeconds, const QStringList &suffixes)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::Project before = m_project;
    const drift::TimeUs rel = clipRelativeUs(clip, drift::secondsToUs(atSeconds));
    bool any = false;
    for (const QString &suffix : suffixes) {
        drift::KeyframeTrack<double> *kt =
            keyframeTrackForProp(clip, prop + suffix, /*createIfMissing=*/false);
        if (!kt)
            continue;
        const drift::TimeUs nearest = kt->nearestKeyframe(rel, drift::kKeyframeToleranceUs);
        if (nearest < 0)
            continue;
        kt->removeKeyframe(nearest);
        any = true;
    }
    if (!any)
        return;
    pushProjectEdit(before, tr("Remove keyframe"));
    finishEdit(tr("Keyframe removed"));
}

bool AppController::removeClipKeyframe(int trackIndex, int clipIndex, const QString &prop, double atSeconds)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return false;
    // "fx.<i>.<param>" addresses the effect stack, which now lives on the adjustment
    // linked to this clip. Transform props are untouched by this.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return false;

    drift::Clip &clip = track.clips[clipIndex];
    drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop, /*createIfMissing=*/false);
    if (!kt)
        return false;

    const drift::Project before = m_project;
    const drift::TimeUs rel = clipRelativeUs(clip, drift::secondsToUs(atSeconds));
    const drift::TimeUs nearest = kt->nearestKeyframe(rel, drift::kKeyframeToleranceUs);
    if (nearest < 0)
        return false;
    kt->removeKeyframe(nearest);
    if (m_positionLinked && (prop == QLatin1String("positionX") || prop == QLatin1String("positionY"))) {
        const QString otherProp = (prop == QLatin1String("positionX")) ? QStringLiteral("positionY") : QStringLiteral("positionX");
        drift::KeyframeTrack<double> *otherKt = keyframeTrackForProp(clip, otherProp, false);
        if (otherKt) {
            const drift::TimeUs otherNearest = otherKt->nearestKeyframe(rel, drift::kKeyframeToleranceUs);
            if (otherNearest >= 0)
                otherKt->removeKeyframe(otherNearest);
        }
    }
    pushProjectEdit(before, tr("Remove keyframe"));
    finishEdit(tr("Keyframe removed"));
    return true;
}

bool AppController::previewMoveClipKeyframe(int trackIndex, int clipIndex, const QString &prop,
                                            double fromSeconds, double toSeconds, double value)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return false;
    // "fx.<i>.<param>" addresses the effect stack, which now lives on the adjustment
    // linked to this clip. Transform props are untouched by this.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return false;

    drift::Clip &clip = track.clips[clipIndex];
    drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop, /*createIfMissing=*/false);
    if (!kt)
        return false;

    const drift::TimeUs fromRel = qMax<drift::TimeUs>(0, drift::secondsToUs(fromSeconds) - clip.timelineStart);
    const drift::TimeUs toRel = qMax<drift::TimeUs>(0, drift::secondsToUs(toSeconds) - clip.timelineStart);

    // Landing on another key would overwrite it, so the move is refused and the source stays put.
    const auto blocked = [&](const drift::KeyframeTrack<double> &keys, drift::TimeUs source) {
        const drift::TimeUs hit = keys.nearestKeyframe(toRel, drift::kKeyframeToleranceUs);
        return hit >= 0 && hit != source;
    };

    const drift::TimeUs nearest = kt->nearestKeyframe(fromRel, drift::kKeyframeToleranceUs);
    if (nearest < 0 || blocked(*kt, nearest))
        return false;

    drift::KeyframeTrack<double> *otherKt = nullptr;
    drift::TimeUs otherNearest = -1;
    if (m_positionLinked && (prop == QLatin1String("positionX") || prop == QLatin1String("positionY"))) {
        const QString otherProp = (prop == QLatin1String("positionX")) ? QStringLiteral("positionY") : QStringLiteral("positionX");
        otherKt = keyframeTrackForProp(clip, otherProp, false);
        if (otherKt && !otherKt->isEmpty()) {
            otherNearest = otherKt->nearestKeyframe(fromRel, drift::kKeyframeToleranceUs);
            if (otherNearest >= 0 && blocked(*otherKt, otherNearest))
                return false;
        }
    }

    if (!m_previewDragActive)
        beginPreviewDrag(tr("Move keyframe"));

    drift::Keyframe<double> key = kt->keyframes().value(nearest);
    key.value = value;
    kt->removeKeyframe(nearest);
    kt->setKeyframe(toRel, key);

    if (otherNearest >= 0) {
        const drift::Keyframe<double> otherKey = otherKt->keyframes().value(otherNearest);
        otherKt->removeKeyframe(otherNearest);
        otherKt->setKeyframe(toRel, otherKey);
    }
    emitPreviewFrame();
    return true;
}

QStringList AppController::offsetClipKeys(drift::Project &project, const drift::Project &source, int trackIndex,
                                          int clipIndex, const QVariantMap &deltas)
{
    QStringList changed;
    for (auto it = deltas.constBegin(); it != deltas.constEnd(); ++it) {
        int hostTrack = trackIndex;
        int hostClip = clipIndex;
        redirectToKeyframeHost(&hostTrack, &hostClip, it.key());
        if (hostTrack < 0 || hostTrack >= project.tracks().size() || hostTrack >= source.tracks().size())
            continue;
        const drift::Track &sourceTrack = source.tracks().at(hostTrack);
        drift::Track &track = project.tracks()[hostTrack];
        if (hostClip < 0 || hostClip >= track.clips.size() || hostClip >= sourceTrack.clips.size())
            continue;

        drift::KeyframeTrack<double> *kt = keyframeTrackForProp(track.clips[hostClip], it.key(), /*createIfMissing=*/false);
        const drift::KeyframeTrack<double> *from = keyframeTrackForProp(sourceTrack.clips.at(hostClip), it.key());
        if (!kt || !from || !from->isAnimated())
            continue;

        const double delta = it.value().toDouble();
        for (auto key = from->keyframes().constBegin(); key != from->keyframes().constEnd(); ++key) {
            drift::Keyframe<double> shifted = key.value();
            shifted.value += delta;
            kt->setKeyframe(key.key(), shifted);
        }
        changed.append(it.key());
    }
    return changed;
}

bool AppController::previewOffsetClipKeyframes(int trackIndex, int clipIndex, const QVariantMap &deltas)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;
    if (!m_previewDragActive)
        beginPreviewDrag(tr("Offset keyframes"));

    const QStringList changed = offsetClipKeys(m_project, m_previewDragBefore, trackIndex, clipIndex, deltas);
    if (changed.isEmpty())
        return false;
    emitPreviewEdit(trackIndex, clipIndex, changed);
    return true;
}

bool AppController::offsetClipKeyframes(int trackIndex, int clipIndex, const QVariantMap &deltas)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;
    const drift::Project before = m_project;
    if (offsetClipKeys(m_project, before, trackIndex, clipIndex, deltas).isEmpty())
        return false;
    pushProjectEdit(before, tr("Offset keyframes"));
    finishEdit(tr("Keyframes offset"));
    return true;
}

// Locates a single key for the tangent editors. `atSeconds` is a timeline position; keys are
// stored clip-relative, and the strip reports them on the timeline, so it converts back here.
drift::Keyframe<double> *AppController::keyframeAt(int trackIndex, int clipIndex,
                                                   const QString &prop, double atSeconds)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return nullptr;
    // Covers the tangent and hold entry points too — they all resolve their key through here.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return nullptr;

    drift::Clip &clip = track.clips[clipIndex];
    drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop, /*createIfMissing=*/false);
    if (!kt || !kt->isAnimated())
        return nullptr;

    const drift::TimeUs local = drift::secondsToUs(atSeconds) - clip.timelineStart;
    const drift::TimeUs at = kt->nearestKeyframe(local, drift::kUsPerSecond / 60);
    if (at < 0)
        return nullptr;
    return kt->keyframeRef(at);
}

// Handles are authored in seconds on the QML side and stored in µs. Directions are enforced
// here rather than trusted from the caller: an out-handle reaching backwards (or an in-handle
// forwards) would fold the segment and make the curve multi-valued in time.
void AppController::applyTangents(drift::Keyframe<double> &key, double inDx, double inDy,
                                  double outDx, double outDy, bool corner)
{
    key.inDx = qMin(0.0, static_cast<double>(drift::secondsToUs(inDx)));
    key.outDx = qMax(0.0, static_cast<double>(drift::secondsToUs(outDx)));
    key.inDy = inDy;
    key.outDy = outDy;
    key.corner = corner;
    // A key can be shaped by hand and holding at the same time in the data, but the hold wins
    // when evaluated, which would silently discard the drag. Dropping it is the honest move.
    key.hold = false;
}

// The inspector's live readout. Exposed so QML does not have to carry its own copy of the
// interpolation math — which is no longer a two-line lerp now that keys have tangents.
double AppController::propertyValueAt(int trackIndex, int clipIndex, const QString &prop,
                                      double atSeconds, double fallback) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return fallback;
    // "fx.<i>.<param>" addresses the effect stack, which now lives on the adjustment
    // linked to this clip. Transform props are untouched by this.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return fallback;

    const drift::Clip &clip = track.clips.at(clipIndex);
    const drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop);
    if (!kt || kt->isEmpty())
        return propertyBaseValue(trackIndex, clipIndex, prop, fallback);

    return kt->evaluateAt(drift::secondsToUs(atSeconds) - clip.timelineStart);
}

// What an unkeyed property evaluates to. These mirror the defaults the compositor passes to
// transformValue (FrameCompositor.cpp) — an unkeyed clip fills the canvas at full opacity —
// so a curve drawn from these sits where the clip actually is rather than at zero.
double AppController::propertyBaseValue(int trackIndex, int clipIndex, const QString &prop,
                                        double fallback) const
{
    // A static transform holds its value on the track, whether or not keys are set over it.
    if (isValidClipIndex(trackIndex, clipIndex)) {
        const drift::KeyframeTrack<double> *kt =
            keyframeTrackForProp(m_project.tracks().at(trackIndex).clips.at(clipIndex), prop);
        if (kt && kt->hasStaticValue())
            return kt->staticValue();
    }
    if (trackIndex >= 0 && trackIndex < m_project.tracks().size()) {
        const drift::Track &owner = m_project.tracks().at(trackIndex);
        if (clipIndex >= 0 && clipIndex < owner.clips.size() && drift::isCameraClip(owner.clips.at(clipIndex))) {
            // A camera at rest: the eye one default zoom in front of the canvas centre, aimed at it.
            if (prop == QLatin1String("positionX") || prop == QLatin1String("anchorX"))
                return m_project.width() / 2.0;
            if (prop == QLatin1String("positionY") || prop == QLatin1String("anchorY"))
                return m_project.height() / 2.0;
            if (prop == QLatin1String("z"))
                return -drift::defaultClipPerspective(m_project.height());
        }
        if (clipIndex >= 0 && clipIndex < owner.clips.size() && drift::isLightClip(owner.clips.at(clipIndex))) {
            const drift::LightRestPose rest = drift::lightRestPose(QSizeF(m_project.width(), m_project.height()));
            if (prop == QLatin1String("positionX"))
                return rest.position.x();
            if (prop == QLatin1String("positionY"))
                return rest.position.y();
            if (prop == QLatin1String("z"))
                return rest.position.z();
            if (prop == QLatin1String("anchorX"))
                return rest.target.x();
            if (prop == QLatin1String("anchorY"))
                return rest.target.y();
        }
    }
    if (const drift::SpatialParam *spatial = spatialParamForProp(prop))
        return spatial->defaultValue;
    if (prop == QLatin1String("lightIntensity"))
        return drift::kDefaultLightIntensity;
    if (prop == QLatin1String("lightRange"))
        return drift::kDefaultLightRange;
    if (prop == QLatin1String("lightCone"))
        return drift::kDefaultLightCone;
    if (prop == QLatin1String("fStop"))
        return drift::kDefaultLensFStop;
    if (prop == QLatin1String("fogDensity"))
        return drift::kDefaultFogDensity;
    if (prop == QLatin1String("focusDistance") || prop == QLatin1String("fogStart"))
        return propertyBaseValue(trackIndex, clipIndex, QStringLiteral("perspective"), fallback);
    if (prop == QLatin1String("positionX"))
        return m_project.width() / 2.0;
    if (prop == QLatin1String("positionY"))
        return m_project.height() / 2.0;
    if (prop == QLatin1String("scaleX") || prop == QLatin1String("scaleY")
        || prop == QLatin1String("opacity") || prop == QLatin1String("volume"))
        return 1.0;
    if (prop == QLatin1String("rotation") || prop == QLatin1String("rotationX")
        || prop == QLatin1String("rotationY") || prop == QLatin1String("z")
        || prop == QLatin1String("environmentRotation")) {
        return 0.0;
    }
    if (prop == QLatin1String("perspective"))
        return drift::defaultClipPerspective(m_project.height());
    if (prop == QLatin1String("anchorZ"))
        return 0.0;
    if (prop == QLatin1String("anchorX") || prop == QLatin1String("anchorY")) {
        const bool horizontal = prop == QLatin1String("anchorX");
        double size = horizontal ? m_project.width() : m_project.height();
        if (trackIndex >= 0 && trackIndex < m_project.tracks().size()) {
            const drift::Track &track = m_project.tracks().at(trackIndex);
            if (clipIndex >= 0 && clipIndex < track.clips.size()) {
                const double frame = horizontal ? track.clips.at(clipIndex).frameW : track.clips.at(clipIndex).frameH;
                if (frame > 0.0)
                    size = frame;
            }
        }
        return size / 2.0;
    }

    // Effect params fall back to the effect's own static value, which is what the compositor
    // reads for an unkeyed param — and that value now sits on the adjustment linked to the clip.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);
    if (trackIndex >= 0 && trackIndex < m_project.tracks().size()) {
        const drift::Track &track = m_project.tracks().at(trackIndex);
        if (clipIndex >= 0 && clipIndex < track.clips.size()) {
            const drift::Clip &clip = track.clips.at(clipIndex);
            int effectIndex = -1;
            QString paramKey;
            if (parseEffectProp(prop, &effectIndex, &paramKey)
                && effectIndex >= 0 && effectIndex < clip.effects.size()) {
                const drift::Effect &effect = clip.effects.at(effectIndex);
                const QVariant value = effect.parameters.value(paramKey);
                if (value.isValid())
                    return value.toDouble();
                // Channel and vec2 keys have no stored entry of their own, so read the catalog-resolved
                // map that the compositor builds for the same effect.
                const EffectPresetEntry *def = effectDefForId(effect.catalogId);
                const QMap<QString, QVariant> params = def ? resolvedEffectParameters(effect, *def) : effect.parameters;
                if (params.value(paramKey).isValid())
                    return params.value(paramKey).toDouble();
                double channel = 0.0;
                if (staticColorChannel(params, paramKey, &channel))
                    return channel;
            }
            if (parseAudioEffectProp(prop, &effectIndex, &paramKey)
                && effectIndex >= 0 && effectIndex < clip.audioEffects.size()) {
                const drift::Effect &effect = clip.audioEffects.at(effectIndex);
                const QVariant value = effect.parameters.value(paramKey);
                if (value.isValid())
                    return value.toDouble();
                double channel = 0.0;
                if (staticColorChannel(effect.parameters, paramKey, &channel))
                    return channel;
            }
            // Same rule for a mask scalar: the static member is what the rasterizer reads when
            // the track is empty, so it is the curve's baseline.
            QString maskKey;
            if (parseMaskProp(prop, &maskKey)) {
                drift::Mask flat = clip.mask;
                flat.keyframes.clear();
                return flat.valueAt(maskKey, 0);
            }
            QString textKey;
            double scalar = 0.0;
            if (parseTextProp(clip.textStyle, prop, &textKey) && drift::textStyleScalar(clip.textStyle, textKey, &scalar))
                return scalar;
            QString shapeKey;
            if (parseShapeProp(clip, prop, &shapeKey) && drift::shapeStyleScalar(clip.shapeStyle, shapeKey, &scalar))
                return scalar;
            QString vectorKey;
            if (parseVectorProp(clip, prop, &vectorKey) && drift::vectorSlotScalar(clip.vector, vectorKey, &scalar))
                return scalar;
            QString modelKey;
            if (parseModel3dProp(clip, prop, &modelKey) && drift::model3dScalar(clip.model3d, modelKey, &scalar))
                return scalar;
            QString pdfKey;
            if (parsePdfProp(clip, prop, &pdfKey) && drift::pdfScalar(clip.pdf, pdfKey, &scalar))
                return scalar;
            QString procKey;
            if (parseProceduralProp(clip, prop, &procKey)) {
                EffectPresetEntry def;
                def.meta.parameters = proceduralSpecsFor(clip);
                drift::Effect holder;
                holder.parameters = clip.procedural.parameters;
                const QMap<QString, QVariant> params = resolvedEffectParameters(holder, def);
                if (params.value(procKey).isValid())
                    return params.value(procKey).toDouble();
                if (staticColorChannel(params, procKey, &scalar))
                    return scalar;
            }
        }
    }
    return fallback;
}

QList<drift::KeyframePointView> AppController::clipKeyframes(int trackIndex, int clipIndex, const QString &prop) const
{
    QList<drift::KeyframePointView> out;
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return out;
    // "fx.<i>.<param>" addresses the effect stack, which now lives on the adjustment
    // linked to this clip. Transform props are untouched by this.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return out;
    // A legacy model pose key reads back the transform track it writes.
    if (track.clips.at(clipIndex).type == drift::ClipType::Model3d
        && prop.startsWith(QLatin1String("model3d.")) && isLegacyModel3dPoseKey(prop.mid(8))) {
        const QList<QPair<QString, double>> writes =
            legacyModel3dPoseWrites(track.clips.at(clipIndex), prop.mid(8), 1.0, 0, 1.0);
        return clipKeyframes(trackIndex, clipIndex, writes.size() == 1 ? writes.first().first
                                                                       : QStringLiteral("scaleX"));
    }

    const drift::Clip &clip = track.clips.at(clipIndex);
    const drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop);
    if (!kt)
        return out;

    return keyframeListToPoints(*kt, clip.timelineStart);
}

bool AppController::clipPropertyKeyframesEnabled(int trackIndex, int clipIndex,
                                                 const QString &prop) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return true;
    // "fx.<i>.<param>" addresses the effect stack, which now lives on the adjustment
    // linked to this clip. Transform props are untouched by this.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return true;

    const drift::KeyframeTrack<double> *kt =
        keyframeTrackForProp(track.clips.at(clipIndex), prop);
    return kt ? kt->enabled() : true;
}

void AppController::setClipPropertyKeyframesEnabled(int trackIndex, int clipIndex,
                                                    const QString &prop, bool enabled)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    // "fx.<i>.<param>" addresses the effect stack, which now lives on the adjustment
    // linked to this clip. Transform props are untouched by this.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    if (clipIndex < 0 || clipIndex >= m_project.tracks().at(trackIndex).clips.size())
        return;

    {
        // With no keys there is no animation to switch off, and minting an empty track just to
        // hold the flag would make an untouched property look animated.
        const drift::KeyframeTrack<double> *kt =
            keyframeTrackForProp(m_project.tracks().at(trackIndex).clips.at(clipIndex), prop);
        if (!kt || !kt->isAnimated() || kt->enabled() == enabled)
            return;
    }

    // The snapshot is taken before any mutable reference into the project: QList is implicitly
    // shared, so writing through a reference obtained earlier would land in the copy as well and
    // leave undo with nothing to restore.
    const drift::Project before = m_project;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop, /*createIfMissing=*/false);
    if (kt)
        kt->setEnabled(enabled);
    if (m_positionLinked && (prop == QLatin1String("positionX") || prop == QLatin1String("positionY"))) {
        const QString otherProp = (prop == QLatin1String("positionX")) ? QStringLiteral("positionY") : QStringLiteral("positionX");
        drift::KeyframeTrack<double> *otherKt = keyframeTrackForProp(clip, otherProp, /*createIfMissing=*/false);
        if (otherKt)
            otherKt->setEnabled(enabled);
    }
    pushProjectEdit(before, enabled ? tr("Enable keyframes")
                                    : tr("Disable keyframes"));
    finishEdit(enabled ? tr("Keyframes enabled") : tr("Keyframes disabled"));
}

void AppController::toggleClipPropertyKeyframesEnabled(int trackIndex, int clipIndex,
                                                       const QString &prop)
{
    setClipPropertyKeyframesEnabled(trackIndex, clipIndex, prop,
                                    !clipPropertyKeyframesEnabled(trackIndex, clipIndex, prop));
}

// Every property of the clip that carries an animation — the keyframe strip's series list. Animated
// means KeyframeTrack::isAnimated, as everywhere else.
QStringList AppController::clipAnimatedProperties(int trackIndex, int clipIndex) const
{
    QStringList out;
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return out;

    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return out;

    const drift::Clip &clip = track.clips.at(clipIndex);

    static const QStringList transformProps = {
        QStringLiteral("positionX"), QStringLiteral("positionY"), QStringLiteral("scaleX"),
        QStringLiteral("scaleY"),  QStringLiteral("rotation"), QStringLiteral("rotationX"),
        QStringLiteral("rotationY"), QStringLiteral("z"),     QStringLiteral("perspective"),
        QStringLiteral("anchorX"), QStringLiteral("anchorY"), QStringLiteral("anchorZ"),
        QStringLiteral("opacity"), QStringLiteral("volume"),
        QStringLiteral("lightIntensity"), QStringLiteral("lightRange"), QStringLiteral("lightCone"),
        QStringLiteral("environmentRotation"),
        QStringLiteral("focusDistance"), QStringLiteral("fStop"), QStringLiteral("fogStart"),
        QStringLiteral("fogDensity"),
    };
    for (const QString &prop : transformProps) {
        const drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop);
        if (kt && kt->isAnimated())
            out.append(prop);
    }
    for (const drift::SpatialParam &param : drift::kSpatialParams) {
        if ((clip.spatial.*param.track).isAnimated())
            out.append(spatialPropName(param));
    }

    // Transform props stay on the clip, but its effect stack lives on the adjustment linked to
    // it — so the fx half of the series list is enumerated from there.
    const drift::Clip *host =
        effectHostClip(trackIndex, clipIndex, drift::AdjustmentKind::VideoEffects);
    if (host) {
        for (int i = 0; i < host->effects.size(); ++i) {
            const QMap<QString, drift::KeyframeTrack<double>> &params =
                host->effects.at(i).paramKeyframes;
            for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
                if (it.value().isAnimated())
                    out.append(QStringLiteral("fx.%1.%2").arg(i).arg(it.key()));
            }
        }
    }

    const drift::Clip *audioHost =
        effectHostClip(trackIndex, clipIndex, drift::AdjustmentKind::AudioEffects);
    if (audioHost) {
        for (int i = 0; i < audioHost->audioEffects.size(); ++i) {
            const QMap<QString, drift::KeyframeTrack<double>> &params =
                audioHost->audioEffects.at(i).paramKeyframes;
            for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
                if (it.value().isAnimated())
                    out.append(QStringLiteral("afx.%1.%2").arg(i).arg(it.key()));
            }
        }
    }

    // A mask lives on its own adjustment for the same reason, so its scalars come from there.
    // Listed in maskKeyframeProperties() order rather than the map's, so the strip's rows do not
    // reshuffle as tracks are created.
    const drift::Clip *maskHost =
        effectHostClip(trackIndex, clipIndex, drift::AdjustmentKind::Mask);
    if (maskHost) {
        for (const QString &key : drift::maskKeyframeProperties()) {
            const auto it = maskHost->mask.keyframes.constFind(key);
            if (it != maskHost->mask.keyframes.constEnd() && it->isAnimated())
                out.append(QStringLiteral("mask.%1").arg(key));
        }
    }
    // Text and shape scalars live on the clip itself.
    for (const QString &key : drift::textKeyframeProperties(clip.textStyle)) {
        const auto it = clip.textStyle.keyframes.constFind(key);
        if (it != clip.textStyle.keyframes.constEnd() && it->isAnimated())
            out.append(QStringLiteral("text.%1").arg(key));
    }
    if (clip.type == drift::ClipType::Shape) {
        for (const QString &key : drift::shapeKeyframeProperties(clip.shapeStyle)) {
            const auto it = clip.shapeStyle.keyframes.constFind(key);
            if (it != clip.shapeStyle.keyframes.constEnd() && it->isAnimated())
                out.append(QStringLiteral("shape.%1").arg(key));
        }
    }
    if (clip.type == drift::ClipType::Vector) {
        for (auto it = clip.vector.keyframes.constBegin(); it != clip.vector.keyframes.constEnd(); ++it) {
            if (it->isAnimated())
                out.append(QStringLiteral("vector.%1").arg(it.key()));
        }
    }
    if (clip.type == drift::ClipType::Model3d) {
        for (const QString &key : drift::model3dKeyframeProperties()) {
            const auto it = clip.model3d.keyframes.constFind(key);
            if (it != clip.model3d.keyframes.constEnd() && it->isAnimated())
                out.append(QStringLiteral("model3d.%1").arg(key));
        }
    }
    if (clip.type == drift::ClipType::Procedural || clip.type == drift::ClipType::Generator) {
        for (auto it = clip.procedural.paramKeyframes.constBegin(); it != clip.procedural.paramKeyframes.constEnd(); ++it) {
            if (it->isAnimated())
                out.append(QStringLiteral("proc.%1").arg(it.key()));
        }
    }
    if (clip.type == drift::ClipType::Pdf) {
        for (const QString &key : drift::pdfKeyframeProperties()) {
            const auto it = clip.pdf.keyframes.constFind(key);
            if (it != clip.pdf.keyframes.constEnd() && it->isAnimated())
                out.append(QStringLiteral("pdf.%1").arg(key));
        }
    }
    return out;
}

void AppController::setKeyframeInterpolation(int trackIndex, int clipIndex, const QString &prop,
                                             const QString &mode)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    // "fx.<i>.<param>" addresses the effect stack, which now lives on the adjustment
    // linked to this clip. Transform props are untouched by this.
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop, /*createIfMissing=*/true);
    if (!kt || !kt->isAnimated())
        return;

    // Presets act on the key at the playhead. Without one there is nothing to shape — the mode
    // is no longer a property-wide setting that can be armed ahead of the first key.
    const drift::TimeUs local = m_playheadUs - clip.timelineStart;
    const drift::TimeUs at = kt->nearestKeyframe(local, drift::kUsPerSecond / 30);
    if (at < 0)
        return;

    const drift::Project before = m_project;
    kt->setEasing(at, drift::interpolationFromString(mode));

    if (m_positionLinked && (prop == QLatin1String("positionX") || prop == QLatin1String("positionY"))) {
        const QString otherProp = (prop == QLatin1String("positionX")) ? QStringLiteral("positionY") : QStringLiteral("positionX");
        drift::KeyframeTrack<double> *otherKt = keyframeTrackForProp(clip, otherProp, /*createIfMissing=*/false);
        if (otherKt && otherKt->isAnimated()) {
            const drift::TimeUs otherAt = otherKt->nearestKeyframe(local, drift::kUsPerSecond / 30);
            if (otherAt >= 0)
                otherKt->setEasing(otherAt, drift::interpolationFromString(mode));
        }
    }

    pushProjectEdit(before, tr("Keyframe easing changed"));
    finishEdit(tr("Keyframe easing updated"));
}

void AppController::setKeyframeEasingAt(int trackIndex, int clipIndex, const QString &prop,
                                        double atSeconds, const QString &mode)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop, /*createIfMissing=*/false);
    if (!kt || !kt->isAnimated())
        return;

    const drift::TimeUs local = drift::secondsToUs(atSeconds) - clip.timelineStart;
    const drift::TimeUs at = kt->nearestKeyframe(local, drift::kUsPerSecond / 60);
    if (at < 0)
        return;

    const drift::Project before = m_project;
    kt->setEasing(at, drift::interpolationFromString(mode));

    if (m_positionLinked && (prop == QLatin1String("positionX") || prop == QLatin1String("positionY"))) {
        const QString otherProp = (prop == QLatin1String("positionX")) ? QStringLiteral("positionY") : QStringLiteral("positionX");
        drift::KeyframeTrack<double> *otherKt = keyframeTrackForProp(clip, otherProp, /*createIfMissing=*/false);
        if (otherKt && otherKt->isAnimated()) {
            const drift::TimeUs otherAt = otherKt->nearestKeyframe(local, drift::kUsPerSecond / 60);
            if (otherAt >= 0)
                otherKt->setEasing(otherAt, drift::interpolationFromString(mode));
        }
    }

    pushProjectEdit(before, tr("Keyframe easing changed"));
    finishEdit(tr("Keyframe easing updated"));
}

QList<drift::EasingPresetView> AppController::easingPresets() const
{
    constexpr int kSamples = 24;
    QList<drift::EasingPresetView> out;
    for (const drift::EasingPreset &preset : drift::builtinEasingPresets()) {
        out.append(drift::EasingPresetView{preset.id, QCoreApplication::translate("EasingPresets", preset.label.toUtf8().constData()),
                    preset.family, false, drift::easingSpecToView(preset.spec),
                    easingSamplesList(preset.spec, kSamples)});
    }
    for (const drift::UserEasingPreset &preset : drift::EasingPresetStore::instance().all()) {
        out.append(drift::EasingPresetView{preset.id, preset.label, QStringLiteral("user"), true, drift::easingSpecToView(preset.spec),
                    easingSamplesList(preset.spec, kSamples)});
    }
    return out;
}

QList<drift::CurveStyleView> AppController::curveStyles(const QString &domain) const
{
    constexpr int kSamples = 24;
    const auto entry = [](const QString &id, const QString &label, const std::function<double(double)> &fn) {
        QList<QPointF> samples;
        for (int i = 0; i <= kSamples; ++i) {
            const double x = static_cast<double>(i) / kSamples;
            samples.append(QPointF(x, fn(x)));
        }
        return drift::CurveStyleView{id, label, samples};
    };
    QList<drift::CurveStyleView> out;
    if (domain == QLatin1String("fade")) {
        const drift::FadeShape none;
        const auto curve = [&none](drift::FadeCurve c) {
            return [c, &none](double t) { return drift::shapedProgress(t, c, none); };
        };
        out.append(entry(QStringLiteral("linear"), tr("Linear"), curve(drift::FadeCurve::Linear)));
        out.append(entry(QStringLiteral("smooth"), tr("Smooth"), curve(drift::FadeCurve::Smooth)));
        out.append(entry(QStringLiteral("equalPower"), tr("Natural"), curve(drift::FadeCurve::EqualPower)));
        out.append(entry(QStringLiteral("custom"), tr("Custom"), curve(drift::FadeCurve::Smooth)));
    } else if (domain == QLatin1String("text")) {
        const auto ease = [](drift::TextEaseKind kind) {
            return [kind](double t) {
                drift::TextEaseSpec spec;
                spec.kind = kind;
                return spec.value(t);
            };
        };
        out.append(entry(QStringLiteral("linear"), tr("Linear"), ease(drift::TextEaseKind::Linear)));
        out.append(entry(QStringLiteral("easeInOut"), tr("Smooth"), ease(drift::TextEaseKind::EaseInOut)));
        out.append(entry(QStringLiteral("easeOut"), tr("Snappy"), ease(drift::TextEaseKind::EaseOut)));
        out.append(entry(QStringLiteral("back"), tr("Back"), ease(drift::TextEaseKind::Back)));
        out.append(entry(QStringLiteral("bounce"), tr("Bounce"), ease(drift::TextEaseKind::Bounce)));
    }
    return out;
}

QList<QPointF> AppController::easingSamples(const drift::EasingSpecView &spec, int n) const
{
    return easingSamplesList(drift::easingSpecFromView(spec), n);
}

drift::KeyframeSegmentEasing AppController::keyframeSegmentEasing(int trackIndex, int clipIndex, const QString &prop,
                                                                  double atSeconds) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return {};
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return {};

    const drift::Clip &clip = track.clips.at(clipIndex);
    const drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop);
    if (!kt || !kt->isAnimated())
        return {};

    const drift::TimeUs local = drift::secondsToUs(atSeconds) - clip.timelineStart;
    const drift::TimeUs at = kt->nearestKeyframe(local, drift::kUsPerSecond / 60);
    if (at < 0)
        return {};

    const drift::EasingSpec spec = kt->segmentEasing(at);
    QString presetId = drift::matchBuiltinEasingPreset(spec);
    if (presetId.isEmpty()) {
        for (const drift::UserEasingPreset &preset : drift::EasingPresetStore::instance().all()) {
            if (preset.spec.approxEquals(spec)) {
                presetId = preset.id;
                break;
            }
        }
    }

    return {drift::easingSpecToView(spec), presetId, easingSamplesList(spec, 24), kt->keyframes().size() >= 2};
}

bool AppController::shapeKeyframeSegments(int trackIndex, int clipIndex, const QString &prop,
                                          double atSeconds, const drift::EasingSpec &spec,
                                          bool allSegments)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return false;
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return false;

    drift::Clip &clip = track.clips[clipIndex];
    drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop, /*createIfMissing=*/false);
    if (!kt || !kt->isAnimated())
        return false;

    const drift::TimeUs local = drift::secondsToUs(atSeconds) - clip.timelineStart;
    drift::TimeUs at = -1;
    if (!allSegments) {
        at = kt->nearestKeyframe(local, drift::kUsPerSecond / 60);
        if (at < 0)
            return false;
    }

    auto shape = [&](drift::KeyframeTrack<double> *target) {
        if (allSegments)
            target->setSegmentEasingAll(spec);
        else
            target->setSegmentEasing(at, spec);
    };
    shape(kt);

    if (m_positionLinked && (prop == QLatin1String("positionX") || prop == QLatin1String("positionY"))) {
        const QString otherProp = (prop == QLatin1String("positionX")) ? QStringLiteral("positionY") : QStringLiteral("positionX");
        drift::KeyframeTrack<double> *otherKt = keyframeTrackForProp(clip, otherProp, /*createIfMissing=*/false);
        if (otherKt && otherKt->isAnimated()) {
            if (allSegments) {
                shape(otherKt);
            } else {
                const drift::TimeUs otherAt = otherKt->nearestKeyframe(local, drift::kUsPerSecond / 60);
                if (otherAt >= 0)
                    otherKt->setSegmentEasing(otherAt, spec);
            }
        }
    }
    return true;
}

void AppController::setKeyframeSegmentEasing(int trackIndex, int clipIndex, const QString &prop,
                                             double atSeconds, const drift::EasingSpecView &spec)
{
    // Snapshot first, for the same reason as setKeyframeTangents.
    const drift::Project before = m_project;
    if (!shapeKeyframeSegments(trackIndex, clipIndex, prop, atSeconds, drift::easingSpecFromView(spec), false))
        return;
    pushProjectEdit(before, tr("Keyframe easing changed"));
    finishEdit(tr("Keyframe easing updated"));
}

void AppController::previewSetKeyframeSegmentEasing(int trackIndex, int clipIndex, const QString &prop,
                                                    double atSeconds, const drift::EasingSpecView &spec)
{
    if (!shapeKeyframeSegments(trackIndex, clipIndex, prop, atSeconds, drift::easingSpecFromView(spec), false))
        return;
    notifyTracksChanged();
    emit selectedClipDataChanged();
    emit projectMutated();
}

void AppController::applyEasingToAllSegments(int trackIndex, int clipIndex, const QString &prop,
                                             const drift::EasingSpecView &spec)
{
    const drift::Project before = m_project;
    if (!shapeKeyframeSegments(trackIndex, clipIndex, prop, 0.0, drift::easingSpecFromView(spec), true))
        return;
    pushProjectEdit(before, tr("Keyframe easing changed"));
    finishEdit(tr("Keyframe easing updated"));
}

QString AppController::saveEasingPreset(const QString &label, const drift::EasingSpecView &spec)
{
    const QString id = drift::EasingPresetStore::instance().add(label, drift::easingSpecFromView(spec));
    if (!id.isEmpty())
        emit easingPresetsChanged();
    return id;
}

bool AppController::renameEasingPreset(const QString &id, const QString &label)
{
    if (!drift::EasingPresetStore::instance().rename(id, label))
        return false;
    emit easingPresetsChanged();
    return true;
}

bool AppController::deleteEasingPreset(const QString &id)
{
    if (!drift::EasingPresetStore::instance().remove(id))
        return false;
    emit easingPresetsChanged();
    return true;
}

void AppController::copyEasingToClipboard(const drift::EasingSpecView &spec) const
{
    QGuiApplication::clipboard()->setText(drift::easingSpecFromView(spec).toCssString());
}

drift::EasingSpecView AppController::easingFromClipboard() const
{
    const std::optional<drift::EasingSpec> spec =
        drift::EasingSpec::parseCss(QGuiApplication::clipboard()->text());
    if (!spec)
        return {};
    return drift::easingSpecToView(*spec);
}

void AppController::syncLinkedTangents(int trackIndex, int clipIndex, const QString &prop,
                                       double atSeconds, double inDx, double inDy,
                                       double outDx, double outDy, bool corner)
{
    if (!m_positionLinked || (prop != QLatin1String("positionX") && prop != QLatin1String("positionY")))
        return;

    const QString otherProp = (prop == QLatin1String("positionX")) ? QStringLiteral("positionY") : QStringLiteral("positionX");
    drift::Keyframe<double> *otherKey = keyframeAt(trackIndex, clipIndex, otherProp, atSeconds);
    if (!otherKey)
        return;

    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;
    drift::Clip &clip = track.clips[clipIndex];

    const drift::KeyframeTrack<double> *masterTrack = keyframeTrackForProp(clip, prop);
    const drift::KeyframeTrack<double> *slaveTrack = keyframeTrackForProp(clip, otherProp);
    if (!masterTrack || !slaveTrack)
        return;

    const drift::TimeUs local = drift::secondsToUs(atSeconds) - clip.timelineStart;
    const drift::TimeUs masterTime = masterTrack->nearestKeyframe(local, drift::kUsPerSecond / 60);
    const drift::TimeUs slaveTime = slaveTrack->nearestKeyframe(local, drift::kUsPerSecond / 60);
    if (masterTime < 0 || slaveTime < 0)
        return;

    const auto &masterKeys = masterTrack->keyframes();
    const auto &slaveKeys = slaveTrack->keyframes();
    auto masterIt = masterKeys.constFind(masterTime);
    auto slaveIt = slaveKeys.constFind(slaveTime);
    if (masterIt == masterKeys.constEnd() || slaveIt == slaveKeys.constEnd())
        return;

    double otherInDx = inDx;
    double otherOutDx = outDx;

    double otherOutDy = 0.0;
    auto nextMaster = std::next(masterIt);
    auto nextSlave = std::next(slaveIt);
    if (nextMaster != masterKeys.constEnd() && nextSlave != slaveKeys.constEnd()) {
        const double spanMaster = nextMaster.value().value - masterIt.value().value;
        const double spanSlave = nextSlave.value().value - slaveIt.value().value;
        if (std::abs(spanMaster) > 1e-6)
            otherOutDy = outDy * (spanSlave / spanMaster);
        else if (std::abs(outDy) < 1e-6)
            otherOutDy = 0.0;
    }

    double otherInDy = 0.0;
    if (masterIt != masterKeys.constBegin() && slaveIt != slaveKeys.constBegin()) {
        auto prevMaster = std::prev(masterIt);
        auto prevSlave = std::prev(slaveIt);
        const double spanMaster = masterIt.value().value - prevMaster.value().value;
        const double spanSlave = slaveIt.value().value - prevSlave.value().value;
        if (std::abs(spanMaster) > 1e-6)
            otherInDy = inDy * (spanSlave / spanMaster);
        else if (std::abs(inDy) < 1e-6)
            otherInDy = 0.0;
    }

    applyTangents(*otherKey, otherInDx, otherInDy, otherOutDx, otherOutDy, corner);
}

void AppController::setKeyframeTangents(int trackIndex, int clipIndex, const QString &prop,
                                        double atSeconds, double inDx, double inDy, double outDx,
                                        double outDy, bool corner)
{
    // Snapshot first: the key pointer points into the keyframe map, which TrackList's copy does
    // not detach, so a snapshot taken after it would share the map and record the edit as "before".
    const drift::Project before = m_project;
    drift::Keyframe<double> *key = keyframeAt(trackIndex, clipIndex, prop, atSeconds);
    if (!key)
        return;

    applyTangents(*key, inDx, inDy, outDx, outDy, corner);
    syncLinkedTangents(trackIndex, clipIndex, prop, atSeconds, inDx, inDy, outDx, outDy, corner);
    pushProjectEdit(before, tr("Keyframe curve changed"));
    finishEdit(tr("Keyframe curve updated"));
}

void AppController::previewSetKeyframeTangents(int trackIndex, int clipIndex, const QString &prop,
                                               double atSeconds, double inDx, double inDy,
                                               double outDx, double outDy, bool corner)
{
    drift::Keyframe<double> *key = keyframeAt(trackIndex, clipIndex, prop, atSeconds);
    if (!key)
        return;

    applyTangents(*key, inDx, inDy, outDx, outDy, corner);
    syncLinkedTangents(trackIndex, clipIndex, prop, atSeconds, inDx, inDy, outDx, outDy, corner);
    notifyTracksChanged();
    emit selectedClipDataChanged();
    emit projectMutated();
}

void AppController::setKeyframeHold(int trackIndex, int clipIndex, const QString &prop,
                                    double atSeconds, bool hold)
{
    // Snapshot before resolving the key, for the same reason as setKeyframeTangents.
    const drift::Project before = m_project;
    drift::Keyframe<double> *key = keyframeAt(trackIndex, clipIndex, prop, atSeconds);
    if (!key || key->hold == hold)
        return;

    key->hold = hold;
    if (m_positionLinked && (prop == QLatin1String("positionX") || prop == QLatin1String("positionY"))) {
        const QString otherProp = (prop == QLatin1String("positionX")) ? QStringLiteral("positionY") : QStringLiteral("positionX");
        drift::Keyframe<double> *otherKey = keyframeAt(trackIndex, clipIndex, otherProp, atSeconds);
        if (otherKey)
            otherKey->hold = hold;
    }
    pushProjectEdit(before, tr("Keyframe hold changed"));
    finishEdit(hold ? tr("Keyframe holds") : tr("Keyframe interpolates"));
}

bool AppController::setKeyframeSmooth(int trackIndex, int clipIndex, const QString &prop,
                                       double atSeconds, bool all)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return false;
    redirectToKeyframeHost(&trackIndex, &clipIndex, prop);
    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return false;

    const drift::Project before = m_project;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, prop, /*createIfMissing=*/false);
    if (!kt || !kt->isAnimated())
        return false;
    if (all) {
        kt->setSmoothAll();
    } else {
        const drift::TimeUs at = kt->nearestKeyframe(
            drift::secondsToUs(atSeconds) - clip.timelineStart, drift::kUsPerSecond / 60);
        if (at < 0)
            return false;
        kt->setSmooth(at);
    }
    pushProjectEdit(before, tr("Keyframe curve changed"));
    finishEdit(tr("Keyframe curve updated"));
    return true;
}

QString AppController::setClipKeyframes(int trackIndex, int clipIndex,
                                        const QList<KeyframeBatch> &batches, bool replace,
                                        const QString &interpolation)
{
    const drift::Project before = m_project;
    for (const KeyframeBatch &batch : batches) {
        int hostTrack = trackIndex;
        int hostClip = clipIndex;
        redirectToKeyframeHost(&hostTrack, &hostClip, batch.prop);
        if (!isValidClipIndex(hostTrack, hostClip)) {
            m_project = before;
            return batch.prop;
        }
        drift::Clip &clip = m_project.tracks()[hostTrack].clips[hostClip];
        if (replace) {
            if (drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, batch.prop, false))
                kt->clearKeyframes();
        }

        bool wrote = !batch.keys.isEmpty();
        for (const QPointF &key : batch.keys) {
            const drift::TimeUs rel = qBound<drift::TimeUs>(
                0, drift::secondsToUs(key.x()) - clip.timelineStart, clip.timelineDuration);
            if (batch.prop.startsWith(QLatin1String("model3d."))
                && isLegacyModel3dPoseKey(batch.prop.mid(8))) {
                bool any = false;
                for (const auto &write : legacyModel3dPoseWrites(clip, batch.prop.mid(8), key.y(), rel,
                                                                 m_project.height()))
                    any = writeClipPropValue(clip, write.first, rel, write.second, drift::KeyWrite::Explicit, m_recordKeyframes) || any;
                wrote = any;
            } else {
                wrote = writeClipPropValue(clip, batch.prop, rel, key.y(), drift::KeyWrite::Explicit, m_recordKeyframes);
            }
            if (!wrote)
                break;
        }
        drift::KeyframeTrack<double> *kt = keyframeTrackForProp(clip, batch.prop, false);
        if (!wrote || !kt) {
            m_project = before;
            return batch.prop;
        }

        if (interpolation == QLatin1String("smooth")) {
            kt->setSmoothAll();
        } else if (!interpolation.isEmpty()) {
            const drift::Interpolation mode = drift::interpolationFromString(interpolation);
            for (const drift::TimeUs time : kt->keyframes().keys())
                kt->setEasing(time, mode);
        }
    }
    pushProjectEdit(before, tr("Add keyframes"));
    finishEdit(tr("Keyframes set"));
    return {};
}

static void applyDefaultClipLayout(const drift::Project &project, drift::Clip &clip)
{
    // Media resets to how it first landed: its own shape, fitted and centred. Text and shapes keep
    // their box and go back to the canvas centre; everything else follows the canvas.
    clip.positionX = {};
    clip.positionY = {};
    clip.scaleX = {};
    clip.scaleY = {};
    switch (clip.type) {
    case drift::ClipType::Video:
    case drift::ClipType::Image:
    case drift::ClipType::Pdf:
    case drift::ClipType::Vector:
    case drift::ClipType::Model3d:
    case drift::ClipType::Text:
    case drift::ClipType::Subtitle:
    case drift::ClipType::Shape: {
        const QSizeF fit = drift::clipFitFrameSize(project, clip);
        clip.frameW = fit.width();
        clip.frameH = fit.height();
        break;
    }
    default:
        clip.frameW = 0.0;
        clip.frameH = 0.0;
        break;
    }
}

void AppController::resetClipTransform(int trackIndex, int clipIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type == drift::ClipType::Audio)
        return;

    const drift::Project before = m_project;
    clip.opacity = {};
    clip.rotation = {};
    clearClipPose3d(clip);
    clip.flipH = false;
    clip.flipV = false;
    applyDefaultClipLayout(m_project, clip);
    pushProjectEdit(before, tr("Reset transform"));
    finishEdit(tr("Transform reset"));
}

bool AppController::fitClipToFrame(int trackIndex, int clipIndex, bool fill)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (clip.type == drift::ClipType::Audio)
        return false;

    const double canvasW = qMax(1, m_project.width());
    const double canvasH = qMax(1, m_project.height());
    const QSizeF base = drift::clipFitFrameSize(m_project, clip);
    if (base.width() <= 0.0 || base.height() <= 0.0)
        return false;
    const double ratioW = canvasW / base.width();
    const double ratioH = canvasH / base.height();
    const double scale = fill ? qMax(ratioW, ratioH) : qMin(ratioW, ratioH);

    const drift::Project before = m_project;
    const drift::TimeUs relative = clipRelativeUs(clip, m_playheadUs);
    // An untouched track already means the default, so it stays unset rather than gaining a value.
    const auto write = [&](drift::KeyframeTrack<double> &track, double value, double fallback) {
        if (track.isEmpty() && qFuzzyCompare(value + 1.0, fallback + 1.0))
            return;
        writeKeyframeValue(track, relative, value, drift::KeyWrite::Edit, m_recordKeyframes);
    };
    write(clip.scaleX, scale, 1.0);
    write(clip.scaleY, scale, 1.0);
    write(clip.positionX, canvasW / 2.0, canvasW / 2.0);
    write(clip.positionY, canvasH / 2.0, canvasH / 2.0);
    pushProjectEdit(before, fill ? tr("Fill frame") : tr("Fit to frame"));
    finishEdit(fill ? tr("Clip fills the frame") : tr("Clip fits the frame"));
    return true;
}

void AppController::resetClipTransformGroup(int trackIndex, int clipIndex, const QString &group)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Clip &clip = track.clips[clipIndex];
    if (clip.type == drift::ClipType::Audio)
        return;

    const drift::Project before = m_project;
    if (group == QLatin1String("opacity")) {
        clip.opacity = {};
    } else if (group == QLatin1String("rotation")) {
        clip.rotation = {};
    } else if (group == QLatin1String("position")) {
        clip.positionX = {};
        clip.positionY = {};
    } else if (group == QLatin1String("size")) {
        clip.scaleX = {};
        clip.scaleY = {};
    } else {
        return;
    }
    pushProjectEdit(before, tr("Reset transform"));
    finishEdit(tr("Transform reset"));
}

QVariantMap AppController::autoReframeClip(int trackIndex, int clipIndex, double aspect, const QString &mode)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return QVariantMap{{QStringLiteral("error"), QStringLiteral("not_found")}, {QStringLiteral("message"), QStringLiteral("Unknown clip")}};
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (clip.type == drift::ClipType::Audio)
        return QVariantMap{{QStringLiteral("error"), QStringLiteral("type_mismatch")}, {QStringLiteral("message"), QStringLiteral("Cannot reframe an audio clip")}};

    const double canvasW = m_project.width();
    const double canvasH = m_project.height();
    double targetAspect = aspect > 0.01 ? aspect : (9.0 / 16.0);
    const QString m = mode.toLower();

    struct Sample {
        double t = 0.0;
        double cx = 0.5;
        double cy = 0.5;
        double rx = 0.2;
        double ry = 0.25;
    };
    QList<Sample> samples;
    if (m != QLatin1String("center") && !clip.faceTrackPath.isEmpty()) {
        const std::shared_ptr<const drift::FaceTrack> track =
            drift::loadFaceTrackCached(clip.faceTrackPath);
        if (track && !track->isEmpty() && track->fps > 0) {
            const int total = track->frames.size();
            const int cap = 120;
            const int step = qMax(1, (total + cap - 1) / cap);
            for (int i = 0; i < total; i += step) {
                Sample s;
                s.t = double(i) / double(track->fps);
                for (const drift::FaceAnchors &face : track->frames.at(i).faces) {
                    if (!face.valid)
                        continue;
                    s.cx = face.faceCenter.x();
                    s.cy = face.faceCenter.y();
                    s.rx = qMax(0.05, face.faceRx);
                    s.ry = qMax(0.05, face.faceRy);
                    break;
                }
                samples.append(s);
            }
        }
    }
    if (samples.isEmpty()) {
        Sample s;
        s.t = 0.0;
        samples.append(s);
        Sample e;
        e.t = drift::usToSeconds(clip.timelineDuration);
        samples.append(e);
    }

    const int radius = (m == QLatin1String("motion")) ? 4 : 2;
    QList<Sample> smoothed = samples;
    for (int i = 0; i < samples.size(); ++i) {
        double cx = 0, cy = 0, n = 0;
        for (int j = qMax(0, i - radius); j <= qMin(samples.size() - 1, i + radius); ++j) {
            cx += samples.at(j).cx;
            cy += samples.at(j).cy;
            n += 1;
        }
        smoothed[i].cx = cx / n;
        smoothed[i].cy = cy / n;
    }

    // The crop window is in normalised source coordinates, where the two axes have different
    // lengths in pixels. Relating them by the target aspect alone — as this did — treats them as
    // square, which both distorts the picture and zooms far past what was asked for: on a 4K 16:9
    // source a 9:16 request came out as a square box and about a 3x upscale. Dividing the source's
    // own display aspect out is what makes the window the shape the caller asked for.
    double sourceAspect = canvasW / canvasH;
    if (const drift::MediaAsset *asset = m_project.asset(clip.assetId)) {
        if (asset->width > 0 && asset->height > 0)
            sourceAspect = double(asset->width) / double(asset->height);
    }

    // How much of the source ends up across the canvas, at the tightest point. Above 1.0 the crop
    // is being blown up past its own resolution, which no amount of framing can make sharp.
    double tightestScale = 0.0;

    // Where the target-aspect window lands on the canvas. When the canvas already is that aspect
    // this is the whole canvas and the crop fills it. When it is not — a 9:16 crop asked for on a
    // 16:9 timeline, which is the documented use — the window is fitted inside instead. Filling the
    // canvas in that case would mean stretching the picture, and a reframe that distorts the
    // subject has not reframed anything.
    const double frameH = qMin(canvasH, canvasW / targetAspect);
    const double frameW = frameH * targetAspect;
    const double frameX = (canvasW - frameW) * 0.5;
    const double frameY = (canvasH - frameH) * 0.5;

    const drift::ClipLayout restLayout = drift::clipLayoutAt(clip, 0, QSizeF(canvasW, canvasH));
    m_mcpController->beginBatch();
    int keys = 0;
    for (const Sample &s : smoothed) {
        // Crop window of targetAspect centred on the face, in normalised source coords.
        double cropH = qMin(1.0, qMax(s.ry * 2.4, 0.35));
        double cropW = cropH * targetAspect / sourceAspect;
        if (cropW > 1.0) {
            cropW = 1.0;
            cropH = qMin(1.0, cropW * sourceAspect / targetAspect);
        }
        double cropX = qBound(0.0, s.cx - cropW * 0.5, 1.0 - cropW);
        double cropY = qBound(0.0, s.cy - cropH * 0.5, 1.0 - cropH);
        // The whole source, scaled so that its crop window covers exactly the framed area. w/h
        // comes out at the source's own aspect, so nothing is stretched. x/y/w/h is the box on
        // the canvas; it becomes position and scale about the clip's anchor below.
        const double w = frameW / cropW;
        const double h = frameH / cropH;
        const double x = frameX - cropX * w;
        const double y = frameY - cropY * h;
        if (const drift::MediaAsset *asset = m_project.asset(clip.assetId)) {
            if (asset->width > 0)
                tightestScale = qMax(tightestScale, frameW / (cropW * asset->width));
        }
        const double at = drift::usToSeconds(clip.timelineStart) + s.t;
        const double scaleX = w / restLayout.frameW;
        const double scaleY = h / restLayout.frameH;
        setClipKeyframe(trackIndex, clipIndex, QStringLiteral("positionX"), at,
                               x + restLayout.anchorX * scaleX);
        setClipKeyframe(trackIndex, clipIndex, QStringLiteral("positionY"), at,
                               y + restLayout.anchorY * scaleY);
        setClipKeyframe(trackIndex, clipIndex, QStringLiteral("scaleX"), at, scaleX);
        setClipKeyframe(trackIndex, clipIndex, QStringLiteral("scaleY"), at, scaleY);
        keys += 4;
    }
    m_mcpController->endBatch(QStringLiteral("Auto-reframe"), keys > 0);
    QVariantMap reply{{QStringLiteral("keys"), keys},
                      {QStringLiteral("aspect"), drift::mcpdetail::round3(targetAspect)},
                      {QStringLiteral("mode"), m.isEmpty() ? QStringLiteral("face") : m}};
    if (tightestScale > 0.0) {
        // Say how hard the crop is pushing the source, so a caller can see an upscale here rather
        // than discover it as a soft picture in a render.
        reply.insert(QStringLiteral("scale"), drift::mcpdetail::round3(tightestScale));
        if (tightestScale > 1.02)
            reply.insert(QStringLiteral("upscaled"), true);
    }
    return reply;
}

void AppController::autoReframe(int trackIndex, int clipIndex, double aspect, const QString &mode)
{
    const QVariantMap result = autoReframeClip(trackIndex, clipIndex, aspect, mode);
    if (result.contains(QStringLiteral("error"))) {
        setLastMessage(result.value(QStringLiteral("message")).toString(), QStringLiteral("warning"));
        return;
    }
    if (result.value(QStringLiteral("upscaled")).toBool())
        setLastMessage(tr("Reframed, but the crop enlarges the source %1x").arg(result.value(QStringLiteral("scale")).toDouble()), QStringLiteral("warning"));
    else
        setLastMessage(tr("Reframed the clip"));
}
