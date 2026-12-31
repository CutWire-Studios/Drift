#include "engine/compositor/FrameCompositor.h"
#include "core/project/media/SourceFrameFit.h"
#include "core/shapes/ShapePath.h"
#include "app/editor/appcontroller/AppControllerInternal.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/render3d/models/ModelAsset.h"
#include "engine/render3d/scene/SceneLights.h"
#include "engine/packages/transitions/TransitionCatalog.h"
#include "app/jobs/vision/StabilizeController.h"
#include "app/editor/ProjectFileController.h"
#include "app/mcp/ViewJson.h"
#include "app/mcp/McpController.h"
#include "ui/preview/PreviewController.h"
#include "core/animation/Easing.h"

#include "engine/packages/audio/AudioEffectCatalog.h"
#include "engine/packages/looks/LookCatalog.h"
// Engine-internal by its own header comment, and included here only for releaseCaches(): the GPU
// caches have no other owner outside src/engine to ask. A one-line forwarder on GpuCompositor
// would restore the boundary.
#include "engine/color/CubeLut.h"
#include "core/input/InputLog.h"
#include "engine/face/tracking/FaceTrack.h"
#include "playback/stats/PerfLog.h"

#include <cmath>
#include <QGuiApplication>
#include <QOpenGLContext>

#include <QSettings>
using namespace drift::appdetail;
using drift::mcpdetail::findClipById;
using drift::mcpdetail::runBeatAnalysis;
using namespace drift::appcontroller_detail;

namespace {



// Whether a baked sidecar carries the contour loops the makeup effects need. A track written
// before contours existed still drives every warp effect, so it cannot simply be treated as
// missing — but the beauty packages will pass straight through it, and saying so is what stops
// that reading as a broken effect.
//
// loadFaceTrackCached is a hash lookup once the file has been parsed, so this is cheap enough for
// the clip map; only the first valid frame is inspected, since a bake never mixes the two.
// Whether a recording's pointer sidecar is there. Stats the file rather than parsing it: the
// inspector asks this for every clip it shows, on the GUI thread.
bool hasInputLogFor(const QString &mediaPath)
{
    if (mediaPath.isEmpty())
        return false;
    const QString sidecar = drift::inputLogPathFor(mediaPath);
    return !sidecar.isEmpty() && QFileInfo::exists(sidecar);
}

bool faceTrackHasContours(const QString &path)
{
    if (path.isEmpty())
        return false;
    const auto track = drift::loadFaceTrackCached(path);
    if (!track)
        return false;
    for (const drift::FaceTrackFrame &frame : track->frames) {
        for (const drift::FaceAnchors &face : frame.faces) {
            if (face.valid)
                return face.hasContours;
        }
    }
    return false;
}

// Same shape as faceTrackHasContours: a track baked before the 468-vertex mesh existed still
// drives warps and makeup, so it cannot be treated as missing — but the 3D face-mesh effect
// has nothing to warp, and saying so is what stops that reading as a broken effect.
bool faceTrackHasMesh(const QString &path)
{
    if (path.isEmpty())
        return false;
    const auto track = drift::loadFaceTrackCached(path);
    if (!track)
        return false;
    for (const drift::FaceTrackFrame &frame : track->frames) {
        for (const drift::FaceAnchors &face : frame.faces) {
            if (face.valid)
                return face.hasMesh;
        }
    }
    return false;
}

// The most faces any frame holds, which is how many slots a face effect's Face choice can
// usefully offer. Slots are positional, so this is the longest frame, not a count of people.
int faceTrackFaceCount(const QString &path)
{
    if (path.isEmpty())
        return 0;
    const auto track = drift::loadFaceTrackCached(path);
    if (!track)
        return 0;
    qsizetype most = 0;
    for (const drift::FaceTrackFrame &frame : track->frames)
        most = std::max(most, frame.faces.size());
    return int(most);
}

// What the properties panel may offer for a clip. Each inspector tab lists the caps it needs and
// is hidden without them, so a new clip kind only has to be described here.
QStringList inspectorCaps(const drift::Clip &clip, drift::TrackType trackType)
{
    using drift::ClipType;
    QStringList caps;
    if (clip.type == ClipType::Adjustment) {
        switch (clip.adjustmentKind) {
        case drift::AdjustmentKind::VideoEffects:
            caps << QStringLiteral("blendable") << QStringLiteral("maskable") << QStringLiteral("adj:videoEffects")
                 << QStringLiteral("effectable");
            break;
        case drift::AdjustmentKind::Mask:
            caps << QStringLiteral("blendable") << QStringLiteral("maskable") << QStringLiteral("adj:mask");
            break;
        case drift::AdjustmentKind::AudioEffects:
            caps << QStringLiteral("adj:audioEffects");
            break;
        case drift::AdjustmentKind::Transform:
            caps << QStringLiteral("transformable") << QStringLiteral("animatable") << QStringLiteral("adj:transform");
            break;
        case drift::AdjustmentKind::Camera:
            caps << QStringLiteral("adj:camera");
            break;
        case drift::AdjustmentKind::Light:
            caps << QStringLiteral("adj:light");
            break;
        case drift::AdjustmentKind::Environment:
            caps << QStringLiteral("adj:environment");
            break;
        }
        return caps;
    }

    if (trackAllowsTransitions(trackType))
        caps << QStringLiteral("transitionable");

    switch (clip.type) {
    case ClipType::Video:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("animatable")
             << QStringLiteral("audible") << QStringLiteral("retimable") << QStringLiteral("stabilizable");
        caps << QStringLiteral("effectable");
        break;
    case ClipType::Composite:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("animatable")
             << QStringLiteral("audible") << QStringLiteral("retimable");
        caps << QStringLiteral("effectable");
        break;
    case ClipType::Audio:
        caps << QStringLiteral("animatable") << QStringLiteral("audible") << QStringLiteral("retimable");
        break;
    case ClipType::Text:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("animatable")
             << QStringLiteral("textStyled");
        caps << QStringLiteral("effectable");
        break;
    case ClipType::Subtitle:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("textStyled")
             << QStringLiteral("subtitle");
        break;
    case ClipType::Image:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("animatable");
        caps << QStringLiteral("effectable");
        break;
    case ClipType::Shape:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("animatable")
             << QStringLiteral("shape");
        caps << QStringLiteral("effectable");
        break;
    case ClipType::Vector:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("animatable")
             << QStringLiteral("vector");
        caps << QStringLiteral("effectable");
        break;
    case ClipType::Pdf:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("animatable")
             << QStringLiteral("pdf");
        break;
    case ClipType::Model3d:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("model3d");
        break;
    case ClipType::Procedural:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("procedural");
        break;
    case ClipType::Generator:
        caps << QStringLiteral("transformable") << QStringLiteral("blendable") << QStringLiteral("animatable")
             << QStringLiteral("generator");
        caps << QStringLiteral("effectable");
        // The countdown's number is drawn with the clip's text style.
        if (clip.procedural.packageId == QLatin1String("gen.countdown"))
            caps << QStringLiteral("textStyled");
        break;
    case ClipType::Adjustment:
        break;
    }
    return caps;
}

drift::ShapeStyleView shapeStyleToView(const drift::ShapeStyle &s, drift::TimeUs timelineStart)
{
    drift::ShapeStyleView view;
    view.kind = drift::shapeKindToString(s.kind);
    for (const drift::TextShadingLayer &layer : s.layers)
        view.layers.append(shadingLayerToView(layer));
    view.cornerRadius = s.cornerRadius;
    view.points = s.points;
    view.innerRatio = s.innerRatio;
    view.headSize = s.headSize;
    view.thickness = s.thickness;
    view.tailX = s.tailX;
    view.tailSize = s.tailSize;
    view.sweep = s.sweep;
    view.fillRule = s.fillRule == Qt::OddEvenFill ? QStringLiteral("evenodd") : QStringLiteral("nonzero");
    view.contours = drift::ShapeContourView::fromShapes(s.contours);
    view.pathAnimated = !s.pathKeys.isEmpty();
    if (s.kind == drift::ShapeKind::Path)
        view.path = drift::contoursToSvgPath(s.contours);
    for (auto it = s.pathKeys.constBegin(); it != s.pathKeys.constEnd(); ++it)
        view.pathKeyTimes.append(drift::usToSeconds(timelineStart + it.key()));
    for (auto it = s.keyframes.constBegin(); it != s.keyframes.constEnd(); ++it) {
        if (!it->isEmpty())
            view.keyframes.append({it.key(), keyframeListToPoints(it.value(), timelineStart)});
    }
    return view;
}

// Metadata only: the document itself can run to megabytes and has its own getter.
drift::VectorSourceView vectorSourceToView(const drift::VectorSource &v, drift::TimeUs timelineStart)
{
    drift::VectorSourceView view;
    view.kind = drift::vectorKindToString(v.kind);
    view.isInline = v.isInline();
    view.path = v.path;
    view.hash = v.hash;
    view.width = v.width;
    view.height = v.height;
    view.fps = v.fps;
    view.durationSec = drift::usToSeconds(v.durationUs);
    view.title = v.title;
    view.fit = drift::vectorFitToString(v.fit);
    view.loop = drift::vectorLoopToString(v.loop);
    view.offset = drift::usToSeconds(v.startOffsetUs);
    for (auto it = v.slotValues.cbegin(); it != v.slotValues.cend(); ++it)
        view.slotValues.append({it.key(), vectorSlotValueToVariant(it.value())});
    for (auto it = v.keyframes.cbegin(); it != v.keyframes.cend(); ++it) {
        if (!it->isEmpty())
            view.keyframes.append({it.key(), keyframeListToPoints(it.value(), timelineStart)});
    }
    return view;
}
} // namespace
namespace drift::appdetail {

QVariantMap shapeStyleViewToVariant(const ShapeStyleView &view)
{
    QVariantMap m = drift::json::toVariant(view).toMap();
    QVariantList layers;
    layers.reserve(view.layers.size());
    for (const ShadingLayerView &layer : view.layers)
        layers.append(appcontroller_detail::shadingLayerViewToVariant(layer));
    m.insert(QStringLiteral("layers"), layers);
    if (view.kind != drift::shapeKindToString(drift::ShapeKind::Path))
        m.remove(QStringLiteral("path"));
    if (view.keyframes.isEmpty())
        m.remove(QStringLiteral("keyframes"));
    return m;
}

QVariantMap vectorSourceViewToVariant(const VectorSourceView &view)
{
    QVariantMap m = drift::json::toVariant(view).toMap();
    m.insert(QStringLiteral("inline"), m.take(QStringLiteral("isInline")));
    m.remove(QStringLiteral("slotValues"));
    m.insert(QStringLiteral("slots"), appcontroller_detail::entriesToMap(view.slotValues));
    if (view.keyframes.isEmpty())
        m.remove(QStringLiteral("keyframes"));
    return m;
}

QVariantMap vectorSlotViewToVariant(const VectorSlotView &view)
{
    QVariantMap m = drift::json::toVariant(view).toMap();
    if (!view.value.isValid())
        m.remove(QStringLiteral("value"));
    return m;
}

QVariantMap vectorInspectViewToVariant(const VectorInspectView &view)
{
    if (!view.ok) {
        return {{QStringLiteral("ok"), false},
                {QStringLiteral("kind"), view.kind},
                {QStringLiteral("error"), view.error},
                {QStringLiteral("unsupported"), view.unsupported}};
    }
    QVariantMap m = drift::json::toVariant(view).toMap();
    m.remove(QStringLiteral("error"));
    m.remove(QStringLiteral("slotInfos"));
    QVariantList slotRows;
    for (const VectorSlotView &slot : view.slotInfos)
        slotRows.append(vectorSlotViewToVariant(slot));
    m.insert(QStringLiteral("slots"), slotRows);
    if (view.kind != drift::vectorKindToString(drift::VectorKind::Svg))
        m.remove(QStringLiteral("elements"));
    return m;
}

QVariantMap vectorClipResultToVariant(const VectorClipResult &result)
{
    QVariantMap m = vectorInspectViewToVariant(result.report);
    if (!result.id.isEmpty())
        m.insert(QStringLiteral("id"), result.id);
    if (result.track >= 0) {
        m.insert(QStringLiteral("track"), result.track);
        m.insert(QStringLiteral("index"), result.index);
    }
    if (!result.slotErrors.isEmpty())
        m.insert(QStringLiteral("slotErrors"), result.slotErrors);
    return m;
}

QVariantMap model3dSourceViewToVariant(const Model3dSourceView &view)
{
    QVariantMap m = drift::json::toVariant(view).toMap();
    m.remove(QStringLiteral("lights"));
    for (int n = 0; n < view.lights.size(); ++n) {
        const QString prefix = QStringLiteral("light%1_").arg(n + 1);
        const QVariantMap light = drift::json::toVariant(view.lights.at(n)).toMap();
        for (auto it = light.cbegin(); it != light.cend(); ++it)
            m.insert(prefix + it.key(), it.value());
    }
    if (view.keyframes.isEmpty())
        m.remove(QStringLiteral("keyframes"));
    if (view.warning.isEmpty())
        m.remove(QStringLiteral("warning"));
    return m;
}

QVariantMap model3dInspectViewToVariant(const Model3dInspectView &view)
{
    if (!view.ok)
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), view.error}};
    QVariantMap m = drift::json::toVariant(view).toMap();
    m.remove(QStringLiteral("error"));
    const QStringList meshKeys{QStringLiteral("vertexCount"), QStringLiteral("primitiveCount"),
                               QStringLiteral("materialCount"), QStringLiteral("textureCount"),
                               QStringLiteral("warning")};
    const QStringList splatKeys{QStringLiteral("splat"), QStringLiteral("splatCount")};
    const QStringList lodKeys{QStringLiteral("lodLevel"), QStringLiteral("lodLevels"), QStringLiteral("totalSplatCount")};
    for (const QString &key : view.splat ? meshKeys : splatKeys)
        m.remove(key);
    if (!view.splat || view.lodLevel < 0) {
        for (const QString &key : lodKeys)
            m.remove(key);
    }
    if (!view.splat && view.warning.isEmpty())
        m.remove(QStringLiteral("warning"));
    return m;
}

QVariantMap model3dClipResultToVariant(const Model3dClipResult &result)
{
    QVariantMap m = model3dInspectViewToVariant(result.report);
    if (!result.id.isEmpty())
        m.insert(QStringLiteral("id"), result.id);
    if (result.track >= 0) {
        m.insert(QStringLiteral("track"), result.track);
        m.insert(QStringLiteral("index"), result.index);
    }
    m.insert(QStringLiteral("model3d"), model3dSourceViewToVariant(result.model3d));
    if (!result.unknownOptions.isEmpty())
        m.insert(QStringLiteral("unknownOptions"), result.unknownOptions);
    return m;
}

QVariantMap pdfSourceViewToVariant(const PdfSourceView &view)
{
    QVariantMap m = drift::json::toVariant(view).toMap();
    if (view.keyframes.isEmpty())
        m.remove(QStringLiteral("keyframes"));
    return m;
}


