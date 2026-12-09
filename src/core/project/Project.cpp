#include "core/project/Project.h"

#include "core/base/CameraEuler.h"
#include "core/project/clip/Clip.h"
#include "core/project/SubtitleCue.h"
#include "core/edit/TimelineOps.h"

#include <QDir>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>
#include <QtMath>

#include <algorithm>
#include <type_traits>

namespace drift {

static_assert(std::is_aggregate_v<Bookmark>);

namespace {

// [x, y] for a corner, which is also exactly what files before format 32 wrote for a polygon point;
// otherwise [x, y, inX, inY, outX, outY] with the tangent mode appended unless it is Corner.
QJsonArray maskVertexToJson(const ShapeVertex &v)
{
    QJsonArray a{v.p.x(), v.p.y()};
    if (v.in.isNull() && v.out.isNull() && v.mode == TangentMode::Corner)
        return a;
    a.append(v.in.x());
    a.append(v.in.y());
    a.append(v.out.x());
    a.append(v.out.y());
    if (v.mode != TangentMode::Corner)
        a.append(tangentModeToString(v.mode));
    return a;
}

QVector<ShapeVertex> maskVerticesFromJson(const QJsonArray &array)
{
    QVector<ShapeVertex> out;
    out.reserve(array.size());
    for (const QJsonValue &value : array) {
        const QJsonArray a = value.toArray();
        if (a.size() < 2)
            continue;
        ShapeVertex v;
        v.p = QPointF(a.at(0).toDouble(), a.at(1).toDouble());
        if (a.size() >= 6) {
            v.in = QPointF(a.at(2).toDouble(), a.at(3).toDouble());
            v.out = QPointF(a.at(4).toDouble(), a.at(5).toDouble());
        }
        if (a.size() >= 7)
            v.mode = tangentModeFromString(a.at(6).toString());
        out.append(v);
    }
    return out;
}

QJsonObject maskToJson(const Mask &m)
{
    QJsonArray points;
    for (const ShapeVertex &v : m.vertices)
        points.append(maskVertexToJson(v));

    QJsonObject maskKeyframesJson;
    for (auto it = m.keyframes.constBegin(); it != m.keyframes.constEnd(); ++it) {
        if (it->isEmpty())
            continue;
        maskKeyframesJson.insert(it.key(), keyframesToJson(it.value()));
    }

    // One entry per shape key: [timeUs, [vertex, ...]]. An array rather than an object because
    // the key is a time, and JSON object keys would force it through a string round trip.
    QJsonArray pathKeys;
    for (auto it = m.pathKeys.constBegin(); it != m.pathKeys.constEnd(); ++it) {
        QJsonArray shape;
        for (const ShapeVertex &v : it.value())
            shape.append(maskVertexToJson(v));
        pathKeys.append(QJsonArray{qint64(it.key()), shape});
    }

    QJsonObject object{
        {QStringLiteral("shape"), maskShapeToString(m.shape)},
        {QStringLiteral("op"), maskOpToString(m.op)},
        {QStringLiteral("enabled"), m.enabled},
        {QStringLiteral("name"), m.name},
        {QStringLiteral("cropShape"), m.cropShape},
        {QStringLiteral("x"), m.x},
        {QStringLiteral("y"), m.y},
        {QStringLiteral("w"), m.w},
        {QStringLiteral("h"), m.h},
        {QStringLiteral("rotation"), m.rotation},
        {QStringLiteral("feather"), m.feather},
        {QStringLiteral("roundness"), m.roundness},
        {QStringLiteral("invert"), m.invert},
        {QStringLiteral("points"), points},
        {QStringLiteral("mediaPath"), m.mediaPath},
        {QStringLiteral("mediaFgrPath"), m.mediaFgrPath},
        {QStringLiteral("mediaSrcOffsetUs"), qint64(m.mediaSrcOffsetUs)},
        {QStringLiteral("mediaFit"), maskMediaFitToString(m.mediaFit)},
        {QStringLiteral("mediaChannel"), maskMediaChannelToString(m.mediaChannel)},
        {QStringLiteral("mediaLoop"), m.mediaLoop},
        {QStringLiteral("mediaTimeBase"), maskMediaTimeBaseToString(m.mediaTimeBase)},
        {QStringLiteral("keyframes"), maskKeyframesJson},
        {QStringLiteral("pathKeys"), pathKeys},
    };
    if (m.lockAspect)
        object.insert(QStringLiteral("lockAspect"), true);
    if (!m.sequenceId.isEmpty())
        object.insert(QStringLiteral("sequenceId"), m.sequenceId);
    if (m.faceSlot >= 0)
        object.insert(QStringLiteral("faceSlot"), m.faceSlot);
    if (!m.mediaPatches.isEmpty()) {
        QJsonArray patches;
        for (auto it = m.mediaPatches.constBegin(); it != m.mediaPatches.constEnd(); ++it)
            patches.append(QJsonObject{{QStringLiteral("t"), qint64(it.key())}, {QStringLiteral("path"), it.value()}});
        object.insert(QStringLiteral("patches"), patches);
    }
    return object;
}

Mask maskFromJson(const QJsonObject &o)
{
    Mask m;
    if (o.isEmpty())
        return m;
    const QString shapeName = o.value(QStringLiteral("shape")).toString();
    m.shape = maskShapeFromString(shapeName);
    m.x = o.value(QStringLiteral("x")).toDouble(m.x);
    m.y = o.value(QStringLiteral("y")).toDouble(m.y);
    m.w = o.value(QStringLiteral("w")).toDouble(m.w);
    m.h = o.value(QStringLiteral("h")).toDouble(m.h);
    m.rotation = o.value(QStringLiteral("rotation")).toDouble(m.rotation);
    m.feather = o.value(QStringLiteral("feather")).toDouble(m.feather);
    m.roundness = o.value(QStringLiteral("roundness")).toDouble(m.roundness);
    m.invert = o.value(QStringLiteral("invert")).toBool(m.invert);
    m.lockAspect = o.value(QStringLiteral("lockAspect")).toBool(false);
    m.sequenceId = o.value(QStringLiteral("sequenceId")).toString();
    m.op = maskOpFromString(o.value(QStringLiteral("op")).toString());
    m.enabled = o.value(QStringLiteral("enabled")).toBool(m.enabled);
    m.name = o.value(QStringLiteral("name")).toString(m.name);
    m.cropShape = o.value(QStringLiteral("cropShape")).toString();
    m.faceSlot = o.value(QStringLiteral("faceSlot")).toInt(m.faceSlot);
    // Media was called "matte" before v5 and only ever backed a segmentation cutout, so the old
    // keys map straight across.
    m.mediaPath = o.value(QStringLiteral("mediaPath"))
                      .toString(o.value(QStringLiteral("mattePath")).toString(m.mediaPath));
    m.mediaFgrPath = o.value(QStringLiteral("mediaFgrPath"))
                         .toString(o.value(QStringLiteral("matteFgrPath")).toString(m.mediaFgrPath));
    m.mediaSrcOffsetUs = TimeUs(
        o.value(QStringLiteral("mediaSrcOffsetUs"))
            .toInteger(o.value(QStringLiteral("matteSrcOffsetUs")).toInteger(m.mediaSrcOffsetUs)));
    m.mediaFit = maskMediaFitFromString(o.value(QStringLiteral("mediaFit")).toString());
    m.mediaChannel = maskMediaChannelFromString(o.value(QStringLiteral("mediaChannel")).toString());
    m.mediaLoop = o.value(QStringLiteral("mediaLoop")).toBool(m.mediaLoop);
    m.mediaTimeBase = maskMediaTimeBaseFromString(o.value(QStringLiteral("mediaTimeBase")).toString());
    // Format 32 widened a vertex from [x, y] to the form maskVertexToJson writes. The corner form is
    // unchanged, so a polygon from an older file reads as corner-only vertices with no migration pass.
    m.vertices = maskVerticesFromJson(o.value(QStringLiteral("points")).toArray());

    const QJsonObject maskKeyframesJson = o.value(QStringLiteral("keyframes")).toObject();
    for (auto it = maskKeyframesJson.constBegin(); it != maskKeyframesJson.constEnd(); ++it)
        m.keyframes.insert(it.key(), keyframesFromJson(it.value().toObject()));

    for (const QJsonValue &value : o.value(QStringLiteral("pathKeys")).toArray()) {
        const QJsonArray entry = value.toArray();
        if (entry.size() < 2)
            continue;
        m.pathKeys.insert(TimeUs(entry.at(0).toInteger()), maskVerticesFromJson(entry.at(1).toArray()));
    }

    for (const QJsonValue &value : o.value(QStringLiteral("patches")).toArray()) {
        const QJsonObject patch = value.toObject();
        const QString path = patch.value(QStringLiteral("path")).toString();
        if (!path.isEmpty())
            m.mediaPatches.insert(TimeUs(patch.value(QStringLiteral("t")).toInteger()), path);
    }

    // A pre-v5 "matte" had no geometry: every consumer bailed out before reading the rect and
    // bound the coverage map over the whole frame. Media *is* placed by that rect, so the
    // serialized defaults (w = h = 0.6) would suddenly shrink an old cutout to 60% and crop the
    // subject. Full-frame is what it always rendered as.
    if (shapeName == QStringLiteral("matte")) {
        m.x = 0.5;
        m.y = 0.5;
        m.w = 1.0;
        m.h = 1.0;
        m.rotation = 0.0;
        m.feather = 0.0;
    }
    return m;
}

QJsonObject transitionToJson(const Transition &t)
{
    QJsonObject params;
    for (auto it = t.parameters.constBegin(); it != t.parameters.constEnd(); ++it)
        params.insert(it.key(), QJsonValue::fromVariant(it.value()));

    // "kind" holds the transition package id. The pre-shader enum serialized the same strings,
    // so projects written by older builds keep loading.
    QJsonObject o{
        {QStringLiteral("id"), t.id},
        {QStringLiteral("fromClipId"), t.fromClipId},
        {QStringLiteral("toClipId"), t.toClipId},
        {QStringLiteral("kind"), t.kindId},
        {QStringLiteral("parameters"), params},
        {QStringLiteral("durationUs"), static_cast<double>(t.durationUs)},
    };
    // Written only when set, so a project with no eased transition round-trips byte-identically
    // to what older builds produced.
    if (t.easingCurve != FadeCurve::Linear) {
        o.insert(QStringLiteral("easingCurve"), fadeCurveToString(t.easingCurve));
        if ((t.easingCurve == FadeCurve::Custom && !t.easingShape.isEmpty())
            || t.easingCurve == FadeCurve::Bezier) {
            o.insert(QStringLiteral("easingShape"), t.easingShape.toJson());
        }
    }
    return o;
}

Transition transitionFromJson(const QJsonObject &o)
{
    Transition t;
    if (o.isEmpty())
        return t;
    t.id = o.value(QStringLiteral("id")).toString();
    t.fromClipId = o.value(QStringLiteral("fromClipId")).toString();
    t.toClipId = o.value(QStringLiteral("toClipId")).toString();
    const QString kind = o.value(QStringLiteral("kind")).toString();
    if (!kind.isEmpty())
        t.kindId = kind;
    const QJsonObject params = o.value(QStringLiteral("parameters")).toObject();
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
        t.parameters.insert(it.key(), it.value().toVariant());
    t.durationUs = static_cast<TimeUs>(o.value(QStringLiteral("durationUs")).toDouble(t.durationUs));
    if (o.contains(QStringLiteral("easingCurve")))
        t.easingCurve = fadeCurveFromString(o.value(QStringLiteral("easingCurve")).toString());
    t.easingShape = FadeShape::fromJson(o.value(QStringLiteral("easingShape")));
    return t;
}

QJsonObject backgroundToJson(const Background &bg)
{
    QJsonObject object{
        {QStringLiteral("kind"), backgroundKindToString(bg.kind)},
        {QStringLiteral("color"), bg.color.name(QColor::HexArgb)},
        {QStringLiteral("blurStrength"), bg.blurStrength},
    };
    // Keep the serialized background of existing 100% bakes identical.
    if (bg.blurScalePercent != Background::minBlurScalePercent)
        object.insert(QStringLiteral("blurScalePercent"), bg.blurScalePercent);
    return object;
}

Background backgroundFromJson(const QJsonObject &o)
{
    Background bg;
    if (o.isEmpty())
        return bg; // old projects: default solid black
    bg.kind = backgroundKindFromString(o.value(QStringLiteral("kind")).toString());
    bg.color = QColor(o.value(QStringLiteral("color")).toString(QStringLiteral("#ff000000")));
    bg.blurStrength = o.value(QStringLiteral("blurStrength")).toDouble(bg.blurStrength);
    // Version 47 added blur scale. Older projects default to 100%.
    bg.blurScalePercent = o.value(QStringLiteral("blurScalePercent")).toInt(bg.blurScalePercent);
    return bg;
}

QJsonArray cueWordsToJson(const QList<CueWord> &words)
{
    QJsonArray array;
    for (const CueWord &word : words) {
        QJsonObject object{
            {QStringLiteral("startUs"), static_cast<double>(word.startUs)},
            {QStringLiteral("endUs"), static_cast<double>(word.endUs)},
            {QStringLiteral("text"), word.text},
        };
        if (word.role >= 0)
            object.insert(QStringLiteral("role"), word.role);
        if (!word.emoji.isEmpty())
            object.insert(QStringLiteral("emoji"), word.emoji);
        if (word.hidden)
            object.insert(QStringLiteral("hidden"), true);
        if (word.locked)
            object.insert(QStringLiteral("locked"), true);
        if (word.confidence >= 0.f)
            object.insert(QStringLiteral("confidence"), std::round(word.confidence * 1000.0) / 1000.0);
        if (word.style && !word.style->isDefault()) {
            QJsonObject style{{QStringLiteral("color"), word.style->color},
                              {QStringLiteral("scale"), word.style->scale}};
            if (word.style->bold)
                style.insert(QStringLiteral("bold"), true);
            if (word.style->italic)
                style.insert(QStringLiteral("italic"), true);
            object.insert(QStringLiteral("style"), style);
        }
        array.append(object);
    }
    return array;
}

QList<CueWord> cueWordsFromJson(const QJsonArray &array)
{
    QList<CueWord> words;
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        CueWord word;
        word.startUs = static_cast<TimeUs>(object.value(QStringLiteral("startUs")).toDouble());
        word.endUs = static_cast<TimeUs>(object.value(QStringLiteral("endUs")).toDouble());
        word.text = object.value(QStringLiteral("text")).toString();
        word.role = object.value(QStringLiteral("role")).toInt(-1);
        word.emoji = object.value(QStringLiteral("emoji")).toString();
        word.hidden = object.value(QStringLiteral("hidden")).toBool();
        word.locked = object.value(QStringLiteral("locked")).toBool();
        word.confidence = static_cast<float>(object.value(QStringLiteral("confidence")).toDouble(-1.0));
        if (object.contains(QStringLiteral("style"))) {
            const QJsonObject style = object.value(QStringLiteral("style")).toObject();
            WordStyleOverride ov;
            ov.color = style.value(QStringLiteral("color")).toString();
            ov.scale = style.value(QStringLiteral("scale")).toDouble(1.0);
            ov.bold = style.value(QStringLiteral("bold")).toBool();
            ov.italic = style.value(QStringLiteral("italic")).toBool();
            word.style = ov;
        }
        words.append(word);
    }
    return words;
}

QJsonArray subtitleCuesToJson(const QList<SubtitleCue> &cues)
{
    QJsonArray array;
    for (const SubtitleCue &cue : cues) {
        QJsonObject object{
            {QStringLiteral("startUs"), static_cast<double>(cue.startUs)},
            {QStringLiteral("endUs"), static_cast<double>(cue.endUs)},
            {QStringLiteral("text"), cue.text},
        };
        if (!cue.source.isEmpty())
            object.insert(QStringLiteral("source"), cue.source);
        if (!cue.words.isEmpty())
            object.insert(QStringLiteral("words"), cueWordsToJson(cue.words));
        if (!cue.styleId.isEmpty())
            object.insert(QStringLiteral("styleId"), cue.styleId);
        if (!cue.styleOverride.isEmpty())
            object.insert(QStringLiteral("styleOverride"), cue.styleOverride);
        array.append(object);
    }
    return array;
}

QList<SubtitleCue> subtitleCuesFromJson(const QJsonArray &array)
{
    QList<SubtitleCue> cues;
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        SubtitleCue cue;
        cue.startUs = static_cast<TimeUs>(object.value(QStringLiteral("startUs")).toDouble());
        cue.endUs = static_cast<TimeUs>(object.value(QStringLiteral("endUs")).toDouble());
        cue.text = object.value(QStringLiteral("text")).toString();
        cue.source = object.value(QStringLiteral("source")).toString();
        cue.words = cueWordsFromJson(object.value(QStringLiteral("words")).toArray());
        cue.styleId = object.value(QStringLiteral("styleId")).toString();
        cue.styleOverride = object.value(QStringLiteral("styleOverride")).toObject();
        cues.append(cue);
    }
    sortSubtitleCues(cues);
    return cues;
}

