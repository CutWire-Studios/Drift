---
paths:
  - "src/app/editor/keymap/**"
  - "src/qml/Main.qml"
---

# Keymap

- A new action goes in `KeymapCatalog` and in the Drift preset (`KeymapPresets`), with an empty
  list if it has no default key. A test checks this.
- Esc-to-cancel during drags is routed centrally in `Main.qml` (`dispatchAction`). Never add Esc
  `Shortcut`s on individual items.
