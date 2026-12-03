---
paths:
  - "effects/**"
  - "src/engine/gpu/effects/**"
  - "src/engine/compositor/effects/**"
  - "docs/custom-effects.md"
  - "docs/gpu-effects.md"
  - "docs/gpu-transitions.md"
  - "src/app/mcp/tools/McpEffectAuthoring.cpp"
---

# Effects and transitions

- **New effects go to Drift-Addons unless they need an engine change.** An effect, transition,
  template or audio effect that works with the existing engine (an `effect.json` plus shaders, see
  [docs/custom-effects.md](../../docs/custom-effects.md) and [docs/gpu-effects.md](../../docs/gpu-effects.md))
  does **not** belong in this repo. Put it in
  [CutWire-Studios/Drift-Addons](https://github.com/CutWire-Studios/Drift-Addons) under
  `content/effects/`, `content/effects-trending/` or `content/transitions/`. Only an effect that
  needs an engine change belongs here, together with that change. Examples: a new `backend`, a new
  `requires` input (like `depth`, `face` or `mask`), a new parameter type or uniform, frame history,
  or drawing past the clip frame. **Every effect PR must say which case applies and why.** For an
  engine PR, name the engine change and explain why the addon format cannot express the effect.
- Packaged builds bundle only the core effects (`DRIFT_BUNDLE_CORE_PACKAGES_ONLY`, `DRIFT_CORE_EFFECTS`).
- The MCP effect guide (`src/app/mcp/tools/McpEffectAuthoring.cpp`) must stay in step with
  `docs/custom-effects.md`.