QJsonObject clipToJson(const Clip &clip)
{
    QJsonObject json{
        {QStringLiteral("id"), clip.id},
        {QStringLiteral("assetId"), clip.assetId},
        {QStringLiteral("linkId"), clip.linkId},
        {QStringLiteral("sourceVideoClipId"), clip.sourceVideoClipId},
        {QStringLiteral("linkLoose"), clip.linkLoose},
        {QStringLiteral("suppressEmbeddedAudio"), clip.suppressEmbeddedAudio},
        {QStringLiteral("audioStreamIndex"), clip.audioStreamIndex},
        {QStringLiteral("type"), clipTypeToString(clip.type)},
        {QStringLiteral("adjustmentKind"), adjustmentKindToString(clip.adjustmentKind)},
        {QStringLiteral("linkedClipId"), clip.linkedClipId},
        {QStringLiteral("name"), clip.name},
        {QStringLiteral("textContent"), clip.textContent},
        {QStringLiteral("textStyle"), textStyleToJson(clip.textStyle)},
        {QStringLiteral("subtitleCues"), subtitleCuesToJson(clip.subtitleCues)},
        {QStringLiteral("shapeStyle"), shapeStyleToJson(clip.shapeStyle)},
        {QStringLiteral("path"), clip.path},
        {QStringLiteral("thumbnailPath"), clip.thumbnailPath},
        {QStringLiteral("filmstripPath"), clip.filmstripPath},
        {QStringLiteral("emoji"), clip.emoji},
        {QStringLiteral("blendMode"), blendModeToString(clip.blendMode)},
        {QStringLiteral("speed"), clip.speed},
        {QStringLiteral("speedCurve"), clip.speedCurve.toJson()},
        {QStringLiteral("reverse"), clip.reverse},
        {QStringLiteral("loop"), clip.loop},
        {QStringLiteral("loopOffsetUs"), qint64(clip.loopOffsetUs)},
        {QStringLiteral("flipH"), clip.flipH},
        {QStringLiteral("flipV"), clip.flipV},
        {QStringLiteral("mask"), maskToJson(clip.mask)},
        {QStringLiteral("faceTrackPath"), clip.faceTrackPath},
        {QStringLiteral("faceTrackSrcOffsetUs"), qint64(clip.faceTrackSrcOffsetUs)},
        {QStringLiteral("depthPath"), clip.depthPath},
        {QStringLiteral("stabilizeMode"), stabilizeModeToString(clip.stabilizeMode)},
        {QStringLiteral("stabilizeSmoothing"), clip.stabilizeSmoothing},
        {QStringLiteral("stabilizeTripod"), clip.stabilizeTripod},
        {QStringLiteral("stabilizeAppliedSmoothing"), clip.stabilizeAppliedSmoothing},
        {QStringLiteral("stabilizeAppliedTripod"), clip.stabilizeAppliedTripod},
        {QStringLiteral("stabilizeAppliedMode"), stabilizeModeToString(clip.stabilizeAppliedMode)},
        {QStringLiteral("stabilizeHasRestPose"), clip.stabilizeHasRestPose},
        {QStringLiteral("stabilizeRestX"), clip.stabilizeRestX},
        {QStringLiteral("stabilizeRestY"), clip.stabilizeRestY},
        {QStringLiteral("stabilizeRestW"), clip.stabilizeRestW},
        {QStringLiteral("stabilizeRestH"), clip.stabilizeRestH},
        {QStringLiteral("stabilizeRestRot"), clip.stabilizeRestRot},
        {QStringLiteral("fadeInUs"), static_cast<double>(clip.fadeInUs)},
        {QStringLiteral("fadeOutUs"), static_cast<double>(clip.fadeOutUs)},
        {QStringLiteral("fadeInCurve"), fadeCurveToString(clip.fadeInCurve)},
        {QStringLiteral("fadeInShape"), clip.fadeInShape.toJson()},
        {QStringLiteral("fadeOutCurve"), fadeCurveToString(clip.fadeOutCurve)},
        {QStringLiteral("fadeOutShape"), clip.fadeOutShape.toJson()},
        {QStringLiteral("animIn"), clipAnimationToJson(clip.animIn)},
        {QStringLiteral("animOut"), clipAnimationToJson(clip.animOut)},
        {QStringLiteral("timelineStartUs"), static_cast<double>(clip.timelineStart)},
        {QStringLiteral("timelineDurationUs"), static_cast<double>(clip.timelineDuration)},
        {QStringLiteral("srcInUs"), static_cast<double>(clip.srcIn)},
        {QStringLiteral("srcOutUs"), static_cast<double>(clip.srcOut)},
        {QStringLiteral("volume"), keyframesToJson(clip.volume)},
        {QStringLiteral("pan"), clip.pan},
        {QStringLiteral("opacity"), keyframesToJson(clip.opacity)},
        {QStringLiteral("positionX"), keyframesToJson(clip.positionX)},
        {QStringLiteral("positionY"), keyframesToJson(clip.positionY)},
        {QStringLiteral("scaleX"), keyframesToJson(clip.scaleX)},
        {QStringLiteral("scaleY"), keyframesToJson(clip.scaleY)},
        {QStringLiteral("rotation"), keyframesToJson(clip.rotation)},
        {QStringLiteral("rotationCorrection"), clip.rotationCorrection},
        {QStringLiteral("effects"), effectsToJson(clip.effects)},
        {QStringLiteral("audioEffects"), effectsToJson(clip.audioEffects)},
    };
    if (clip.hiddenInLane)
        json.insert(QStringLiteral("hiddenInLane"), true);
    if (!clip.enabled)
        json.insert(QStringLiteral("enabled"), false);
    if (clip.audioFadeInUs > 0)
        json.insert(QStringLiteral("audioFadeInUs"), static_cast<double>(clip.audioFadeInUs));
    if (clip.audioFadeOutUs > 0)
        json.insert(QStringLiteral("audioFadeOutUs"), static_cast<double>(clip.audioFadeOutUs));
    // Only vector clips carry a document, and an inline one can run to megabytes.
    if (clip.type == ClipType::Vector)
        json.insert(QStringLiteral("vector"), clip.vector.toJson());
    if (clip.type == ClipType::Model3d)
        json.insert(QStringLiteral("model3d"), clip.model3d.toJson());
    if (clip.type == ClipType::Pdf)
        json.insert(QStringLiteral("pdf"), clip.pdf.toJson());
    if (clip.type == ClipType::Procedural || clip.type == ClipType::Generator)
        json.insert(QStringLiteral("procedural"), clip.procedural.toJson());
    if (!clip.textScript.isEmpty())
        json.insert(QStringLiteral("textScript"), clip.textScript);
    if (!clip.preservePitch)
        json.insert(QStringLiteral("preservePitch"), false);
    if (!clip.sequenceId.isEmpty())
        json.insert(QStringLiteral("sequenceId"), clip.sequenceId);
    if (clip.sourceFrame != QRectF(0, 0, 1, 1))
        json.insert(QStringLiteral("sourceFrame"), drift::sourceFrameToJson(clip.sourceFrame));
    if (clip.sourceFrameAngle != 0.0)
        json.insert(QStringLiteral("sourceFrameAngle"), clip.sourceFrameAngle);
    if (!clip.motionTrackers.isEmpty()) {
        QJsonArray trackers;
        for (const MotionTracker &tracker : clip.motionTrackers)
            trackers.append(toJson(tracker));
        json.insert(QStringLiteral("motionTrackers"), trackers);
    }
    if (clip.layer3d)
        json.insert(QStringLiteral("layer3d"), true);
    if (clip.depthOcclude)
        json.insert(QStringLiteral("depthOcclude"), true);
    if (clip.motionBlur != ClipMotionBlur{}) {
        json.insert(QStringLiteral("motionBlur"),
                    QJsonObject{{QStringLiteral("enabled"), clip.motionBlur.enabled},
                                {QStringLiteral("shutterAngle"), clip.motionBlur.shutterAngle},
                                {QStringLiteral("quality"),
                                 motionBlurQualityToString(clip.motionBlur.quality)}});
    }
    if (clip.aimAtTarget)
        json.insert(QStringLiteral("aimAtTarget"), true);
    if (!clip.rotationX.isEmpty())
        json.insert(QStringLiteral("rotationX"), keyframesToJson(clip.rotationX));
    if (!clip.rotationY.isEmpty())
        json.insert(QStringLiteral("rotationY"), keyframesToJson(clip.rotationY));
    if (!clip.positionZ.isEmpty())
        json.insert(QStringLiteral("z"), keyframesToJson(clip.positionZ));
    if (!clip.perspective.isEmpty())
        json.insert(QStringLiteral("perspective"), keyframesToJson(clip.perspective));
    if (clip.frameW > 0.0)
        json.insert(QStringLiteral("frameW"), clip.frameW);
    if (clip.frameH > 0.0)
        json.insert(QStringLiteral("frameH"), clip.frameH);
    if (!clip.anchorX.isEmpty())
        json.insert(QStringLiteral("anchorX"), keyframesToJson(clip.anchorX));
    if (!clip.anchorY.isEmpty())
        json.insert(QStringLiteral("anchorY"), keyframesToJson(clip.anchorY));
    if (!clip.anchorZ.isEmpty())
        json.insert(QStringLiteral("anchorZ"), keyframesToJson(clip.anchorZ));
    if (!clip.label.isEmpty())
        json.insert(QStringLiteral("label"), clip.label);
    if (!clip.textWordRoles.isEmpty()) {
        QJsonObject roles;
        for (auto it = clip.textWordRoles.constBegin(); it != clip.textWordRoles.constEnd(); ++it)
            roles.insert(QString::number(it.key()), it.value());
        json.insert(QStringLiteral("textWordRoles"), roles);
    }
    if (!clip.generatedBy.isEmpty())
        json.insert(QStringLiteral("generatedBy"), clip.generatedBy);
    return json;
}

KeyframeTrack<double> singleKeyframe(double value)
{
    KeyframeTrack<double> track;
    track.setKeyframe(0, value);
    return track;
}

// Until migrateClipLayoutTo31 runs, a clip read from a version <= 30 file holds its old top-left rect
// in positionX/positionY/scaleX/scaleY, as x/y/width/height, so the earlier migrations that work
// in that model can run unchanged.
void applyLegacyFractionalLayout(Clip &clip, const KeyframeTrack<double> &posX,
                                 const KeyframeTrack<double> &posY, const KeyframeTrack<double> &scale,
                                 int canvasW, int canvasH)
{
    const double cx = (posX.isEmpty() ? 0.5 : posX.evaluateAt(0)) * canvasW;
    const double cy = (posY.isEmpty() ? 0.5 : posY.evaluateAt(0)) * canvasH;
    const double s = scale.isEmpty() ? 1.0 : scale.evaluateAt(0);
    const double w = qMax(1.0, canvasW * s);
    const double h = qMax(1.0, canvasH * s);
    clip.positionX = singleKeyframe(cx - w * 0.5);
    clip.positionY = singleKeyframe(cy - h * 0.5);
    clip.scaleX = singleKeyframe(w);
    clip.scaleY = singleKeyframe(h);

    // Preserve the shape of the primary legacy track. Only Hold actually survives the collapse
    // to a single key — with nothing to interpolate towards, Linear and Ease are the same
    // thing — but Hold means "stay here", which still reads on a lone key.
    if (!posX.isEmpty()) {
        const Interpolation mode = posX.easingAt(posX.keyframes().firstKey());
        for (KeyframeTrack<double> *kt :
             {&clip.positionX, &clip.positionY, &clip.scaleX, &clip.scaleY}) {
            if (!kt->isEmpty())
                kt->setEasing(kt->keyframes().firstKey(), mode);
        }
    }
}

