#include "ui/preview/PreviewController.h"
#include "ui/preview/Outliner3dModel.h"
#include "engine/compositor/PreviewStream.h"
#include "app/bin/AssetLibrary.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/sessions/MaskingController.h"
#include "app/mcp/McpController.h"

#include "app/editor/sessions/MaskEditSession.h"
#include "app/scenegraph/SceneGraphService.h"
#include "app/scenegraph/SceneRegistry.h"
#include "core/animation/KeyframeSimplify.h"
#include "core/base/CameraEuler.h"
#include "core/edit/TimelineOps.h"
#include "engine/render3d/editor/ClipGizmo.h"
#include "engine/render3d/editor/EditorOverlay.h"
#include "engine/render3d/scene/ClipTransform3d.h"
#include "engine/render3d/scene/SceneLights.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/render3d/procedural/ProceduralTrace.h"
#include "engine/render3d/DepthRelief.h"
#include "engine/ml/vision/depth/DepthSidecar.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/render3d/models/ModelClipTransform.h"
#include "engine/compositor/PreviewSnap.h"
#include "ui/manip/SnapService.h"
#include "engine/compositor/layers/TransformLayer.h"
#include "app/editor/AppController.h"
#include "app/editor/AppControllerDetail.h"

#include <QLineF>
#include <QPolygonF>
#include <QSettings>
#include <QVector4D>

#include <algorithm>
#include <array>
#include <cmath>

using namespace drift::appdetail;
using drift::PreviewBox;

namespace {

drift::ClipPose3d previewBoxPose(const PreviewBox &box)
{
    drift::ClipPose3d pose;
    pose.rotationX = box.rotationX;
    pose.rotationY = box.rotationY;
    pose.positionZ = box.z;
    pose.perspective = box.perspective;
    pose.hasAnchorX = box.hasAnchorX;
    pose.hasAnchorY = box.hasAnchorY;
    pose.anchorX = box.anchorX;
    pose.anchorY = box.anchorY;
    pose.anchorZ = box.anchorZ;
    return pose;
}

QTransform previewBoxParent(const PreviewBox &box)
{
    if (!box.parentActive || box.parent.size() != 9)
        return {};
    const QList<double> &m = box.parent;
    return QTransform(m.at(0), m.at(1), m.at(2), m.at(3), m.at(4), m.at(5), m.at(6), m.at(7), m.at(8));
}

QList<double> transformToDoubles(const QTransform &t)
{
    return {t.m11(), t.m12(), t.m13(), t.m21(), t.m22(), t.m23(), t.m31(), t.m32(), t.m33()};
}

// The pose fields a box carries for a clip at `relative`, in project px. hasAnchorX/Y say where the
// clip pins its anchor, which is how previewBoxPose tells a set anchor from the default centre.
void insertBoxPose(PreviewBox &box, const drift::Clip &clip, drift::TimeUs relative, double projectHeight)
{
    const drift::ClipPose3d pose = drift::clipPoseAt(clip, relative, 1.0, projectHeight);
    box.rotationX = pose.rotationX;
    box.rotationY = pose.rotationY;
    box.z = pose.positionZ;
    box.perspective = pose.perspective;
    box.hasAnchorX = pose.hasAnchorX;
    box.hasAnchorY = pose.hasAnchorY;
    box.anchorX = pose.anchorX;
    box.anchorY = pose.anchorY;
    box.anchorZ = pose.anchorZ;
}

// The box a clip's layout puts on the canvas: the unrotated scaled rect (x, y, width, height), which
// the pivot (the clip's position) turns by `rotation`, and the layout it comes from.
void insertBoxLayout(PreviewBox &box, const drift::Clip &clip, drift::TimeUs relative, const QSizeF &canvas)
{
    const drift::ClipPlacement placement = drift::clipPlacementAt(clip, relative, 1.0, canvas);
    const drift::ClipLayout layout = drift::clipLayoutAt(clip, relative, canvas);
    box.x = placement.rect.x();
    box.y = placement.rect.y();
    box.width = placement.rect.width();
    box.height = placement.rect.height();
    box.rotation = placement.rotation;
    box.positionX = layout.posX;
    box.positionY = layout.posY;
    box.scaleX = layout.scaleX;
    box.scaleY = layout.scaleY;
    box.frameW = layout.frameW;
    box.frameH = layout.frameH;
}

drift::gizmo::Pose gizmoPoseFromBox(const PreviewBox &box)
{
    drift::gizmo::Pose pose;
    pose.rect = QRectF(box.x, box.y, box.width, box.height);
    pose.rotation = box.rotation;
    pose.pose3d = previewBoxPose(box);
    pose.canvas = QSizeF(box.canvasWidth, box.canvasHeight);
    if (box.parent3d)
        pose.parentWorld = box.parentWorld;
    else
        pose.parent = previewBoxParent(box);
    return pose;
}

// A procedural clip's geometry is laid out in script space, which is the clip's rect-local space, so
// the centre of its bounds is a point there. The gizmo stands on it and turns about it; the drag
// result goes back through anchoredLike to the clip's own anchor, which the renderer keeps using.
drift::gizmo::Pose gizmoPoseOfBox(const PreviewBox &box)
{
    drift::gizmo::Pose pose = gizmoPoseFromBox(box);
    if (!box.hasBoundsCentre)
        return pose;
    return drift::gizmo::pivotedAt(pose, QVector3D(float(box.boundsCentreX), float(box.boundsCentreY),
                                                   float(box.boundsCentreZ)));
}

// The side of the rect a node's gizmo stands in the middle of. A node has no size, so a scale is read
// off how much this grew.
constexpr double kNodeRect = 100.0;

// A camera and a light have no size to scale, a point light has no direction to turn, and scene geometry
// is not stretched by the clip's. A wired input of a node is not the gizmo's to change.
bool toolApplies(const PreviewBox &box, drift::gizmo::Tool tool)
{
    using drift::gizmo::Tool;
    if (box.kind == QLatin1String("sceneNode"))
        return tool == Tool::Move ? !box.moveFixed : tool == Tool::Rotate ? !box.rotateFixed : !box.scaleFixed;
    if (box.kind == QLatin1String("light"))
        return tool == Tool::Move || (tool == Tool::Rotate && !box.rotateFixed);
    return tool != Tool::Scale || (box.kind != QLatin1String("camera") && !box.hasBoundsCentre);
}

bool isWired(const drift::scenegraph::SceneDoc &doc, const QString &node, const QString &input)
{
    return std::any_of(doc.links.cbegin(), doc.links.cend(), [&](const drift::scenegraph::SceneLink &link) {
        return link.toNode == node && link.toSocket == input;
    });
}

// `value` as a drag writes it: without the noise of the float matrices it was solved with, and exactly
// `start` when only that noise is between them, so an axis that was not moved is not edited.
double dragged(double start, double value, double step)
{
    return std::abs(value - start) < step ? start : std::round(value / step) * step;
}

drift::gizmo::DragExtras dragExtras(const drift::GizmoDragOptions &options, double scaleStep)
{
    using namespace drift::gizmo;
    DragExtras extras;
    extras.scaleStep = scaleStep;
    const QString &axis = options.axis;
    extras.lockAxis = axis == QLatin1String("x") ? 0 : axis == QLatin1String("y") ? 1 : axis == QLatin1String("z") ? 2 : -1;
    extras.lockPlane = options.plane;
    if (!options.orientation.isEmpty())
        extras.orientation = orientationFromString(options.orientation);
    if (options.hasTyped)
        extras.typed = options.typed;
    return extras;
}

drift::snap::Targets canvasSnapTargets(double width, double height, const drift::GuideSnapTargets &guides)
{
    drift::snap::Targets targets;
    targets.x = {0.0, width / 2.0, width};
    targets.y = {0.0, height / 2.0, height};
    for (double v : guides.x)
        targets.x << v;
    for (double v : guides.y)
        targets.y << v;
    return targets;
}

// Lines other clips offer, in canvas px: their edges and centres, as the overlay measured them.
void addExtraTargets(drift::snap::Targets &targets, const drift::PreviewSnapOptions &options)
{
    targets.x << options.x;
    targets.y << options.y;
}

// A member's anchor in world space (canvas px from the top-left, y down, +z away from the viewer),
// through the transform layers over it.
QVector3D groupMemberCentre(const PreviewBox &box)
{
    const QRectF rect(box.x, box.y, box.width, box.height);
    const QVector3D pivot = previewBoxPose(box).pivot(rect);
    const QPointF c = previewBoxParent(box).map(QPointF(pivot.x(), pivot.y()));
    return QVector3D(float(c.x()), float(c.y()), pivot.z());
}

// Where a box of the editor viewport that carries its own parentWorld stands in the scene.
QVector3D boxPivotInWorld(const PreviewBox &box)
{
    return box.parentWorld.map(previewBoxPose(box).pivot(QRectF(box.x, box.y, box.width, box.height)));
}

} // namespace

PreviewController::PreviewController(AppController &app, QObject *parent)
    : QObject(parent)
    , m_app(app)
{
    QSettings settings;
    m_guidesEnabled = settings.value(QStringLiteral("preview/guidesEnabled"), false).toBool();
    m_gizmoTool = settings.value(QStringLiteral("preview/gizmoTool"), m_gizmoTool).toString();
    m_gizmoOrientation =
        settings.value(QStringLiteral("preview/gizmoOrientation"), m_gizmoOrientation).toString();
    if (m_gizmoOrientation != QLatin1String("local") && m_gizmoOrientation != QLatin1String("view"))
        m_gizmoOrientation = QStringLiteral("world");
    m_navigationScheme = settings.value(QStringLiteral("preview/navigationScheme"), m_navigationScheme).toString();
    if (m_navigationScheme != QLatin1String("maya"))
        m_navigationScheme = QStringLiteral("blender");
    m_flyLook = settings.value(QStringLiteral("preview/flyLook"), m_flyLook).toString();
    if (m_flyLook != QLatin1String("steer"))
        m_flyLook = QStringLiteral("mouse");
    m_recordSmoothing = std::clamp(settings.value(QStringLiteral("preview/recordSmoothing"), m_recordSmoothing).toDouble(), 0.0, 1.0);
    m_orbitAroundSelection =
        settings.value(QStringLiteral("preview/orbitAroundSelection"), m_orbitAroundSelection).toBool();
    m_editorFov = std::clamp(settings.value(QStringLiteral("preview/editorFov"), m_editorFov).toDouble(), 10.0, 120.0);
    m_editor.view.fovY = m_editorFov;
    m_showGrid = settings.value(QStringLiteral("preview/showGrid"), m_showGrid).toBool();
    m_gridSize = std::max(0.0, settings.value(QStringLiteral("preview/gridSize"), m_gridSize).toDouble());
    m_translateSnap = std::max(0.0, settings.value(QStringLiteral("preview/translateSnap"), m_translateSnap).toDouble());
    m_rotationSnap = std::max(0.0, settings.value(QStringLiteral("preview/rotationSnap"), m_rotationSnap).toDouble());
    m_scaleSnap = std::max(0.0, settings.value(QStringLiteral("preview/scaleSnap"), m_scaleSnap).toDouble());

    // Selecting a mask clip turns the handles on, so anything that can change what is selected —
    // or move a mask out from under the playhead — has to re-ask.
    connect(&m_app, &AppController::selectionChanged, this, &PreviewController::maskEditActiveChanged);
    connect(&m_app, &AppController::tracksChanged, this, &PreviewController::maskEditActiveChanged);
    connect(this, &PreviewController::maskEditModeChanged, this, &PreviewController::maskEditActiveChanged);
    // The mask view targets the media clip behind the selection, which moves with the selection
    // and, for a mask lane, with whichever of the parent's clips is under the playhead.
    connect(&m_app, &AppController::selectionChanged, this, &PreviewController::pushMaskView);
    connect(&m_app, &AppController::tracksChanged, this, &PreviewController::pushMaskView);
    connect(&m_app, &AppController::playheadSecondsChanged, this, &PreviewController::pushMaskView);
    // The 3D view draws the selection's box and the camera's frame on it.
    connect(&m_app, &AppController::selectionChanged, this, [this] {
        ++m_editor.serial;
        pushView();
        emit sceneNodeChanged();
    });

    connect(m_app.sceneGraph(), &drift::scenegraph::SceneGraphService::sessionChanged, this,
            &PreviewController::watchSceneGraph);
    watchSceneGraph();
    connect(this, &PreviewController::gizmoChanged, this, &PreviewController::sceneNodeChanged);
    connect(&m_app, &AppController::previewDragActiveChanged, this, [this] {
        if (!m_app.previewDragActive())
            return;
        ++m_nodeDragSerial;
        m_nodeDrag = {};
    });
    // The frame says where the nodes after the selected one have it now. It comes later than the edit or
    // the seek it is for.
    connect(m_app.playback(), &PlaybackEngine::streamFrameChanged, this, [this] {
        if (!m_scene || m_scene->selection().size() != 1 || m_app.playing())
            return;
        const drift::Clip *clip = sceneGraphClip();
        drift::ProceduralClipReport report;
        if (!clip || !drift::ProceduralDiagnostics::shared().clip(clip->id.toStdString(), &report)
            || report.serial == m_nodeSceneSerial)
            return;
        m_nodeSceneSerial = report.serial;
        emit sceneNodeChanged();
    });

    connect(this, &PreviewController::canvasCropModeChanged, this, &PreviewController::updateActiveTool);
    connect(this, &PreviewController::clipCropModeChanged, this, &PreviewController::updateActiveTool);
    connect(this, &PreviewController::shapePathModeChanged, this, &PreviewController::updateActiveTool);
    connect(this, &PreviewController::guideEditSetIdChanged, this, &PreviewController::updateActiveTool);
    // Path editing is about one clip; leaving it for anything that is not a Path shape ends the session.
    const auto endStalePathEdit = [this] {
        if (m_shapePathMode == QLatin1String("edit") && !selectionIsPathShape())
            setShapePathMode(QString());
    };
    connect(&m_app, &AppController::selectionChanged, this, endStalePathEdit);
    connect(&m_app, &AppController::tracksChanged, this, endStalePathEdit);
    connect(this, &PreviewController::maskEditActiveChanged, this, &PreviewController::updateActiveTool);

    connect(&m_app, &AppController::playingChanged, this, &PreviewController::updateHandlesVisible);
    connect(&m_app, &AppController::playingChanged, this, [this] {
        if (m_app.playing() && m_recordArmed && !m_recording)
            startRecording();
        else if (!m_app.playing() && m_recording)
            finishRecording();
    });
    connect(&m_app, &AppController::playheadSecondsChanged, this, [this] {
        if (m_recording && m_app.playing())
            sampleRecording();
    });
    connect(&m_app, &AppController::scrubbingChanged, this, &PreviewController::updateHandlesVisible);
    connect(&m_app, &AppController::tracksChanged, this, &PreviewController::updateHandlesVisible);
    updateHandlesVisible();

    m_outliner = new Outliner3dModel(this);
    connect(&m_app, &AppController::tracksChanged, this, &PreviewController::refreshOutliner);
    connect(&m_app, &AppController::playheadSecondsChanged, this, &PreviewController::refreshOutliner);
    connect(&m_app, &AppController::selectionChanged, this, &PreviewController::refreshOutliner);
    connect(&m_app, &AppController::lightWarningsChanged, this, &PreviewController::refreshOutliner);
    connect(&m_app, &AppController::environmentFilesChanged, this, &PreviewController::refreshOutliner);
    refreshOutliner();
}

PreviewController::~PreviewController() = default;

void PreviewController::refreshOutliner()
{
    QList<Outliner3dModel::Entry> entries;
    const QList<drift::Track> &tracks = m_app.m_project.tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        const drift::Track &track = tracks.at(t);
        for (int c = 0; c < track.clips.size(); ++c) {
            const drift::Clip &clip = track.clips.at(c);
            if (!clip.containsTime(m_app.m_playheadUs))
                continue;
            Outliner3dModel::Entry entry;
            if (drift::isCameraClip(clip))
                entry.group = Outliner3dModel::Cameras;
            else if (drift::isLightClip(clip) || drift::isEnvironmentClip(clip))
                entry.group = Outliner3dModel::Lights;
            else if (clip.type == drift::ClipType::Model3d || clip.type == drift::ClipType::Procedural)
                entry.group = Outliner3dModel::Models;
            else if (clip.layer3d && !track.isTransformLayer())
                entry.group = Outliner3dModel::Layers;
            else
                continue;
            entry.name = clip.name;
            entry.track = t;
            entry.clip = c;
            entry.selected = t == m_app.m_selectedTrack && c == m_app.m_selectedClip;
            entry.hidden = track.hidden;
            entry.procedural = clip.type == drift::ClipType::Procedural;
            if (entry.group == Outliner3dModel::Lights)
                entry.warning = m_app.lightWarnings(t, c).join(QLatin1Char('\n'));
            entries.append(entry);
        }
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [](const Outliner3dModel::Entry &a, const Outliner3dModel::Entry &b) { return a.group < b.group; });
    m_outliner->setEntries(entries);
}

void PreviewController::restoreGuidesEnabled(bool enabled)
{
    if (m_guidesEnabled == enabled)
        return;
    m_guidesEnabled = enabled;
    emit guidesEnabledChanged();
}

void PreviewController::updateActiveTool()
{
    QString tool = QStringLiteral("transform");
    if (m_canvasCropMode)
        tool = QStringLiteral("crop");
    else if (m_clipCropMode)
        tool = QStringLiteral("clipCrop");
    else if (!m_shapePathMode.isEmpty())
        tool = QStringLiteral("shapePath");
    else if (!m_guideEditSetId.isEmpty())
        tool = QStringLiteral("guideEdit");
    else if (!m_maskingTool.isEmpty()) {
        if (m_maskingTool == QLatin1String("brush") || m_maskingTool == QLatin1String("lasso")
            || m_maskingTool == QLatin1String("scissors") || m_maskingTool == QLatin1String("wand"))
            tool = QStringLiteral("maskBrush");
        else if (m_maskingTool == QLatin1String("ai"))
            tool = QStringLiteral("maskAi");
        else if (m_maskingTool == QLatin1String("tracker"))
            tool = QStringLiteral("tracker");
        else
            tool = QStringLiteral("maskDraw");
    } else if (maskEditActive())
        tool = QStringLiteral("mask");
    if (tool == m_activeTool)
        return;
    m_activeTool = tool;
    emit activeToolChanged();
}

void PreviewController::updateHandlesVisible()
{
    const bool visible = !m_app.playing() && !m_app.scrubbing() && m_app.projectFile()->projectWidth() > 0;
    if (visible == m_handlesVisible)
        return;
    m_handlesVisible = visible;
    emit handlesVisibleChanged();
}

