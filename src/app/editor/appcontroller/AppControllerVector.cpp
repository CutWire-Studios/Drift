#include "app/editor/appcontroller/AppControllerInternal.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "app/editor/PreferencesController.h"
#include "app/editor/ProjectFileController.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/render3d/models/ModelAsset.h"
#include "engine/render2d/pdf/PdfiumRuntime.h"
#include "engine/render3d/splats/SplatAsset.h"
#include "engine/packages/transitions/TransitionCatalog.h"
#include "engine/render3d/models/ModelClipRenderer.h"

#include "engine/render2d/pdf/PdfClipRenderer.h"
#include "core/geom/BezierPath.h"
#include "core/shapes/ShapePath.h"
#include "engine/compositor/layers/TransformLayer.h"
// Engine-internal by its own header comment, and included here only for releaseCaches(): the GPU
// caches have no other owner outside src/engine to ask. A one-line forwarder on GpuCompositor
// would restore the boundary.
#include "engine/compositor/layers/MaskApplier.h"
#include "engine/render2d/vector/VectorInspect.h"


using namespace drift::appdetail;
using drift::mcpdetail::findClipById;
using drift::mcpdetail::runBeatAnalysis;
using namespace drift::appcontroller_detail;

namespace {

// On an audio track only the sound of a transition exists, and "hold" has none.
bool transitionKindFitsTrack(drift::TrackType type, const QString &kindId)
{
    if (type != drift::TrackType::Audio)
        return true;
    const TransitionPresetEntry *def = transitionDefForId(kindId);
    return !def || def->audioCurve != QLatin1String("hold");
}

// Why `path` could not be loaded as a model clip source.
QString model3dLoadError(const QString &path)
{
    QString error;
    if (isSplatSourcePath(path)) {
        if (const auto splat = drift::model3d::loadSplatSceneCached(path); !splat)
            error = splat.error();
    } else
        error = drift::modelAssetWarning(path);
    return error.isEmpty() ? QStringLiteral("could not load model") : error;
}

// The type a slot name takes on this document: a Lottie slot the animation declares, or one of
// the reserved svg.* override keys whose element the SVG carries. Empty error on success.
QString resolveVectorSlotType(const drift::vec::InspectReport &report, drift::VectorKind kind, const QString &name,
                              drift::VectorSlotValue::Type *type)
{
    if (kind == drift::VectorKind::Svg) {
        drift::SvgOverrideKey key;
        if (!drift::parseSvgOverrideKey(name, &key)) {
            return QStringLiteral("an SVG takes svg.<fill|stroke|strokeWidth|opacity> for the whole drawing or "
                                  "svg.<elementId>.<fill|stroke|strokeWidth|opacity|visible> for one element; "
                                  "not %1").arg(name);
        }
        if (!key.elementId.isEmpty()) {
            bool found = false;
            QStringList ids;
            for (const drift::vec::VectorSvgElement &element : report.svgElements) {
                ids.append(element.id);
                found = found || element.id == key.elementId;
            }
            if (!found) {
                return ids.isEmpty() ? QStringLiteral("no element has an id; only the whole-drawing svg.* keys apply")
                                     : QStringLiteral("no element with id %1; ids: %2").arg(key.elementId, ids.join(QStringLiteral(", ")));
            }
        }
        *type = drift::svgOverrideType(key.prop);
        return {};
    }
    for (const drift::vec::VectorSlotInfo &info : report.slotInfos) {
        if (info.id == name) {
            *type = info.type;
            return {};
        }
    }
    QStringList ids;
    for (const drift::vec::VectorSlotInfo &info : report.slotInfos)
        ids.append(info.id);
    return ids.isEmpty() ? QStringLiteral("the document declares no slots")
                         : QStringLiteral("no slot named %1; declared: %2").arg(name, ids.join(QStringLiteral(", ")));
}

// Drops the keyframe tracks riding on a slot (the slot itself or one of its colour channels).
void eraseVectorSlotKeyframes(drift::VectorSource &v, const QString &name)
{
    for (auto it = v.keyframes.begin(); it != v.keyframes.end();) {
        if (it.key() == name || it.key().startsWith(name + QLatin1Char('.')))
            it = v.keyframes.erase(it);
        else
            ++it;
    }
}

constexpr qint64 kMaxInlineVectorBytes = 8 * 1024 * 1024;

// `source` is either the document text or a file path. Fills kind/source/path; the probe fills
// the rest. Empty error on success.
QString resolveVectorInput(const QString &source, const QString &kindHint, drift::VectorSource *out)
{
    const QString trimmed = source.trimmed();
    if (trimmed.isEmpty())
        return QStringLiteral("source required: the document text or a path to a .json/.svg file");
    if (trimmed.startsWith(QLatin1Char('{')) || trimmed.startsWith(QLatin1Char('<'))) {
        if (trimmed.size() > kMaxInlineVectorBytes)
            return QStringLiteral("inline document exceeds 8 MB; import it as a file instead");
        out->source = trimmed;
        out->path.clear();
    } else {
        const QFileInfo info(trimmed);
        if (!info.isFile())
            return QStringLiteral("source is neither a document nor an existing file: ") + trimmed;
        out->path = info.absoluteFilePath();
        out->source.clear();
    }
    const QString kind = kindHint.trimmed().toLower();
    if (kind == QLatin1String("svg"))
        out->kind = drift::VectorKind::Svg;
    else if (kind == QLatin1String("lottie") || kind == QLatin1String("json"))
        out->kind = drift::VectorKind::Lottie;
    else
        out->kind = drift::vec::detectVectorKind(drift::vec::vectorSourceBytes(*out));
    return {};
}

// fit / loop / offset / name applied from an options map; only present keys change.
void applyVectorOptions(drift::Clip &clip, const QVariantMap &opts)
{
    drift::VectorSource &v = clip.vector;
    if (opts.contains(QStringLiteral("fit")))
        v.fit = drift::vectorFitFromString(opts.value(QStringLiteral("fit")).toString().toLower());
    if (opts.contains(QStringLiteral("loop")))
        v.loop = drift::vectorLoopFromString(opts.value(QStringLiteral("loop")).toString().toLower());
    if (opts.contains(QStringLiteral("offset")))
        v.startOffsetUs = drift::secondsToUs(opts.value(QStringLiteral("offset")).toDouble());
    if (opts.contains(QStringLiteral("name")) && !opts.value(QStringLiteral("name")).toString().isEmpty())
        clip.name = opts.value(QStringLiteral("name")).toString();
}

// Non-keyed model options plus the light statics as plain writes (keyframed ones go through
// setClipKeyframe); the legacy pose keys write the transform. Returns the keys it did not
// understand.
QStringList applyModel3dOptions(drift::Clip &clip, const QVariantMap &opts, double projectHeight)
{
    drift::Model3dSource &m = clip.model3d;
    QStringList unknown;
    for (auto it = opts.cbegin(); it != opts.cend(); ++it) {
        const QString &key = it.key();
        if (key == QStringLiteral("animation")) {
            m.animation = qBound(0, it->toInt(), qMax(0, m.animations.size() - 1));
        } else if (key == QStringLiteral("loop")) {
            m.loop = drift::vectorLoopFromString(it->toString().toLower());
        } else if (key == QStringLiteral("offset")) {
            m.startOffsetUs = drift::secondsToUs(it->toDouble());
        } else if (key == QStringLiteral("name")) {
            if (!it->toString().isEmpty())
                clip.name = it->toString();
        } else if (isLegacyModel3dPoseKey(key)) {
            for (const auto &write :
                 legacyModel3dPoseWrites(clip, key, it->toDouble(), 0, projectHeight)) {
                if (drift::KeyframeTrack<double> *track = transformTrackForProp(clip, write.first))
                    writeKeyframeValue(*track, 0, write.second, drift::KeyWrite::Edit, false);
            }
        } else if (!drift::setModel3dLightOption(m, key, *it) && !drift::setModel3dScalar(m, key, it->toDouble())) {
            unknown.append(key);
        }
    }
    return unknown;
}

drift::Model3dInspectView inspectModel3dPath(const QString &path)
{
    drift::Model3dInspectView out;
    if (isSplatSourcePath(path)) {
        const auto loadedSplat = drift::model3d::loadSplatSceneCached(path);
        if (!loadedSplat) {
            out.error = loadedSplat.error().isEmpty() ? QStringLiteral("could not load splat") : loadedSplat.error();
            return out;
        }
        const auto &splat = *loadedSplat;
        out.ok = true;
        out.path = path;
        out.splat = true;
        out.splatCount = splat->count;
        out.lodLevel = splat->lodLevel;
        if (splat->lodLevel >= 0) {
            out.lodLevels = splat->lodLevels;
            out.totalSplatCount = splat->totalCount;
        }
        return out;
    }
    const auto asset = drift::loadModelAssetCached(path);
    if (!asset) {
        out.error = drift::modelAssetWarning(path);
        if (out.error.isEmpty())
            out.error = QStringLiteral("could not load model");
        return out;
    }
    out.ok = true;
    out.path = path;
    for (const drift::ModelAnimationInfo &info : asset->animations)
        out.animations.append({info.name, drift::usToSeconds(info.durationUs)});
    out.vertexCount = asset->vertexCount();
    out.primitiveCount = int(asset->primitives.size());
    out.materialCount = int(asset->materials.size());
    out.textureCount = int(asset->images.size());
    out.warning = asset->warning;
    return out;
}

drift::VectorInspectView vectorInspectToView(const drift::vec::InspectReport &report)
{
    drift::VectorInspectView view;
    view.ok = report.ok;
    view.error = report.error;
    view.kind = drift::vectorKindToString(report.kind);
    view.unsupported = report.unsupported;
    if (!report.ok)
        return view;
    view.version = report.version;
    view.title = report.title;
    view.fps = report.fps;
    view.durationSec = drift::usToSeconds(report.durationUs);
    view.width = report.width;
    view.height = report.height;
    for (const drift::vec::VectorLayerInfo &l : report.layers)
        view.layers.append({l.name, l.width, l.height, l.inSec, l.outSec});
    for (const drift::vec::VectorSlotInfo &slot : report.slotInfos)
        view.slotInfos.append(drift::VectorSlotView{slot.id, drift::vectorSlotTypeToString(slot.type), {}});
    for (const drift::vec::VectorNamedProperty &p : report.namedProperties)
        view.namedProperties.append({p.node, p.type});
    view.fonts = report.fonts;
    for (const drift::vec::VectorMarker &m : report.markers)
        view.markers.append({m.name, m.t0, m.t1});
    view.expressions = report.expressions;
    view.hints = report.hints;
    for (const drift::vec::VectorSvgElement &e : report.svgElements)
        view.elements.append({e.id, e.tag, e.classes, e.inDefs, e.fill, e.stroke, e.strokeWidth, e.opacity});
    return view;
}

drift::VectorInspectView vectorInspectFailure(const QString &error)
{
    drift::VectorInspectView view;
    view.error = error;
    return view;
}

drift::Model3dInspectView model3dInspectFailure(const QString &error)
{
    drift::Model3dInspectView view;
    view.error = error;
    return view;
}

// Parses an agent-supplied value against the slot's declared type. Colours take "#rrggbb",
// "#aarrggbb", a colour name or [r,g,b(,a)] in 0..1 (Lottie's own spelling); vec2 takes [x,y]
// or {x,y}.
QString parseVectorSlotValue(drift::VectorSlotValue::Type type, const QVariant &value,
                             drift::VectorSlotValue *out)
{
    switch (type) {
    case drift::VectorSlotValue::Type::Color: {
        QColor color;
        if (value.typeId() == QMetaType::QVariantList) {
            const QVariantList c = value.toList();
            if (c.size() < 3)
                return QStringLiteral("color needs [r,g,b] or [r,g,b,a] in 0..1");
            color = QColor::fromRgbF(qBound(0.0, c.at(0).toDouble(), 1.0), qBound(0.0, c.at(1).toDouble(), 1.0),
                                     qBound(0.0, c.at(2).toDouble(), 1.0),
                                     c.size() > 3 ? qBound(0.0, c.at(3).toDouble(), 1.0) : 1.0);
        } else {
            color = QColor(value.toString());
        }
        if (!color.isValid())
            return QStringLiteral("not a colour: ") + value.toString();
        *out = drift::VectorSlotValue::fromColor(color);
        return {};
    }
    case drift::VectorSlotValue::Type::Scalar: {
        bool ok = false;
        const double d = value.toDouble(&ok);
        if (!ok)
            return QStringLiteral("scalar slot needs a number");
        *out = drift::VectorSlotValue::fromScalar(d);
        return {};
    }
    case drift::VectorSlotValue::Type::Vec2: {
        if (value.typeId() == QMetaType::QVariantList && value.toList().size() >= 2) {
            const QVariantList p = value.toList();
            *out = drift::VectorSlotValue::fromVec2(QPointF(p.at(0).toDouble(), p.at(1).toDouble()));
            return {};
        }
        if (value.typeId() == QMetaType::QVariantMap) {
            const QVariantMap p = value.toMap();
            if (p.contains(QStringLiteral("x")) && p.contains(QStringLiteral("y"))) {
                *out = drift::VectorSlotValue::fromVec2(
                    QPointF(p.value(QStringLiteral("x")).toDouble(), p.value(QStringLiteral("y")).toDouble()));
                return {};
            }
        }
        return QStringLiteral("vec2 slot needs [x,y] or {x,y}");
    }
    case drift::VectorSlotValue::Type::Text:
        if (value.typeId() != QMetaType::QString)
            return QStringLiteral("text slot needs a string");
        *out = drift::VectorSlotValue::fromText(value.toString());
        return {};
    case drift::VectorSlotValue::Type::Image: {
        const QString path = value.toString();
        if (path.isEmpty() || !QFileInfo(path).isFile())
            return QStringLiteral("image slot needs the path of an existing image file");
        *out = drift::VectorSlotValue::fromImage(QFileInfo(path).absoluteFilePath());
        return {};
    }
    }
    return QStringLiteral("unknown slot type");
}

// `timelineStart` is the carrying adjustment's start: mask keys are stored relative to it, and
// the inspector reports every key time on the timeline.
// A freeform with no vertices rasterizes to an empty path, which blanks the clip with no way back
// except removing the mask. Seed the rect it would have had as a quad, so picking Freeform gives
// you something to drag instead of a hole.
void seedFreeformMask(drift::Mask &mask)
{
    if (mask.shape != drift::MaskShape::Freeform || !mask.vertices.isEmpty())
        return;
    const double left = mask.x - mask.w / 2.0;
    const double right = mask.x + mask.w / 2.0;
    const double top = mask.y - mask.h / 2.0;
    const double bottom = mask.y + mask.h / 2.0;
    mask.vertices = drift::cornerVertices({QPointF(left, top), QPointF(right, top), QPointF(right, bottom),
                                           QPointF(left, bottom)});
}

} // namespace