// Before version 30 an animation of kind "fade" owned the edge's opacity ramp and every motion
// kind also faded opacity in while it ran. Opacity and volume now belong to the fade layer alone,
// so those ramps move there and the animation slot keeps only transform motion.
void migrateClipFadeLayers(Clip &clip, int version)
{
    const bool visual = clip.type != ClipType::Audio && clip.type != ClipType::Subtitle;
    const auto edge = [&](ClipAnimation &anim, TimeUs &fadeUs, FadeCurve &curve, FadeShape &shape) {
        if (anim.kindId == QLatin1String("fade")) {
            if (anim.durationUs > 0) {
                fadeUs = anim.durationUs;
                curve = anim.curve;
                shape = anim.shape;
            }
            anim = ClipAnimation{};
        } else if (version < 30 && visual && isBuiltinClipAnimation(anim.kindId)
                   && anim.durationUs > 0 && fadeUs == 0) {
            fadeUs = anim.kindId == QLatin1String("bounce") ? anim.durationUs / 4 : anim.durationUs;
            curve = anim.curve;
            shape = anim.shape;
        }
    };
    edge(clip.animIn, clip.fadeInUs, clip.fadeInCurve, clip.fadeInShape);
    edge(clip.animOut, clip.fadeOutUs, clip.fadeOutCurve, clip.fadeOutShape);
}

Clip clipFromJsonV2(const QJsonObject &object, int version, int canvasW = 1920, int canvasH = 1080)
{
    Clip clip;
    clip.id = object.value(QStringLiteral("id")).toString(QUuid::createUuid().toString(QUuid::WithoutBraces));
    clip.assetId = object.value(QStringLiteral("assetId")).toString();
    clip.linkId = object.value(QStringLiteral("linkId")).toString();
    clip.sourceVideoClipId = object.value(QStringLiteral("sourceVideoClipId")).toString();
    clip.linkLoose = object.value(QStringLiteral("linkLoose")).toBool(false);
    clip.suppressEmbeddedAudio = object.value(QStringLiteral("suppressEmbeddedAudio")).toBool(false);
    clip.audioStreamIndex = object.value(QStringLiteral("audioStreamIndex")).toInt(0);
    clip.type = clipTypeFromString(object.value(QStringLiteral("type")).toString());
    clip.adjustmentKind =
        adjustmentKindFromString(object.value(QStringLiteral("adjustmentKind")).toString());
    clip.linkedClipId = object.value(QStringLiteral("linkedClipId")).toString();
    clip.hiddenInLane = object.value(QStringLiteral("hiddenInLane")).toBool(false);
    clip.name = object.value(QStringLiteral("name")).toString();
    clip.label = object.value(QStringLiteral("label")).toString();
    clip.generatedBy = object.value(QStringLiteral("generatedBy")).toString();
    clip.textContent = object.value(QStringLiteral("textContent")).toString();
    clip.textScript = object.value(QStringLiteral("textScript")).toString();
    clip.textStyle = textStyleFromJson(object.value(QStringLiteral("textStyle")).toObject());
    {
        const QJsonObject roles = object.value(QStringLiteral("textWordRoles")).toObject();
        for (auto it = roles.constBegin(); it != roles.constEnd(); ++it)
            clip.textWordRoles.insert(it.key().toInt(), it.value().toInt());
    }
    clip.subtitleCues = subtitleCuesFromJson(object.value(QStringLiteral("subtitleCues")).toArray());
    clip.shapeStyle = shapeStyleFromJson(object.value(QStringLiteral("shapeStyle")).toObject());
    clip.vector = VectorSource::fromJson(object.value(QStringLiteral("vector")).toObject());
    clip.model3d = Model3dSource::fromJson(object.value(QStringLiteral("model3d")).toObject());
    clip.pdf = PdfSource::fromJson(object.value(QStringLiteral("pdf")).toObject());
    clip.procedural = ProceduralSource::fromJson(object.value(QStringLiteral("procedural")).toObject());
    clip.sequenceId = object.value(QStringLiteral("sequenceId")).toString();
    clip.path = object.value(QStringLiteral("path")).toString();
    clip.sourceFrame = drift::sourceFrameFromJson(object.value(QStringLiteral("sourceFrame")).toArray());
    clip.sourceFrameAngle = drift::normalizedSourceAngle(object.value(QStringLiteral("sourceFrameAngle")).toDouble());
    clip.thumbnailPath = object.value(QStringLiteral("thumbnailPath")).toString();
    clip.filmstripPath = object.value(QStringLiteral("filmstripPath")).toString();
    clip.emoji = object.value(QStringLiteral("emoji")).toString();
    clip.blendMode = blendModeFromString(object.value(QStringLiteral("blendMode")).toString());
    clip.speed = object.value(QStringLiteral("speed")).toDouble(1.0);
    clip.preservePitch = object.value(QStringLiteral("preservePitch")).toBool(true);
    clip.speedCurve = SpeedCurve::fromJson(object.value(QStringLiteral("speedCurve")).toArray());
    clip.reverse = object.value(QStringLiteral("reverse")).toBool(false);
    clip.loop = object.value(QStringLiteral("loop")).toBool(false);
    clip.loopOffsetUs = object.value(QStringLiteral("loopOffsetUs")).toInteger(0);
    clip.enabled = object.value(QStringLiteral("enabled")).toBool(true);
    clip.flipH = object.value(QStringLiteral("flipH")).toBool(false);
    clip.flipV = object.value(QStringLiteral("flipV")).toBool(false);
    clip.mask = maskFromJson(object.value(QStringLiteral("mask")).toObject());
    clip.faceTrackPath = object.value(QStringLiteral("faceTrackPath")).toString();
    clip.faceTrackSrcOffsetUs =
        TimeUs(object.value(QStringLiteral("faceTrackSrcOffsetUs")).toInteger(0));
    clip.depthPath = object.value(QStringLiteral("depthPath")).toString();
    for (const QJsonValue &value : object.value(QStringLiteral("motionTrackers")).toArray())
        clip.motionTrackers.append(motionTrackerFromJson(value.toObject()));
    clip.legacyStabilizePath = object.value(QStringLiteral("stabilizePath")).toString();
    clip.stabilizeMode =
        stabilizeModeFromString(object.value(QStringLiteral("stabilizeMode")).toString());
    clip.stabilizeSmoothing = object.value(QStringLiteral("stabilizeSmoothing")).toInt(15);
    clip.stabilizeTripod = object.value(QStringLiteral("stabilizeTripod")).toBool(false);
    clip.stabilizeAppliedSmoothing = object.value(QStringLiteral("stabilizeAppliedSmoothing")).toInt(-1);
    clip.stabilizeAppliedTripod = object.value(QStringLiteral("stabilizeAppliedTripod")).toBool(false);
    clip.stabilizeAppliedMode =
        stabilizeModeFromString(object.value(QStringLiteral("stabilizeAppliedMode")).toString());
    clip.stabilizeHasRestPose = object.value(QStringLiteral("stabilizeHasRestPose")).toBool(false);
    clip.stabilizeRestX = object.value(QStringLiteral("stabilizeRestX")).toDouble(0.0);
    clip.stabilizeRestY = object.value(QStringLiteral("stabilizeRestY")).toDouble(0.0);
    clip.stabilizeRestW = object.value(QStringLiteral("stabilizeRestW")).toDouble(0.0);
    clip.stabilizeRestH = object.value(QStringLiteral("stabilizeRestH")).toDouble(0.0);
    clip.stabilizeRestRot = object.value(QStringLiteral("stabilizeRestRot")).toDouble(0.0);
    // Older projects stored a bake without recording which settings produced it.
    // Treat the current sliders as applied so the inspector does not warn spuriously.
    if (!clip.legacyStabilizePath.isEmpty() && clip.stabilizeAppliedSmoothing < 0) {
        clip.stabilizeAppliedSmoothing = clip.stabilizeSmoothing;
        clip.stabilizeAppliedTripod = clip.stabilizeTripod;
        clip.stabilizeAppliedMode = StabilizeMode::Bake;
    }
    clip.fadeInUs = static_cast<TimeUs>(object.value(QStringLiteral("fadeInUs")).toDouble());
    clip.fadeOutUs = static_cast<TimeUs>(object.value(QStringLiteral("fadeOutUs")).toDouble());
    clip.audioFadeInUs = static_cast<TimeUs>(object.value(QStringLiteral("audioFadeInUs")).toDouble());
    clip.audioFadeOutUs = static_cast<TimeUs>(object.value(QStringLiteral("audioFadeOutUs")).toDouble());
    const FadeCurve legacyCurve = fadeCurveFromString(object.value(QStringLiteral("fadeCurve")).toString());
    const FadeShape legacyShape = FadeShape::fromJson(object.value(QStringLiteral("fadeShape")));
    clip.fadeInCurve = object.contains(QStringLiteral("fadeInCurve"))
        ? fadeCurveFromString(object.value(QStringLiteral("fadeInCurve")).toString())
        : legacyCurve;
    clip.fadeInShape = object.contains(QStringLiteral("fadeInShape"))
        ? FadeShape::fromJson(object.value(QStringLiteral("fadeInShape")))
        : legacyShape;
    clip.fadeOutCurve = object.contains(QStringLiteral("fadeOutCurve"))
        ? fadeCurveFromString(object.value(QStringLiteral("fadeOutCurve")).toString())
        : legacyCurve;
    clip.fadeOutShape = object.contains(QStringLiteral("fadeOutShape"))
        ? FadeShape::fromJson(object.value(QStringLiteral("fadeOutShape")))
        : legacyShape;
    clip.animIn = clipAnimationFromJson(object.value(QStringLiteral("animIn")).toObject());
    clip.animOut = clipAnimationFromJson(object.value(QStringLiteral("animOut")).toObject());
    migrateClipFadeLayers(clip, version);
    clip.timelineStart = static_cast<TimeUs>(object.value(QStringLiteral("timelineStartUs")).toDouble());
    clip.timelineDuration = static_cast<TimeUs>(object.value(QStringLiteral("timelineDurationUs")).toDouble());
    clip.srcIn = static_cast<TimeUs>(object.value(QStringLiteral("srcInUs")).toDouble());
    clip.srcOut = static_cast<TimeUs>(object.value(QStringLiteral("srcOutUs")).toDouble());
    if (object.value(QStringLiteral("volume")).isObject()) {
        clip.volume = keyframesFromJson(object.value(QStringLiteral("volume")).toObject());
    } else {
        clip.volume.setKeyframe(0, object.value(QStringLiteral("volume")).toDouble(1.0));
    }
    clip.pan = object.value(QStringLiteral("pan")).toDouble(0.0);
    clip.opacity = keyframesFromJson(object.value(QStringLiteral("opacity")).toObject());
    clip.rotation = keyframesFromJson(object.value(QStringLiteral("rotation")).toObject());
    clip.rotationX = keyframesFromJson(object.value(QStringLiteral("rotationX")).toObject());
    clip.rotationY = keyframesFromJson(object.value(QStringLiteral("rotationY")).toObject());
    clip.positionZ = keyframesFromJson(object.value(QStringLiteral("z")).toObject());
    clip.perspective = keyframesFromJson(object.value(QStringLiteral("perspective")).toObject());
    clip.anchorX = keyframesFromJson(object.value(QStringLiteral("anchorX")).toObject());
    clip.anchorY = keyframesFromJson(object.value(QStringLiteral("anchorY")).toObject());
    clip.anchorZ = keyframesFromJson(object.value(QStringLiteral("anchorZ")).toObject());
    clip.layer3d = object.value(QStringLiteral("layer3d")).toBool(false) || !clip.rotationX.isEmpty()
                   || !clip.rotationY.isEmpty() || !clip.positionZ.isEmpty()
                   || !clip.perspective.isEmpty() || !clip.anchorX.isEmpty() || !clip.anchorY.isEmpty()
                   || !clip.anchorZ.isEmpty();
    // Only meaningful with a 3D pose, so a file that somehow carries it without one is read as
    // off rather than trusted — the compositor enforces the same rule.
    clip.depthOcclude =
        clip.layer3d && object.value(QStringLiteral("depthOcclude")).toBool(false);
    const QJsonObject motionBlur = object.value(QStringLiteral("motionBlur")).toObject();
    clip.motionBlur.enabled = motionBlur.value(QStringLiteral("enabled")).toBool(false);
    clip.motionBlur.shutterAngle =
        std::clamp(motionBlur.value(QStringLiteral("shutterAngle")).toDouble(180.0), 0.0, 360.0);
    clip.motionBlur.quality =
        motionBlurQualityFromString(motionBlur.value(QStringLiteral("quality")).toString());
    clip.aimAtTarget = object.value(QStringLiteral("aimAtTarget")).toBool(false);
    clip.rotationCorrection = object.value(QStringLiteral("rotationCorrection")).toInt(0);
    clip.effects = effectsFromJson(object.value(QStringLiteral("effects")).toArray());
    clip.audioEffects = effectsFromJson(object.value(QStringLiteral("audioEffects")).toArray());

    const bool hasPixelLayout = object.value(QStringLiteral("x")).isObject()
                                || object.value(QStringLiteral("width")).isObject();
    if (version >= 31) {
        clip.positionX = keyframesFromJson(object.value(QStringLiteral("positionX")).toObject());
        clip.positionY = keyframesFromJson(object.value(QStringLiteral("positionY")).toObject());
        clip.scaleX = keyframesFromJson(object.value(QStringLiteral("scaleX")).toObject());
        clip.scaleY = keyframesFromJson(object.value(QStringLiteral("scaleY")).toObject());
        clip.frameW = object.value(QStringLiteral("frameW")).toDouble(0.0);
        clip.frameH = object.value(QStringLiteral("frameH")).toDouble(0.0);
    } else if (hasPixelLayout) {
        clip.positionX = keyframesFromJson(object.value(QStringLiteral("x")).toObject());
        clip.positionY = keyframesFromJson(object.value(QStringLiteral("y")).toObject());
        clip.scaleX = keyframesFromJson(object.value(QStringLiteral("width")).toObject());
        clip.scaleY = keyframesFromJson(object.value(QStringLiteral("height")).toObject());
    } else {
        applyLegacyFractionalLayout(clip,
                                    keyframesFromJson(object.value(QStringLiteral("posX")).toObject()),
                                    keyframesFromJson(object.value(QStringLiteral("posY")).toObject()),
                                    keyframesFromJson(object.value(QStringLiteral("scale")).toObject()),
                                    qMax(1, canvasW), qMax(1, canvasH));
    }
    return clip;
}