QVariantMap maskVertexToMap(const drift::ShapeVertex &v)
{
    return {{QStringLiteral("x"), v.p.x()},       {QStringLiteral("y"), v.p.y()},
            {QStringLiteral("inX"), v.in.x()},    {QStringLiteral("inY"), v.in.y()},
            {QStringLiteral("outX"), v.out.x()},  {QStringLiteral("outY"), v.out.y()},
            {QStringLiteral("mode"), drift::tangentModeToString(v.mode)}};
}

drift::ShapeVertex maskVertexFromVariant(const QVariant &value)
{
    drift::ShapeVertex v;
    if (value.typeId() == QMetaType::QVariantList || value.typeId() == QMetaType::QStringList) {
        const QVariantList pair = value.toList();
        if (pair.size() >= 2)
            v.p = QPointF(pair.at(0).toDouble(), pair.at(1).toDouble());
        return v;
    }
    const QVariantMap map = value.toMap();
    const auto num = [&map](const char *key) { return map.value(QLatin1String(key)).toDouble(); };
    v.p = QPointF(num("x"), num("y"));
    v.in = QPointF(num("inX"), num("inY"));
    v.out = QPointF(num("outX"), num("outY"));
    v.mode = drift::tangentModeFromString(map.value(QStringLiteral("mode")).toString());
    return v;
}

QVariantList maskVerticesToVariant(const QVector<drift::ShapeVertex> &vertices)
{
    QVariantList out;
    out.reserve(vertices.size());
    for (const drift::ShapeVertex &v : vertices)
        out.append(maskVertexToMap(v));
    return out;
}

QVector<drift::ShapeVertex> maskVerticesFromVariant(const QVariantList &list)
{
    QVector<drift::ShapeVertex> out;
    out.reserve(list.size());
    for (const QVariant &value : list)
        out.append(maskVertexFromVariant(value));
    return out;
}

MaskView maskToView(const drift::Mask &m, drift::TimeUs timelineStart)
{
    // Every field round-trips, media included. The inspector edits a mask by copying this view,
    // changing one key and handing it back to setClipMask, so anything missing here is silently
    // reset to its default — which is how toggling Invert used to erase a cutout's media path.
    MaskView view;
    view.shape = drift::maskShapeToString(m.shape);
    view.op = drift::maskOpToString(m.op);
    view.enabled = m.enabled;
    view.name = m.name;
    view.x = m.x;
    view.y = m.y;
    view.w = m.w;
    view.h = m.h;
    view.rotation = m.rotation;
    view.feather = m.feather;
    view.roundness = m.roundness;
    view.invert = m.invert;
    view.lockAspect = m.lockAspect;
    // {x, y} objects rather than [x, y] pairs: a Repeater delegate's `modelData` does not index
    // a nested array reliably, so a freeform's vertices came through as undefined and piled up in
    // the corner. Named fields are also what every other point-ish map in this file uses.
    view.points = MaskVertexView::fromShapes(m.vertices);
    view.mediaPath = m.mediaPath;
    view.mediaFgrPath = m.mediaFgrPath;
    view.mediaSrcOffsetUs = qint64(m.mediaSrcOffsetUs);
    view.mediaFit = drift::maskMediaFitToString(m.mediaFit);
    view.mediaChannel = drift::maskMediaChannelToString(m.mediaChannel);
    view.sequenceId = m.sequenceId;
    view.mediaLoop = m.mediaLoop;
    view.mediaTimeBase = drift::maskMediaTimeBaseToString(m.mediaTimeBase);
    // Read-only, for the inspector and the preview overlay: keyframe edits go through the
    // generic keyframe invokables under "mask.<key>", never through setClipMask, so these are
    // deliberately not parsed back in maskFromView.
    view.animated = m.isAnimated();
    view.pathKeyCount = int(m.pathKeys.size());
    for (auto it = m.keyframes.constBegin(); it != m.keyframes.constEnd(); ++it) {
        if (it->isEmpty())
            continue;
        MaskKeyframeTrackEntry entry;
        entry.prop = it.key();
        entry.points = keyframeListToPoints(it.value(), timelineStart);
        view.keyframes.append(entry);
    }
    return view;
}



bool clipAcceptsPreviewTransform(const drift::Clip &clip)
{
    return clip.type == drift::ClipType::Shape || clip.type == drift::ClipType::Image
           || clip.type == drift::ClipType::Vector || clip.type == drift::ClipType::Model3d
           || clip.type == drift::ClipType::Pdf || clip.type == drift::ClipType::Procedural
           || clip.type == drift::ClipType::Generator || clip.type == drift::ClipType::Text || clip.type == drift::ClipType::Subtitle
           || clip.type == drift::ClipType::Video || clip.type == drift::ClipType::Composite
           || (clip.type == drift::ClipType::Adjustment
               && clip.adjustmentKind == drift::AdjustmentKind::Transform);
}


