---
paths:
  - "src/qml/**/*.qml"
  - "resources/themes/**"
  - "src/ui/theme/**"
---

# Theming

- Never hardcode colours. UI must stay readable in both light and dark themes.
- Add a component token block to `resources/themes/dark.json` and `light.json` (referencing
  `$semantic.*`), read it as `Theme.c.<component>.<token>`, then run `scripts/gen-theme-tokens.py`
  to regenerate `docs/theming-tokens.md` and the typed token classes in
  `src/ui/theme/ThemeTokens.*`, `ThemeComponents.*` and `ThemeComponentGroups<N>.*` (a token missing there
  is a qmllint error and fails the `ThemeManager` test).
- Bump `ThemeManager::kSchemaVersion` only when an existing key changes meaning.