Clip clipFromJsonV1(const QJsonObject &object, const QList<QString> &assetOrder)
{
    Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.name = object.value(QStringLiteral("name")).toString();
    clip.path = object.value(QStringLiteral("path")).toString();
    clip.sourceFrame = drift::sourceFrameFromJson(object.value(QStringLiteral("sourceFrame")).toArray());
    clip.sourceFrameAngle = drift::normalizedSourceAngle(object.value(QStringLiteral("sourceFrameAngle")).toDouble());
    clip.type = clipTypeFromString(object.value(QStringLiteral("kind")).toString());
    clip.textContent = object.value(QStringLiteral("textContent")).toString();
    clip.thumbnailPath = object.value(QStringLiteral("thumbnailPath")).toString();
    clip.filmstripPath = object.value(QStringLiteral("filmstripPath")).toString();
    clip.timelineStart = secondsToUs(object.value(QStringLiteral("start")).toDouble());
    clip.timelineDuration = secondsToUs(object.value(QStringLiteral("duration")).toDouble());
    clip.srcIn = secondsToUs(object.value(QStringLiteral("inPoint")).toDouble());
    clip.srcOut = secondsToUs(object.value(QStringLiteral("outPoint")).toDouble());

    const int assetIndex = object.value(QStringLiteral("assetIndex")).toInt(-1);
    if (assetIndex >= 0 && assetIndex < assetOrder.size())
        clip.assetId = assetOrder.at(assetIndex);

    return clip;
}

QJsonObject assetToJson(const MediaAsset &asset)
{
    QJsonObject object{
        {QStringLiteral("id"), asset.id},
        {QStringLiteral("name"), asset.name},
        {QStringLiteral("kind"), mediaKindToString(asset.kind)},
        {QStringLiteral("durationUs"), static_cast<double>(asset.durationUs)},
        {QStringLiteral("duration"), asset.durationLabel},
        {QStringLiteral("path"), asset.path},
        {QStringLiteral("width"), asset.width},
        {QStringLiteral("height"), asset.height},
        {QStringLiteral("fps"), asset.fps},
        {QStringLiteral("rotationDegrees"), asset.rotationDegrees},
        {QStringLiteral("rotationOverride"), asset.rotationOverride},
        {QStringLiteral("trimInUs"), static_cast<double>(asset.trimInUs)},
        {QStringLiteral("trimOutUs"), static_cast<double>(asset.trimOutUs)},
        {QStringLiteral("sampleRate"), asset.sampleRate},
        {QStringLiteral("channels"), asset.channels},
        {QStringLiteral("codecName"), asset.codecName},
        {QStringLiteral("thumbnailPath"), asset.thumbnailPath},
        {QStringLiteral("filmstripPath"), asset.filmstripPath},
    };
    if (asset.hasAudioKnown)
        object.insert(QStringLiteral("hasAudio"), asset.hasAudio);
    if (asset.frameRateKnown)
        object.insert(QStringLiteral("variableFrameRate"), asset.variableFrameRate);
    if (asset.editFriendly)
        object.insert(QStringLiteral("editFriendly"), true);
    // Only when set, so a desktop project's JSON is byte-for-byte what it was before the key
    // existed. Older builds ignore the key; a project without it simply reads back empty.
    if (!asset.sourceUri.isEmpty())
        object.insert(QStringLiteral("sourceUri"), asset.sourceUri);
    if (!asset.folderId.isEmpty())
        object.insert(QStringLiteral("folderId"), asset.folderId);
    if (!asset.sequenceId.isEmpty())
        object.insert(QStringLiteral("sequenceId"), asset.sequenceId);
    if (!asset.generator.isEmpty())
        object.insert(QStringLiteral("generator"), asset.generator);
    if (!asset.generatedBy.isEmpty())
        object.insert(QStringLiteral("generatedBy"), asset.generatedBy);
    // Only when known, like the keys above: an older project round-trips unchanged.
    if (drift::sourceFingerprintKnown(asset)) {
        object.insert(QStringLiteral("sourceSize"), static_cast<double>(asset.sourceSize));
        object.insert(QStringLiteral("sourceModifiedMs"), static_cast<double>(asset.sourceModifiedMs));
    }
    if (asset.sourceFrame != QRectF(0, 0, 1, 1))
        object.insert(QStringLiteral("sourceFrame"), drift::sourceFrameToJson(asset.sourceFrame));
    if (asset.rating != 0)
        object.insert(QStringLiteral("rating"), asset.rating);
    if (!asset.maskRole.isEmpty())
        object.insert(QStringLiteral("maskRole"), asset.maskRole);
    if (!asset.ranges.isEmpty()) {
        QJsonArray ranges;
        for (const drift::SourceRange &range : asset.ranges)
            ranges.append(drift::toJson(range));
        object.insert(QStringLiteral("ranges"), ranges);
    }
    if (!asset.markers.isEmpty()) {
        QJsonArray markers;
        for (const drift::SourceMarker &marker : asset.markers)
            markers.append(drift::toJson(marker));
        object.insert(QStringLiteral("markers"), markers);
    }
    return object;
}

MediaAsset assetFromJsonV2(const QJsonObject &object)
{
    MediaAsset asset;
    asset.id = object.value(QStringLiteral("id")).toString(QUuid::createUuid().toString(QUuid::WithoutBraces));
    asset.name = object.value(QStringLiteral("name")).toString();
    asset.kind = mediaKindFromString(object.value(QStringLiteral("kind")).toString());
    asset.durationUs = static_cast<TimeUs>(object.value(QStringLiteral("durationUs")).toDouble());
    asset.durationLabel = object.value(QStringLiteral("duration")).toString();
    asset.path = object.value(QStringLiteral("path")).toString();
    asset.sourceFrame = drift::sourceFrameFromJson(object.value(QStringLiteral("sourceFrame")).toArray());
    asset.sourceUri = object.value(QStringLiteral("sourceUri")).toString();
    asset.width = object.value(QStringLiteral("width")).toInt();
    asset.height = object.value(QStringLiteral("height")).toInt();
    asset.fps = object.value(QStringLiteral("fps")).toDouble();
    asset.rotationDegrees = object.value(QStringLiteral("rotationDegrees")).toInt();
    asset.rotationOverride = object.value(QStringLiteral("rotationOverride")).toInt(-1);
    asset.trimInUs = static_cast<TimeUs>(object.value(QStringLiteral("trimInUs")).toDouble(0));
    asset.trimOutUs = static_cast<TimeUs>(object.value(QStringLiteral("trimOutUs")).toDouble(-1));
    asset.sampleRate = object.value(QStringLiteral("sampleRate")).toInt();
    asset.channels = object.value(QStringLiteral("channels")).toInt();
    asset.codecName = object.value(QStringLiteral("codecName")).toString();
    asset.thumbnailPath = object.value(QStringLiteral("thumbnailPath")).toString();
    asset.filmstripPath = object.value(QStringLiteral("filmstripPath")).toString();
    asset.folderId = object.value(QStringLiteral("folderId")).toString();
    asset.sequenceId = object.value(QStringLiteral("sequenceId")).toString();
    asset.generator = object.value(QStringLiteral("generator")).toObject();
    asset.generatedBy = object.value(QStringLiteral("generatedBy")).toString();
    asset.sourceSize = static_cast<qint64>(object.value(QStringLiteral("sourceSize")).toDouble());
    asset.sourceModifiedMs =
        static_cast<qint64>(object.value(QStringLiteral("sourceModifiedMs")).toDouble());
    asset.rating = qBound(-1, object.value(QStringLiteral("rating")).toInt(), 1);
    asset.maskRole = object.value(QStringLiteral("maskRole")).toString();
    for (const QJsonValue &value : object.value(QStringLiteral("ranges")).toArray())
        asset.ranges.append(drift::sourceRangeFromJson(value.toObject()));
    for (const QJsonValue &value : object.value(QStringLiteral("markers")).toArray())
        asset.markers.append(drift::sourceMarkerFromJson(value.toObject()));
    if (object.contains(QStringLiteral("variableFrameRate"))) {
        asset.frameRateKnown = true;
        asset.variableFrameRate = object.value(QStringLiteral("variableFrameRate")).toBool();
    }
    asset.editFriendly = object.value(QStringLiteral("editFriendly")).toBool();
    if (object.contains(QStringLiteral("hasAudio"))) {
        asset.hasAudioKnown = true;
        asset.hasAudio = object.value(QStringLiteral("hasAudio")).toBool();
    } else if (asset.channels > 0 || asset.sampleRate > 0) {
        asset.hasAudioKnown = true;
        asset.hasAudio = true;
    }
    return asset;
}

MediaAsset assetFromJsonV1(const QJsonObject &object)
{
    MediaAsset asset;
    asset.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    asset.name = object.value(QStringLiteral("name")).toString();
    asset.kind = mediaKindFromString(object.value(QStringLiteral("kind")).toString());
    asset.durationLabel = object.value(QStringLiteral("duration")).toString();
    asset.durationUs = secondsToUs(object.value(QStringLiteral("durationSeconds")).toDouble());
    asset.path = object.value(QStringLiteral("path")).toString();
    asset.sourceFrame = drift::sourceFrameFromJson(object.value(QStringLiteral("sourceFrame")).toArray());
    asset.thumbnailPath = object.value(QStringLiteral("thumbnailPath")).toString();
    asset.filmstripPath = object.value(QStringLiteral("filmstripPath")).toString();
    return asset;
}

} // namespace

QJsonObject clipJson(const Clip &clip)
{
    return clipToJson(clip);
}

QJsonObject assetJson(const MediaAsset &asset)
{
    return assetToJson(asset);
}

QJsonObject transitionJson(const Transition &transition)
{
    return transitionToJson(transition);
}

void Project::resetToDefaultTimeline()
{
    m_tracks = {
        {.type = TrackType::Video},
    };
    ensureTrackIds();
    m_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_createdAt = QDateTime::currentDateTimeUtc();
    m_modifiedAt = m_createdAt;
}

void Project::ensureTrackIds()
{
    drift::ensureTrackIds(m_tracks);
}

QString projectPathKey(const QString &id)
{
    if (id.isEmpty())
        return {};
    const QUuid uuid = QUuid::fromString(id);
    if (!uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id)
        return id;
    return QLatin1Char('x')
        + QString::fromLatin1(QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex().left(32));
}

QString bundleMediaKey(const QString &id, const QString &bundlePath)
{
    const QString key = projectPathKey(id);
    if (!key.isEmpty())
        return key;
    const QByteArray path = QFileInfo(bundlePath).absoluteFilePath().toUtf8();
    return QLatin1Char('b')
        + QString::fromLatin1(QCryptographicHash::hash(path, QCryptographicHash::Sha256).toHex().left(32));
}

void ensureTrackIds(QList<Track> &tracks)
{
    QSet<QString> seen;
    for (Track &track : tracks) {
        // A duplicated id is as bad as a missing one — a copy/paste of a whole track would
        // otherwise give two tracks the same parent handle.
        if (track.id.isEmpty() || seen.contains(track.id))
            track.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        seen.insert(track.id);
    }

    for (Track &track : tracks) {
        if (track.parentTrackId.isEmpty())
            continue;
        // An orphaned lane becomes a standalone adjustment track rather than vanishing: losing
        // the parent must not silently delete the user's effects.
        if (!seen.contains(track.parentTrackId) || track.parentTrackId == track.id) {
            track.parentTrackId.clear();
            track.adjustmentScope = AdjustmentScope::AllBelow;
        }
    }

    // Default labels ("Video 2") take each track's own number, so adding, deleting or reordering
    // tracks renumbers nothing. A track without one (new, or from a project saved before numbers)
    // or with one already taken lower down gets the next free number of its kind. When several
    // need one, they're numbered from the bottom up, since new tracks go on top, except audio:
    // extracted and companion audio goes below the rest, so audio counts from the top, which also
    // keeps the labels a project saved before numbers showed for its audio.
    QHash<QString, int> highest;
    QHash<QString, QSet<int>> used;
    QList<int> pending;
    for (int i = int(tracks.size()) - 1; i >= 0; --i) {
        Track &track = tracks[i];
        const QString kind = trackNumberKind(track);
        if (kind.isEmpty()) {
            track.number = 0;
            continue;
        }
        if (track.number > 0 && !used.value(kind).contains(track.number)) {
            used[kind].insert(track.number);
            highest[kind] = qMax(highest.value(kind), track.number);
        } else {
            pending.append(i);
        }
    }
    const auto assign = [&](int i) {
        Track &track = tracks[i];
        track.number = ++highest[trackNumberKind(track)];
    };
    for (const int i : std::as_const(pending)) // bottom up
        if (tracks.at(i).type != TrackType::Audio)
            assign(i);
    for (auto it = pending.crbegin(); it != pending.crend(); ++it) // top down
        if (tracks.at(*it).type == TrackType::Audio)
            assign(*it);
}

int Project::trackIndexById(const QString &id) const
{
    if (id.isEmpty())
        return -1;
    for (int i = 0; i < m_tracks.size(); ++i) {
        if (m_tracks.at(i).id == id)
            return i;
    }
    return -1;
}

TimeUs Project::durationUs() const
{
    return sequenceDurationUs(m_activeSequenceId);
}

const QList<Track> &Project::sequenceTracks(const QString &id) const
{
    if (id == m_activeSequenceId)
        return m_tracks;
    if (id.isEmpty())
        return m_rootTracks;
    static const TrackList kNone;
    const auto it = m_sequences.constFind(id);
    return it == m_sequences.constEnd() ? kNone : it->tracks;
}

TimeUs Project::sequenceDurationUs(const QString &id) const
{
    TimeUs maxEnd = 0;
    for (const Track &track : sequenceTracks(id)) {
        for (const Clip &clip : track.clips)
            maxEnd = qMax(maxEnd, clip.timelineEnd());
    }
    return maxEnd;
}