void PreviewController::setGuidesEnabled(bool enabled)
{
    if (m_guidesEnabled == enabled)
        return;
    m_guidesEnabled = enabled;
    if (!enabled)
        setGuideEditSetId(QString());
    QSettings settings;
    settings.setValue(QStringLiteral("preview/guidesEnabled"), m_guidesEnabled);
    m_app.projectFile()->setDirty(true);
    emit guidesEnabledChanged();
}

void PreviewController::setGizmoTool(const QString &tool)
{
    if (m_gizmoTool == tool
        || (tool != QLatin1String("move") && tool != QLatin1String("rotate")
            && tool != QLatin1String("scale")))
        return;
    m_gizmoTool = tool;
    QSettings().setValue(QStringLiteral("preview/gizmoTool"), m_gizmoTool);
    emit gizmoChanged();
}

void PreviewController::setGizmoOrientation(const QString &orientation)
{
    if (m_gizmoOrientation == orientation
        || (orientation != QLatin1String("world") && orientation != QLatin1String("local")
            && orientation != QLatin1String("view")))
        return;
    m_gizmoOrientation = orientation;
    QSettings().setValue(QStringLiteral("preview/gizmoOrientation"), m_gizmoOrientation);
    emit gizmoChanged();
}

void PreviewController::setOrthographic(bool ortho)
{
    if (m_editor.view.ortho == ortho)
        return;
    drift::EditorView3d view = m_editor.view;
    view.ortho = ortho;
    setView(view);
}

void PreviewController::setEditorFov(double degrees)
{
    degrees = std::clamp(degrees, 10.0, 120.0);
    if (qFuzzyCompare(m_editorFov, degrees))
        return;
    m_editorFov = degrees;
    QSettings().setValue(QStringLiteral("preview/editorFov"), m_editorFov);
    drift::EditorView3d view = m_editor.view;
    view.fovY = degrees;
    setView(view);
}

void PreviewController::setShowGrid(bool on)
{
    if (m_showGrid == on)
        return;
    m_showGrid = on;
    QSettings().setValue(QStringLiteral("preview/showGrid"), on);
    setView(m_editor.view);
}

void PreviewController::setGridSize(double px)
{
    px = std::max(0.0, px);
    if (qFuzzyCompare(m_gridSize, px))
        return;
    m_gridSize = px;
    QSettings().setValue(QStringLiteral("preview/gridSize"), px);
    setView(m_editor.view);
}

void PreviewController::setTranslateSnap(double px)
{
    px = std::max(0.0, px);
    if (qFuzzyCompare(m_translateSnap, px))
        return;
    m_translateSnap = px;
    QSettings().setValue(QStringLiteral("preview/translateSnap"), px);
    emit gizmoChanged();
}

void PreviewController::setRotationSnap(double degrees)
{
    degrees = std::max(0.0, degrees);
    if (qFuzzyCompare(m_rotationSnap, degrees))
        return;
    m_rotationSnap = degrees;
    QSettings().setValue(QStringLiteral("preview/rotationSnap"), degrees);
    emit gizmoChanged();
}

void PreviewController::setScaleSnap(double step)
{
    step = std::max(0.0, step);
    if (qFuzzyCompare(m_scaleSnap, step))
        return;
    m_scaleSnap = step;
    QSettings().setValue(QStringLiteral("preview/scaleSnap"), step);
    emit gizmoChanged();
}

void PreviewController::setNavigationScheme(const QString &scheme)
{
    if (m_navigationScheme == scheme || (scheme != QLatin1String("blender") && scheme != QLatin1String("maya")))
        return;
    m_navigationScheme = scheme;
    QSettings().setValue(QStringLiteral("preview/navigationScheme"), m_navigationScheme);
    emit navigationChanged();
}

void PreviewController::setFlyLook(const QString &look)
{
    if (m_flyLook == look || (look != QLatin1String("mouse") && look != QLatin1String("steer")))
        return;
    m_flyLook = look;
    QSettings().setValue(QStringLiteral("preview/flyLook"), m_flyLook);
    emit navigationChanged();
}

void PreviewController::setOrbitAroundSelection(bool on)
{
    if (m_orbitAroundSelection == on)
        return;
    m_orbitAroundSelection = on;
    QSettings().setValue(QStringLiteral("preview/orbitAroundSelection"), on);
    emit navigationChanged();
}

void PreviewController::setLockCameraToView(bool on)
{
    if (m_lockCameraToView == on)
        return;
    m_lockCameraToView = on;
    emit navigationChanged();
}

void PreviewController::setGuideEditSetId(const QString &id)
{
    if (m_guideEditSetId == id || (!id.isEmpty() && !m_app.libraryGuideSet(id)))
        return;
    m_guideEditSetId = id;
    // Guide editing claims the preview's pointer like crop and mask editing, and the set
    // being edited has to be on screen.
    if (!id.isEmpty()) {
        setCanvasCropMode(false);
        setMaskEditMode(false);
        setShapePathMode(QString());
        setGuidesEnabled(true);
        m_app.setGuideSetActive(id, true);
    }
    emit guideEditSetIdChanged();
}

drift::GizmoGeometryView PreviewController::gizmoGeometry(const PreviewBox &box, double scale, double size,
                                                         int viewport) const
{
    using namespace drift::gizmo;
    if (!toolApplies(box, toolFromString(m_gizmoTool)))
        return {};
    const Geometry g = geometry(gizmoPoseOfBox(box), toolFromString(m_gizmoTool),
                                orientationFromString(m_gizmoOrientation), scale, size,
                                gizmoView(box, viewport));
    drift::GizmoGeometryView out;
    out.valid = g.valid;
    out.origin = g.origin;
    out.handles.reserve(g.handles.size());
    for (const Handle &h : g.handles) {
        static const char *kinds[] = {"arrow", "dolly", "ring", "scale", "uniform"};
        drift::GizmoHandleView view;
        view.id = h.id;
        view.kind = QString::fromLatin1(kinds[int(h.kind)]);
        view.alpha = h.alpha;
        for (const QPolygonF &line : h.front)
            view.front.append(drift::GizmoStroke{QList<QPointF>(line.begin(), line.end())});
        for (const QPolygonF &line : h.back)
            view.back.append(drift::GizmoStroke{QList<QPointF>(line.begin(), line.end())});
        view.head = QList<QPointF>(h.head.begin(), h.head.end());
        out.handles.append(view);
    }
    return out;
}

QString PreviewController::gizmoPick(const PreviewBox &box, double scale, double size, double x,
                                        double y, double tolerance, int viewport) const
{
    using namespace drift::gizmo;
    if (!toolApplies(box, toolFromString(m_gizmoTool)))
        return {};
    const Geometry g = geometry(gizmoPoseOfBox(box), toolFromString(m_gizmoTool),
                                orientationFromString(m_gizmoOrientation), scale, size,
                                gizmoView(box, viewport));
    return pick(g, QPointF(x, y), tolerance);
}

QList<drift::GizmoLockGuide> PreviewController::gizmoLockGuides(const PreviewBox &box, double scale,
                                                                const drift::GizmoDragOptions &options,
                                                                int viewport) const
{
    using namespace drift::gizmo;
    const DragExtras extras = dragExtras(options, m_scaleSnap);
    if (extras.lockAxis < 0)
        return {};
    const Orientation orientation = extras.orientation.value_or(orientationFromString(m_gizmoOrientation));
    QList<drift::GizmoLockGuide> out;
    for (const LockGuide &guide : lockGuides(gizmoPoseOfBox(box), toolFromString(m_gizmoTool), orientation, scale,
                                             extras.lockAxis, extras.lockPlane, gizmoView(box, viewport))) {
        out.append({QString(QChar(u'x' + guide.axis)), guide.line.x1(), guide.line.y1(), guide.line.x2(),
                    guide.line.y2()});
    }
    return out;
}

PreviewBox PreviewController::applyGizmoDrag(const PreviewBox &start, const QString &handle,
                                             double pressX, double pressY, double nowX,
                                             double nowY, const drift::GizmoDragOptions &options, double scale,
                                             int viewport)
{
    using namespace drift::gizmo;
    const int trackIndex = start.track;
    const int clipIndex = start.clip;
    if (!m_app.isValidClipIndex(trackIndex, clipIndex))
        return start;
    drift::Clip &clip = m_app.m_project.tracks()[trackIndex].clips[clipIndex];

    const Tool tool = toolFromString(m_gizmoTool);
    const DragResult result = drag(gizmoPoseOfBox(start), tool, orientationFromString(m_gizmoOrientation),
                                   handle, QPointF(pressX, pressY), QPointF(nowX, nowY), options.snap, scale,
                                   gizmoView(start, viewport), m_translateSnap, m_rotationSnap,
                                   dragExtras(options, m_scaleSnap));
    if (start.kind == QLatin1String("sceneNode"))
        return applyNodeDrag(start, tool, result);
    const Pose pose = start.hasBoundsCentre ? anchoredLike(result.pose, gizmoPoseFromBox(start)) : result.pose;

    const bool light = start.kind == QLatin1String("light");
    if (light || start.kind == QLatin1String("camera")) {
        if (!(light ? drift::isLightClip(clip) : drift::isCameraClip(clip)) || !toolApplies(start, tool))
            return start;
        // The gizmo moved or turned the eye in world space, or in the space of the layers over a
        // light, which is how the camera and the light store it. A turn is the gizmo's X-Y-Z Euler angles re-solved into the camera's yaw-first order,
        // as an offset from the aim when the camera has a point of interest.
        const QVector3D eye = pose.pose3d.pivot(pose.rect);
        const drift::SceneCamera3d current =
            light ? drift::lightPose(clip, m_app.m_playheadUs, projectSize())
                  : drift::sceneCameraFromClip(clip, m_app.m_playheadUs, 1.0, projectSize());
        double angles[3] = {current.rotationX, current.rotationY, current.rotationZ};
        if (tool == Tool::Rotate) {
            QMatrix4x4 turn;
            turn.rotate(float(pose.pose3d.rotationX), 1.f, 0.f, 0.f);
            turn.rotate(float(pose.pose3d.rotationY), 0.f, 1.f, 0.f);
            turn.rotate(float(pose.rotation), 0.f, 0.f, 1.f);
            if (current.aimAtTarget) {
                drift::SceneCamera3d aim = current;
                aim.rotationX = aim.rotationY = aim.rotationZ = 0.0;
                turn = drift::sceneCameraRotation(aim).transposed() * turn;
            }
            const double nearest[3] = {current.rotationX, current.rotationY, current.rotationZ};
            drift::cameraEulerFromMatrix(turn, nearest, angles);
        }

        m_app.beginImplicitPreviewDrag(light ? (tool == Tool::Move ? AppController::tr("Move light")
                                                                   : AppController::tr("Rotate light"))
                                             : (tool == Tool::Move ? AppController::tr("Move camera")
                                                                   : AppController::tr("Rotate camera")));
        const drift::TimeUs relative = clipRelativeUs(clip, m_app.m_playheadUs);
        bool wrote = false;
        QStringList keys;
        const auto write = [&](drift::KeyframeTrack<double> &track, double value, const QString &key) {
            if (writeKeyframeValue(track, relative, value, drift::KeyWrite::Edit, m_app.m_recordKeyframes)) {
                wrote = true;
                keys << key;
            }
        };
        write(clip.positionX, eye.x(), QStringLiteral("positionX"));
        write(clip.positionY, eye.y(), QStringLiteral("positionY"));
        write(clip.positionZ, eye.z(), QStringLiteral("z"));
        if (tool == Tool::Rotate) {
            write(clip.rotationX, angles[0], QStringLiteral("rotationX"));
            write(clip.rotationY, angles[1], QStringLiteral("rotationY"));
            write(clip.rotation, angles[2], QStringLiteral("rotation"));
        }
        if (!wrote)
            return start;
        m_app.emitPreviewEdit(trackIndex, clipIndex, keys);
        PreviewBox out = start;
        out.x = pose.rect.x();
        out.y = pose.rect.y();
        out.z = pose.pose3d.positionZ;
        out.rotationX = pose.pose3d.rotationX;
        out.rotationY = pose.pose3d.rotationY;
        out.rotation = pose.rotation;
        out.amount = result.amount;
        out.amount2 = result.amount2;
        return out;
    }

    m_app.beginImplicitPreviewDrag(tool == Tool::Move     ? AppController::tr("Move clip in 3D")
                             : tool == Tool::Rotate ? AppController::tr("Rotate clip in 3D")
                                                    : AppController::tr("Scale clip"));
    const drift::TimeUs relative = clipRelativeUs(clip, m_app.m_playheadUs);
    bool wrote = false;
    QStringList keys;
    const auto write = [&](drift::KeyframeTrack<double> &track, double value, const QString &key) {
        if (writeKeyframeValue(track, relative, value, drift::KeyWrite::Edit, m_app.m_recordKeyframes)) {
            wrote = true;
            keys << key;
        }
    };
    if (tool == Tool::Rotate) {
        write(clip.rotationX, pose.pose3d.rotationX, QStringLiteral("rotationX"));
        write(clip.rotationY, pose.pose3d.rotationY, QStringLiteral("rotationY"));
        write(clip.rotation, pose.rotation, QStringLiteral("rotation"));
    } else if (tool == Tool::Move) {
        const QVector3D pivot = pose.pose3d.pivot(pose.rect);
        write(clip.positionX, pivot.x(), QStringLiteral("positionX"));
        write(clip.positionY, pivot.y(), QStringLiteral("positionY"));
        write(clip.positionZ, pose.pose3d.positionZ, QStringLiteral("z"));
    } else {
        // Scaling turns about the anchor, so the position stays; the rect only says how much it grew.
        const double startW = qMax(1.0, start.width);
        const double startH = qMax(1.0, start.height);
        write(clip.scaleX, start.scaleX * pose.rect.width() / startW, QStringLiteral("scaleX"));
        write(clip.scaleY, start.scaleY * pose.rect.height() / startH, QStringLiteral("scaleY"));
    }
    if (!wrote)
        return start;
    clip.layer3d = true;
    m_app.emitPreviewEdit(trackIndex, clipIndex, keys);

    PreviewBox out = start;
    out.x = pose.rect.x();
    out.y = pose.rect.y();
    out.width = pose.rect.width();
    out.height = pose.rect.height();
    out.rotation = pose.rotation;
    out.rotationX = pose.pose3d.rotationX;
    out.rotationY = pose.pose3d.rotationY;
    out.z = pose.pose3d.positionZ;
    out.amount = result.amount;
    out.amount2 = result.amount2;
    return out;
}

PreviewBox PreviewController::groupGizmoPivot(const QList<PreviewBox> &boxes, int) const
{
    QVector3D sum;
    int count = 0;
    const PreviewBox *first = nullptr;
    for (const PreviewBox &box : boxes) {
        // A tilted parent has no gizmo geometry, so such a clip does not take part.
        if (!previewBoxParent(box).isAffine())
            continue;
        if (count == 0)
            first = &box;
        sum += groupMemberCentre(box);
        ++count;
    }
    if (count == 0)
        return {};
    // The centroid of the members' centres. The frame is a nominal square: only its centre matters.
    constexpr double kSize = 100.0;
    const QVector3D c = sum / float(count);
    PreviewBox pivot;
    pivot.kind = QStringLiteral("group");
    pivot.x = c.x() - kSize * 0.5;
    pivot.y = c.y() - kSize * 0.5;
    pivot.width = kSize;
    pivot.height = kSize;
    pivot.z = c.z();
    pivot.perspective = first->perspective;
    pivot.canvasWidth = first->canvasWidth;
    pivot.canvasHeight = first->canvasHeight;
    return pivot;
}

PreviewBox PreviewController::applyGroupGizmoDrag(const PreviewBox &pivot, const QList<PreviewBox> &startBoxes,
                                                  const QString &handle, double pressX, double pressY,
                                                  double nowX, double nowY, const drift::GizmoDragOptions &options,
                                                  double scale, int viewport)
{
    using namespace drift::gizmo;
    const Tool tool = toolFromString(m_gizmoTool);
    const Pose start = gizmoPoseFromBox(pivot);
    const DragResult result = drag(start, tool, orientationFromString(m_gizmoOrientation), handle,
                                   QPointF(pressX, pressY), QPointF(nowX, nowY), options.snap,
                                   scale, gizmoView(pivot, viewport), m_translateSnap, m_rotationSnap,
                                   dragExtras(options, m_scaleSnap));
    const Pose &pose = result.pose;

    const QVector3D centre0 = start.pose3d.pivot(start.rect);
    const QVector3D centre1 = pose.pose3d.pivot(pose.rect);
    // The pivot starts unturned, so the turn it ends with is the group's. Every scale handle grows the
    // group uniformly: an axis of the pivot is not an axis the members share.
    QMatrix4x4 turn;
    turn.rotate(float(pose.pose3d.rotationX), 1.f, 0.f, 0.f);
    turn.rotate(float(pose.pose3d.rotationY), 0.f, 1.f, 0.f);
    turn.rotate(float(pose.rotation), 0.f, 0.f, 1.f);
    double factor = 1.0;
    if (tool == Tool::Scale) {
        factor = handle == QLatin1String("xy") ? result.uniformFactor
               : handle == QLatin1String("x")  ? pose.rect.width() / std::max(1.0, start.rect.width())
                                               : pose.rect.height() / std::max(1.0, start.rect.height());
    }

    m_app.beginImplicitPreviewDrag(tool == Tool::Move     ? AppController::tr("Move clip in 3D")
                             : tool == Tool::Rotate ? AppController::tr("Rotate clip in 3D")
                                                    : AppController::tr("Scale clip"));
    bool wrote = false;
    for (const PreviewBox &box : startBoxes) {
        const int trackIndex = box.track;
        const int clipIndex = box.clip;
        const QTransform parent = previewBoxParent(box);
        if (!m_app.isValidClipIndex(trackIndex, clipIndex) || !parent.isAffine())
            continue;
        drift::Clip &clip = m_app.m_project.tracks()[trackIndex].clips[clipIndex];

        const QVector3D moved = centre1 + turn.mapVector((groupMemberCentre(box) - centre0) * float(factor));
        bool invertible = false;
        const QTransform inverse = parent.inverted(&invertible);
        const QPointF local = invertible ? inverse.map(QPointF(moved.x(), moved.y())) : QPointF(moved.x(), moved.y());
        // The member's position (its anchor) lands on `moved`.
        const double anchorZ = previewBoxPose(box).anchorZ;

        const drift::TimeUs relative = clipRelativeUs(clip, m_app.m_playheadUs);
        bool wroteClip = false;
        QStringList keys;
        const auto write = [&](drift::KeyframeTrack<double> &track, double v, const QString &key) {
            if (writeKeyframeValue(track, relative, v, drift::KeyWrite::Edit, m_app.m_recordKeyframes)) {
                wroteClip = true;
                keys << key;
            }
        };
        write(clip.positionX, local.x(), QStringLiteral("positionX"));
        write(clip.positionY, local.y(), QStringLiteral("positionY"));
        write(clip.positionZ, moved.z() - anchorZ, QStringLiteral("z"));
        if (tool == Tool::Rotate) {
            QMatrix4x4 own;
            own.rotate(float(box.rotationX), 1.f, 0.f, 0.f);
            own.rotate(float(box.rotationY), 0.f, 1.f, 0.f);
            own.rotate(float(box.rotation), 0.f, 0.f, 1.f);
            double nearest[3] = {box.rotationX, box.rotationY, box.rotation};
            double angles[3];
            eulerFromMatrix(turn * own, nearest, angles);
            write(clip.rotationX, angles[0], QStringLiteral("rotationX"));
            write(clip.rotationY, angles[1], QStringLiteral("rotationY"));
            write(clip.rotation, angles[2], QStringLiteral("rotation"));
        } else if (tool == Tool::Scale) {
            write(clip.scaleX, box.scaleX * factor, QStringLiteral("scaleX"));
            write(clip.scaleY, box.scaleY * factor, QStringLiteral("scaleY"));
        }
        if (!wroteClip)
            continue;
        wrote = true;
        clip.layer3d = true;
        m_app.emitPreviewEdit(trackIndex, clipIndex, keys);
    }
    if (!wrote)
        return pivot;

    // The frame follows the move and the scale; a turn is not drawn onto it, so the handles stay
    // on the axes they were grabbed on.
    PreviewBox out = pivot;
    out.x = pose.rect.x();
    out.y = pose.rect.y();
    out.width = pose.rect.width();
    out.height = pose.rect.height();
    out.z = pose.pose3d.positionZ;
    out.amount = result.amount;
    out.amount2 = result.amount2;
    return out;
}

