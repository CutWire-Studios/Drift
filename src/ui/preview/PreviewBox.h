#pragma once

#include "app/editor/MaskView.h"
#include "engine/render3d/scene/ClipTransform3d.h"

#include <QList>
#include <QMatrix4x4>
#include <QPointF>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// A clip's place on the canvas at the playhead, as the preview overlays and gizmos see it: the
// layout rect and pose, the parent transform it is drawn through, and the canvas it sits on.
// Frames (maskingFrame, trackerFrameOf) and the clipsAtPlayhead boxes are both this shape; a
// frame leaves the identity fields (track, clip, kind, name) at their defaults.
struct PreviewParentRef
{
    Q_GADGET
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
public:
    int track = -1;
    int clip = -1;
    QString name;
    bool operator==(const PreviewParentRef &) const = default;
};

struct PreviewBox
{
    Q_GADGET
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(int childCount MEMBER childCount FINAL)
    Q_PROPERTY(double canvasWidth MEMBER canvasWidth FINAL)
    Q_PROPERTY(double canvasHeight MEMBER canvasHeight FINAL)
    Q_PROPERTY(bool hasFrame MEMBER hasFrame FINAL)
    Q_PROPERTY(bool inside MEMBER inside FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double width MEMBER width FINAL)
    Q_PROPERTY(double height MEMBER height FINAL)
    Q_PROPERTY(double rotation MEMBER rotation FINAL)
    Q_PROPERTY(double positionX MEMBER positionX FINAL)
    Q_PROPERTY(double positionY MEMBER positionY FINAL)
    Q_PROPERTY(double scaleX MEMBER scaleX FINAL)
    Q_PROPERTY(double scaleY MEMBER scaleY FINAL)
    Q_PROPERTY(double frameW MEMBER frameW FINAL)
    Q_PROPERTY(double frameH MEMBER frameH FINAL)
    Q_PROPERTY(double rotationX MEMBER rotationX FINAL)
    Q_PROPERTY(double rotationY MEMBER rotationY FINAL)
    Q_PROPERTY(double z MEMBER z FINAL)
    Q_PROPERTY(double perspective MEMBER perspective FINAL)
    Q_PROPERTY(double anchorX MEMBER anchorX FINAL)
    Q_PROPERTY(double anchorY MEMBER anchorY FINAL)
    Q_PROPERTY(double anchorZ MEMBER anchorZ FINAL)
    Q_PROPERTY(bool hasAnchorX MEMBER hasAnchorX FINAL)
    Q_PROPERTY(bool hasAnchorY MEMBER hasAnchorY FINAL)
    Q_PROPERTY(bool layer3d MEMBER layer3d FINAL)
    Q_PROPERTY(int pixelSize MEMBER pixelSize FINAL)
    Q_PROPERTY(QString textLayoutMode MEMBER textLayoutMode FINAL)
    Q_PROPERTY(QRectF textInkGuide MEMBER textInkGuide FINAL)
    Q_PROPERTY(bool parentActive MEMBER parentActive FINAL)
    Q_PROPERTY(bool parentAffine MEMBER parentAffine FINAL)
    Q_PROPERTY(QList<double> parent MEMBER parent FINAL)
    Q_PROPERTY(QMatrix4x4 parentMatrix MEMBER parentMatrix FINAL)
    Q_PROPERTY(double parentOpacity MEMBER parentOpacity FINAL)
    Q_PROPERTY(QString parentSig MEMBER parentSig FINAL)
    Q_PROPERTY(QList<drift::PreviewParentRef> parents MEMBER parents FINAL)
    Q_PROPERTY(bool hasBoundsCentre MEMBER hasBoundsCentre FINAL)
    Q_PROPERTY(double boundsCentreX MEMBER boundsCentreX FINAL)
    Q_PROPERTY(double boundsCentreY MEMBER boundsCentreY FINAL)
    Q_PROPERTY(double boundsCentreZ MEMBER boundsCentreZ FINAL)
    Q_PROPERTY(bool cameraActive MEMBER cameraActive FINAL)
    Q_PROPERTY(QList<QPointF> quad MEMBER quad FINAL)
    Q_PROPERTY(double amount MEMBER amount FINAL)
    Q_PROPERTY(double amount2 MEMBER amount2 FINAL)
public:
    int track = -1;
    int clip = -1;
    QString kind;
    QString name;
    int childCount = 0;
    double canvasWidth = 0.0;
    double canvasHeight = 0.0;
    bool hasFrame = false;
    bool inside = false;
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
    double rotation = 0.0;
    double positionX = 0.0;
    double positionY = 0.0;
    double scaleX = 1.0;
    double scaleY = 1.0;
    double frameW = 0.0;
    double frameH = 0.0;
    double rotationX = 0.0;
    double rotationY = 0.0;
    double z = 0.0;
    double perspective = drift::kDefaultClipPerspective;
    double anchorX = 0.0;
    double anchorY = 0.0;
    double anchorZ = 0.0;
    bool hasAnchorX = false;
    bool hasAnchorY = false;
    bool layer3d = false;
    int pixelSize = 0;
    QString textLayoutMode;
    QRectF textInkGuide;
    bool parentActive = false;
    bool parentAffine = false;
    QList<double> parent;
    QMatrix4x4 parentMatrix;
    double parentOpacity = 1.0;
    QString parentSig;
    QList<PreviewParentRef> parents;
    bool hasBoundsCentre = false;
    double boundsCentreX = 0.0;
    double boundsCentreY = 0.0;
    double boundsCentreZ = 0.0;
    // Under a camera the box is projected: its corners on the canvas, and the flag that says so.
    bool cameraActive = false;
    // The clip's own switch: in the program preview the scene camera does not place this box.
    bool ignoreCamera = false;
    // Under a 3D transform layer a model is placed in the layer's space rather than on its card.
    bool parent3d = false;
    QMatrix4x4 parentWorld;
    QMatrix4x4 parentEyeView;
    // Kind "sceneNode": a Transform node of the clip's scene graph. x, y and z are its place around a
    // nominal rect, in the space of what comes after it (parentWorld), and the fixed flags say which of
    // its inputs a wire sets.
    QString node;
    double scaleZ = 1.0;
    bool moveFixed = false;
    bool rotateFixed = false;
    bool scaleFixed = false;
    QList<QPointF> quad;
    // The readout of the last drag (applyGizmoDrag and applyGroupGizmoDrag).
    double amount = 0.0;
    double amount2 = 0.0;
    bool operator==(const PreviewBox &) const = default;
};