bool Project::activateSequence(const QString &id)
{
    if (id == m_activeSequenceId)
        return true;
    if (!id.isEmpty() && !m_sequences.contains(id))
        return false;
    TrackList &from = m_activeSequenceId.isEmpty() ? m_rootTracks : m_sequences[m_activeSequenceId].tracks;
    from.swap(m_tracks);
    TrackList &to = id.isEmpty() ? m_rootTracks : m_sequences[id].tracks;
    m_tracks.swap(to);
    to.clear();
    m_activeSequenceId = id;
    return true;
}

Project Project::sequenceView(const QString &id) const
{
    Project view = *this;
    view.activateSequence(id);
    return view;
}

Project Project::exportView(const QString &id) const
{
    Project view = sequenceView(id);
    view.forEachTrackList([](QList<Track> &tracks) {
        for (Track &track : tracks) {
            if (track.excludeFromExport) {
                track.hidden = true;
                track.muted = true;
                track.solo = false;
            }
        }
    });
    return view;
}

bool Project::hasExportExcludedTracks() const
{
    bool any = false;
    forEachTrackList([&any](const QList<Track> &tracks) {
        for (const Track &track : tracks)
            any = any || track.excludeFromExport;
    });
    return any;
}

QString Project::addSequence(TrackList tracks, const QString &preferredId)
{
    Sequence sequence;
    sequence.id = !preferredId.isEmpty() ? preferredId : QUuid::createUuid().toString(QUuid::WithoutBraces);
    sequence.tracks = std::move(tracks);
    drift::ensureTrackIds(sequence.tracks);
    m_sequences.insert(sequence.id, sequence);
    return sequence.id;
}

void Project::removeSequence(const QString &id)
{
    if (id.isEmpty() || id == m_activeSequenceId)
        return;
    m_sequences.remove(id);
    m_openSequenceTabs.removeAll(id);
}

namespace {

void detachEffect(Effect &effect)
{
    effect.parameters.detach();
    for (auto it = effect.parameters.begin(); it != effect.parameters.end(); ++it)
        it.value().detach();
    effect.paramKeyframes.detach();
    for (auto it = effect.paramKeyframes.begin(); it != effect.paramKeyframes.end(); ++it)
        it.value().detachSharedData();
}

void detachClip(Clip &clip)
{
    clip.opacity.detachSharedData();
    clip.positionX.detachSharedData();
    clip.positionY.detachSharedData();
    clip.scaleX.detachSharedData();
    clip.scaleY.detachSharedData();
    clip.rotation.detachSharedData();
    clip.rotationX.detachSharedData();
    clip.rotationY.detachSharedData();
    clip.positionZ.detachSharedData();
    clip.perspective.detachSharedData();
    clip.anchorX.detachSharedData();
    clip.anchorY.detachSharedData();
    clip.anchorZ.detachSharedData();
    clip.volume.detachSharedData();
    clip.speedCurve.detachSharedData();
    clip.mask.vertices.detach();
    clip.mask.pathKeys.detach();
    clip.mask.mediaPatches.detach();
    for (auto it = clip.mask.pathKeys.begin(); it != clip.mask.pathKeys.end(); ++it)
        it.value().detach();
    clip.mask.keyframes.detach();
    for (auto it = clip.mask.keyframes.begin(); it != clip.mask.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.subtitleCues.detach();
    clip.vector.slotValues.detach();
    clip.vector.keyframes.detach();
    for (auto it = clip.vector.keyframes.begin(); it != clip.vector.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.model3d.animations.detach();
    clip.model3d.keyframes.detach();
    for (auto it = clip.model3d.keyframes.begin(); it != clip.model3d.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.procedural.parameters.detach();
    clip.procedural.paramKeyframes.detach();
    for (auto it = clip.procedural.paramKeyframes.begin(); it != clip.procedural.paramKeyframes.end(); ++it)
        it.value().detachSharedData();
    clip.pdf.pageSizes.detach();
    clip.pdf.keyframes.detach();
    for (auto it = clip.pdf.keyframes.begin(); it != clip.pdf.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.textStyle.keyframes.detach();
    for (auto it = clip.textStyle.keyframes.begin(); it != clip.textStyle.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.shapeStyle.layers.detach();
    clip.shapeStyle.keyframes.detach();
    for (auto it = clip.shapeStyle.keyframes.begin(); it != clip.shapeStyle.keyframes.end(); ++it)
        it.value().detachSharedData();
    clip.effects.detach();
    for (Effect &effect : clip.effects)
        detachEffect(effect);
    clip.audioEffects.detach();
    for (Effect &effect : clip.audioEffects)
        detachEffect(effect);
}

void detachTrack(Track &track)
{
    track.clips.detach();
    for (Clip &clip : track.clips)
        detachClip(clip);
    track.transitions.detach();
    for (Transition &transition : track.transitions) {
        transition.parameters.detach();
        for (auto it = transition.parameters.begin(); it != transition.parameters.end(); ++it)
            it.value().detach();
    }
}

} // namespace

Project Project::detachedCopy() const
{
    Project out = *this;
    out.m_tracks.detach();
    for (Track &track : out.m_tracks)
        detachTrack(track);
    out.m_rootTracks.detach();
    for (Track &track : out.m_rootTracks)
        detachTrack(track);
    out.m_sequences.detach();
    for (Sequence &sequence : out.m_sequences) {
        sequence.tracks.detach();
        for (Track &track : sequence.tracks)
            detachTrack(track);
    }
    out.m_openSequenceTabs.detach();
    out.m_bookmarks.detach();
    out.m_assetOrder.detach();
    out.m_assetsById.detach();
    out.m_binFolderOrder.detach();
    out.m_binFoldersById.detach();
    out.m_transcripts.detach();
    return out;
}

void Project::setTranscript(const QString &assetId, TranscriptPtr transcript)
{
    if (transcript)
        m_transcripts.insert(assetId, std::move(transcript));
    else
        m_transcripts.remove(assetId);
}

QString Project::addAsset(MediaAsset asset)
{
    if (asset.id.isEmpty())
        asset.id = QUuid::createUuid().toString(QUuid::WithoutBraces);

    m_assetsById.insert(asset.id, asset);
    if (!m_assetOrder.contains(asset.id))
        m_assetOrder.append(asset.id);
    return asset.id;
}

MediaAsset *Project::asset(const QString &id)
{
    auto it = m_assetsById.find(id);
    return it == m_assetsById.end() ? nullptr : &it.value();
}

const MediaAsset *Project::asset(const QString &id) const
{
    auto it = m_assetsById.constFind(id);
    return it == m_assetsById.constEnd() ? nullptr : &it.value();
}

QString Project::textureSourcePath(const TextTexture &texture) const
{
    if (const MediaAsset *source = texture.assetId.isEmpty() ? nullptr : asset(texture.assetId))
        return source->path;
    return texture.path;
}

int Project::assetIndex(const QString &id) const
{
    return m_assetOrder.indexOf(id);
}

QString Project::assetIdAt(int index) const
{
    if (index < 0 || index >= m_assetOrder.size())
        return {};
    return m_assetOrder.at(index);
}

QString Project::addBinFolder(BinFolder folder)
{
    if (folder.id.isEmpty())
        folder.id = QUuid::createUuid().toString(QUuid::WithoutBraces);

    m_binFoldersById.insert(folder.id, folder);
    if (!m_binFolderOrder.contains(folder.id))
        m_binFolderOrder.append(folder.id);
    return folder.id;
}

BinFolder *Project::binFolder(const QString &id)
{
    auto it = m_binFoldersById.find(id);
    return it == m_binFoldersById.end() ? nullptr : &it.value();
}

const BinFolder *Project::binFolder(const QString &id) const
{
    auto it = m_binFoldersById.constFind(id);
    return it == m_binFoldersById.constEnd() ? nullptr : &it.value();
}

int Project::binFolderIndex(const QString &id) const
{
    return m_binFolderOrder.indexOf(id);
}

QString Project::binFolderIdAt(int index) const
{
    if (index < 0 || index >= m_binFolderOrder.size())
        return {};
    return m_binFolderOrder.at(index);
}

namespace {

constexpr double kDefaultClipPerspectiveLegacy = 2000.0;

// A legacy model track with one sign flipped, tangents included.
KeyframeTrack<double> scaledTrack(const KeyframeTrack<double> &source, double sign)
{
    KeyframeTrack<double> out;
    out.setEnabled(source.enabled());
    for (auto it = source.keyframes().constBegin(); it != source.keyframes().constEnd(); ++it) {
        Keyframe<double> key = it.value();
        key.value *= sign;
        key.inDy *= sign;
        key.outDy *= sign;
        out.setKeyframe(it.key(), key);
    }
    return out;
}

// Version 22 moved the 3D world from "origin at the canvas centre, +z toward the viewer" (left-
// handed) to "origin at the canvas top-left, +z away" (right-handed), After Effects style. In
// stored terms that is a conjugation by F = diag(1, 1, -1) plus the origin shift, which the
// layout does not see (the layout was already the rect's top-left corner):
//  - positionZ changes sign;
//  - F Rx(a) F = Rx(-a) and F Ry(b) F = Ry(-b), F Rz(c) F = Rz(c): rotationX and rotationY change
//    sign (tangents too) and the in-plane rotation stays, in the unchanged X, Y, Z order;
//  - model lights already ran z away from the viewer, so they now agree with the clips and stay;
//  - an empty perspective track used to mean 2000 px and now means "derive from the project
//    height", so a 3D layer that relied on it gets the old value written down.
// Version 45 moved a text video fill from a file path to a bin asset. A path the bin already holds becomes
// a reference to that asset; any other path stays as it was, and the fill keeps playing it from there.
void migrateTextVideoFillsTo45(Project &project)
{
    QHash<QString, QString> assetByPath;
    for (const QString &id : project.assetOrder())
        if (const MediaAsset *asset = project.asset(id))
            assetByPath.insert(QDir::cleanPath(asset->path), id);
    project.forEachTrackList([&](QList<Track> &tracks) {
        for (Track &track : tracks) {
            for (Clip &clip : track.clips) {
                for (TextShadingLayer &layer : clip.textStyle.layers) {
                    TextTexture &texture = layer.paint.texture;
                    if (!videoFillOf(layer) || !texture.assetId.isEmpty())
                        continue;
                    const QString id = assetByPath.value(QDir::cleanPath(texture.path));
                    if (id.isEmpty())
                        continue;
                    texture.assetId = id;
                    texture.path.clear();
                }
            }
        }
    });
}

// Camera clips are skipped here; migrateCameraTo22 rewrites them.
void migrateWorldTo22(QList<Track> &tracks)
{
    for (Track &track : tracks) {
        for (Clip &clip : track.clips) {
            if (isCameraClip(clip))
                continue;
            clip.rotationX = scaledTrack(clip.rotationX, -1.0);
            clip.rotationY = scaledTrack(clip.rotationY, -1.0);
            clip.positionZ = scaledTrack(clip.positionZ, -1.0);
            if (clip.layer3d && clip.perspective.isEmpty())
                clip.perspective.setKeyframe(0, kDefaultClipPerspectiveLegacy);
        }
    }
}

// Version 22 also reworked the camera. It used to be stored in a camera frame (canvas-centred, y
// down, +z toward the viewer) as C = Rx·Ry·Rz·T(P) with the eye at C·(0, 0, d), d being the
// "perspective" track. It is now stored as the eye itself in the world (x, y, positionZ), the yaw-
// first rotation Ry·Rx·Rz (rotationY, rotationX, rotation) and the zoom (perspective). For every
// time at which any of the old tracks has a key, and at the clip start, the old camera is
// evaluated and written back as one key of each new track, so the image is identical at those
// times. The keys are plain linear ones: the tangents and eases of the old tracks described paths
// through the old parameters, and between keys the new tracks interpolate the eye and the angles
// directly, so the in-between path can differ. Euler angles are unwrapped from key to key so
// interpolation never spins the long way round.
void migrateCameraTo22(QList<Track> &tracks, double width, double height)
{
    QHash<QString, double> lensAtStart;
    for (Track &track : tracks) {
        for (Clip &clip : track.clips) {
            if (!isCameraClip(clip))
                continue;
            const KeyframeTrack<double> *sources[] = {&clip.positionX, &clip.positionY, &clip.positionZ,
                                                      &clip.rotationX,  &clip.rotationY,  &clip.rotation,
                                                      &clip.perspective};
            lensAtStart.insert(clip.id, std::max(1.0, clip.perspective.isEmpty()
                                                          ? kDefaultClipPerspectiveLegacy
                                                          : clip.perspective.evaluateAt(0)));
            QList<TimeUs> times{0};
            for (const KeyframeTrack<double> *source : sources)
                times.append(source->keyframes().keys());
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end()), times.end());

            const auto at = [](const KeyframeTrack<double> &t, TimeUs time, double fallback) {
                return t.isEmpty() ? fallback : t.evaluateAt(time);
            };
            KeyframeTrack<double> x, y, z, rx, ry, rz, zoom;
            double previous[3] = {0.0, 0.0, 0.0};
            for (const TimeUs time : times) {
                const double d = std::max(1.0, at(clip.perspective, time, kDefaultClipPerspectiveLegacy));
                const double p[3] = {at(clip.positionX, time, 0.0), at(clip.positionY, time, 0.0),
                                     at(clip.positionZ, time, 0.0)};
                const double rot[3] = {at(clip.rotationX, time, 0.0), at(clip.rotationY, time, 0.0),
                                       at(clip.rotation, time, 0.0)};
                const QMatrix4x4 world = cameraWorldFromLegacy(p, rot, d, width, height);
                const QVector3D eye = world.map(QVector3D(0.f, 0.f, 0.f));
                QMatrix4x4 turn = world;
                turn.setColumn(3, QVector4D(0.f, 0.f, 0.f, 1.f));
                double angles[3];
                cameraEulerFromMatrix(turn, previous, angles);
                std::copy(angles, angles + 3, previous);
                x.setKeyframe(time, double(eye.x()));
                y.setKeyframe(time, double(eye.y()));
                z.setKeyframe(time, double(eye.z()));
                rx.setKeyframe(time, angles[0]);
                ry.setKeyframe(time, angles[1]);
                rz.setKeyframe(time, angles[2]);
                zoom.setKeyframe(time, d);
            }
            clip.positionX = x;
            clip.positionY = y;
            clip.positionZ = z;
            clip.rotationX = rx;
            clip.rotationY = ry;
            clip.rotation = rz;
            clip.perspective = zoom;
            clip.anchorX = {};
            clip.anchorY = {};
            clip.anchorZ = {};
            clip.aimAtTarget = false;
        }
    }
    // A stabilizing tracker target remembers the camera it replaced in the old numbers; read them
    // again as the eye and the yaw-first angles. The lens is taken at the camera clip's start.
    for (Track &track : tracks) {
        for (Clip &clip : track.clips) {
            for (MotionTracker &tracker : clip.motionTrackers) {
                for (TrackerTarget &target : tracker.targets) {
                    const auto lens = lensAtStart.constFind(target.clipId);
                    if (target.restCamera.size() < 6 || lens == lensAtStart.constEnd())
                        continue;
                    const double p[3] = {target.restCamera.at(0), target.restCamera.at(1), target.restCamera.at(2)};
                    const double rot[3] = {target.restCamera.at(3), target.restCamera.at(4), target.restCamera.at(5)};
                    const QMatrix4x4 world = cameraWorldFromLegacy(p, rot, lens.value(), width, height);
                    const QVector3D eye = world.map(QVector3D(0.f, 0.f, 0.f));
                    QMatrix4x4 turn = world;
                    turn.setColumn(3, QVector4D(0.f, 0.f, 0.f, 1.f));
                    const double nearest[3] = {0.0, 0.0, 0.0};
                    double angles[3];
                    cameraEulerFromMatrix(turn, nearest, angles);
                    target.restCamera = {double(eye.x()), double(eye.y()), double(eye.z()), angles[0], angles[1], angles[2]};
                }
            }
        }
    }
}

// Version 13 made a model clip a 3D layer like any other. Its pose used to live on the model: a
// size as a fraction of the project height, a "depth" lens, and rotations about glTF's y-up axes,
// with x/y the model centre's offset from the canvas centre. Now the clip's rect is the
// model's bounding-box front face, its rotations are the clip's, and the lens is its perspective.
void migrateModelPoseToTransform(QList<Track> &tracks, double width, double height)
{
    for (Track &track : tracks) {
        for (Clip &clip : track.clips) {
            if (clip.type != ClipType::Model3d)
                continue;
            const Model3dSource::LegacyPose old = clip.model3d.legacyPose;
            clip.model3d.legacyPose = {};
            const auto legacyTrack = [&old](const char *key) -> const KeyframeTrack<double> * {
                const auto it = old.keyframes.constFind(QLatin1String(key));
                return it != old.keyframes.constEnd() && !it->isEmpty() && it->enabled() ? &*it
                                                                                        : nullptr;
            };

            // The front face for one unit of span, from the rest bounds (a unit cube if unprobed).
            const QVector3D extent = clip.model3d.aabbMax - clip.model3d.aabbMin;
            const double largest = std::max({double(extent.x()), double(extent.y()), double(extent.z())});
            const double faceX = largest > 1e-6 ? std::max(double(extent.x()), largest * 1e-3) / largest : 1.0;
            const double faceY = largest > 1e-6 ? std::max(double(extent.y()), largest * 1e-3) / largest : 1.0;

            // Size and position are resampled together wherever either was keyed.
            const KeyframeTrack<double> *scale = legacyTrack("scale");
            QList<TimeUs> times;
            for (const KeyframeTrack<double> *t :
                 std::initializer_list<const KeyframeTrack<double> *>{scale, &clip.positionX, &clip.positionY}) {
                if (t)
                    times.append(t->keyframes().keys());
            }
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end()), times.end());
            if (times.isEmpty())
                times.append(0);
            KeyframeTrack<double> x;
            KeyframeTrack<double> y;
            KeyframeTrack<double> w;
            KeyframeTrack<double> h;
            for (const TimeUs t : times) {
                const double span = std::max(0.01, scale ? scale->evaluateAt(t) : old.scale) * height;
                const double faceW = faceX * span;
                const double faceH = faceY * span;
                const double offsetX = clip.positionX.isEmpty() ? 0.0 : clip.positionX.evaluateAt(t);
                const double offsetY = clip.positionY.isEmpty() ? 0.0 : clip.positionY.evaluateAt(t);
                x.setKeyframe(t, offsetX + (width - faceW) / 2.0);
                y.setKeyframe(t, offsetY + (height - faceH) / 2.0);
                w.setKeyframe(t, faceW);
                h.setKeyframe(t, faceH);
            }
            clip.positionX = x;
            clip.positionY = y;
            clip.scaleX = w;
            clip.scaleY = h;

            // glTF's y is up and the canvas's is down: X and Z turn the other way round.
            const auto rotationTrack = [&](const char *key, double value, double sign) {
                if (const KeyframeTrack<double> *keyed = legacyTrack(key))
                    return scaledTrack(*keyed, sign);
                KeyframeTrack<double> out;
                if (!qFuzzyIsNull(value))
                    out.setKeyframe(0, sign * value);
                return out;
            };
            clip.rotationX = rotationTrack("rotX", old.rotX, -1.0);
            clip.rotationY = rotationTrack("rotY", old.rotY, 1.0);
            clip.rotation = rotationTrack("rotZ", old.rotZ, -1.0);

            // The old lens put the eye height / (2 * depth) px from the model's plane.
            const auto lens = [height](double depth) { return height / (2.0 * std::max(0.01, depth)); };
            KeyframeTrack<double> perspective;
            if (const KeyframeTrack<double> *depth = legacyTrack("depth")) {
                for (auto it = depth->keyframes().constBegin(); it != depth->keyframes().constEnd(); ++it)
                    perspective.setKeyframe(it.key(), lens(it.value().value));
            } else {
                perspective.setKeyframe(0, lens(old.depth));
            }
            clip.perspective = perspective;
            clip.positionZ = {};
            clip.layer3d = true;
        }
    }
}

// Version 31 moved the layout from a top-left rect (x, y, width, height) to a frame placed by its
// anchor (position, scale, frame size). Reading a version <= 30 file leaves the old rect in
// positionX/positionY/scaleX/scaleY, and the old anchor in anchorX/anchorY in px from the rect's
// top-left (empty = rect centre). One axis of it converts like this: the frame is the clip's new
// 100% size, the scale is the old size over it, the anchor is divided by that scale into frame
// pixels, and the position is the old anchor's place on the canvas. Position keys land wherever
// the top-left, the size or the anchor had one, with the easing of the first of those that does.
void migrateLayoutAxis(KeyframeTrack<double> &position, KeyframeTrack<double> &size,
                       KeyframeTrack<double> &anchor, double frame, double canvas)
{
    const KeyframeTrack<double> oldX = position;
    const KeyframeTrack<double> oldSize = size;
    const KeyframeTrack<double> oldAnchor = anchor;
    const auto valueAt = [](const KeyframeTrack<double> &track, TimeUs t, double fallback) {
        return track.isEmpty() ? fallback : track.evaluateAt(t);
    };

    KeyframeTrack<double> scale;
    if (oldSize.isEmpty()) {
        if (!qFuzzyCompare(canvas / frame + 1.0, 2.0))
            scale.setKeyframe(0, canvas / frame);
    } else {
        scale = scaledTrack(oldSize, 1.0 / frame);
    }

    QList<TimeUs> times = oldX.keyframes().keys() + oldSize.keyframes().keys() + oldAnchor.keyframes().keys();
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());

    // The old anchor sat a fixed number of px from the corner however big the box was; the new one
    // is in frame px, so it is keyed wherever the size is as well to hold the same point.
    KeyframeTrack<double> newAnchor;
    if (!oldAnchor.isEmpty()) {
        newAnchor.setEnabled(oldAnchor.enabled());
        for (const TimeUs t : times) {
            const double factor = valueAt(oldSize, t, canvas) / frame;
            const double divisor = std::abs(factor) > 1e-9 ? factor : 1.0;
            Keyframe<double> key;
            bool own = false;
            if (oldAnchor.keyframes().contains(t)) {
                key = oldAnchor.keyframes().value(t);
                own = true;
            } else if (oldSize.keyframes().contains(t)) {
                key = oldSize.keyframes().value(t);
            } else {
                key = oldX.keyframes().value(t);
            }
            key.value = oldAnchor.evaluateAt(t) / divisor;
            key.inDy = own ? key.inDy / divisor : 0.0;
            key.outDy = own ? key.outDy / divisor : 0.0;
            newAnchor.setKeyframe(t, key);
        }
    }
    KeyframeTrack<double> newPosition;
    for (const TimeUs t : times) {
        const double extent = valueAt(oldSize, t, canvas);
        Keyframe<double> key;
        double tangentScale = 1.0;
        if (oldX.keyframes().contains(t)) {
            key = oldX.keyframes().value(t);
        } else if (oldSize.keyframes().contains(t)) {
            key = oldSize.keyframes().value(t);
            tangentScale = oldAnchor.isEmpty() ? 0.5 : 0.0;
        } else {
            key = oldAnchor.keyframes().value(t);
        }
        key.value = valueAt(oldX, t, 0.0) + (oldAnchor.isEmpty() ? extent / 2.0 : oldAnchor.evaluateAt(t));
        key.inDy *= tangentScale;
        key.outDy *= tangentScale;
        newPosition.setKeyframe(t, key);
    }
    newPosition.setEnabled(!(
        (oldX.isEmpty() || !oldX.enabled()) && (oldSize.isEmpty() || !oldSize.enabled())
        && (oldAnchor.isEmpty() || !oldAnchor.enabled())));

    position = newPosition;
    size = scale;
    anchor = newAnchor;
}

void migrateClipLayoutTo31(const Project &project, Clip &clip)
{
    if (clip.type == ClipType::Audio)
        return;
    if (isCameraClip(clip)) {
        clip.scaleX = {};
        clip.scaleY = {};
        return;
    }

    const double canvasW = qMax(1, project.width());
    const double canvasH = qMax(1, project.height());
    const bool textual = clip.type == ClipType::Text || clip.type == ClipType::Subtitle
                         || clip.type == ClipType::Shape;
    const bool media = clip.type == ClipType::Video || clip.type == ClipType::Image
                       || clip.type == ClipType::Pdf || clip.type == ClipType::Vector
                       || clip.type == ClipType::Model3d;
    // A text or shape box was its own size and stays at what it was when the clip starts.
    QSizeF frame = textual ? QSizeF(clip.scaleX.isEmpty() ? canvasW : clip.scaleX.evaluateAt(0),
                                    clip.scaleY.isEmpty() ? canvasH : clip.scaleY.evaluateAt(0))
                           : clipFitFrameSize(project, clip);
    frame = QSizeF(qMax(1.0, frame.width()), qMax(1.0, frame.height()));

    if (clip.stabilizeHasRestPose) {
        const double restW = clip.stabilizeRestW > 0.0 ? clip.stabilizeRestW : canvasW;
        const double restH = clip.stabilizeRestH > 0.0 ? clip.stabilizeRestH : canvasH;
        clip.stabilizeRestX += restW / 2.0;
        clip.stabilizeRestY += restH / 2.0;
        clip.stabilizeRestW = restW / frame.width();
        clip.stabilizeRestH = restH / frame.height();
    }

    migrateLayoutAxis(clip.positionX, clip.scaleX, clip.anchorX, frame.width(), canvasW);
    migrateLayoutAxis(clip.positionY, clip.scaleY, clip.anchorY, frame.height(), canvasH);
    if (media || (textual && !qFuzzyCompare(frame.width() + 1.0, canvasW + 1.0))) {
        clip.frameW = frame.width();
    }
    if (media || (textual && !qFuzzyCompare(frame.height() + 1.0, canvasH + 1.0))) {
        clip.frameH = frame.height();
    }
}

} // namespace