drift::gizmo::View PreviewController::gizmoView(const PreviewBox &box, int viewport) const
{
    drift::gizmo::View view;
    view.valid = boxView(box, &view.worldToCanvas, viewport);
    if (!view.valid)
        return view;
    view.hasAxes = true;
    if (viewport == kEditorViewport && !m_editor.view.lookThrough) {
        const drift::EditorViewAxes axes = drift::editorViewAxes(m_editor.view);
        view.right = axes.right;
        view.down = axes.down;
        view.forward = axes.forward;
    } else {
        const QMatrix4x4 rotation = drift::sceneCameraRotation(sceneCamera());
        view.right = rotation.mapVector(QVector3D(1.f, 0.f, 0.f));
        view.down = rotation.mapVector(QVector3D(0.f, 1.f, 0.f));
        view.forward = rotation.mapVector(QVector3D(0.f, 0.f, 1.f));
    }
    return view;
}

bool PreviewController::viewProjection(QMatrix4x4 *view, int viewport) const
{
    const QSizeF canvas(m_app.m_project.width(), m_app.m_project.height());
    bool cameraActive = false;
    const drift::SceneCamera3d camera = sceneCamera(&cameraActive);
    if (viewport == kEditorViewport) {
        // The view renders the panel's frame; overlays measure from the project canvas centred in
        // it, so the same picture is shifted back by where that canvas sits.
        const drift::EditorFrame frame = drift::editorFrame(canvas, QSizeF(m_app.m_playback.previewRenderSize(PreviewStream::Editor)));
        QMatrix4x4 shift;
        shift.translate(float(-frame.offset.x()), float(-frame.offset.y()));
        *view = shift * drift::editorViewProjection(m_editor.view, frame, canvas, camera);
        return true;
    }
    if (!cameraActive)
        return false;
    *view = drift::cameraViewProjection(camera, canvas);
    return true;
}

bool PreviewController::boxView(const PreviewBox &box, QMatrix4x4 *view, int viewport) const
{
    const bool shared = (!box.ignoreCamera || viewport == kEditorViewport) && viewProjection(view, viewport);
    if (!box.parent3d)
        return shared;
    *view = shared ? *view * box.parentWorld : box.parentEyeView;
    return true;
}

void PreviewController::pushView()
{
    FrameCompositor::RenderOptions::EditorView request;
    request.active = true;
    request.view = currentView();
    request.serial = m_editor.serial;
    if (m_app.isValidClipIndex(m_app.m_selectedTrack, m_app.m_selectedClip))
        request.selectedClipId = m_app.m_project.tracks().at(m_app.m_selectedTrack).clips.at(m_app.m_selectedClip).id;
    if (m_scene && sceneGraphClip()) {
        for (const QString &node : m_scene->selection())
            request.selectedNodes.push_back(node.toStdString());
        request.nodeColor = m_nodeOutlineColor;
    }
    request.navigating = m_editor.navigating;
    request.showGrid = m_showGrid;
    request.gridSize = m_gridSize;
    m_app.m_playback.setStreamEditorView(PreviewStream::Editor, request);
}

drift::EditorView3d PreviewController::currentView() const
{
    return m_editor.placed ? m_editor.view : overviewView();
}

drift::EditorView3d PreviewController::overviewView() const
{
    drift::EditorView3d view = drift::EditorView3d::overview(projectSize());
    view.fovY = m_editorFov;
    view.ortho = m_editor.view.ortho;
    return view;
}

void PreviewController::placeView()
{
    if (m_editor.placed)
        return;
    m_editor.placed = true;
    m_editor.view = overviewView();
}

void PreviewController::setView(const drift::EditorView3d &view)
{
    m_editor.view = view;
    ++m_editor.serial;
    pushView();
    emit viewChanged();
}

void PreviewController::setViewport3dOpen(bool open)
{
    if (open == m_viewport3dOpen)
        return;
    m_viewport3dOpen = open;
    if (open)
        placeView();
    else
        setFlying(false);
    ++m_editor.serial;
    pushView();
    emit viewport3dOpenChanged();
    emit viewChanged();
}

void PreviewController::requestViewport3d()
{
    setViewport3dOpen(true);
    emit viewport3dRequested();
}

void PreviewController::orbit(double dxDeg, double dyDeg)
{
    QVector3D pivot;
    double radius = 0.0;
    const bool aboutSelection = m_orbitAroundSelection && selectionSphere(&pivot, &radius);
    const auto step = [&](const drift::EditorView3d &view) {
        // A camera is orbited about the point it looks at, never about the selection.
        return aboutSelection && !m_editor.view.lookThrough
                   ? drift::orbitEditorViewAround(view, dxDeg, dyDeg, pivot)
                   : drift::orbitEditorView(view, dxDeg, dyDeg);
    };
    if (!navigateCamera(step))
        setView(step(m_editor.view));
}

void PreviewController::fly(double turnRightDeg, double turnUpDeg, double forward, double right, double up)
{
    if (m_editor.view.lookThrough) {
        const CameraState state = m_app.cameraStateAtPlayhead();
        const int trackIndex = state.track;
        const int clipIndex = state.clip;
        if (state.active && m_app.isValidClipIndex(trackIndex, clipIndex)
            && drift::isCameraClip(m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex))) {
            flyCamera(trackIndex, clipIndex, turnRightDeg, turnUpDeg, forward, right, up);
            return;
        }
    }
    const double d = m_editor.view.distance;
    setView(drift::flyEditorView(m_editor.view, turnRightDeg, turnUpDeg, forward * d, right * d, up * d));
}

void PreviewController::flyCamera(int trackIndex, int clipIndex, double turnRightDeg, double turnUpDeg,
                                  double forward, double right, double up)
{
    drift::Clip &clip = m_app.m_project.tracks()[trackIndex].clips[clipIndex];
    const bool recordingThis = m_recording && m_recordsCamera;
    const drift::SceneCamera3d camera =
        recordingThis ? m_recCamera : drift::sceneCameraFromClip(clip, m_app.m_playheadUs, 1.0, projectSize());
    // The camera as a fly view: its eye, looking at a target straight ahead at the zoom distance.
    const double lens = std::max(1.0, camera.zoom);
    const QVector3D eye = drift::sceneCameraEye(camera);
    const QVector3D ahead = drift::sceneCameraRotation(camera).mapVector(QVector3D(0.f, 0.f, 1.f)).normalized();
    drift::EditorView3d view;
    view.distance = lens;
    view.pitch = qRadiansToDegrees(std::asin(std::clamp(double(ahead.y()), -1.0, 1.0)));
    view.yaw = qRadiansToDegrees(std::atan2(-double(ahead.x()), double(ahead.z())));
    view.target = eye + ahead * float(lens);
    const drift::EditorView3d flown =
        drift::flyEditorView(view, turnRightDeg, turnUpDeg, forward * lens, right * lens, up * lens);
    const drift::SceneCamera3d next = drift::aimAt(camera, drift::editorViewEye(flown), flown.target);
    if (recordingThis)
        m_recCamera = next;
    writeSceneCamera(trackIndex, clipIndex, next, AppController::tr("Fly camera"));
}

bool PreviewController::writeSceneCamera(int trackIndex, int clipIndex, const drift::SceneCamera3d &next,
                                         const QString &undoText)
{
    drift::Clip &clip = m_app.m_project.tracks()[trackIndex].clips[clipIndex];
    m_app.beginImplicitPreviewDrag(undoText);
    const drift::TimeUs relative = clipRelativeUs(clip, m_app.m_playheadUs);
    bool wrote = false;
    QStringList keys;
    const bool recordingThis = m_recording && m_recordsCamera;
    const auto write = [&](drift::KeyframeTrack<double> &track, double value, const QString &key) {
        if (recordingThis) {
            recordKey(clip, key, value);
            wrote = true;
            keys << key;
        } else if (writeKeyframeValue(track, relative, value, drift::KeyWrite::Edit, m_app.m_recordKeyframes)) {
            wrote = true;
            keys << key;
        }
    };
    write(clip.positionX, next.positionX, QStringLiteral("positionX"));
    write(clip.positionY, next.positionY, QStringLiteral("positionY"));
    write(clip.positionZ, next.positionZ, QStringLiteral("z"));
    if (next.aimAtTarget) {
        write(clip.anchorX, next.targetX, QStringLiteral("anchorX"));
        write(clip.anchorY, next.targetY, QStringLiteral("anchorY"));
        write(clip.anchorZ, next.targetZ, QStringLiteral("anchorZ"));
    } else {
        write(clip.rotationX, next.rotationX, QStringLiteral("rotationX"));
        write(clip.rotationY, next.rotationY, QStringLiteral("rotationY"));
    }
    write(clip.rotation, next.rotationZ, QStringLiteral("rotation"));
    if (!wrote)
        return false;
    if (!recordingThis)
        m_flyEdited = true;
    m_app.emitPreviewEdit(trackIndex, clipIndex, keys);
    return true;
}

bool PreviewController::navigateCamera(const std::function<drift::EditorView3d(const drift::EditorView3d &)> &step)
{
    if (!m_editor.view.lookThrough || !m_lockCameraToView)
        return false;
    const CameraState state = m_app.cameraStateAtPlayhead();
    const int trackIndex = state.track;
    const int clipIndex = state.clip;
    if (!state.active || !m_app.isValidClipIndex(trackIndex, clipIndex)
        || !drift::isCameraClip(m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex)))
        return false;
    const drift::Clip &clip = m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::SceneCamera3d camera = drift::sceneCameraFromClip(clip, m_app.m_playheadUs, 1.0, projectSize());
    drift::EditorView3d moved = step(drift::editorViewOfCamera(camera));
    writeSceneCamera(trackIndex, clipIndex, drift::aimAt(camera, drift::editorViewEye(moved), moved.target),
                     AppController::tr("Move camera"));
    return true;
}

bool PreviewController::alignCameraToView()
{
    const CameraState state = m_app.cameraStateAtPlayhead();
    const int trackIndex = state.track;
    const int clipIndex = state.clip;
    if (!state.active || !m_app.isValidClipIndex(trackIndex, clipIndex)
        || !drift::isCameraClip(m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex)))
        return false;
    if (m_editor.view.lookThrough)
        return true;
    const drift::EditorView3d view = currentView();
    const drift::Clip &clip = m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::SceneCamera3d camera = drift::sceneCameraFromClip(clip, m_app.m_playheadUs, 1.0, projectSize());
    m_flyEdited = false;
    const bool wrote = writeSceneCamera(trackIndex, clipIndex,
                                        drift::aimAt(camera, drift::editorViewEye(view), view.target),
                                        AppController::tr("Align camera to view"));
    m_flyEdited = false;
    m_app.commitPreviewDrag();
    return wrote;
}

namespace {

drift::KeyframeTrack<double> *recordChannel(drift::Clip &clip, const QString &key)
{
    static const QHash<QString, drift::KeyframeTrack<double> drift::Clip::*> channels = {
        {QStringLiteral("positionX"), &drift::Clip::positionX}, {QStringLiteral("positionY"), &drift::Clip::positionY},
        {QStringLiteral("z"), &drift::Clip::positionZ},         {QStringLiteral("anchorX"), &drift::Clip::anchorX},
        {QStringLiteral("anchorY"), &drift::Clip::anchorY},     {QStringLiteral("anchorZ"), &drift::Clip::anchorZ},
        {QStringLiteral("rotationX"), &drift::Clip::rotationX}, {QStringLiteral("rotationY"), &drift::Clip::rotationY},
        {QStringLiteral("rotation"), &drift::Clip::rotation},   {QStringLiteral("scaleX"), &drift::Clip::scaleX},
        {QStringLiteral("scaleY"), &drift::Clip::scaleY},
    };
    const auto it = channels.constFind(key);
    return it == channels.cend() ? nullptr : &(clip.*it.value());
}

// How far a thinned curve may stray from the recorded one, in the channel's own units, at full smoothing.
double recordTolerance(const QString &key, double smoothing)
{
    if (key.startsWith(QLatin1String("scale")))
        return smoothing * 0.02;
    if (key.startsWith(QLatin1String("rotation")))
        return smoothing * 1.0;
    return smoothing * 10.0;
}

} // namespace

void PreviewController::setRecordArmed(bool armed)
{
    if (m_recordArmed == armed)
        return;
    m_recordArmed = armed;
    if (!armed && m_recording)
        finishRecording();
    emit recordingChanged();
}

void PreviewController::setRecordSmoothing(double smoothing)
{
    smoothing = std::clamp(smoothing, 0.0, 1.0);
    if (qFuzzyCompare(1.0 + m_recordSmoothing, 1.0 + smoothing))
        return;
    m_recordSmoothing = smoothing;
    QSettings().setValue(QStringLiteral("preview/recordSmoothing"), smoothing);
    emit recordingChanged();
}

bool PreviewController::recordKey(drift::Clip &clip, const QString &key, double value)
{
    drift::KeyframeTrack<double> *track = recordChannel(clip, key);
    if (!track)
        return false;
    const drift::TimeUs relative = clipRelativeUs(clip, m_app.m_playheadUs);
    track->setKeyframe(relative, value);
    m_recTimes.insert(relative);
    m_recEnd = std::max(m_recEnd, relative);
    if (!m_recKeys.contains(key))
        m_recKeys << key;
    return true;
}

void PreviewController::startRecording()
{
    const int selectedTrack = m_app.selectedTrack();
    const int selectedClip = m_app.selectedClip();
    int trackIndex = -1;
    int clipIndex = -1;
    bool camera = false;
    if (m_editor.view.lookThrough) {
        const CameraState state = m_app.cameraStateAtPlayhead();
        trackIndex = state.track;
        clipIndex = state.clip;
        camera = state.active && m_app.isValidClipIndex(trackIndex, clipIndex)
                 && drift::isCameraClip(m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex));
    }
    if (!camera) {
        trackIndex = selectedTrack;
        clipIndex = selectedClip;
        if (!m_app.isValidClipIndex(trackIndex, clipIndex)
            || drift::isCameraClip(m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex)))
            return;
    }

    const drift::Clip &clip = m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::TimeUs relative = clipRelativeUs(clip, m_app.m_playheadUs);
    m_recordsCamera = camera;
    m_recTrack = trackIndex;
    m_recClip = clipIndex;
    m_recStart = m_recEnd = relative;
    m_recTimes.clear();
    m_recKeys.clear();
    m_recPose.clear();
    if (camera) {
        m_recCamera = drift::sceneCameraFromClip(clip, m_app.m_playheadUs, 1.0, projectSize());
    } else {
        const auto held = [&](const drift::KeyframeTrack<double> &track, double fallback) {
            return track.isEmpty() ? fallback : track.evaluateAt(relative);
        };
        m_recPose = {{QStringLiteral("positionX"), held(clip.positionX, projectSize().width() / 2)},
                     {QStringLiteral("positionY"), held(clip.positionY, projectSize().height() / 2)},
                     {QStringLiteral("scaleX"), held(clip.scaleX, 1.0)},
                     {QStringLiteral("scaleY"), held(clip.scaleY, 1.0)},
                     {QStringLiteral("rotation"), held(clip.rotation, 0.0)}};
    }
    // An explicit drag, so the auto-commit timer cannot split a take into several undo steps.
    m_app.beginPreviewDrag(camera ? AppController::tr("Record camera") : AppController::tr("Record motion"));
    m_recording = true;
    emit recordingChanged();
    sampleRecording();
}

void PreviewController::sampleRecording()
{
    if (!m_app.isValidClipIndex(m_recTrack, m_recClip))
        return;
    if (m_recordsCamera) {
        writeSceneCamera(m_recTrack, m_recClip, m_recCamera, AppController::tr("Record camera"));
        return;
    }
    drift::Clip &clip = m_app.m_project.tracks()[m_recTrack].clips[m_recClip];
    for (auto it = m_recPose.cbegin(); it != m_recPose.cend(); ++it)
        recordKey(clip, it.key(), it.value());
    m_app.emitPreviewEdit(m_recTrack, m_recClip, m_recKeys);
}

void PreviewController::puppet(double seconds, double moveX, double moveY, double grow, double turn)
{
    if (!m_recording || m_recordsCamera)
        return;
    const double speed = projectSize().width() * 0.4;
    m_recPose[QStringLiteral("positionX")] += moveX * speed * seconds;
    m_recPose[QStringLiteral("positionY")] -= moveY * speed * seconds;
    m_recPose[QStringLiteral("rotation")] += turn * 90.0 * seconds;
    const double factor = std::exp(grow * 0.8 * seconds);
    m_recPose[QStringLiteral("scaleX")] *= factor;
    m_recPose[QStringLiteral("scaleY")] *= factor;
    sampleRecording();
}

