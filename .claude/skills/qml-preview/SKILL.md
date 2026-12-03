---
name: qml-preview
description: Preview, debug or smoke-test QML components with drift's --preview mechanism
argument-hint: <QML type names or globs, or --changed>
---
Preview and smoke-test: $ARGUMENTS. The full reference is docs/qml-previews.md.

1. Use a Debug build with `DRIFT_QML_PREVIEWS` on (the default for Debug; never on Android or
   wasm). `scripts/dev/previews.py` checks for it and finds `build-dev/` or `build/` (or `--build-dir`).
2. Find the component: `python3 scripts/dev/previews.py --list` lists the fixtures, previewable
   types and phone tools. The preview name is the QML file's basename.
3. Add a fixture `<Name>_Preview.qml` next to the component when it has `required` properties,
   reaches into a parent (`appWindow`, panel ids) or has several states worth showing side by
   side. The script marks such components `needs a _Preview.qml fixture`. A fixture is a plain
   `Item` root with its own `implicitWidth`/`implicitHeight`.
   - Panels that need clips: add `PreviewMockData { id: mock }` and
     `readonly property bool previewReady: mock.ready`, and set `shown: true` only if the
     component declares `property bool shown`.
   - Copy an existing fixture: `src/qml/components/EasingTile_Preview.qml`,
     `src/qml/TimelinePanel_Preview.qml`, `src/qml/PropertiesPanel_Preview.qml`.
   Fixtures are globbed, so rebuild with no CMakeLists.txt change.
4. Run it:
   - `python3 scripts/dev/previews.py $ARGUMENTS --theme both`, for names or globs
   - `python3 scripts/dev/previews.py --changed [BASE]`, for everything touched vs origin/main
     (the working tree included)
   - `python3 scripts/dev/previews.py --phone-tool <id>[:mode]` (or `all`), for the phone tool pages
   It prints PASS, WARN or FAIL per preview with the `.qml:` lines, writes the PNGs and
   `index.html` to `<build-dir>/preview-shots/`, and exits 1 on any failure. Open the PNGs to
   check the result.
5. Offscreen (the default) draws GPU and Skia content (preview viewport, text, thumbnails)
   blank, and timeline panels crash there. For those, use `--no-offscreen`, under
   `xvfb-run -a -s "-screen 0 1600x1200x24"` when there is no display.
6. Fix every error and warning in your components. "X is not a type" for a C++ type means it is
   missing a `qmlRegisterType` call in `src/app/main.cpp`.
7. Then run `/smoke-load`, because a component can load alone and still break where it is used.