Expected<Project> Project::fromJson(const QJsonObject &object)
{
    const auto fail = [](const QString &message) { return std::unexpected(message); };

    // The earliest format did not write this key, hence the default rather than a required field.
    const int version = object.value(QStringLiteral("version")).toInt(1);

    // Document format, which is bumped independently of the .drift container revision
    // ProjectBundle gates on — a newer document inside a 1.x container passes that check. Without
    // this, whatever the newer version added is dropped on read and can then be saved back over
    // the original, which looks like a successful open.
    if (version > kCurrentVersion) {
        return fail(QCoreApplication::translate(
            "Project",
            "This project was saved by a newer version of Drift "
            "(project format %1; this build reads up to %2).")
                        .arg(version)
                        .arg(kCurrentVersion));
    }

    // Every version writes a tracks array — an empty timeline included, as `[]`. Without this any
    // JSON object at all, `{}` included, parses into a plausible-looking empty project.
    if (!object.value(QStringLiteral("tracks")).isArray())
        return fail(QCoreApplication::translate("Project", "This file isn’t a Drift project."));

    Project project;

    project.setName(object.value(QStringLiteral("projectName")).toString(QStringLiteral("Untitled Project")));
    project.setFps(object.value(QStringLiteral("fps")).toInt(30));
    project.setResolution(object.value(QStringLiteral("width")).toInt(1920),
                          object.value(QStringLiteral("height")).toInt(1080));
    project.setSampleRate(object.value(QStringLiteral("sampleRate")).toInt(48000));
    project.setBackground(backgroundFromJson(object.value(QStringLiteral("background")).toObject()));

    const QJsonArray assetsArray = object.value(QStringLiteral("assets")).toArray();
    for (const QJsonValue &value : assetsArray) {
        const QJsonObject assetObject = value.toObject();
        if (version >= 2) {
            const QString id = project.addAsset(assetFromJsonV2(assetObject));
            const QJsonObject transcript = assetObject.value(QStringLiteral("transcript")).toObject();
            if (!transcript.isEmpty())
                project.setTranscript(id, Transcript::fromJson(transcript));
        } else {
            project.addAsset(assetFromJsonV1(assetObject));
        }
    }

    const QJsonArray binFoldersArray = object.value(QStringLiteral("binFolders")).toArray();
    for (const QJsonValue &value : binFoldersArray) {
        const QJsonObject folderObject = value.toObject();
        BinFolder folder;
        folder.id = folderObject.value(QStringLiteral("id")).toString();
        folder.name = folderObject.value(QStringLiteral("name")).toString();
        folder.parentId = folderObject.value(QStringLiteral("parentId")).toString();
        if (!folder.id.isEmpty())
            project.addBinFolder(folder);
    }

    const auto tracksFromJson = [&](const QJsonArray &tracksArray) {
        TrackList tracks;
        tracks.reserve(tracksArray.size());
        for (const QJsonValue &value : tracksArray) {
            const QJsonObject trackObject = value.toObject();
            Track track;
            track.id = trackObject.value(QStringLiteral("id")).toString();
            track.type = trackTypeFromString(
                trackObject.value(QStringLiteral("type")).toString(QStringLiteral("video")));
            track.adjustmentScope = adjustmentScopeFromString(
                trackObject.value(QStringLiteral("adjustmentScope")).toString());
            track.parentTrackId = trackObject.value(QStringLiteral("parentTrackId")).toString();
            if (track.isTransformLayer())
                track.spanEndTrackId = trackObject.value(QStringLiteral("spanEndTrackId")).toString();
            track.name = trackObject.value(QStringLiteral("name")).toString();
            track.number = qMax(0, trackObject.value(QStringLiteral("number")).toInt(0));
            track.muted = trackObject.value(QStringLiteral("muted")).toBool(false);
            track.hidden = trackObject.value(QStringLiteral("hidden")).toBool(false);
            track.locked = trackObject.value(QStringLiteral("locked")).toBool(false);
            track.solo = trackObject.value(QStringLiteral("solo")).toBool(false);
            track.excludeFromExport = trackObject.value(QStringLiteral("excludeFromExport")).toBool(false);
            track.generatedBy = trackObject.value(QStringLiteral("generatedBy")).toString();
            track.volume = trackObject.value(QStringLiteral("volume")).toDouble(1.0);
            track.pan = trackObject.value(QStringLiteral("pan")).toDouble(0.0);
            // Projects before clipDisplay only had a waveform-instead-of-filmstrip flag.
            if (trackObject.contains(QStringLiteral("clipDisplay")))
                track.clipDisplay = static_cast<Track::ClipDisplay>(
                    qBound(0, trackObject.value(QStringLiteral("clipDisplay")).toInt(1), 2));
            else if (trackObject.value(QStringLiteral("showWaveform")).toBool(false))
                track.clipDisplay = Track::ClipDisplay::Waveform;
            track.showChannelWaveforms =
                trackObject.value(QStringLiteral("showChannelWaveforms")).toBool(false);
            track.heightScale = qBound(
                0.6, trackObject.value(QStringLiteral("heightScale")).toDouble(1.0), 4.0);
            track.lanesCollapsed = trackObject.value(QStringLiteral("lanesCollapsed")).toBool(false);

            const QJsonArray clipsArray = trackObject.value(QStringLiteral("clips")).toArray();
            for (const QJsonValue &clipValue : clipsArray) {
                const QJsonObject clipObject = clipValue.toObject();
                if (version >= 2)
                    track.clips.append(clipFromJsonV2(clipObject, version, project.width(), project.height()));
                else
                    track.clips.append(clipFromJsonV1(clipObject, project.m_assetOrder));
            }

            const QJsonArray transitionsArray = trackObject.value(QStringLiteral("transitions")).toArray();
            for (const QJsonValue &transitionValue : transitionsArray)
                track.transitions.append(transitionFromJson(transitionValue.toObject()));

            tracks.append(track);
        }
        return tracks;
    };

    // Rebuild tracks from JSON. The Project ctor seeds a 1-track default, so
    // clearing first is required — otherwise only the first saved track loads.
    project.m_tracks.clear();
    const QJsonArray tracksArray = object.value(QStringLiteral("tracks")).toArray();
    if (tracksArray.isEmpty())
        project.resetToDefaultTimeline();
    else
        project.m_tracks = tracksFromJson(tracksArray);

    for (const QJsonValue &value : object.value(QStringLiteral("sequences")).toArray()) {
        const QJsonObject sequenceObject = value.toObject();
        Sequence sequence;
        sequence.id = sequenceObject.value(QStringLiteral("id")).toString();
        if (sequence.id.isEmpty())
            continue;
        sequence.tracks = tracksFromJson(sequenceObject.value(QStringLiteral("tracks")).toArray());
        drift::ensureTrackIds(sequence.tracks);
        project.m_sequences.insert(sequence.id, sequence);
    }
    for (const QJsonValue &value : object.value(QStringLiteral("openSequenceTabs")).toArray()) {
        const QString id = value.toString();
        if (project.m_sequences.contains(id) && !project.m_openSequenceTabs.contains(id))
            project.m_openSequenceTabs.append(id);
    }

    // Lanes address their parent by id, so ids must exist before the migration runs; the second
    // pass covers the tracks the migration itself mints.
    project.ensureTrackIds();
    if (version < 4) {
        liftAdjustmentClipsToOwnTracks(project);
        // Same pass the editor runs after every edit, so load and runtime cannot drift apart on
        // where a stack is allowed to live.
        hoistClipEffectsToAdjustmentLanes(project);
    }
    if (version < 5) {
        // Masks moved off the clip onto their own adjustment lane, so they became timed and
        // combinable. Runs after the v4 pass, which is what mints the track ids a lane needs.
        migrateClipMasksToAdjustmentLanes(project);
    }
    project.forEachTrackList([](QList<Track> &tracks) {
        tracks.removeIf([](const Track &track) { return track.isAdjustmentLane() && track.clips.isEmpty(); });
    });
    if (version < 13) {
        const double width = project.width();
        const double height = project.height();
        project.forEachTrackList(
            [width, height](QList<Track> &tracks) { migrateModelPoseToTransform(tracks, width, height); });
    }
    if (version < 22) {
        const double width = project.width();
        const double height = project.height();
        project.forEachTrackList([width, height](QList<Track> &tracks) {
            migrateWorldTo22(tracks);
            migrateCameraTo22(tracks, width, height);
        });
    }
    if (version < 31) {
        const Project &loaded = project;
        project.forEachTrackList([&loaded](QList<Track> &tracks) {
            for (Track &track : tracks) {
                for (Clip &clip : track.clips)
                    migrateClipLayoutTo31(loaded, clip);
            }
        });
    }
    if (version < 45)
        migrateTextVideoFillsTo45(project);
    // A dangling span end has no earlier state to recover from here, so it is cleared.
    project.forEachTrackList([](QList<Track> &tracks) {
        normalizeTransformLayers(tracks);
        normalizeCameraLayers(tracks);
        drift::ensureTrackIds(tracks);
    });
    // Version 6 added ClipType::Vector. Nothing to migrate; the bump exists so an older build
    // refuses the file instead of loading those clips as videos with no path.
    // Version 7 turned the flat text look into shading layers and the animIn/animOut kinds into
    // preset slots; textStyleFromJson migrates both in place.
    // Version 8 did the same for shapes: the flat fill/stroke became the shading stack and the
    // stroke moved from a half-width inset to an Inside layer, so a translucent stroke now sits
    // over the fill instead of beside it. shapeStyleFromJson migrates in place.
    // Version 9 added ClipType::Model3d. Nothing to migrate; same reasoning as version 6.
    // Version 10 added composite clips and the nested sequences they play. Nothing to migrate.
    // Version 11 added transform layers (Range adjustment tracks holding Transform clips). Nothing
    // to migrate; an older build would load them as effect adjustments with no effects.
    // Version 12 added the scene camera (a Camera adjustment track holding Camera clips). Nothing
    // to migrate; the bump is a gate, as for versions 6 and 9. An older build would load the
    // camera as an effect adjustment with no effects and render the whole sequence from the
    // default viewpoint — every shot framed wrongly, with nothing on screen to say why.
    // Version 13 moved a model clip's pose off the model onto the clip's transform (above).
    // Version 14 added ClipType::Pdf. Nothing to migrate; the bump is a gate, as for versions 6
    // and 9. An older build would load those clips as videos with no path.
    // Version 15 replaced a model clip's one directional key light with four point/spot lights.
    // Model3dSource::fromJson turns the old key light into light 1. The bump is a gate: an older
    // build would drop the lights and fall back to its default key light.
    // Version 16 added function-eased keyframe segments (elastic/bounce). Nothing to migrate; the
    // bump is a gate, as for versions 6 and 9. An older build would play them as straight lines.
    // Version 18 added motion trackers, the mask media time base and asset mask roles. Nothing to
    // migrate; the bump is a gate, as for versions 6 and 9. An older build would drop the
    // trackers and play a track-spanning matte by the masked clip's source time.
    // Version 21 added Mask::cropShape, the clip Shape picker's mask marker. Nothing to migrate; the
    // bump is a gate, as for versions 6 and 9. An older build would drop the marker and no longer
    // treat the mask as the clip's shape.
    // Version 23 added the teleprompter script. Nothing to migrate; the bump is a gate so an older
    // build does not silently drop the script on save.
    // Version 22 moved the 3D world to After Effects' convention (migrateWorldTo22 above).
    // Version 48 added the clip motionBlur object. Absent means off; nothing to migrate. The bump is a
    // gate: an older build would drop the setting on save.
    // Version 47 added Background::blurScalePercent. Absent means 100%; nothing to migrate. The bump
    // is a gate: an older build would drop the scale on save.
    // Version 46 added TextStyle::solid3d (extruded, bevelled text). Absent means flat text; the bump exists so
    // an older build refuses the file instead of dropping the key on save.
    // Version 44 added Effect::fromStyle (an effect a text style pack attached, swapped when another pack
    // is applied). Absent means false; nothing to migrate. The bump is a gate: an older build would drop
    // the marker on save, and the next style change would then leave the pack's effects stacked.
    // Version 43 added the `particles` text-animator prop (grains shed by a text clip's own pixels).
    // Absent keys are the defaults; nothing to migrate. The bump is a gate: an older build would drop
    // it on save.
    // Version 42 added TextShadingLayer::extrudeLong / extrudeFade / extrudeColorEnd (long shadow) and the
    // `glow` text-animator prop. Absent keys are the defaults; nothing to migrate. The bump is a gate: an
    // older build would drop them on save.
    // Version 45 made a text video fill reference a bin asset (TextTexture::assetId); migrateTextVideoFillsTo45
    // converts the paths the bin holds.
    // Version 41 added TextTexture::source / videoOffset / videoSpeed / videoLoop (a video fill for text) and
    // TextStyle::boxFrame (the box panel spans the clip's frame, for knockout text). Absent keys are the
    // defaults; nothing to migrate. The bump is a gate: an older build would drop them on save.
    // Version 40 added TextHighlight::tweenMs / ease (the Active pill's glide), WordRoleStyle::underline
    // (a per-role, optionally sweeping word underline), Karaoke selector envelopes and a role's now-played
    // emphasisAnimation. Absent keys are the defaults, so older projects render as before; nothing to
    // migrate. The bump is a gate: an older build would drop the new keys on save.
    // Version 39 added CueWord::locked (a role or emoji a person chose, which auto emphasis keeps) and
    // CueWord::confidence. Nothing to migrate; the bump is a gate, as for versions 6 and 9: an older
    // build would drop the lock on load and re-run emphasis over the user's choice after a save.
    // Version 38 added TextStyle::caption (the caption layout block) and SubtitleCue::styleId /
    // styleOverride. Absent keys are the defaults, so older projects render as before; nothing to
    // migrate. The bump is a gate: an older build would drop the layout and the per-cue styles on save.
    // Version 37 added TextStyle::roles (the word role palette) and Clip::textWordRoles. Absent roles
    // derive from the accent rule, so older projects render as before; nothing to migrate. The bump
    // is a gate: an older build would drop the palette and the per-word roles on save.
    // Version 36 added SubtitleCue::words, the per-word timing of a cue. A cue without a words array
    // is a legacy one and keeps interpolating word times from its text; nothing to migrate. The bump
    // is a gate, as for versions 6 and 9: an older build would drop the words on load and save the
    // cue back without them.
    // Version 35 added generatedBy on clips, tracks and assets: the project-folder script that made the
    // item, which the editor locks and the script replaces. Nothing to migrate; the bump is a gate, as
    // for versions 6 and 9. An older build would drop the key on load and save the item back as plain,
    // unlocked data that the next script run duplicates.
    // Version 34 added ClipType::Generator and the text clip script (Clip::textScript). Nothing to
    // migrate; the bump is a gate, as for versions 6 and 9. An older build would load generators as
    // videos with no path and show a scripted text clip's placeholder text.
    // Version 24 added ClipType::Procedural. Nothing to migrate; the bump is a gate, as for versions
    // 6 and 9. An older build would load those clips as videos with no path.
    // Version 25 added looping clips. Nothing to migrate; the bump is a gate, as for versions 6
    // and 9. An older build would cut a looped clip off at the end of its first pass.
    // Version 26 added mask roundness. Nothing to migrate; the bump is a gate, as for versions 6
    // and 9. An older build would draw a rounded rectangle mask with sharp corners.
    // Version 27 added the Split mask shape. Nothing to migrate; the bump is a gate, as for
    // versions 6 and 9. An older build would read the shape as none and drop the mask.
    // Version 28 added the Sequence mask shape. Nothing to migrate; the bump is a gate, as for
    // versions 6 and 9. An older build would read the shape as none and drop the mask.
    // Version 33 added Mask::faceSlot, the marker on a mask generated from a face track. Nothing
    // to migrate; the bump is a gate, as for versions 6 and 9. An older build would drop the
    // marker and then lay a second set of face masks over the first instead of replacing them.
    // Version 32 made Freeform mask vertices bezier (handles and a tangent mode). A format 31 polygon
    // point is already a valid corner vertex, so there is nothing to migrate; an older build would
    // drop the handles and draw the curve as a polygon.
    // Version 31 replaced the top-left layout rect with a frame placed by its anchor
    // (migrateClipLayoutTo31 above). An older build would read every clip as sitting at the canvas
    // centre at full size.
    // Version 30 split edge fades from clip animations: fade is per-edge curve and owns opacity and
    // volume, animations are transform-only with a string kind id. Old files migrate on read, so
    // an older build would drop the per-edge curves and read the moved fades as one shared curve.
    // Version 29 added disabled clips. Nothing to migrate; the bump is a gate, as for versions 6
    // and 9. An older build would play a disabled clip and could export it.
    // Version 20 added stabilize tracker targets. Nothing to migrate; the bump is a gate, as for
    // versions 6 and 9. An older build would drop the targets and leave the clip unlocked.

    project.m_bookmarks.clear();
    const QJsonArray bookmarksArray = object.value(QStringLiteral("bookmarks")).toArray();
    for (const QJsonValue &value : bookmarksArray) {
        const QJsonObject bookmarkObject = value.toObject();
        Bookmark bookmark;
        if (version >= 2) {
            bookmark.timeUs = static_cast<TimeUs>(bookmarkObject.value(QStringLiteral("timeUs")).toDouble());
        } else {
            bookmark.timeUs = secondsToUs(bookmarkObject.value(QStringLiteral("seconds")).toDouble());
        }
        bookmark.label = bookmarkObject.value(QStringLiteral("label")).toString();
        // Optional and additive: a project written before bookmarks had colours, or by a build
        // without them, simply leaves every flag on the theme colour.
        const QString color = bookmarkObject.value(QStringLiteral("color")).toString();
        if (!color.isEmpty() && QColor::isValidColorName(color))
            bookmark.color = QColor(color);
        project.m_bookmarks.append(bookmark);
    }

    project.clearWorkArea();
    if (object.contains(QStringLiteral("workAreaInUs"))) {
        project.setWorkAreaInUs(static_cast<TimeUs>(object.value(QStringLiteral("workAreaInUs")).toDouble(-1)));
        project.setWorkAreaOutUs(static_cast<TimeUs>(object.value(QStringLiteral("workAreaOutUs")).toDouble(-1)));
        if (!project.hasWorkArea())
            project.clearWorkArea();
    }

    // After the track block: an empty timeline routes through resetToDefaultTimeline(), which mints
    // a fresh id and timestamps. Read them last so a saved project keeps its own.
    const QString savedId = object.value(QStringLiteral("id")).toString();
    if (!savedId.isEmpty())
        project.m_id = savedId;
    project.m_author = object.value(QStringLiteral("author")).toString();
    project.m_description = object.value(QStringLiteral("description")).toString();
    project.m_teleprompterScript = object.value(QStringLiteral("teleprompterScript")).toString();
    const QDateTime created =
        QDateTime::fromString(object.value(QStringLiteral("createdAt")).toString(), Qt::ISODate);
    if (created.isValid())
        project.m_createdAt = created;
    const QDateTime modified =
        QDateTime::fromString(object.value(QStringLiteral("modifiedAt")).toString(), Qt::ISODate);
    project.m_modifiedAt = modified.isValid() ? modified : project.m_createdAt;

    return project;
}