void AppController::setShapeStyle(int trackIndex, int clipIndex, const QList<drift::KeyValueEntry> &patch)
{
    const QVariantMap m = entriesToMap(patch);
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    if (clipIndex < 0 || clipIndex >= m_project.tracks().at(trackIndex).clips.size())
        return;
    if (m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Shape)
        return;

    // Asking for the Path kind without a path is "make editable": a kind switch alone would blank the shape.
    if (m.value(QStringLiteral("kind")).toString() == QLatin1String("path") && !m.contains(QStringLiteral("path"))
        && !m.contains(QStringLiteral("contours"))
        && m_project.tracks().at(trackIndex).clips.at(clipIndex).shapeStyle.kind != drift::ShapeKind::Path) {
        convertShapeToPath(trackIndex, clipIndex);
        QList<drift::KeyValueEntry> rest = patch;
        rest.removeIf([](const drift::KeyValueEntry &entry) { return entry.key == QLatin1String("kind"); });
        if (!rest.isEmpty())
            setShapeStyle(trackIndex, clipIndex, rest);
        return;
    }

    // Snapshot before taking any reference into m_project: Project holds an implicitly shared
    // QList, so writing through a reference obtained before the copy would mutate the snapshot too
    // and the undo step would be a no-op.
    const drift::Project before = m_project;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    drift::ShapeStyle &s = clip.shapeStyle;
    if (m.contains(QStringLiteral("kind"))) {
        // The inspector addresses shapes by catalog id, so "circle" resolves to Ellipse here.
        const QString id = m.value(QStringLiteral("kind")).toString();
        s.kind = drift::shapeKindFromString(id);
        if (const drift::ShapeCatalogEntry *entry = drift::shapeCatalogEntry(id))
            clip.name = entry->label;
    }
    applyShapeStylePatch(s, m);
    if (s.kind == drift::ShapeKind::Path && (m.contains(QStringLiteral("path")) || m.contains(QStringLiteral("contours")))) {
        const drift::TimeUs relative = qBound<drift::TimeUs>(0, m_playheadUs - clip.timelineStart, clip.timelineDuration);
        refitShapeBox(clip, QSizeF(m_project.width(), m_project.height()), relative);
    }

    // Slider drags wrap their stream of updates in beginPreviewDrag/commitPreviewDrag, which
    // already holds the "before" snapshot — pushing here too would give one undo step per frame.
    if (m_previewDragActive) {
        emitPreviewFrame();
        return;
    }

    pushProjectEdit(before, tr("Shape style changed"));
    finishEdit(tr("Shape style updated"));
}

bool AppController::vectorSupportAvailable() const
{
#ifdef DRIFT_WITH_SKIA
    return true;
#else
    return false;
#endif
}

drift::VectorInspectView AppController::inspectVector(const QString &source, const QString &kind) const
{
    drift::VectorSource probe;
    const QString error = resolveVectorInput(source, kind, &probe);
    if (!error.isEmpty())
        return vectorInspectFailure(error);
    return vectorInspectToView(drift::vec::inspectVector(drift::vec::vectorSourceBytes(probe), probe.kind));
}

drift::VectorInspectView AppController::inspectVectorClip(int trackIndex, int clipIndex) const
{
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Vector) {
        return vectorInspectFailure(QStringLiteral("not a vector clip"));
    }
    const drift::VectorSource &v = m_project.tracks().at(trackIndex).clips.at(clipIndex).vector;
    return vectorInspectToView(drift::vec::inspectVector(drift::vec::vectorSourceBytes(v), v.kind));
}

QString AppController::vectorSourceText(int trackIndex, int clipIndex) const
{
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Vector)
        return {};
    return QString::fromUtf8(
        drift::vec::vectorSourceBytes(m_project.tracks().at(trackIndex).clips.at(clipIndex).vector));
}

drift::Model3dInspectView AppController::inspectModel3d(const QString &path) const
{
    if (path.isEmpty() || !QFileInfo::exists(path))
        return model3dInspectFailure(QStringLiteral("file not found"));
    return inspectModel3dPath(path);
}

drift::Model3dClipResult AppController::inspectModel3dClip(int trackIndex, int clipIndex) const
{
    drift::Model3dClipResult out;
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Model3d) {
        out.report = model3dInspectFailure(QStringLiteral("not a 3D model clip"));
        return out;
    }
    const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    out.report = inspectModel3dPath(clip.model3d.path);
    out.model3d = model3dSourceToView(clip.model3d, clip.timelineStart);
    return out;
}

drift::PdfInspectView AppController::inspectPdf(const QString &path) const
{
    drift::PdfInspectView out;
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        out.error = QStringLiteral("file not found");
        return out;
    }
    if (!AssetLibrary::isPdfPath(path)) {
        out.error = QStringLiteral("not a .pdf file");
        return out;
    }
    drift::PdfSource source;
    source.path = QFileInfo(path).absoluteFilePath();
    drift::probePdfSource(source);
    out.ok = true;
    out.path = source.path;
    out.pageCount = source.pageCount;
    out.addonAvailable = drift::pdfium::available();
    out.addonId = QString::fromLatin1(drift::pdfium::kPdfiumKind);
    return out;
}

drift::PdfClipInspectView AppController::inspectPdfClip(int trackIndex, int clipIndex) const
{
    drift::PdfClipInspectView out;
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Pdf) {
        out.error = QStringLiteral("not a PDF clip");
        return out;
    }
    const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    out.ok = true;
    out.addonId = QString::fromLatin1(drift::pdfium::kPdfiumKind);
    out.pdf = pdfSourceToView(clip.pdf, clip.timelineStart);
    return out;
}

drift::Model3dClipResult AppController::addModel3dClip(const QString &path, int trackIndex, double atSeconds,
                                                       const QList<drift::KeyValueEntry> &entries)
{
    drift::Model3dClipResult out;
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        out.report = model3dInspectFailure(QStringLiteral("file not found"));
        return out;
    }
    if (!AssetLibrary::isModelPath(path)) {
        out.report = model3dInspectFailure(QStringLiteral("only .glb files and Gaussian splats (.sog, .ply, .zip, meta.json) are supported"));
        return out;
    }
    drift::Model3dSource model;
    model.path = QFileInfo(path).absoluteFilePath();
    probeModel3dSource(model);
    if (!model.hasAabb()) {
        out.report = model3dInspectFailure(model3dLoadError(model.path));
        return out;
    }
    const QVariantMap opts = entriesToMap(entries);

    const drift::Project before = m_project;

    drift::TimeUs duration =
        model.animationDurationUs() > 0 ? model.animationDurationUs() : drift::imageClipDurationUs();
    if (opts.value(QStringLiteral("duration")).toDouble() > 0.0)
        duration = drift::secondsToUs(opts.value(QStringLiteral("duration")).toDouble());
    duration = qMax(duration, drift::minClipDurationUs(m_project.fps()));

    const drift::TimeUs startUs = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    int target = trackIndex;
    if (target < 0 || target >= m_project.tracks().size()
        || !m_project.tracks().at(target).allowsClipType(drift::ClipType::Model3d)) {
        target = drift::ensureFreeTrackForClipType(m_project, drift::ClipType::Model3d, startUs,
                                                   duration, true);
    }
    if (target < 0) {
        out.report = model3dInspectFailure(QStringLiteral("no graphic track"));
        return out;
    }

    drift::Track &track = m_project.tracks()[target];
    const drift::TimeUs start = drift::resolveClipStart(m_project, track, -1, startUs, duration,
                                                        m_snapEnabled, m_playheadUs);

    drift::Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.type = drift::ClipType::Model3d;
    clip.sceneLighting = drift::SceneLighting::Replace;
    clip.sceneToneMap = drift::SceneToneMap::Aces;
    clip.path = model.path;
    clip.model3d = model;
    clip.name = QFileInfo(model.path).completeBaseName();
    clip.timelineStart = start;
    clip.timelineDuration = duration;
    clip.srcIn = 0;
    clip.srcOut = duration;
    QVariantMap options = opts;
    options.remove(QStringLiteral("duration"));
    placeModelClipLayout(clip, m_project.height());
    const QStringList unknown = applyModel3dOptions(clip, options, m_project.height());

    track.clips.append(clip);
    const int newClipIndex = track.clips.size() - 1;
    pushProjectEdit(before, tr("3D model added"));
    finishEdit(tr("3D model added"));
    selectClip(target, newClipIndex);

    out.report = inspectModel3dPath(clip.model3d.path);
    out.id = clip.id;
    out.track = target;
    out.index = newClipIndex;
    out.model3d = model3dSourceToView(clip.model3d, clip.timelineStart);
    out.unknownOptions = unknown;
    return out;
}

