#pragma once

#include "engine/render2d/text/TextLayout.h"
#include "engine/render3d/models/ModelAsset.h"

#include <QColor>
#include <QString>

#include <memory>

// The extruded, bevelled solid of a text block, built on the CPU as a ModelAsset so the model
// renderer can draw it (ModelDrawRequest) without a text-specific shader. Skia-free header.
//
// Axes are the model renderer's: glTF's, +x right, +y UP, +z toward the viewer. A piece's block-local
// outline (x right, y down, render px) maps to (x, -y); the front face sits at z = 0 and the
// extrusion runs away from the viewer to z = -depth. Moving a piece with its 2D matrix M (the
// painter's block-local one) means the palette row F * M * F with F = diag(1, -1, 1), then the rig's
// own normalisation (ModelRig::restCentre / restInvScale), which evaluateModelPose already folds in.
//
// The rig has one node per input piece, in order, so palette row i is piece i's matrix; a piece with
// no outline (a colour glyph, an empty cell) owns a row and no primitives. Primitives are one per
// material (all pieces merged), in ModelAsset's three materials below; every vertex carries its
// piece's palette row in joints[0].

namespace drift::text {

enum class BevelProfile { Chamfer, Round };

// Everything in render px; the caller converts from em.
struct TextSolidParams
{
    double depth = 0.0;
    double bevelSize = 0.0;  // inset and drop of the bevel; clamped to half the depth
    int bevelSegments = 1;   // Round only; a Chamfer is always one strip
    BevelProfile bevelProfile = BevelProfile::Chamfer;
    QColor front;            // the front and back caps
    QColor side;
    QColor bevel;
    double metallic = 0.0;
    double roughness = 0.5;
};

enum TextMeshMaterial { kTextMeshFront = 0, kTextMeshSide = 1, kTextMeshBevel = 2 };

struct TextMeshResult
{
    std::shared_ptr<const ModelAsset> asset; // asset->rig is always set
    int pieceCount = 0;                      // palette rows
    int triangleCount = 0;
    QString gpuKey;                          // names this exact mesh in the GPU's model cache
    int bevelFallbacks = 0;                  // outlines drawn without a bevel because the inset failed
};

// Null, with `reason` filled, when the block is over a cap (kMaxModelPaletteRows pieces,
// kMaxModelVertices vertices) or has nothing to extrude: the caller draws it flat instead.
// Cached (mutex-guarded LRU) on the layout key and the params; safe from any thread, touches no GL.
std::shared_ptr<const TextMeshResult> buildTextMesh(const FragmentSet &set, const TextSolidParams &params,
                                                    QString *reason = nullptr);

void clearTextMeshCache();

} // namespace drift::text
