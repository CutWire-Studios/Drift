#pragma once

#include "engine/procedural/LuaInclude.h"
#include "engine/procedural/ProceduralAssetSet.h"
#include "engine/procedural/ProceduralMesh.h"

#include <cstddef>
#include <memory>

namespace drift {

// Per-evaluation limits seen by the native ops; the evaluator fills this and registers it on the state.
struct GeometryLimits
{
    std::size_t maxVertices = 1000000;
    std::size_t maxInstances = 100000;
    // Total elements created or visited by native ops and Lua callbacks (buf:map). Stops a script from
    // looping allocations of individually legal size.
    std::size_t maxWork = 8000000;
    std::size_t maxNativeBytes = 512u * 1024u * 1024u;
    // What geo.model can load; may be null. Must outlive the state, as `limits` itself does.
    const ProceduralAssetSet *assets = nullptr;
};

// Adds geo, buf, mat, noise, rand, clone and field to the state's globals and attaches `limits` (must outlive the state).
void registerProceduralGeometry(lua_State *L, GeometryLimits *limits);

// Reads a mesh/mat userdata from the Lua stack; null/false if the value is not one. The mesh pointer
// is only good until the script runs again.
const ProceduralMesh *toProceduralMesh(lua_State *L, int idx);
// The data of the mesh userdata at `idx`, which the script can no longer change in place: its next
// mutating call works on a clone.
std::shared_ptr<const ProceduralMesh> shareProceduralMesh(lua_State *L, int idx);
bool toProceduralMat(lua_State *L, int idx, float out[16]);
void pushProceduralMat(lua_State *L, const float m[16]);
// Accepts {x,y,z} (array or named fields).
bool readProceduralVec3(lua_State *L, int idx, float out[3]);
// Pushes {x,y,z} with both [1..3] and x/y/z fields.
void pushProceduralVec3(lua_State *L, float x, float y, float z);
// Raises a Lua error, and aborts the evaluation, when `count` more vertices would pass the budget.
void checkProceduralVertices(lua_State *L, std::size_t count);
// Counts memory the scene keeps against the native budget; an overflow aborts the evaluation.
void chargeProceduralBytes(lua_State *L, std::size_t bytes);
// The same for `count` clones, and for elements a native operation is about to visit.
void checkProceduralInstances(lua_State *L, std::size_t count);
void addProceduralWork(lua_State *L, std::size_t count);
// The buffer at `idx`, null if it is not one.
const ProceduralBuffer *toProceduralBuffer(lua_State *L, int idx);
// Pushes a zeroed buffer, counted against the budgets.
ProceduralBuffer &newProceduralBuffer(lua_State *L, BufferKind kind, std::size_t count);
// The mesh userdata at `idx` for changing its values in place, cloned first if anything shares its data.
ProceduralMesh &writableProceduralMesh(lua_State *L, int idx);
// Column-major, as mat.rotate has it.
void proceduralRotation(float rx, float ry, float rz, float out[16]);

} // namespace drift
