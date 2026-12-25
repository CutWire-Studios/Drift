#pragma once

#include "engine/gpu/GlRuntime.h"
#include "engine/render3d/scene/SceneCamera3d.h"

#include <QMatrix4x4>
#include <QPoint>
#include <QSize>
#include <QVector3D>
#include <QVector4D>

namespace drift::gl {

// The scene camera's depth of field and fog, applied to one layer at a time before it is put on the
// canvas. Layers are drawn in track order, not depth order, so the lens cannot be one pass over a
// finished depth buffer: every layer is changed by its own depth instead, the After Effects way.
//
// Depth is carried as 1/z, z the camera's view depth in render px (SceneLens's units), over the
// layer's pixels:
//
//     1/z = dot(inverseDepth.xyz, (x, y, 1)) + inverseDepth.w * d
//
// with x, y canvas px and d the window depth GlModelRenderer packs (24 bits in RGB, "one step short
// of the far plane" where nothing was drawn). The blur diameter lensBlurDiameter gives,
// cocScale * |1 - S / z|, is affine in 1/z too, so a plane crossing the eye (1/z <= 0 off its
// visible part) gives a large but finite blur rather than an infinite one.
struct LensDepth
{
    QVector4D inverseDepth;
    GLuint depthTexture = 0; // canvas-sized; 0 when inverseDepth.w is not used
    // With a depthTexture: 1/z of pixels that have colour but no depth, such as glass, a glow the clip's
    // effects put around it or a smoothed edge. Pixels next to one with a depth take that one's.
    float emptyInverse = 0.f;
};

// The largest blur radius, render px: a 30th of the frame height, 36 px at 1080p.
double lensMaxRadius(const SceneLens &lens);

// 1/z from the packed window depth of a draw through `drawViewProjection` (world -> homogeneous
// canvas px, transform layers and the clip's lift included, as handed to the renderer), for the
// camera whose own world -> homogeneous canvas px matrix is `cameraViewProjection`. Read off the
// matrices, not assumed from a near and far plane: the window depth is z/w of the draw, and the
// view depth is w times the length the camera's w row takes per world px.
QVector4D lensInverseDepthFromWindow(const QMatrix4x4 &drawViewProjection, const QMatrix4x4 &cameraViewProjection);

// 1/z over canvas px of a flat picture. `plane` takes the picture's own coordinates (s, t, 0, 1) to
// homogeneous canvas px whose w is the camera's w of that point: the quad matrix of the draw, or
// the camera's matrix itself for a picture lying on the canvas plane (s, t are then world px).
QVector3D lensInverseDepthOfPlane(const QMatrix4x4 &plane, const QMatrix4x4 &cameraViewProjection);

// The camera's view depth of a homogeneous point it maps to `cameraHomogeneous`, render px.
double lensViewDepth(const QVector4D &cameraHomogeneous, const QMatrix4x4 &cameraViewProjection);

// The layer's picture in the fog: its colour mixed towards the fog's in linear light by lensFogAmount,
// its alpha as it was. Pixels the fog does not reach keep their value. Comes before applyLens, since
// the lens blurs what is seen through the fog: a blurred edge has no depth of its own to be fogged at.
// Arguments, result and limits as applyLens's.
GlTarget applyFog(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GlTarget &picture, bool premultiplied,
                  QPoint pad, const QSize &canvas, const SceneLens &lens, const LensDepth &depth);

// The layer's picture through the lens: CoC at half size, a 32-tap gather at half size, and a
// combine at full size that keeps every pixel whose blur is under lensSharpRange's limit exactly as
// it was. `picture` is the layer's canvas-sized picture grown by `pad` px on each side,
// premultiplied when `premultiplied`, else straight. Returns a premultiplied target of the same
// size, or an invalid one when a pass could not run (the caller then keeps the sharp picture).
// Only RGBA8 targets, so it needs no float support.
GlTarget applyLens(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GlTarget &picture, bool premultiplied,
                   QPoint pad, const QSize &canvas, const SceneLens &lens, const LensDepth &depth);

} // namespace drift::gl