double clipTransformValue(const drift::KeyframeTrack<double> &track, drift::TimeUs relative, double defaultValue)
{
    if (track.isEmpty())
        return defaultValue;
    return track.evaluateAt(relative);
}

} // namespace drift::appdetail
namespace {

// Shape-only check for callers without a clip: a text key is a flat name, a legacy alias or a
// layer path.
bool looksLikeTextProp(const QString &prop)
{
    if (!prop.startsWith(QLatin1String("text.")))
        return false;
    const QString suffix = prop.mid(5);
    if (suffix.startsWith(QLatin1String("layer.")))
        return true;
    drift::TextStyle probe;
    probe.layers = {drift::shadowLayer(Qt::black, 0, 4, 8, 0.6), drift::glowLayer(Qt::white, 18, 0.8),
                    drift::strokeLayer(2, Qt::black), drift::solidFillLayer(Qt::white)};
    return !drift::textKeyframeCanonicalKey(suffix, probe).isEmpty();
}

bool looksLikeShapeProp(const QString &prop)
{
    if (!prop.startsWith(QLatin1String("shape.")))
        return false;
    const QString suffix = prop.mid(6);
    if (suffix.startsWith(QLatin1String("layer.")))
        return true;
    drift::ShapeStyle probe;
    return !drift::shapeKeyframeCanonicalKey(suffix, probe).isEmpty();
}

bool looksLikeVectorProp(const QString &prop)
{
    if (!prop.startsWith(QLatin1String("vector.svg.")))
        return false;
    drift::VectorSource probe;
    double value = 0.0;
    return drift::vectorSlotScalar(probe, prop.mid(7), &value);
}

bool looksLikePdfProp(const QString &prop)
{
    double value = 0.0;
    return prop.startsWith(QLatin1String("pdf.")) && drift::pdfScalar({}, prop.mid(4), &value);
}

bool looksLikeModel3dProp(const QString &prop)
{
    if (!prop.startsWith(QLatin1String("model3d.")))
        return false;
    drift::Model3dSource probe;
    double value = 0.0;
    return drift::model3dScalar(probe, prop.mid(8), &value) || isLegacyModel3dPoseKey(prop.mid(8));
}

// Well-formed enough to keep in the keyframe-strip selection. Effect params can't be validated
// against a clip here — the selection outlives any particular clip — so only the shape is checked.
bool isKnownKeyframeProp(const QString &prop)
{
    int effectIndex = -1;
    QString paramKey;
    if (parseEffectProp(prop, &effectIndex, &paramKey) || parseAudioEffectProp(prop, &effectIndex, &paramKey))
        return true;
    QString maskKey;
    if (parseMaskProp(prop, &maskKey))
        return true;
    if (looksLikeTextProp(prop) || looksLikeShapeProp(prop) || looksLikeVectorProp(prop)
        || looksLikeModel3dProp(prop) || looksLikePdfProp(prop))
        return true;
    drift::Clip probe;
    return transformTrackForProp(probe, prop) != nullptr;
}

// Transform prop names are lower-case by convention, but effect param keys are verbatim
// identifiers from the effect manifest and are frequently camelCase ("u_blurRadius"), so the
// compound form must survive normalization untouched.
QString normalizeKeyframeProp(const QString &prop)
{
    // "mask.<key>" needs no exemption: every mask key is already lower-case. Text and shape keys
    // are camelCase members ("text.pixelSize", "shape.cornerRadius") and SVG element ids are
    // case-sensitive, so they pass through like effect params.
    const QString trimmed = prop.trimmed();
    static const QStringList camelCase = {
        QStringLiteral("positionX"), QStringLiteral("positionY"), QStringLiteral("scaleX"),
        QStringLiteral("scaleY"),    QStringLiteral("rotationX"), QStringLiteral("rotationY"),
        QStringLiteral("anchorX"),   QStringLiteral("anchorY"),   QStringLiteral("anchorZ"),
        QStringLiteral("lightIntensity"), QStringLiteral("lightRange"), QStringLiteral("lightCone"),
        QStringLiteral("environmentRotation"), QStringLiteral("focusDistance"), QStringLiteral("fStop"),
        QStringLiteral("fogStart"), QStringLiteral("fogDensity"),
        QStringLiteral("spatialX"), QStringLiteral("spatialY"), QStringLiteral("spatialZ"),
        QStringLiteral("spatialWidth"), QStringLiteral("spatialRoomSend")};
    for (const QString &name : camelCase) {
        if (trimmed.compare(name, Qt::CaseInsensitive) == 0)
            return name;
    }
    return trimmed.startsWith(QLatin1String("fx.")) || trimmed.startsWith(QLatin1String("afx."))
                   || trimmed.startsWith(QLatin1String("text."))
                   || trimmed.startsWith(QLatin1String("shape.")) || trimmed.startsWith(QLatin1String("vector."))
                   || trimmed.startsWith(QLatin1String("model3d."))
                   || trimmed.startsWith(QLatin1String("pdf."))
               ? trimmed
               : trimmed.toLower();
}
} // namespace
namespace drift::appdetail {

bool keyTrackValue(drift::KeyframeTrack<double> &track, drift::TimeUs relative, double value,
                   drift::KeyWrite mode, bool record)
{
    if (mode == drift::KeyWrite::Edit) {
        if (!track.isAnimated() && !record)
            return false;
        // With the animation switched off the property reads as its first key, so that is the key
        // an edit has to land on — anything else would type into a value nothing shows.
        if (track.isAnimated() && !track.enabled()) {
            track.setKeyframe(track.keyframes().firstKey(), value);
            return true;
        }
    }
    const drift::TimeUs existing = track.nearestKeyframe(relative, drift::kKeyframeToleranceUs);
    track.setKeyframe(existing >= 0 ? existing : relative, value);
    return true;
}

namespace {
// Relative, so a gizmo's float round trip on a channel it did not move does not count as a change.
bool sameTransformValue(double a, double b)
{
    return qAbs(a - b) <= 1e-5 * qMax(1.0, qMax(qAbs(a), qAbs(b)));
}
} // namespace

bool writeKeyframeValue(drift::KeyframeTrack<double> &track, drift::TimeUs relative, double value,
                        drift::KeyWrite mode, bool record)
{
    // An edit that would key a channel without moving it is dropped, so a drag keys only what it
    // changes (a resize, not the position it leaves alone). An unset track reads as 0 here, which is
    // the default of every channel a gizmo writes that a clip is not created with.
    if (mode == drift::KeyWrite::Edit && (track.isAnimated() || record)
        && sameTransformValue(track.evaluateAt(relative), value)) {
        return false;
    }
    if (!keyTrackValue(track, relative, value, mode, record))
        track.setStaticValue(value);
    return true;
}

drift::TimeUs clipRelativeUs(const drift::Clip &clip, drift::TimeUs timelineUs)
{
    return qBound<drift::TimeUs>(0, timelineUs - clip.timelineStart, clip.timelineDuration);
}

} // namespace drift::appdetail
namespace {

// Which GL flavour the app will run on. This is asked from the GUI thread, where no context is
// current, so it reads the module type rather than a context — the same signal GlRuntime uses to
// pick the surface format, and fixed for the life of the process.
bool runningOnGles()
{
    return QOpenGLContext::openGLModuleType() == QOpenGLContext::LibGLES;
}

} // namespace
namespace drift::appcontroller_detail {

// One parameter as the inspector's row. propPrefix is what the keyframe API addresses the
// param under: "fx.<index>." for an effect, "proc." for a procedural clip.
EffectParamRow paramSpecToRow(const drift::EffectParamSpec &paramDef, const QMap<QString, QVariant> &parameters,
                              const QMap<QString, drift::KeyframeTrack<double>> &keyframes,
                              const QString &propPrefix, drift::TimeUs timelineStart)
{
    QVariant value = parameters.value(
        paramDef.isVec2() || paramDef.isRegion() ? paramDef.key + QLatin1String(".x") : paramDef.key);
    if (!value.isValid())
        value = paramDef.defaultVariant();

    // `value` stays the static value; the row falls back to it whenever the track is empty.
    EffectParamRow param;
    param.key = paramDef.key;
    param.label = paramDef.label;
    param.min = paramDef.min;
    param.max = paramDef.max;
    param.isBoolean = paramDef.isBoolean();
    param.type = paramDef.typeName();
    param.value = value;
    param.group = paramDef.group;
    param.groupCollapsed = paramDef.groupCollapsed;
    param.swatches = paramDef.swatches;
    param.enables = paramDef.enables;
    param.paramType = paramDef.type;
    param.defaultValue = paramDef.defaultValue;
    if (paramDef.isVec2() || paramDef.isRegion())
        param.valueY = parameters.value(paramDef.key + QLatin1String(".y"), paramDef.defaultY);
    if (paramDef.isRegion()) {
        param.valueW = parameters.value(paramDef.key + QLatin1String(".w"), paramDef.defaultW);
        param.valueH = parameters.value(paramDef.key + QLatin1String(".h"), paramDef.defaultH);
        param.regionShape = paramDef.regionShape;
    }
    if (paramDef.isEnum())
        param.options = paramDef.options;
    if (paramDef.type == drift::EffectParamType::Lut) {
        const QString look = value.toString();
        const std::optional<drift::LookEntry> entry = drift::lookForId(look);
        param.lookLabel = entry ? entry->label : look;
        param.missing = !look.isEmpty() && drift::resolveLutPath(look).isEmpty();
    }
    param.step = paramDef.step;
    if (paramDef.isColor())
        param.alpha = paramDef.alpha;
    if (paramDef.type == drift::EffectParamType::Curve) {
        param.curveMode = paramDef.curveMode;
        param.curveChannel = paramDef.curveChannel;
    }
    param.widget = paramDef.widget;
    param.track = paramDef.track;
    if (paramDef.isFilePath()) {
        param.fileFilters = paramDef.fileFilters;
        const QString path = value.toString();
        param.missing = !path.isEmpty() && !QFileInfo::exists(path);
        param.warning = drift::modelAssetWarning(path);
    }
    // A hue in degrees (chroma key's u_keyHue) is still a float on the keyframe stack, but
    // nobody thinks of a backdrop as "121°" — the inspector adds a swatch that maps a
    // picked colour onto it. Detected from the manifest's shape rather than a new param
    // type, so the shader contract and the addon manifests stay as they are.
    param.hue = paramDef.type == drift::EffectParamType::Float && paramDef.min == 0.0
                && paramDef.max == 360.0
                && paramDef.key.endsWith(QLatin1String("hue"), Qt::CaseInsensitive);
    // File paths, clips and sampler inputs carry no `prop`: the keyframe stack is typed
    // double. A colour, vec2 and region animate as per-channel tracks ("<key>.r", "<key>.x"),
    // which share their key times, so the first channel's track stands in for the whole param.
    if (!paramDef.isFilePath() && !paramDef.isClip() && !paramDef.isSampler()) {
        const QString trackKey = paramDef.isColor()  ? paramDef.key + QLatin1String(".r")
                                 : paramDef.isVec2() || paramDef.isRegion()
                                     ? paramDef.key + QLatin1String(".x")
                                     : paramDef.key;
        param.prop = propPrefix + paramDef.key;
        param.keyframes = keyframeTrackToView(keyframes.value(trackKey), timelineStart);
    }
    return param;
}

// MCP reports only the keys a row's type has, as the hand-built map did.
QVariant effectParamRowToVariant(const EffectParamRow &row)
{
    using Type = drift::EffectParamType;
    QVariantMap map = drift::json::toVariant(row).toMap();
    const Type type = row.paramType;
    if (type != Type::Vec2 && type != Type::Region)
        map.remove(QStringLiteral("valueY"));
    if (type != Type::Region) {
        map.remove(QStringLiteral("valueW"));
        map.remove(QStringLiteral("valueH"));
        map.remove(QStringLiteral("regionShape"));
    }
    if (type != Type::Enum)
        map.remove(QStringLiteral("options"));
    if (type != Type::Lut)
        map.remove(QStringLiteral("lookLabel"));
    if (type != Type::Lut && type != Type::FilePath)
        map.remove(QStringLiteral("missing"));
    if (row.step <= 0.0)
        map.remove(QStringLiteral("step"));
    if (type != Type::Color)
        map.remove(QStringLiteral("alpha"));
    if (type != Type::Curve) {
        map.remove(QStringLiteral("curveMode"));
        map.remove(QStringLiteral("curveChannel"));
    }
    if (row.widget.isEmpty())
        map.remove(QStringLiteral("widget"));
    if (row.track.isEmpty())
        map.remove(QStringLiteral("track"));
    if (type != Type::FilePath)
        map.remove(QStringLiteral("fileFilters"));
    if (row.warning.isEmpty())
        map.remove(QStringLiteral("warning"));
    if (!row.hue)
        map.remove(QStringLiteral("hue"));
    map.remove(QStringLiteral("advanced"));
    map.remove(QStringLiteral("unit"));
    map.remove(QStringLiteral("logScale"));
    map.remove(QStringLiteral("tempoSync"));
    if (row.prop.isEmpty()) {
        map.remove(QStringLiteral("prop"));
        map.remove(QStringLiteral("keyframes"));
    }
    return map;
}

// `effectIndex` and `timelineStart` are only needed to describe the params' keyframe tracks: the
// inspector addresses them as "fx.<index>.<key>", and key times are reported on the timeline.
EffectView effectToView(const drift::Effect &effect, int effectIndex, drift::TimeUs timelineStart)
{
    const EffectPresetEntry *def = effectDefForId(effect.catalogId);
    EffectView view;
    if (def) {
        for (const drift::EffectParamSpec &paramDef : def->meta.parameters) {
            if (paramDef.desktopGlOnly && runningOnGles())
                continue;
            view.params.append(paramSpecToRow(paramDef, effect.parameters, effect.paramKeyframes,
                                              QStringLiteral("fx.%1.").arg(effectIndex), timelineStart));
        }
    }
    view.catalogId = effect.catalogId;
    // Compositor-only effects carry no filter name, so an uninstalled one would label itself
    // with an empty string; the catalog id is at least the name the user has to go install.
    view.label = def ? def->meta.displayName : (effect.name.isEmpty() ? effect.catalogId : effect.name);
    view.compositorOnly = def ? def->meta.compositorOnly : false;
    view.needsDepth = def ? def->needsDepth : false;
    view.needsMask = def ? def->needsMask : false;
    view.missing = def == nullptr;
    view.enabled = effect.enabled;
    return view;
}

QVariant effectViewToVariant(const EffectView &view)
{
    QVariantMap map = drift::json::toVariant(view).toMap();
    map.remove(QStringLiteral("presets"));
    map.remove(QStringLiteral("activePreset"));
    map.remove(QStringLiteral("hasAdvanced"));
    map.remove(QStringLiteral("editor"));
    map.remove(QStringLiteral("icon"));
    map.remove(QStringLiteral("thumbnailPath"));
    QVariantList params;
    for (const EffectParamRow &row : view.params)
        params.append(effectParamRowToVariant(row));
    map.insert(QStringLiteral("params"), params);
    return map;
}

// A preset is the current one when every value it lists is what the effect holds, within a
// tenth of a percent of the parameter's range.
bool audioPresetMatches(const AudioEffectPreset &preset, const drift::Effect &effect, const AudioEffectEntry &def)
{
    for (auto it = preset.values.constBegin(); it != preset.values.constEnd(); ++it) {
        const drift::EffectParamSpec *spec = nullptr;
        for (const drift::EffectParamSpec &candidate : def.parameters) {
            if (candidate.key == it.key())
                spec = &candidate;
        }
        if (!spec)
            return false;
        const double current = effect.parameters.contains(it.key()) ? effect.parameters.value(it.key()).toDouble()
                                                                     : spec->defaultValue;
        if (std::abs(current - it.value()) > 1e-6 + 1e-3 * (spec->max - spec->min))
            return false;
    }
    return !preset.values.isEmpty();
}

// Audio effects use the same per-instance shape as video effects, but read from the audio catalog.
// Params are addressed as "afx.<index>.<key>" for the keyframe API, key times on the timeline.
EffectView audioEffectToView(const drift::Effect &effect, int effectIndex, drift::TimeUs timelineStart)
{
    const AudioEffectEntry *def = audioEffectDefForId(effect.catalogId);
    EffectView view;
    if (def) {
        for (const drift::EffectParamSpec &paramDef : def->parameters) {
            QVariant value = effect.parameters.value(paramDef.key);
            if (!value.isValid()) {
                value = paramDef.defaultVariant();
            }
            EffectParamRow param;
            param.key = paramDef.key;
            param.label = paramDef.label;
            param.min = paramDef.min;
            param.max = paramDef.max;
            param.isBoolean = paramDef.isBoolean();
            param.type = paramDef.typeName();
            param.value = value;
            param.paramType = paramDef.type;
            param.step = paramDef.step;
            if (paramDef.isEnum())
                param.options = paramDef.options;
            const AudioParamMeta meta = def->paramMeta.value(paramDef.key);
            param.advanced = meta.advanced;
            view.hasAdvanced = view.hasAdvanced || meta.advanced;
            param.unit = meta.unit;
            param.logScale = meta.logScale;
            param.tempoSync = meta.tempoSync;
            param.prop = QStringLiteral("afx.%1.%2").arg(effectIndex).arg(paramDef.key);
            param.keyframes = keyframeTrackToView(effect.paramKeyframes.value(paramDef.key), timelineStart);
            view.params.append(param);
        }
        for (const AudioEffectPreset &preset : def->presets) {
            view.presets.append(QVariantMap{{QStringLiteral("id"), preset.id},
                                            {QStringLiteral("label"), preset.displayName}});
            if (view.activePreset.isEmpty() && audioPresetMatches(preset, effect, *def))
                view.activePreset = preset.id;
        }
        view.editor = def->editor;
    }
    view.catalogId = effect.catalogId;
    view.label = def ? def->displayName : effect.name;
    view.icon = def ? def->icon : QString();
    view.thumbnailPath = def ? def->thumbnailPath : QString();
    view.missing = def == nullptr;
    view.enabled = effect.enabled;
    return view;
}

QVariant audioEffectViewToVariant(const EffectView &view)
{
    QVariantMap map = drift::json::toVariant(view).toMap();
    map.remove(QStringLiteral("presets"));
    map.remove(QStringLiteral("activePreset"));
    map.remove(QStringLiteral("hasAdvanced"));
    map.remove(QStringLiteral("editor"));
    map.remove(QStringLiteral("compositorOnly"));
    map.remove(QStringLiteral("needsDepth"));
    map.remove(QStringLiteral("needsMask"));
    static const QStringList kAudioParamKeys{
        QStringLiteral("key"),  QStringLiteral("label"), QStringLiteral("min"),
        QStringLiteral("max"),  QStringLiteral("isBoolean"), QStringLiteral("type"),
        QStringLiteral("value"), QStringLiteral("prop"), QStringLiteral("keyframes")};
    QVariantList params;
    for (const EffectParamRow &row : view.params) {
        const QVariantMap full = drift::json::toVariant(row).toMap();
        QVariantMap param;
        for (const QString &key : kAudioParamKeys)
            param.insert(key, full.value(key));
        // Only what the manifest set, so rows of effects without hints keep their shape.
        if (row.paramType == drift::EffectParamType::Enum)
            param.insert(QStringLiteral("options"), full.value(QStringLiteral("options")));
        if (!row.unit.isEmpty())
            param.insert(QStringLiteral("unit"), row.unit);
        if (row.advanced)
            param.insert(QStringLiteral("advanced"), true);
        if (row.logScale)
            param.insert(QStringLiteral("logScale"), true);
        if (row.tempoSync)
            param.insert(QStringLiteral("tempoSync"), true);
        params.append(param);
    }
    map.insert(QStringLiteral("params"), params);
    return map;
}

} // namespace drift::appcontroller_detail
namespace {

// What the timeline strip shows of an effect stack: a badge, and a tooltip listing the names.
// It reads `label` and `enabled` and nothing else, so it has no use for the full view above —
// which walks the catalog's parameter spec, stats every file-path value and builds a keyframe
// track per parameter, once per effect, once per clip, on every edit.
EffectBadge effectBadge(const drift::Effect &effect)
{
    const EffectPresetEntry *def = effectDefForId(effect.catalogId);
    return {def ? def->meta.displayName : (effect.name.isEmpty() ? effect.catalogId : effect.name),
            effect.enabled};
}

EffectBadge audioEffectBadge(const drift::Effect &effect)
{
    const AudioEffectEntry *def = audioEffectDefForId(effect.catalogId);
    return {def ? def->displayName : effect.name, effect.enabled};
}

ClipKeyframesView clipKeyframesToView(const drift::Clip &clip)
{
    const drift::TimeUs start = clip.timelineStart;
    return {keyframeTrackToView(clip.opacity, start),     keyframeTrackToView(clip.positionX, start),
            keyframeTrackToView(clip.positionY, start),   keyframeTrackToView(clip.scaleX, start),
            keyframeTrackToView(clip.scaleY, start),      keyframeTrackToView(clip.rotation, start),
            keyframeTrackToView(clip.rotationX, start),   keyframeTrackToView(clip.rotationY, start),
            keyframeTrackToView(clip.positionZ, start),   keyframeTrackToView(clip.perspective, start),
            keyframeTrackToView(clip.anchorX, start),     keyframeTrackToView(clip.anchorY, start),
            keyframeTrackToView(clip.anchorZ, start),     keyframeTrackToView(clip.volume, start)};
}
} // namespace
namespace drift::appdetail {


drift::Transition *findTransition(drift::Track &track, const QString &transitionId)
{
    for (drift::Transition &transition : track.transitions) {
        if (transition.id == transitionId)
            return &transition;
    }
    return nullptr;
}

LinkedAudioPair linkedAudioPairFor(const drift::Project &project, const drift::Track &track,
                                   const QString &fromClipId, const QString &toClipId)
{
    if (track.type == drift::TrackType::Audio)
        return {};
    const drift::Clip *from = drift::clipById(track, fromClipId);
    const drift::Clip *to = drift::clipById(track, toClipId);
    if (!from || !to || from->linkId.isEmpty() || to->linkId.isEmpty())
        return {};
    for (const drift::ClipRef &pf : drift::linkedPartners(project, *from)) {
        if (project.tracks().at(pf.trackIndex).type != drift::TrackType::Audio)
            continue;
        const drift::Track &audio = project.tracks().at(pf.trackIndex);
        for (const drift::ClipRef &pt : drift::linkedPartners(project, *to)) {
            if (pt.trackIndex != pf.trackIndex)
                continue;
            const drift::Clip &a = audio.clips.at(pf.clipIndex);
            const drift::Clip &b = audio.clips.at(pt.clipIndex);
            if (drift::clipsEligibleForTransition(a, b))
                return {pf.trackIndex, a.id, b.id};
        }
    }
    return {};
}

drift::Transition *findTransitionBetween(drift::Track &track, const QString &fromId, const QString &toId)
{
    for (drift::Transition &t : track.transitions) {
        if (t.fromClipId == fromId && t.toClipId == toId)
            return &t;
    }
    return nullptr;
}

// The audio-track twin of a video transition, or null.
drift::Transition *mirroredAudioTransition(drift::Project &project, int trackIndex, const drift::Transition &t)
{
    const LinkedAudioPair pair = linkedAudioPairFor(project, project.tracks().at(trackIndex), t.fromClipId, t.toClipId);
    return pair.valid() ? findTransitionBetween(project.tracks()[pair.track], pair.fromId, pair.toId) : nullptr;
}

void syncLinkedPartnersFrom(drift::Project &project, const drift::Clip &source,
                            const QSet<QString> &skipClipIds)
{
    // Loose links only travel together; their timing stays independent.
    if (source.linkLoose)
        return;
    for (const drift::ClipRef &ref : drift::linkedPartners(project, source)) {
        const drift::Clip &partner = project.tracks().at(ref.trackIndex).clips.at(ref.clipIndex);
        if (skipClipIds.contains(partner.id) || partner.linkLoose)
            continue;
        drift::syncLinkedTiming(project.tracks()[ref.trackIndex].clips[ref.clipIndex], source);
    }
}



// Keyframe times are clip-relative, so a clip that changes duration would leave its animation
// sliding against the picture. Both clips cover the same source range, so each key is carried
// across through the moment of source it was sitting on.
template<typename T>
void remapKeyframeTrack(drift::KeyframeTrack<T> &dst, const drift::KeyframeTrack<T> &src,
                        const drift::Clip &from, const drift::Clip &to)
{
    if (src.isEmpty())
        return;

    const drift::TimeUs span = from.srcOut - from.srcIn;
    // Keeps the static value, and a track switched off stays off.
    drift::KeyframeTrack<T> out = src;
    out.clearKeyframes();
    // Tangents travel inside each key, so remapping the times carries the shape with them.
    for (auto it = src.keyframes().constBegin(); it != src.keyframes().constEnd(); ++it) {
        const drift::TimeUs sourceOffset =
            from.hasSpeedCurve() ? from.speedCurve.sourceOffsetForTimelineOffset(it.key(), span)
                                 : from.sourceDeltaForTimelineDelta(it.key());
        out.setKeyframe(to.speedCurve.timelineOffsetForSourceOffset(sourceOffset, span), it.value());
    }
    dst = out;
}

void remapKeyframesForRetime(drift::Clip &dst, const drift::Clip &src)
{
    remapKeyframeTrack(dst.opacity, src.opacity, src, dst);
    remapKeyframeTrack(dst.positionX, src.positionX, src, dst);
    remapKeyframeTrack(dst.positionY, src.positionY, src, dst);
    remapKeyframeTrack(dst.scaleX, src.scaleX, src, dst);
    remapKeyframeTrack(dst.scaleY, src.scaleY, src, dst);
    remapKeyframeTrack(dst.rotation, src.rotation, src, dst);
    remapKeyframeTrack(dst.rotationX, src.rotationX, src, dst);
    remapKeyframeTrack(dst.rotationY, src.rotationY, src, dst);
    remapKeyframeTrack(dst.positionZ, src.positionZ, src, dst);
    remapKeyframeTrack(dst.perspective, src.perspective, src, dst);
    remapKeyframeTrack(dst.anchorX, src.anchorX, src, dst);
    remapKeyframeTrack(dst.anchorY, src.anchorY, src, dst);
    remapKeyframeTrack(dst.anchorZ, src.anchorZ, src, dst);
    remapKeyframeTrack(dst.volume, src.volume, src, dst);
    for (const drift::SpatialParam &param : drift::kSpatialParams)
        remapKeyframeTrack(dst.spatial.*param.track, src.spatial.*param.track, src, dst);

    for (int i = 0; i < dst.effects.size() && i < src.effects.size(); ++i) {
        const QMap<QString, drift::KeyframeTrack<double>> &srcParams = src.effects.at(i).paramKeyframes;
        for (auto it = srcParams.constBegin(); it != srcParams.constEnd(); ++it)
            remapKeyframeTrack(dst.effects[i].paramKeyframes[it.key()], it.value(), src, dst);
    }
    for (int i = 0; i < dst.audioEffects.size() && i < src.audioEffects.size(); ++i) {
        const QMap<QString, drift::KeyframeTrack<double>> &srcParams = src.audioEffects.at(i).paramKeyframes;
        for (auto it = srcParams.constBegin(); it != srcParams.constEnd(); ++it)
            remapKeyframeTrack(dst.audioEffects[i].paramKeyframes[it.key()], it.value(), src, dst);
    }
}

} // namespace drift::appdetail