drift::ProceduralClipResult AppController::addProceduralClip(const QString &packageId, int trackIndex,
                                                             double atSeconds,
                                                             const drift::ProceduralClipOptions &opts)
{
    drift::ProceduralClipResult out;
    const drift::ProceduralPackage package = proceduralForId(packageId);
    if (!package.valid) {
        out.error = tr("unknown 3D scene package");
        return out;
    }
    for (const drift::KeyValueEntry &param : opts.params) {
        const bool known = std::any_of(package.parameters.cbegin(), package.parameters.cend(),
                                       [&](const drift::EffectParamSpec &spec) { return spec.key == param.key; });
        if (!known) {
            out.error = tr("unknown param \"%1\"").arg(param.key);
            return out;
        }
    }

    const drift::Project before = m_project;

    drift::TimeUs duration = drift::imageClipDurationUs();
    if (opts.duration > 0.0)
        duration = drift::secondsToUs(opts.duration);
    duration = qMax(duration, drift::minClipDurationUs(m_project.fps()));

    const drift::TimeUs startUs = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    int target = trackIndex;
    if (target < 0 || target >= m_project.tracks().size()
        || !m_project.tracks().at(target).allowsClipType(drift::ClipType::Procedural)) {
        target = drift::ensureFreeTrackForClipType(m_project, drift::ClipType::Procedural, startUs,
                                                   duration, true);
    }
    if (target < 0) {
        out.error = QStringLiteral("no graphic track");
        return out;
    }

    drift::Track &track = m_project.tracks()[target];
    const drift::TimeUs start = drift::resolveClipStart(m_project, track, -1, startUs, duration,
                                                        m_snapEnabled, m_playheadUs);

    drift::Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.type = drift::ClipType::Procedural;
    clip.sceneLighting = drift::SceneLighting::Add;
    clip.procedural.packageId = package.id;
    for (const drift::EffectParamSpec &spec : package.parameters)
        spec.insertDefault(clip.procedural.parameters);
    for (const drift::KeyValueEntry &param : opts.params)
        clip.procedural.parameters.insert(param.key, param.value);
    clip.procedural.seed = opts.seed;
    clip.name = opts.name;
    if (clip.name.isEmpty())
        clip.name = package.displayName.isEmpty() ? package.id : package.displayName;
    clip.timelineStart = start;
    clip.timelineDuration = duration;
    clip.srcIn = 0;
    clip.srcOut = duration;
    clearClipLayout(clip);
    clip.layer3d = true;

    track.clips.append(clip);
    const int newClipIndex = track.clips.size() - 1;
    m_projectFile->adoptUsedPackages(m_project);
    pushProjectEdit(before, tr("3D scene added"));
    finishEdit(tr("3D scene added"));
    selectClip(target, newClipIndex);

    out.ok = true;
    out.id = clip.id;
    out.track = target;
    out.index = newClipIndex;
    return out;
}

QList<drift::ProceduralPackageView> AppController::proceduralPackages() const
{
    QList<drift::ProceduralPackageView> out;
    for (const drift::ProceduralPackage &package : proceduralCatalog()) {
        if (!package.valid)
            continue;
        out.append(drift::ProceduralPackageView{package.id,
                                                package.displayName.isEmpty() ? package.id : package.displayName,
                                                package.description, package.category, package.thumbnailPath});
    }
    return out;
}

bool AppController::setProceduralPackage(int trackIndex, int clipIndex, const QString &packageId, bool keepValues,
                                         const QString &name)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::ProceduralPackage package = proceduralForId(packageId);
    if (clip.type != drift::ClipType::Procedural || !package.valid)
        return false;
    if (clip.procedural.packageId == package.id)
        return true;

    const drift::Project before = m_project;
    clip.procedural.packageId = package.id;
    if (!name.isEmpty())
        clip.name = name;
    if (!keepValues) {
        clip.procedural.parameters.clear();
        for (const drift::EffectParamSpec &spec : package.parameters)
            spec.insertDefault(clip.procedural.parameters);
    }
    for (auto it = clip.procedural.paramKeyframes.begin(); it != clip.procedural.paramKeyframes.end();) {
        QString key;
        if (parseProceduralProp(clip, QStringLiteral("proc.") + it.key(), &key))
            ++it;
        else
            it = clip.procedural.paramKeyframes.erase(it);
    }
    m_projectFile->adoptUsedPackages(m_project);
    pushProjectEdit(before, tr("Change 3D scene package"));
    finishEdit(tr("3D scene package changed"));
    return true;
}

bool AppController::setProceduralParam(int trackIndex, int clipIndex, const QString &key, double value)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (clip.type != drift::ClipType::Procedural && clip.type != drift::ClipType::Generator)
        return false;
    const QList<drift::EffectParamSpec> specs = proceduralSpecsFor(clip);
    const auto spec = std::find_if(specs.cbegin(), specs.cend(),
                                   [&](const drift::EffectParamSpec &p) { return p.key == key; });
    if (spec == specs.cend() || spec->isText() || spec->isVec2() || spec->isRegion())
        return false;
    const QVariant newValue = spec->isBoolean() ? QVariant(value > 0.5) : QVariant(value);
    const drift::TimeUs relative = clipRelativeUs(clip, m_playheadUs);
    if (m_previewDragActive) {
        // The drag's commit makes the undo step. Like writeKeyframeValue, it keys only what it moves.
        if (clip.procedural.resolvedAt(relative).parameters.value(key) == newValue)
            return true;
        if (m_project.tracks().at(trackIndex).locked) {
            setLastMessage(tr("Track is locked"), QStringLiteral("warning"));
            return false;
        }
        keyFamilyTrack(clip.procedural.paramKeyframes, key, relative, value, drift::KeyWrite::Edit, m_recordKeyframes);
        clip.procedural.parameters.insert(key, newValue);
        emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("proc.") + key});
        return true;
    }
    const drift::Project before = m_project;
    const drift::ProceduralSource was = clip.procedural;
    keyFamilyTrack(clip.procedural.paramKeyframes, key, relative, value, drift::KeyWrite::Edit, m_recordKeyframes);
    clip.procedural.parameters.insert(key, newValue);
    if (clip.procedural.parameters == was.parameters && clip.procedural.paramKeyframes == was.paramKeyframes)
        return true;
    pushProjectEdit(before, tr("Edit 3D scene"));
    finishEdit(tr("3D scene updated"));
    return true;
}

bool AppController::setProceduralVec2Param(int trackIndex, int clipIndex, const QString &key, double x,
                                           double y)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (clip.type != drift::ClipType::Procedural && clip.type != drift::ClipType::Generator)
        return false;
    const QList<drift::EffectParamSpec> specs = proceduralSpecsFor(clip);
    const auto spec = std::find_if(specs.cbegin(), specs.cend(),
                                   [&](const drift::EffectParamSpec &p) { return p.key == key; });
    if (spec == specs.cend() || !spec->isVec2())
        return false;

    const drift::Project before = m_project;
    clip.procedural.parameters.insert(key + QLatin1String(".x"), std::clamp(x, spec->min, spec->max));
    clip.procedural.parameters.insert(key + QLatin1String(".y"), std::clamp(y, spec->min, spec->max));
    pushProjectEdit(before, tr("Edit 3D scene"));
    finishEdit(tr("3D scene updated"));
    return true;
}

namespace {

// A package colour param stores #rrggbbaa, the same as an effect's. The eight-digit form is always
// read that way and never as Qt's #aarrggbb, whether or not the param carries alpha — reading it
// both ways is how one value used to give two results on a single clip. A six-digit pick keeps the
// opacity already stored. Empty when the value is not a colour at all.
QString normalizedPackageColor(const drift::EffectParamSpec &spec, const QString &value,
                               const QString &current)
{
    if (value.size() == 9 && value.startsWith(QLatin1Char('#'))) {
        const QColor rgb(value.left(7));
        bool alphaOk = false;
        value.right(2).toInt(&alphaOk, 16);
        if (!rgb.isValid() || !alphaOk)
            return {};
        // A param with no alpha cannot keep the eighth and ninth digits; the colour is still read
        // from the same end, so it does not silently become a different hue.
        return spec.alpha ? rgb.name(QColor::HexRgb) + value.right(2).toLower()
                          : rgb.name(QColor::HexRgb);
    }
    const QColor color(value);
    if (!color.isValid())
        return {};
    QString stored = color.name(QColor::HexRgb);
    if (spec.alpha)
        stored += current.size() == 9 ? current.right(2) : QStringLiteral("ff");
    return stored;
}

} // namespace

bool AppController::setProceduralColorParam(int trackIndex, int clipIndex, const QString &key,
                                            const QString &value)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (clip.type != drift::ClipType::Procedural && clip.type != drift::ClipType::Generator)
        return false;
    const QList<drift::EffectParamSpec> specs = proceduralSpecsFor(clip);
    const auto spec = std::find_if(specs.cbegin(), specs.cend(),
                                   [&](const drift::EffectParamSpec &p) { return p.key == key; });
    if (spec == specs.cend() || !spec->isColor())
        return false;

    const QString stored =
        normalizedPackageColor(*spec, value, clip.procedural.parameters.value(key).toString());
    if (stored.isEmpty())
        return false;
    if (clip.procedural.parameters.value(key).toString() == stored)
        return true;

    const drift::Project before = m_project;
    clip.procedural.parameters.insert(key, stored);
    pushProjectEdit(before, tr("Edit 3D scene"));
    finishEdit(tr("3D scene updated"));
    return true;
}

bool AppController::setProceduralSeed(int trackIndex, int clipIndex, int seed)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (clip.type != drift::ClipType::Procedural && clip.type != drift::ClipType::Generator)
        return false;
    if (clip.procedural.seed == seed)
        return true;

    const drift::Project before = m_project;
    clip.procedural.seed = seed;
    pushProjectEdit(before, tr("Change seed"));
    finishEdit(tr("Seed changed"));
    return true;
}

drift::ProceduralDiagnosticsView AppController::proceduralDiagnostics(const QString &clipId) const
{
    drift::ProceduralDiagnosticsView out;
    drift::ProceduralClipReport report;
    if (!drift::ProceduralDiagnostics::shared().clip(clipId.toStdString(), &report))
        return out;
    const auto toList = [](const std::vector<std::string> &lines) {
        QStringList list;
        for (const std::string &line : lines)
            list << QString::fromStdString(line);
        return list;
    };
    out.known = true;
    out.packageId = QString::fromStdString(report.packageId);
    out.error = QString::fromStdString(report.error);
    if (report.scene) {
        out.errors = toList(report.scene->errors);
        out.log = toList(report.scene->log);
    }
    out.serial = report.serial;
    return out;
}

