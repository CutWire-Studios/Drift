---
paths:
  - "src/qml/**/*.qml"
---

# QML

- **No business logic or state in QML JavaScript.** QML JS is view glue only: bindings, small
  handlers, simple scalar variables. Never keep arrays of objects, caches, selection models or
  drag/hit-test/curve math in JS. Put logic and state in C++ controllers or models exposed to QML.
  Panel JS was ported to C++ (`KeyframeLanesItem`, `KeyframeCurvesItem`, `CurveGraphModel`)
  because JS arrays caused GC pauses that made playback stutter. For example, never loop over
  `clipData.subtitleCues` in a binding driven by the playhead.
- Qt floor is 6.11 (`find_package(Qt6 6.11 ...)`). QML must not use types newer than the CI Qt pin.
  0.9.3 shipped broken because CI built with an older Qt than development did.
- **Global search (Ctrl+K):** controls carry a `searchId` or `SearchAnchor`. After you change these
  annotations, run `scripts/gen-search-index.py` (`--check` fails on a stale index or a duplicate id).
  Navigation goes through `ShellBridge.navigate`.
- **Shell:** panels reach main-window functions through the `ShellBridge` singleton, not
  `Window.window`. Never destroy `PreviewPanel` (use `takeItem`, never `removeItem`). New tool
  windows use `src/qml/components/shell/ToolWindow.qml`, which becomes an in-scene page on Android.
- **Input:** branch on the device of each press, not on `Theme.touchInput` (which only affects
  sizing). In QML, latch `mouse.source !== Qt.MouseEventNotSynthesized` in `onPressed`. On phones,
  draw small visuals (chips about 32 px, buttons about 36 px) with an invisible hit area of at least
  `Theme.androidMinTouchTarget`. Don't inflate the visuals.
- **Binding dependencies:** never use `void x`, `(x, y)`, a bare `x;` or an unused `const r = x` to
  make a binding re-evaluate. qmlcachegen drops those reads as dead code when it compiles the binding
  to C++, so it silently stops updating. Call `Reactive.dependsOn(x)` instead. The `dev` preset has
  cachegen off and does not show the bug.
- A binding that calls a method (`Q_INVOKABLE`) does not track what the method reads. Prefer a
  `Q_PROPERTY` with a `NOTIFY` signal. Otherwise, also read a notifying property that covers the
  state, with `Reactive.dependsOn` if its value is unused.
- Setting a property where a component is used replaces the component's own binding. Don't set
  `visible` on one that binds its own `visible`: use an input it offers (such as `available`) or
  repeat its condition.
- **Text on the preview** is drawn by the compositor. Never put a Qt text item over a clip.
- Esc-to-cancel during drags is routed centrally in `Main.qml` (`dispatchAction`). Never add Esc
  `Shortcut`s on individual items.
- On Android, QML runtime errors (such as calling a signal with too few arguments) only show up in
  `adb logcat`.

## Previews and smoke tests

Every new UI component gets a QML preview fixture and is smoke-tested with it. If a component truly
cannot be previewed, say so in the PR. **A green build and ctest do not catch QML errors.**
Smoke-load the app after any QML change.

The preview mechanism is documented in [docs/qml-previews.md](../../docs/qml-previews.md). It is
compiled in when `DRIFT_QML_PREVIEWS` is on, which is the default for Debug builds (desktop only).

- `build/drift --preview=<TypeName>` opens one component in its own window, using the real
  singletons (`EditorState`, `Theme`, ...). Use comma-separated names for several. Pass a project
  path for real data. `DRIFT_THEME=light` checks the light theme.
- A component with `required` properties, or one that needs context, gets a fixture
  `<Name>_Preview.qml` next to it, which `--preview=<Name>` loads instead. Examples:
  `src/qml/components/EasingTile_Preview.qml`, `src/qml/TimelinePanel_Preview.qml`. CMake globs
  `src/qml/**/*_Preview.qml`, so adding one only needs a rebuild. Show several states side by side.
  For panels that need clips, use `PreviewMockData` and `readonly property bool previewReady: mock.ready`.
- Headless check: `QT_QPA_PLATFORM=offscreen build/drift --preview=Name --preview-shot=/tmp/shots`.
  It exits 1 on any QML diagnostic the fixture does not declare in `expectedDiagnostics`, a preview
  that is not ready and presented, or a watchdog timeout. GPU-drawn content (preview viewport, Skia
  text) comes out blank offscreen, so drop `offscreen` for those. `python3 scripts/dev/previews.py --changed`
  batch-runs the fixtures you touched (`--load-only` checks without images), with QML errors per
  preview and an `index.html` contact sheet. It also takes names, globs, `--file`, `--theme both`
  and `--phone-tool`.
- A fixture that raises a diagnostic on purpose declares it with an exact count in
  `expectedDiagnostics`. Mock-data fixtures import the committed media in `tests/data/preview-media/`.
- The phone UI: `build/drift --preview=DemoPhone --phone-tool=<toolSpecs id>[:mode] --preview-shot=<dir>`
  (options are listed at the top of `src/qml/DemoPhone_Preview.qml`). Don't use `offscreen` here,
  because the viewport comes out blank.
- Full-editor smoke load: `python3 scripts/dev/smoke_load.py` loads the editor offscreen with a
  throwaway profile (Quick Setup marked done). It passes only when drift exits 0 on its own, writes
  its completion record and raises no QML diagnostic. A signal death (including exit 139) or a
  timeout (default 60 s, `--timeout`) fails. Plain `timeout` is not enough, because drift does not
  always exit on SIGTERM. Any `.qml:` error is a bug.
