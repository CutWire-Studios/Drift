---
name: add-mcp-tool
description: Give a feature an MCP op (agent parity) next to its GUI
argument-hint: <op name and what it does>
---
Add the MCP op: $ARGUMENTS

Agents must be able to do what a user can (see [Architecture rules](../../../AGENTS.md#architecture-rules)).
Existing op names are a public API: never rename them or change their meaning. The JSON Schema is generated from the Args struct, so changing a member's type or whether it is optional changes the contract too.

1. Find the toolbox it belongs to (`media`, `timeline`, `canvas`, `effects`, `audio`, ...) in the "Toolbox reference" table of `docs/MCP.md`. Look for an existing op that already does it with `grep -n '"<name>"' src/app/mcp/args/*Ops.cpp`.
2. Put the behaviour in the feature's controller (`EditorState.<controller>` / `AppController`) first, so the GUI and MCP call the same C++ method. The MCP handler only reads its Args and formats the result.
3. Add `struct <Op>Args` to `src/app/mcp/args/<Toolbox>Args.h` (plain C++ and Qt, no Glaze). One member per argument, named as its JSON key, so the existing argument names (`clip`, `track`, `index`, `dry_run`) are reused. A `std::optional<T>` member is an optional key; every other member is required. For a clip reference, take the `ClipRefArgs` fields (`clip`, `track`, `index`; see `clipRef()` in `McpArgs.h`).
4. Describe the fields in `src/app/mcp/args/<Toolbox>Ops.cpp`: a `glz::json_schema<<Op>Args>` specialisation with one `schema` member per field. Set `.description`, and `.minimum` / `.maximum` / `.exclusiveMinimum` / `.exclusiveMaximum` / `.minItems` / `.maxItems` where a range applies; these are enforced on every call, `dry_run` included. For a default, set `.defaultValue` and have the handler supply it with `value_or`. Reuse `kClipRefClip`, `kClipRefTrack` and `kClipRefIndex` for clip references. An enum needs `glz::meta<E>` with `glz::enumerate(...)`.
5. Register the op in the toolbox's `addXxxOps` in the same `<Toolbox>Ops.cpp`: `ops.append(makeOp<&McpDispatcher::opXxx>({.name = "...", .toolbox = "...", .when = "...", .description = "...", flags}))`. Set `.readOnly`, `.destructive` or `.idempotent` where they apply. Use snake_case names.
6. Declare `QJsonObject opXxx(const XxxArgs &args);` in `src/app/mcp/tools/McpDispatcher.h` and define it in `McpDispatcher.cpp` (or `McpDispatcherExtended.cpp`). The handler takes the parsed Args and does not parse JSON. Resolve clips with `resolveClip(clipRef(args))`. Return `ok({...})` on success and the existing error helpers on failure (`err`, `clipRefError` in `src/app/mcp/protocol/McpJson.h`, and `opFailure` in `McpDispatcherExtended.cpp` for controller results that carry an `error`). The schema already rejects wrong types, unknown keys, missing keys and out-of-range numbers, so check only domain rules (for example "needs at least two points").
7. Undo: a mutation must be undoable unless it is listed in `undoExemptOps()` (`src/app/mcp/tools/McpCatalog.h`).
8. Tests in `tests/tst_mcp.cpp`: `catalogDispatcherParity` already checks that every catalog op dispatches. Add a test that calls the op and checks its effect and its error path, including one `bad_args` case for a key or type the schema rejects. A new controller in `src/app` goes into `driftapp`, which `tst_mcp` links.
9. Document it in the matching `docs/MCP.md` section if it adds a concept, not just one more op.
10. Run `/build`, then `/test` with filter `Mcp`.
