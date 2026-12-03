---
name: new-effect
description: Add a new effect or transition, deciding first between Drift-Addons and an engine change
argument-hint: <what the effect should do>
---
Add this effect: $ARGUMENTS

1. Decide where it goes before writing anything. Read docs/custom-effects.md and docs/gpu-effects.md
   (and docs/gpu-transitions.md for transitions), and look for similar effects in `effects/` and in
   the Drift-Addons repo (`content/effects/`, `content/effects-trending/`, `content/transitions/`).
   - The existing manifest can express it (parameter types, `backend: "gpu"`, multi-pass
     `pipeline`, `requires` depth/face/mask, `history`/`future`/`previousOutput`, `padding`):
     it is an **addon**. Go to step 2.
   - It needs something the engine doesn't provide (a new backend, input, uniform, parameter type,
     or render path): it is an **engine change**. Go to step 3.
   State the decision and the reason. If unsure, ask.
2. Addon path (nothing changes in this repo):
   - Write `effect.json` + `main.frag` (+ `thumbnail.webp`) in a folder named after the slug.
   - Test it as a user effect: put the folder in `<AppData>/effects/<slug>/` (on Linux,
     `~/.local/share/CutWire Drift/CutWire Drift/effects/`), or send it over MCP with
     `create_effect` / `update_effect`. Drift doesn't hot-reload, so re-send it or restart.
   - Check the preview and an export at different clip sizes, because preview renders at a lower
     scale. Size everything relative to the clip, never in raw pixels.
   - Open the PR against CutWire-Studios/Drift-Addons under `content/...`, and say in it that no
     engine change is needed.
3. Engine path (this repo):
   - Make the smallest generic engine change that addon effects can reuse. Effect packages are
     parsed in `src/engine/packages/` (`GpuPackageParse.cpp`) and rendered in `src/engine/gpu/`.
     Add a new manifest capability to the supported `nextFeatures` names (`kSupported` in `GpuPackageParse.cpp`), so older apps reject packages
     that use it instead of rendering them wrong.
   - Add tests (for example `tests/tst_effectshaders.cpp`) and document the field in
     docs/gpu-effects.md. Update the MCP guide in `src/app/mcp/tools/McpEffectAuthoring.cpp` to match.
   - The effect itself goes in `effects/` only if it belongs to the bundled core set
     (`DRIFT_CORE_EFFECTS`). Otherwise ship it through Drift-Addons with `minAppVersion` set to the
     first Drift version that contains the engine change.
   - In the PR, say that an engine change is needed, which one, and why the addon format couldn't
     express the effect.
4. Verify on a real display: apply it to video and image clips, check keyframed parameters, the
   light and dark themes for any UI, and an export. Never claim it works without running it.
