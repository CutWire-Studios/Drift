#pragma once

#include "engine/procedural/ProceduralMesh.h"

#include <array>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace drift {

// One material's worth of a package model, as geo.model hands it to the script. No Qt types: the
// engine fills these from the parsed file (packages/procedurals/ProceduralAssets.h).
struct ProceduralModelPart
{
    enum class Alpha { Opaque, Mask, Blend };

    std::shared_ptr<const ProceduralMesh> mesh;
    std::array<float, 4> baseColor{1, 1, 1, 1};
    float metallic = 1.f;
    float roughness = 1.f;
    std::array<float, 3> emissive{0, 0, 0};
    Alpha alpha = Alpha::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    // Texture names a mesh entry can use as they are ("ship.glb#3"); empty when the material has none.
    std::string baseColorTexture;
    std::string normalTexture;
    std::string metallicRoughnessTexture;
    std::string occlusionTexture;
    std::string emissiveTexture;
};

struct ProceduralAssetSet
{
    std::set<std::string> textures; // every valid image name, those inside models included
    std::map<std::string, std::vector<ProceduralModelPart>> models; // by file name
};

} // namespace drift
