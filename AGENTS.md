# AGENTS.md

Guide for coding agents and human contributors working on Drift (C++20, Qt 6.11+, QML, FFmpeg,
GPL-3.0). It holds the rules and design decisions you cannot easily work out from the code. Read
[CONTRIBUTING.md](CONTRIBUTING.md) for the PR process and [docs/BUILDING.md](docs/BUILDING.md) for
setup.

## Rules you must follow

1. **New effects go to Drift-Addons unless they need an engine change.** An effect, transition,
   template or audio effect that works with the existing engine (an `effect.json` plus shaders, see
   [docs/custom-effects.md](docs/custom-effects.md) and [docs/gpu-effects.md](docs/gpu-effects.md))
   does **not** belong in this repo. Put it in
   [CutWire-Studios/Drift-Addons](https://github.com/CutWire-Studios/Drift-Addons) under
   `content/effects/`, `content/effects-trending/` or `content/transitions/`. Only an effect that
   needs an engine change belongs here, together with that change. Examples: a new `backend`, a new
   `requires` input (like `depth`, `face` or `mask`), a new parameter type or uniform, frame history,
   or drawing past the clip frame. **Every effect PR must say which case applies and why.** For an
   engine PR, name the engine change and explain why the addon format cannot express the effect.
2. **Every new UI component gets a QML preview fixture and is smoke-tested with it.** See
   [QML previews](#qml-previews-and-smoke-tests). If a component truly cannot be previewed, say so
   in the PR.
3. **No business logic or state in QML JavaScript.** QML JS is view glue only: bindings, small
   handlers, simple scalar variables. Never keep arrays of objects, caches, selection models or
   drag/hit-test/curve math in JS. Put logic and state in C++ controllers or models exposed to QML.
   Panel JS was ported to C++ (`KeyframeLanesItem`, `KeyframeCurvesItem`, `CurveGraphModel`)
   because JS arrays caused GC pauses that made playback stutter. For example, never loop over
   `clipData.subtitleCues` in a binding driven by the playhead.

## How to work in this repo

- Choose simple and reliable over clever. Avoid fragile platform-specific tricks (for example
  zero-copy paths) unless the task asks for them.
- Do exactly what was asked. Don't refactor, rename, "clean up", replace assets or revert
  neighbouring code that you weren't asked to touch. Report unrelated problems instead of fixing
  them silently.
- Don't add backward-compatibility layers, migration shims or forwarding wrappers unless asked.
  Bumping the project format with a load-time migration is the accepted way to change saved data.
- Don't over-abstract. No helper, base class or template for a single use; three similar lines
  beat a premature helper. No speculative options, settings or extension points.
- Look for an existing helper, controller or pattern in neighbouring code before writing a new one,
  and follow the conventions of the file you are editing.
- Fix root causes. Don't hide races with sleeps, timers or retries, don't add null checks or
  try/catch just to silence a crash, and never disable, skip or loosen a test to get green.
- No error handling for situations that cannot happen. Handle real failures (missing files,
  missing addons, decode errors) visibly.
- Remove the code your change replaces. No commented-out code and no TODO without an issue number.
- Don't add a dependency (FetchContent, Qt module, system library, Python package) without
  agreeing it first. Prefer what is already in the tree.
- The playback and render paths run every frame: no per-frame heap churn, disk access or blocking
  calls there.
- Drift ships on Linux, Windows, macOS, Android and the web. Guard platform code with `Q_OS_*` and
  don't assume a mouse, a keyboard or a large screen. When adding a desktop feature, decide whether
  the phone UI needs an entry point.
- Ask before you implement when the answer would change the implementation. For UX, look at how
  established editors (Premiere, Resolve, CapCut, Final Cut, Figma, Blender) handle the same thing.
- Never hardcode colours. Use theme tokens (see [Theming](#ui-and-qml)). UI must stay readable in
  both light and dark themes. Menus and tooltips must not overflow the screen edges. Use the SVG
  icons in `icons/`, never generated or placeholder icons.
- Keep heavy work off the GUI thread: decoding, probing, ML inference, file scans, encoding. The
  GUI thread only ever waits on short work.
- Verify a fix before claiming it works: reproduce the problem, fix it, run the relevant test or
  preview, and check the claims you rely on (Qt behaviour, FFmpeg options) against the source.
- Comment the *why* (a driver bug, a platform quirk, a non-obvious Qt or FFmpeg behaviour), not
  what the code does. Such comments are encouraged; match the existing source. There is no
  enforced formatter, so match the formatting of the file you edit.
- User-visible strings use `qsTr()` / `tr()` / `QCoreApplication::translate()`. Lupdate misses
  non-literal `tr()` arguments. After changing strings, run
  `cmake --build build --target update_translations`. Never commit `.qm` files.

### Commits

- One-line [Conventional Commits](https://www.conventionalcommits.org/) subject (`feat:`, `fix:`,
  `perf:`, `refactor:`, `docs:`, `test:`, `chore:`, `ci:`, optional scope such as `fix(preview):`).
  At most 10 words after the prefix, imperative, lowercase, no trailing period. No body and no
  trailers (no `Co-Authored-By`, no "Generated with").
- One logical change per commit. Don't mix formatting or refactors into a fix.
- An issue fix ends with `closes #N`. Use `(#N)` instead when the commit only references the issue.
- Translation catalogue updates (`i18n/*.ts`) go in their own `chore(i18n): ...` commit.
- Examples: `feat: add timeline close-gap and per-clip split actions (#73)`,
  `fix(preview): use readback when the scene graph is not OpenGL`.
- Don't edit `CHANGELOG.md`. It is written at release time. Generated files
  (`resources/search-index.json`, `docs/theming-tokens.md`, `i18n/*.ts`) are regenerated by
  whoever merges parallel work, so branches should avoid touching them where possible.

### For coding agents

- Don't commit automatically. When asked to commit, strictly follow the [commit style](#commits).
  Don't push, tag, or open or merge PRs unless asked. Never force-push `main`.
- Never post to GitHub (comments, reviews, labels, closing issues) unless explicitly asked.
- When a request has several readings, list them and ask instead of picking one silently. Give a
  recommendation when you ask.
- If a required tool isn't installed, ask for it instead of working around it. Python tools run in
  a virtualenv, never a global or `--user` pip install.
- Check UI with `--preview-shot` and the smoke load, not with screenshots of the user's desktop.
  For a small change, stop once it builds.
- Report back briefly: what changed, what you verified, what you could not verify. Show failing
  output instead of paraphrasing it, and never call an unverified fix done.
- Parallel agents work in separate git worktrees, defer builds to the end, and leave generated
  files to whoever merges.

### Releasing (maintainers)

The version is in several places, and `release.yml` ("Verify release readiness") fails if they
disagree. Bump all of them together, then grep the repo for the old version:
`CMakeLists.txt` `project(Drift VERSION x.y.z)`, `packaging/arch/PKGBUILD` `pkgver`,
`flake.nix` `version`, a new `<release>` with notes in `flatpak/org.cutwire.Drift.metainfo.xml`
(`scripts/extract_release_notes.py` reads it), and "Last released version" in `CHANGELOG.md`.
The Android `versionCode` comes from the CMake version (major*10000 + minor*100 + patch).

## Build and test

- `cmake --preset dev` (clang, Debug, `build-dev/`, QML cachegen off) is the fast inner loop;
  `dev-gcc` and `ci-linux` also exist. A plain `cmake -B build -DCMAKE_BUILD_TYPE=Debug` works too.
  `DRIFT_LINKER`, ccache and `DRIFT_PCH` are set up in `cmake/DriftBuildSpeed.cmake` and `CMakeLists.txt`.
- Pick `-j` from free memory, about 2 GB per job, capped at nproc. An unbounded `-j` runs out of
  memory, and that looks like a compiler error:
  `cmake --build build -j "$(python3 scripts/dev/jobs.py)"`
- `scripts/dev/` holds stdlib-only helpers for this work. Each has `--help`:
  - `jobs.py`: the job count above
  - `previews.py`, `smoke_load.py`: QML checks
  - `lint.py`: clang-tidy, clazy and qmllint on changed files
  - `pre_pr.py`: mechanical PR checks
  - `i18n_diff.py`: catalogue changes
  - `logcat_qml.py`: Android QML errors
- Changes to `CMakeLists.txt`, `AppController.h` or other widely included headers recompile most of
  the tree. Skip a full build for trivial changes.
- `ctest --test-dir build --output-on-failure`. GL tests need a real display or Xvfb, not
  `QT_QPA_PLATFORM=offscreen` (Mesa offscreen has no usable GL, so compositor tests compare
  against a null frame). Headless:
  `QT_QPA_PLATFORM=xcb xvfb-run -a -s "-screen 0 1280x1024x24" ctest --test-dir build --output-on-failure`
- **Linting:** `python3 scripts/dev/lint.py` runs clang-tidy (`.clang-tidy`), clazy
  (`cmake/clazy-checks.txt`) and qmllint (`.qmllint.ini`) on the files changed against `origin/main`
  (`--all` for the tree, `--only cpp|clazy|qml`). It needs a build directory configured with
  `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` and built, so the generated sources exist. The CI `lint` job
  runs the same script and fails on bug-finding clang-tidy groups (`WarningsAsErrors`), any clazy
  finding and qmllint `error` categories; naming and performance findings only warn. Suppress a
  false positive on its line with `// NOLINT(check-name): reason`, never a blanket `NOLINT`.
- Local builds run lupdate (`DRIFT_AUTO_UPDATE_TRANSLATIONS`), and the `Translations` test
  regenerates catalogues. Both rewrite `i18n/*.ts`. Run `git checkout -- i18n` unless you meant to
  change them.
- **A green build and ctest do not catch QML errors.** Smoke-load the app after any QML change.
- Don't prune includes with Linux-only compile trials. Includes used only inside `Q_OS_ANDROID` or
  `Q_OS_MACOS` blocks disappear silently.
- Qt floor is 6.11 (`find_package(Qt6 6.11 ...)`). QML must not use types newer than the CI Qt pin.
  0.9.3 shipped broken because CI built with an older Qt than development did.
- A new FetchContent dependency also needs an entry in `flake.nix`, or `nix build` breaks.
- A worktree needs `build/_deps` and `third_party/prebuilt` copied from the main checkout.

## QML previews and smoke tests

The preview mechanism is documented in [docs/qml-previews.md](docs/qml-previews.md). It is compiled
in when `DRIFT_QML_PREVIEWS` is on, which is the default for Debug builds (desktop only).

- `build/drift --preview=<TypeName>` opens one component in its own window, using the real
  singletons (`EditorState`, `Theme`, ...). Use comma-separated names for several. Pass a project
  path for real data. `DRIFT_THEME=light` checks the light theme.
- A component with `required` properties, or one that needs context, gets a fixture
  `<Name>_Preview.qml` next to it, which `--preview=<Name>` loads instead. Examples:
  `src/qml/components/EasingTile_Preview.qml`, `src/qml/TimelinePanel_Preview.qml`. CMake globs
  `src/qml/**/*_Preview.qml`, so adding one only needs a rebuild. Show several states side by side.
  For panels that need clips, use `PreviewMockData` and `readonly property bool previewReady: mock.ready`.
- Headless check: `QT_QPA_PLATFORM=offscreen build/drift --preview=Name --preview-shot=/tmp/shots`.
  It exits 1 if any preview fails to load. GPU-drawn content (preview viewport, Skia text) comes out
  blank offscreen, so drop `offscreen` for those. `python3 scripts/dev/previews.py --changed`
  batch-runs the fixtures you touched, with QML errors per preview and an `index.html` contact sheet.
  It also takes names, globs, `--theme both` and `--phone-tool`.
- The phone UI: `build/drift --preview=DemoPhone --phone-tool=<toolSpecs id>[:mode] --preview-shot=<dir>`
  (options are listed at the top of `src/qml/DemoPhone_Preview.qml`). Don't use `offscreen` here,
  because the viewport comes out blank.
- Full-editor smoke load: `python3 scripts/dev/smoke_load.py` runs drift offscreen for 30 s with a
  throwaway profile (Quick Setup marked done) and reports the QML errors. Plain `timeout` is not
  enough, because drift does not always exit on SIGTERM. Any `.qml:` error is a bug. Exit code 139 under offscreen is a known crash in
  `TimelineTrackItem::updatePaintNode`. On Android, QML runtime errors (such as calling a signal
  with too few arguments) only show up in `adb logcat`.

## Architecture rules

- **Layout:** `src/` is `app/` > `ui/` > `playback/` > `engine/` > `core/`, with nested domain
  folders. `core` and `engine` don't include `app`, `ui` or `playback`. Includes are relative to
  `src/` (`"engine/render2d/skia/SkiaRuntime.h"`). Put new files in the matching folder.
- **Registering QML types:** C++ types are registered by the `Drift` QML module (`qt_add_qml_module`
  in `CMakeLists.txt`), never with `qmlRegister*` in `main.cpp`. Put `QML_ELEMENT` (or
  `QML_NAMED_ELEMENT(Name)`, plus `QML_UNCREATABLE("reason")` for types QML must not create) in the
  header of a class compiled into the `drift` target, and make sure the header is in the `drift`
  sources and its directory is in `target_include_directories(drift PRIVATE ...)`, because
  qmltyperegistrar emits basename-only includes. A class in a static library (`driftapp`,
  `driftsurfaces`) gets a `QML_FOREIGN` wrapper in `src/app/QmlForeignTypes.h` instead. An object
  `main()` owns and QML reaches by name is a singleton: add a `DRIFT_QML_INSTANCE_SINGLETON` line
  there and assign its `instance` in `main()` before the engine loads QML. A default-constructible
  singleton uses `QML_SINGLETON`; one that wraps an existing object needs `static T *create(QQmlEngine *, QJSEngine *)`
  returning that object with `QJSEngine::CppOwnership`.
- **Controllers:** feature state lives in controllers owned by `AppController` and exposed as
  `CONSTANT` `Q_PROPERTY`s (`EditorState.bin`, `EditorState.subtitles`, ...). Don't add forwarding
  shims to `AppController`, and keep MCP tool names and schemas stable. A new `src/app` controller
  must also go into the `tst_mcp` source list in `tests/CMakeLists.txt`.
- **MCP parity:** an agent can do whatever a user can through MCP (`src/app/mcp/`). Features need
  both a GUI and an MCP path. The MCP effect guide (`src/app/mcp/tools/McpEffectAuthoring.cpp`)
  must stay in step with `docs/custom-effects.md`.
- **Project format:** `Project::kCurrentVersion` in `src/core/project/Project.h`. Bump it (with a
  migration on load) when a change alters saved data. Parallel branches must agree on who bumps it.
- **ONNX Runtime is dlopened, never linked** (`src/engine/ml/runtime/`). The code is built with
  `ORT_API_MANUAL_INIT`, so nothing in `Ort::` may be used before `drift::ort::ensureLoaded()`
  succeeds. Get the env and memory info from `drift::ort::env()` / `cpuMemory()`. The loaded
  library is fixed for the life of the process. Some models must stay on the plain CPU provider
  unless the user picks an EP (RVM matting, restore models, Whisper with `ORT_DISABLE_ALL`). Don't
  switch them to shared session options without benchmarking, because WebGPU produced silently
  empty or wrong results.
- **Optional native libraries and models are addons**, downloaded at runtime as signed `.driftpkg`
  files, never bundled: ONNX runtimes, PDFium, llama-server, models, fonts. When an addon is
  missing, the UI must degrade (for example a placeholder or an "Install ..." prompt) and recover
  without a restart once it is installed. Packaged builds bundle only the core effects
  (`DRIFT_BUNDLE_CORE_PACKAGES_ONLY`, `DRIFT_CORE_EFFECTS`).
- **Masks** are normalized to the clip's own layer frame, not the canvas, and travel with the
  clip's transform. On-canvas mask UI follows the clip's transformed rect. Masks are Mask-kind
  adjustment clips linked to the media clip; edit the adjustment clip, not the media clip.
- **GPU effects:** the scene camera moves every layer, flat ones included. Layers draw in track
  order, not depth order. Alpha is a frequent source of bugs (`GlTarget::premultiplied`): read the
  code before assuming straight or premultiplied alpha. Anything sized in pixels must be sized
  relative to the clip, not the frame, or preview (half resolution) and export will differ.
- **Proxies** sit next to the source (`<stem>_proxy_<N>.mp4`). Never delete linked external proxy
  files. `lookupPreview` must not touch the disk.
- **Android `content://` URIs:** don't trust `QFile` with them, because Qt re-encodes document ids.
  Use `AndroidUri::openForRead/openForWrite` (`src/engine/platform/AndroidUri.h`).

## UI and QML

- **Theming:** add a component token block to `resources/themes/dark.json` and `light.json`
  (referencing `$semantic.*`), read it as `Theme.c.<component>.<token>`, then run
  `scripts/gen-theme-tokens.py` to regenerate `docs/theming-tokens.md`. Bump
  `ThemeManager::kSchemaVersion` only when an existing key changes meaning.
- **Settings:** pages are `Settings*Page.qml` built from `SettingsRow`, `SettingsGroupHeader` and
  `SettingsPage` (`src/qml/components/shell/`). A new row sets `query: page.query` and keywords. A
  new page needs an entry in the `pages` array, a `PageSlot` and a `searchHasMatches` entry in
  `SettingsPane.qml`. Use `available:` for platform
  gating, not `visible:`.
- **Global search (Ctrl+K):** controls carry a `searchId` or `SearchAnchor`. After you change these
  annotations, run `scripts/gen-search-index.py` (`--check` fails on a stale index or a duplicate id).
  Navigation goes through `ShellBridge.navigate`.
- **Shell:** panels reach main-window functions through the `ShellBridge` singleton, not
  `Window.window`. Never destroy `PreviewPanel` (use `takeItem`, never `removeItem`). New tool
  windows use `src/qml/components/shell/ToolWindow.qml`, which becomes an in-scene page on Android.
- **Keymap:** a new action goes in `KeymapCatalog` and in the Drift preset (`KeymapPresets`), with
  an empty list if it has no default key. A test checks this. Esc-to-cancel during drags is routed
  centrally in `Main.qml` (`dispatchAction`). Never add Esc `Shortcut`s on individual items.
- **Input:** branch on the device of each press, not on `Theme.touchInput` (which only affects
  sizing). In QML, latch `mouse.source !== Qt.MouseEventNotSynthesized` in `onPressed`. On phones,
  draw small visuals (chips about 32 px, buttons about 36 px) with an invisible hit area of at least
  `Theme.androidMinTouchTarget`. Don't inflate the visuals.
- **Manipulators** (transform, crop, path, masks, gizmo): the logic is C++ in `src/ui/manip/`, with
  thin QML in `src/qml/components/manip/`. Follow the modifiers convention: Shift constrains, Alt
  works from the centre or breaks the tangent, Ctrl suspends snapping.
- **Text on the preview** is drawn by the compositor. Never put a Qt text item over a clip.