// The selection's anchor point for the 3D inspector: in its own frame and through the transform
// layers over it. `valid` is false when the selection is not under the playhead.
struct PreviewSelectionPositions
{
    Q_GADGET
    Q_PROPERTY(bool valid MEMBER valid FINAL)
    Q_PROPERTY(double localX MEMBER localX FINAL)
    Q_PROPERTY(double localY MEMBER localY FINAL)
    Q_PROPERTY(double localZ MEMBER localZ FINAL)
    Q_PROPERTY(double worldX MEMBER worldX FINAL)
    Q_PROPERTY(double worldY MEMBER worldY FINAL)
    Q_PROPERTY(double worldZ MEMBER worldZ FINAL)
public:
    bool valid = false;
    double localX = 0.0;
    double localY = 0.0;
    double localZ = 0.0;
    double worldX = 0.0;
    double worldY = 0.0;
    double worldZ = 0.0;
    bool operator==(const PreviewSelectionPositions &) const = default;
};

// One world axis for the corner axis widget: its direction on screen and how far it points at
// the viewer.
struct PreviewViewAxis
{
    Q_GADGET
    Q_PROPERTY(QString axis MEMBER axis FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double depth MEMBER depth FINAL)
public:
    QString axis;
    double x = 0.0;
    double y = 0.0;
    double depth = 0.0;
    bool operator==(const PreviewViewAxis &) const = default;
};

struct SceneCameraEntry
{
    Q_GADGET
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(bool active MEMBER active FINAL)
public:
    int track = -1;
    int clip = -1;
    QString name;
    double start = 0.0;
    bool active = false;
    bool operator==(const SceneCameraEntry &) const = default;
};

// One polyline of a gizmo handle or a light's symbol, in overlay px.
struct GizmoStroke
{
    Q_GADGET
    Q_PROPERTY(QList<QPointF> points MEMBER points FINAL)
public:
    QList<QPointF> points;
    bool operator==(const GizmoStroke &) const = default;
};

