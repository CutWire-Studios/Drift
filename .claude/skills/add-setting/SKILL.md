---
name: add-setting
description: Add a user setting (and optionally a settings page) that is searchable with Ctrl+K
argument-hint: <setting description, and which page it belongs on>
---
Add this setting: $ARGUMENTS

1. Pick the page: open `src/qml/components/shell/SettingsPane.qml` (the `pages` array) and the
   matching `Settings<Page>Page.qml` in the same folder. Prefer an existing page and group.
2. State in C++: add a `Q_PROPERTY` (READ/WRITE/NOTIFY) to `PreferencesController`
   (`src/app/editor/PreferencesController.*`, exposed as `EditorState.preferences`), stored in
   `QSettings` under a `<area>/<name>` key. If the setting belongs to a feature controller, put it
   there instead. No settings logic in QML JS.
3. The row: add a `SettingsRow` (see `SettingsExportPage.qml`) with `title: qsTr(...)`,
   `description`, a unique kebab-case `searchId`, `keywords` (synonyms users would type),
   `query: page.query`, and a themed control bound to the property. Use `available:` for platform
   gating, never `visible:`.
4. A new page only: create `Settings<Name>Page.qml` (a `SettingsPage` root with `pageId` and
   `title`). In `SettingsPane.qml`, add it to `pages` (id, title, keywords), add a `PageSlot`, and
   add the slot to the `searchHasMatches` list.
5. Regenerate the search index with `python3 scripts/gen-search-index.py`, then run
   `python3 scripts/gen-search-index.py --check`. Commit `resources/search-index.json` with the change.
6. Colours come only from theme tokens. The user-visible strings are translatable. Regenerate the
   catalogues in a separate commit (`cmake --build build --target update_translations`).
7. Build, then run `python3 scripts/dev/previews.py Settings<Page>Page --theme both` and check
   that the row is in the shot. Check that a Ctrl+K search for one of its keywords finds it, and
   that the value survives a restart. Finish with `/smoke-load`.
