#pragma once

#include "engine/procedural/LuaInclude.h"

namespace drift {

// Adds the `clone` (layouts and effectors) and `field` (falloffs) libraries to the state's globals.
// Needs registerProceduralGeometry's types and limits.
void registerProceduralClones(lua_State *L);

// The deforming mesh methods: twist, bend and taper.
extern const luaL_Reg kProceduralDeformers[];

} // namespace drift
