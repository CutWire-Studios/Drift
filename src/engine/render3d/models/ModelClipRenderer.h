#pragma once

#include "core/base/Expected.h"
#include "core/project/sources/Model3dSource.h"
#include "engine/render3d/models/ModelClipTransform.h"

#include <QMatrix4x4>
#include <QRectF>
#include <QSizeF>

#include <array>
#include <memory>

// Resolves a Model3d clip for one instant into a value the GL thread can draw without touching
// the project: the parsed asset (so pose and vertex buffers come from one parse), the sampled
// animation pose, where the clip places the model and the light knobs. Built on the compositor
// worker; no GL here.

namespace drift {
struct ModelAsset;
struct SplatData;
struct ModelPose;
}

namespace drift::model3d {

struct RenderRequest
{
    QString path;
    Model3dSource source; // keyframes already resolved for this instant
    // The clip's source time. startOffsetUs is added here, then the result is folded by the
    // source's loop mode against the chosen animation's duration.
    TimeUs animUs = 0;
    // The clip's placement at this instant, in render-scale canvas px: see modelClipWorld.
    QRectF rect;
    double rotation = 0.0;
    ClipPose3d pose;
    QSizeF canvas; // the canvas `rect` is laid out on
};

// How the draw places the model in the world: fitted into the clip's rect as a model clip is, or as a
// block of extruded text (see textClipWorld), where one mesh px is one world px.
enum class ModelPlacement { Model, TextBlock };

struct ModelDrawRequest
{
    QString path;
    ModelPlacement placement = ModelPlacement::Model;
    // Names an in-memory asset (text) in the GPU's model cache, which `path` does so for a file.
    QString assetKey;
    // TextBlock: the block's own scale about the rect's centre (the animation's and the clip's).
    double blockScale = 1.0;
    std::shared_ptr<const ModelAsset> asset;
    // A Gaussian splat scene instead of a mesh: exactly one of asset and splat is set. It has no
    // animation or lights, so only the params' scale applies.
    std::shared_ptr<const SplatData> splat;
    std::shared_ptr<const ModelPose> pose; // null → static (baked) draw
    ModelClipParams params;
    QRectF rect;
    double rotation = 0.0;
    ClipPose3d pose3d;
    QSizeF canvas;
};

// The splat scene at `path` through the renderer's cache, so the import probe and the first frame
// parse it once. Fails with the reason when the scene cannot be loaded.
[[nodiscard]] Expected<std::shared_ptr<const SplatData>> loadSplatSceneCached(const QString &path);

// Null when nothing should be drawn: an unloadable file, or Hide outside the animation.
std::shared_ptr<const ModelDrawRequest> makeDrawRequest(const RenderRequest &request);

// The space the request's vertices are in once posed to the world of its rect (render px, before any
// transform layer). `canvas` stands in for a request without one. An asset with a rig is `posed`
// unless its baked vertices are drawn instead. Not for splats.
QMatrix4x4 modelDrawWorld(const ModelDrawRequest &request, const QSizeF &canvas, bool posed = true);

// A box around what the request draws in its pose, min then max, before modelDrawWorld. False when
// there is nothing to bound, as for a splat scene.
bool modelDrawBounds(const ModelDrawRequest &request, std::array<float, 6> *bounds);

} // namespace drift::model3d
