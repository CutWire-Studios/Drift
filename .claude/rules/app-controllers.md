---
paths:
  - "src/app/**"
  - "tests/CMakeLists.txt"
---

# Controllers and MCP

- **Controllers:** feature state lives in controllers owned by `AppController` and exposed as
  `CONSTANT` `Q_PROPERTY`s (`EditorState.bin`, `EditorState.subtitles`, ...). Don't add forwarding
  shims to `AppController`. Keep MCP tool names stable; schemas are generated from Args structs.
  A new `src/app` controller goes into `driftapp` in `CMakeLists.txt`; `tst_mcp` links `driftapp`,
  so don't add app sources to test targets.
- **MCP parity:** an agent can do whatever a user can through MCP (`src/app/mcp/`). Features need
  both a GUI and an MCP path. The MCP effect guide (`src/app/mcp/tools/McpEffectAuthoring.cpp`)
  must stay in step with `docs/custom-effects.md`.
