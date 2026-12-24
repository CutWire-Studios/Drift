#pragma once

#include "engine/render3d/scene/SceneCamera3d.h"

#include <QColor>
#include <QList>
#include <QMatrix4x4>
#include <QPointF>
#include <QSizeF>
#include <QVector3D>

// The guides the preview's 3D view draws into the world: a ground grid and the world axes through
// the origin (the canvas's top-left corner), the stage (the canvas at z = 0), the scene camera as a frustum with its projection rectangle, and the selection's box.
// Pure geometry in world space, so it is testable without GL; GlEditorOverlay draws it.
namespace drift {

struct EditorLine
{
    QVector3D a;
    QVector3D b;
    QColor color;
    float widthPx = 1.f;
    // Drawn before the clips, so they cover it: the floor grid. Everything else goes on top.
    bool under = false;
};

// A camera a procedural script set for itself: where it stands and what it frames, in world px.
struct FrustumGuide
{
    QVector3D eye;
    QVector3D target;
    QVector3D up;
    double fov = 1.0; // vertical, radians
    double aspect = 1.0;
    double nearPlane = 1.0;
    double farPlane = 1.0e5;
    bool selected = false;
};

struct BoxGuide
{
    QMatrix4x4 toWorld;
    QVector3D min;
    QVector3D max;
};

struct EditorOverlayInput
{
    QSizeF canvas; // in the same px as the world (render scale applied)
    bool cameraActive = false;
    SceneCamera3d camera; // likewise in render-scale px
    bool cameraSelected = false;
    bool showGrid = true;
    double gridSize = 0.0; // px; 0 picks a step from the canvas
    // The selected clip's unit quad ([-1, 1]^2) to world, when one is selected and placed in 3D.
    bool hasSelectedQuad = false;
    QMatrix4x4 selectedQuad;
    // A selected model's rest box: model space to world, and the box in model space.
    bool hasSelectedModel = false;
    QMatrix4x4 selectedModel;
    QVector3D selectedModelMin;
    QVector3D selectedModelMax;
    // What the selected scene graph nodes make in that clip.
    QList<BoxGuide> nodeBoxes;
    QColor nodeColor; // invalid = the selection's
    QList<FrustumGuide> frustums;
};

QList<EditorLine> buildEditorOverlay(const EditorOverlayInput &input);

// A light as the 3D view draws it, Blender-style: a ring facing the viewer, a dashed drop to the
// surface it hangs over, and for a spot its cone out to where it is aimed. World space.
struct LightGuide
{
    QVector3D position;
    QColor color;
    bool spot = false;
    double cone = 180.0; // full angle, degrees
    QVector3D aim;
    bool hasDrop = false;
    QVector3D drop;       // the point below the light
    QVector3D dropNormal; // the surface's facing there, for the cross marking it
};

void addLightGuides(QList<EditorLine> &out, const QList<LightGuide> &lights, const QVector3D &eye,
                    bool selected);

// The part of segment a-b in front of the viewpoint's near plane, in canvas px. False when all of
// it is behind.
bool clipEditorSegment(const QMatrix4x4 &viewProj, const QVector3D &a, const QVector3D &b,
                       QPointF *pa, QPointF *pb);

// Where the ray from `eye` through `through` meets the plane of a unit quad placed by `quad`
// (its z = 0 plane), or false when it runs parallel or the plane is behind the eye.
bool rayHitsQuadPlane(const QVector3D &eye, const QVector3D &through, const QMatrix4x4 &quad,
                      QVector3D *hit);

// A camera's focus plane, in world px: the frame it sees, scaled out to `focusDistance` along its
// view (a cross-section of the frustum buildEditorOverlay draws), and the point on the view axis
// that the 3D view's focus handle sits on.
struct FocusPlaneGuide
{
    QList<QVector3D> corners;
    QVector3D handle;
};
FocusPlaneGuide focusPlaneGuide(const SceneCamera3d &camera, double focusDistance, const QSizeF &canvas);

// The focus distance after dragging the handle of a plane at `startDistance` from `press` to `now`,
// canvas px of `view` (world -> homogeneous canvas px), at least `minimum`. The pointer's travel
// along the axis's direction on screen at the press, divided by how many screen px one world px
// along the axis covers there. When the axis points nearly at the viewer that rate goes to zero,
// so it is held at a quarter of the rate across the view, which keeps the drag finite; straight
// head on, dragging up moves the plane away. Fixed from the press, so a drag never flips midway.
double dragFocusDistance(const SceneCamera3d &camera, double startDistance, const QMatrix4x4 &view,
                         const QPointF &press, const QPointF &now, double minimum);

} // namespace drift