void PreviewController::finishRecording()
{
    m_recording = false;
    if (m_app.isValidClipIndex(m_recTrack, m_recClip) && !m_recTimes.isEmpty()) {
        drift::Clip &clip = m_app.m_project.tracks()[m_recTrack].clips[m_recClip];
        for (const QString &key : std::as_const(m_recKeys)) {
            drift::KeyframeTrack<double> *track = recordChannel(clip, key);
            // Punch-in: whatever was keyed inside the take is replaced by it.
            const QList<drift::TimeUs> times = track->keyframes().keys();
            for (drift::TimeUs time : times) {
                if (time >= m_recStart && time <= m_recEnd && !m_recTimes.contains(time))
                    track->removeKeyframe(time);
            }
            if (m_recordSmoothing > 0.0)
                drift::simplifyKeyframes(*track, m_recStart, m_recEnd, recordTolerance(key, m_recordSmoothing), true);
        }
        m_app.emitPreviewEdit(m_recTrack, m_recClip, m_recKeys);
    }
    m_app.commitPreviewDrag();
    m_recTimes.clear();
    m_recKeys.clear();
    emit recordingChanged();
}

void PreviewController::setFlying(bool flying)
{
    flying = flying && m_viewport3dOpen;
    if (flying == m_editor.flying)
        return;
    m_editor.flying = flying;
    if (!flying && m_flyEdited)
        m_app.commitPreviewDrag();
    m_flyEdited = false;
    setNavigating(flying);
    emit flyingChanged();
}

void PreviewController::pan(double dxCanvas, double dyCanvas)
{
    const drift::EditorFrame frame = drift::editorFrame(QSizeF(m_app.m_project.width(), m_app.m_project.height()),
                                                        QSizeF(m_app.m_playback.previewRenderSize(PreviewStream::Editor)));
    const auto step = [&](const drift::EditorView3d &view) {
        return drift::panEditorView(view, dxCanvas, dyCanvas, frame.size);
    };
    if (!navigateCamera(step))
        setView(step(m_editor.view));
}

void PreviewController::dolly(double steps)
{
    const auto step = [&](const drift::EditorView3d &view) { return drift::dollyEditorView(view, steps); };
    if (!navigateCamera(step))
        setView(step(m_editor.view));
}

void PreviewController::zoomAt(double steps, double ndcX, double ndcY, double aspect)
{
    if (m_editor.view.lookThrough) {
        dolly(steps);
        return;
    }
    setView(drift::dollyEditorViewToward(m_editor.view, steps, ndcX, ndcY, aspect));
}

bool PreviewController::selectionSphere(QVector3D *centre, double *radius) const
{
    if (!m_app.isValidClipIndex(m_app.m_selectedTrack, m_app.m_selectedClip))
        return false;
    const QSizeF canvas = projectSize();
    const drift::Clip &clip = m_app.m_project.tracks().at(m_app.m_selectedTrack).clips.at(m_app.m_selectedClip);
    const drift::TimeUs relative = clipRelativeUs(clip, m_app.m_playheadUs);
    if (clip.adjustmentKind == drift::AdjustmentKind::Camera && clip.type == drift::ClipType::Adjustment) {
        const drift::SceneCamera3d camera = drift::sceneCameraFromClip(clip, m_app.m_playheadUs, 1.0, canvas);
        *centre = drift::sceneCameraEye(camera);
        *radius = camera.zoom * 0.5;
    } else if (drift::isLightClip(clip)) {
        *centre = m_app.layersOverTrack(m_app.m_selectedTrack, m_app.m_playheadUs)
                      .map(drift::lightFromClip(clip, m_app.m_playheadUs, canvas).position);
        *radius = drift::defaultClipPerspective(canvas.height()) * 0.5;
    } else {
        const QRectF rect = drift::clipPlacementAt(clip, relative, 1.0, canvas).rect;
        *centre = QVector3D(float(rect.center().x()), float(rect.center().y()),
                            float(clipTransformValue(clip.positionZ, relative, 0.0)));
        *radius = 0.5 * std::hypot(rect.width(), rect.height());
    }
    return true;
}

void PreviewController::frameSelection()
{
    const QSizeF canvas = projectSize();
    QVector3D centre(float(canvas.width() * 0.5), float(canvas.height() * 0.5), 0.f);
    double radius = 0.5 * std::hypot(canvas.width(), canvas.height());
    selectionSphere(&centre, &radius);
    setView(drift::frameEditorView(m_editor.view, centre, std::max(1.0, radius)));
}

void PreviewController::frameAll()
{
    const QSizeF canvas = projectSize();
    QVector3D lo(0.f, 0.f, 0.f);
    QVector3D hi(float(canvas.width()), float(canvas.height()), 0.f);
    const auto grow = [&](const QVector3D &p, double r) {
        for (int i = 0; i < 3; ++i) {
            lo[i] = std::min(lo[i], p[i] - float(r));
            hi[i] = std::max(hi[i], p[i] + float(r));
        }
    };
    for (const PreviewBox &box : clipsAtPlayhead(kEditorViewport)) {
        if (!previewBoxParent(box).isAffine())
            continue;
        grow(groupMemberCentre(box), 0.5 * std::hypot(box.width, box.height));
    }
    bool cameraOn = false;
    const drift::SceneCamera3d camera = sceneCamera(&cameraOn);
    if (cameraOn)
        grow(drift::sceneCameraEye(camera), 0.0);
    for (const PreviewBox &box : lightBoxes(kEditorViewport))
        grow(boxPivotInWorld(box), 0.0);
    const QVector3D centre = (lo + hi) * 0.5f;
    setView(drift::frameEditorView(m_editor.view, centre, std::max(1.0, double((hi - lo).length()) * 0.5)));
}

void PreviewController::setAxisView(const QString &axis)
{
    setView(drift::presetEditorView(m_editor.view, axis));
}

void PreviewController::toggleLookThrough()
{
    drift::EditorView3d view = m_editor.view;
    view.lookThrough = !view.lookThrough;
    setView(view);
}

void PreviewController::notifyResized(int viewport)
{
    if (viewport != kEditorViewport)
        return;
    // The view's frame follows the panel, so everything drawn through it moves.
    ++m_editor.serial;
    pushView();
    emit viewChanged();
}

void PreviewController::setNavigating(bool navigating)
{
    if (m_editor.navigating == navigating)
        return;
    m_editor.navigating = navigating;
    if (!navigating && m_flyEdited && !m_editor.flying) {
        m_app.commitPreviewDrag();
        m_flyEdited = false;
    }
    ++m_editor.serial;
    pushView();
}

void PreviewController::resetView()
{
    m_editor.placed = true;
    setView(overviewView());
}

QList<drift::PreviewViewAxis> PreviewController::axes() const
{
    QList<drift::PreviewViewAxis> out;
    QMatrix4x4 view;
    if (!viewProjection(&view, kEditorViewport))
        return out;
    const QVector3D origin = m_editor.view.lookThrough
                                 ? QVector3D(float(m_app.m_project.width() * 0.5), float(m_app.m_project.height() * 0.5), 0.f)
                                 : m_editor.view.target;
    const QVector3D eye = drift::gizmo::eyeOf(view);
    const QVector3D toEye = (eye - origin).normalized();
    const float reach = float(std::max(1.0, double((eye - origin).length())) * 0.05);
    const auto project = [&view](const QVector3D &p, QPointF *out) {
        const QVector4D h = view.map(QVector4D(p, 1.f));
        if (h.w() <= 1e-6f)
            return false;
        *out = QPointF(h.x() / h.w(), h.y() / h.w());
        return true;
    };
    QPointF at;
    if (!project(origin, &at))
        return out;
    static const char *names[] = {"x", "y", "z"};
    for (int i = 0; i < 3; ++i) {
        const QVector3D axis(i == 0 ? 1.f : 0.f, i == 1 ? 1.f : 0.f, i == 2 ? 1.f : 0.f);
        QPointF tip;
        QPointF dir;
        if (project(origin + axis * reach, &tip)) {
            dir = tip - at;
            const double len = std::hypot(dir.x(), dir.y());
            // Scaled by how much of the axis lies across the screen, so one pointing at the
            // viewer shrinks toward the widget's centre.
            const double across = std::sqrt(std::max(0.0, 1.0 - std::pow(double(QVector3D::dotProduct(axis, toEye)), 2.0)));
            dir = len > 1e-9 ? dir / len * across : QPointF();
        }
        out.append({QString::fromLatin1(names[i]), dir.x(), dir.y(), double(QVector3D::dotProduct(axis, toEye))});
    }
    return out;
}

QSizeF PreviewController::projectSize() const
{
    return QSizeF(m_app.m_project.width(), m_app.m_project.height());
}

drift::SceneCamera3d PreviewController::sceneCamera(bool *active) const
{
    // renderScale 1: the overlay measures in canvas pixels, and so does every box it is handed.
    if (const drift::Clip *clip = drift::cameraClipAt(m_app.m_project.tracks(), m_app.m_playheadUs)) {
        if (active)
            *active = true;
        return drift::sceneCameraFromClip(*clip, m_app.m_playheadUs, 1.0, projectSize());
    }
    if (active)
        *active = false;
    return drift::defaultSceneCamera(projectSize());
}

bool PreviewController::cameraActive() const
{
    bool active = false;
    sceneCamera(&active);
    return active;
}

drift::PreviewSelectionPositions PreviewController::selectionPositions() const
{
    for (const PreviewBox &box : clipsAtPlayhead(kEditorViewport)) {
        if (box.track != m_app.m_selectedTrack || box.clip != m_app.m_selectedClip)
            continue;
        if (!previewBoxParent(box).isAffine())
            return {};
        const QRectF rect(box.x, box.y, box.width, box.height);
        const QVector3D local = previewBoxPose(box).pivot(rect);
        const QVector3D world = groupMemberCentre(box);
        return {true, local.x(), local.y(), local.z(), world.x(), world.y(), world.z()};
    }
    return {};
}

QList<drift::SceneCameraEntry> PreviewController::sceneCameras() const
{
    QList<drift::SceneCameraEntry> out;
    const QList<drift::Track> &tracks = m_app.m_project.tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        for (int c = 0; c < tracks.at(t).clips.size(); ++c) {
            const drift::Clip &clip = tracks.at(t).clips.at(c);
            if (!drift::isCameraClip(clip))
                continue;
            out.append({t, c, clip.name, drift::usToSeconds(clip.timelineStart),
                        clip.activeAt(m_app.m_playheadUs)});
        }
    }
    return out;
}

bool PreviewController::projectHasCamera() const
{
    for (const drift::Track &track : m_app.m_project.tracks()) {
        if (track.isCameraLayer() && !track.clips.isEmpty())
            return true;
    }
    return false;
}

PreviewBox PreviewController::cameraBox(int viewport) const
{
    if (viewport != kEditorViewport)
        return {};
    const CameraState state = m_app.cameraStateAtPlayhead();
    if (!state.active)
        return {};
    const drift::SceneCamera3d camera = sceneCamera();
    const QVector3D eye = drift::sceneCameraEye(camera);
    // A gizmo "clip" standing at the eye and turned as the camera is: the clip gizmo then draws and
    // solves the camera exactly, and only the write-back differs. The box's angles are the
    // camera's full rotation re-expressed in the gizmo's X-Y-Z Euler order.
    double nearest[3] = {camera.rotationX, camera.rotationY, camera.rotationZ};
    double angles[3];
    drift::gizmo::eulerFromMatrix(drift::sceneCameraRotation(camera), nearest, angles);
    PreviewBox box;
    box.track = state.track;
    box.clip = state.clip;
    box.kind = QStringLiteral("camera");
    box.x = eye.x() - 0.5;
    box.y = eye.y() - 0.5;
    box.width = 1.0;
    box.height = 1.0;
    box.z = eye.z();
    box.rotationX = angles[0];
    box.rotationY = angles[1];
    box.rotation = angles[2];
    box.layer3d = true;
    box.canvasWidth = m_app.m_project.width();
    box.canvasHeight = m_app.m_project.height();
    return box;
}

QList<PreviewBox> PreviewController::lightBoxes(int viewport) const
{
    QList<PreviewBox> out;
    if (viewport != kEditorViewport)
        return out;
    const QList<drift::Track> &tracks = m_app.m_project.tracks();
    for (const drift::ActiveSceneLight &light : drift::activeSceneLights(tracks, m_app.m_playheadUs)) {
        const drift::Clip &clip = tracks.at(light.track).clips.at(light.clip);
        const drift::SceneCamera3d pose = drift::lightPose(clip, m_app.m_playheadUs, projectSize());
        // As cameraBox does for the camera.
        double nearest[3] = {pose.rotationX, pose.rotationY, pose.rotationZ};
        double angles[3];
        drift::gizmo::eulerFromMatrix(drift::sceneCameraRotation(pose), nearest, angles);
        PreviewBox box;
        box.track = light.track;
        box.clip = light.clip;
        box.kind = QStringLiteral("light");
        box.name = clip.name;
        box.x = pose.positionX - 0.5;
        box.y = pose.positionY - 0.5;
        box.width = 1.0;
        box.height = 1.0;
        box.z = pose.positionZ;
        box.rotationX = angles[0];
        box.rotationY = angles[1];
        box.rotation = angles[2];
        box.layer3d = true;
        box.rotateFixed = clip.light.type == drift::LightType::Point;
        box.parent3d = true;
        box.parentWorld = m_app.layersOverTrack(light.track, m_app.m_playheadUs);
        box.canvasWidth = m_app.m_project.width();
        box.canvasHeight = m_app.m_project.height();
        out.append(box);
    }
    return out;
}

// --- scene graph nodes ---

void PreviewController::watchSceneGraph()
{
    using drift::scenegraph::SceneGraphSession;
    m_scene = m_app.sceneGraph()->session();
    const auto selected = [this] {
        ++m_editor.serial;
        pushView();
        emit sceneNodeChanged();
    };
    // The session before is deleted once this signal has been handled, which ends its connections.
    if (m_scene) {
        connect(m_scene, &SceneGraphSession::selectionChanged, this, selected);
        connect(m_scene, &SceneGraphSession::documentChanged, this, &PreviewController::sceneNodeChanged);
        connect(m_scene, &SceneGraphSession::stateChanged, this, &PreviewController::sceneNodeChanged);
        connect(m_scene, &SceneGraphSession::clipChanged, this, &PreviewController::sceneNodeChanged);
    }
    selected();
}

void PreviewController::setNodeOutlineColor(const QColor &color)
{
    if (color == m_nodeOutlineColor)
        return;
    m_nodeOutlineColor = color;
    ++m_editor.serial;
    pushView();
    emit nodeOutlineColorChanged();
}

const drift::Clip *PreviewController::sceneGraphClip() const
{
    if (!m_scene || !m_app.isValidClipIndex(m_app.m_selectedTrack, m_app.m_selectedClip))
        return nullptr;
    const drift::Track &track = m_app.project()->tracks().at(m_app.m_selectedTrack);
    const drift::Clip &clip = track.clips.at(m_app.m_selectedClip);
    if (clip.type != drift::ClipType::Procedural || clip.procedural.packageId != m_scene->packageId() || track.hidden
        || !clip.containsTime(m_app.m_playheadUs))
        return nullptr;
    return &clip;
}

PreviewBox PreviewController::selectedNodeBox(QString *note) const
{
    using namespace drift::scenegraph;
    const drift::Clip *clip = sceneGraphClip();
    // Exposed inputs are written to the session's clip, so it has to be this one.
    if (!clip || !m_scene->editable() || m_scene->clipId() != clip->id || m_scene->selection().size() != 1)
        return {};
    const SceneDoc &doc = m_scene->document();
    const SceneNode *node = doc.node(m_scene->selection().constFirst());
    if (!node || node->type != QLatin1String("transform"))
        return {};
    drift::ProceduralClipReport report;
    if (!drift::ProceduralDiagnostics::shared().clip(clip->id.toStdString(), &report) || !report.scene)
        return {};
    if (report.scene->hasCamera) {
        *note = tr("This scene has its own camera, so its nodes are moved in the inspector");
        return {};
    }
    const QSizeF canvas = projectSize();
    const drift::ProceduralNodePlacement placement =
        drift::proceduralNodePlacement(*report.scene, node->id.toStdString(), canvas);
    if (!placement.found)
        return {};

    PreviewBox box = clipFrame(m_app.m_selectedTrack, m_app.m_selectedClip);
    const drift::TransformParent layer = m_app.transformParentFor(m_app.m_selectedTrack);
    const QMatrix4x4 layerWorld = layer.in3d         ? layer.world
                                  : layer.hasParent ? drift::worldParentFromAffine(layer.matrix, canvas)
                                                    : QMatrix4x4();
    box.parentWorld = layerWorld
                      * drift::clipLocalToWorld(QRectF(box.x, box.y, box.width, box.height), box.rotation,
                                                previewBoxPose(box), canvas)
                      * placement.parent;
    bool invertible = false;
    box.parentWorld.inverted(&invertible);
    if (!invertible) // a node after this one flattens it
        return {};

    const QMap<QString, QVariant> clipValues =
        clip->procedural.resolvedAt(clipRelativeUs(*clip, m_app.m_playheadUs)).parameters;
    // The value as it is set: in the clip when exposed, else in the graph.
    const auto valueOf = [&](const char *input) {
        const QString id = QLatin1String(input);
        const QVariantList own = inputValue(*node, *nodeInput(*node, id)).toList();
        std::array<double, 3> out{};
        for (int i = 0; i < 3; ++i) {
            out[size_t(i)] = own.value(i).toDouble();
            const QChar part(u'x' + i);
            for (const ExposedInput &exposed : doc.exposed) {
                if (exposed.node != node->id || exposed.input != id
                    || !(exposed.component.isEmpty() || exposed.component == part))
                    continue;
                const QString key = exposed.component.isEmpty() ? parameterKeys(doc, exposed).value(i) : exposed.key;
                out[size_t(i)] = clipValues.value(key, out[size_t(i)]).toDouble();
            }
        }
        return out;
    };
    // What a wire sets is known from the matrix it made.
    box.moveFixed = isWired(doc, node->id, QStringLiteral("translate"));
    box.rotateFixed = isWired(doc, node->id, QStringLiteral("rotate"));
    box.scaleFixed = isWired(doc, node->id, QStringLiteral("scale"));
    std::array<double, 3> move = valueOf("translate");
    if (box.moveFixed)
        move = {placement.own(0, 3), placement.own(1, 3), placement.own(2, 3)};
    std::array<double, 3> scale = valueOf("scale");
    if (box.scaleFixed) {
        for (int i = 0; i < 3; ++i)
            scale[size_t(i)] = placement.own.column(i).toVector3D().length();
    }
    std::array<double, 3> turn = valueOf("rotate");
    if (box.rotateFixed) {
        QMatrix4x4 rotation;
        for (int i = 0; i < 3; ++i) {
            if (scale[size_t(i)] != 0.0)
                rotation.setColumn(i, placement.own.column(i) / float(scale[size_t(i)]));
        }
        double nearest[3] = {0.0, 0.0, 0.0};
        drift::gizmo::eulerFromMatrix(rotation, nearest, turn.data());
    }

    PreviewBox out;
    out.track = m_app.m_selectedTrack;
    out.clip = m_app.m_selectedClip;
    out.kind = QStringLiteral("sceneNode");
    out.name = node->title;
    out.node = node->id;
    out.canvasWidth = canvas.width();
    out.canvasHeight = canvas.height();
    out.x = move[0] - kNodeRect * 0.5;
    out.y = move[1] - kNodeRect * 0.5;
    out.width = kNodeRect;
    out.height = kNodeRect;
    out.z = move[2];
    out.rotationX = turn[0];
    out.rotationY = turn[1];
    out.rotation = turn[2];
    out.scaleX = scale[0];
    out.scaleY = scale[1];
    out.scaleZ = scale[2];
    out.moveFixed = box.moveFixed;
    out.rotateFixed = box.rotateFixed;
    out.scaleFixed = box.scaleFixed;
    out.layer3d = true;
    out.parent3d = true;
    out.parentWorld = box.parentWorld;

    if (m_gizmoTool == QLatin1String("move") && out.moveFixed)
        *note = tr("A wire sets the position of this node");
    else if (m_gizmoTool == QLatin1String("rotate") && out.rotateFixed)
        *note = tr("A wire sets the rotation of this node");
    else if (m_gizmoTool == QLatin1String("scale") && out.scaleFixed)
        *note = tr("A wire sets the scale of this node");
    else if (placement.severalCopies)
        *note = tr("Shown on the first copy");
    return out;
}

