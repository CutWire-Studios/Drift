#pragma once

#include "engine/packages/procedurals/ProceduralPackageLoader.h"
#include "engine/procedural/ProceduralAssetSet.h"

#include <QImage>
#include <QString>
#include <QStringList>

#include <memory>

// The decoded side of a package's asset files and the meshes of its texts. Thread-safe; everything is
// cached by the package's assetHash, so this is done once, however often the script changes. A failure is cached by
// sourceHash instead: a file can be missing only because the package is just being replaced.
namespace drift {

#if defined(Q_OS_ANDROID) || defined(Q_OS_WASM)
inline constexpr int kMaxProceduralTextureEdge = 2048;
#else
inline constexpr int kMaxProceduralTextureEdge = 4096;
#endif

// What geo.model and geo.text hand the script, one part per glTF primitive or per role of a text. Null
// for a package with neither assets nor texts.
//
// The vertices are the file's rest pose with node transforms applied (skins and animations are not
// evaluated), recentred on the origin and scaled so the model is 1 unit wide (its largest side when
// it has no width). Scale them up to the size wanted in px.
// Axes are the scene's: +X right, +Y down, +Z away from the viewer, so a glTF model stands upright
// facing the viewer. That is glTF turned half a circle about X, which keeps (v1-v0)x(v2-v0) the
// outward normal, as every procedural mesh needs. uv (0,0) is the image's top-left.
// Vertex colours are not read. Embedded images are named "<file>#<index>", counting the file's
// decodable images in order.
std::shared_ptr<const ProceduralAssetSet> proceduralAssetSet(const ProceduralPackage &pkg);

// Why any of the package's asset files or texts could not be loaded or built.
QStringList proceduralAssetErrors(const ProceduralPackage &pkg);

// The texts drawn in another font because theirs is not installed.
QStringList proceduralAssetWarnings(const ProceduralPackage &pkg);

// RGBA8888, longest edge capped at kMaxProceduralTextureEdge. Null for an unknown or unreadable name.
QImage proceduralTexture(const ProceduralPackage &pkg, const QString &name);

} // namespace drift