bool AppController::writeClipProp(drift::Clip &clip, const QString &prop, drift::TimeUs relative,
                                  double value, drift::KeyWrite mode, bool record)
{
    return writeClipPropValue(clip, prop, relative, value, mode, record);
}

drift::KeyframeTrack<double> *AppController::transformTrack(drift::Clip &clip, const QString &prop)
{
    return transformTrackForProp(clip, prop);
}

drift::KeyframeTrack<double> *AppController::propKeyframeTrack(drift::Clip &clip, const QString &prop,
                                                               bool create)
{
    return keyframeTrackForProp(clip, prop, create);
}

const drift::KeyframeTrack<double> *AppController::propKeyframeTrack(const drift::Clip &clip,
                                                                     const QString &prop) const
{
    return keyframeTrackForProp(clip, prop);
}

void AppController::clearPose3d(drift::Clip &clip)
{
    clearClipPose3d(clip);
}
namespace drift::appdetail {


void clearClipLayout(drift::Clip &clip)
{
    clip.positionX = {};
    clip.positionY = {};
    clip.scaleX = {};
    clip.scaleY = {};
    clip.frameW = 0.0;
    clip.frameH = 0.0;
}

void refreshClipFrame(const drift::Project &project, drift::Clip &clip)
{
    if (clip.type != drift::ClipType::Video && clip.type != drift::ClipType::Image
        && clip.type != drift::ClipType::Pdf && clip.type != drift::ClipType::Vector)
        return;
    const QSizeF fit = drift::clipFitFrameSize(project, clip);
    clip.frameW = fit.width();
    clip.frameH = fit.height();
}

void setClipFrameBox(drift::Clip &clip, double x, double y, double w, double h)
{
    clearClipLayout(clip);
    clip.frameW = qMax(1.0, w);
    clip.frameH = qMax(1.0, h);
    clip.positionX.setStaticValue(x + clip.frameW / 2.0);
    clip.positionY.setStaticValue(y + clip.frameH / 2.0);
}

} // namespace drift::appdetail

ClipView AppController::clipToView(const drift::Clip &clip, const drift::Clip *videoEffectHost,
                                   const drift::Clip *audioEffectHost,
                                   const drift::Clip *maskHost,
                                   const drift::Clip *faceSource) const
{
    // Face landmarks live on the media clip, so a linked adjustment reports its host's.
    const drift::Clip &face = faceSource ? *faceSource : clip;
    // A media clip's stack physically lives on the adjustment linked to it, but the inspector
    // and the MCP tools still ask the clip for "its" effects — so report the host's list here.
    // Indices line up 1:1 with what the effect invokables take, because a clip has at most one
    // linked adjustment per kind. The two kinds are separate adjustments, hence two hosts. An
    // adjustment clip passes neither and reports its own lists.
    const drift::Clip &videoHost = videoEffectHost ? *videoEffectHost : clip;
    const drift::Clip &audioHost = audioEffectHost ? *audioEffectHost : clip;

    const auto fadeShapePoints = [](const drift::FadeShape &shape) {
        QList<FadeCurvePoint> points;
        for (const QPointF &pt : shape.points())
            points.append({pt.x(), pt.y()});
        return points;
    };
    const auto animToView = [](const drift::ClipAnimation &anim) {
        ClipAnimView view;
        view.kind = anim.kindId.isEmpty() ? QStringLiteral("none") : anim.kindId;
        for (auto it = anim.parameters.constBegin(); it != anim.parameters.constEnd(); ++it)
            view.parameters.append({it.key(), it.value()});
        view.duration = drift::usToSeconds(anim.durationUs);
        view.curve = drift::fadeCurveToString(anim.curve);
        view.handles = handlesToList(anim.shape);
        return view;
    };

    // Full source length backs the filmstrip's timestamp mapping (the strip is sampled across
    // the whole source, so tiles need the total to place srcIn/srcOut within it).
    const drift::MediaAsset *sourceAsset = m_project.asset(clip.assetId);
    const drift::MediaAsset *faceAsset = m_project.asset(face.assetId);

    ClipView view;
    view.id = clip.id;
    view.name = clip.name;
    view.label = clip.label;
    view.path = clip.path;
    view.sourceFrame = clip.sourceFrame;
    view.sourceFrameAngle = clip.sourceFrameAngle;
    view.sourceWidth = sourceAsset ? sourceAsset->width : 0;
    view.sourceHeight = sourceAsset ? sourceAsset->height : 0;
    view.sourceRotation = sourceAsset ? sourceAsset->rotationDegrees : 0;
    view.kind = drift::clipTypeToString(clip.type);
    // The nested timeline a composite (or the audio separated from one) plays.
    view.sequenceId = clip.sequenceId;
    // Adjustment clips only: which inspector they get, and whether the timeline should treat
    // their edges as pinned.
    view.adjustmentKind = drift::adjustmentKindToString(clip.adjustmentKind);
    view.linkedClipId = clip.linkedClipId;
    view.thumbnailPath = clip.thumbnailPath;
    view.filmstripPath = clip.filmstripPath;
    view.textContent = clip.textContent;
    view.textStyle = textStyleToView(clip.textStyle, clip.timelineStart);
    view.textLayoutMode = drift::textLayoutModeToString(clip.textLayoutMode);
    view.textPaddingInsideBounds = clip.textPaddingInsideBounds;
    view.solid3dFallback = clip.textStyle.solid3d.enabled ? FrameCompositor::solid3dFallbackReason(clip.id) : QString();
    for (const drift::SubtitleCue &cue : clip.subtitleCues)
        view.subtitleCues.append({drift::usToSeconds(cue.startUs), drift::usToSeconds(cue.endUs), cue.text, cue.source,
                                  drift::cueWordViews(cue.words), cue.styleId, drift::styleOverrideEntries(cue.styleOverride)});
    view.shapeStyle = shapeStyleToView(clip.shapeStyle, clip.timelineStart);
    view.blendMode = drift::blendModeToString(clip.blendMode);
    view.speed = clip.speed;
    view.preservePitch = clip.preservePitch;
    view.hasEmbeddedAudio = clip.type == drift::ClipType::Video && !clip.suppressEmbeddedAudio
        && (!sourceAsset || !sourceAsset->hasAudioKnown || sourceAsset->hasAudio);
    view.hasSpeedCurve = clip.hasSpeedCurve();
    view.framesCoverProject = !face.hasSpeedCurve() && faceAsset
                              && drift::framesAlreadyCoverProject(faceAsset->fps, face.speed, m_project.fps());
    view.reverse = clip.reverse;
    view.loop = clip.loop;
    view.enabled = clip.enabled;
    view.flipH = clip.flipH;
    view.layer3d = clip.layer3d;
    view.frameW = clip.frameW > 0.0 ? clip.frameW : double(m_project.width());
    view.frameH = clip.frameH > 0.0 ? clip.frameH : double(m_project.height());
    view.depthOcclude = clip.depthOcclude;
    view.ignoreCamera = clip.ignoreCamera;
    view.motionBlur = clip.motionBlur.enabled;
    view.motionBlurShutter = clip.motionBlur.shutterAngle;
    view.motionBlurQuality = drift::motionBlurQualityToString(clip.motionBlur.quality);
    view.aimAtTarget = clip.aimAtTarget;
    if (drift::takesSceneLights(clip)) {
        view.sceneLighting = drift::sceneLightingToString(clip.sceneLighting);
        view.castShadow = clip.castShadow;
    }
    if (drift::takesSceneToneMap(clip)) {
        view.sceneToneMap = drift::sceneToneMapToString(clip.sceneToneMap);
        view.sceneExposure = clip.sceneExposure;
    }
    if (drift::isLightClip(clip)) {
        view.light = {drift::lightTypeToString(clip.light.type), clip.light.color.name(),
                      keyframeTrackToView(clip.light.intensity, clip.timelineStart),
                      keyframeTrackToView(clip.light.range, clip.timelineStart),
                      keyframeTrackToView(clip.light.cone, clip.timelineStart), clip.light.castsShadow,
                      clip.light.shadowArea};
    }
    if (drift::isCameraClip(clip)) {
        view.lens = {clip.lens.depthOfField,
                     keyframeTrackToView(clip.lens.focusDistance, clip.timelineStart),
                     keyframeTrackToView(clip.lens.fStop, clip.timelineStart),
                     clip.lens.fog,
                     clip.lens.fogColor.name(),
                     keyframeTrackToView(clip.lens.fogStart, clip.timelineStart),
                     keyframeTrackToView(clip.lens.fogDensity, clip.timelineStart)};
    }
    if (drift::isEnvironmentClip(clip)) {
        view.environment = {drift::environmentRigToString(clip.light.rig),
                            QFileInfo(clip.path).fileName(),
                            keyframeTrackToView(clip.light.intensity, clip.timelineStart),
                            keyframeTrackToView(clip.light.rotation, clip.timelineStart)};
    }
    view.flipV = clip.flipV;
    // Discrete lossless orientation fix, distinct from the free "rotation" keyframe track.
    // "orientation" is the absolute result (what the inspector shows), the correction is what is
    // stored — see drift::Clip::rotationCorrection.
    view.rotationCorrection = clip.rotationCorrection;
    view.orientation = clipOrientation(clip);
    // Same redirect as the effect stacks above: a media clip's mask lives on the adjustment
    // pinned to it, but the inspector and the MCP tools still ask the clip for "its" mask.
    view.mask = maskToView(maskHost ? maskHost->mask : clip.mask,
                           maskHost ? maskHost->timelineStart : clip.timelineStart);
    view.hasFaceTrack = !face.faceTrackPath.isEmpty();
    // Whether the clip carries the pointer activity Drift recorded alongside it, which is what
    // zoom_to_clicks reads. Derived from the media path rather than stored, so a recording and
    // its sidecar cannot drift apart.
    view.hasInputLog = hasInputLogFor(clip.path);
    view.faceTrackHasContours = faceTrackHasContours(face.faceTrackPath);
    view.faceTrackHasMesh = faceTrackHasMesh(face.faceTrackPath);
    view.faceTrackFaceCount = faceTrackFaceCount(face.faceTrackPath);
    // Whether there is anything a face scan could run on at all: an unlinked adjustment or an
    // audio clip has no source, and the inspector must not offer to scan one.
    view.canFaceTrack = face.type == drift::ClipType::Video || face.type == drift::ClipType::Image;
    view.hasDepth = !face.depthPath.isEmpty();
    // Depth lives on the media clip an effect adjustment is pinned to, and so does its job; the
    // inspector needs that clip's id to follow the job's progress.
    view.depthClipId = face.id;
    view.canDepth = face.type == drift::ClipType::Video || face.type == drift::ClipType::Image;
    view.stabilized = clip.stabilizeAppliedSmoothing >= 0;
    view.stabilizing = clip.stabilizing;
    view.stabilizeMode = drift::stabilizeModeToString(clip.stabilizeMode);
    view.stabilizeAppliedMode = drift::stabilizeModeToString(clip.stabilizeAppliedMode);
    view.stabilizeSmoothing = clip.stabilizeSmoothing;
    view.stabilizeTripod = clip.stabilizeTripod;
    view.stabilizeStale = clip.stabilizeAppliedSmoothing >= 0
                          && (clip.stabilizeSmoothing != clip.stabilizeAppliedSmoothing
                              || clip.stabilizeTripod != clip.stabilizeAppliedTripod
                              || clip.stabilizeMode != clip.stabilizeAppliedMode);
    view.stabilizeProgress = m_stabilize->progressFor(clip.id);
    view.stabilizeStatus = m_stabilize->statusFor(clip.id);
    view.start = drift::usToSeconds(clip.timelineStart);
    view.duration = drift::usToSeconds(clip.timelineDuration);
    view.inPoint = drift::usToSeconds(clip.srcIn);
    view.outPoint = drift::usToSeconds(clip.srcOut);
    view.sourceDuration = sourceAsset ? drift::usToSeconds(sourceAsset->durationUs) : 0.0;
    view.assetId = clip.assetId;
    view.assetIndex = assetIndexForClip(clip);
    view.linked = !clip.linkId.isEmpty();
    // The pairing key itself, so a trim drag can carry its A/V companion on screen without
    // waiting for the commit to sync it.
    view.linkId = clip.linkId;
    view.audioStreamIndex = clip.audioStreamIndex;
    view.pan = clip.pan;
    view.volume = clip.volume.isEmpty() ? 1.0 : clip.volume.evaluateAt(0);
    view.fadeIn = drift::usToSeconds(clip.fadeInUs);
    view.fadeOut = drift::usToSeconds(clip.fadeOutUs);
    view.fadeInCurve = drift::fadeCurveToString(clip.fadeInCurve);
    view.fadeInShape = fadeShapePoints(clip.fadeInShape);
    view.fadeInHandles = handlesToList(clip.fadeInShape);
    view.fadeOutCurve = drift::fadeCurveToString(clip.fadeOutCurve);
    view.fadeOutShape = fadeShapePoints(clip.fadeOutShape);
    view.fadeOutHandles = handlesToList(clip.fadeOutShape);
    view.animIn = animToView(clip.animIn);
    view.animOut = animToView(clip.animOut);
    for (int i = 0; i < videoHost.effects.size(); ++i)
        view.effects.append(effectToView(videoHost.effects.at(i), i, clip.timelineStart));
    for (int i = 0; i < audioHost.audioEffects.size(); ++i)
        view.audioEffects.append(audioEffectToView(audioHost.audioEffects.at(i), i, clip.timelineStart));
    view.keyframes = clipKeyframesToView(clip);
    if (clip.type == drift::ClipType::Vector)
        view.vector = vectorSourceToView(clip.vector, clip.timelineStart);
    if (clip.type == drift::ClipType::Model3d)
        view.model3d = model3dSourceToView(clip.model3d, clip.timelineStart);
    if (clip.type == drift::ClipType::Pdf)
        view.pdf = pdfSourceToView(clip.pdf, clip.timelineStart);
    if (clip.type == drift::ClipType::Procedural) {
        const drift::ProceduralPackage package = proceduralForId(clip.procedural.packageId);
        for (const drift::EffectParamSpec &spec : package.parameters) {
            if (spec.desktopGlOnly && runningOnGles())
                continue;
            view.procedural.params.append(paramSpecToRow(spec, clip.procedural.parameters,
                                                         clip.procedural.paramKeyframes,
                                                         QStringLiteral("proc."), clip.timelineStart));
        }
        view.procedural.packageId = clip.procedural.packageId;
        view.procedural.packageName = package.valid ? package.displayName : QString();
        view.procedural.seed = clip.procedural.seed;
        for (auto it = clip.procedural.parameters.constBegin(); it != clip.procedural.parameters.constEnd(); ++it)
            view.procedural.parameters.append({it.key(), it.value()});
        view.procedural.packageMissing = !package.valid;
        view.procedural.codeWithheld = package.codeWithheld;
    }
    if (clip.type == drift::ClipType::Generator) {
        const drift::GeneratorKind *kind = drift::generatorKind(clip.procedural.packageId);
        if (kind) {
            for (const drift::EffectParamSpec &spec : kind->parameters) {
                view.generator.params.append(paramSpecToRow(spec, clip.procedural.parameters,
                                                            clip.procedural.paramKeyframes,
                                                            QStringLiteral("proc."), clip.timelineStart));
            }
        }
        view.generator.kindId = clip.procedural.packageId;
        view.generator.kindName = kind ? kind->label : QString();
        view.generator.description = kind ? kind->description : QString();
        view.generator.seed = clip.procedural.seed;
    }
    if (clip.type == drift::ClipType::Text)
        view.textScript = clip.textScript;
    view.textWordRoles = wordRolesToEntries(clip.textWordRoles);
    return view;
}