drift::Model3dClipResult AppController::setModel3dSource(int trackIndex, int clipIndex, const QString &path,
                                                         const QList<drift::KeyValueEntry> &opts)
{
    drift::Model3dClipResult out;
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Model3d) {
        out.report = model3dInspectFailure(QStringLiteral("not a 3D model clip"));
        return out;
    }
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        out.report = model3dInspectFailure(QStringLiteral("file not found"));
        return out;
    }
    if (!AssetLibrary::isModelPath(path)) {
        out.report = model3dInspectFailure(QStringLiteral("only .glb files and Gaussian splats (.sog, .ply, .zip, meta.json) are supported"));
        return out;
    }

    // Pose, light and keyframes carry over; the animation index is clamped to the new file.
    drift::Model3dSource model = m_project.tracks().at(trackIndex).clips.at(clipIndex).model3d;
    model.path = QFileInfo(path).absoluteFilePath();
    probeModel3dSource(model);
    if (!model.hasAabb()) {
        out.report = model3dInspectFailure(model3dLoadError(model.path));
        return out;
    }

    const drift::Project before = m_project;
    drift::Clip &edited = m_project.tracks()[trackIndex].clips[clipIndex];
    edited.path = model.path;
    edited.model3d = model;
    const QStringList unknown = applyModel3dOptions(edited, entriesToMap(opts), m_project.height());
    // Re-read after the push: its redo assigns the snapshot to m_project, and TrackList's
    // deep-detaching assignment frees the clip storage `edited` points into.
    pushProjectEdit(before, tr("3D model replaced"));
    finishEdit(tr("3D model replaced"));

    const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    out.report = inspectModel3dPath(clip.model3d.path);
    out.id = clip.id;
    out.model3d = model3dSourceToView(clip.model3d, clip.timelineStart);
    out.unknownOptions = unknown;
    return out;
}

QString AppController::setModel3dOptions(int trackIndex, int clipIndex, const QList<drift::KeyValueEntry> &entries)
{
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Model3d)
        return QStringLiteral("not a 3D model clip");
    const QVariantMap opts = entriesToMap(entries);
    if (opts.isEmpty())
        return QStringLiteral("nothing to change");
    const drift::Project before = m_project;
    const QStringList unknown = applyModel3dOptions(m_project.tracks()[trackIndex].clips[clipIndex], opts,
                                                   m_project.height());
    if (unknown.size() == opts.size()) {
        m_project = before;
        return QStringLiteral("unknown option: %1").arg(unknown.join(QStringLiteral(", ")));
    }
    pushProjectEdit(before, tr("3D model options"));
    finishEdit(tr("3D model options updated"));
    if (!unknown.isEmpty())
        return QStringLiteral("unknown option: %1").arg(unknown.join(QStringLiteral(", ")));
    return {};
}

drift::VectorClipResult AppController::addVectorClip(const QString &source, int trackIndex, double atSeconds,
                                                     const QList<drift::KeyValueEntry> &entries)
{
    drift::VectorClipResult out;
    const QVariantMap opts = entriesToMap(entries);
    drift::VectorSource vector;
    QString error = resolveVectorInput(source, opts.value(QStringLiteral("kind")).toString(), &vector);
    if (error.isEmpty()) {
        if (const auto probed = drift::vec::probeVectorSource(vector); !probed)
            error = QStringLiteral("document did not parse: ") + probed.error();
    }
    if (!error.isEmpty()) {
        out.report = vectorInspectFailure(error);
        return out;
    }
    const drift::vec::InspectReport report =
        drift::vec::inspectVector(drift::vec::vectorSourceBytes(vector), vector.kind);

    const drift::Project before = m_project;

    // Plays once by default; a still gets the image default.
    drift::TimeUs duration = vector.durationUs > 0 ? vector.durationUs : drift::imageClipDurationUs();
    if (opts.value(QStringLiteral("duration")).toDouble() > 0.0)
        duration = drift::secondsToUs(opts.value(QStringLiteral("duration")).toDouble());
    duration = qMax(duration, drift::minClipDurationUs(m_project.fps()));

    const drift::TimeUs wantStart = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    int target = trackIndex;
    if (target < 0 || target >= m_project.tracks().size()
        || !m_project.tracks().at(target).allowsClipType(drift::ClipType::Vector)) {
        target = drift::ensureFreeTrackForClipType(m_project, drift::ClipType::Vector, wantStart,
                                                   duration, true);
    }
    if (target < 0) {
        out.report = vectorInspectFailure(QStringLiteral("no graphic track"));
        return out;
    }

    drift::Track &track = m_project.tracks()[target];
    const drift::TimeUs startUs = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    const drift::TimeUs start = drift::resolveClipStart(m_project, track, -1, startUs, duration,
                                                        m_snapEnabled, m_playheadUs);

    drift::Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.type = drift::ClipType::Vector;
    clip.vector = vector;
    clip.name = vector.title.isEmpty()
                    ? (vector.isInline() ? tr("Animation") : QFileInfo(vector.path).completeBaseName())
                    : vector.title;
    clip.timelineStart = start;
    clip.timelineDuration = duration;
    clip.srcIn = 0;
    clip.srcOut = duration;
    applyVectorOptions(clip, opts);
    clip.thumbnailPath = MediaThumbnail::generateVector(clip.vector);
    clip.filmstripPath = clip.thumbnailPath;
    const QVariantMap overrides = opts.value(QStringLiteral("slots")).toMap();
    QStringList slotErrors;
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it) {
        drift::VectorSlotValue::Type type;
        const QString typeError = resolveVectorSlotType(report, vector.kind, it.key(), &type);
        if (!typeError.isEmpty()) {
            slotErrors.append(QStringLiteral("%1: %2").arg(it.key(), typeError));
            continue;
        }
        drift::VectorSlotValue value;
        const QString slotError = parseVectorSlotValue(type, it.value(), &value);
        if (!slotError.isEmpty()) {
            slotErrors.append(QStringLiteral("%1: %2").arg(it.key(), slotError));
            continue;
        }
        clip.vector.slotValues.insert(it.key(), value);
    }
    fitClipLayoutToCanvas(clip, vector.width, vector.height, m_project.width(), m_project.height());

    track.clips.append(clip);
    const int newClipIndex = track.clips.size() - 1;
    pushProjectEdit(before, tr("Animation added"));
    finishEdit(tr("Animation added"));
    selectClip(target, newClipIndex);

    out.report = vectorInspectToView(report);
    out.id = clip.id;
    out.track = target;
    out.index = newClipIndex;
    out.slotErrors = slotErrors;
    return out;
}

drift::VectorClipResult AppController::setVectorSource(int trackIndex, int clipIndex, const QString &source,
                                                       const QList<drift::KeyValueEntry> &entries)
{
    drift::VectorClipResult out;
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Vector) {
        out.report = vectorInspectFailure(QStringLiteral("not a vector clip"));
        return out;
    }
    const QVariantMap opts = entriesToMap(entries);

    drift::VectorSource vector = m_project.tracks().at(trackIndex).clips.at(clipIndex).vector;
    QString error = resolveVectorInput(source, opts.value(QStringLiteral("kind")).toString(), &vector);
    if (error.isEmpty()) {
        if (const auto probed = drift::vec::probeVectorSource(vector); !probed)
            error = QStringLiteral("document did not parse: ") + probed.error();
    }
    if (!error.isEmpty()) {
        out.report = vectorInspectFailure(error);
        return out;
    }
    const drift::vec::InspectReport report =
        drift::vec::inspectVector(drift::vec::vectorSourceBytes(vector), vector.kind);

    // Overrides for slots the new document does not declare are dropped rather than carried,
    // along with the keyframes riding on them.
    QMap<QString, drift::VectorSlotValue> kept;
    for (auto it = vector.slotValues.cbegin(); it != vector.slotValues.cend(); ++it) {
        drift::VectorSlotValue::Type type;
        if (resolveVectorSlotType(report, vector.kind, it.key(), &type).isEmpty() && it->type == type)
            kept.insert(it.key(), *it);
        else
            eraseVectorSlotKeyframes(vector, it.key());
    }
    vector.slotValues = kept;
    vector.title = report.title;

    const drift::Project before = m_project;
    {
        drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
        clip.vector = vector;
        applyVectorOptions(clip, opts);
        clip.thumbnailPath = MediaThumbnail::generateVector(clip.vector);
        clip.filmstripPath = clip.thumbnailPath;
    }
    // Re-read after the push: its redo assigns the snapshot to m_project, and TrackList's
    // deep-detaching assignment frees the clip storage a reference taken before would point into.
    pushProjectEdit(before, tr("Animation replaced"));
    finishEdit(tr("Animation replaced"));

    out.report = vectorInspectToView(report);
    out.id = m_project.tracks().at(trackIndex).clips.at(clipIndex).id;
    return out;
}

QString AppController::setVectorOptions(int trackIndex, int clipIndex, const QList<drift::KeyValueEntry> &entries)
{
    const QVariantMap opts = entriesToMap(entries);
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Vector)
        return QStringLiteral("not a vector clip");
    static const QStringList kKeys = {QStringLiteral("fit"), QStringLiteral("loop"),
                                      QStringLiteral("offset"), QStringLiteral("name")};
    bool any = false;
    for (const QString &key : kKeys)
        any = any || opts.contains(key);
    if (!any)
        return QStringLiteral("nothing to change: fit, loop, offset or name required");
    const drift::Project before = m_project;
    applyVectorOptions(m_project.tracks()[trackIndex].clips[clipIndex], opts);
    pushProjectEdit(before, tr("Animation options"));
    finishEdit(tr("Animation options updated"));
    return {};
}

QString AppController::setPdfOptions(int trackIndex, int clipIndex, const QList<drift::KeyValueEntry> &entries)
{
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Pdf)
        return QStringLiteral("not a PDF clip");
    const QVariantMap opts = entriesToMap(entries);
    static const QStringList kKeys = {QStringLiteral("firstPage"), QStringLiteral("lastPage"),
                                      QStringLiteral("layout"), QStringLiteral("gridColumns"),
                                      QStringLiteral("gap")};
    bool any = false;
    for (const QString &key : kKeys)
        any = any || opts.contains(key);
    if (!any)
        return QStringLiteral("nothing to change: firstPage, lastPage, layout, gridColumns or gap required");

    const drift::Project before = m_project;
    drift::PdfSource &pdf = m_project.tracks()[trackIndex].clips[clipIndex].pdf;
    const int maxPage = pdf.pageCount > 0 ? pdf.pageCount : 9999;
    if (opts.contains(QStringLiteral("firstPage")))
        pdf.firstPage = qBound(1, opts.value(QStringLiteral("firstPage")).toInt(), maxPage);
    if (opts.contains(QStringLiteral("lastPage"))) {
        const int last = opts.value(QStringLiteral("lastPage")).toInt();
        pdf.lastPage = last <= 0 ? 0 : qMin(last, maxPage);
    }
    if (pdf.lastPage > 0 && pdf.lastPage < pdf.firstPage) {
        if (opts.contains(QStringLiteral("lastPage")))
            pdf.firstPage = pdf.lastPage;
        else
            pdf.lastPage = pdf.firstPage;
    }
    if (opts.contains(QStringLiteral("layout")))
        pdf.layout = drift::pdfLayoutFromString(opts.value(QStringLiteral("layout")).toString());
    if (opts.contains(QStringLiteral("gridColumns")))
        pdf.gridColumns = qBound(1, opts.value(QStringLiteral("gridColumns")).toInt(), 20);
    if (opts.contains(QStringLiteral("gap")))
        pdf.gap = qBound(0.0, opts.value(QStringLiteral("gap")).toDouble(), 200.0);
    pushProjectEdit(before, tr("PDF options"));
    finishEdit(tr("PDF options updated"));
    return {};
}

