# AGENTS.md

Guide for coding agents and human contributors working on Drift (C++23, Qt 6.11+, QML, FFmpeg,
GPL-3.0). It holds the rules and design decisions you cannot easily work out from the code. Read
[CONTRIBUTING.md](CONTRIBUTING.md) for the PR process and [docs/BUILDING.md](docs/BUILDING.md) for
setup.

## Rules you must follow

1. **New effects go to Drift-Addons unless they need an engine change.** Only an effect that needs
   an engine change (a new `backend`, `requires` input, parameter type, frame history, ...) belongs
   in this repo. **Every effect PR must say which case applies and why.** Details:
   [.claude/rules/effects.md](.claude/rules/effects.md).
2. **Every new UI component gets a QML preview fixture and is smoke-tested with it.** See
   [QML previews](#qml-previews-and-smoke-tests). If a component truly cannot be previewed, say so
   in the PR.
3. **No business logic or state in QML JavaScript.** QML JS is view glue only; logic and state go
   in C++ controllers or models. Details: [.claude/rules/qml.md](.claude/rules/qml.md).

Path-specific details live in [`.claude/rules/`](.claude/rules/): one file per area, each listing
the paths it applies to in its `paths:` front matter. Claude Code loads a rule when it touches a
matching file; other agents and humans should open the rule file linked below before working in
that area.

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

The version is in several places that must be bumped together. See
[.claude/rules/release.md](.claude/rules/release.md).

## Build and test

- `cmake --preset dev` (clang, Debug, `build-dev/`, QML cachegen off) is the fast inner loop;
  `dev-gcc` and `ci-linux` also exist. A plain `cmake -B build -DCMAKE_BUILD_TYPE=Debug` works too.
  `DRIFT_LINKER`, ccache and `DRIFT_PCH` are set up in `cmake/DriftBuildSpeed.cmake` and `CMakeLists.txt`.
- Install `mold` and `ccache` (`sudo apt install mold ccache`, or your distro's packages). The
  build uses them when found and silently falls back to a slow linker and no cache otherwise. If
  configure prints `Drift linker: gold` or `default`, or no `Drift ccache:` line, ask the user to
  install them. In an existing build directory the "not found" result is cached: after
  installing, run `cmake -U 'DRIFT_LINKER_HAS_*' -U DRIFT_CCACHE_PROGRAM <build-dir>`.
- Build with `-j "$(nproc)"` unless asked otherwise: `cmake --build build -j "$(nproc)"`. Never
  use an unbounded `-j`; it runs out of memory, and that looks like a compiler error. On a
  low-memory machine, pick `-j` from free memory instead (about 2 GB per job, capped at nproc):
  `cmake --build build -j "$(python3 scripts/dev/jobs.py)"`
- `scripts/dev/` holds stdlib-only helpers for this work. Each has `--help`:
  - `jobs.py`: the memory-based job count above
  - `previews.py`, `smoke_load.py`: QML checks
  - `verify.py`: test profiles and the QML checks (`verify.py qml`)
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
- **Lint tool minimums:** clang-tidy 18, clazy built against LLVM 18, and Qt's own qmllint 6.11
  (`/usr/lib/qt6/bin/qmllint`, not the old `qmllint 1.0` some distros put on PATH). `lint.py`
  exits 2 below these, on a config parse error or on a tool failure, so an old clang-tidy can no
  longer ignore `.clang-tidy` and pass silently. CI runs the Lint job in an Arch container to get
  current versions.
- **Linting:** `python3 scripts/dev/lint.py` runs clang-tidy (`.clang-tidy`), clazy
  (`cmake/clazy-checks.txt` fails, `cmake/clazy-warn-checks.txt` only warns) and qmllint
  (`.qmllint.ini`) on the files changed against `origin/main` (`--all` for the tree,
  `--only cpp|clazy|qml`). It needs a build directory configured with clang and
  `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` and built, so the generated sources exist (a GCC build's
  compile commands carry flags clang-tidy and clazy reject). The CI `lint` job runs the same script
  and fails on the explicit clang-tidy `WarningsAsErrors` list, the clazy error list and qmllint
  `error` categories; everything else only warns. Suppress a
  false positive on its line with `// NOLINT(check-name): reason`, never a blanket `NOLINT`.
- Local builds run lupdate (`DRIFT_AUTO_UPDATE_TRANSLATIONS`), and the `Translations` test
  regenerates catalogues. Both rewrite `i18n/*.ts`. Run `git checkout -- i18n` unless you meant to
  change them.
- Don't prune includes with Linux-only compile trials. Includes used only inside `Q_OS_ANDROID` or
  `Q_OS_MACOS` blocks disappear silently.
- Qt floor, FetchContent and `flake.nix`: see [.claude/rules/cmake.md](.claude/rules/cmake.md).
- A worktree needs `build/_deps` and `third_party/prebuilt` copied from the main checkout.

## QML previews and smoke tests

Use `build/drift --preview=<TypeName>` (with a `<Name>_Preview.qml` fixture for components that
need one) and `python3 scripts/dev/smoke_load.py`. **A green build and ctest do not catch QML
errors**, so smoke-load the app after any QML change. Full reference:
[docs/qml-previews.md](docs/qml-previews.md) and [.claude/rules/qml.md](.claude/rules/qml.md).

## Architecture rules

- **Layout:** `src/` is `app/` > `ui/` > `playback/` > `engine/` > `core/`, with nested domain
  folders. `core` and `engine` don't include `app`, `ui` or `playback`. Includes are relative to
  `src/` (`"engine/render2d/skia/SkiaRuntime.h"`). Put new files in the matching folder.
- **MCP parity:** an agent can do whatever a user can through MCP (`src/app/mcp/`). Features need
  both a GUI and an MCP path.
- **Optional native libraries and models are addons**, downloaded at runtime as signed `.driftpkg`
  files, never bundled: ONNX runtimes, PDFium, llama-server, models, fonts. When an addon is
  missing, the UI must degrade (for example a placeholder or an "Install ..." prompt) and recover
  without a restart once it is installed.

| Area | Rule file |
| :- | :- |
| Registering C++ types with QML | [qml-types.md](.claude/rules/qml-types.md) |
| Controllers, MCP | [app-controllers.md](.claude/rules/app-controllers.md) |
| Project format | [project-format.md](.claude/rules/project-format.md) |
| ONNX Runtime | [onnx.md](.claude/rules/onnx.md) |
| Playback, GPU effects, compositor | [rendering.md](.claude/rules/rendering.md) |
| Masks | [masks.md](.claude/rules/masks.md) |
| Proxies | [proxies.md](.claude/rules/proxies.md) |
| Android `content://` URIs | [android-uris.md](.claude/rules/android-uris.md) |

## UI and QML

| Area | Rule file |
| :- | :- |
| QML (JS, shell, input, search, previews) | [qml.md](.claude/rules/qml.md) |
| Theming | [theming.md](.claude/rules/theming.md) |
| Settings pages | [settings.md](.claude/rules/settings.md) |
| Keymap | [keymap.md](.claude/rules/keymap.md) |
| Manipulators | [manipulators.md](.claude/rules/manipulators.md) |
| Effects and transitions | [effects.md](.claude/rules/effects.md) |