namespace drift::appcontroller_detail {

namespace {

// A word as the old map wrote it: role, emoji, hidden, locked, confidence and style only when set.
QVariantMap cueWordViewToVariant(const CueWordView &word)
{
    QVariantMap m = drift::json::toVariant(word).toMap();
    m.remove(QStringLiteral("hasStyle"));
    if (word.role < 0)
        m.remove(QStringLiteral("role"));
    if (word.emoji.isEmpty())
        m.remove(QStringLiteral("emoji"));
    if (!word.hidden)
        m.remove(QStringLiteral("hidden"));
    if (!word.locked)
        m.remove(QStringLiteral("locked"));
    if (word.confidence < 0.0)
        m.remove(QStringLiteral("confidence"));
    if (!word.hasStyle) {
        m.remove(QStringLiteral("style"));
    } else {
        QVariantMap style = m.value(QStringLiteral("style")).toMap();
        if (!word.style.bold)
            style.remove(QStringLiteral("bold"));
        if (!word.style.italic)
            style.remove(QStringLiteral("italic"));
        m.insert(QStringLiteral("style"), style);
    }
    return m;
}

} // namespace

QVariantMap clipViewToVariant(const ClipView &view)
{
    QVariantMap m = drift::json::toVariant(view).toMap();
    m.insert(QStringLiteral("sourceFrame"), view.sourceFrame);
    QVariantList cues;
    cues.reserve(view.subtitleCues.size());
    for (const SubtitleCueView &cue : view.subtitleCues) {
        QVariantMap cueMap = drift::json::toVariant(cue).toMap();
        QVariantList words;
        words.reserve(cue.words.size());
        for (const CueWordView &word : cue.words)
            words.append(cueWordViewToVariant(word));
        cueMap.insert(QStringLiteral("words"), words);
        cueMap.insert(QStringLiteral("styleOverride"), entriesToMap(cue.styleOverride));
        cues.append(cueMap);
    }
    m.insert(QStringLiteral("subtitleCues"), cues);
    m.insert(QStringLiteral("textStyle"), textStyleViewToVariant(view.textStyle));
    m.insert(QStringLiteral("shapeStyle"), shapeStyleViewToVariant(view.shapeStyle));
    const auto anim = [](const ClipAnimView &a) {
        QVariantMap out = drift::json::toVariant(a).toMap();
        out.insert(QStringLiteral("parameters"), entriesToMap(a.parameters));
        return out;
    };
    m.insert(QStringLiteral("animIn"), anim(view.animIn));
    m.insert(QStringLiteral("animOut"), anim(view.animOut));
    QVariantList effects;
    for (const EffectView &effect : view.effects)
        effects.append(effectViewToVariant(effect));
    m.insert(QStringLiteral("effects"), effects);
    QVariantList audioEffects;
    for (const EffectView &effect : view.audioEffects)
        audioEffects.append(audioEffectViewToVariant(effect));
    m.insert(QStringLiteral("audioEffects"), audioEffects);

    for (const char *key : {"vector", "model3d", "pdf", "procedural", "generator", "textScript", "textWordRoles",
                            "textLayoutMode", "textPaddingInsideBounds", "caps", "lens"})
        m.remove(QLatin1String(key));
    if (view.light.type.isEmpty())
        m.remove(QStringLiteral("light"));
    if (view.environment.rig.isEmpty())
        m.remove(QStringLiteral("environment"));
    if (view.sceneLighting.isEmpty()) {
        m.remove(QStringLiteral("sceneLighting"));
        m.remove(QStringLiteral("castShadow"));
    }
    if (view.sceneToneMap.isEmpty()) {
        m.remove(QStringLiteral("sceneToneMap"));
        m.remove(QStringLiteral("sceneExposure"));
    }
    if (view.kind == QLatin1String("vector"))
        m.insert(QStringLiteral("vector"), vectorSourceViewToVariant(view.vector));
    if (view.kind == QLatin1String("model3d"))
        m.insert(QStringLiteral("model3d"), model3dSourceViewToVariant(view.model3d));
    if (view.kind == QLatin1String("pdf"))
        m.insert(QStringLiteral("pdf"), pdfSourceViewToVariant(view.pdf));
    const auto paramRows = [](const QList<EffectParamRow> &rows) {
        QVariantList out;
        for (const EffectParamRow &row : rows)
            out.append(effectParamRowToVariant(row));
        return out;
    };
    if (view.kind == QLatin1String("procedural")) {
        QVariantMap procedural = drift::json::toVariant(view.procedural).toMap();
        procedural.insert(QStringLiteral("parameters"), entriesToMap(view.procedural.parameters));
        procedural.insert(QStringLiteral("params"), paramRows(view.procedural.params));
        m.insert(QStringLiteral("procedural"), procedural);
    }
    if (view.kind == QLatin1String("generator")) {
        QVariantMap generator = drift::json::toVariant(view.generator).toMap();
        generator.insert(QStringLiteral("params"), paramRows(view.generator.params));
        m.insert(QStringLiteral("generator"), generator);
    }
    if (view.kind == QLatin1String("text") && !view.textScript.isEmpty())
        m.insert(QStringLiteral("textScript"), view.textScript);
    if (view.kind == QLatin1String("text") && view.textLayoutMode != QLatin1String("fixedBox")
        && !view.textLayoutMode.isEmpty())
        m.insert(QStringLiteral("textLayoutMode"), view.textLayoutMode);
    if (!view.textWordRoles.isEmpty())
        m.insert(QStringLiteral("textWordRoles"), entriesToMap(view.textWordRoles));
    return m;
}

} // namespace drift::appcontroller_detail

// The timeline strip's view of a clip. Same source fields as the inspector map above, minus
// everything only an inspector opens — textStyle alone is 45 keys and ten colour-to-string
// conversions. Built as a value rather than a QVariantMap because this one runs for every clip
// in the project on every edit, and the model it feeds compares rows to find what changed.
TimelineClipsModel::Row AppController::clipRow(const drift::Clip &clip,
                                               const drift::Clip *videoEffectHost,
                                               const drift::Clip *audioEffectHost) const
{
    const drift::Clip &videoHost = videoEffectHost ? *videoEffectHost : clip;
    const drift::Clip &audioHost = audioEffectHost ? *audioEffectHost : clip;
    const drift::MediaAsset *sourceAsset = m_project.asset(clip.assetId);

    TimelineClipsModel::Row row;
    row.id = clip.id;
    row.name = clip.name;
    if (row.name.isEmpty() && clip.adjustmentKind == drift::AdjustmentKind::Mask && clip.mask.isSequence())
        row.name = clip.mask.name;
    row.path = clip.path;
    row.kind = drift::clipTypeToString(clip.type);
    if (clip.type == drift::ClipType::Procedural) {
        const drift::ProceduralPackage package = proceduralForId(clip.procedural.packageId);
        row.packageMissing = !package.valid;
        row.codeWithheld = package.codeWithheld;
    }
    row.adjustmentKind = drift::adjustmentKindToString(clip.adjustmentKind);
    row.linkedClipId = clip.linkedClipId;
    row.linkId = clip.linkId;
    row.linked = !clip.linkId.isEmpty();
    row.filmstripPath = clip.filmstripPath;
    row.textContent = clip.textContent;
    row.rotationCorrection = clip.rotationCorrection;
    row.start = drift::usToSeconds(clip.timelineStart);
    row.duration = drift::usToSeconds(clip.timelineDuration);
    row.inPoint = drift::usToSeconds(clip.srcIn);
    row.outPoint = drift::usToSeconds(clip.srcOut);
    row.sourceDuration = sourceAsset ? drift::usToSeconds(sourceAsset->durationUs) : 0.0;
    row.enabled = clip.enabled;
    row.generatedBy = clip.generatedBy;
    row.sequenceId = clip.sequenceId;
    row.loop = clip.loops();
    if (row.loop) {
        row.loopPeriod = drift::usToSeconds(clip.loopPeriodUs());
        row.loopPhase = drift::usToSeconds(clip.loopOffsetUs) / clip.effectiveSpeed();
    }
    row.audioStreamIndex = clip.audioStreamIndex;
    // For the waveform bar: not once the audio has been separated, nor when the source has no
    // audio stream. An unprobed source gets the benefit of the doubt; its waveform stays empty.
    row.hasEmbeddedAudio = clip.type == drift::ClipType::Video && !clip.suppressEmbeddedAudio
        && (!sourceAsset || !sourceAsset->hasAudioKnown || sourceAsset->hasAudio);
    row.fadeIn = drift::usToSeconds(clip.fadeInUs);
    row.fadeOut = drift::usToSeconds(clip.fadeOutUs);
    row.fadeInCurve = drift::fadeCurveToString(clip.fadeInCurve);
    row.fadeOutCurve = drift::fadeCurveToString(clip.fadeOutCurve);
    // Only a Custom curve is drawn from these points, and the strip keys its fade canvases on
    // the list — so it has to be present, not populated.
    const auto customPoints = [](drift::FadeCurve curve, const drift::FadeShape &shape) {
        QVariantList points;
        if (curve == drift::FadeCurve::Custom) {
            for (const QPointF &pt : shape.points()) {
                points.append(QVariantMap{
                    {QStringLiteral("t"), pt.x()},
                    {QStringLiteral("g"), pt.y()},
                });
            }
        }
        return points;
    };
    row.fadeInShape = customPoints(clip.fadeInCurve, clip.fadeInShape);
    row.fadeOutShape = customPoints(clip.fadeOutCurve, clip.fadeOutShape);
    row.fadeInHandles = handlesToVariant(clip.fadeInShape);
    row.fadeOutHandles = handlesToVariant(clip.fadeOutShape);
    for (const drift::Effect &effect : videoHost.effects)
        row.effects.append(effectBadge(effect));
    for (const drift::Effect &effect : audioHost.audioEffects)
        row.audioEffects.append(audioEffectBadge(effect));
    row.fadeInCurveTyped = clip.fadeInCurve;
    row.fadeInShapeTyped = clip.fadeInShape;
    row.fadeOutCurveTyped = clip.fadeOutCurve;
    row.fadeOutShapeTyped = clip.fadeOutShape;
    QStringList effectNames;
    for (const QList<EffectBadge> *list : {&row.effects, &row.audioEffects}) {
        for (const EffectBadge &fx : *list) {
            const QString label = fx.label.isEmpty() ? tr("Effect") : fx.label;
            effectNames.append(fx.enabled ? label : tr("%1 (off)").arg(label));
        }
    }
    row.effectsLabel = effectNames.join(QStringLiteral(" · "));
    const QList<drift::TimeUs> keyTimes = drift::clipKeyTimes(clip);
    row.keyTimes.reserve(keyTimes.size());
    for (const drift::TimeUs at : keyTimes)
        row.keyTimes.append(drift::usToSeconds(at));
    for (const auto &kv : clip.volume.keyframes().asKeyValueRange())
        row.volumeKeys.append(QVariantMap{
            {QStringLiteral("t"), drift::usToSeconds(kv.first)},
            {QStringLiteral("v"), kv.second.value},
        });
    row.volumeTyped = clip.volume;
    const bool carriesAudio = clip.type == drift::ClipType::Audio
                              || (clip.type == drift::ClipType::Video && row.hasEmbeddedAudio);
    if (carriesAudio && clip.volume.keyframes().size() <= 1) {
        const double gain = clip.volume.isEmpty() ? 1.0 : clip.volume.evaluateAt(0);
        if (gain <= 0.0) {
            row.volumeLabel = tr("-inf dB");
        } else if (const double db = 20.0 * std::log10(gain); std::abs(db) >= 0.05) {
            row.volumeLabel = tr("%1 dB").arg((db > 0.0 ? QStringLiteral("+") : QString())
                                              + QString::number(db, 'f', 1));
        }
    }
    return row;
}