QString AppController::setVectorSlot(int trackIndex, int clipIndex, const QString &name,
                                     const QVariant &value)
{
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Vector)
        return QStringLiteral("not a vector clip");
    if (name.isEmpty())
        return QStringLiteral("slot name required");

    const drift::VectorSource &current = m_project.tracks().at(trackIndex).clips.at(clipIndex).vector;
    const drift::vec::InspectReport report =
        drift::vec::inspectVector(drift::vec::vectorSourceBytes(current), current.kind);
    drift::VectorSlotValue::Type type;
    const QString typeError = resolveVectorSlotType(report, current.kind, name, &type);
    if (!typeError.isEmpty())
        return typeError;

    const bool clear = !value.isValid() || value.isNull();
    drift::VectorSlotValue parsed;
    if (!clear) {
        const QString error = parseVectorSlotValue(type, value, &parsed); // NOLINT(clang-analyzer-core.CallAndMessage): resolveVectorSlotType sets type whenever it returns no error
        if (!error.isEmpty())
            return QStringLiteral("%1 (%2 slot): %3").arg(name, drift::vectorSlotTypeToString(type), error);
    }

    const drift::Project before = m_project;
    drift::VectorSource &v = m_project.tracks()[trackIndex].clips[clipIndex].vector;
    if (clear) {
        v.slotValues.remove(name);
        eraseVectorSlotKeyframes(v, name);
    } else {
        v.slotValues.insert(name, parsed);
    }
    pushProjectEdit(before, tr("Animation slot"));
    finishEdit(tr("Animation slot updated"));
    return {};
}

QList<drift::VectorSlotView> AppController::vectorSlots(int trackIndex, int clipIndex) const
{
    if (!isValidClipIndex(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).type != drift::ClipType::Vector)
        return {};
    const drift::VectorSource &v = m_project.tracks().at(trackIndex).clips.at(clipIndex).vector;
    const drift::vec::InspectReport report =
        drift::vec::inspectVector(drift::vec::vectorSourceBytes(v), v.kind);
    QList<drift::VectorSlotView> out;
    const auto row = [&](const QString &id, drift::VectorSlotValue::Type type) {
        drift::VectorSlotView entry{id, drift::vectorSlotTypeToString(type), {}};
        auto it = v.slotValues.constFind(id);
        if (it != v.slotValues.constEnd())
            entry.value = vectorSlotValueToVariant(*it);
        out.append(entry);
    };
    if (v.kind == drift::VectorKind::Svg) {
        // The whole-drawing keys always, then whichever element overrides are set.
        for (const char *prop : {"fill", "stroke", "strokeWidth", "opacity"})
            row(QStringLiteral("svg.") + QLatin1String(prop), drift::svgOverrideType(QLatin1String(prop)));
        for (auto it = v.slotValues.cbegin(); it != v.slotValues.cend(); ++it) {
            drift::SvgOverrideKey key;
            if (drift::parseSvgOverrideKey(it.key(), &key) && !key.elementId.isEmpty())
                row(it.key(), drift::svgOverrideType(key.prop));
        }
        return out;
    }
    for (const drift::vec::VectorSlotInfo &info : report.slotInfos)
        row(info.id, info.type);
    return out;
}

void AppController::setClipMask(int trackIndex, int clipIndex, const drift::MaskView &mask)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    const drift::Project before = m_project;
    writeClipMask(trackIndex, clipIndex, maskFromView(mask));
    pushProjectEdit(before, tr("Mask changed"));
    finishEdit(tr("Clip mask updated"));
}

drift::MaskView AppController::clipMaskView(int trackIndex, int clipIndex) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return {};
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return {};

    const drift::Clip &clip = track.clips.at(clipIndex);
    if (clip.type != drift::ClipType::Adjustment) {
        const QList<drift::ClipRef> pinned = drift::linkedMaskAdjustments(m_project, trackIndex, clipIndex);
        if (!pinned.isEmpty()) {
            const drift::ClipRef &first = pinned.constFirst();
            return drift::appdetail::maskToView(m_project.tracks().at(first.trackIndex).clips.at(first.clipIndex).mask);
        }
    }
    return drift::appdetail::maskToView(clip.mask);
}

// Selecting a mask adjustment and selecting the clip it masks are both ways of reaching the same
// mask, so both write here. On the adjustment the mask is the payload and is written in place; on
// a media clip it is pinned through a lane, which is the only place a media clip's mask can live.
void AppController::writeClipMask(int trackIndex, int clipIndex, const drift::Mask &mask)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    drift::Track &track = m_project.tracks()[trackIndex];
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    drift::Mask seeded = mask;
    seedFreeformMask(seeded);

    drift::Clip &clip = track.clips[clipIndex];
    // maskFromView never carries animation, so keep what is already there.
    std::optional<drift::Mask> existing;
    if (clip.type == drift::ClipType::Adjustment) {
        existing = clip.mask;
    } else {
        const QList<drift::ClipRef> pinned =
            drift::linkedMaskAdjustments(m_project, trackIndex, clipIndex);
        if (!pinned.isEmpty()) {
            const drift::ClipRef &first = pinned.constFirst();
            existing = m_project.tracks().at(first.trackIndex).clips.at(first.clipIndex).mask;
        }
    }
    // maskFromView never carries frame fixes either, and a cutout edited from the inspector must keep them.
    if (existing && seeded.mediaPatches.isEmpty() && seeded.isMedia())
        seeded.mediaPatches = existing->mediaPatches;
    if (existing && mask.keyframes.isEmpty() && mask.pathKeys.isEmpty()) {
        // An edit of one property keeps the rest of the animation; a caller that supplies a new
        // value or new geometry has replaced that property, so its old keys must not override it.
        const auto same = [](double a, double b) { return qAbs(a - b) <= 1e-9; };
        const std::pair<const char *, std::pair<double, double>> scalars[] = {
            {"x", {seeded.x, existing->x}}, {"y", {seeded.y, existing->y}},
            {"w", {seeded.w, existing->w}}, {"h", {seeded.h, existing->h}},
            {"rotation", {seeded.rotation, existing->rotation}},
            {"feather", {seeded.feather, existing->feather}},
            {"roundness", {seeded.roundness, existing->roundness}}};
        seeded.keyframes = existing->keyframes;
        for (const auto &[key, values] : scalars) {
            if (!same(values.first, values.second))
                seeded.keyframes.remove(QString::fromLatin1(key));
        }

        bool samePoints = seeded.vertices.size() == existing->vertices.size();
        for (qsizetype i = 0; samePoints && i < seeded.vertices.size(); ++i) {
            const drift::ShapeVertex &a = seeded.vertices.at(i);
            const drift::ShapeVertex &b = existing->vertices.at(i);
            samePoints = same(a.p.x(), b.p.x()) && same(a.p.y(), b.p.y()) && same(a.in.x(), b.in.x())
                         && same(a.in.y(), b.in.y()) && same(a.out.x(), b.out.x()) && same(a.out.y(), b.out.y());
        }
        if (existing->shape == seeded.shape && samePoints)
            seeded.pathKeys = existing->pathKeys;
    }

    if (clip.type == drift::ClipType::Adjustment) {
        // The kind is deliberately left alone. The Masks tab is also offered for a video-effects
        // adjustment, where a mask scopes where the chain lands; flipping it to Mask there would
        // stop its effect stack rendering.
        clip.mask = seeded;
        return;
    }
    drift::setLinkedMask(m_project, trackIndex, clipIndex, seeded);
}

drift::Mask AppController::maskFromCatalogId(const QString &shape) const
{
    drift::Mask mask;
    mask.shape = drift::maskShapeFromString(shape);
    // maskShapeFromString falls back to None for anything it does not know, and Media needs a
    // path it cannot invent — either way the mask contributes nothing and the caller does nothing.
    if (mask.isRaster())
        mask.shape = drift::MaskShape::None;
    seedFreeformMask(mask);
    return mask;
}

void AppController::selectClipById(const QString &clipId)
{
    int foundTrack = -1;
    int foundClip = -1;
    if (!clipId.isEmpty() && findClipById(m_project, clipId, &foundTrack, &foundClip))
        selectClip(foundTrack, foundClip);
}

QList<drift::MaskCatalogEntry> AppController::maskCatalog() const
{
    // Ordered as the inspector's shape combo lists them, so the two read alike.
    const QList<QPair<QString, QString>> entries = {
        {QStringLiteral("rectangle"), tr("Rectangle")}, {QStringLiteral("ellipse"), tr("Ellipse")},
        {QStringLiteral("star"), tr("Star")},           {QStringLiteral("heart"), tr("Heart")},
        {QStringLiteral("bars"), tr("Bars")},           {QStringLiteral("split"), tr("Split")},
        {QStringLiteral("freeform"), tr("Freeform")},
    };

    QList<drift::MaskCatalogEntry> out;
    for (const auto &entry : entries) {
        drift::MaskCatalogEntry row;
        row.id = entry.first;
        row.label = entry.second;
        out.append(row);
    }
    return out;
}

QString AppController::maskShapeSvgPath(const QString &shape) const
{
    drift::Mask mask = maskFromCatalogId(shape);
    if (mask.shape == drift::MaskShape::None)
        return {};

    // Thumbnails are authored on the 0..100 grid MasksTab.qml scales from. The mask rect is
    // normalized, so widening it here is what fills the card rather than sitting at the 60% the
    // timeline default would give. Bars spans the full width by construction and is left alone.
    if (mask.shape != drift::MaskShape::Bars) {
        mask.w = 0.94;
        mask.h = 0.94;
        mask.vertices.clear();
        seedFreeformMask(mask);
    }
    QPainterPath path = drift::maskPath(mask, 100, 100);
    if (mask.shape == drift::MaskShape::Split)
    {
        QPainterPath frame;
        frame.addRect(QRectF(3, 3, 94, 94));
        path = path.intersected(frame);
    }
    return drift::painterPathToSvg(path);
}

void AppController::addMaskToClip(int trackIndex, int clipIndex, const QString &shape)
{
    const drift::Mask mask = maskFromCatalogId(shape);
    if (!mask.contributes())
        return;

    const drift::Project before = m_project;
    const drift::ClipRef added = drift::addLinkedMask(m_project, trackIndex, clipIndex, mask);
    if (added.trackIndex < 0)
        return;
    const QString addedId = m_project.tracks().at(added.trackIndex).clips.at(added.clipIndex).id;

    pushProjectEdit(before, tr("Add mask"));
    finishEdit(tr("Mask added"));
    selectClipById(addedId);
}

