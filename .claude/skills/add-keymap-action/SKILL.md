---
name: add-keymap-action
description: Add a keyboard-bindable action to the keymap and Drift preset
argument-hint: <action id, label, default chord or none>
---
Add the keymap action: $ARGUMENTS

1. Declare it in `src/app/editor/keymap/KeymapCatalog.cpp` (`actions()`), as
   `{"<id>", QT_TRANSLATE_NOOP("AppController", "<Label>"), "<category>"}`, next to related
   actions (declaration order is display order). The ids follow the test's rules: global actions
   are camelCase with no dot (except `workspace.*`), and panel-scoped actions are `<scope>.<name>`
   in a category whose scope matches.
2. Add it to the Drift preset in `src/app/editor/keymap/KeymapPresets.cpp`, with its chord list
   or `{}` if it has no default key. Comment why when an obvious key was skipped. Check that the
   chord isn't already bound in that scope; `keymapCatalogIsConsistent` fails on duplicates. Add it
   to the other editors' presets only where that editor really has the binding.
3. Handle the action:
   - C++ state change: add a branch in `AppController::triggerAction`
     (`src/app/editor/appcontroller/AppControllerTracks.cpp`) that calls a controller method.
   - QML-only view state (tools, zoom): handle it in `dispatchGlobalAction` in `src/qml/Main.qml`,
     or in a panel that registers through `ShellBridge.registerActionHandler`.
4. Esc and cancel: don't add per-item `Shortcut { sequence: "Esc" }`. Drag cancel and
   `clearSelection` are routed centrally in `Main.qml` (`dispatchAction` / `dispatchChord`).
5. Ctrl+K search enables actions through `SearchIndex::actionEnabled` (`src/app/editor/SearchIndex.cpp`).
   If the action needs a selected clip, add it to `kClipActions`. If it depends on an
   `AppController` bool property, add it to `kActionFlags`.
6. Labels are translatable through `QT_TRANSLATE_NOOP`. Catalogues go in their own commit (`/i18n`).
7. Run `/build`, then `/test` with filter `EditorState` (runs `keymapCatalogIsConsistent`). Check
   that the action shows in Settings → Keyboard shortcuts, for example with
   `/qml-preview SettingsKeymapPage`.