QJsonObject Project::toJson(bool includeTranscripts) const
{
    QJsonArray assetsArray;
    for (const QString &id : m_assetOrder) {
        const MediaAsset *assetPtr = asset(id);
        if (!assetPtr)
            continue;
        QJsonObject assetObject = assetToJson(*assetPtr);
        if (includeTranscripts) {
            if (const TranscriptPtr transcript = m_transcripts.value(id))
                assetObject.insert(QStringLiteral("transcript"), transcript->toJson());
        }
        assetsArray.append(assetObject);
    }

    QJsonArray binFoldersArray;
    for (const QString &id : m_binFolderOrder) {
        const BinFolder *folderPtr = binFolder(id);
        if (folderPtr) {
            binFoldersArray.append(QJsonObject{
                {QStringLiteral("id"), folderPtr->id},
                {QStringLiteral("name"), folderPtr->name},
                {QStringLiteral("parentId"), folderPtr->parentId},
            });
        }
    }

    const auto tracksToJson = [](const QList<Track> &tracks) {
        QJsonArray tracksArray;
        for (const Track &track : tracks) {
            QJsonArray clipsArray;
            for (const Clip &clip : track.clips)
                clipsArray.append(clipToJson(clip));

            QJsonArray transitionsArray;
            for (const Transition &transition : track.transitions)
                transitionsArray.append(transitionToJson(transition));

            QJsonObject trackObject{
                {QStringLiteral("id"), track.id},
                {QStringLiteral("type"), trackTypeToString(track.type)},
                {QStringLiteral("adjustmentScope"), adjustmentScopeToString(track.adjustmentScope)},
                {QStringLiteral("parentTrackId"), track.parentTrackId},
                {QStringLiteral("name"), track.name},
                {QStringLiteral("muted"), track.muted},
                {QStringLiteral("hidden"), track.hidden},
                {QStringLiteral("locked"), track.locked},
                {QStringLiteral("solo"), track.solo},
                {QStringLiteral("volume"), track.volume},
                {QStringLiteral("pan"), track.pan},
                {QStringLiteral("clipDisplay"), static_cast<int>(track.clipDisplay)},
                {QStringLiteral("showChannelWaveforms"), track.showChannelWaveforms},
                {QStringLiteral("heightScale"), track.heightScale},
                {QStringLiteral("lanesCollapsed"), track.lanesCollapsed},
                {QStringLiteral("clips"), clipsArray},
                {QStringLiteral("transitions"), transitionsArray},
            };
            if (track.isTransformLayer())
                trackObject.insert(QStringLiteral("spanEndTrackId"), track.spanEndTrackId);
            if (track.number > 0)
                trackObject.insert(QStringLiteral("number"), track.number);
            // Written only when set, so projects without it stay byte-identical.
            if (track.excludeFromExport)
                trackObject.insert(QStringLiteral("excludeFromExport"), true);
            if (!track.generatedBy.isEmpty())
                trackObject.insert(QStringLiteral("generatedBy"), track.generatedBy);
            tracksArray.append(trackObject);
        }
        return tracksArray;
    };

    // Written as if the main timeline were open, so which tab is active never changes the file.
    const QJsonArray tracksArray = tracksToJson(rootTracks());
    QJsonArray sequencesArray;
    QStringList sequenceIds = m_sequences.keys();
    sequenceIds.sort();
    for (const QString &id : sequenceIds) {
        sequencesArray.append(QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("tracks"), tracksToJson(sequenceTracks(id))},
        });
    }

    QJsonArray bookmarksArray;
    for (const Bookmark &bookmark : m_bookmarks) {
        QJsonObject bookmarkObject{
            {QStringLiteral("timeUs"), static_cast<double>(bookmark.timeUs)},
            {QStringLiteral("label"), bookmark.label},
        };
        // Written only when set, so a project with no coloured flags is byte-for-byte what an
        // older build wrote and keeps opening in one.
        if (bookmark.color.isValid())
            bookmarkObject.insert(QStringLiteral("color"), bookmark.color.name());
        bookmarksArray.append(bookmarkObject);
    }

    QJsonObject root{
        {QStringLiteral("version"), kCurrentVersion},
        {QStringLiteral("projectName"), m_name},
        {QStringLiteral("id"), m_id},
        {QStringLiteral("author"), m_author},
        {QStringLiteral("description"), m_description},
        {QStringLiteral("createdAt"), m_createdAt.toString(Qt::ISODate)},
        {QStringLiteral("modifiedAt"), m_modifiedAt.toString(Qt::ISODate)},
        {QStringLiteral("fps"), m_fps},
        {QStringLiteral("width"), m_width},
        {QStringLiteral("height"), m_height},
        {QStringLiteral("sampleRate"), m_sampleRate},
        {QStringLiteral("assets"), assetsArray},
        {QStringLiteral("binFolders"), binFoldersArray},
        {QStringLiteral("tracks"), tracksArray},
        {QStringLiteral("bookmarks"), bookmarksArray},
        {QStringLiteral("background"), backgroundToJson(m_background)},
    };
    if (!sequencesArray.isEmpty())
        root.insert(QStringLiteral("sequences"), sequencesArray);
    if (!m_teleprompterScript.isEmpty())
        root.insert(QStringLiteral("teleprompterScript"), m_teleprompterScript);
    if (!m_openSequenceTabs.isEmpty())
        root.insert(QStringLiteral("openSequenceTabs"), QJsonArray::fromStringList(m_openSequenceTabs));
    if (hasWorkArea()) {
        root.insert(QStringLiteral("workAreaInUs"), static_cast<double>(m_workAreaInUs));
        root.insert(QStringLiteral("workAreaOutUs"), static_cast<double>(m_workAreaOutUs));
    }
    return root;
}