void AppController::syncClipModels()
{
    const QList<drift::Track> &tracks = m_project.tracks();
    while (m_clipModels.size() < tracks.size())
        m_clipModels.append(new TimelineClipsModel(this));

    for (int ti = 0; ti < tracks.size(); ++ti) {
        const drift::Track &track = tracks.at(ti);

        // Each clip's effect stack lives on the adjustment linked to it in one of this track's
        // lanes. Gathered once per track rather than resolved per clip, which would be quadratic.
        QHash<QString, const drift::Clip *> videoHosts;
        QHash<QString, const drift::Clip *> audioHosts;
        const QList<int> laneIndexes = drift::adjustmentLaneIndexes(m_project, ti);
        if (!track.isAdjustment()) {
            for (const int laneIndex : laneIndexes) {
                for (const drift::Clip &adjustment : tracks.at(laneIndex).clips) {
                    if (adjustment.linkedClipId.isEmpty())
                        continue;
                    if (adjustment.adjustmentKind == drift::AdjustmentKind::VideoEffects)
                        videoHosts.insert(adjustment.linkedClipId, &adjustment);
                    else if (adjustment.adjustmentKind == drift::AdjustmentKind::AudioEffects)
                        audioHosts.insert(adjustment.linkedClipId, &adjustment);
                }
            }
        }

        QList<TimelineClipsModel::Row> rows;
        rows.reserve(track.clips.size());
        for (const drift::Clip &clip : track.clips) {
            rows.append(clipRow(clip, videoHosts.value(clip.id, nullptr),
                                audioHosts.value(clip.id, nullptr)));
        }
        m_clipModels[ti]->setRows(std::move(rows));
        m_clipModels[ti]->setDecorations(trackDecorations(track, visibleAdjustmentLanes(ti)));
    }

    // Slots past the end belong to tracks that are gone. Emptied rather than deleted — see the
    // note on m_clipModels.
    for (int ti = tracks.size(); ti < m_clipModels.size(); ++ti) {
        m_clipModels[ti]->setRows({});
        m_clipModels[ti]->setDecorations({});
    }
}

TimelineClipsModel::Decorations AppController::trackDecorations(const drift::Track &track,
                                                                const QList<int> &laneIndexes) const
{
    TimelineClipsModel::Decorations out;
    out.adjustmentLanes = laneIndexes;

    // Gaps are whatever time no clip covers between two neighbours in start order, plus the
    // stretch before the first clip when it does not start at zero — closeGap() at 0 pulls the
    // track to the start of the timeline. They are never stored, only derived.
    QList<const drift::Clip *> sorted;
    sorted.reserve(track.clips.size());
    for (const drift::Clip &clip : track.clips)
        sorted.append(&clip);
    std::stable_sort(sorted.begin(), sorted.end(), [](const drift::Clip *a, const drift::Clip *b) {
        return a->timelineStart < b->timelineStart;
    });
    if (!sorted.isEmpty() && sorted.first()->timelineStart > 0)
        out.gaps.append({0.0, drift::usToSeconds(sorted.first()->timelineStart)});
    for (int i = 0; i + 1 < sorted.size(); ++i) {
        const drift::TimeUs gapStart = sorted.at(i)->timelineEnd();
        const drift::TimeUs gapEnd = sorted.at(i + 1)->timelineStart;
        if (gapEnd > gapStart)
            out.gaps.append({drift::usToSeconds(gapStart), drift::usToSeconds(gapEnd)});
    }

    if (!trackAllowsTransitions(track.type))
        return out;

    // One region per clip that overlaps its transition partner or carries a transition to it —
    // the same partner the transition commands resolve, so a click lands on what is drawn.
    for (int left = 0; left < track.clips.size(); ++left) {
        const int right = findTransitionPartnerIndex(track, left);
        if (right < 0)
            continue;
        const drift::Clip &fromClip = track.clips.at(left);
        const drift::Clip &toClip = track.clips.at(right);
        const drift::Transition *transition = nullptr;
        for (const drift::Transition &candidate : track.transitions) {
            if (candidate.fromClipId == fromClip.id && candidate.toClipId == toClip.id) {
                transition = &candidate;
                break;
            }
        }

        TransitionRegion region;
        region.leftClip = left;
        region.rightClip = right;
        drift::TimeUs startUs = 0;
        drift::TimeUs endUs = 0;
        if (transition) {
            if (!drift::transitionWindow(track, *transition, startUs, endUs))
                continue;
            region.hasTransition = true;
            const TransitionPresetEntry *def = transitionDefForId(transition->kindId);
            region.label = def ? def->meta.displayName : transition->kindId;
            region.kind = transition->kindId;
        } else if (drift::clipsPhysicallyOverlap(fromClip, toClip)) {
            startUs = toClip.timelineStart;
            endUs = fromClip.timelineEnd();
        } else {
            startUs = endUs = fromClip.timelineEnd();
        }
        if (endUs <= startUs && transition)
            continue;
        region.start = drift::usToSeconds(startUs);
        region.end = drift::usToSeconds(endUs);
        region.overlap = drift::clipsPhysicallyOverlap(fromClip, toClip);
        region.cut = region.overlap ? drift::usToSeconds((startUs + endUs) / 2)
                                    : drift::usToSeconds(fromClip.timelineEnd());
        const drift::TimeUs shorterUs = qMin(fromClip.timelineDuration, toClip.timelineDuration);
        region.maxDuration =
            drift::usToSeconds(region.overlap ? shorterUs - drift::secondsToUs(0.05) : shorterUs);
        if (transition)
            region.transitionId = transition->id;
        out.transitions.append(region);
    }
    return out;
}

QList<double> AppController::timelineOverviewBlocks() const
{
    QList<double> out;
    int lane = 0;
    for (const drift::Track &track : m_project.tracks()) {
        // An adjustment lane sits inside its parent's row, so at minimap scale a band of its own
        // would only repeat the clip it is pinned to, one row down.
        if (track.isAdjustmentLane())
            continue;
        for (const drift::Clip &clip : track.clips) {
            if (clip.timelineDuration <= 0)
                continue;
            out.append(lane);
            out.append(static_cast<int>(clip.type));
            out.append(drift::usToSeconds(clip.timelineStart));
            out.append(drift::usToSeconds(clip.timelineDuration));
        }
        ++lane;
    }
    return out;
}

int AppController::timelineOverviewLaneCount() const
{
    int lanes = 0;
    for (const drift::Track &track : m_project.tracks()) {
        if (!track.isAdjustmentLane())
            ++lanes;
    }
    return lanes;
}

TimelineClipsModel *AppController::clipsModel(int trackIndex) const
{
    if (trackIndex < 0)
        return nullptr;
    // A Repeater asks for its model as the delegate is built, which can be a turn ahead of the
    // sync that fills it; minting the slot here keeps the pointer stable either way.
    auto *self = const_cast<AppController *>(this);
    while (self->m_clipModels.size() <= trackIndex)
        self->m_clipModels.append(new TimelineClipsModel(self));
    return m_clipModels.at(trackIndex);
}

int AppController::clipCountForAsset(int assetIndex) const
{
    if (!m_assetLibrary)
        return 0;
    const QString assetId = m_assetLibrary->assetIdAt(assetIndex);
    if (assetId.isEmpty())
        return 0;

    // Inside composites too: removing media a composite still plays would orphan its clips.
    int count = 0;
    m_project.forEachTrackList([&](const QList<drift::Track> &tracks) {
        for (const drift::Track &track : tracks) {
            for (const drift::Clip &clip : track.clips) {
                if (clip.assetId == assetId)
                    ++count;
                count += drift::videoFillAssetIds(clip.textStyle.layers).count(assetId);
            }
        }
    });
    return count;
}

QHash<QString, int> AppController::clipCountsByAsset() const
{
    QHash<QString, int> counts;
    m_project.forEachTrackList([&](const QList<drift::Track> &tracks) {
        for (const drift::Track &track : tracks) {
            for (const drift::Clip &clip : track.clips) {
                if (!clip.assetId.isEmpty())
                    ++counts[clip.assetId];
                for (const QString &fillId : drift::videoFillAssetIds(clip.textStyle.layers))
                    ++counts[fillId];
            }
        }
    });
    return counts;
}

QHash<QString, int> AppController::derivedAssetCounts() const
{
    QHash<QString, int> counts;
    for (const drift::MediaAsset &asset : m_project.assets()) {
        const QString source = asset.generator.value(QStringLiteral("sourceAssetId")).toString();
        if (!source.isEmpty() && source != asset.id)
            ++counts[source];
    }
    return counts;
}

bool AppController::removeAsset(int assetIndex)
{
    // Clips keep their own copy of the source path, so an orphaned assetId
    // would still play but silently lose trim-past-the-cut, merge and
    // separate-audio. Refuse instead; the caller reports the usage count.
    if (!m_assetLibrary || clipCountForAsset(assetIndex) > 0)
        return false;

    const QString removedPath =
        m_assetLibrary->assetAt(assetIndex).path;

    const drift::Project before = m_project;
    if (!m_assetLibrary->removeAssetAt(assetIndex))
        return false;

    if (!removedPath.isEmpty())
        m_waveformBlocks.forgetSource(removedPath);
    pruneOrphanSequences();

    // Rows after the removed one shift down, so any index captured at drag
    // start now points at the wrong asset.
    setDraggingAssetIndex(-1);
    pushProjectEdit(before, tr("Media removed"));
    if (m_editRefusedByLock) {
        resyncAfterLockRefusal(tr("A locked track would be changed or deleted. Unlock it first"));
        return false;
    }
    // An undo step without finishEdit: the revision (and the change feed) moves here.
    m_mcpController->bumpEditRevision();
    settleUndoRefresh();
    return true;
}

int AppController::removeAssets(const QStringList &assetIds)
{
    if (!m_assetLibrary || assetIds.isEmpty())
        return 0;

    // Refuse the whole batch if any id is still referenced by a clip — checked up front so
    // this stays atomic (no partial removal) and holds even for a caller that bypasses the
    // QML confirmation flow's own in-use check (AssetsPanel.qml's requestRemoveAsset).
    for (const QString &id : assetIds) {
        const int index = m_assetLibrary->indexOfId(id);
        if (index >= 0 && clipCountForAsset(index) > 0)
            return 0;
    }

    const drift::Project before = m_project;
    int removed = 0;
    for (const QString &id : assetIds) {
        // Resolved fresh per id rather than upfront: removeAssetAt shifts every row after the
        // one it removes, so an index captured before the loop started would drift out from
        // under the ids that come after it.
        const int index = m_assetLibrary->indexOfId(id);
        if (index < 0)
            continue;
        const QString removedPath =
            m_assetLibrary->assetAt(index).path;
        if (m_assetLibrary->removeAssetAt(index)) {
            ++removed;
            if (!removedPath.isEmpty())
                m_waveformBlocks.forgetSource(removedPath);
        }
    }
    if (removed == 0)
        return 0;
    pruneOrphanSequences();

    setDraggingAssetIndex(-1);
    pushProjectEdit(before, removed == 1 ? tr("Media removed") : tr("%n items removed", "", removed));
    if (m_editRefusedByLock) {
        resyncAfterLockRefusal(tr("A locked track would be changed or deleted. Unlock it first"));
        return 0;
    }
    // An undo step without finishEdit: the revision (and the change feed) moves here.
    m_mcpController->bumpEditRevision();
    settleUndoRefresh();
    return removed;
}

int AppController::removeAssetsAndClips(const QStringList &assetIds)
{
    if (!m_assetLibrary || assetIds.isEmpty())
        return 0;

    QSet<QString> targetAssetIds;
    for (const QString &id : assetIds) {
        if (m_assetLibrary->indexOfId(id) >= 0)
            targetAssetIds.insert(id);
    }

    if (targetAssetIds.isEmpty())
        return 0;

    // Snapshot before touching either the timeline or the asset library. AssetLibrary
    // mirrors the project's asset collection, so the ProjectSnapshotCommand restores
    // the complete operation in one undo step.
    const drift::Project before = m_project.detachedCopy();

    QSet<QString> removedClipIds;
    int removedClips = 0;

    // Remove backwards so QList indices remain valid. Every timeline, composites included.
    m_project.forEachTrackList([&](QList<drift::Track> &tracks) {
        for (drift::Track &track : tracks) {
            for (int i = track.clips.size() - 1; i >= 0; --i) {
                const drift::Clip &clip = track.clips.at(i);
                if (!targetAssetIds.contains(clip.assetId))
                    continue;

                removedClipIds.insert(clip.id);
                track.clips.removeAt(i);
                ++removedClips;
            }
        }

        // A transition may reference a clip that has just disappeared. Keep the same
        // invariant enforced by deleteSelectedClip().
        if (removedClipIds.isEmpty())
            return;
        for (drift::Track &track : tracks) {
            for (int i = track.transitions.size() - 1; i >= 0; --i) {
                const drift::Transition &transition = track.transitions.at(i);
                if (removedClipIds.contains(transition.fromClipId)
                    || removedClipIds.contains(transition.toClipId)) {
                    track.transitions.removeAt(i);
                }
            }
        }
    });

    int removedAssets = 0;
    for (const QString &id : targetAssetIds) {
        const int index = m_assetLibrary->indexOfId(id);
        if (index >= 0 && m_assetLibrary->removeAssetAt(index))
            ++removedAssets;
    }

    if (removedAssets == 0) {
        // Defensive rollback. Normally impossible because all ids were resolved before
        // mutation, but do not leave timeline edits behind if the asset operation fails.
        m_project = before;
        m_assetLibrary->syncToProject();
        return 0;
    }

    pruneOrphanSequences();
    setDraggingAssetIndex(-1);
    clearSelection();

    pushProjectEdit(
        before,
        removedAssets == 1
            ? tr("Media and referenced clips removed")
            : tr("%n media items and referenced clips removed", "", removedAssets));
    if (m_editRefusedByLock) {
        resyncAfterLockRefusal(tr("A locked track would be changed or deleted. Unlock it first"));
        return 0;
    }

    finishEdit(
        removedClips == 1
            ? tr("Media and referenced clip removed")
            : tr("Media and referenced clips removed"));

    return removedAssets;
}

bool AppController::renameAsset(int assetIndex, const QString &name)
{
    if (!m_assetLibrary)
        return false;

    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return false;

    const drift::AssetView current = m_assetLibrary->assetAt(assetIndex);
    if (current.id.isEmpty() || current.name == trimmed)
        return false;

    const drift::Project before = m_project.detachedCopy();
    if (!m_assetLibrary->setAssetName(assetIndex, trimmed))
        return false;

    pushProjectEdit(before, tr("Rename media"));
    finishEdit(tr("Media renamed"));
    // Composite names also label the timeline switcher.
    emit sequenceTabsChanged();
    return true;
}

bool AppController::setAssetRotation(int assetIndex, int degrees)
{
    if (!m_assetLibrary)
        return false;

    const drift::Project before = m_project;
    if (!m_assetLibrary->setAssetRotation(assetIndex, degrees))
        return false;

    pushProjectEdit(before, tr("Media rotated"));
    // An undo step without finishEdit: the revision (and the change feed) moves here.
    m_mcpController->bumpEditRevision();
    settleUndoRefresh();
    return true;
}

void AppController::writeClipSourceFrame(int t, int c, const QRectF &frame, double turn)
{
    auto &clip = m_project.tracks()[t].clips[c];
    clip.sourceFrame = frame;
    clip.sourceFrameAngle = turn;
    refreshClipFrame(m_project, clip);
}

