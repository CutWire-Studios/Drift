#pragma once

#include "engine/procedural/ProceduralAssetSet.h"

#include <memory>
#include <vector>

namespace drift {

struct ModelAsset;

// Turns the triangles whose winding disagrees with their normals: a mirrored node turns its triangles
// inside out, and the normals say which way is out.
void windToNormals(ProceduralMesh &mesh);
// For a primitive without normals: each vertex gets the average of its faces'.
void normalsFromFaces(ProceduralMesh &mesh);

// The asset's rig, posed on the CPU so that every pass, shadow and shader takes the result like any other
// mesh. Its parts are in the order of the asset's primitives and take their material from `materials`, one
// per asset material. The size and origin come from the rest pose by the rule of geo.model and stay fixed,
// whatever the pose. The asset must have a rig.
std::shared_ptr<const ProceduralModelRig> makeProceduralRig(const ModelAsset &asset,
                                                            const std::vector<ProceduralModelPart> &materials);

} // namespace drift