QByteArray Project::toCompactJson() const
{
    return QJsonDocument(toJson(false)).toJson(QJsonDocument::Compact);
}

QString Project::contentHash() const
{
    return QString::fromLatin1(
        QCryptographicHash::hash(toCompactJson(), QCryptographicHash::Sha256).toHex());
}

namespace {

// A non-empty QString owns a data block: its header plus the UTF-16 payload, rounded up the way
// the allocator hands out blocks. An empty one owns nothing but the shared null.
qint64 stringBytes(const QString &text)
{
    return text.isEmpty() ? 0 : 32 + qint64(text.size()) * 2;
}

// QMap keeps a red-black tree node per key: the key, the value and the links between them.
qint64 keyframeBytes(const KeyframeTrack<double> &track)
{
    return qint64(track.keyframes().size()) * (qint64(sizeof(TimeUs)) + qint64(sizeof(Keyframe<double>)) + 48);
}

// The clip's own animation. This list mirrors the tracks clipToJson writes; a track missing here
// costs the estimate the keys on it, nothing worse.
qint64 clipKeyframeBytes(const Clip &clip)
{
    qint64 bytes = 0;
    for (const KeyframeTrack<double> *track :
         {&clip.opacity, &clip.positionX, &clip.positionY, &clip.scaleX, &clip.scaleY,
          &clip.rotation, &clip.volume, &clip.rotationX, &clip.rotationY, &clip.positionZ,
          &clip.perspective, &clip.anchorX, &clip.anchorY, &clip.anchorZ})
        bytes += keyframeBytes(*track);
    return bytes;
}

qint64 effectsBytes(const QList<Effect> &effects)
{
    qint64 bytes = 0;
    for (const Effect &effect : effects) {
        bytes += qint64(sizeof(Effect)) + stringBytes(effect.name) + stringBytes(effect.catalogId);
        for (auto it = effect.parameters.cbegin(); it != effect.parameters.cend(); ++it)
            bytes += stringBytes(it.key()) + qint64(sizeof(QVariant)) + 48;
        for (auto it = effect.paramKeyframes.cbegin(); it != effect.paramKeyframes.cend(); ++it)
            bytes += stringBytes(it.key()) + 48 + keyframeBytes(it.value());
    }
    return bytes;
}

// Captions dominate a transcribed project: a cue per line, a word per token, each with its own
// text and timing.
qint64 cuesBytes(const QList<SubtitleCue> &cues)
{
    qint64 bytes = 0;
    for (const SubtitleCue &cue : cues) {
        bytes += qint64(sizeof(SubtitleCue)) + stringBytes(cue.text) + stringBytes(cue.source)
            + stringBytes(cue.styleId);
        // A style override is parsed JSON: nodes, not the text it came from.
        bytes += qint64(cue.styleOverride.size()) * 96;
        for (const CueWord &word : cue.words)
            bytes += qint64(sizeof(CueWord)) + stringBytes(word.text) + stringBytes(word.emoji)
                + (word.style ? 48 + stringBytes(word.style->color) : 0);
    }
    return bytes;
}

// A tracker holds a sample per analysed frame, and a planar one a 3x3 homography as well, so a
// few minutes of tracked footage outweighs everything else on the clip.
qint64 trackersBytes(const QList<MotionTracker> &trackers)
{
    qint64 bytes = 0;
    for (const MotionTracker &tracker : trackers) {
        bytes += qint64(sizeof(MotionTracker)) + stringBytes(tracker.id) + stringBytes(tracker.name);
        for (const TrackPoint &point : tracker.points)
            bytes += qint64(sizeof(TrackPoint))
                + qint64(point.samples.size()) * (qint64(sizeof(TimeUs)) + qint64(sizeof(TrackSample)) + 48);
        bytes += qint64(tracker.planarRegion.size()) * qint64(sizeof(QPointF));
        bytes += qint64(tracker.homographies.size())
            * (qint64(sizeof(TimeUs)) + qint64(sizeof(std::array<double, 9>)) + 48);
        bytes += qint64(tracker.targets.size()) * qint64(sizeof(TrackerTarget));
    }
    return bytes;
}

qint64 clipBytes(const Clip &clip)
{
    // sizeof(Clip) covers the scalars and the empty containers; only what they point at is added.
    qint64 bytes = qint64(sizeof(Clip)) + stringBytes(clip.id) + stringBytes(clip.assetId)
        + stringBytes(clip.name) + stringBytes(clip.label) + stringBytes(clip.textContent)
        + stringBytes(clip.textScript) + stringBytes(clip.path) + stringBytes(clip.sequenceId);
    bytes += cuesBytes(clip.subtitleCues);
    bytes += clipKeyframeBytes(clip);
    bytes += effectsBytes(clip.effects) + effectsBytes(clip.audioEffects);
    bytes += trackersBytes(clip.motionTrackers);
    return bytes;
}

qint64 tracksBytes(const QList<Track> &tracks)
{
    qint64 bytes = 0;
    for (const Track &track : tracks) {
        bytes += qint64(sizeof(Track)) + stringBytes(track.id) + stringBytes(track.name);
        bytes += qint64(track.transitions.size()) * qint64(sizeof(Transition));
        for (const Clip &clip : track.clips)
            bytes += clipBytes(clip);
    }
    return bytes;
}

} // namespace

qint64 Project::estimatedBytes() const
{
    qint64 bytes = qint64(sizeof(Project)) + stringBytes(m_name) + stringBytes(m_description)
        + stringBytes(m_teleprompterScript);
    bytes += tracksBytes(m_tracks);
    for (const Sequence &sequence : m_sequences)
        bytes += tracksBytes(sequence.tracks);
    for (const MediaAsset &asset : m_assetsById)
        bytes += qint64(sizeof(MediaAsset)) + stringBytes(asset.path) + stringBytes(asset.name)
            + stringBytes(asset.thumbnailPath);
    bytes += qint64(m_bookmarks.size()) * qint64(sizeof(Bookmark));
    return bytes;
}

} // namespace drift