bool AppController::setClipSourceFrame(const QString &clipId, double x, double y, double w, double h,
                                       double angle)
{
    const QRectF frame = drift::normalizedSourceFrame(x, y, w, h);
    for (int t = 0; t < m_project.tracks().size(); ++t) {
        for (int c = 0; c < m_project.tracks().at(t).clips.size(); ++c) {
            const auto &old = m_project.tracks().at(t).clips.at(c);
            if (old.id != clipId
                || (old.type != drift::ClipType::Video && old.type != drift::ClipType::Image))
                continue;
            const double turn = std::isnan(angle) ? old.sourceFrameAngle : drift::normalizedSourceAngle(angle);
            if (old.sourceFrame == frame && old.sourceFrameAngle == turn)
                return true;
            const drift::Project before = m_project.detachedCopy();
            writeClipSourceFrame(t, c, frame, turn);
            pushProjectEdit(before, tr("Crop clip"));
            finishEdit(tr("Crop saved"));
            return true;
        }
    }
    return false;
}

QRectF AppController::fitSourceFrameToStraighten(double x, double y, double w, double h, double angle,
                                                 int srcW, int srcH) const
{
    const QRectF base = drift::normalizedSourceFrame(x, y, w, h);
    return drift::fitCropInsideRotation(base, drift::normalizedSourceAngle(angle), srcW, srcH);
}

int AppController::assetIndexForClip(const drift::Clip &clip) const
{
    if (clip.assetId.isEmpty())
        return -1;
    return m_project.assetIndex(clip.assetId);
}

double AppController::playheadSeconds() const
{
    return drift::usToSeconds(m_playheadUs);
}

double AppController::durationSeconds() const
{
    if (!m_durationCacheValid) {
        m_durationSecondsCache = drift::usToSeconds(m_project.durationUs());
        m_durationCacheValid = true;
    }
    return m_durationSecondsCache;
}

MediaExtent AppController::mediaExtentSeconds() const
{
    drift::TimeUs start = std::numeric_limits<drift::TimeUs>::max();
    drift::TimeUs end = 0;
    for (const drift::Track &track : m_project.tracks()) {
        if (track.type != drift::TrackType::Video && track.type != drift::TrackType::Audio)
            continue;
        for (const drift::Clip &clip : track.clips) {
            if (clip.timelineDuration <= 0)
                continue;
            start = qMin(start, clip.timelineStart);
            end = qMax(end, clip.timelineStart + clip.timelineDuration);
        }
    }
    if (end <= start)
        return {};
    return {drift::usToSeconds(start), drift::usToSeconds(end - start)};
}


ClipView AppController::selectedClipData() const
{
    if (m_selectedTrack < 0 || m_selectedClip < 0)
        return {};

    SelectedClipDataCache &cache = m_selectedClipDataCache;
    if (cache.valid && cache.tracksRevision == m_tracksRevision
        && cache.selectionRevision == m_selectionRevision && cache.track == m_selectedTrack
        && cache.clip == m_selectedClip && cache.playheadUs == m_playheadUs)
        return cache.data;
    const ClipView data = computeSelectedClipData();
    cache = {true, m_tracksRevision, m_selectionRevision, m_selectedTrack, m_selectedClip,
             m_playheadUs, data};
    return data;
}

ClipView AppController::computeSelectedClipData() const
{
    auto enrich = [this](ClipView data, int trackIndex, int clipIndex) -> ClipView {
        if (data.kind.isEmpty() || !isValidClipIndex(trackIndex, clipIndex))
            return data;
        const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
        data.caps = inspectorCaps(clip, m_project.tracks().at(trackIndex).type);
        return data;
    };

    ClipView data = enrich(clipAt(m_selectedTrack, m_selectedClip), m_selectedTrack, m_selectedClip);
    if (!data.kind.isEmpty())
        return data;

    // Primary indices can lag m_selection after structural edits; fall back.
    for (const QPair<int, int> &pair : m_selection) {
        data = enrich(clipAt(pair.first, pair.second), pair.first, pair.second);
        if (!data.kind.isEmpty())
            return data;
    }
    return {};
}

double AppController::selectedClipRotationAtPlayhead() const
{
    auto rotation = [this](int trackIndex, int clipIndex) {
        const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
        const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_playheadUs - clip.timelineStart);
        return clipTransformValue(clip.rotation, relative, 0.0);
    };
    if (isValidClipIndex(m_selectedTrack, m_selectedClip))
        return rotation(m_selectedTrack, m_selectedClip);
    for (const QPair<int, int> &pair : m_selection) {
        if (isValidClipIndex(pair.first, pair.second))
            return rotation(pair.first, pair.second);
    }
    return 0.0;
}

SpatialClipView AppController::selectedClipSpatial() const
{
    int trackIndex = m_selectedTrack;
    int clipIndex = m_selectedClip;
    if (!isValidClipIndex(trackIndex, clipIndex)) {
        trackIndex = -1;
        for (const QPair<int, int> &pair : m_selection) {
            if (isValidClipIndex(pair.first, pair.second)) {
                trackIndex = pair.first;
                clipIndex = pair.second;
                break;
            }
        }
        if (trackIndex < 0)
            return {};
    }
    const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    SpatialClipView view;
    view.available = clipCarriesAudio(clip);
    if (!view.available)
        return view;

    const drift::ClipSpatial &spatial = clip.spatial;
    const drift::TimeUs relative = qBound<drift::TimeUs>(0, m_playheadUs - clip.timelineStart, clip.timelineDuration);
    const auto keyHere = [relative](const drift::KeyframeTrack<double> &track) {
        return track.nearestKeyframe(relative, drift::kKeyframeToleranceUs) >= 0;
    };

    view.enabled = spatial.enabled;
    const drift::SphericalPosition aim = spatialAimAt(clip, relative);
    view.direction = aim.azimuthDegrees;
    view.height = aim.elevationDegrees;
    view.distance = aim.distance;
    view.width = drift::spatialValueAt(spatial, drift::kSpatialParams[3], relative);
    view.roomSend = drift::spatialValueAt(spatial, drift::kSpatialParams[4], relative);

    view.positionKeyed = spatial.x.isAnimated() || spatial.y.isAnimated() || spatial.z.isAnimated();
    view.positionKeyHere = keyHere(spatial.x) || keyHere(spatial.y) || keyHere(spatial.z);
    view.widthKeyed = spatial.width.isAnimated();
    view.widthKeyHere = keyHere(spatial.width);
    view.roomKeyed = spatial.roomSend.isAnimated();
    view.roomKeyHere = keyHere(spatial.roomSend);
    // The three axes are keyed together, so one list serves them; a hand-made file may key one
    // alone, whose keys then still show.
    for (const drift::KeyframeTrack<double> *track : {&spatial.x, &spatial.y, &spatial.z}) {
        for (const drift::KeyframePointView &point : keyframeListToPoints(*track, clip.timelineStart)) {
            const bool known = std::any_of(view.positionKeys.points.cbegin(), view.positionKeys.points.cend(),
                                           [&point](const drift::KeyframePointView &have) {
                                               return std::abs(have.seconds - point.seconds)
                                                      <= drift::usToSeconds(drift::kKeyframeToleranceUs);
                                           });
            if (!known)
                view.positionKeys.points.append(point);
        }
    }
    std::sort(view.positionKeys.points.begin(), view.positionKeys.points.end(),
              [](const drift::KeyframePointView &a, const drift::KeyframePointView &b) { return a.seconds < b.seconds; });
    view.widthKeys = keyframeTrackToView(spatial.width, clip.timelineStart);
    view.roomKeys = keyframeTrackToView(spatial.roomSend, clip.timelineStart);

    view.orbit = spatial.orbit.enabled;
    view.orbitSecondsPerTurn = spatial.orbit.secondsPerTurn;
    view.orbitClockwise = spatial.orbit.clockwise;
    return view;
}

const AppController::SelectedClipEffectsCache &AppController::selectedClipEffectsCache() const
{
    SelectedClipEffectsCache &cache = m_selectedClipEffectsCache;
    if (cache.valid && cache.tracksRevision == m_tracksRevision
        && cache.selectionRevision == m_selectionRevision && cache.track == m_selectedTrack
        && cache.clip == m_selectedClip)
        return cache;
    cache = {true, m_tracksRevision, m_selectionRevision, m_selectedTrack, m_selectedClip, {}, {}, {}};
    if (m_selectedTrack < 0 || m_selectedClip < 0)
        return cache;

    // The same clip selectedClipData reports: the primary one, or the first valid one in the
    // selection when the primary indices lag a structural edit.
    int trackIndex = m_selectedTrack;
    int clipIndex = m_selectedClip;
    if (!isValidClipIndex(trackIndex, clipIndex)) {
        trackIndex = -1;
        for (const QPair<int, int> &pair : m_selection) {
            if (isValidClipIndex(pair.first, pair.second)) {
                trackIndex = pair.first;
                clipIndex = pair.second;
                break;
            }
        }
        if (trackIndex < 0)
            return cache;
    }
    const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::Clip *videoHost = effectHostClip(trackIndex, clipIndex, drift::AdjustmentKind::VideoEffects);
    const drift::Clip *audioHost = effectHostClip(trackIndex, clipIndex, drift::AdjustmentKind::AudioEffects);
    const QList<drift::Effect> &effects = (videoHost ? *videoHost : clip).effects;
    for (int i = 0; i < effects.size(); ++i)
        cache.effects.append(effectToView(effects.at(i), i, clip.timelineStart));
    const QList<drift::Effect> &audioEffects = (audioHost ? *audioHost : clip).audioEffects;
    for (int i = 0; i < audioEffects.size(); ++i)
        cache.audioEffects.append(audioEffectToView(audioEffects.at(i), i, clip.timelineStart));
    const drift::ClipRef source = sourceClipRef(trackIndex, clipIndex);
    if (audioHost && source.trackIndex >= 0) {
        const drift::Clip &media = m_project.tracks().at(source.trackIndex).clips.at(source.clipIndex);
        cache.audioChain.hasChain = true;
        cache.audioChain.bypassed = media.audioEffectsBypassed;
        cache.audioChain.ring = media.audioEffectsRing;
        cache.audioChain.slot = audioChainSlot(*audioHost);
    }
    return cache;
}

QList<EffectView> AppController::selectedClipEffects() const
{
    return selectedClipEffectsCache().effects;
}

QList<EffectView> AppController::selectedClipAudioEffects() const
{
    return selectedClipEffectsCache().audioEffects;
}

AudioChainView AppController::selectedClipAudioChain() const
{
    return selectedClipEffectsCache().audioChain;
}

QList<ClipRefView> AppController::selection() const
{
    QList<ClipRefView> out;
    out.reserve(m_selection.size());
    for (const QPair<int, int> &pair : m_selection)
        out.append({pair.first, pair.second});
    return out;
}

QList<drift::KeymapAction> AppController::actions() const
{
    return m_keymap->actions();
}

void AppController::setPlayheadUs(drift::TimeUs us)
{
    const drift::perf::Scope perfScope("seek.gui");
    const drift::TimeUs clamped = qBound<drift::TimeUs>(0, us, qMax(m_project.durationUs(), drift::TimeUs{0}));
    if (m_playheadUs == clamped)
        return;

    m_playheadUs = clamped;
    {
        const drift::perf::Scope engineScope("seek.engine");
        m_playback.setPlayheadUs(clamped);
    }
    {
        const drift::perf::Scope emitScope("seek.emit");
        emit playheadSecondsChanged();
    }
}

void AppController::setPlayheadSeconds(double seconds)
{
    setPlayheadUs(drift::secondsToUs(seconds));
}

void AppController::setPlaying(bool playing)
{
    if (m_playing == playing)
        return;

    // Sliders and preview handles lock while playing; land the drag in progress while the
    // commit's seek is still legal.
    if (playing && m_previewDragActive)
        commitPreviewDrag();

    if (playing)
        endScrub();
    if (playing) {
        m_playing = true;
        const drift::TimeUs durationUs = m_project.durationUs();
        if (m_playback.hasPreviewRange()) {
            if (m_playheadUs >= m_playback.previewRangeEndUs() || m_playheadUs < m_playback.previewRangeStartUs())
                setPlayheadUs(m_playback.previewRangeStartUs());
        } else if (m_loopWorkAreaEnabled && m_project.hasWorkArea()) {
            const drift::TimeUs loopIn = m_project.workAreaInUs();
            const drift::TimeUs loopOut = m_project.workAreaOutUs();
            if (m_playheadUs >= loopOut || m_playheadUs < loopIn)
                setPlayheadUs(loopIn);
        } else if (!m_playback.isVoiceoverRecording() && m_playheadUs >= durationUs && durationUs > 0) {
            setPlayheadUs(0);
        }
        m_playback.setPlayheadUs(m_playheadUs);
        m_playback.play();
        emit playingChanged();
    } else {
        if (m_audioRecorder.isRecording()) {
            stopAudioRecording();
            return;
        }
        // m_playing is cleared by the engine's playingChanged, which also takes the exact paused
        // position. Clearing it here kept the last published frame, and resuming seeked back to it.
        m_playback.pause();
    }
}

void AppController::beginScrub()
{
    m_playback.beginScrub();
    if (m_scrubbing)
        return;
    m_scrubbing = true;
    emit scrubbingChanged();
}

void AppController::endScrub()
{
    m_playback.endScrub();
    if (!m_scrubbing)
        return;
    m_scrubbing = false;
    emit scrubbingChanged();
    // The throttle may have swallowed the last position of the gesture.
    emit inspectorPlayheadChanged();
}

void AppController::togglePlayback()
{
    setPlaying(!m_playback.isPlaying());
}

void AppController::stepFrames(int frames)
{
    if (frames == 0)
        return;

    // Stepping is a paused-only operation: leaving playback running would have the clock overwrite
    // the stepped position on its next tick.
    setPlaying(false);

    const drift::TimeUs step = drift::frameDurationUs(m_projectFile->projectFps());
    const int64_t frame = (m_playheadUs + step / 2) / step;
    const drift::TimeUs before = m_playheadUs;
    setPlayheadUs((frame + frames) * step);
    if (m_playheadUs != before)
        m_playback.scrubAudio();
}

void AppController::jumpSeconds(double seconds)
{
    setPlayheadUs(m_playheadUs + drift::secondsToUs(seconds));
}

int AppController::keyboardModifiers() const
{
    return static_cast<int>(QGuiApplication::keyboardModifiers());
}

void AppController::setSnapEnabled(bool enabled)
{
    if (m_snapEnabled == enabled)
        return;

    m_snapEnabled = enabled;
    emit snapEnabledChanged();
}

void AppController::setRippleEnabled(bool enabled)
{
    if (m_rippleEnabled == enabled)
        return;
    m_rippleEnabled = enabled;
    emit rippleEnabledChanged();
}

void AppController::setAllowClipOverlap(bool enabled)
{
    if (m_allowClipOverlap == enabled)
        return;
    m_allowClipOverlap = enabled;
    emit allowClipOverlapChanged();
}

void AppController::setMediaGridMode(bool enabled)
{
    setMediaViewMode(enabled ? QStringLiteral("grid") : QStringLiteral("list"));
}