void AppController::addMaskLaneClip(int trackIndex, const QString &shape, double atSeconds,
                                    double durationSeconds)
{
    const drift::Mask mask = maskFromCatalogId(shape);
    if (!mask.contributes())
        return;

    const drift::TimeUs startUs =
        atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    const drift::TimeUs durationUs = durationSeconds > 0.0
                                         ? drift::secondsToUs(durationSeconds)
                                         : drift::imageClipDurationUs();

    const drift::Project before = m_project;
    const drift::ClipRef added =
        drift::addLaneMask(m_project, trackIndex, mask, startUs, durationUs);
    if (added.trackIndex < 0)
        return;
    const QString addedId = m_project.tracks().at(added.trackIndex).clips.at(added.clipIndex).id;

    pushProjectEdit(before, tr("Add mask"));
    finishEdit(tr("Mask added"));
    selectClipById(addedId);
}

void AppController::addMediaMaskToClip(int trackIndex, int clipIndex, const QUrl &url)
{
    // The compositor decodes the coverage with FFmpeg, which cannot open a content:// URI, so the
    // document is staged to a real file first on the platforms that hand one back.
    const QString path = readTargetPath(url);
    if (path.isEmpty())
        return;

    // Full-frame, for the same reason a segmentation matte is: the media's own pixels place the
    // coverage, so the parametric default rect would crop it.
    drift::Mask mask = drift::fullFrameMediaMask(path);
    mask.name = QFileInfo(path).completeBaseName();

    const drift::Project before = m_project;
    const drift::ClipRef added = drift::addLinkedMask(m_project, trackIndex, clipIndex, mask);
    if (added.trackIndex < 0)
        return;
    const QString addedId = m_project.tracks().at(added.trackIndex).clips.at(added.clipIndex).id;

    pushProjectEdit(before, tr("Add mask"));
    finishEdit(tr("Mask added"));
    selectClipById(addedId);
}

void AppController::insertMaskPoint(int trackIndex, int clipIndex, int pointIndex, double x,
                                    double y)
{
    const drift::Clip *host =
        effectHostClip(trackIndex, clipIndex, drift::AdjustmentKind::Mask);
    if (!host || host->mask.shape != drift::MaskShape::Freeform)
        return;

    drift::Mask mask = host->mask;
    const int count = mask.vertices.size();
    if (count < 2)
        return;
    // pointIndex is the slot the new vertex takes, so it splits the edge from the vertex before it.
    const int seg = (qBound(0, pointIndex, count) - 1 + count) % count;
    const drift::ShapeVertex &a = mask.vertices.at(seg);
    const drift::ShapeVertex &b = mask.vertices.at((seg + 1) % count);
    double t;
    if (a.out.isNull() && b.in.isNull()) {
        const QPointF d = b.p - a.p;
        const double len2 = QPointF::dotProduct(d, d);
        t = len2 > 0.0 ? qBound(0.0, QPointF::dotProduct(QPointF(x, y) - a.p, d) / len2, 1.0) : 0.5;
    } else {
        t = drift::geom::nearestPoint(drift::ShapeContour{{a, b}, false}, QPointF(x, y)).t;
    }

    // Each shape key gains the vertex at the same slot, split off that key's own edge at the same t,
    // so the animation keeps its shape. The count check has to run before the static split below.
    for (auto it = mask.pathKeys.begin(); it != mask.pathKeys.end(); ++it) {
        if (it.value().size() != count)
            continue;
        drift::ShapeContour key{it.value(), true};
        drift::geom::splitSegment(key, seg, t);
        it.value() = key.vertices;
    }
    drift::ShapeContour outline{mask.vertices, true};
    drift::geom::splitSegment(outline, seg, t);
    mask.vertices = outline.vertices;

    const drift::Project before = m_project;
    writeClipMask(trackIndex, clipIndex, mask);
    pushProjectEdit(before, tr("Add mask point"));
    finishEdit(tr("Mask point added"));
}

void AppController::removeMaskPoint(int trackIndex, int clipIndex, int pointIndex)
{
    const drift::Clip *host =
        effectHostClip(trackIndex, clipIndex, drift::AdjustmentKind::Mask);
    if (!host || host->mask.shape != drift::MaskShape::Freeform)
        return;
    // A polygon needs three vertices to enclose anything; removing past that would silently
    // blank the clip with no way back except deleting the mask.
    if (host->mask.vertices.size() <= 3 || pointIndex < 0 || pointIndex >= host->mask.vertices.size())
        return;

    drift::Mask mask = host->mask;
    mask.vertices.remove(pointIndex);
    // The shape keys are vertex lists of their own, so they have to lose the same slot or the
    // counts stop matching and verticesAt() falls back to holding the earlier key.
    for (auto it = mask.pathKeys.begin(); it != mask.pathKeys.end(); ++it) {
        if (pointIndex < it.value().size())
            it.value().remove(pointIndex);
    }

    const drift::Project before = m_project;
    writeClipMask(trackIndex, clipIndex, mask);
    pushProjectEdit(before, tr("Remove mask point"));
    finishEdit(tr("Mask point removed"));
}

drift::TransformParent AppController::transformParentFor(int trackIndex) const
{
    const QList<drift::TransformParent> parents =
        drift::transformParentsAt(m_project, m_playheadUs, 1.0);
    if (trackIndex < 0 || trackIndex >= parents.size())
        return {};
    return parents.at(trackIndex);
}

void AppController::addTransition(int trackIndex, int clipIndex, const QString &kind, double durationSeconds,
                                  bool linkedAudio)
{
    endTransitionPreview();
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    if (!trackAllowsTransitions(track.type))
        return;
    if (!transitionKindFitsTrack(track.type, kind)) {
        setLastMessage(tr("That transition has no sound; audio tracks take crossfade or dip"),
                       QStringLiteral("warning"));
        return;
    }

    const int partnerIndex = findTransitionPartnerIndex(track, clipIndex);
    if (partnerIndex < 0)
        return;

    const drift::Clip &fromClip = track.clips.at(clipIndex);
    const drift::Clip &toClip = track.clips.at(partnerIndex);
    const drift::TimeUs overlapUs = drift::physicalOverlapDurationUs(fromClip, toClip);
    const drift::TimeUs requestedUs = qMax<drift::TimeUs>(drift::secondsToUs(0.1), drift::secondsToUs(durationSeconds));
    const drift::TimeUs durationUs = overlapUs > 0 ? overlapUs : requestedUs;
    const QString kindId = transitionDefForId(kind) ? kind : QStringLiteral("crossfade");

    const drift::Project before = m_project;
    const QString fromId = fromClip.id;
    const QString toId = toClip.id;
    // Adds or replaces the transition between two clips on a track; returns whether it replaced.
    const auto upsert = [&](int t, const QString &a, const QString &b, const QString &kindForTrack) {
        drift::Track &target = m_project.tracks()[t];
        if (drift::Transition *existing = findTransitionBetween(target, a, b)) {
            existing->kindId = kindForTrack;
            existing->parameters.clear(); // overrides belong to the old package
            existing->durationUs = durationUs;
            return true;
        }
        drift::Transition transition;
        transition.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        transition.fromClipId = a;
        transition.toClipId = b;
        transition.kindId = kindForTrack;
        transition.durationUs = durationUs;
        target.transitions.append(transition);
        return false;
    };
    const bool replaced = upsert(trackIndex, fromId, toId, kindId);
    if (linkedAudio) {
        const LinkedAudioPair pair = linkedAudioPairFor(m_project, m_project.tracks().at(trackIndex), fromId, toId);
        if (pair.valid())
            upsert(pair.track, pair.fromId, pair.toId,
                   transitionKindFitsTrack(drift::TrackType::Audio, kindId) ? kindId : QStringLiteral("crossfade"));
    }
    pushProjectEdit(before, replaced ? tr("Replace transition") : tr("Add transition"));
    m_preferences->pushRecentTransition(kindId);
    finishEdit(replaced ? tr("Transition updated") : tr("Transition added"));
    selectTransition(trackIndex, clipIndex);
}

void AppController::removeTransition(int trackIndex, const QString &transitionId)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    const drift::Project before = m_project;
    for (int i = 0; i < track.transitions.size(); ++i) {
        if (track.transitions.at(i).id != transitionId)
            continue;

        const drift::Transition transition = track.transitions.at(i);
        if (m_selectedTransitionTrack == trackIndex && m_selectedTransitionLeftClip >= 0) {
            const QString fromId = track.clips.value(m_selectedTransitionLeftClip).id;
            if (transition.fromClipId == fromId)
                clearTransitionSelection();
        }

        track.transitions.removeAt(i);
        const LinkedAudioPair pair =
            linkedAudioPairFor(m_project, m_project.tracks().at(trackIndex), transition.fromClipId, transition.toClipId);
        if (pair.valid()) {
            drift::Track &audio = m_project.tracks()[pair.track];
            for (int k = audio.transitions.size() - 1; k >= 0; --k)
                if (audio.transitions.at(k).fromClipId == pair.fromId && audio.transitions.at(k).toClipId == pair.toId)
                    audio.transitions.removeAt(k);
        }
        pushProjectEdit(before, tr("Remove transition"));
        finishEdit(tr("Transition removed"));
        return;
    }
}

void AppController::setTransitionDuration(int trackIndex, const QString &transitionId, double durationSeconds)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;

    drift::Track &track = m_project.tracks()[trackIndex];
    const drift::Project before = m_project;
    for (drift::Transition &transition : track.transitions) {
        if (transition.id != transitionId)
            continue;

        const drift::TimeUs durationUs =
            qMax<drift::TimeUs>(drift::secondsToUs(0.1), drift::secondsToUs(durationSeconds));
        drift::Clip *fromClip = nullptr;
        drift::Clip *toClip = nullptr;
        for (drift::Clip &clip : track.clips) {
            if (clip.id == transition.fromClipId)
                fromClip = &clip;
            else if (clip.id == transition.toClipId)
                toClip = &clip;
        }

        if (fromClip && toClip && drift::clipsPhysicallyOverlap(*fromClip, *toClip)) {
            const drift::TimeUs maxOverlap =
                qMin(fromClip->timelineDuration, toClip->timelineDuration) - drift::secondsToUs(0.05);
            const drift::TimeUs clamped = qBound(drift::secondsToUs(0.1), durationUs, qMax(drift::secondsToUs(0.1), maxOverlap));
            toClip->timelineStart = fromClip->timelineEnd() - clamped;
            transition.durationUs = clamped;
        } else {
            transition.durationUs = durationUs;
        }
        if (drift::Transition *mirror = mirroredAudioTransition(m_project, trackIndex, transition))
            mirror->durationUs = transition.durationUs;

        pushProjectEdit(before, tr("Transition duration"));
        finishEdit(tr("Transition duration updated"));
        emit selectedTransitionDataChanged();
        return;
    }
}