PreviewBox PreviewController::sceneNodeBox(int viewport) const
{
    QString note;
    return viewport == kEditorViewport ? selectedNodeBox(&note) : PreviewBox{};
}

QString PreviewController::sceneNodeNote() const
{
    QString note;
    selectedNodeBox(&note);
    return note;
}

PreviewBox PreviewController::applyNodeDrag(const PreviewBox &start, drift::gizmo::Tool tool,
                                            const drift::gizmo::DragResult &result)
{
    using drift::gizmo::Tool;
    using namespace drift::scenegraph;
    const drift::Clip *clip = sceneGraphClip();
    if (!toolApplies(start, tool) || !clip || m_scene->clipId() != clip->id)
        return start;
    const SceneNode *node = m_scene->document().node(start.node);
    if (!node)
        return start;

    PreviewBox out = start;
    TransformEdit edit;
    EditOptions options;
    if (tool == Tool::Move) {
        const QVector3D from = previewBoxPose(start).pivot(QRectF(start.x, start.y, start.width, start.height));
        const QVector3D to = result.pose.pose3d.pivot(result.pose.rect);
        const double x = start.x + start.width * 0.5;
        const double y = start.y + start.height * 0.5;
        edit.translate = {dragged(x, x + double(to.x() - from.x()), 1e-3), dragged(y, y + double(to.y() - from.y()), 1e-3),
                          dragged(start.z, start.z + double(to.z() - from.z()), 1e-3)};
        out.x = (*edit.translate)[0] - start.width * 0.5;
        out.y = (*edit.translate)[1] - start.height * 0.5;
        out.z = (*edit.translate)[2];
        options.text = tr("Move node");
    } else if (tool == Tool::Rotate) {
        edit.rotate = {dragged(start.rotationX, result.pose.pose3d.rotationX, 1e-3),
                       dragged(start.rotationY, result.pose.pose3d.rotationY, 1e-3),
                       dragged(start.rotation, result.pose.rotation, 1e-3)};
        out.rotationX = (*edit.rotate)[0];
        out.rotationY = (*edit.rotate)[1];
        out.rotation = (*edit.rotate)[2];
        options.text = tr("Rotate node");
    } else {
        // The uniform handle takes z along; there is no handle for z alone.
        const double x = result.pose.rect.width() / start.width;
        const double y = result.pose.rect.height() / start.height;
        const double z = x == y ? x : 1.0;
        edit.scale = {dragged(start.scaleX, start.scaleX * x, 1e-4), dragged(start.scaleY, start.scaleY * y, 1e-4),
                      dragged(start.scaleZ, start.scaleZ * z, 1e-4)};
        out.scaleX = (*edit.scale)[0];
        out.scaleY = (*edit.scale)[1];
        out.scaleZ = (*edit.scale)[2];
        options.text = tr("Scale node");
    }

    m_app.beginImplicitPreviewDrag(options.text);
    if (m_nodeDrag.node.isEmpty())
        m_nodeDrag = {m_scene->packageId(), node->id, node->inputs,
                      QStringLiteral("gizmo.%1.%2").arg(m_nodeDragSerial).arg(node->id)};
    options.mergeKey = m_nodeDrag.key;
    options.wholeDrag = true;
    const EditResult written = m_scene->setTransform(start.node, edit, options);
    if (!written.ok()) {
        if (!m_nodeDrag.refused)
            m_app.setLastMessage(written.message, QStringLiteral("warning"));
        m_nodeDrag.refused = true;
        return start;
    }
    out.amount = result.amount;
    out.amount2 = result.amount2;
    return out;
}

void PreviewController::revertNodeDrag()
{
    using namespace drift::scenegraph;
    const NodeDrag drag = std::exchange(m_nodeDrag, {});
    if (drag.node.isEmpty() || !m_scene || m_scene->packageId() != drag.packageId)
        return;
    SceneOp op;
    op.kind = SceneOp::Kind::Set;
    op.node = drag.node;
    for (const char *input : {"translate", "rotate", "scale"})
        op.inputs.insert(QLatin1String(input), drag.inputs.value(QLatin1String(input))); // null: the default
    // Merged into the drag's step, which then changes nothing and leaves the history.
    (void)m_scene->apply({op}, {{}, drag.key, true});
}

bool PreviewController::pickCamera(double canvasX, double canvasY, double tolerance)
{
    const PreviewBox box = cameraBox(kEditorViewport);
    QMatrix4x4 view;
    if (box.kind.isEmpty() || !viewProjection(&view, kEditorViewport))
        return false;
    const int trackIndex = box.track;
    const int clipIndex = box.clip;
    const drift::SceneCamera3d camera = sceneCamera();
    const QMatrix4x4 c = drift::sceneCameraWorld(camera);
    const float d = float(std::max(1.0, camera.zoom));
    const float hw = float(m_app.m_project.width() * 0.5);
    const float hh = float(m_app.m_project.height() * 0.5);
    const float t = 0.15f;
    QList<QPointF> points;
    for (const QVector3D &local : {QVector3D(0.f, 0.f, 0.f), QVector3D(-hw * t, -hh * t, d * t),
                                   QVector3D(hw * t, -hh * t, d * t), QVector3D(hw * t, hh * t, d * t),
                                   QVector3D(-hw * t, hh * t, d * t)}) {
        const QVector4D h = view.map(QVector4D(c.map(local), 1.f));
        if (h.w() <= 1e-6f)
            return false;
        points.append(QPointF(h.x() / h.w(), h.y() / h.w()));
    }
    // The body as drawn: the eye, the near frame and the four sides between them.
    const QPointF p(canvasX, canvasY);
    bool hit = QLineF(p, points.at(0)).length() <= tolerance
               || QPolygonF({points.at(1), points.at(2), points.at(3), points.at(4)})
                      .containsPoint(p, Qt::OddEvenFill);
    for (int i = 1; i <= 4 && !hit; ++i)
        hit = QPolygonF({points.at(0), points.at(i), points.at(i % 4 + 1)}).containsPoint(p, Qt::OddEvenFill);
    if (!hit)
        return false;
    m_app.selectClip(trackIndex, clipIndex);
    return true;
}

QMatrix4x4 PreviewController::clipPoseMatrix(const PreviewBox &box, double x, double y,
                                                double w, double h, double rotation,
                                                double scaleX, double scaleY, int viewport) const
{
    const QSizeF canvas(box.canvasWidth, box.canvasHeight);
    if (canvas.isEmpty() || scaleX <= 0.0 || scaleY <= 0.0)
        return {};
    QMatrix4x4 m;
    m.scale(float(scaleX), float(scaleY));
    m.translate(float(-x), float(-y));
    QMatrix4x4 view;
    if (boxView(box, &view, viewport)) {
        // Through the camera (or the 3D view), using the same placement the compositor draws
        // with, so the overlay sits exactly on the picture.
        const QTransform parent = box.parent3d ? QTransform() : previewBoxParent(box);
        m *= drift::viewClipLocalToCanvas(view, QRectF(x, y, w, h), rotation, previewBoxPose(box),
                                          parent, !parent.isIdentity(), canvas);
    } else {
        // A parented box, flat or not, is placed through its transform layers too.
        m *= liftHomography(previewBoxParent(box));
        m *= drift::clipLocalToCanvas(QRectF(x, y, w, h), rotation, previewBoxPose(box), canvas);
    }
    m.scale(float(1.0 / scaleX), float(1.0 / scaleY));
    return m;
}

drift::snap::PlacedClip PreviewController::placedClip(const PreviewBox &box, int viewport) const
{
    const double x = box.x;
    const double y = box.y;
    const double w = box.width;
    const double h = box.height;
    const double rotation = box.rotation;
    // The pose matrix is relative to the item's own position, which sits at the rect origin.
    const auto placedAt = [&](double px, double py) {
        QMatrix4x4 m;
        m.translate(float(px), float(py));
        return m * clipPoseMatrix(box, px, py, w, h, rotation, 1.0, 1.0, viewport);
    };
    drift::snap::PlacedClip placed;
    placed.local = placedAt(x, y);
    // Moving the rect is linear in homogeneous coordinates, so a one-pixel step gives the exact
    // per-pixel change of every point.
    const QVector4D origin(0.f, 0.f, 0.f, 1.f);
    const QVector4D at0 = placed.local.map(origin);
    placed.ex = placedAt(x + 1.0, y).map(origin) - at0;
    placed.ey = placedAt(x, y + 1.0).map(origin) - at0;
    placed.size = QSizeF(w, h);
    return placed;
}

drift::PreviewSnapMove PreviewController::snapMove(const PreviewBox &box, double pressX, double pressY,
                                                   double nowX, double nowY, double tolerance, bool snap,
                                                   int viewport, const drift::PreviewSnapOptions &options) const
{
    const drift::snap::PlacedClip placed = placedClip(box, viewport);
    const std::optional<QPointF> delta =
        drift::snap::dragDelta(placed, QPointF(pressX, pressY), QPointF(nowX, nowY));
    if (!delta)
        return {};
    drift::snap::MoveSnap moved{*delta, -1.0, -1.0};
    if (snap) {
        const double w = box.canvasWidth;
        const double h = box.canvasHeight;
        const drift::GuideSnapTargets guides = m_guidesEnabled ? m_app.guideSnapTargets(w, h) : drift::GuideSnapTargets{};
        drift::snap::Targets targets = canvasSnapTargets(w, h, guides);
        addExtraTargets(targets, options);
        // A move locked to one axis must not be pulled off it by the other axis's targets.
        if (options.lock == QLatin1String("x"))
            targets.y.clear();
        else if (options.lock == QLatin1String("y"))
            targets.x.clear();
        if (qAbs(box.rotation) < 0.01) {
            moved = drift::snap::snapMove(placed, *delta, targets, tolerance);
        } else if (box.quad.size() == 4) {
            // A spun box has no edges along the screen axes, so its bounds on screen stand in: the
            // box of its projected corners lines up by edge and centre.
            const drift::manip::RectSnap r = drift::manip::snapRectMove(QPolygonF(box.quad).boundingRect(), *delta,
                                                                        targets, tolerance, false);
            moved = {r.delta, r.guideX, r.guideY};
        }
    }
    return {true, box.x + moved.delta.x(), box.y + moved.delta.y(), moved.guideX, moved.guideY};
}

drift::PreviewSnapResize PreviewController::snapResize(const PreviewBox &box, double width, double height,
                                                       int dxSign, int dySign, bool centrePivot,
                                                       double tolerance, int viewport,
                                                       const drift::PreviewSnapOptions &options) const
{
    drift::PreviewSnapResize out;
    out.width = width;
    out.height = height;
    if (qAbs(box.rotation) >= 0.01)
        return out;
    const drift::snap::PlacedClip placed = placedClip(box, viewport);
    const double cw = box.canvasWidth;
    const double ch = box.canvasHeight;
    const drift::GuideSnapTargets guides = m_guidesEnabled ? m_app.guideSnapTargets(cw, ch) : drift::GuideSnapTargets{};
    drift::snap::Targets targets = canvasSnapTargets(cw, ch, guides);
    addExtraTargets(targets, options);
    // Where the moving edge sits in the grabbed rect's own px, as anchor + scale * size: about
    // the centre it moves half as far, about the opposite edge the whole way.
    const auto axis = [&](int sign, double start, double size, bool horizontal, double *sizeOut,
                          double *guideOut, double *distOut) {
        if (sign == 0)
            return;
        const double scale = centrePivot ? sign * 0.5 : double(sign);
        const double anchor = centrePivot ? start / 2.0 : (sign < 0 ? start : 0.0);
        if (const auto snapped = drift::snap::snapEdge(placed, horizontal, anchor, scale, size,
                                                       targets, tolerance)) {
            *sizeOut = snapped->size;
            *guideOut = snapped->guide;
            *distOut = snapped->distance;
        }
    };
    axis(dxSign, placed.size.width(), width, true, &out.width, &out.guideX, &out.distX);
    axis(dySign, placed.size.height(), height, false, &out.height, &out.guideY, &out.distY);
    return out;
}

PreviewBox PreviewController::clipAtCanvasPoint(double canvasX, double canvasY, int viewport) const
{
    // previewClipsAtPlayhead lists the top track first, so the first hit is the one on top.
    for (const PreviewBox &box : clipsAtPlayhead(viewport)) {
        // A transform layer's box is the group's frame, not something drawn: picking through it
        // reaches the clips it moves.
        if (box.kind != QLatin1String("transform") && canvasBoxContains(box, QPointF(canvasX, canvasY)))
            return box;
    }
    return {};
}

bool PreviewController::canvasBoxContains(const PreviewBox &box, const QPointF &point) const
{
    // With a camera the box is already projected into canvas space by previewClipsAtPlayhead,
    // parents and all, so the pointer is tested against those corners directly rather than
    // being mapped back into the clip's own frame — there is no flat frame left to map into.
    if (box.cameraActive)
        return box.quad.size() == 4 && QPolygonF(box.quad).containsPoint(point, Qt::OddEvenFill);
    const QPointF local = mapToClipSpace(box, point.x(), point.y());
    const double x = box.x;
    const double y = box.y;
    const double w = box.width;
    const double h = box.height;
    const drift::ClipPose3d pose = previewBoxPose(box);
    if (pose.isActive()) {
        const QPolygonF quad = drift::projectedClipQuad(QRectF(x, y, w, h), box.rotation, pose,
                                                        QSizeF(box.canvasWidth, box.canvasHeight));
        return quad.containsPoint(local, Qt::OddEvenFill);
    }
    const double radians = qDegreesToRadians(box.rotation);
    // Into the box's own frame: undo its rotation about its centre.
    const double dx = local.x() - (x + w / 2.0);
    const double dy = local.y() - (y + h / 2.0);
    const double lx = dx * std::cos(-radians) - dy * std::sin(-radians);
    const double ly = dx * std::sin(-radians) + dy * std::cos(-radians);
    return qAbs(lx) <= w / 2.0 && qAbs(ly) <= h / 2.0;
}

PreviewBox PreviewController::selectCanvasClip(const QPointF &canvasPoint, int viewport, bool additive,
                                               bool doubleTap)
{
    QList<PreviewBox> hits;
    PreviewBox layer;
    for (const PreviewBox &box : clipsAtPlayhead(viewport)) {
        if (m_app.trackLocked(box.track) || !canvasBoxContains(box, canvasPoint))
            continue;
        // A layer's frame is picked through to the clips it moves, and only taken when no clip is
        // under the point: its frame is otherwise empty canvas, and the layer is still selectable.
        if (box.kind == QLatin1String("transform")) {
            if (layer.track < 0)
                layer = box;
            continue;
        }
        hits.append(box);
    }
    if (hits.isEmpty() && layer.track >= 0)
        hits.append(layer);
    if (hits.isEmpty()) {
        if (!additive)
            m_app.clearSelection();
        return {};
    }

    PreviewBox hit = hits.constFirst();
    if (additive) {
        if (m_app.selectionContains(hit.track, hit.clip)) {
            QList<ClipRefView> selection = m_app.selection();
            selection.removeIf([&hit](const ClipRefView &ref) { return ref.track == hit.track && ref.clip == hit.clip; });
            m_app.setSelection(selection);
        } else {
            m_app.addToSelection(hit.track, hit.clip);
        }
        return hit;
    }

    if (!doubleTap) {
        for (qsizetype i = 0; i < hits.size(); ++i) {
            if (hits.at(i).track == m_app.selectedTrack() && hits.at(i).clip == m_app.selectedClip()) {
                hit = hits.at((i + 1) % hits.size());
                break;
            }
        }
    }
    m_app.selectClip(hit.track, hit.clip);
    return hit;
}

drift::PreviewDropPlan PreviewController::planDrop(const QString &kind, const QString &payload,
                                                   double canvasX, double canvasY) const
{
    const auto reject = [](const QString &message = QString()) {
        drift::PreviewDropPlan plan;
        plan.message = message;
        return plan;
    };
    const auto canvas = [] {
        drift::PreviewDropPlan plan;
        plan.accepted = true;
        plan.mode = QStringLiteral("canvas");
        return plan;
    };
    if (kind == QLatin1String("transition"))
        return reject();
    if (kind == QLatin1String("audioEffect"))
        return reject(AppController::tr("Audio effects go on the timeline."));
    if (kind == QLatin1String("media")) {
        const drift::MediaAsset *asset =
            m_app.m_assetLibrary ? m_app.m_project.asset(m_app.m_assetLibrary->assetIdAt(payload.toInt())) : nullptr;
        if (!asset)
            return reject();
        if (asset->kind == drift::MediaKind::Audio)
            return reject(AppController::tr("Audio goes on the timeline."));
        return canvas();
    }
    if (placeableClipType(kind))
        return canvas();
    if (isClipTargetedKind(kind)) {
        const PreviewBox box = clipAtCanvasPoint(canvasX, canvasY);
        if (box.track < 0)
            return reject(AppController::tr("Drop that onto a clip in the preview."));
        return {true, QStringLiteral("clip"), QString(), box.track, box.clip,
                box.x, box.y, box.width, box.height, box.rotation};
    }
    return reject();
}

