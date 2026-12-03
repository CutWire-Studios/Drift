---
paths:
  - "src/qml/components/shell/Settings*.qml"
---

# Settings pages

Pages are `Settings*Page.qml` built from `SettingsRow`, `SettingsGroupHeader` and `SettingsPage`
(`src/qml/components/shell/`). A new row sets `query: page.query` and keywords. A new page needs an
entry in the `pages` array, a `PageSlot` and a `searchHasMatches` entry in `SettingsPane.qml`. Use
`available:` for platform gating, not `visible:`.