void AppController::setTransitionKind(int trackIndex, const QString &transitionId, const QString &kind)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return;
    if (!transitionDefForId(kind))
        return;

    endTransitionPreview();
    drift::Track &track = m_project.tracks()[trackIndex];
    if (!transitionKindFitsTrack(track.type, kind))
        return;
    const drift::Project before = m_project;
    for (drift::Transition &transition : track.transitions) {
        if (transition.id == transitionId) {
            if (transition.kindId == kind)
                return;
            transition.kindId = kind;
            transition.parameters.clear(); // overrides belong to the old package
            if (drift::Transition *mirror = mirroredAudioTransition(m_project, trackIndex, transition)) {
                mirror->kindId = transitionKindFitsTrack(drift::TrackType::Audio, kind) ? kind : QStringLiteral("crossfade");
                mirror->parameters.clear();
            }
            pushProjectEdit(before, tr("Transition kind"));
            m_preferences->pushRecentTransition(kind);
            finishEdit(tr("Transition kind updated"));
            emit selectedTransitionDataChanged();
            return;
        }
    }
}
namespace {


// Transition parameters are declared floats or bools, matching the effect parameter UI.
QVariant coerceTransitionParam(const TransitionPresetEntry *def, const QString &key, double value)
{
    if (def) {
        for (const drift::EffectParamSpec &param : def->meta.parameters) {
            if (param.key == key)
                return param.isBoolean() ? QVariant(value > 0.5) : QVariant(value);
        }
    }
    return value;
}

} // namespace

void AppController::previewSetTransitionParam(int trackIndex, const QString &transitionId,
                                              const QString &key, double value)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size() || key.isEmpty())
        return;

    drift::Transition *transition = findTransition(m_project.tracks()[trackIndex], transitionId);
    if (!transition)
        return;

    beginImplicitPreviewDrag(tr("Edit transition"));

    transition->parameters.insert(
        key, coerceTransitionParam(transitionDefForId(transition->kindId), key, value));
    emitPreviewEdit(trackIndex, -1, {QStringLiteral("transition.%1.%2").arg(transitionId, key)});
}

bool AppController::setTransitionParam(int trackIndex, const QString &transitionId, const QString &key,
                                       double value)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size() || key.isEmpty())
        return false;

    drift::Track &track = m_project.tracks()[trackIndex];
    drift::Transition *transition = findTransition(track, transitionId);
    if (!transition)
        return false;

    const TransitionPresetEntry *def = transitionDefForId(transition->kindId);
    if (!def || !declaresParam(def->meta, key))
        return false;

    const QVariant coerced = coerceTransitionParam(def, key, value);
    // Already set: succeed without an edit, so a batch repeating it leaves no empty undo step.
    if (transition->parameters.value(key) == coerced)
        return true;

    const drift::Project before = m_project;
    transition->parameters.insert(key, coerced);
    pushProjectEdit(before, tr("Edit transition"));
    finishEdit(tr("Transition updated"));
    emit selectedTransitionDataChanged();
    return true;
}

TransitionView AppController::transitionBetweenClips(int trackIndex, int clipIndex) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return {};

    const drift::Track &track = m_project.tracks().at(trackIndex);
    const int partnerIndex = findTransitionPartnerIndex(track, clipIndex);
    if (partnerIndex < 0)
        return {};

    const QString fromId = track.clips.at(clipIndex).id;
    const QString toId = track.clips.at(partnerIndex).id;
    for (const drift::Transition &transition : track.transitions) {
        if (transition.fromClipId == fromId && transition.toClipId == toId)
            return transitionToView(m_project, track, transition);
    }
    return {};
}

bool AppController::hasTransitionPartner(int trackIndex, int clipIndex) const
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return false;
    const drift::Track &track = m_project.tracks().at(trackIndex);
    return trackAllowsTransitions(track.type) && findTransitionPartnerIndex(track, clipIndex) >= 0;
}

QList<TransitionKindView> AppController::transitionKindsForTrack(int trackIndex) const
{
    const QList<TransitionKindView> all = transitionKinds();
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size()
        || m_project.tracks().at(trackIndex).type != drift::TrackType::Audio)
        return all;
    QList<TransitionKindView> audible;
    for (const TransitionKindView &kind : all) {
        if (transitionKindFitsTrack(drift::TrackType::Audio, kind.kind))
            audible.append(kind);
    }
    return audible;
}

QList<TransitionKindView> AppController::transitionKinds() const
{
    const QList<TransitionPresetEntry> &catalog = transitionCatalog();

    QList<TransitionKindView> result;
    result.reserve(catalog.size());
    for (const TransitionPresetEntry &def : catalog) {
        TransitionKindView kind;
        kind.kind = def.meta.id;
        kind.label = def.meta.displayName;
        kind.audioCurve = def.audioCurve.isEmpty() ? QStringLiteral("crossfade") : def.audioCurve;
        kind.category = def.meta.category;
        kind.previewStripPath = def.previewStripPath;
        kind.previewFrames = def.previewFrames;
        kind.user = isUserPackageDir(def.gpu.packageDir, QStringLiteral("transitions"));
        kind.params = catalogParams(def.meta.parameters);
        result.append(kind);
    }
    return result;
}

QList<CatalogCategory> AppController::transitionCategories() const
{
    return categoryList(::transitionCategories());
}

TransitionView AppController::selectedTransitionData() const
{
    if (m_selectedTransitionTrack < 0 || m_selectedTransitionLeftClip < 0)
        return {};
    return transitionBetweenClips(m_selectedTransitionTrack, m_selectedTransitionLeftClip);
}

void AppController::selectTransition(int trackIndex, int leftClipIndex)
{
    if (transitionBetweenClips(trackIndex, leftClipIndex).id.isEmpty())
        return;

    m_selectedTransitionTrack = trackIndex;
    m_selectedTransitionLeftClip = leftClipIndex;
    m_selectedTrack = trackIndex;
    m_selectedClip = leftClipIndex;
    m_selection = {qMakePair(trackIndex, leftClipIndex)};
    notifySelectionChanged();
    emit selectedTransitionDataChanged();
}

QList<int> AppController::eligibleCutLefts(int trackIndex, bool selectionOnly) const
{
    QList<int> lefts;
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size())
        return lefts;
    const drift::Track &track = m_project.tracks().at(trackIndex);
    if (!trackAllowsTransitions(track.type))
        return lefts;
    for (int left = 0; left < track.clips.size(); ++left) {
        const int right = findTransitionPartnerIndex(track, left);
        if (right < 0)
            continue;
        if (selectionOnly
            && !(m_selection.contains(qMakePair(trackIndex, left))
                 && m_selection.contains(qMakePair(trackIndex, right))))
            continue;
        lefts.append(left);
    }
    return lefts;
}

int AppController::selectedCutCount(int trackIndex) const
{
    return int(eligibleCutLefts(trackIndex, true).size());
}

void AppController::applyTransitionToCuts(int trackIndex, const QString &kind, bool selectionOnly)
{
    endTransitionPreview();
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size() || !transitionDefForId(kind))
        return;
    if (!transitionKindFitsTrack(m_project.tracks().at(trackIndex).type, kind)) {
        setLastMessage(tr("That transition has no sound; audio tracks take crossfade or dip"),
                       QStringLiteral("warning"));
        return;
    }
    const QList<int> lefts = eligibleCutLefts(trackIndex, selectionOnly);
    if (lefts.isEmpty())
        return;

    const drift::Project before = m_project;
    const drift::TimeUs defaultUs =
        qMax<drift::TimeUs>(drift::secondsToUs(0.1), drift::secondsToUs(m_preferences->transitionDurationSeconds()));
    const auto upsert = [&](int t, const QString &a, const QString &b, const QString &kindForTrack,
                            drift::TimeUs durationUs) {
        drift::Track &target = m_project.tracks()[t];
        if (drift::Transition *existing = findTransitionBetween(target, a, b)) {
            if (existing->kindId == kindForTrack)
                return;
            existing->kindId = kindForTrack;
            existing->parameters.clear();
            return;
        }
        drift::Transition transition;
        transition.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        transition.fromClipId = a;
        transition.toClipId = b;
        transition.kindId = kindForTrack;
        transition.durationUs = durationUs;
        target.transitions.append(transition);
    };
    for (const int left : lefts) {
        const drift::Track &track = m_project.tracks().at(trackIndex);
        const int right = findTransitionPartnerIndex(track, left);
        if (right < 0)
            continue;
        const QString fromId = track.clips.at(left).id;
        const QString toId = track.clips.at(right).id;
        const drift::TimeUs overlapUs = drift::physicalOverlapDurationUs(track.clips.at(left), track.clips.at(right));
        const drift::TimeUs durationUs = overlapUs > 0 ? overlapUs : defaultUs;
        const LinkedAudioPair pair = linkedAudioPairFor(m_project, track, fromId, toId);
        upsert(trackIndex, fromId, toId, kind, durationUs);
        if (pair.valid())
            upsert(pair.track, pair.fromId, pair.toId,
                   transitionKindFitsTrack(drift::TrackType::Audio, kind) ? kind : QStringLiteral("crossfade"),
                   durationUs);
    }
    pushProjectEdit(before, tr("Apply transition to cuts"));
    m_preferences->pushRecentTransition(kind);
    finishEdit(tr("Transitions updated"));
}

void AppController::refreshAfterTransitionPreview()
{
    m_tracksCacheValid = false;
    m_durationCacheValid = false;
    m_playback.notifyProjectEdited();
    notifyTracksChanged();
}

void AppController::beginTransitionPreview(int trackIndex, int leftClipIndex, const QString &kind)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks().size() || !transitionDefForId(kind))
        return;
    drift::Track &track = m_project.tracks()[trackIndex];
    if (!trackAllowsTransitions(track.type) || !transitionKindFitsTrack(track.type, kind))
        return;
    const int partnerIndex = findTransitionPartnerIndex(track, leftClipIndex);
    if (partnerIndex < 0)
        return;
    const QString fromId = track.clips.at(leftClipIndex).id;
    const QString toId = track.clips.at(partnerIndex).id;

    TransitionPreviewState &state = m_transitionPreview;
    if (state.active) {
        drift::Transition *current = state.track >= 0 && state.track < m_project.tracks().size()
                                         ? findTransitionBetween(m_project.tracks()[state.track], state.fromClipId,
                                                                 state.toClipId)
                                         : nullptr;
        if (current && state.track == trackIndex && state.fromClipId == fromId && state.toClipId == toId) {
            if (current->kindId == kind)
                return;
            current->kindId = kind;
            current->parameters.clear();
            m_tracksCacheValid = false;
            m_playback.notifyProjectEdited();
            return;
        }
        endTransitionPreview();
        if (trackIndex >= m_project.tracks().size())
            return;
    }

    drift::Track &target = m_project.tracks()[trackIndex];
    const drift::Clip &fromClip = target.clips.at(leftClipIndex);
    const drift::Clip &toClip = target.clips.at(partnerIndex);
    state = {};
    state.track = trackIndex;
    state.fromClipId = fromId;
    state.toClipId = toId;
    state.playheadUs = m_playheadUs;
    if (drift::Transition *existing = findTransitionBetween(target, fromId, toId)) {
        state.existed = true;
        state.transitionId = existing->id;
        state.originalKind = existing->kindId;
        state.originalParameters = existing->parameters;
        existing->kindId = kind;
        existing->parameters.clear();
    } else {
        const drift::TimeUs overlapUs = drift::physicalOverlapDurationUs(fromClip, toClip);
        drift::Transition transition;
        transition.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        transition.fromClipId = fromId;
        transition.toClipId = toId;
        transition.kindId = kind;
        transition.durationUs =
            overlapUs > 0 ? overlapUs
                          : qMax<drift::TimeUs>(drift::secondsToUs(0.1),
                                                drift::secondsToUs(m_preferences->transitionDurationSeconds()));
        state.transitionId = transition.id;
        target.transitions.append(transition);
    }
    state.active = true;

    drift::TimeUs windowStartUs = 0;
    drift::TimeUs windowEndUs = 0;
    const drift::Transition *placed = findTransitionBetween(target, fromId, toId);
    const bool windowOk = placed && drift::transitionWindow(target, *placed, windowStartUs, windowEndUs);
    refreshAfterTransitionPreview();
    if (!windowOk) {
        endTransitionPreview();
        return;
    }

    constexpr drift::TimeUs kPad = drift::secondsToUs(0.5);
    const drift::TimeUs rangeStart = qMax<drift::TimeUs>(0, windowStartUs - kPad);
    const drift::TimeUs rangeEnd = qMin(windowEndUs + kPad, m_project.durationUs());
    if (rangeEnd > rangeStart) {
        m_playback.setPreviewRange(rangeStart, rangeEnd);
        setPlayheadUs(rangeStart);
    }
    setPlaying(true);
}

