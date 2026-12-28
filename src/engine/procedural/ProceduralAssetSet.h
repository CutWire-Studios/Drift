#pragma once

#include "engine/procedural/ProceduralMesh.h"

#include <array>
#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace drift {

// The limits of the manifest's "texts". Sizes are canvas px.
inline constexpr int kMaxProceduralTexts = 16;
inline constexpr int kMaxProceduralTextLength = 500; // code points
inline constexpr int kMaxProceduralFontNameLength = 100;
inline constexpr double kMinProceduralTextSize = 1.0;
inline constexpr double kMaxProceduralTextSize = 2000.0;
inline constexpr double kMaxProceduralTextDepth = 2000.0;
inline constexpr double kMaxProceduralTextBevel = 200.0;
inline constexpr int kMaxProceduralTextBevelSegments = 8;

// One material's worth of a package model or text, as geo.model and geo.text hand it to the script. No Qt types: the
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
    std::string role; // of a text's part: "front", "side" or "bevel"; empty for a model's
};

struct ProceduralModelAnimation
{
    std::string name; // may be empty
    double duration = 0.0; // seconds
    bool morphs = false; // also drives morph targets, which are not drawn
};

// The nodes of a ProceduralModelRig as one script has them. Matrices are column-major; a node's own axes are
// turned as the model's are, so all of them read as the scene's: +X right, +Y down, +Z away.
class ProceduralPose
{
public:
    virtual ~ProceduralPose() = default;

    // Moves every node towards the animation at `time` seconds (held outside its range), all the way at 1.
    virtual void blendIn(std::size_t animation, double time, float amount) = 0;
    // From the node's space to the model's, whose unit is the width of the rest pose.
    virtual void node(std::size_t index, float out[16]) = 0;
    // From the node's space to its parent's, in the file's units.
    virtual void local(std::size_t index, float out[16]) const = 0;
    virtual void setLocal(std::size_t index, const float m[16]) = 0;
    // Applies `m` about the node's origin along the model's axes and units. False when the parent is scaled
    // to nothing, so that no local transform gives that.
    virtual bool offsetInModel(std::size_t index, const float m[16]) = 0;
    // A new mesh with the part's vertices where the pose puts them.
    virtual std::shared_ptr<ProceduralMesh> mesh(std::size_t part) = 0;
};

// What moves in a model with animations or skins. The engine implements it (packages/procedurals/ProceduralRig.h).
class ProceduralModelRig
{
public:
    virtual ~ProceduralModelRig() = default;
    virtual std::unique_ptr<ProceduralPose> restPose() const = 0;

    std::vector<ProceduralModelAnimation> animations; // in file order
    std::vector<std::string> nodes;                   // names, which may be empty or repeat
    std::vector<ProceduralModelPart> parts;           // in the rest pose
    std::size_t bytes = 0;
};

struct ProceduralAssetSet
{
    std::set<std::string> textures; // every valid image name, those inside models included
    std::map<std::string, std::vector<ProceduralModelPart>> models; // by file name
    std::map<std::string, std::shared_ptr<const ProceduralModelRig>> rigs; // of the models that can be posed
    std::map<std::string, std::string> rigErrors; // why an animated model has no rig
    std::map<std::string, std::vector<ProceduralModelPart>> texts;  // by the manifest's name, in px
    std::map<std::string, std::string> textErrors;                  // the texts that have no mesh, and why
};

} // namespace drift