drift::PreviewDropPlan PreviewController::dropAsset(const QString &kind, const QString &payload,
                                                    const QString &label, double canvasX, double canvasY)
{
    // Lands at the playhead, so the playhead has to hold still for it.
    if (m_app.m_playing)
        m_app.setPlaying(false);

    const drift::PreviewDropPlan plan = planDrop(kind, payload, canvasX, canvasY);
    // A refusal's message is the caller's to show: it knows whether a toast fits.
    if (!plan.accepted)
        return plan;
    const double at = drift::usToSeconds(m_app.m_playheadUs);

    if (plan.mode == QLatin1String("clip")) {
        const int track = plan.track;
        const int clip = plan.clip;
        if (kind == QLatin1String("effect"))
            m_app.addEffect(track, clip, payload);
        else if (kind == QLatin1String("template"))
            m_app.applyEffectTemplate(track, clip, payload);
        else if (kind == QLatin1String("effectStack"))
            m_app.applyEffectPreset(track, clip, payload);
        else if (kind == QLatin1String("mask"))
            m_app.addMaskToClip(track, clip, payload);
        if (kind != QLatin1String("effect") && kind != QLatin1String("mask"))
            m_app.selectClip(track, clip);
        return plan;
    }

    if (kind == QLatin1String("media")) {
        m_app.addClipFromAssetOnNewTrackAt(payload.toInt(), 0, at);
        return plan;
    }

    // Overlays land on top, centred where they were dropped: the add and the placement are one
    // edit, so a single undo removes the clip rather than first moving it back to the default.
    // A generator fills the frame, so it keeps its canvas-centred layout.
    m_app.mcp()->beginBatch();
    if (kind == QLatin1String("shape"))
        m_app.addShapeClipAt(payload, -1, at);
    else if (kind == QLatin1String("generator"))
        m_app.addGeneratorClip(payload, -1, at);
    else if (kind == QLatin1String("sticker"))
        m_app.addStickerClip(payload, at, -1);
    else if (kind == QLatin1String("emoji"))
        m_app.addEmojiClip(payload, label, at, -1);
    else if (kind == QLatin1String("textStyle"))
        m_app.addTextClip(QString(), at, payload, -1);
    else if (kind == QLatin1String("adjustment"))
        m_app.addAdjustmentClipAt(-1, at);
    if (kind != QLatin1String("adjustment") && kind != QLatin1String("generator")
        && m_app.m_selectedTrack >= 0
        && m_app.m_selectedTrack < m_app.m_project.tracks().size()
        && m_app.m_selectedClip >= 0 && m_app.m_selectedClip < m_app.m_project.tracks().at(m_app.m_selectedTrack).clips.size()) {
        drift::Clip &added = m_app.m_project.tracks()[m_app.m_selectedTrack].clips[m_app.m_selectedClip];
        added.positionX = {};
        added.positionY = {};
        added.positionX.setStaticValue(qBound(0.0, canvasX, double(m_app.m_project.width())));
        added.positionY.setStaticValue(qBound(0.0, canvasY, double(m_app.m_project.height())));
    }
    m_app.mcp()->endBatch(AppController::tr("Add to preview"), true);
    return plan;
}

namespace {
bool hasTextPaddingGuide(const drift::TextStyle &style)
{
    const QMarginsF padding = style.boxPaddingInsets();
    return style.boxEnabled && !padding.isNull();
}

QRectF textPaddingGuide(const FrameCompositor::TextEditGeometry &geometry)
{
    return geometry.set ? geometry.set->ink.translated(
        geometry.layoutRect.topLeft() - geometry.boundsRect.topLeft()) : QRectF{};
}
}

QRectF PreviewController::textPaddingGuideAtPlayhead(int trackIndex, int clipIndex) const
{
    if (!m_app.isValidClipIndex(trackIndex, clipIndex))
        return {};
    const auto &project = m_app.m_project;
    const drift::Clip &clip = project.tracks().at(trackIndex).clips.at(clipIndex);
    if (clip.type != drift::ClipType::Text)
        return {};
    const auto relative = m_app.m_playheadUs - clip.timelineStart;
    const drift::TextStyle style = clip.textStyle.isAnimated()
        ? clip.textStyle.resolvedAt(relative) : clip.textStyle;
    if (!hasTextPaddingGuide(style))
        return {};
    const QString &text = clip.textContent.isEmpty() ? clip.name : clip.textContent;
    return textPaddingGuide(FrameCompositor::textEditGeometry(
        clip, text, m_app.m_playheadUs, project.width(), project.height(), 1.0));
}

double PreviewController::textFontDisplayScale(int trackIndex, int clipIndex, double atSeconds) const
{
    if (!m_app.isValidClipIndex(trackIndex, clipIndex))
        return 1.0;
    const auto &project = m_app.m_project;
    const drift::Clip &clip = project.tracks().at(trackIndex).clips.at(clipIndex);
    if (clip.type != drift::ClipType::Text)
        return 1.0;
    const auto relative = drift::secondsToUs(atSeconds) - clip.timelineStart;
    const drift::ClipLayout layout = drift::clipLayoutAt(
        clip, relative, QSizeF(project.width(), project.height()));
    // The text compositor scales glyphs by the smaller absolute transform axis.
    return qMax(1e-6, qMin(qAbs(layout.scaleX), qAbs(layout.scaleY)));
}

QList<PreviewBox> PreviewController::clipsAtPlayhead(int viewport) const
{
    QList<PreviewBox> out;
    const int canvasWidth = m_app.m_project.width();
    const int canvasHeight = m_app.m_project.height();
    if (canvasWidth <= 0 || canvasHeight <= 0)
        return out;

    const QList<drift::Track> &tracks = m_app.m_project.tracks();
    const QList<drift::TransformParent> parents =
        drift::transformParentsAt(m_app.m_project, m_app.m_playheadUs, 1.0);
    const bool mode3d = viewport == kEditorViewport;
    for (int trackIndex = 0; trackIndex < tracks.size(); ++trackIndex) {
        const drift::Track &track = tracks.at(trackIndex);
        if (track.hidden)
            continue;
        if (track.type != drift::TrackType::Video && track.type != drift::TrackType::Shape
            && track.type != drift::TrackType::Text && track.type != drift::TrackType::Subtitle
            && !track.isTransformLayer())
            continue;
        const drift::TransformParent parent =
            parents.isEmpty() ? drift::TransformParent{} : parents.at(trackIndex);
        QList<drift::PreviewParentRef> parentChain;
        for (const int layer : drift::transformLayersCovering(tracks, trackIndex)) {
            for (int c = 0; c < tracks.at(layer).clips.size(); ++c) {
                const drift::Clip &candidate = tracks.at(layer).clips.at(c);
                if (tracks.at(layer).hidden || !candidate.containsTime(m_app.m_playheadUs))
                    continue;
                parentChain.prepend({layer, c, candidate.name});
            }
        }
        const QList<double> parentMatrix = transformToDoubles(parent.matrix);
        QString parentSig;
        if (parent.hasParent) {
            for (const double v : parentMatrix)
                parentSig += QString::number(v, 'g', 6) + QLatin1Char(',');
        }
        parentSig += QString::number(parent.opacity, 'g', 4);

        for (int clipIndex = 0; clipIndex < track.clips.size(); ++clipIndex) {
            const drift::Clip &clip = track.clips.at(clipIndex);
            if (!clip.containsTime(m_app.m_playheadUs) || !clipAcceptsPreviewTransform(clip))
                continue;

            const drift::TimeUs relative = m_app.m_playheadUs - clip.timelineStart;

            const bool isTransform = track.isTransformLayer();
            int childCount = 0;
            if (isTransform) {
                for (const int t : drift::transformSpanTrackIndexes(tracks, trackIndex)) {
                    if (tracks.at(t).hidden)
                        continue;
                    for (const drift::Clip &child : tracks.at(t).clips)
                        childCount += child.containsTime(m_app.m_playheadUs) ? 1 : 0;
                }
            }
            PreviewBox entry;
            entry.track = trackIndex;
            entry.clip = clipIndex;
            entry.ignoreCamera = clip.ignoreCamera;
            // What the compositor draws with depth of its own.
            entry.parent3d = parent.in3d
                && (clip.type == drift::ClipType::Model3d || clip.type == drift::ClipType::Procedural
                    || (clip.type == drift::ClipType::Text && clip.textStyle.solid3d.enabled));
            entry.kind = isTransform ? QStringLiteral("transform") : drift::clipTypeToString(clip.type);
            entry.childCount = childCount;
            entry.parentActive = parent.hasParent;
            entry.parentAffine = parent.matrix.isAffine();
            entry.parent = parentMatrix;
            entry.parentMatrix = liftHomography(parent.matrix);
            entry.parentOpacity = parent.opacity;
            entry.parentSig = parentSig;
            entry.parents = parentChain;
            entry.name = clip.name;
            entry.pixelSize = clip.textStyle.pixelSize;
            entry.layer3d = clip.layer3d;
            entry.canvasWidth = canvasWidth;
            entry.canvasHeight = canvasHeight;
            insertBoxLayout(entry, clip, relative, QSizeF(canvasWidth, canvasHeight));
            if (clip.type == drift::ClipType::Text) {
                entry.textLayoutMode = drift::textLayoutModeToString(clip.textLayoutMode);
                const drift::TextStyle style = clip.textStyle.isAnimated()
                    ? clip.textStyle.resolvedAt(relative) : clip.textStyle;
                const bool autoBox = clip.textLayoutMode != drift::TextLayoutMode::FixedBox;
                const bool guide = trackIndex == m_app.selectedTrack() && clipIndex == m_app.selectedClip()
                    && hasTextPaddingGuide(style);
                if (autoBox || guide) {
                    const auto geometry = m_app.textGeometryAtPlayhead(clip);
                    if (autoBox) {
                        entry.x = geometry.boundsRect.x();
                        entry.width = geometry.boundsRect.width();
                        entry.frameW = geometry.boundsRect.width() / qMax(1e-6, qAbs(entry.scaleX));
                        entry.y = geometry.boundsRect.y();
                        entry.height = geometry.boundsRect.height();
                        entry.frameH = geometry.boundsRect.height() / qMax(1e-6, qAbs(entry.scaleY));
                    }
                    if (guide)
                        entry.textInkGuide = textPaddingGuide(geometry);
                }
            }
            insertBoxPose(entry, clip, relative, canvasHeight);
            if (clip.type == drift::ClipType::Procedural) {
                // The scene last built for the clip, as the selection's guide box uses. A script
                // with its own camera is a flat picture, so it keeps the rect.
                drift::ProceduralClipReport report;
                if (drift::ProceduralDiagnostics::shared().clip(clip.id.toStdString(), &report) && report.scene
                    && report.scene->hasCamera) {
                    entry.parent3d = false;
                    entry.ignoreCamera = true;
                } else if (report.scene && report.scene->aabbValid) {
                    const auto &lo = report.scene->aabbMin;
                    const auto &hi = report.scene->aabbMax;
                    entry.hasBoundsCentre = true;
                    entry.boundsCentreX = (lo[0] + hi[0]) * 0.5;
                    entry.boundsCentreY = (lo[1] + hi[1]) * 0.5;
                    entry.boundsCentreZ = (lo[2] + hi[2]) * 0.5;
                }
            }
            if (entry.parent3d) {
                entry.parentWorld = parent.world;
                entry.parentEyeView = parent.eyeView;
            }
            QMatrix4x4 view;
            const bool throughView = boxView(entry, &view, viewport);
            // Where the box lands on screen, through its own pose, every parent and the camera.
            {
                const QRectF rect(entry.x, entry.y, entry.width, entry.height);
                const double spin = entry.rotation;
                const drift::ClipPose3d pose = previewBoxPose(entry);
                QMatrix4x4 placed;
                if (throughView) {
                    placed = drift::viewQuadToCanvas(view, rect, spin, false, false, pose,
                                                     parent.matrix, parent.hasParent && !entry.parent3d,
                                                     QSizeF(canvasWidth, canvasHeight));
                } else {
                    const QMatrix4x4 quadMatrix =
                        pose.isActive() ? drift::clipQuadToCanvas(rect, spin, false, false, pose,
                                                                  QSizeF(canvasWidth, canvasHeight))
                                        : drift::flatQuadToCanvas(rect, spin, false, false);
                    placed = parent.hasParent
                                 ? drift::parentedQuadToCanvas(parent.matrix, quadMatrix)
                                 : quadMatrix;
                }
                const QPolygonF quad = drift::projectedQuad(placed);
                // The 3D view can look past a clip or stand inside it; a box partly behind the eye
                // has no outline to draw.
                if (mode3d && quad.isEmpty())
                    continue;
                entry.quad = QList<QPointF>(quad.begin(), quad.end());
            }
            // The overlay reads this to take its 3D drawing path: under a camera the box is drawn
            // and dragged through the camera's projection rather than straight onto the canvas.
            entry.cameraActive = throughView;
            out.append(entry);
        }
    }
    return out;
}

void PreviewController::setCanvasCropMode(bool active)
{
    if (m_canvasCropMode == active)
        return;
    m_canvasCropMode = active;
    if (active && m_clipCropMode) {
        m_clipCropMode = false;
        emit clipCropModeChanged();
    }
    // Both modes claim the preview's grips and pointer, so entering one leaves the other.
    if (active && m_maskEditMode) {
        m_maskEditMode = false;
        emit maskEditModeChanged();
    }
    if (active) {
        setGuideEditSetId(QString());
        setMaskingTool(QString());
        setShapePathMode(QString());
    }
    emit canvasCropModeChanged();
}

void PreviewController::setClipCropMode(bool active)
{
    if (m_clipCropMode == active)
        return;
    m_clipCropMode = active;
    if (active && m_canvasCropMode) {
        m_canvasCropMode = false;
        emit canvasCropModeChanged();
    }
    if (active) {
        if (m_maskEditMode) {
            m_maskEditMode = false;
            emit maskEditModeChanged();
        }
        setGuideEditSetId(QString());
        setMaskingTool(QString());
        setShapePathMode(QString());
    }
    emit clipCropModeChanged();
}

bool PreviewController::maskEditActive() const
{
    if (m_maskEditMode)
        return true;
    // Selecting a mask clip on a lane is itself the request to edit it — asking the user to then
    // find a toolbar toggle would make the handles undiscoverable.
    if (m_app.m_selectedTrack < 0 || m_app.m_selectedTrack >= m_app.m_project.tracks().size())
        return false;
    const drift::Track &track = m_app.m_project.tracks().at(m_app.m_selectedTrack);
    if (m_app.m_selectedClip < 0 || m_app.m_selectedClip >= track.clips.size())
        return false;
    const drift::Clip &clip = track.clips.at(m_app.m_selectedClip);
    if (clip.type != drift::ClipType::Adjustment)
        return false;
    // A standalone effects layer carries one mask that scopes where its chain lands; selecting it
    // in the Masking workspace is the same request to edit that mask.
    return clip.adjustmentKind == drift::AdjustmentKind::Mask
           || (clip.adjustmentKind == drift::AdjustmentKind::VideoEffects && clip.mask.contributes()
               && !track.isAdjustmentLane());
}

void PreviewController::setMaskingTool(const QString &tool)
{
    const QString normalized = tool == QLatin1String("rect") || tool == QLatin1String("ellipse")
                                       || tool == QLatin1String("polygon") || tool == QLatin1String("brush")
                                       || tool == QLatin1String("ai") || tool == QLatin1String("tracker")
                                       || tool == QLatin1String("lasso") || tool == QLatin1String("scissors")
                                       || tool == QLatin1String("wand")
                                   ? tool
                                   : QString();
    if (m_maskingTool == normalized)
        return;
    m_maskingTool = normalized;
    if (!normalized.isEmpty())
        setShapePathMode(QString());
    emit maskingToolChanged();
    updateActiveTool();
}

void PreviewController::setMaskViewMode(const QString &mode)
{
    const QString normalized = mode == QLatin1String("overlay") || mode == QLatin1String("matte")
                                   ? mode
                                   : QStringLiteral("off");
    if (m_maskViewMode == normalized)
        return;
    m_maskViewMode = normalized;
    pushMaskView();
    emit maskViewModeChanged();
}

void PreviewController::pushMaskView()
{
    FrameCompositor::RenderOptions::MaskView view;
    if (m_maskViewMode != QLatin1String("off") && m_app.isValidClipIndex(m_app.m_selectedTrack, m_app.m_selectedClip)) {
        const drift::Track &track = m_app.m_project.tracks().at(m_app.m_selectedTrack);
        const drift::Clip &selected = track.clips.at(m_app.m_selectedClip);
        // Same resolution as maskEditorState: a mask in a lane acts on the parent track's clip
        // under the playhead. A standalone mask adjustment has no media behind it to show.
        if (selected.type != drift::ClipType::Adjustment) {
            view.clipId = selected.id;
        } else if (selected.adjustmentKind == drift::AdjustmentKind::Mask && track.isAdjustmentLane()) {
            const int parent = drift::adjustmentLaneParentIndex(m_app.m_project, m_app.m_selectedTrack);
            if (parent >= 0) {
                for (const drift::Clip &clip : m_app.m_project.tracks().at(parent).clips) {
                    if (clip.type != drift::ClipType::Adjustment && clip.containsTime(m_app.m_playheadUs)) {
                        view.clipId = clip.id;
                        break;
                    }
                }
            }
        }
        if (!view.clipId.isEmpty())
            view.mode = m_maskViewMode == QLatin1String("matte") ? MaskViewMode::Matte : MaskViewMode::Overlay;
    }
    m_app.m_playback.setMaskView(view);
}

bool PreviewController::selectionIsPathShape() const
{
    if (!m_app.isValidClipIndex(m_app.m_selectedTrack, m_app.m_selectedClip))
        return false;
    const drift::Clip &clip = m_app.m_project.tracks().at(m_app.m_selectedTrack).clips.at(m_app.m_selectedClip);
    return clip.type == drift::ClipType::Shape && clip.shapeStyle.kind == drift::ShapeKind::Path;
}

void PreviewController::setShapePathMode(const QString &mode)
{
    const QString normalized = mode == QLatin1String("draw") || (mode == QLatin1String("edit") && selectionIsPathShape())
                                   ? mode
                                   : QString();
    if (m_shapePathMode == normalized)
        return;
    m_shapePathMode = normalized;
    if (!normalized.isEmpty()) {
        setCanvasCropMode(false);
        setClipCropMode(false);
        setMaskEditMode(false);
        setGuideEditSetId(QString());
        setMaskingTool(QString());
    }
    emit shapePathModeChanged();
}

