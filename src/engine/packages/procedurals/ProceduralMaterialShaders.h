#pragma once

#include "engine/packages/procedurals/ProceduralPackageLoader.h"

namespace drift {

// The sources of a built-in material ("drift.pbr"), #includes expanded. Null for any other name.
// Thread-safe; the pointer stays valid.
const ProceduralShaderPair *builtinProceduralShader(const QString &name);

} // namespace drift
