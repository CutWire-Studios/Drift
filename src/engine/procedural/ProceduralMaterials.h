#pragma once

#include "engine/procedural/ProceduralMesh.h"

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The shaders scene:add finds under "drift.", so a package needs none of its own, and presets for
// them. Projects depend on how these look: after a release, add "drift.pbr2" rather than change one.
namespace drift {

// Shader names starting with this are Drift's; a package cannot define one.
constexpr std::string_view kBuiltinShaderPrefix = "drift.";

inline bool isBuiltinShaderName(std::string_view name)
{
    return name.starts_with(kBuiltinShaderPrefix);
}

struct ProceduralMaterialParam
{
    const char *name; // the key in scene:add's table and the shader's uniform
    int components;   // floats, 0 for a texture. One of 4 is a colour, and may be given without alpha
    std::array<float, 4> value; // when the script leaves it out
    const char *description;
};

struct ProceduralMaterial
{
    const char *name;
    const char *description;
    std::string vert; // #includes not expanded
    std::string frag;
    std::vector<ProceduralMaterialParam> params;
    bool castShadow = true; // unless scene:add says otherwise

    const ProceduralMaterialParam *param(std::string_view key) const;
};

// Used like a material: scene:add(mesh, "drift.gold", {roughness = 0.4}).
struct ProceduralMaterialPreset
{
    const char *name;
    const char *material;
    const char *description;
    std::vector<std::pair<const char *, std::vector<float>>> values;
    bool cullBack = false; // for see-through ones, whose back faces would show or not by triangle order
};

const std::vector<ProceduralMaterial> &proceduralMaterials();
const std::vector<ProceduralMaterialPreset> &proceduralMaterialPresets();
const ProceduralMaterial *proceduralMaterial(std::string_view name);
const ProceduralMaterialPreset *proceduralMaterialPreset(std::string_view name);

// The triangles of `mesh` with no shared vertices and a "barycentric" attribute, from which
// drift.wireframe finds the edges. Has three vertices per triangle.
std::shared_ptr<const ProceduralMesh> proceduralWireframeMesh(const ProceduralMesh &mesh);

} // namespace drift