void PreviewController::setMaskEditMode(bool active)
{
    if (m_maskEditMode == active)
        return;
    m_maskEditMode = active;
    if (active && m_canvasCropMode) {
        m_canvasCropMode = false;
        emit canvasCropModeChanged();
    }
    if (active) {
        setGuideEditSetId(QString());
        setShapePathMode(QString());
    }
    emit maskEditModeChanged();
}

void PreviewController::applyGroupTransform(const QList<PreviewBox> &startBoxes, double pivotX,
                                            double pivotY, double scaleX, double scaleY,
                                            double rotationDeg, double dx, double dy)
{
    const double rad = rotationDeg * M_PI / 180.0;
    const double cs = std::cos(rad);
    const double sn = std::sin(rad);
    const bool scaled = scaleX != 1.0 || scaleY != 1.0;
    for (const PreviewBox &box : startBoxes) {
        const int trackIndex = box.track;
        const int clipIndex = box.clip;
        const QPointF c = mapFromClipSpace(box, box.positionX, box.positionY);
        const double rx = (c.x() - pivotX) * scaleX;
        const double ry = (c.y() - pivotY) * scaleY;
        const QPointF moved(pivotX + cs * rx - sn * ry + dx, pivotY + sn * rx + cs * ry + dy);
        const QPointF local = mapToClipSpace(box, moved.x(), moved.y());
        if (scaled) {
            m_app.previewSetClipPlacement(trackIndex, clipIndex, local.x(), local.y(),
                                          box.scaleX * std::abs(scaleX), box.scaleY * std::abs(scaleY));
        } else {
            m_app.previewSetClipPosition(trackIndex, clipIndex, local.x(), local.y());
        }
        if (rotationDeg != 0.0)
            m_app.previewSetClipRotation(trackIndex, clipIndex, box.rotation + rotationDeg);
    }
}

QPointF PreviewController::mapToClipSpace(const PreviewBox &box, double x, double y) const
{
    bool invertible = false;
    const QTransform inverse = previewBoxParent(box).inverted(&invertible);
    return invertible ? inverse.map(QPointF(x, y)) : QPointF(x, y);
}

QPointF PreviewController::mapFromClipSpace(const PreviewBox &box, double x, double y) const
{
    return previewBoxParent(box).map(QPointF(x, y));
}

QMatrix4x4 PreviewController::parentOverlayMatrix(const PreviewBox &box, double scale) const
{
    if (scale <= 0.0)
        return {};
    QMatrix4x4 m;
    m.scale(float(scale), float(scale));
    m *= liftHomography(previewBoxParent(box));
    m.scale(float(1.0 / scale), float(1.0 / scale));
    return m;
}

drift::DepthEditorState PreviewController::depthEffectEditorState() const
{
    drift::DepthEditorState out;
    // The effect stack of a media clip lives on the adjustment pinned to it, and the depth on the
    // media clip itself: resolve both from whichever of the two is selected.
    const drift::ClipRef source = m_app.sourceClipRef(m_app.m_selectedTrack, m_app.m_selectedClip);
    if (source.trackIndex < 0 || source.trackIndex >= m_app.m_project.tracks().size())
        return out;
    const drift::Track &track = m_app.m_project.tracks().at(source.trackIndex);
    if (source.clipIndex < 0 || source.clipIndex >= track.clips.size())
        return out;
    const drift::Clip &media = track.clips.at(source.clipIndex);
    // A standalone adjustment has no depth of its own, and a clip off the playhead has no pixels
    // on screen to put handles against.
    if (media.type == drift::ClipType::Adjustment || !media.containsTime(m_app.m_playheadUs))
        return out;
    const drift::Clip *host =
        m_app.effectHostClip(source.trackIndex, source.clipIndex, drift::AdjustmentKind::VideoEffects);
    const drift::Clip &stack = host ? *host : media;

    // One handle per enabled Relight light and per Depth of Field focus point, in stack order.
    bool anyEffect = false;
    const drift::TimeUs relative = m_app.m_playheadUs - stack.timelineStart;
    for (int i = 0; i < stack.effects.size(); ++i) {
        const drift::Effect &effect = stack.effects.at(i);
        if (!effect.enabled)
            continue;
        const bool relight = effect.catalogId == QLatin1String("depth.relight");
        if (!relight && effect.catalogId != QLatin1String("depth.focus"))
            continue;
        const EffectPresetEntry *def = effectDefForId(effect.catalogId);
        if (!def)
            continue;
        anyEffect = true;
        const QMap<QString, QVariant> params =
            resolvedEffectParameters(effect.resolvedAt(relative), *def);
        if (!relight) {
            drift::DepthEffectHandle focus;
            focus.kind = QStringLiteral("focus");
            focus.effect = i;
            focus.x = params.value(QStringLiteral("focusX")).toDouble();
            focus.y = params.value(QStringLiteral("focusY")).toDouble();
            focus.follow = params.value(QStringLiteral("autoFocus")).toBool();
            out.handles.append(focus);
            continue;
        }
        for (int n = 1; n <= 4; ++n) {
            const QString k = QStringLiteral("light%1_").arg(n);
            if (!params.value(k + QStringLiteral("enabled")).toBool())
                continue;
            drift::DepthEffectHandle light;
            light.kind = QStringLiteral("light");
            light.effect = i;
            light.light = n;
            light.x = params.value(k + QStringLiteral("x")).toDouble();
            light.y = params.value(k + QStringLiteral("y")).toDouble();
            light.z = params.value(k + QStringLiteral("z")).toDouble();
            light.color = params.value(k + QStringLiteral("color")).toString();
            const QVariant cone = params.value(k + QStringLiteral("cone"));
            light.spot = cone.isValid() && cone.toDouble() < 179.5;
            light.aimX = params.value(k + QStringLiteral("aimX"), 0.5).toDouble();
            light.aimY = params.value(k + QStringLiteral("aimY"), 0.5).toDouble();
            out.handles.append(light);
        }
    }
    if (!anyEffect)
        return out;

    // Effect coordinates are normalized to the clip's own frame, the same frame masks use.
    const drift::TimeUs clipRelative = m_app.m_playheadUs - media.timelineStart;
    out.frame.hasFrame = true;
    out.frame.canvasWidth = m_app.m_project.width();
    out.frame.canvasHeight = m_app.m_project.height();
    insertBoxLayout(out.frame, media, clipRelative, QSizeF(m_app.m_project.width(), m_app.m_project.height()));
    insertBoxPose(out.frame, media, clipRelative, m_app.m_project.height());
    out.hasDepth = !media.depthPath.isEmpty();
    return out;
}

struct PreviewController::SelectedRelief
{
    drift::ReliefPlacement placement;
    std::shared_ptr<const drift::DepthFrame> frame;
    // The stack's effects resolved at the playhead, at the indices the inspector writes through.
    QList<drift::Effect> effects;
    QMatrix4x4 view;
};

bool PreviewController::selectedRelief(SelectedRelief *out, int viewport) const
{
    if (viewport != kEditorViewport)
        return false;
    // Resolved as depthEffectEditorState does: the stack may sit on a pinned adjustment, the depth
    // on the media clip under it.
    const drift::ClipRef source = m_app.sourceClipRef(m_app.m_selectedTrack, m_app.m_selectedClip);
    if (source.trackIndex < 0 || source.trackIndex >= m_app.m_project.tracks().size())
        return false;
    const drift::Track &track = m_app.m_project.tracks().at(source.trackIndex);
    if (source.clipIndex < 0 || source.clipIndex >= track.clips.size())
        return false;
    const drift::Clip &media = track.clips.at(source.clipIndex);
    if (media.type == drift::ClipType::Adjustment || !media.containsTime(m_app.m_playheadUs)
        || media.depthPath.isEmpty()) {
        return false;
    }
    const auto sidecar = drift::loadDepthSidecarCached(media.depthPath);
    if (!sidecar)
        return false;
    out->frame = sidecar->frameAt(media.timelineToSourceUs(m_app.m_playheadUs));
    if (!out->frame)
        return false;
    const drift::Clip *host =
        m_app.effectHostClip(source.trackIndex, source.clipIndex, drift::AdjustmentKind::VideoEffects);
    const drift::Clip &stack = host ? *host : media;
    for (const drift::Effect &effect : stack.effects)
        out->effects.append(effect.resolvedAt(m_app.m_playheadUs - stack.timelineStart));

    const QSizeF canvas(m_app.m_project.width(), m_app.m_project.height());
    const drift::TimeUs relative = m_app.m_playheadUs - media.timelineStart;
    const QRectF rect = drift::clipPlacementAt(media, relative, 1.0, canvas).rect;
    if (rect.width() < 1.0 || rect.height() < 1.0)
        return false;
    const drift::ClipPose3d pose = drift::clipPoseAt(media, relative, 1.0, canvas.height());
    out->placement.quadToWorld = drift::clipQuadToWorld(rect, clipTransformValue(media.rotation, relative, 0.0),
                                                        media.flipH, media.flipV, pose, canvas);
    const QList<drift::TransformParent> parents =
        drift::transformParentsAt(m_app.m_project, m_app.m_playheadUs, 1.0);
    if (!parents.isEmpty() && parents.at(source.trackIndex).hasParent) {
        // A tilted transform layer flattens the clip into a picture; the compositor draws no relief.
        const QTransform &parent = parents.at(source.trackIndex).matrix;
        if (!parent.isAffine())
            return false;
        out->placement.quadToWorld = drift::worldParentFromAffine(parent, canvas) * out->placement.quadToWorld;
    }
    out->placement.aspect = rect.width() / rect.height();
    out->placement.heightPx = rect.height();
    return viewProjection(&out->view, viewport);
}

struct PreviewController::SelectedModelLights
{
    drift::ModelLightFrame frame;
    // The clip's own world to the world its transform layers put it in.
    QMatrix4x4 parent;
    drift::Model3dSource source; // resolved at the playhead
    QMatrix4x4 view;

    QVector3D lightWorld(const drift::ModelLight &light) const
    {
        return parent.map(frame.toWorld(QVector3D(float(light.x), float(light.y), float(light.z))));
    }
};

bool PreviewController::selectedModelLights(SelectedModelLights *out, int viewport) const
{
    if (viewport != kEditorViewport || !m_app.isValidClipIndex(m_app.m_selectedTrack, m_app.m_selectedClip))
        return false;
    const drift::Clip &clip = m_app.m_project.tracks().at(m_app.m_selectedTrack).clips.at(m_app.m_selectedClip);
    if (clip.type != drift::ClipType::Model3d || !clip.containsTime(m_app.m_playheadUs))
        return false;
    const QSizeF canvas(m_app.m_project.width(), m_app.m_project.height());
    const drift::TimeUs relative = m_app.m_playheadUs - clip.timelineStart;
    const QRectF rect = drift::clipPlacementAt(clip, relative, 1.0, canvas).rect;
    if (rect.width() < 1.0 || rect.height() < 1.0)
        return false;
    out->frame = drift::modelLightFrame(rect, drift::clipPoseAt(clip, relative, 1.0, canvas.height()), canvas);
    const QList<drift::TransformParent> parents =
        drift::transformParentsAt(m_app.m_project, m_app.m_playheadUs, 1.0);
    if (!parents.isEmpty())
        out->parent = parents.at(m_app.m_selectedTrack).world;
    out->source = clip.model3d.resolvedAt(relative);
    return viewProjection(&out->view, viewport);
}

namespace {

bool projectToCanvas(const QMatrix4x4 &view, const QVector3D &world, QPointF *canvas)
{
    const QVector4D h = view.map(QVector4D(world, 1.f));
    if (h.w() <= 1e-6f)
        return false;
    *canvas = QPointF(h.x() / h.w(), h.y() / h.w());
    return true;
}

// Canvas (x, y) taken back into the world at the depth `world` already has in the view: a point
// dragged there slides across the screen the way Blender's grab does, and an orbit is what moves
// it nearer or farther.
bool unprojectAtDepth(const QMatrix4x4 &view, const QVector3D &world, double canvasX, double canvasY,
                      QVector3D *out)
{
    const QVector4D h = view.map(QVector4D(world, 1.f));
    bool invertible = false;
    const QMatrix4x4 inverse = view.inverted(&invertible);
    if (h.w() <= 1e-6f || !invertible)
        return false;
    const QVector4D moved = inverse.map(QVector4D(float(canvasX) * h.w(), float(canvasY) * h.w(), h.z(), h.w()));
    if (std::abs(moved.w()) < 1e-9f)
        return false;
    *out = moved.toVector3DAffine();
    return true;
}

// Two world points on the ray through canvas (x, y).
bool canvasRay(const QMatrix4x4 &view, double canvasX, double canvasY, QVector3D *nearPoint, QVector3D *farPoint)
{
    bool invertible = false;
    const QMatrix4x4 inverse = view.inverted(&invertible);
    if (!invertible)
        return false;
    const QVector4D a = inverse.map(QVector4D(float(canvasX), float(canvasY), -1.f, 1.f));
    const QVector4D b = inverse.map(QVector4D(float(canvasX), float(canvasY), 0.f, 1.f));
    if (std::abs(a.w()) < 1e-9f || std::abs(b.w()) < 1e-9f)
        return false;
    *nearPoint = a.toVector3DAffine();
    *farPoint = b.toVector3DAffine();
    return true;
}

// 3D Relight's "Scene depth" on one effect of the stack.
double effectDepthRange(const QList<drift::Effect> &effects, int index)
{
    if (index < 0 || index >= effects.size())
        return 1.0;
    const EffectPresetEntry *def = effectDefForId(effects.at(index).catalogId);
    if (!def)
        return 1.0;
    return std::max(0.01, resolvedEffectParameters(effects.at(index), *def)
                              .value(QStringLiteral("depthRange"), 1.0)
                              .toDouble());
}

// A model light's parameter clamped to its range, through the same setter a write takes.
double clampedModelLightValue(int light, const QString &name, double value)
{
    drift::Model3dSource probe;
    const QString key = QStringLiteral("light%1_%2").arg(light).arg(name);
    drift::setModel3dScalar(probe, key, value);
    drift::model3dScalar(probe, key, &value);
    return value;
}

} // namespace

QList<drift::DepthLight3dView> PreviewController::depthLights3d() const
{
    QList<drift::DepthLight3dView> out;
    SelectedModelLights model;
    if (selectedModelLights(&model)) {
        for (int n = 0; n < drift::kModelLightCount; ++n) {
            const drift::ModelLight &light = model.source.lights[size_t(n)];
            QPointF at;
            if (!light.enabled || !projectToCanvas(model.view, model.lightWorld(light), &at))
                continue;
            drift::DepthLight3dView entry;
            entry.light = n + 1;
            entry.prefix = QStringLiteral("model3d.light%1_").arg(n + 1);
            entry.x = at.x();
            entry.y = at.y();
            entry.z = light.z;
            entry.zMin = clampedModelLightValue(n + 1, QStringLiteral("z"), -1e9);
            entry.zMax = clampedModelLightValue(n + 1, QStringLiteral("z"), 1e9);
            entry.color = light.color.name();
            QPointF aim;
            if (light.cone < 179.5
                && projectToCanvas(model.view, model.parent.map(model.frame.aimWorld(light.aimX, light.aimY)), &aim)) {
                entry.spot = true;
                entry.aimX = aim.x();
                entry.aimY = aim.y();
            }
            out.append(entry);
        }
        return out;
    }

    SelectedRelief relief;
    if (!selectedRelief(&relief))
        return out;
    for (const drift::ReliefLight &light :
         drift::reliefLights(relief.effects, relief.frame.get(), relief.placement.aspect)) {
        QPointF at;
        if (!projectToCanvas(relief.view, relief.placement.toWorld(light.position), &at))
            continue;
        const QVector3D params = drift::reliefLightParams(light.position, relief.placement.aspect,
                                                          effectDepthRange(relief.effects, light.effectIndex));
        drift::DepthLight3dView entry;
        entry.effect = light.effectIndex;
        entry.light = light.light;
        entry.prefix = QStringLiteral("fx.%1.light%2_").arg(light.effectIndex).arg(light.light);
        entry.x = at.x();
        entry.y = at.y();
        entry.z = params.z();
        entry.color = light.color.name();
        QPointF aim;
        if (light.spot && projectToCanvas(relief.view, relief.placement.toWorld(light.aim), &aim)) {
            entry.spot = true;
            entry.aimX = aim.x();
            entry.aimY = aim.y();
        }
        out.append(entry);
    }
    return out;
}

drift::DepthLight3dMove PreviewController::moveDepthLight3d(int effectIndex, int light, double canvasX, double canvasY) const
{
    if (effectIndex < 0) {
        SelectedModelLights model;
        if (light < 1 || light > drift::kModelLightCount || !selectedModelLights(&model))
            return {};
        QVector3D world;
        bool invertible = false;
        const QMatrix4x4 fromParent = model.parent.inverted(&invertible);
        if (!invertible
            || !unprojectAtDepth(model.view, model.lightWorld(model.source.lights[size_t(light - 1)]), canvasX,
                                 canvasY, &world)) {
            return {};
        }
        const QVector3D params = model.frame.fromWorld(fromParent.map(world));
        return {true, clampedModelLightValue(light, QStringLiteral("x"), params.x()),
                clampedModelLightValue(light, QStringLiteral("y"), params.y()),
                clampedModelLightValue(light, QStringLiteral("z"), params.z())};
    }

    SelectedRelief relief;
    if (!selectedRelief(&relief))
        return {};
    for (const drift::ReliefLight &candidate :
         drift::reliefLights(relief.effects, relief.frame.get(), relief.placement.aspect)) {
        if (candidate.effectIndex != effectIndex || candidate.light != light)
            continue;
        QVector3D world;
        if (!unprojectAtDepth(relief.view, relief.placement.toWorld(candidate.position), canvasX, canvasY, &world))
            return {};
        const QVector3D params = drift::reliefLightParams(relief.placement.fromWorld(world), relief.placement.aspect,
                                                          effectDepthRange(relief.effects, effectIndex));
        return {true, params.x(), params.y(), params.z()};
    }
    return {};
}