// A scene light as the 3D viewport draws it, in overlay px. `lines` show where the light goes (the
// cone of a spot, parallel rays for a directional light) and, like the target, are the selected
// light's only.
struct SceneLightMarker
{
    Q_GADGET
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(bool selected MEMBER selected FINAL)
    Q_PROPERTY(bool warning MEMBER warning FINAL)
    Q_PROPERTY(QPointF position MEMBER position FINAL)
    Q_PROPERTY(bool hasTarget MEMBER hasTarget FINAL)
    Q_PROPERTY(QPointF target MEMBER target FINAL)
    Q_PROPERTY(QList<drift::GizmoStroke> lines MEMBER lines FINAL)
public:
    int track = -1;
    int clip = -1;
    QString name;
    QString color;
    bool selected = false;
    bool warning = false;
    QPointF position;
    bool hasTarget = false;
    QPointF target;
    QList<GizmoStroke> lines;
    bool operator==(const SceneLightMarker &) const = default;
};

// The selected camera's focus plane as the 3D viewport draws it while its depth of field is on, in
// overlay px: the frame at the focus distance and the handle on the view axis that drags it.
// `distance` is the focus distance in project px, where a drag starts from.
struct CameraFocusPlane
{
    Q_GADGET
    Q_PROPERTY(bool valid MEMBER valid FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(double distance MEMBER distance FINAL)
    Q_PROPERTY(QList<drift::GizmoStroke> lines MEMBER lines FINAL)
    Q_PROPERTY(bool hasHandle MEMBER hasHandle FINAL)
    Q_PROPERTY(QPointF handle MEMBER handle FINAL)
public:
    bool valid = false;
    int track = -1;
    int clip = -1;
    double distance = 0.0;
    QList<GizmoStroke> lines;
    bool hasHandle = false;
    QPointF handle;
    bool operator==(const CameraFocusPlane &) const = default;
};

struct GizmoHandleView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(double alpha MEMBER alpha FINAL)
    Q_PROPERTY(QList<drift::GizmoStroke> front MEMBER front FINAL)
    Q_PROPERTY(QList<drift::GizmoStroke> back MEMBER back FINAL)
    Q_PROPERTY(QList<QPointF> head MEMBER head FINAL)
public:
    QString id;
    QString kind;
    double alpha = 1.0;
    QList<GizmoStroke> front;
    QList<GizmoStroke> back;
    QList<QPointF> head;
    bool operator==(const GizmoHandleView &) const = default;
};

struct GizmoGeometryView
{
    Q_GADGET
    Q_PROPERTY(bool valid MEMBER valid FINAL)
    Q_PROPERTY(QPointF origin MEMBER origin FINAL)
    Q_PROPERTY(QList<drift::GizmoHandleView> handles MEMBER handles FINAL)
public:
    bool valid = false;
    QPointF origin;
    QList<GizmoHandleView> handles;
    bool operator==(const GizmoGeometryView &) const = default;
};

// How a gizmo drag is held: snap (steps by the snap settings), axis ("x", "y" or "z" to constrain),
// plane (with axis: the plane without it), orientation ("world", "local" or "view", replacing the
// gizmo's for the lock; empty keeps it) and, with hasTyped, a typed number that replaces the
// pointer (units, degrees or a factor).
struct GizmoDragOptions
{
    Q_GADGET
    Q_PROPERTY(bool snap MEMBER snap FINAL)
    Q_PROPERTY(QString axis MEMBER axis FINAL)
    Q_PROPERTY(bool plane MEMBER plane FINAL)
    Q_PROPERTY(QString orientation MEMBER orientation FINAL)
    Q_PROPERTY(bool hasTyped MEMBER hasTyped FINAL)
    Q_PROPERTY(double typed MEMBER typed FINAL)
public:
    bool snap = false;
    QString axis;
    bool plane = false;
    QString orientation;
    bool hasTyped = false;
    double typed = 0.0;
    bool operator==(const GizmoDragOptions &) const = default;
};

// A guide line of an axis or plane lock, in overlay px.
struct GizmoLockGuide
{
    Q_GADGET
    Q_PROPERTY(QString axis MEMBER axis FINAL)
    Q_PROPERTY(double x1 MEMBER x1 FINAL)
    Q_PROPERTY(double y1 MEMBER y1 FINAL)
    Q_PROPERTY(double x2 MEMBER x2 FINAL)
    Q_PROPERTY(double y2 MEMBER y2 FINAL)
public:
    QString axis;
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 0.0;
    double y2 = 0.0;
    bool operator==(const GizmoLockGuide &) const = default;
};