void AppController::setMediaViewMode(const QString &mode)
{
    // An unknown mode (an older build's project, a bad MCP argument) falls back to the
    // grid rather than leaving the bin with nothing to render.
    const QString next = (mode == QLatin1String("list") || mode == QLatin1String("tree"))
                             ? mode
                             : QStringLiteral("grid");
    if (m_mediaViewMode == next)
        return;
    m_mediaViewMode = next;
    emit mediaViewModeChanged();
    emit mediaGridModeChanged();
}

void AppController::setRecordKeyframes(bool enabled)
{
    if (m_recordKeyframes == enabled)
        return;
    m_recordKeyframes = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("editor/recordKeyframes"), m_recordKeyframes);
    emit recordKeyframesChanged();
}

void AppController::setPositionLinked(bool linked)
{
    if (m_positionLinked == linked)
        return;
    m_positionLinked = linked;
    emit positionLinkedChanged();
}

void AppController::setSizeLinked(bool linked)
{
    if (m_sizeLinked == linked)
        return;
    m_sizeLinked = linked;
    emit sizeLinkedChanged();
}

double AppController::masterVolume() const
{
    return m_playback.masterVolume();
}

void AppController::setMasterVolume(double volume)
{
    m_playback.setMasterVolume(qMax(0.0, volume));
    emit masterVolumeChanged();
}

bool AppController::masterMuted() const
{
    return m_playback.masterMuted();
}

void AppController::setMasterMuted(bool muted)
{
    m_playback.setMasterMuted(muted);
    emit masterMutedChanged();
}

void AppController::toggleKeyframeGraphPropertyVisible(const QString &prop)
{
    const QString key = normalizeKeyframeProp(prop);
    if (!isKnownKeyframeProp(key))
        return;
    if (m_keyframeGraphHiddenProperties.contains(key))
        m_keyframeGraphHiddenProperties.removeAll(key);
    else
        m_keyframeGraphHiddenProperties.append(key);
    emit keyframeGraphVisibilityChanged();
}

void AppController::showKeyframeGraphProperty(const QString &prop)
{
    const QString key = normalizeKeyframeProp(prop);
    if (!m_keyframeGraphHiddenProperties.removeAll(key))
        return;
    emit keyframeGraphVisibilityChanged();
}

// Effect props are addressed by index, so removing an effect would leave a hidden flag attached to
// some other effect's parameter. Drop the removed effect's entries and renumber everything above it.
// `audio` picks the stack: "afx." props for the audio one, "fx." for the video one.
void AppController::dropKeyframeGraphPropertiesForEffect(int removedIndex, bool audio)
{
    const auto parse = audio ? parseAudioEffectProp : parseEffectProp;
    const QString format = audio ? QStringLiteral("afx.%1.%2") : QStringLiteral("fx.%1.%2");
    QStringList next;
    for (const QString &prop : std::as_const(m_keyframeGraphHiddenProperties)) {
        int effectIndex = -1;
        QString paramKey;
        if (!parse(prop, &effectIndex, &paramKey)) {
            next.append(prop);
            continue;
        }
        if (effectIndex == removedIndex)
            continue;
        next.append(effectIndex > removedIndex ? format.arg(effectIndex - 1).arg(paramKey) : prop);
    }
    if (next == m_keyframeGraphHiddenProperties)
        return;
    m_keyframeGraphHiddenProperties = next;
    emit keyframeGraphVisibilityChanged();
}

void AppController::dropKeyframeGraphEffectProperties(bool video, bool audio)
{
    QStringList next;
    for (const QString &prop : std::as_const(m_keyframeGraphHiddenProperties)) {
        int effectIndex = -1;
        QString paramKey;
        if ((video && parseEffectProp(prop, &effectIndex, &paramKey))
            || (audio && parseAudioEffectProp(prop, &effectIndex, &paramKey))) {
            continue;
        }
        next.append(prop);
    }
    if (next == m_keyframeGraphHiddenProperties)
        return;
    m_keyframeGraphHiddenProperties = next;
    emit keyframeGraphVisibilityChanged();
}

// Moving an effect between slots is the same addressing problem as remove: rewrite every
// fx.N.* entry so the hidden set still points at the same parameters after the swap.
void AppController::remapKeyframeGraphPropertiesForEffectMove(int fromIndex, int toIndex, bool audio)
{
    if (fromIndex == toIndex)
        return;
    const auto parse = audio ? parseAudioEffectProp : parseEffectProp;
    const QString format = audio ? QStringLiteral("afx.%1.%2") : QStringLiteral("fx.%1.%2");
    QStringList next;
    next.reserve(m_keyframeGraphHiddenProperties.size());
    for (const QString &prop : std::as_const(m_keyframeGraphHiddenProperties)) {
        int effectIndex = -1;
        QString paramKey;
        if (!parse(prop, &effectIndex, &paramKey)) {
            next.append(prop);
            continue;
        }
        int mapped = effectIndex;
        if (effectIndex == fromIndex) {
            mapped = toIndex;
        } else if (fromIndex < toIndex) {
            // Shifted left toward the vacated slot.
            if (effectIndex > fromIndex && effectIndex <= toIndex)
                mapped = effectIndex - 1;
        } else {
            // Shifted right toward the vacated slot.
            if (effectIndex >= toIndex && effectIndex < fromIndex)
                mapped = effectIndex + 1;
        }
        next.append(mapped == effectIndex ? prop : format.arg(mapped).arg(paramKey));
    }
    if (next == m_keyframeGraphHiddenProperties)
        return;
    m_keyframeGraphHiddenProperties = next;
    emit keyframeGraphVisibilityChanged();
}

void AppController::setSubtitleEditing(bool editing)
{
    if (m_subtitleEditing == editing)
        return;
    m_subtitleEditing = editing;
    emit subtitleEditingChanged();
}

void AppController::setSelectedSubtitleCue(int index)
{
    if (m_selectedSubtitleCue == index)
        return;
    m_selectedSubtitleCue = index;
    emit selectedSubtitleCueChanged();
}

void AppController::setDraggingAssetIndex(int index)
{
    if (m_draggingAssetIndex == index)
        return;
    m_draggingAssetIndex = index;
    emit draggingAssetIndexChanged();
}

const drift::GuideSet *AppController::findGuideSet(const QString &id) const
{
    for (const QList<drift::GuideSet> *list : {&drift::builtInGuideSets(), &m_guideLibrary, &m_projectGuideSets}) {
        for (const drift::GuideSet &set : *list) {
            if (set.id == id)
                return &set;
        }
    }
    return nullptr;
}

QList<drift::GuideSetView> AppController::guideSets() const
{
    QList<drift::GuideSetView> out;
    QSet<QString> seen;
    for (const QList<drift::GuideSet> *list : {&drift::builtInGuideSets(), &m_guideLibrary, &m_projectGuideSets}) {
        for (const drift::GuideSet &set : *list) {
            if (seen.contains(set.id))
                continue;
            seen.insert(set.id);
            drift::GuideSetView view;
            view.id = set.id;
            view.name = set.builtIn ? QCoreApplication::translate("GuideSet", set.name.toUtf8().constData()) : set.name;
            view.builtIn = set.builtIn;
            view.active = m_activeGuideSets.contains(set.id);
            view.inLibrary = list == &m_guideLibrary;
            view.items = set.items;
            out.append(view);
        }
    }
    return out;
}

QList<drift::GuideItem> AppController::guideItems() const
{
    QList<drift::GuideItem> out;
    for (const QString &id : m_activeGuideSets) {
        const drift::GuideSet *set = findGuideSet(id);
        if (!set)
            continue;
        for (const drift::GuideItem &item : set->items)
            out.append(item);
    }
    return out;
}

void AppController::setGuideSetActive(const QString &id, bool active)
{
    if (!findGuideSet(id) || m_activeGuideSets.contains(id) == active)
        return;
    if (active)
        m_activeGuideSets.append(id);
    else
        m_activeGuideSets.removeAll(id);
    if (!active && m_preview->guideEditSetId() == id)
        m_preview->setGuideEditSetId(QString());
    QSettings().setValue(QStringLiteral("preview/activeGuideSets"), m_activeGuideSets);
    m_projectFile->setDirty(true);
    emit guidesChanged();
}

drift::GuideSet *AppController::libraryGuideSet(const QString &id)
{
    for (drift::GuideSet &set : m_guideLibrary) {
        if (set.id == id)
            return &set;
    }
    return nullptr;
}

void AppController::guideLibraryEdited(const QString &id)
{
    QJsonArray sets;
    for (const drift::GuideSet &set : m_guideLibrary)
        sets.append(drift::guideSetToJson(set));
    QSettings().setValue(QStringLiteral("preview/guideSets"), QJsonDocument(sets).toJson(QJsonDocument::Compact));
    if (m_activeGuideSets.contains(id))
        m_projectFile->setDirty(true);
    emit guidesChanged();
}

static QString newGuideId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString AppController::createGuideSet(const QString &name)
{
    drift::GuideSet set;
    set.id = newGuideId();
    set.name = name.trimmed().isEmpty() ? tr("Custom guides") : name.trimmed();
    m_guideLibrary.append(set);
    m_activeGuideSets.append(set.id);
    QSettings().setValue(QStringLiteral("preview/activeGuideSets"), m_activeGuideSets);
    guideLibraryEdited(set.id);
    return set.id;
}

QString AppController::duplicateGuideSet(const QString &id)
{
    const drift::GuideSet *source = findGuideSet(id);
    if (!source)
        return {};
    drift::GuideSet copy = *source;
    copy.id = newGuideId();
    copy.name = tr("%1 copy").arg(source->builtIn ? QCoreApplication::translate("GuideSet", source->name.toUtf8().constData())
                                                  : source->name);
    copy.builtIn = false;
    m_guideLibrary.append(copy);
    // The copy takes the original's place, so duplicating to edit leaves the preview unchanged.
    const int at = m_activeGuideSets.indexOf(id);
    if (at >= 0)
        m_activeGuideSets[at] = copy.id;
    else
        m_activeGuideSets.append(copy.id);
    QSettings().setValue(QStringLiteral("preview/activeGuideSets"), m_activeGuideSets);
    guideLibraryEdited(copy.id);
    return copy.id;
}

void AppController::renameGuideSet(const QString &id, const QString &name)
{
    drift::GuideSet *set = libraryGuideSet(id);
    if (!set || name.trimmed().isEmpty() || set->name == name.trimmed())
        return;
    set->name = name.trimmed();
    guideLibraryEdited(id);
}

void AppController::deleteGuideSet(const QString &id)
{
    const auto removed = std::remove_if(m_guideLibrary.begin(), m_guideLibrary.end(),
                                        [&](const drift::GuideSet &set) { return set.id == id; });
    if (removed == m_guideLibrary.end())
        return;
    m_guideLibrary.erase(removed, m_guideLibrary.end());
    if (m_preview->guideEditSetId() == id)
        m_preview->setGuideEditSetId(QString());
    // Otherwise the project's copy would bring it straight back.
    m_projectGuideSets.removeIf([&](const drift::GuideSet &set) { return set.id == id; });
    if (m_activeGuideSets.removeAll(id) > 0) {
        QSettings().setValue(QStringLiteral("preview/activeGuideSets"), m_activeGuideSets);
        m_projectFile->setDirty(true);
    }
    guideLibraryEdited(id);
}

void AppController::saveGuideSetToLibrary(const QString &id)
{
    if (libraryGuideSet(id))
        return;
    for (int i = 0; i < m_projectGuideSets.size(); ++i) {
        if (m_projectGuideSets.at(i).id == id) {
            m_guideLibrary.append(m_projectGuideSets.takeAt(i));
            guideLibraryEdited(id);
            return;
        }
    }
}

QString AppController::addGuideItem(const QString &setId, const QString &kind)
{
    drift::GuideSet *set = libraryGuideSet(setId);
    if (!set)
        return {};
    drift::GuideItem item;
    item.id = newGuideId();
    item.kind = drift::guideKindFromString(kind);
    if (item.kind == drift::GuideKind::Rect)
        item.left = item.top = item.right = item.bottom = 0.05;
    if (item.kind == drift::GuideKind::Aspect) {
        item.aspectW = 9;
        item.aspectH = 16;
    }
    set->items.append(item);
    guideLibraryEdited(setId);
    return item.id;
}

void AppController::setGuideItemProperty(const QString &setId, const QString &itemId,
                                         const QString &key, const QVariant &value)
{
    drift::GuideSet *set = libraryGuideSet(setId);
    if (!set)
        return;
    const auto it = std::find_if(set->items.begin(), set->items.end(),
                                 [&](const drift::GuideItem &item) { return item.id == itemId; });
    if (it == set->items.end())
        return;
    const double number = value.toDouble();
    if (key == QLatin1String("pos"))
        it->pos = qBound(0.0, number, 1.0);
    else if (key == QLatin1String("left"))
        it->left = qBound(0.0, number, 0.5);
    else if (key == QLatin1String("top"))
        it->top = qBound(0.0, number, 0.5);
    else if (key == QLatin1String("right"))
        it->right = qBound(0.0, number, 0.5);
    else if (key == QLatin1String("bottom"))
        it->bottom = qBound(0.0, number, 0.5);
    else if (key == QLatin1String("aspectW") && number > 0)
        it->aspectW = number;
    else if (key == QLatin1String("aspectH") && number > 0)
        it->aspectH = number;
    else if (key == QLatin1String("opacity"))
        it->opacity = qBound(0.0, number, 1.0);
    else if (key == QLatin1String("locked"))
        it->locked = value.toBool();
    else if (key == QLatin1String("color") && QColor(value.toString()).isValid())
        it->color = QColor(value.toString()).toRgb();
    else
        return;
    // The picker hands back #AARRGGBB; opacity has its own control.
    it->color.setAlpha(255);
    guideLibraryEdited(setId);
}

void AppController::removeGuideItem(const QString &setId, const QString &itemId)
{
    drift::GuideSet *set = libraryGuideSet(setId);
    if (!set || set->items.removeIf([&](const drift::GuideItem &item) { return item.id == itemId; }) == 0)
        return;
    guideLibraryEdited(setId);
}

drift::GuideSnapTargets AppController::guideSnapTargets(double width, double height) const
{
    drift::GuideSnapTargets out;
    for (const QString &id : m_activeGuideSets) {
        const drift::GuideSet *set = findGuideSet(id);
        if (!set)
            continue;
        for (const drift::GuideItem &item : set->items) {
            switch (item.kind) {
            case drift::GuideKind::Vertical:
                out.x << item.pos * width;
                break;
            case drift::GuideKind::Horizontal:
                out.y << item.pos * height;
                break;
            case drift::GuideKind::Rect:
                out.x << item.left * width << (1 - item.right) * width;
                out.y << item.top * height << (1 - item.bottom) * height;
                break;
            case drift::GuideKind::Aspect: {
                const double ratio = item.aspectW / item.aspectH;
                const double frameW = qMin(width, height * ratio);
                const double frameH = qMin(height, width / ratio);
                out.x << (width - frameW) / 2 << (width + frameW) / 2;
                out.y << (height - frameH) / 2 << (height + frameH) / 2;
                break;
            }
            }
        }
    }
    return out;
}