drift::DepthLight3dAim PreviewController::aimDepthLight3d(int effectIndex, double canvasX, double canvasY) const
{
    if (effectIndex < 0) {
        SelectedModelLights model;
        if (!selectedModelLights(&model))
            return {};
        QVector3D nearPoint;
        QVector3D farPoint;
        bool invertible = false;
        const QMatrix4x4 fromParent = model.parent.inverted(&invertible);
        if (!invertible || !canvasRay(model.view, canvasX, canvasY, &nearPoint, &farPoint))
            return {};
        // Onto the plane through the model's centre, where a spot's aim point lies.
        const QVector3D a = model.frame.fromWorld(fromParent.map(nearPoint));
        const QVector3D b = model.frame.fromWorld(fromParent.map(farPoint));
        if (std::abs(b.z() - a.z()) < 1e-9f)
            return {};
        const float t = -a.z() / (b.z() - a.z());
        const QVector3D hit = a + (b - a) * t;
        return {true, std::clamp(double(hit.x()), 0.0, 1.0), std::clamp(double(hit.y()), 0.0, 1.0)};
    }

    SelectedRelief relief;
    QVector3D nearPoint;
    QVector3D farPoint;
    if (!selectedRelief(&relief) || !canvasRay(relief.view, canvasX, canvasY, &nearPoint, &farPoint))
        return {};
    QPointF uv;
    if (!drift::reliefRayHit(relief.placement, relief.frame.get(), effectDepthRange(relief.effects, effectIndex),
                             nearPoint, farPoint, &uv)) {
        return {};
    }
    return {true, std::clamp(uv.x(), 0.0, 1.0), std::clamp(uv.y(), 0.0, 1.0)};
}

drift::MaskEditorState PreviewController::maskEditorState() const
{
    drift::MaskEditorState out;
    if (m_app.m_selectedTrack < 0 || m_app.m_selectedTrack >= m_app.m_project.tracks().size())
        return out;
    const drift::Track &selectedTrack = m_app.m_project.tracks().at(m_app.m_selectedTrack);
    if (m_app.m_selectedClip < 0 || m_app.m_selectedClip >= selectedTrack.clips.size())
        return out;
    const drift::Clip &selectedClip = selectedTrack.clips.at(m_app.m_selectedClip);

    // Three ways to arrive here, and they differ only in what frame the handles are placed
    // against — mask coordinates are normalized to that frame, not to the canvas.
    int hostTrack = -1;
    QString selectedAdjustmentId;
    QList<drift::MaskLayerView> layers;

    const auto appendLayer = [&](const drift::Clip &adjustment, int trackIndex, int clipIndex) {
        // Resolved, so a handle sits where the animation actually puts the mask this frame rather
        // than on its static value.
        const drift::TimeUs maskTimeUs = m_app.m_playheadUs - adjustment.timelineStart;
        const drift::Mask resolved = adjustment.mask.isAnimated()
                                         ? adjustment.mask.resolvedAt(maskTimeUs)
                                         : adjustment.mask;
        drift::MaskLayerView layer;
        layer.id = adjustment.id;
        layer.track = trackIndex;
        layer.clip = clipIndex;
        layer.selected = adjustment.id == selectedAdjustmentId;
        layer.animated = adjustment.mask.isAnimated();
        layer.mask = maskToView(resolved, adjustment.timelineStart);
        if (resolved.shape == drift::MaskShape::Freeform && !resolved.vertices.isEmpty()) {
            QSizeF size;
            const QVector<QPointF> anchors = drift::vertexPositions(resolved.vertices);
            const QPointF centre = MaskEditSession::bounds(QList<QPointF>(anchors.begin(), anchors.end()), &size);
            layer.hasBounds = true;
            layer.boundsX = centre.x();
            layer.boundsY = centre.y();
            layer.boundsW = size.width();
            layer.boundsH = size.height();
        }
        layers.append(layer);
    };

    if (selectedClip.type == drift::ClipType::Adjustment) {
        // A standalone video-effects adjustment scopes its chain with the same single mask, so it
        // takes the standalone-mask path. A lane one has no frame of its own and stays out.
        const bool standaloneEffects = selectedClip.adjustmentKind == drift::AdjustmentKind::VideoEffects
                                       && !selectedTrack.isAdjustmentLane();
        if (selectedClip.adjustmentKind != drift::AdjustmentKind::Mask && !standaloneEffects)
            return out;
        selectedAdjustmentId = selectedClip.id;
        // A nested lane borrows the frame of whichever clip of its parent track is under the
        // playhead. A standalone adjustment masks the canvas composited so far, so it is its own
        // frame — there is no clip underneath that its coordinates belong to.
        hostTrack = selectedTrack.isAdjustmentLane()
                        ? drift::adjustmentLaneParentIndex(m_app.m_project, m_app.m_selectedTrack)
                        : -1;
        if (hostTrack < 0)
            appendLayer(selectedClip, m_app.m_selectedTrack, m_app.m_selectedClip);
    } else {
        hostTrack = m_app.m_selectedTrack;
        if (const drift::Clip *host =
                m_app.effectHostClip(m_app.m_selectedTrack, m_app.m_selectedClip, drift::AdjustmentKind::Mask)) {
            selectedAdjustmentId = host->id;
        }
    }

    int hostClip = -1;
    if (hostTrack >= 0 && hostTrack < m_app.m_project.tracks().size()) {
        const drift::Track &track = m_app.m_project.tracks().at(hostTrack);
        for (int c = 0; c < track.clips.size(); ++c) {
            if (track.clips.at(c).type != drift::ClipType::Adjustment
                && track.clips.at(c).containsTime(m_app.m_playheadUs)) {
                hostClip = c;
                break;
            }
        }

        for (const int laneIndex : drift::adjustmentLaneIndexes(m_app.m_project, hostTrack)) {
            const drift::Track &lane = m_app.m_project.tracks().at(laneIndex);
            for (int c = 0; c < lane.clips.size(); ++c) {
                const drift::Clip &adjustment = lane.clips.at(c);
                if (adjustment.adjustmentKind != drift::AdjustmentKind::Mask)
                    continue;
                if (!adjustment.containsTime(m_app.m_playheadUs))
                    continue;
                appendLayer(adjustment, laneIndex, c);
            }
        }
    }

    // Without a clip under the playhead the frame is the whole canvas, unposed, through whatever
    // parent the track has. A standalone adjustment (no host track) is the same canvas frame.
    if (hostClip >= 0) {
        out.frame = clipFrame(hostTrack, hostClip);
    } else {
        const drift::TransformParent parent =
            hostTrack >= 0 ? m_app.transformParentFor(hostTrack) : drift::TransformParent{};
        out.frame.width = m_app.m_project.width();
        out.frame.height = m_app.m_project.height();
        out.frame.parentActive = parent.hasParent;
        out.frame.parent = transformToDoubles(parent.matrix);
    }
    out.frame.canvasWidth = m_app.m_project.width();
    out.frame.canvasHeight = m_app.m_project.height();
    out.frame.hasFrame = hostTrack < 0 || hostClip >= 0;
    out.hostTrack = hostTrack;
    out.hostClip = hostClip;
    out.layers = layers;
    return out;
}

PreviewBox PreviewController::clipFrame(int trackIndex, int clipIndex) const
{
    const drift::Clip &clip = m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::TimeUs relative = m_app.m_playheadUs - clip.timelineStart;
    // A host moved by a transform layer: the handles are placed through that parent too.
    const drift::TransformParent parent = m_app.transformParentFor(trackIndex);
    PreviewBox frame;
    frame.canvasWidth = m_app.m_project.width();
    frame.canvasHeight = m_app.m_project.height();
    frame.hasFrame = true;
    frame.parentActive = parent.hasParent;
    frame.parent = transformToDoubles(parent.matrix);
    insertBoxLayout(frame, clip, relative, QSizeF(m_app.m_project.width(), m_app.m_project.height()));
    if (clip.type != drift::ClipType::Model3d)
        insertBoxPose(frame, clip, relative, m_app.m_project.height());
    return frame;
}

PreviewBox PreviewController::maskingFrame() const
{
    const MaskTargetView target = m_app.masking()->maskTarget();
    const QString kind = target.kind;
    const int trackIndex = target.track;
    const int clipIndex = target.clip;
    const bool isClip = kind == QStringLiteral("clip");
    const bool isAdjustment = kind == QStringLiteral("adjustment");
    if (!isClip && !isAdjustment) {
        PreviewBox out;
        out.canvasWidth = m_app.m_project.width();
        out.canvasHeight = m_app.m_project.height();
        return out;
    }

    const drift::Clip &clip = m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const bool inside = clip.containsTime(m_app.m_playheadUs);
    PreviewBox out;
    if (isClip) {
        out = clipFrame(trackIndex, clipIndex);
    } else {
        // A standalone adjustment masks the canvas composited so far, so its frame is the canvas.
        out.width = m_app.m_project.width();
        out.height = m_app.m_project.height();
        out.canvasWidth = m_app.m_project.width();
        out.canvasHeight = m_app.m_project.height();
    }
    out.inside = inside;
    out.hasFrame = inside;
    return out;
}

PreviewBox PreviewController::trackerFrameOf(int trackIndex, int clipIndex) const
{
    if (!m_app.isValidClipIndex(trackIndex, clipIndex)) {
        PreviewBox out;
        out.canvasWidth = m_app.m_project.width();
        out.canvasHeight = m_app.m_project.height();
        return out;
    }
    const bool inside = m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex).containsTime(m_app.m_playheadUs);
    PreviewBox out = clipFrame(trackIndex, clipIndex);
    out.inside = inside;
    out.hasFrame = inside;
    return out;
}

namespace {

// Where the light goes, as polylines in the space its clip is placed in.
QList<QList<QVector3D>> lightGuides(const drift::ClipLight &light, bool aimed, const QSizeF &canvas)
{
    QList<QList<QVector3D>> out;
    if (light.type == drift::LightType::Point)
        return out;
    float reach = float(drift::defaultClipPerspective(canvas.height()) * 0.5);
    if (aimed)
        reach = std::max(1.f, (light.target - light.position).length());
    const QVector3D end = light.position + light.direction * reach;
    const QVector3D side = QVector3D::crossProduct(light.direction, std::abs(light.direction.y()) < 0.9f
                                                                        ? QVector3D(0.f, 1.f, 0.f)
                                                                        : QVector3D(1.f, 0.f, 0.f)).normalized();
    const QVector3D up = QVector3D::crossProduct(side, light.direction);
    const auto around = [&](double turns) {
        return side * float(std::cos(turns * 2.0 * M_PI)) + up * float(std::sin(turns * 2.0 * M_PI));
    };
    out.append({light.position, end});
    const bool spot = light.type == drift::LightType::Spot;
    // Past about 75 degrees off the axis the cone's mouth runs off towards the horizon.
    const float mouth = spot ? reach * float(std::tan(qDegreesToRadians(std::min(light.cone * 0.5, 75.0))))
                             : float(canvas.height()) * 0.05f;
    QList<QVector3D> rim;
    for (int i = 0; i <= 48; ++i)
        rim.append(end + around(i / 48.0) * mouth);
    if (spot)
        out.append(rim);
    for (int i = 0; i < 4; ++i)
        out.append({spot ? light.position : light.position + around(i / 4.0) * mouth, end + around(i / 4.0) * mouth});
    return out;
}

} // namespace

QList<drift::SceneLightMarker> PreviewController::lightMarkers(double scale) const
{
    QList<drift::SceneLightMarker> out;
    QMatrix4x4 view;
    if (!viewProjection(&view, kEditorViewport))
        return out;
    for (const PreviewBox &box : lightBoxes(kEditorViewport)) {
        const drift::Clip &clip = m_app.m_project.tracks().at(box.track).clips.at(box.clip);
        const drift::ClipLight light = drift::lightFromClip(clip, m_app.m_playheadUs, projectSize());
        const QMatrix4x4 toCanvas = view * box.parentWorld;
        drift::SceneLightMarker marker;
        if (!projectToCanvas(toCanvas, light.position, &marker.position))
            continue;
        marker.position *= scale;
        marker.track = box.track;
        marker.clip = box.clip;
        marker.name = box.name;
        marker.color = light.color.name();
        marker.selected = box.track == m_app.m_selectedTrack && box.clip == m_app.m_selectedClip;
        marker.warning = !m_app.lightWarnings(box.track, box.clip).isEmpty();
        if (marker.selected) {
            const bool aimed = clip.aimAtTarget && light.type != drift::LightType::Point;
            marker.hasTarget = aimed && projectToCanvas(toCanvas, light.target, &marker.target);
            marker.target *= scale;
            for (const QList<QVector3D> &guide : lightGuides(light, aimed, projectSize())) {
                drift::GizmoStroke stroke;
                for (const QVector3D &point : guide) {
                    QPointF at;
                    if (projectToCanvas(toCanvas, point, &at))
                        stroke.points.append(at * scale);
                }
                if (stroke.points.size() > 1)
                    marker.lines.append(stroke);
            }
        }
        out.append(marker);
    }
    return out;
}

bool PreviewController::pickLight(double canvasX, double canvasY, double tolerance)
{
    double nearest = tolerance;
    int track = -1;
    int clip = -1;
    for (const drift::SceneLightMarker &marker : lightMarkers(1.0)) {
        const double distance = QLineF(marker.position, QPointF(canvasX, canvasY)).length();
        if (distance > nearest || (track >= 0 && distance == nearest))
            continue;
        nearest = distance;
        track = marker.track;
        clip = marker.clip;
    }
    if (track < 0)
        return false;
    m_app.selectClip(track, clip);
    return true;
}

void PreviewController::moveLightTarget(int trackIndex, int clipIndex, double canvasX, double canvasY)
{
    QMatrix4x4 view;
    if (!m_app.isLightAt(trackIndex, clipIndex) || !viewProjection(&view, kEditorViewport))
        return;
    drift::Clip &clip = m_app.m_project.tracks()[trackIndex].clips[clipIndex];
    const QVector3D from = drift::lightFromClip(clip, m_app.m_playheadUs, projectSize()).target;
    QVector3D to;
    if (!unprojectAtDepth(view * m_app.layersOverTrack(trackIndex, m_app.m_playheadUs), from, canvasX, canvasY, &to))
        return;
    m_app.beginImplicitPreviewDrag(AppController::tr("Aim light"));
    const drift::TimeUs relative = clipRelativeUs(clip, m_app.m_playheadUs);
    QStringList keys;
    const auto write = [&](drift::KeyframeTrack<double> &track, double value, const QString &key) {
        if (writeKeyframeValue(track, relative, value, drift::KeyWrite::Edit, m_app.m_recordKeyframes))
            keys << key;
    };
    write(clip.anchorX, to.x(), QStringLiteral("anchorX"));
    write(clip.anchorY, to.y(), QStringLiteral("anchorY"));
    write(clip.anchorZ, to.z(), QStringLiteral("anchorZ"));
    if (!keys.isEmpty())
        m_app.emitPreviewEdit(trackIndex, clipIndex, keys);
}

drift::CameraFocusPlane PreviewController::cameraFocusPlane(double scale) const
{
    drift::CameraFocusPlane out;
    // Shown with the camera's gizmo: the camera covering the playhead, selected, in the editor viewport.
    const PreviewBox box = cameraBox(kEditorViewport);
    QMatrix4x4 view;
    if (box.kind.isEmpty() || box.track != m_app.m_selectedTrack || box.clip != m_app.m_selectedClip
        || !viewProjection(&view, kEditorViewport))
        return out;
    const drift::SceneLens lens = drift::lensFromClip(m_app.m_project.tracks().at(box.track).clips.at(box.clip),
                                                      m_app.m_playheadUs, 1.0, projectSize());
    if (!lens.depthOfField)
        return out;
    const drift::FocusPlaneGuide guide = drift::focusPlaneGuide(sceneCamera(), lens.focusDistance, projectSize());
    out.valid = true;
    out.track = box.track;
    out.clip = box.clip;
    out.distance = lens.focusDistance;
    for (int i = 0; i < guide.corners.size(); ++i) {
        QPointF a;
        QPointF b;
        if (drift::clipEditorSegment(view, guide.corners.at(i), guide.corners.at((i + 1) % guide.corners.size()), &a, &b))
            out.lines.append(drift::GizmoStroke{{a * scale, b * scale}});
    }
    out.hasHandle = projectToCanvas(view, guide.handle, &out.handle);
    out.handle *= scale;
    return out;
}

void PreviewController::dragCameraFocus(int trackIndex, int clipIndex, double startDistance, double pressX,
                                        double pressY, double nowX, double nowY)
{
    const PreviewBox box = cameraBox(kEditorViewport);
    QMatrix4x4 view;
    if (box.kind.isEmpty() || box.track != trackIndex || box.clip != clipIndex || !viewProjection(&view, kEditorViewport))
        return;
    const double distance = drift::dragFocusDistance(sceneCamera(), startDistance, view, QPointF(pressX, pressY),
                                                     QPointF(nowX, nowY), drift::kMinLensFocusDistance);
    m_app.beginImplicitPreviewDrag(AppController::tr("Focus distance"));
    drift::Clip &clip = m_app.m_project.tracks()[trackIndex].clips[clipIndex];
    if (writeKeyframeValue(clip.lens.focusDistance, clipRelativeUs(clip, m_app.m_playheadUs), distance,
                           drift::KeyWrite::Edit, m_app.m_recordKeyframes))
        m_app.emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("focusDistance")});
}

bool PreviewController::placeLightAtView(int trackIndex, int clipIndex)
{
    if (!m_app.isLightAt(trackIndex, clipIndex))
        return false;
    const drift::EditorView3d view =
        m_editor.view.lookThrough ? drift::editorViewOfCamera(sceneCamera()) : currentView();
    const QMatrix4x4 toLight = m_app.layersOverTrack(trackIndex, m_app.m_playheadUs).inverted();
    const drift::SceneCamera3d pose = drift::lightPose(m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex),
                                                       m_app.m_playheadUs, projectSize());
    return m_app.writeLightPose(trackIndex, clipIndex,
                                drift::aimAt(pose, toLight.map(drift::editorViewEye(view)), toLight.map(view.target)),
                                AppController::tr("Place light at view"));
}

bool PreviewController::resetSceneCamera(int trackIndex, int clipIndex)
{
    if (trackIndex < 0) {
        const CameraState state = m_app.cameraStateAtPlayhead();
        if (!state.active)
            return false;
        trackIndex = state.track;
        clipIndex = state.clip;
    }
    if (!m_app.isValidClipIndex(trackIndex, clipIndex)
        || !drift::isCameraClip(m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex)))
        return false;
    const drift::Project before = m_app.m_project;
    drift::Clip &clip = m_app.m_project.tracks()[trackIndex].clips[clipIndex];
    clip.positionX = {};
    clip.positionY = {};
    clip.positionZ = {};
    clip.rotationX = {};
    clip.rotationY = {};
    clip.rotation = {};
    clip.perspective = {};
    clip.anchorX = {};
    clip.anchorY = {};
    clip.anchorZ = {};
    clip.aimAtTarget = false;
    m_app.pushProjectEdit(before, AppController::tr("Reset camera"));
    m_app.finishEdit(AppController::tr("Camera reset"));
    return true;
}

#include "moc_PreviewController.cpp"
