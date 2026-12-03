#pragma once

#include "engine/render2d/text/SkiaTextPainter.h"
#include "engine/render3d/models/ModelClipRenderer.h"

#include <QRectF>
#include <QSizeF>
#include <QString>

#include <memory>

// Extruded text as a model draw: the block's solid mesh (TextMesh), moved piece by piece with the
// matrices the 2D painter would use this frame, lit by the style's key light. Skia-free but for the
// painter's request, which it reads the layout, the animator's frame and the style from.

namespace drift::text {

// `paint` is the request the 2D painter would take for this instant (set, frame, resolved style,
// anchor grouping). `rect` is the block's layout rect after whole-block motion (translation only),
// `blockScale` that motion's scale about the rect's centre and `rotation` its turn in degrees; `pose`
// is the clip's 3D pose. Null, with `reason` filled, when the block is drawn flat instead: only
// colour glyphs, no outline to extrude, or over the mesh builder's caps.
std::shared_ptr<const model3d::ModelDrawRequest> makeSolidTextRequest(const skia::TextPaintRequest &paint,
                                                                      const QRectF &rect, double rotation,
                                                                      double blockScale, const ClipPose3d &pose,
                                                                      const QSizeF &canvas, QString *reason);

} // namespace drift::text
