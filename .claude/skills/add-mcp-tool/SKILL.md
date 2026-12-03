---
name: add-mcp-tool
description: Give a feature an MCP op (agent parity) next to its GUI
argument-hint: <op name and what it does>
---
Add the MCP op: $ARGUMENTS

Agents must be able to do what a user can (see [Architecture rules](../../../AGENTS.md#architecture-rules)).
Existing op names and schemas are a public API: never rename them or change their meaning.

1. Find the toolbox it belongs to (`media`, `timeline`, `canvas`, `effects`, `audio`, ...) in the
   "Toolbox reference" table of `docs/MCP.md`. Look for an existing op that already does it with
   `grep -n '"<name>"' src/app/mcp/tools/McpCatalog*.{cpp,inl}`.
2. Put the behaviour in the feature's controller (`EditorState.<controller>` / `AppController`)
   first, so the GUI and MCP call the same C++ method. The MCP handler only parses arguments and
   formats the result.
3. Declare the op in the `ops()` table (`src/app/mcp/tools/McpCatalog.cpp`, or
   `McpCatalogExtendedOps.inl`): name, toolbox, a short "when" hint, a description, the input
   schema, and the `readOnly` / `destructive` / `idempotent` flags. Use snake_case and the existing
   argument names (`clip`, `track`, `time`).
4. Handle it in `McpDispatcher.cpp` / `McpDispatcherExtended.cpp` (`if (tool == QLatin1String("<name>"))`).
   Resolve clips with `resolveClip(args)`. Return `ok({...})` on success and the existing error
   helpers on failure (`ok`, `clipRefError` in `src/app/mcp/protocol/McpJson.h`, and `opFailure`
   in `McpDispatcherExtended.cpp` for controller results that carry an `error`).
5. Undo: a mutation must be undoable unless it is listed in `undoExemptOps()` (`McpCatalog.cpp`).
6. Tests in `tests/tst_mcp.cpp`: `catalogDispatcherParity` already checks that every catalog op
   dispatches. Add a test that calls the op and checks its effect and its error path. A new
   controller in `src/app` must be added to the `tst_mcp` sources in `tests/CMakeLists.txt`.
7. Document it in the matching `docs/MCP.md` section if it adds a concept, not just one more op.
8. Run `/build`, then `/test` with filter `Mcp`.