void AppController::endTransitionPreview()
{
    TransitionPreviewState &state = m_transitionPreview;
    if (!state.active)
        return;
    const TransitionPreviewState saved = state;
    state = {};

    m_playback.clearPreviewRange();
    setPlaying(false);

    if (saved.track >= 0 && saved.track < m_project.tracks().size()) {
        drift::Track &track = m_project.tracks()[saved.track];
        if (saved.existed) {
            if (drift::Transition *t = findTransition(track, saved.transitionId)) {
                t->kindId = saved.originalKind;
                t->parameters = saved.originalParameters;
            }
        } else {
            for (int i = track.transitions.size() - 1; i >= 0; --i) {
                if (track.transitions.at(i).id == saved.transitionId)
                    track.transitions.removeAt(i);
            }
        }
    }
    refreshAfterTransitionPreview();
    setPlayheadUs(saved.playheadUs);
}

void AppController::addTransitionAtPlayhead()
{
    endTransitionPreview();
    const double seconds = drift::usToSeconds(m_playheadUs);

    const auto nearestCut = [&](int trackIndex, int &leftOut) {
        const drift::Track &track = m_project.tracks().at(trackIndex);
        double bestDistance = 1e18;
        leftOut = -1;
        for (const int left : eligibleCutLefts(trackIndex, false)) {
            const int right = findTransitionPartnerIndex(track, left);
            const drift::Clip &a = track.clips.at(left);
            const drift::Clip &b = track.clips.at(right);
            const double cut = drift::clipsPhysicallyOverlap(a, b)
                                   ? drift::usToSeconds((b.timelineStart + a.timelineEnd()) / 2)
                                   : drift::usToSeconds(a.timelineEnd());
            const double distance = qAbs(cut - seconds);
            if (distance < bestDistance) {
                bestDistance = distance;
                leftOut = left;
            }
        }
        return leftOut >= 0;
    };

    int trackIndex = -1;
    int left = -1;
    if (m_selectedTrack >= 0 && m_selectedTrack < m_project.tracks().size() && nearestCut(m_selectedTrack, left))
        trackIndex = m_selectedTrack;
    for (int t = 0; trackIndex < 0 && t < m_project.tracks().size(); ++t) {
        if (m_project.tracks().at(t).type != drift::TrackType::Audio && nearestCut(t, left))
            trackIndex = t;
    }
    if (trackIndex < 0) {
        setLastMessage(tr("No cut between two clips to add a transition to"), QStringLiteral("warning"));
        return;
    }

    if (!transitionBetweenClips(trackIndex, left).id.isEmpty()) {
        selectTransition(trackIndex, left);
        return;
    }

    QStringList valid;
    for (const TransitionKindView &entry : transitionKindsForTrack(trackIndex))
        valid.append(entry.kind);
    QString kind = QStringLiteral("crossfade");
    for (const QString &recent : m_preferences->recentTransitions()) {
        if (valid.contains(recent)) {
            kind = recent;
            break;
        }
    }
    if (!valid.contains(kind) && !valid.isEmpty())
        kind = valid.first();
    addTransition(trackIndex, left, kind, m_preferences->transitionDurationSeconds());
}

void AppController::clearTransitionSelection()
{
    if (m_selectedTransitionTrack < 0 && m_selectedTransitionLeftClip < 0)
        return;

    m_selectedTransitionTrack = -1;
    m_selectedTransitionLeftClip = -1;
    emit selectedTransitionDataChanged();
}

drift::GeneratorClipResult AppController::addGeneratorClip(const QString &id, int trackIndex, double atSeconds,
                                                           const drift::GeneratorClipOptions &opts)
{
    drift::GeneratorClipResult out;
    const drift::GeneratorPreset *preset = drift::generatorPreset(id);
    const drift::GeneratorKind *kind = drift::generatorKind(preset ? preset->kindId : id);
    if (!kind) {
        out.error = tr("unknown generator \"%1\"").arg(id);
        return out;
    }

    for (const drift::KeyValueEntry &param : opts.params) {
        const bool known = std::any_of(kind->parameters.cbegin(), kind->parameters.cend(), [&](const drift::EffectParamSpec &spec) {
            return spec.key == param.key || param.key.startsWith(spec.key + QLatin1Char('.'));
        });
        if (!known) {
            out.error = tr("unknown param \"%1\"").arg(param.key);
            return out;
        }
    }

    QMap<QString, QVariant> params = drift::generatorDefaultParameters(*kind, preset ? preset->params : QMap<QString, QVariant>{});
    for (const drift::KeyValueEntry &param : opts.params) {
        // list_generators reports a point's default as [x, y], so that is the form a caller sends
        // back. The painter only reads <key>.x and <key>.y, so split it here instead of storing a
        // list nothing reads.
        const auto spec = std::find_if(kind->parameters.cbegin(), kind->parameters.cend(),
                                       [&](const drift::EffectParamSpec &p) { return p.key == param.key; });
        if (spec != kind->parameters.cend() && spec->isVec2()) {
            const QVariantList xy = param.value.toList();
            if (xy.size() != 2) {
                out.error = tr("param \"%1\" is a point: give [x, y], or %1.x and %1.y").arg(param.key);
                return out;
            }
            params.insert(param.key + QLatin1String(".x"), std::clamp(xy.at(0).toDouble(), spec->min, spec->max));
            params.insert(param.key + QLatin1String(".y"), std::clamp(xy.at(1).toDouble(), spec->min, spec->max));
            continue;
        }
        // Colours went in unchecked, so a value the painter could not read was stored as given and
        // the clip simply rendered wrong. Normalise it the way set_generator does, or refuse it.
        if (spec != kind->parameters.cend() && spec->isColor()) {
            const QString stored = normalizedPackageColor(*spec, param.value.toString(),
                                                          params.value(param.key).toString());
            if (stored.isEmpty()) {
                out.error = tr("param \"%1\" is not a colour: \"%2\"")
                                .arg(param.key, param.value.toString());
                return out;
            }
            params.insert(param.key, stored);
            continue;
        }
        params.insert(param.key, param.value);
    }

    double durationSec = opts.duration;
    if (durationSec <= 0.0)
        durationSec = preset && preset->durationSec > 0.0 ? preset->durationSec : kind->defaultDurationSec;
    if (opts.duration <= 0.0 && kind->id == QLatin1String("gen.countdown"))
        durationSec = params.value(QStringLiteral("from")).toDouble() * params.value(QStringLiteral("interval")).toDouble();

    const drift::Project before = m_project;
    const drift::TimeUs duration = qMax(drift::secondsToUs(durationSec), drift::minClipDurationUs(m_project.fps()));
    const drift::TimeUs startUs = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    int target = trackIndex;
    if (target < 0 || target >= m_project.tracks().size()
        || !m_project.tracks().at(target).allowsClipType(drift::ClipType::Generator)) {
        target = drift::ensureFreeTrackForClipType(m_project, drift::ClipType::Generator, startUs, duration, true);
    }
    if (target < 0) {
        out.error = QStringLiteral("no graphic track");
        return out;
    }

    drift::Track &track = m_project.tracks()[target];
    const drift::TimeUs start = drift::resolveClipStart(m_project, track, -1, startUs, duration, m_snapEnabled, m_playheadUs);

    drift::Clip clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.type = drift::ClipType::Generator;
    clip.procedural.packageId = kind->id;
    clip.procedural.parameters = params;
    clip.procedural.seed = opts.seeded ? opts.seed : int(qHash(clip.id) & 0x7fffffff) % 100000;
    clip.name = opts.name;
    if (clip.name.isEmpty())
        clip.name = preset ? preset->label : kind->label;
    clip.timelineStart = start;
    clip.timelineDuration = duration;
    clip.srcIn = 0;
    clip.srcOut = duration;
    clearClipLayout(clip);
    // The countdown's number is drawn with the clip's text style: big, bold and centred by default.
    clip.textStyle.pixelSize = qRound(m_project.height() * 0.45);
    clip.textStyle.fontWeight = 800;

    track.clips.append(clip);
    const int newClipIndex = track.clips.size() - 1;
    pushProjectEdit(before, tr("Generator added"));
    finishEdit(tr("Generator added"));
    selectClip(target, newClipIndex);

    out.ok = true;
    out.id = clip.id;
    out.track = target;
    out.index = newClipIndex;
    out.kind = kind->id;
    return out;
}

QList<drift::GeneratorView> AppController::generatorCatalog() const
{
    QList<drift::GeneratorView> out;
    for (const drift::GeneratorKind &kind : drift::generatorKinds())
        out.append(drift::GeneratorView{kind.id, kind.label, kind.category, kind.description, kind.id, false});
    for (const drift::GeneratorPreset &preset : drift::generatorPresets()) {
        const drift::GeneratorKind *kind = drift::generatorKind(preset.kindId);
        out.append(drift::GeneratorView{preset.id, preset.label, preset.category,
                                        kind ? kind->description : QString(), preset.kindId, true});
    }
    return out;
}

QList<drift::GeneratorCategoryView> AppController::generatorCategories() const
{
    return {drift::GeneratorCategoryView{QStringLiteral("background"), tr("Backgrounds")},
            drift::GeneratorCategoryView{QStringLiteral("pattern"), tr("Test patterns")},
            drift::GeneratorCategoryView{QStringLiteral("leader"), tr("Leaders")},
            drift::GeneratorCategoryView{QStringLiteral("particles"), tr("Particles")}};
}

bool AppController::setProceduralTextParam(int trackIndex, int clipIndex, const QString &key, const QString &value)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return false;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (clip.type != drift::ClipType::Generator)
        return false;
    const QList<drift::EffectParamSpec> specs = proceduralSpecsFor(clip);
    const auto spec = std::find_if(specs.cbegin(), specs.cend(), [&](const drift::EffectParamSpec &p) { return p.key == key; });
    if (spec == specs.cend() || !spec->isFilePath())
        return false;
    if (clip.procedural.parameters.value(key).toString() == value)
        return true;

    const drift::Project before = m_project;
    clip.procedural.parameters.insert(key, value);
    pushProjectEdit(before, tr("Edit generator"));
    finishEdit(tr("Generator updated"));
    return true;
}