// Extra snap targets for snapMove/snapResize: x and y lines in canvas px (other clips' edges and
// centres), and lock ("x" or "y") to keep the pull off the locked axis of a move.
struct PreviewSnapOptions
{
    Q_GADGET
    Q_PROPERTY(QList<double> x MEMBER x FINAL)
    Q_PROPERTY(QList<double> y MEMBER y FINAL)
    Q_PROPERTY(QString lock MEMBER lock FINAL)
public:
    QList<double> x;
    QList<double> y;
    QString lock;
    bool operator==(const PreviewSnapOptions &) const = default;
};

// The box's new rect origin after a body drag; guides are canvas px, -1 when not engaged.
// `valid` is false when the plane is seen edge-on and has no point under the pointer.
struct PreviewSnapMove
{
    Q_GADGET
    Q_PROPERTY(bool valid MEMBER valid FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double guideX MEMBER guideX FINAL)
    Q_PROPERTY(double guideY MEMBER guideY FINAL)
public:
    bool valid = false;
    double x = 0.0;
    double y = 0.0;
    double guideX = -1.0;
    double guideY = -1.0;
    bool operator==(const PreviewSnapMove &) const = default;
};

// A resize snapped per axis, with how far each was pulled (-1 when it was not).
struct PreviewSnapResize
{
    Q_GADGET
    Q_PROPERTY(double width MEMBER width FINAL)
    Q_PROPERTY(double height MEMBER height FINAL)
    Q_PROPERTY(double guideX MEMBER guideX FINAL)
    Q_PROPERTY(double guideY MEMBER guideY FINAL)
    Q_PROPERTY(double distX MEMBER distX FINAL)
    Q_PROPERTY(double distY MEMBER distY FINAL)
public:
    double width = 0.0;
    double height = 0.0;
    double guideX = -1.0;
    double guideY = -1.0;
    double distX = -1.0;
    double distY = -1.0;
    bool operator==(const PreviewSnapResize &) const = default;
};

// What an asset dropped on the preview does: mode "canvas" (a new overlay), "clip" (onto the clip
// whose rect this carries) or "none", with the reason in `message` when there is one.
struct PreviewDropPlan
{
    Q_GADGET
    Q_PROPERTY(bool accepted MEMBER accepted FINAL)
    Q_PROPERTY(QString mode MEMBER mode FINAL)
    Q_PROPERTY(QString message MEMBER message FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double width MEMBER width FINAL)
    Q_PROPERTY(double height MEMBER height FINAL)
    Q_PROPERTY(double rotation MEMBER rotation FINAL)
public:
    bool accepted = false;
    QString mode = QStringLiteral("none");
    QString message;
    int track = -1;
    int clip = -1;
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
    double rotation = 0.0;
    bool operator==(const PreviewDropPlan &) const = default;
};

