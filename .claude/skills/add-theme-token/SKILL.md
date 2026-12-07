---
name: add-theme-token
description: Add theme colour tokens for a component instead of hardcoding colours
argument-hint: <QML component and what needs colouring>
---
Add theme tokens for: $ARGUMENTS

Never hardcode colours in QML or C++ (no `#rrggbb`, `Qt.rgba`, named colours, and no ad-hoc
reuse of `Theme.destructive`-style semantics for a new meaning). See [UI and QML](../../../AGENTS.md#ui-and-qml).

1. The group name is the lowerCamel QML basename (`ThemedButton.qml` → `themedButton`). Check
   whether it already exists: `python3 -c "import json;print(json.load(open('resources/themes/dark.json'))['components'].get('<group>'))"`.
2. Add the group or the tokens under `components` in **both** `resources/themes/dark.json` and
   `resources/themes/light.json`. Reference semantic colours (`"$semantic.primary"`,
   `"$semantic.surface.panel"`, ...) rather than raw values, unless no semantic colour fits.
   `graphite` and `frost` extend dark and light, so they inherit the new tokens.
3. Read them in QML as `Theme.c.<group>.<token>`. For C++ painting, pass the generated group object in
   from QML (as the keyframe items take `Theme.c.keyframesKeyDot`) rather than reading theme JSON in C++.
4. Don't bump `ThemeManager::kSchemaVersion` (`src/ui/theme/ThemeManager.h`) for new tokens. Bump
   it only when an existing key changes meaning.
5. Regenerate: `python3 scripts/gen-theme-tokens.py`. It rewrites `docs/theming-tokens.md` and the
   typed token classes in `src/ui/theme/ThemeTokens.*`, `ThemeComponents.*` and `ThemeComponentGroups<N>.*`.
6. Check both themes: `/qml-preview <Component>`, then again with `DRIFT_THEME=light`. Check that
   text contrast is readable in both, then run `/test` with filter `ThemeManager`.
