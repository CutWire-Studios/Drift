#include "ui/preview/PreviewController.h"
#include "ui/preview/Outliner3dModel.h"
#include "engine/compositor/PreviewStream.h"
#include "app/bin/AssetLibrary.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/sessions/MaskingController.h"
#include "app/mcp/McpController.h"

#include "app/editor/sessions/MaskEditSession.h"
#include "core/animation/KeyframeSimplify.h"
#include "core/base/CameraEuler.h"
#include "core/edit/TimelineOps.h"
#include "engine/render3d/editor/ClipGizmo.h"
#include "engine/render3d/scene/ClipTransform3d.h"
#include "engine/procedural/ProceduralDiagnostics.h"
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
#include <cmath>

using namespace drift::appdetail;

namespace {

drift::ClipPose3d previewBoxPose(const QVariantMap &box)
{
    drift::ClipPose3d pose;
    pose.rotationX = box.value(QStringLiteral("rotationX")).toDouble();
    pose.rotationY = box.value(QStringLiteral("rotationY")).toDouble();
    pose.positionZ = box.value(QStringLiteral("z")).toDouble();
    pose.perspective =
        box.value(QStringLiteral("perspective"), drift::kDefaultClipPerspective).toDouble();
    pose.hasAnchorX = box.value(QStringLiteral("anchorX")).isValid();
    pose.hasAnchorY = box.value(QStringLiteral("anchorY")).isValid();
    pose.anchorX = box.value(QStringLiteral("anchorX")).toDouble();
    pose.anchorY = box.value(QStringLiteral("anchorY")).toDouble();
    pose.anchorZ = box.value(QStringLiteral("anchorZ")).toDouble();
    return pose;
}

// The pose fields a box carries for a clip at `relative`, in project px. The anchor is present only
// where the clip pins it, which is how previewBoxPose tells a set anchor from the default centre.
void insertBoxPose(QVariantMap &box, const drift::Clip &clip, drift::TimeUs relative, double projectHeight)
{
    const drift::ClipPose3d pose = drift::clipPoseAt(clip, relative, 1.0, projectHeight);
    box.insert(QStringLiteral("rotationX"), pose.rotationX);
    box.insert(QStringLiteral("rotationY"), pose.rotationY);
    box.insert(QStringLiteral("z"), pose.positionZ);
    box.insert(QStringLiteral("perspective"), pose.perspective);
    if (pose.hasAnchorX)
        box.insert(QStringLiteral("anchorX"), pose.anchorX);
    if (pose.hasAnchorY)
        box.insert(QStringLiteral("anchorY"), pose.anchorY);
    box.insert(QStringLiteral("anchorZ"), pose.anchorZ);
}

// The box a clip's layout puts on the canvas: the unrotated scaled rect (x, y, width, height), which
// the pivot (the clip's position) turns by `rotation`, and the layout it comes from.
void insertBoxLayout(QVariantMap &box, const drift::Clip &clip, drift::TimeUs relative, const QSizeF &canvas)
{
    const drift::ClipPlacement placement = drift::clipPlacementAt(clip, relative, 1.0, canvas);
    const drift::ClipLayout layout = drift::clipLayoutAt(clip, relative, canvas);
    box.insert(QStringLiteral("x"), placement.rect.x());
    box.insert(QStringLiteral("y"), placement.rect.y());
    box.insert(QStringLiteral("width"), placement.rect.width());
    box.insert(QStringLiteral("height"), placement.rect.height());
    box.insert(QStringLiteral("rotation"), placement.rotation);
    box.insert(QStringLiteral("positionX"), layout.posX);
    box.insert(QStringLiteral("positionY"), layout.posY);
    box.insert(QStringLiteral("scaleX"), layout.scaleX);
    box.insert(QStringLiteral("scaleY"), layout.scaleY);
    box.insert(QStringLiteral("frameW"), layout.frameW);
    box.insert(QStringLiteral("frameH"), layout.frameH);
}

drift::gizmo::Pose gizmoPoseFromBox(const QVariantMap &box)
{
    drift::gizmo::Pose pose;
    pose.rect = QRectF(box.value(QStringLiteral("x")).toDouble(), box.value(QStringLiteral("y")).toDouble(),
                       box.value(QStringLiteral("width")).toDouble(),
                       box.value(QStringLiteral("height")).toDouble());
    pose.rotation = box.value(QStringLiteral("rotation")).toDouble();
    pose.pose3d = previewBoxPose(box);
    pose.canvas = QSizeF(box.value(QStringLiteral("canvasWidth")).toDouble(),
                         box.value(QStringLiteral("canvasHeight")).toDouble());
    pose.parent = previewBoxParent(box);
    return pose;
}

bool hasBoundsCentre(const QVariantMap &box)
{
    return box.contains(QStringLiteral("boundsCentreX"));
}

// A procedural clip's geometry is laid out in script space, which is the clip's rect-local space, so
// the centre of its bounds is a point there. The gizmo stands on it and turns about it; the drag
// result goes back through anchoredLike to the clip's own anchor, which the renderer keeps using.
drift::gizmo::Pose gizmoPoseOfBox(const QVariantMap &box)
{
    drift::gizmo::Pose pose = gizmoPoseFromBox(box);
    if (!hasBoundsCentre(box))
        return pose;
    return drift::gizmo::pivotedAt(pose, QVector3D(box.value(QStringLiteral("boundsCentreX")).toFloat(),
                                                   box.value(QStringLiteral("boundsCentreY")).toFloat(),
                                                   box.value(QStringLiteral("boundsCentreZ")).toFloat()));
}

QVariantList polylineToVariant(const QPolygonF &line)
{
    QVariantList out;
    out.reserve(line.size());
    for (const QPointF &p : line)
        out.append(p);
    return out;
}

drift::gizmo::DragExtras dragExtras(const QVariantMap &options, double scaleStep)
{
    using namespace drift::gizmo;
    DragExtras extras;
    extras.scaleStep = scaleStep;
    const QString axis = options.value(QStringLiteral("axis")).toString();
    extras.lockAxis = axis == QLatin1String("x") ? 0 : axis == QLatin1String("y") ? 1 : axis == QLatin1String("z") ? 2 : -1;
    extras.lockPlane = options.value(QStringLiteral("plane")).toBool();
    const QString orientation = options.value(QStringLiteral("orientation")).toString();
    if (!orientation.isEmpty())
        extras.orientation = orientationFromString(orientation);
    const QVariant typed = options.value(QStringLiteral("typed"));
    if (typed.isValid() && typed.canConvert<double>() && !typed.isNull())
        extras.typed = typed.toDouble();
    return extras;
}

drift::snap::Targets canvasSnapTargets(double width, double height, const QVariantMap &guides)
{
    drift::snap::Targets targets;
    targets.x = {0.0, width / 2.0, width};
    targets.y = {0.0, height / 2.0, height};
    for (const QVariant &v : guides.value(QStringLiteral("x")).toList())
        targets.x << v.toDouble();
    for (const QVariant &v : guides.value(QStringLiteral("y")).toList())
        targets.y << v.toDouble();
    return targets;
}

// Lines other clips offer, in canvas px: their edges and centres, as the overlay measured them.
void addExtraTargets(drift::snap::Targets &targets, const QVariantMap &options)
{
    for (const QVariant &v : options.value(QStringLiteral("x")).toList())
        targets.x << v.toDouble();
    for (const QVariant &v : options.value(QStringLiteral("y")).toList())
        targets.y << v.toDouble();
}

// A member's anchor in world space (canvas px from the top-left, y down, +z away from the viewer),
// through the transform layers over it.
QVector3D groupMemberCentre(const QVariantMap &box)
{
    const QRectF rect(box.value(QStringLiteral("x")).toDouble(), box.value(QStringLiteral("y")).toDouble(),
                      box.value(QStringLiteral("width")).toDouble(), box.value(QStringLiteral("height")).toDouble());
    const QVector3D pivot = previewBoxPose(box).pivot(rect);
    const QPointF c = previewBoxParent(box).map(QPointF(pivot.x(), pivot.y()));
    return QVector3D(float(c.x()), float(c.y()), pivot.z());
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

QVariantMap PreviewController::gizmoGeometry(const QVariantMap &box, double scale, double size, int viewport) const
{
    using namespace drift::gizmo;
    // A camera has no size to scale; the lens is the inspector's.
    if (box.value(QStringLiteral("kind")).toString() == QLatin1String("camera")
        && toolFromString(m_gizmoTool) == Tool::Scale)
        return {{QStringLiteral("valid"), false}};
    // Scene geometry is not stretched by the clip's size, so there is nothing for scale to do.
    if (hasBoundsCentre(box) && toolFromString(m_gizmoTool) == Tool::Scale)
        return {{QStringLiteral("valid"), false}};
    const Geometry g = geometry(gizmoPoseOfBox(box), toolFromString(m_gizmoTool),
                                orientationFromString(m_gizmoOrientation), scale, size,
                                gizmoView(viewport));
    QVariantList handles;
    for (const Handle &h : g.handles) {
        QVariantList front;
        for (const QPolygonF &line : h.front)
            front.append(QVariant(polylineToVariant(line)));
        QVariantList back;
        for (const QPolygonF &line : h.back)
            back.append(QVariant(polylineToVariant(line)));
        static const char *kinds[] = {"arrow", "dolly", "ring", "scale", "uniform"};
        handles.append(QVariantMap{
            {QStringLiteral("id"), h.id},
            {QStringLiteral("kind"), QString::fromLatin1(kinds[int(h.kind)])},
            {QStringLiteral("alpha"), h.alpha},
            {QStringLiteral("front"), front},
            {QStringLiteral("back"), back},
            {QStringLiteral("head"), polylineToVariant(h.head)},
        });
    }
    return {
        {QStringLiteral("valid"), g.valid},
        {QStringLiteral("origin"), g.origin},
        {QStringLiteral("handles"), handles},
    };
}

QString PreviewController::gizmoPick(const QVariantMap &box, double scale, double size, double x,
                                        double y, double tolerance, int viewport) const
{
    using namespace drift::gizmo;
    if (box.value(QStringLiteral("kind")).toString() == QLatin1String("camera")
        && toolFromString(m_gizmoTool) == Tool::Scale)
        return {};
    if (hasBoundsCentre(box) && toolFromString(m_gizmoTool) == Tool::Scale)
        return {};
    const Geometry g = geometry(gizmoPoseOfBox(box), toolFromString(m_gizmoTool),
                                orientationFromString(m_gizmoOrientation), scale, size,
                                gizmoView(viewport));
    return pick(g, QPointF(x, y), tolerance);
}

QVariantList PreviewController::gizmoLockGuides(const QVariantMap &box, double scale, const QVariantMap &options,
                                                int viewport) const
{
    using namespace drift::gizmo;
    const DragExtras extras = dragExtras(options, m_scaleSnap);
    if (extras.lockAxis < 0)
        return {};
    const Orientation orientation = extras.orientation.value_or(orientationFromString(m_gizmoOrientation));
    QVariantList out;
    for (const LockGuide &guide : lockGuides(gizmoPoseOfBox(box), toolFromString(m_gizmoTool), orientation, scale,
                                             extras.lockAxis, extras.lockPlane, gizmoView(viewport))) {
        out.append(QVariantMap{{QStringLiteral("axis"), QString(QChar(u'x' + guide.axis))},
                               {QStringLiteral("x1"), guide.line.x1()}, {QStringLiteral("y1"), guide.line.y1()},
                               {QStringLiteral("x2"), guide.line.x2()}, {QStringLiteral("y2"), guide.line.y2()}});
    }
    return out;
}

QVariantMap PreviewController::applyGizmoDrag(const QVariantMap &start, const QString &handle,
                                                 double pressX, double pressY, double nowX,
                                                 double nowY, const QVariantMap &options, double scale, int viewport)
{
    using namespace drift::gizmo;
    const int trackIndex = start.value(QStringLiteral("track")).toInt();
    const int clipIndex = start.value(QStringLiteral("clip")).toInt();
    if (!m_app.isValidClipIndex(trackIndex, clipIndex))
        return start;
    drift::Clip &clip = m_app.m_project.tracks()[trackIndex].clips[clipIndex];

    const Tool tool = toolFromString(m_gizmoTool);
    const DragResult result = drag(gizmoPoseOfBox(start), tool, orientationFromString(m_gizmoOrientation),
                                   handle, QPointF(pressX, pressY), QPointF(nowX, nowY),
                                   options.value(QStringLiteral("snap")).toBool(), scale,
                                   gizmoView(viewport), m_translateSnap, m_rotationSnap,
                                   dragExtras(options, m_scaleSnap));
    const Pose pose = hasBoundsCentre(start) ? anchoredLike(result.pose, gizmoPoseFromBox(start)) : result.pose;

    if (start.value(QStringLiteral("kind")).toString() == QLatin1String("camera")) {
        if (!drift::isCameraClip(clip) || tool == Tool::Scale)
            return start;
        // The gizmo moved or turned the eye, in world space, which is how the camera stores it.
        // A turn is the gizmo's X-Y-Z Euler angles re-solved into the camera's yaw-first order,
        // as an offset from the aim when the camera has a point of interest.
        const QVector3D eye = pose.pose3d.pivot(pose.rect);
        const drift::SceneCamera3d current =
            drift::sceneCameraFromClip(clip, m_app.m_playheadUs, 1.0, projectSize());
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

        m_app.beginImplicitPreviewDrag(tool == Tool::Move ? AppController::tr("Move camera") : AppController::tr("Rotate camera"));
        const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_app.m_playheadUs - clip.timelineStart);
        bool wrote = false;
        QStringList keys;
        const auto write = [&](drift::KeyframeTrack<double> &track, double value, const QString &key) {
            if (writeKeyframeValue(track, relative, value, m_app.m_autoKeyEnabled, false)) {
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
        if (!wrote) {
            emit m_app.transformBlocked(AppController::tr("Turn on Auto keyframes to change this"));
            return start;
        }
        m_app.emitPreviewEdit(trackIndex, clipIndex, keys);
        QVariantMap out = start;
        out.insert(QStringLiteral("x"), pose.rect.x());
        out.insert(QStringLiteral("y"), pose.rect.y());
        out.insert(QStringLiteral("z"), pose.pose3d.positionZ);
        out.insert(QStringLiteral("rotationX"), pose.pose3d.rotationX);
        out.insert(QStringLiteral("rotationY"), pose.pose3d.rotationY);
        out.insert(QStringLiteral("rotation"), pose.rotation);
        out.insert(QStringLiteral("amount"), result.amount);
        out.insert(QStringLiteral("amount2"), result.amount2);
        return out;
    }

    m_app.beginImplicitPreviewDrag(tool == Tool::Move     ? AppController::tr("Move clip in 3D")
                             : tool == Tool::Rotate ? AppController::tr("Rotate clip in 3D")
                                                    : AppController::tr("Scale clip"));
    const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_app.m_playheadUs - clip.timelineStart);
    bool wrote = false;
    QStringList keys;
    const auto write = [&](drift::KeyframeTrack<double> &track, double value, const QString &key) {
        if (writeKeyframeValue(track, relative, value, m_app.m_autoKeyEnabled, false)) {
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
        const double startW = qMax(1.0, start.value(QStringLiteral("width")).toDouble());
        const double startH = qMax(1.0, start.value(QStringLiteral("height")).toDouble());
        write(clip.scaleX, start.value(QStringLiteral("scaleX"), 1.0).toDouble() * pose.rect.width() / startW,
              QStringLiteral("scaleX"));
        write(clip.scaleY, start.value(QStringLiteral("scaleY"), 1.0).toDouble() * pose.rect.height() / startH,
              QStringLiteral("scaleY"));
    }
    if (!wrote) {
        emit m_app.transformBlocked(AppController::tr("Turn on Auto keyframes to change this"));
        return start;
    }
    clip.layer3d = true;
    m_app.emitPreviewEdit(trackIndex, clipIndex, keys);

    QVariantMap out = start;
    out.insert(QStringLiteral("x"), pose.rect.x());
    out.insert(QStringLiteral("y"), pose.rect.y());
    out.insert(QStringLiteral("width"), pose.rect.width());
    out.insert(QStringLiteral("height"), pose.rect.height());
    out.insert(QStringLiteral("rotation"), pose.rotation);
    out.insert(QStringLiteral("rotationX"), pose.pose3d.rotationX);
    out.insert(QStringLiteral("rotationY"), pose.pose3d.rotationY);
    out.insert(QStringLiteral("z"), pose.pose3d.positionZ);
    out.insert(QStringLiteral("amount"), result.amount);
    out.insert(QStringLiteral("amount2"), result.amount2);
    return out;
}

QVariantMap PreviewController::groupGizmoPivot(const QVariantList &boxes, int) const
{
    QVector3D sum;
    int count = 0;
    QVariantMap first;
    for (const QVariant &value : boxes) {
        const QVariantMap box = value.toMap();
        // A tilted parent has no gizmo geometry, so such a clip does not take part.
        if (!previewBoxParent(box).isAffine())
            continue;
        if (count == 0)
            first = box;
        sum += groupMemberCentre(box);
        ++count;
    }
    if (count == 0)
        return {};
    // The centroid of the members' centres. The frame is a nominal square: only its centre matters.
    constexpr double kSize = 100.0;
    const QVector3D c = sum / float(count);
    const double cw = first.value(QStringLiteral("canvasWidth")).toDouble();
    const double ch = first.value(QStringLiteral("canvasHeight")).toDouble();
    return {
        {QStringLiteral("kind"), QStringLiteral("group")},
        {QStringLiteral("track"), -1},
        {QStringLiteral("clip"), -1},
        {QStringLiteral("x"), c.x() - kSize * 0.5},
        {QStringLiteral("y"), c.y() - kSize * 0.5},
        {QStringLiteral("width"), kSize},
        {QStringLiteral("height"), kSize},
        {QStringLiteral("rotation"), 0.0},
        {QStringLiteral("rotationX"), 0.0},
        {QStringLiteral("rotationY"), 0.0},
        {QStringLiteral("z"), c.z()},
        {QStringLiteral("perspective"),
         first.value(QStringLiteral("perspective"), drift::kDefaultClipPerspective)},
        {QStringLiteral("canvasWidth"), cw},
        {QStringLiteral("canvasHeight"), ch},
    };
}

QVariantMap PreviewController::applyGroupGizmoDrag(const QVariantMap &pivot, const QVariantList &startBoxes,
                                                   const QString &handle, double pressX, double pressY,
                                                   double nowX, double nowY, const QVariantMap &options, double scale, int viewport)
{
    using namespace drift::gizmo;
    const Tool tool = toolFromString(m_gizmoTool);
    const Pose start = gizmoPoseFromBox(pivot);
    const DragResult result = drag(start, tool, orientationFromString(m_gizmoOrientation), handle,
                                   QPointF(pressX, pressY), QPointF(nowX, nowY), options.value(QStringLiteral("snap")).toBool(),
                                   scale, gizmoView(viewport), m_translateSnap, m_rotationSnap,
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
    for (const QVariant &value : startBoxes) {
        const QVariantMap box = value.toMap();
        const int trackIndex = box.value(QStringLiteral("track")).toInt();
        const int clipIndex = box.value(QStringLiteral("clip")).toInt();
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

        const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_app.m_playheadUs - clip.timelineStart);
        bool wroteClip = false;
        QStringList keys;
        const auto write = [&](drift::KeyframeTrack<double> &track, double v, const QString &key) {
            if (writeKeyframeValue(track, relative, v, m_app.m_autoKeyEnabled, false)) {
                wroteClip = true;
                keys << key;
            }
        };
        write(clip.positionX, local.x(), QStringLiteral("positionX"));
        write(clip.positionY, local.y(), QStringLiteral("positionY"));
        write(clip.positionZ, moved.z() - anchorZ, QStringLiteral("z"));
        if (tool == Tool::Rotate) {
            QMatrix4x4 own;
            own.rotate(float(box.value(QStringLiteral("rotationX")).toDouble()), 1.f, 0.f, 0.f);
            own.rotate(float(box.value(QStringLiteral("rotationY")).toDouble()), 0.f, 1.f, 0.f);
            own.rotate(float(box.value(QStringLiteral("rotation")).toDouble()), 0.f, 0.f, 1.f);
            double nearest[3] = {box.value(QStringLiteral("rotationX")).toDouble(),
                                 box.value(QStringLiteral("rotationY")).toDouble(),
                                 box.value(QStringLiteral("rotation")).toDouble()};
            double angles[3];
            eulerFromMatrix(turn * own, nearest, angles);
            write(clip.rotationX, angles[0], QStringLiteral("rotationX"));
            write(clip.rotationY, angles[1], QStringLiteral("rotationY"));
            write(clip.rotation, angles[2], QStringLiteral("rotation"));
        } else if (tool == Tool::Scale) {
            write(clip.scaleX, box.value(QStringLiteral("scaleX"), 1.0).toDouble() * factor, QStringLiteral("scaleX"));
            write(clip.scaleY, box.value(QStringLiteral("scaleY"), 1.0).toDouble() * factor, QStringLiteral("scaleY"));
        }
        if (!wroteClip)
            continue;
        wrote = true;
        clip.layer3d = true;
        m_app.emitPreviewEdit(trackIndex, clipIndex, keys);
    }
    if (!wrote) {
        emit m_app.transformBlocked(AppController::tr("Turn on Auto keyframes to change this"));
        return pivot;
    }

    // The frame follows the move and the scale; a turn is not drawn onto it, so the handles stay
    // on the axes they were grabbed on.
    QVariantMap out = pivot;
    out.insert(QStringLiteral("x"), pose.rect.x());
    out.insert(QStringLiteral("y"), pose.rect.y());
    out.insert(QStringLiteral("width"), pose.rect.width());
    out.insert(QStringLiteral("height"), pose.rect.height());
    out.insert(QStringLiteral("z"), pose.pose3d.positionZ);
    out.insert(QStringLiteral("amount"), result.amount);
    out.insert(QStringLiteral("amount2"), result.amount2);
    return out;
}

drift::gizmo::View PreviewController::gizmoView(int viewport) const
{
    drift::gizmo::View view;
    view.valid = viewProjection(&view.worldToCanvas, viewport);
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

void PreviewController::pushView()
{
    FrameCompositor::RenderOptions::EditorView request;
    request.active = true;
    request.view = currentView();
    request.serial = m_editor.serial;
    if (m_app.isValidClipIndex(m_app.m_selectedTrack, m_app.m_selectedClip))
        request.selectedClipId = m_app.m_project.tracks().at(m_app.m_selectedTrack).clips.at(m_app.m_selectedClip).id;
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
        const QVariantMap state = m_app.cameraStateAtPlayhead();
        const int trackIndex = state.value(QStringLiteral("track")).toInt();
        const int clipIndex = state.value(QStringLiteral("clip")).toInt();
        if (state.value(QStringLiteral("active")).toBool() && m_app.isValidClipIndex(trackIndex, clipIndex)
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
    const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_app.m_playheadUs - clip.timelineStart);
    bool wrote = false;
    QStringList keys;
    const bool recordingThis = m_recording && m_recordsCamera;
    const auto write = [&](drift::KeyframeTrack<double> &track, double value, const QString &key) {
        if (recordingThis) {
            recordKey(clip, key, value);
            wrote = true;
            keys << key;
        } else if (writeKeyframeValue(track, relative, value, m_app.m_autoKeyEnabled, false)) {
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
    if (!wrote) {
        if (!m_flyBlocked)
            emit m_app.transformBlocked(AppController::tr("Turn on Auto keyframes to change this"));
        m_flyBlocked = true;
        return false;
    }
    if (!recordingThis)
        m_flyEdited = true;
    m_app.emitPreviewEdit(trackIndex, clipIndex, keys);
    return true;
}

bool PreviewController::navigateCamera(const std::function<drift::EditorView3d(const drift::EditorView3d &)> &step)
{
    if (!m_editor.view.lookThrough || !m_lockCameraToView)
        return false;
    const QVariantMap state = m_app.cameraStateAtPlayhead();
    const int trackIndex = state.value(QStringLiteral("track")).toInt();
    const int clipIndex = state.value(QStringLiteral("clip")).toInt();
    if (!state.value(QStringLiteral("active")).toBool() || !m_app.isValidClipIndex(trackIndex, clipIndex)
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
    const QVariantMap state = m_app.cameraStateAtPlayhead();
    const int trackIndex = state.value(QStringLiteral("track")).toInt();
    const int clipIndex = state.value(QStringLiteral("clip")).toInt();
    if (!state.value(QStringLiteral("active")).toBool() || !m_app.isValidClipIndex(trackIndex, clipIndex)
        || !drift::isCameraClip(m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex)))
        return false;
    if (m_editor.view.lookThrough)
        return true;
    const drift::EditorView3d view = currentView();
    const drift::Clip &clip = m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::SceneCamera3d camera = drift::sceneCameraFromClip(clip, m_app.m_playheadUs, 1.0, projectSize());
    m_flyEdited = false;
    m_flyBlocked = false;
    const bool wrote = writeSceneCamera(trackIndex, clipIndex,
                                        drift::aimAt(camera, drift::editorViewEye(view), view.target),
                                        AppController::tr("Align camera to view"));
    m_flyEdited = false;
    m_flyBlocked = false;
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
    const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_app.m_playheadUs - clip.timelineStart);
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
        const QVariantMap state = m_app.cameraStateAtPlayhead();
        trackIndex = state.value(QStringLiteral("track")).toInt();
        clipIndex = state.value(QStringLiteral("clip")).toInt();
        camera = state.value(QStringLiteral("active")).toBool() && m_app.isValidClipIndex(trackIndex, clipIndex)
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
    const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_app.m_playheadUs - clip.timelineStart);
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
    m_flyBlocked = false;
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
    const drift::TimeUs relative = qMax<drift::TimeUs>(0, m_app.m_playheadUs - clip.timelineStart);
    if (clip.adjustmentKind == drift::AdjustmentKind::Camera && clip.type == drift::ClipType::Adjustment) {
        const drift::SceneCamera3d camera = drift::sceneCameraFromClip(clip, m_app.m_playheadUs, 1.0, canvas);
        *centre = drift::sceneCameraEye(camera);
        *radius = camera.zoom * 0.5;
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
    for (const QVariant &value : clipsAtPlayhead(kEditorViewport)) {
        const QVariantMap box = value.toMap();
        if (!previewBoxParent(box).isAffine())
            continue;
        grow(groupMemberCentre(box), 0.5 * std::hypot(box.value(QStringLiteral("width")).toDouble(),
                                                      box.value(QStringLiteral("height")).toDouble()));
    }
    bool cameraOn = false;
    const drift::SceneCamera3d camera = sceneCamera(&cameraOn);
    if (cameraOn)
        grow(drift::sceneCameraEye(camera), 0.0);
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
        m_flyBlocked = false;
    }
    ++m_editor.serial;
    pushView();
}

void PreviewController::resetView()
{
    m_editor.placed = true;
    setView(overviewView());
}

QVariantList PreviewController::axes() const
{
    QVariantList out;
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
        out.append(QVariantMap{{QStringLiteral("axis"), QString::fromLatin1(names[i])},
                               {QStringLiteral("x"), dir.x()},
                               {QStringLiteral("y"), dir.y()},
                               {QStringLiteral("depth"), double(QVector3D::dotProduct(axis, toEye))}});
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

QVariantMap PreviewController::selectionPositions() const
{
    for (const QVariant &value : clipsAtPlayhead(kEditorViewport)) {
        const QVariantMap box = value.toMap();
        if (box.value(QStringLiteral("track")).toInt() != m_app.m_selectedTrack
            || box.value(QStringLiteral("clip")).toInt() != m_app.m_selectedClip)
            continue;
        if (!previewBoxParent(box).isAffine())
            return {};
        const QRectF rect(box.value(QStringLiteral("x")).toDouble(), box.value(QStringLiteral("y")).toDouble(),
                          box.value(QStringLiteral("width")).toDouble(), box.value(QStringLiteral("height")).toDouble());
        const QVector3D local = previewBoxPose(box).pivot(rect);
        const QVector3D world = groupMemberCentre(box);
        return {{QStringLiteral("localX"), local.x()}, {QStringLiteral("localY"), local.y()},
                {QStringLiteral("localZ"), local.z()}, {QStringLiteral("worldX"), world.x()},
                {QStringLiteral("worldY"), world.y()}, {QStringLiteral("worldZ"), world.z()}};
    }
    return {};
}

QVariantList PreviewController::sceneCameras() const
{
    QVariantList out;
    const QList<drift::Track> &tracks = m_app.m_project.tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        for (int c = 0; c < tracks.at(t).clips.size(); ++c) {
            const drift::Clip &clip = tracks.at(t).clips.at(c);
            if (!drift::isCameraClip(clip))
                continue;
            out.append(QVariantMap{{QStringLiteral("track"), t},
                                   {QStringLiteral("clip"), c},
                                   {QStringLiteral("name"), clip.name},
                                   {QStringLiteral("start"), drift::usToSeconds(clip.timelineStart)},
                                   {QStringLiteral("active"), clip.containsTime(m_app.m_playheadUs)}});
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

QVariantMap PreviewController::cameraBox(int viewport) const
{
    if (viewport != kEditorViewport)
        return {};
    const QVariantMap state = m_app.cameraStateAtPlayhead();
    if (!state.value(QStringLiteral("active")).toBool())
        return {};
    const drift::SceneCamera3d camera = sceneCamera();
    const double width = m_app.m_project.width();
    const double height = m_app.m_project.height();
    const QVector3D eye = drift::sceneCameraEye(camera);
    // A gizmo "clip" standing at the eye and turned as the camera is: the clip gizmo then draws and
    // solves the camera exactly, and only the write-back differs. The box's angles are the
    // camera's full rotation re-expressed in the gizmo's X-Y-Z Euler order.
    double nearest[3] = {camera.rotationX, camera.rotationY, camera.rotationZ};
    double angles[3];
    drift::gizmo::eulerFromMatrix(drift::sceneCameraRotation(camera), nearest, angles);
    QVariantMap box = state;
    box.insert(QStringLiteral("kind"), QStringLiteral("camera"));
    box.insert(QStringLiteral("x"), eye.x() - 0.5);
    box.insert(QStringLiteral("y"), eye.y() - 0.5);
    box.insert(QStringLiteral("width"), 1.0);
    box.insert(QStringLiteral("height"), 1.0);
    box.insert(QStringLiteral("z"), eye.z());
    box.insert(QStringLiteral("rotationX"), angles[0]);
    box.insert(QStringLiteral("rotationY"), angles[1]);
    box.insert(QStringLiteral("rotation"), angles[2]);
    box.insert(QStringLiteral("layer3d"), true);
    box.insert(QStringLiteral("canvasWidth"), width);
    box.insert(QStringLiteral("canvasHeight"), height);
    return box;
}

bool PreviewController::pickCamera(double canvasX, double canvasY, double tolerance)
{
    const QVariantMap box = cameraBox(kEditorViewport);
    QMatrix4x4 view;
    if (box.isEmpty() || !viewProjection(&view, kEditorViewport))
        return false;
    const int trackIndex = box.value(QStringLiteral("track")).toInt();
    const int clipIndex = box.value(QStringLiteral("clip")).toInt();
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

QMatrix4x4 PreviewController::clipPoseMatrix(const QVariantMap &box, double x, double y,
                                                double w, double h, double rotation,
                                                double scaleX, double scaleY, int viewport) const
{
    const QSizeF canvas(box.value(QStringLiteral("canvasWidth")).toDouble(),
                        box.value(QStringLiteral("canvasHeight")).toDouble());
    if (canvas.isEmpty() || scaleX <= 0.0 || scaleY <= 0.0)
        return {};
    QMatrix4x4 m;
    m.scale(float(scaleX), float(scaleY));
    m.translate(float(-x), float(-y));
    QMatrix4x4 view;
    if (viewProjection(&view, viewport)) {
        // Through the camera (or the 3D view), using the same placement the compositor draws
        // with, so the overlay sits exactly on the picture.
        const QTransform parent = previewBoxParent(box);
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

drift::snap::PlacedClip PreviewController::placedClip(const QVariantMap &box, int viewport) const
{
    const double x = box.value(QStringLiteral("x")).toDouble();
    const double y = box.value(QStringLiteral("y")).toDouble();
    const double w = box.value(QStringLiteral("width")).toDouble();
    const double h = box.value(QStringLiteral("height")).toDouble();
    const double rotation = box.value(QStringLiteral("rotation")).toDouble();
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

QVariantMap PreviewController::snapMove(const QVariantMap &box, double pressX, double pressY,
                                           double nowX, double nowY, double tolerance,
                                           bool snap, int viewport, const QVariantMap &options) const
{
    const drift::snap::PlacedClip placed = placedClip(box, viewport);
    const std::optional<QPointF> delta =
        drift::snap::dragDelta(placed, QPointF(pressX, pressY), QPointF(nowX, nowY));
    if (!delta)
        return {{QStringLiteral("valid"), false}};
    drift::snap::MoveSnap moved{*delta, -1.0, -1.0};
    if (snap) {
        const double w = box.value(QStringLiteral("canvasWidth")).toDouble();
        const double h = box.value(QStringLiteral("canvasHeight")).toDouble();
        const QVariantMap guides = m_guidesEnabled ? m_app.guideSnapTargets(w, h) : QVariantMap{};
        drift::snap::Targets targets = canvasSnapTargets(w, h, guides);
        addExtraTargets(targets, options);
        // A move locked to one axis must not be pulled off it by the other axis's targets.
        const QString lock = options.value(QStringLiteral("lock")).toString();
        if (lock == QLatin1String("x"))
            targets.y.clear();
        else if (lock == QLatin1String("y"))
            targets.x.clear();
        if (qAbs(box.value(QStringLiteral("rotation")).toDouble()) < 0.01) {
            moved = drift::snap::snapMove(placed, *delta, targets, tolerance);
        } else {
            // A spun box has no edges along the screen axes, so its bounds on screen stand in: the
            // box of its projected corners lines up by edge and centre.
            QPolygonF quad;
            for (const QVariant &corner : box.value(QStringLiteral("quad")).toList())
                quad << corner.toPointF();
            if (quad.size() == 4) {
                const drift::manip::RectSnap r =
                    drift::manip::snapRectMove(quad.boundingRect(), *delta, targets, tolerance, false);
                moved = {r.delta, r.guideX, r.guideY};
            }
        }
    }
    return {
        {QStringLiteral("valid"), true},
        {QStringLiteral("x"), box.value(QStringLiteral("x")).toDouble() + moved.delta.x()},
        {QStringLiteral("y"), box.value(QStringLiteral("y")).toDouble() + moved.delta.y()},
        {QStringLiteral("guideX"), moved.guideX},
        {QStringLiteral("guideY"), moved.guideY},
    };
}

QVariantMap PreviewController::snapResize(const QVariantMap &box, double width, double height,
                                             int dxSign, int dySign, bool centrePivot,
                                             double tolerance, int viewport,
                                             const QVariantMap &options) const
{
    QVariantMap out{
        {QStringLiteral("width"), width},
        {QStringLiteral("height"), height},
        {QStringLiteral("guideX"), -1.0},
        {QStringLiteral("guideY"), -1.0},
        {QStringLiteral("distX"), -1.0},
        {QStringLiteral("distY"), -1.0},
    };
    if (qAbs(box.value(QStringLiteral("rotation")).toDouble()) >= 0.01)
        return out;
    const drift::snap::PlacedClip placed = placedClip(box, viewport);
    const double cw = box.value(QStringLiteral("canvasWidth")).toDouble();
    const double ch = box.value(QStringLiteral("canvasHeight")).toDouble();
    const QVariantMap guides = m_guidesEnabled ? m_app.guideSnapTargets(cw, ch) : QVariantMap{};
    drift::snap::Targets targets = canvasSnapTargets(cw, ch, guides);
    addExtraTargets(targets, options);
    // Where the moving edge sits in the grabbed rect's own px, as anchor + scale * size: about
    // the centre it moves half as far, about the opposite edge the whole way.
    const auto axis = [&](int sign, double start, double size, bool horizontal,
                          const char *sizeKey, const char *guideKey, const char *distKey) {
        if (sign == 0)
            return;
        const double scale = centrePivot ? sign * 0.5 : double(sign);
        const double anchor = centrePivot ? start / 2.0 : (sign < 0 ? start : 0.0);
        if (const auto snapped = drift::snap::snapEdge(placed, horizontal, anchor, scale, size,
                                                       targets, tolerance)) {
            out.insert(QLatin1String(sizeKey), snapped->size);
            out.insert(QLatin1String(guideKey), snapped->guide);
            out.insert(QLatin1String(distKey), snapped->distance);
        }
    };
    axis(dxSign, placed.size.width(), width, true, "width", "guideX", "distX");
    axis(dySign, placed.size.height(), height, false, "height", "guideY", "distY");
    return out;
}

QVariantMap PreviewController::clipAtCanvasPoint(double canvasX, double canvasY, int viewport) const
{
    // The preview lists the top track first, so the first hit is on top.
    for (const QVariant &item : clipsAtPlayhead(viewport)) {
        const QVariantMap box = item.toMap();
        if (canvasBoxContains(box, QPointF(canvasX, canvasY)))
            return box;
    }
    return {};
}

bool PreviewController::canvasBoxContains(const QVariantMap &box, const QPointF &point) const
{
    // A transform-layer outline is the group's frame. Pick through it to the actual clips.
    if (box.value(QStringLiteral("kind")).toString() == QLatin1String("transform"))
        return false;
    // A camera-projected box already includes its parents in canvas space.
    if (box.value(QStringLiteral("cameraActive")).toBool()) {
        QPolygonF quad;
        for (const QVariant &corner : box.value(QStringLiteral("quad")).toList())
            quad << corner.toPointF();
        return quad.size() == 4 && quad.containsPoint(point, Qt::OddEvenFill);
    }
    const QPointF local = mapToClipSpace(box, point.x(), point.y());
    const double x = box.value(QStringLiteral("x")).toDouble();
    const double y = box.value(QStringLiteral("y")).toDouble();
    const double w = box.value(QStringLiteral("width")).toDouble();
    const double h = box.value(QStringLiteral("height")).toDouble();
    const double rotation = box.value(QStringLiteral("rotation")).toDouble();
    const drift::ClipPose3d pose = previewBoxPose(box);
    if (pose.isActive()) {
        const QPolygonF quad = drift::projectedClipQuad(
            QRectF(x, y, w, h), rotation, pose,
            QSizeF(box.value(QStringLiteral("canvasWidth")).toDouble(),
                   box.value(QStringLiteral("canvasHeight")).toDouble()));
        return quad.containsPoint(local, Qt::OddEvenFill);
    }
    // Undo rotation about the centre to test in the clip's own frame.
    const double radians = qDegreesToRadians(rotation);
    const double dx = local.x() - (x + w / 2.0);
    const double dy = local.y() - (y + h / 2.0);
    const double lx = dx * std::cos(-radians) - dy * std::sin(-radians);
    const double ly = dx * std::sin(-radians) + dy * std::cos(-radians);
    return qAbs(lx) <= w / 2.0 && qAbs(ly) <= h / 2.0;
}

QVariantMap PreviewController::selectCanvasClip(const QPointF &canvasPoint, int viewport,
                                               bool additive, bool doubleTap)
{
    QList<QVariantMap> hits;
    for (const QVariant &item : clipsAtPlayhead(viewport)) {
        const QVariantMap box = item.toMap();
        if (!m_app.trackLocked(box.value(QStringLiteral("track")).toInt())
            && canvasBoxContains(box, canvasPoint)) {
            hits.append(box);
            if (additive)
                break;
        }
    }
    if (hits.isEmpty()) {
        if (!additive)
            m_app.clearSelection();
        return {};
    }

    QVariantMap hit = hits.constFirst();
    if (additive) {
        const int track = hit.value(QStringLiteral("track")).toInt();
        const int clip = hit.value(QStringLiteral("clip")).toInt();
        if (m_app.selectionContains(track, clip)) {
            QVariantList selection = m_app.selection();
            selection.removeIf([track, clip](const QVariant &entry) {
                const QVariantMap pair = entry.toMap();
                return pair.value(QStringLiteral("track")).toInt() == track
                       && pair.value(QStringLiteral("clip")).toInt() == clip;
            });
            m_app.setSelection(selection);
        } else {
            m_app.addToSelection(track, clip);
        }
        return hit;
    }

    const QString kind = hit.value(QStringLiteral("kind")).toString();
    const bool editText = doubleTap && (kind == QLatin1String("text")
                                       || kind == QLatin1String("subtitle"));
    if (!editText) {
        for (qsizetype i = 0; i < hits.size(); ++i) {
            const QVariantMap &candidate = hits.at(i);
            if (candidate.value(QStringLiteral("track")).toInt() == m_app.selectedTrack()
                && candidate.value(QStringLiteral("clip")).toInt() == m_app.selectedClip()) {
                hit = hits.at((i + 1) % hits.size());
                break;
            }
        }
    }

    m_app.selectClip(hit.value(QStringLiteral("track")).toInt(),
                     hit.value(QStringLiteral("clip")).toInt());
    hit.insert(QStringLiteral("editText"), editText);
    return hit;
}

QVariantMap PreviewController::planDrop(const QString &kind, const QString &payload,
                                           double canvasX, double canvasY) const
{
    if (kind == QLatin1String("transition"))
        return rejectDrop();
    if (kind == QLatin1String("audioEffect"))
        return rejectDrop(AppController::tr("Audio effects go on the timeline."));
    if (kind == QLatin1String("media")) {
        const drift::MediaAsset *asset =
            m_app.m_assetLibrary ? m_app.m_project.asset(m_app.m_assetLibrary->assetIdAt(payload.toInt())) : nullptr;
        if (!asset)
            return rejectDrop();
        if (asset->kind == drift::MediaKind::Audio)
            return rejectDrop(AppController::tr("Audio goes on the timeline."));
        return {{QStringLiteral("accepted"), true}, {QStringLiteral("mode"), QStringLiteral("canvas")}};
    }
    if (placeableClipType(kind))
        return {{QStringLiteral("accepted"), true}, {QStringLiteral("mode"), QStringLiteral("canvas")}};
    if (isClipTargetedKind(kind)) {
        const QVariantMap box = clipAtCanvasPoint(canvasX, canvasY);
        if (box.isEmpty())
            return rejectDrop(AppController::tr("Drop that onto a clip in the preview."));
        QVariantMap plan = box;
        plan.insert(QStringLiteral("accepted"), true);
        plan.insert(QStringLiteral("mode"), QStringLiteral("clip"));
        plan.insert(QStringLiteral("clip"), box.value(QStringLiteral("clip")));
        return plan;
    }
    return rejectDrop();
}

QVariantMap PreviewController::dropAsset(const QString &kind, const QString &payload,
                                              const QString &label, double canvasX, double canvasY)
{
    // Lands at the playhead, so the playhead has to hold still for it.
    if (m_app.m_playing)
        m_app.setPlaying(false);

    const QVariantMap plan = planDrop(kind, payload, canvasX, canvasY);
    // A refusal's message is the caller's to show: it knows whether a toast fits.
    if (!plan.value(QStringLiteral("accepted")).toBool())
        return plan;
    const double at = drift::usToSeconds(m_app.m_playheadUs);

    if (plan.value(QStringLiteral("mode")).toString() == QLatin1String("clip")) {
        const int track = plan.value(QStringLiteral("track")).toInt();
        const int clip = plan.value(QStringLiteral("clip")).toInt();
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
    m_app.mcp()->beginBatch();
    if (kind == QLatin1String("shape"))
        m_app.addShapeClipAt(payload, -1, at);
    else if (kind == QLatin1String("sticker"))
        m_app.addStickerClip(payload, at, -1);
    else if (kind == QLatin1String("emoji"))
        m_app.addEmojiClip(payload, label, at, -1);
    else if (kind == QLatin1String("textStyle"))
        m_app.addTextClip(QString(), at, payload, -1);
    else if (kind == QLatin1String("adjustment"))
        m_app.addAdjustmentClipAt(-1, at);
    if (kind != QLatin1String("adjustment") && m_app.m_selectedTrack >= 0
        && m_app.m_selectedTrack < m_app.m_project.tracks().size()
        && m_app.m_selectedClip >= 0 && m_app.m_selectedClip < m_app.m_project.tracks().at(m_app.m_selectedTrack).clips.size()) {
        drift::Clip &added = m_app.m_project.tracks()[m_app.m_selectedTrack].clips[m_app.m_selectedClip];
        added.positionX = {};
        added.positionY = {};
        added.positionX.setKeyframe(0, qBound(0.0, canvasX, double(m_app.m_project.width())));
        added.positionY.setKeyframe(0, qBound(0.0, canvasY, double(m_app.m_project.height())));
    }
    m_app.mcp()->endBatch(AppController::tr("Add to preview"), true);
    return plan;
}

QVariantList PreviewController::clipsAtPlayhead(int viewport) const
{
    QVariantList out;
    const int canvasWidth = m_app.m_project.width();
    const int canvasHeight = m_app.m_project.height();
    if (canvasWidth <= 0 || canvasHeight <= 0)
        return out;

    const QList<drift::Track> &tracks = m_app.m_project.tracks();
    const QList<drift::TransformParent> parents =
        drift::transformParentsAt(m_app.m_project, m_app.m_playheadUs, 1.0);
    QMatrix4x4 view;
    const bool cameraActive = viewProjection(&view, viewport);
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
        QVariantList parentChain;
        for (const int layer : drift::transformLayersCovering(tracks, trackIndex)) {
            for (int c = 0; c < tracks.at(layer).clips.size(); ++c) {
                const drift::Clip &candidate = tracks.at(layer).clips.at(c);
                if (tracks.at(layer).hidden || !candidate.containsTime(m_app.m_playheadUs))
                    continue;
                parentChain.prepend(QVariantMap{{QStringLiteral("track"), layer},
                                                {QStringLiteral("clip"), c},
                                                {QStringLiteral("name"), candidate.name}});
            }
        }
        const QVariantList parentMatrix = transformToList(parent.matrix);
        QString parentSig;
        if (parent.hasParent) {
            for (const QVariant &v : parentMatrix)
                parentSig += QString::number(v.toDouble(), 'g', 6) + QLatin1Char(',');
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
            QVariantMap entry{
                {QStringLiteral("track"), trackIndex},
                {QStringLiteral("clip"), clipIndex},
                {QStringLiteral("kind"), isTransform ? QStringLiteral("transform")
                                                     : drift::clipTypeToString(clip.type)},
                {QStringLiteral("childCount"), childCount},
                {QStringLiteral("parentActive"), parent.hasParent},
                {QStringLiteral("parentAffine"), parent.matrix.isAffine()},
                {QStringLiteral("parent"), parentMatrix},
                {QStringLiteral("parentMatrix"), liftHomography(parent.matrix)},
                {QStringLiteral("parentOpacity"), parent.opacity},
                {QStringLiteral("parentSig"), parentSig},
                {QStringLiteral("parents"), parentChain},
                {QStringLiteral("name"), clip.name},
                {QStringLiteral("pixelSize"), clip.textStyle.pixelSize},
                {QStringLiteral("layer3d"), clip.layer3d},
                {QStringLiteral("canvasWidth"), canvasWidth},
                {QStringLiteral("canvasHeight"), canvasHeight},
            };
            insertBoxLayout(entry, clip, relative, QSizeF(canvasWidth, canvasHeight));
            insertBoxPose(entry, clip, relative, canvasHeight);
            if (clip.type == drift::ClipType::Procedural) {
                // The scene last built for the clip, as the selection's guide box uses. A script
                // with its own camera is a flat picture, so it keeps the rect.
                drift::ProceduralClipReport report;
                if (drift::ProceduralDiagnostics::shared().clip(clip.id.toStdString(), &report) && report.scene
                    && report.scene->aabbValid && !report.scene->hasCamera) {
                    const auto &lo = report.scene->aabbMin;
                    const auto &hi = report.scene->aabbMax;
                    entry.insert(QStringLiteral("boundsCentreX"), (lo[0] + hi[0]) * 0.5);
                    entry.insert(QStringLiteral("boundsCentreY"), (lo[1] + hi[1]) * 0.5);
                    entry.insert(QStringLiteral("boundsCentreZ"), (lo[2] + hi[2]) * 0.5);
                }
            }
            // Where the box lands on screen, through its own pose, every parent and the camera.
            {
                const QRectF rect(entry.value(QStringLiteral("x")).toDouble(),
                                  entry.value(QStringLiteral("y")).toDouble(),
                                  entry.value(QStringLiteral("width")).toDouble(),
                                  entry.value(QStringLiteral("height")).toDouble());
                const double spin = entry.value(QStringLiteral("rotation")).toDouble();
                const drift::ClipPose3d pose = previewBoxPose(entry);
                QMatrix4x4 placed;
                if (cameraActive) {
                    placed = drift::viewQuadToCanvas(view, rect, spin, false, false, pose,
                                                     parent.matrix, parent.hasParent,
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
                QVariantList quad;
                for (const QPointF &p : drift::projectedQuad(placed))
                    quad.append(p);
                // The 3D view can look past a clip or stand inside it; a box partly behind the eye
                // has no outline to draw.
                if (mode3d && quad.isEmpty())
                    continue;
                entry.insert(QStringLiteral("quad"), quad);
            }
            // The overlay reads this to take its 3D drawing path: under a camera the box is drawn
            // and dragged through the camera's projection rather than straight onto the canvas.
            entry.insert(QStringLiteral("cameraActive"), cameraActive);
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

void PreviewController::applyGroupTransform(const QVariantList &startBoxes, double pivotX,
                                            double pivotY, double scaleX, double scaleY,
                                            double rotationDeg, double dx, double dy)
{
    const double rad = rotationDeg * M_PI / 180.0;
    const double cs = std::cos(rad);
    const double sn = std::sin(rad);
    const bool scaled = scaleX != 1.0 || scaleY != 1.0;
    for (const QVariant &value : startBoxes) {
        const QVariantMap box = value.toMap();
        const int trackIndex = box.value(QStringLiteral("track")).toInt();
        const int clipIndex = box.value(QStringLiteral("clip")).toInt();
        const QPointF c = mapFromClipSpace(box, box.value(QStringLiteral("positionX")).toDouble(),
                                           box.value(QStringLiteral("positionY")).toDouble());
        const double rx = (c.x() - pivotX) * scaleX;
        const double ry = (c.y() - pivotY) * scaleY;
        const QPointF moved(pivotX + cs * rx - sn * ry + dx, pivotY + sn * rx + cs * ry + dy);
        const QPointF local = mapToClipSpace(box, moved.x(), moved.y());
        if (scaled) {
            m_app.previewSetClipPlacement(trackIndex, clipIndex, local.x(), local.y(),
                                          box.value(QStringLiteral("scaleX"), 1.0).toDouble() * std::abs(scaleX),
                                          box.value(QStringLiteral("scaleY"), 1.0).toDouble() * std::abs(scaleY));
        } else {
            m_app.previewSetClipPosition(trackIndex, clipIndex, local.x(), local.y());
        }
        if (rotationDeg != 0.0) {
            double deg = std::fmod(box.value(QStringLiteral("rotation")).toDouble() + rotationDeg, 360.0);
            if (deg > 180.0)
                deg -= 360.0;
            if (deg <= -180.0)
                deg += 360.0;
            m_app.previewSetClipRotation(trackIndex, clipIndex, deg);
        }
    }
}

QPointF PreviewController::mapToClipSpace(const QVariantMap &box, double x, double y) const
{
    bool invertible = false;
    const QTransform inverse = previewBoxParent(box).inverted(&invertible);
    return invertible ? inverse.map(QPointF(x, y)) : QPointF(x, y);
}

QPointF PreviewController::mapFromClipSpace(const QVariantMap &box, double x, double y) const
{
    return previewBoxParent(box).map(QPointF(x, y));
}

QMatrix4x4 PreviewController::parentOverlayMatrix(const QVariantMap &box, double scale) const
{
    if (scale <= 0.0)
        return {};
    QMatrix4x4 m;
    m.scale(float(scale), float(scale));
    m *= liftHomography(previewBoxParent(box));
    m.scale(float(1.0 / scale), float(1.0 / scale));
    return m;
}

QVariantMap PreviewController::depthEffectEditorState() const
{
    QVariantMap out;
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

    QVariantList effects;
    const drift::TimeUs relative = m_app.m_playheadUs - stack.timelineStart;
    for (int i = 0; i < stack.effects.size(); ++i) {
        const drift::Effect &effect = stack.effects.at(i);
        if (!effect.enabled)
            continue;
        if (effect.catalogId != QLatin1String("depth.relight")
            && effect.catalogId != QLatin1String("depth.focus")) {
            continue;
        }
        const EffectPresetEntry *def = effectDefForId(effect.catalogId);
        if (!def)
            continue;
        const QMap<QString, QVariant> params =
            resolvedEffectParameters(effect.resolvedAt(relative), *def);
        QVariantMap map;
        for (auto it = params.constBegin(); it != params.constEnd(); ++it)
            map.insert(it.key(), it.value());
        effects.append(QVariantMap{{QStringLiteral("index"), i},
                                   {QStringLiteral("catalogId"), effect.catalogId},
                                   {QStringLiteral("params"), map}});
    }
    if (effects.isEmpty())
        return out;

    // Effect coordinates are normalized to the clip's own frame, the same frame masks use.
    const drift::TimeUs clipRelative = m_app.m_playheadUs - media.timelineStart;
    out.insert(QStringLiteral("hasFrame"), true);
    out.insert(QStringLiteral("canvasWidth"), m_app.m_project.width());
    out.insert(QStringLiteral("canvasHeight"), m_app.m_project.height());
    insertBoxLayout(out, media, clipRelative, QSizeF(m_app.m_project.width(), m_app.m_project.height()));
    insertBoxPose(out, media, clipRelative, m_app.m_project.height());
    out.insert(QStringLiteral("hasDepth"), !media.depthPath.isEmpty());
    out.insert(QStringLiteral("effects"), effects);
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
    if (!parents.isEmpty() && parents.at(m_app.m_selectedTrack).hasParent) {
        const QTransform &parent = parents.at(m_app.m_selectedTrack).matrix;
        if (!parent.isAffine())
            return false;
        out->parent = drift::worldParentFromAffine(parent, canvas);
    }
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

QVariantList PreviewController::depthLights3d() const
{
    QVariantList out;
    SelectedModelLights model;
    if (selectedModelLights(&model)) {
        for (int n = 0; n < drift::kModelLightCount; ++n) {
            const drift::ModelLight &light = model.source.lights[size_t(n)];
            QPointF at;
            if (!light.enabled || !projectToCanvas(model.view, model.lightWorld(light), &at))
                continue;
            QVariantMap entry{{QStringLiteral("effect"), -1},
                              {QStringLiteral("light"), n + 1},
                              {QStringLiteral("prefix"), QStringLiteral("model3d.light%1_").arg(n + 1)},
                              {QStringLiteral("x"), at.x()},
                              {QStringLiteral("y"), at.y()},
                              {QStringLiteral("z"), light.z},
                              {QStringLiteral("zMin"), clampedModelLightValue(n + 1, QStringLiteral("z"), -1e9)},
                              {QStringLiteral("zMax"), clampedModelLightValue(n + 1, QStringLiteral("z"), 1e9)},
                              {QStringLiteral("spot"), false},
                              {QStringLiteral("color"), light.color.name()}};
            QPointF aim;
            if (light.cone < 179.5
                && projectToCanvas(model.view, model.parent.map(model.frame.aimWorld(light.aimX, light.aimY)), &aim)) {
                entry.insert(QStringLiteral("spot"), true);
                entry.insert(QStringLiteral("aimX"), aim.x());
                entry.insert(QStringLiteral("aimY"), aim.y());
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
        QVariantMap entry{{QStringLiteral("effect"), light.effectIndex},
                          {QStringLiteral("light"), light.light},
                          {QStringLiteral("prefix"), QStringLiteral("fx.%1.light%2_").arg(light.effectIndex).arg(light.light)},
                          {QStringLiteral("x"), at.x()},
                          {QStringLiteral("y"), at.y()},
                          {QStringLiteral("z"), params.z()},
                          {QStringLiteral("zMin"), -1.0},
                          {QStringLiteral("zMax"), 1.0},
                          {QStringLiteral("spot"), false},
                          {QStringLiteral("color"), light.color.name()}};
        QPointF aim;
        if (light.spot && projectToCanvas(relief.view, relief.placement.toWorld(light.aim), &aim)) {
            entry.insert(QStringLiteral("spot"), true);
            entry.insert(QStringLiteral("aimX"), aim.x());
            entry.insert(QStringLiteral("aimY"), aim.y());
        }
        out.append(entry);
    }
    return out;
}

QVariantMap PreviewController::moveDepthLight3d(int effectIndex, int light, double canvasX, double canvasY) const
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
        return {{QStringLiteral("x"), clampedModelLightValue(light, QStringLiteral("x"), params.x())},
                {QStringLiteral("y"), clampedModelLightValue(light, QStringLiteral("y"), params.y())},
                {QStringLiteral("z"), clampedModelLightValue(light, QStringLiteral("z"), params.z())}};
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
        return {{QStringLiteral("x"), params.x()}, {QStringLiteral("y"), params.y()}, {QStringLiteral("z"), params.z()}};
    }
    return {};
}

QVariantMap PreviewController::aimDepthLight3d(int effectIndex, double canvasX, double canvasY) const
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
        return {{QStringLiteral("aimX"), std::clamp(double(hit.x()), 0.0, 1.0)},
                {QStringLiteral("aimY"), std::clamp(double(hit.y()), 0.0, 1.0)}};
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
    return {{QStringLiteral("aimX"), std::clamp(uv.x(), 0.0, 1.0)}, {QStringLiteral("aimY"), std::clamp(uv.y(), 0.0, 1.0)}};
}

QVariantMap PreviewController::maskEditorState() const
{
    QVariantMap out;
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
    QVariantList layers;

    const auto appendLayer = [&](const drift::Clip &adjustment, int trackIndex, int clipIndex) {
        // Resolved, so a handle sits where the animation actually puts the mask this frame rather
        // than on its static value.
        const drift::TimeUs maskTimeUs = m_app.m_playheadUs - adjustment.timelineStart;
        const drift::Mask resolved = adjustment.mask.isAnimated()
                                         ? adjustment.mask.resolvedAt(maskTimeUs)
                                         : adjustment.mask;
        QVariantMap layer{
            {QStringLiteral("id"), adjustment.id},
            {QStringLiteral("track"), trackIndex},
            {QStringLiteral("clip"), clipIndex},
            {QStringLiteral("selected"), adjustment.id == selectedAdjustmentId},
            {QStringLiteral("animated"), adjustment.mask.isAnimated()},
            {QStringLiteral("mask"), maskToMap(resolved, adjustment.timelineStart)},
        };
        if (resolved.shape == drift::MaskShape::Freeform && !resolved.vertices.isEmpty()) {
            QSizeF size;
            const QVector<QPointF> anchors = drift::vertexPositions(resolved.vertices);
            const QPointF centre = MaskEditSession::bounds(QList<QPointF>(anchors.begin(), anchors.end()), &size);
            layer.insert(QStringLiteral("bounds"), QVariantMap{{QStringLiteral("x"), centre.x()},
                                                              {QStringLiteral("y"), centre.y()},
                                                              {QStringLiteral("w"), size.width()},
                                                              {QStringLiteral("h"), size.height()}});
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
    QVariantMap frame;
    if (hostClip >= 0) {
        frame = clipFrameMap(hostTrack, hostClip);
    } else {
        const drift::TransformParent parent =
            hostTrack >= 0 ? m_app.transformParentFor(hostTrack) : drift::TransformParent{};
        const drift::ClipPose3d noPose;
        frame = {{QStringLiteral("x"), 0.0},
                 {QStringLiteral("y"), 0.0},
                 {QStringLiteral("width"), m_app.m_project.width()},
                 {QStringLiteral("height"), m_app.m_project.height()},
                 {QStringLiteral("rotation"), 0.0},
                 {QStringLiteral("rotationX"), noPose.rotationX},
                 {QStringLiteral("rotationY"), noPose.rotationY},
                 {QStringLiteral("z"), noPose.positionZ},
                 {QStringLiteral("perspective"), noPose.perspective},
                 {QStringLiteral("parentActive"), parent.hasParent},
                 {QStringLiteral("parent"), transformToList(parent.matrix)}};
    }

    out.insert(QStringLiteral("hostTrack"), hostTrack);
    out.insert(QStringLiteral("hostClip"), hostClip);
    out.insert(QStringLiteral("hasFrame"), hostTrack < 0 || hostClip >= 0);
    out.insert(QStringLiteral("canvasWidth"), m_app.m_project.width());
    out.insert(QStringLiteral("canvasHeight"), m_app.m_project.height());
    out.insert(QStringLiteral("layers"), layers);
    for (auto it = frame.cbegin(); it != frame.cend(); ++it)
        out.insert(it.key(), it.value());
    return out;
}

QVariantMap PreviewController::clipFrameMap(int trackIndex, int clipIndex) const
{
    const drift::Clip &clip = m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const drift::TimeUs relative = m_app.m_playheadUs - clip.timelineStart;
    // A host moved by a transform layer: the handles are placed through that parent too.
    const drift::TransformParent parent = m_app.transformParentFor(trackIndex);
    QVariantMap frame{{QStringLiteral("canvasWidth"), m_app.m_project.width()},
                      {QStringLiteral("canvasHeight"), m_app.m_project.height()},
                      {QStringLiteral("hasFrame"), true},
                      {QStringLiteral("parentActive"), parent.hasParent},
                      {QStringLiteral("parent"), transformToList(parent.matrix)}};
    insertBoxLayout(frame, clip, relative, QSizeF(m_app.m_project.width(), m_app.m_project.height()));
    if (clip.type != drift::ClipType::Model3d)
        insertBoxPose(frame, clip, relative, m_app.m_project.height());
    else
        frame.insert(QStringLiteral("perspective"), drift::ClipPose3d().perspective);
    return frame;
}

QVariantMap PreviewController::maskingFrame() const
{
    const QVariantMap target = m_app.masking()->maskTarget();
    const QString kind = target.value(QStringLiteral("kind")).toString();
    const int trackIndex = target.value(QStringLiteral("track")).toInt();
    const int clipIndex = target.value(QStringLiteral("clip")).toInt();
    const bool isClip = kind == QStringLiteral("clip");
    const bool isAdjustment = kind == QStringLiteral("adjustment");
    if (!isClip && !isAdjustment) {
        return {{QStringLiteral("hasFrame"), false},
                {QStringLiteral("inside"), false},
                {QStringLiteral("canvasWidth"), m_app.m_project.width()},
                {QStringLiteral("canvasHeight"), m_app.m_project.height()}};
    }

    const drift::Clip &clip = m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const bool inside = clip.containsTime(m_app.m_playheadUs);
    if (isClip) {
        QVariantMap out = clipFrameMap(trackIndex, clipIndex);
        out.insert(QStringLiteral("inside"), inside);
        out.insert(QStringLiteral("hasFrame"), inside);
        return out;
    }
    // A standalone adjustment masks the canvas composited so far, so its frame is the canvas.
    return {{QStringLiteral("x"), 0.0},
            {QStringLiteral("y"), 0.0},
            {QStringLiteral("width"), m_app.m_project.width()},
            {QStringLiteral("height"), m_app.m_project.height()},
            {QStringLiteral("rotation"), 0.0},
            {QStringLiteral("canvasWidth"), m_app.m_project.width()},
            {QStringLiteral("canvasHeight"), m_app.m_project.height()},
            {QStringLiteral("hasFrame"), inside},
            {QStringLiteral("inside"), inside}};
}

QVariantMap PreviewController::trackerFrameOf(int trackIndex, int clipIndex) const
{
    if (!m_app.isValidClipIndex(trackIndex, clipIndex)) {
        return {{QStringLiteral("hasFrame"), false},
                {QStringLiteral("inside"), false},
                {QStringLiteral("canvasWidth"), m_app.m_project.width()},
                {QStringLiteral("canvasHeight"), m_app.m_project.height()}};
    }
    const bool inside = m_app.m_project.tracks().at(trackIndex).clips.at(clipIndex).containsTime(m_app.m_playheadUs);
    QVariantMap out = clipFrameMap(trackIndex, clipIndex);
    out.insert(QStringLiteral("inside"), inside);
    out.insert(QStringLiteral("hasFrame"), inside);
    return out;
}

bool PreviewController::resetSceneCamera(int trackIndex, int clipIndex)
{
    if (trackIndex < 0) {
        const QVariantMap state = m_app.cameraStateAtPlayhead();
        if (!state.value(QStringLiteral("active")).toBool())
            return false;
        trackIndex = state.value(QStringLiteral("track")).toInt();
        clipIndex = state.value(QStringLiteral("clip")).toInt();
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