// A light of the selected clip as the 3D view stands it, in canvas px (see depthLights3d). aimX/Y
// only mean something for a spot.
struct DepthLight3dView
{
    Q_GADGET
    Q_PROPERTY(int effect MEMBER effect FINAL)
    Q_PROPERTY(int light MEMBER light FINAL)
    Q_PROPERTY(QString prefix MEMBER prefix FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double z MEMBER z FINAL)
    Q_PROPERTY(double zMin MEMBER zMin FINAL)
    Q_PROPERTY(double zMax MEMBER zMax FINAL)
    Q_PROPERTY(bool spot MEMBER spot FINAL)
    Q_PROPERTY(double aimX MEMBER aimX FINAL)
    Q_PROPERTY(double aimY MEMBER aimY FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
public:
    int effect = -1;
    int light = 0;
    QString prefix;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double zMin = -1.0;
    double zMax = 1.0;
    bool spot = false;
    double aimX = 0.0;
    double aimY = 0.0;
    QString color;
    bool operator==(const DepthLight3dView &) const = default;
};

// A dragged light's new {x, y, z} parameters. `valid` is false when the light cannot be found.
struct DepthLight3dMove
{
    Q_GADGET
    Q_PROPERTY(bool valid MEMBER valid FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double z MEMBER z FINAL)
public:
    bool valid = false;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    bool operator==(const DepthLight3dMove &) const = default;
};

// Where a spot aims, as its {aimX, aimY}. `valid` is false when the pointer is off the target.
struct DepthLight3dAim
{
    Q_GADGET
    Q_PROPERTY(bool valid MEMBER valid FINAL)
    Q_PROPERTY(double aimX MEMBER aimX FINAL)
    Q_PROPERTY(double aimY MEMBER aimY FINAL)
public:
    bool valid = false;
    double aimX = 0.0;
    double aimY = 0.0;
    bool operator==(const DepthLight3dAim &) const = default;
};

// One depth-effect handle in clip-frame units (0..1): a 3D Relight light (kind "light", with its
// 1-based `light`, colour and spot aim) or Depth of Field's focus point (kind "focus", `follow`
// when it tracks automatically). `effect` is the effect's index on the stack.
struct DepthEffectHandle
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(int effect MEMBER effect FINAL)
    Q_PROPERTY(int light MEMBER light FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double z MEMBER z FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(bool spot MEMBER spot FINAL)
    Q_PROPERTY(double aimX MEMBER aimX FINAL)
    Q_PROPERTY(double aimY MEMBER aimY FINAL)
    Q_PROPERTY(bool follow MEMBER follow FINAL)
public:
    QString kind;
    int effect = -1;
    int light = 0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    QString color;
    bool spot = false;
    double aimX = 0.5;
    double aimY = 0.5;
    bool follow = false;
    bool operator==(const DepthEffectHandle &) const = default;
};

// The depth handles of the selected media clip: its frame on the canvas and one handle per
// enabled light or focus point. frame.hasFrame is false when there is nothing to show.
struct DepthEditorState
{
    Q_GADGET
    Q_PROPERTY(drift::PreviewBox frame MEMBER frame FINAL)
    Q_PROPERTY(bool hasDepth MEMBER hasDepth FINAL)
    Q_PROPERTY(QList<drift::DepthEffectHandle> handles MEMBER handles FINAL)
public:
    PreviewBox frame;
    bool hasDepth = false;
    QList<DepthEffectHandle> handles;
    bool operator==(const DepthEditorState &) const = default;
};

// A mask layer the mask editor draws on its host frame. `mask` is the resolved mask at the
// playhead. A freeform mask with points also carries the bounds of its anchors (centre and size,
// in frame units), which its reference box is drawn from.
struct MaskLayerView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(bool selected MEMBER selected FINAL)
    Q_PROPERTY(bool animated MEMBER animated FINAL)
    Q_PROPERTY(drift::MaskView mask MEMBER mask FINAL)
    Q_PROPERTY(bool hasBounds MEMBER hasBounds FINAL)
    Q_PROPERTY(double boundsX MEMBER boundsX FINAL)
    Q_PROPERTY(double boundsY MEMBER boundsY FINAL)
    Q_PROPERTY(double boundsW MEMBER boundsW FINAL)
    Q_PROPERTY(double boundsH MEMBER boundsH FINAL)
public:
    QString id;
    int track = -1;
    int clip = -1;
    bool selected = false;
    bool animated = false;
    MaskView mask;
    bool hasBounds = false;
    double boundsX = 0.0;
    double boundsY = 0.0;
    double boundsW = 0.0;
    double boundsH = 0.0;
    bool operator==(const MaskLayerView &) const = default;
};

// What the mask editor needs in one snapshot: the frame mask coordinates are normalized to (the
// host clip's at the playhead, or the canvas), the host it comes from (-1 when the frame is the
// canvas) and the mask layers on it. frame.hasFrame is false when there is nothing to place.
struct MaskEditorState
{
    Q_GADGET
    Q_PROPERTY(drift::PreviewBox frame MEMBER frame FINAL)
    Q_PROPERTY(int hostTrack MEMBER hostTrack FINAL)
    Q_PROPERTY(int hostClip MEMBER hostClip FINAL)
    Q_PROPERTY(QList<drift::MaskLayerView> layers MEMBER layers FINAL)
public:
    PreviewBox frame;
    int hostTrack = -1;
    int hostClip = -1;
    QList<MaskLayerView> layers;
    bool operator==(const MaskEditorState &) const = default;
};

} // namespace drift
