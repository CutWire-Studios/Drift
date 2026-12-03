# Code quality plan

Plan to make Drift's lint gate real, clean the tree, harden the build and make dependencies
traceable. Started 2026-12-03 from a lint review (clang-tidy and clazy) plus research on Qt/QML and
C++ practice, library replacements, dependency sourcing and Rust/Zig.

## Decisions

- **Clean the whole tree, then gate the whole tree.** This covers clang-tidy, clazy, the new
  compiler warnings (including `-Wconversion` on `core/` and `engine/`) and every qmllint category we
  turn on. No changed-lines ratchet.
- **Move to C++23** for `std::expected`, once the pinned Android NDK, emsdk, Apple clang and MSVC
  are confirmed to support it. Migrate every `bool` + `QString *error` API (about 457), one module
  per commit.
- **Dependencies:** pins live in `third_party/sources.lock` (size and SHA-512, served from the
  deps mirror) and the vcpkg manifests. Add a per-release SBOM and scheduled vulnerability scans
  on top of them.
- **No Rust or Zig.** About 82-93% of `core/` and `engine/` files include Qt headers, so a port
  would mostly be conversion code. The riskiest code (FFmpeg, Skia, GL, ONNX) would not move. Rust
  on Emscripten conflicts with Qt's wasm exception flags, and Zig is pre-1.0 and not memory safe.
  Hardening, sanitizers and fuzzing give the safety benefit instead.
- **Third-party replacements:** almost nothing is worth a new dependency. Swap the hand-written
  CRC32 in `engine/encode/bake/BakeFile.cpp` for zlib's `crc32()`. Investigate the hand-written
  HTTP servers (`McpHttp`, `FarmHttp`, `PhoneRemoteServer`; `QHttpServer` would be a new Qt module,
  not on wasm) and check `LoudnessMeter` against the EBU test vectors.

## Phase 0: make the gate run

- SDL: set `SDL_UNIX_CONSOLE_BUILD=ON` next to `SDL_VIDEO OFF`. This also fixes Linux CTest.
- Run the Lint CI job in an `archlinux` container with current clang-tidy and a clazy built
  against the same LLVM. Fix the wrong "nothing is compiled" comment in the workflow.
- `lint.py` fails loudly (exit 2) on config parse errors, on findings in non-source files and on
  tools older than the minimum version. Write the minimum versions in AGENTS.md.
- Check C++23 (`std::expected`) support on every target toolchain, then set
  `CMAKE_CXX_STANDARD 23`.

## Phase 1: lint rules

- `.clang-tidy`: replace the `bugprone-*` `WarningsAsErrors` wildcard with an explicit list of
  checks that rarely misfire (use-after-move, dangling-handle, unused-raii, sizeof-expression,
  suspicious-memset-usage, string-constructor, infinite-loop, move-forwarding-reference,
  forwarding-reference-overload, virtual-near-miss, parent-virtual-call, copy-constructor-init,
  unhandled-self-assignment, inaccurate-erase, fold-init-type, swapped-arguments,
  suspicious-missing-comma, too-small-loop-variable, undelegated-constructor, unused-return-value,
  optional-value-conversion, return-const-ref-from-parameter, plus slicing, virtual-class-destructor,
  no-malloc, use-override and the core, cplusplus, unix, security and deadcode analyzers).
- Disable `bugprone-suspicious-include`, `implicit-widening-of-multiplication-result` and
  `clang-analyzer-optin.core.EnumCastOutOfRange`. Remove check names that don't exist. Anchor
  `HeaderFilterRegex` to `src/(app|ui|playback|engine|core)/`.
- Add as warnings: `bugprone-unchecked-optional-access`, `misc-redundant-expression`,
  `readability-misleading-indentation`, `modernize-use-nodiscard`, `cppcoreguidelines-init-variables`.
- clazy: drop `level0,level1`, `detaching-member` and `container-inside-loop`. Keep an explicit
  bug list (connect checks, `returning-data-from-temporary`, `temporary-iterator`,
  `detaching-temporary`, `mutable-container-key`, `incorrect-emit`, the signal checks,
  `wrong-qevent-cast`, `writing-to-temporary`, `fully-qualified-moc-types`). Performance checks go
  in a separate list that only warns.
- qmllint (`.qmllint.ini`): `ContextProperties=error` (whitelist `PreviewMediaDir`),
  `DuplicatePropertyBinding=error`, `Quick.*` (anchors, layouts, colour, var type) at warning,
  `UnqualifiedAccess`, `CompilerWarnings` and `PreferNonVarProperties` at warning, to become errors
  after the cleanup. Check that every key exists in Qt 6.11.

## Phase 2: compiler warnings, hardening, sanitizers

- Project targets only: `-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual
  -Wformat=2 -Wimplicit-fallthrough -Wnull-dereference`, `/W4 /permissive-` on MSVC.
  `-Werror=return-type -Werror=format-security`. `-Wconversion -Wsign-conversion` on `core/` and
  `engine/`.
- Hardening: `_GLIBCXX_ASSERTIONS`, `_LIBCPP_HARDENING_MODE=FAST` (EXTENSIVE in CI and debug),
  `_FORTIFY_SOURCE=3`, `-fstack-protector-strong`, `-fstack-clash-protection`, `-fcf-protection`
  (x86_64) and `-mbranch-protection=standard` (AArch64). Benchmark `-ftrivial-auto-var-init=zero`
  on the render path before enabling it.
- ASan and UBSan on PRs (already in `cmake/DriftSanitizers.cmake`, nightly today). TSan stays nightly.

## Phase 1b/2b: whole-tree cleanup

Run all tools over the whole tree once and fix or `NOLINT(check): reason` every finding, one
directory per commit, in parallel worktrees. Then remove the changed-files filter from `lint.py`
and make the warning-level QML categories errors.

QML order: give `Theme.c` and `Theme.tokens` a proper type first (they are `property var` at
`Theme.qml:153`, which causes most of the ~29k qmlsc compile failures), re-measure, then fix
unqualified access (~3k), `pragma ComponentBehavior: Bound` (~1,373 files) and `property var`.
Move JS logic out of `TimelinePanel.qml` and `Main.qml` into C++ controllers.

## Phase 3: code patterns

- FFmpeg RAII: one `engine/` header with `unique_ptr` aliases and deleters for `AVFrame`,
  `AVPacket`, `AVCodecContext`, `AVFormatContext`, `SwsContext`, `SwrContext`. Migrate the ~218
  manual frees.
- `std::expected<T, E>` + `[[nodiscard]]` for every `bool` + `QString *error` API.
- `std::span` for pointer + size parameters, starting with the binary parsers (`VegasReader.cpp`).
- Fuzz targets (libFuzzer + ASan/UBSan) for `core/interchange`, `core/base/ZipArchive` and addon
  package reading.
- zlib `crc32()` in `BakeFile.cpp`.

## Phase 4: dependencies and SBOM

- Pinning is done on main: `third_party/sources.lock` with `fetch-pinned.sh` and
  `cmake/DriftPinned.cmake`, vcpkg manifests, and GitHub Actions pinned to commit SHAs.
- Resolve the FFmpeg version split (n7.1 desktop, n8.1.2 Android/wasm), the two Lua copies and
  record the cgltf version.
- CycloneDX SBOM per release artifact, generated from `sources.lock` and the vcpkg manifests,
  attested with `actions/attest-sbom`; sbomnix for Nix.
- Scheduled grype or OSV-Scanner job that opens issues. Dependabot for `github-actions`.
- Addons: each `.driftpkg` carries a CycloneDX SBOM produced by drift-addons.

### Addon SBOM convention (proposal, not implemented in the app)

- Every `.driftpkg` contains `sbom.cdx.json` at the package root, next to the manifest.
- Format is CycloneDX 1.6 JSON. `metadata.component` is the addon (its manifest id and version);
  `components` lists each bundled library or model with name, version, purl, SPDX licence and a
  SHA-256 hash, and models also carry their source URL as a `distribution` external reference.
- drift-addons produces it at pack time (the `package-addon` step) from a per-addon lock file
  in the same shape as this repo's `third_party/sources.lock`, using a copy of this repo's SBOM
  script, so the file is never hand-written.
- The package signature covers it, as it covers every file in the archive. The manifest records its
  SHA-256 so the installer can refuse a package whose SBOM was swapped.
- The app only stores it unpacked beside the addon; the weekly deps-scan workflow in drift-addons
  scans the SBOMs of published packages, and this repo's scan stays limited to its own pins.

## Open items to verify

- clang-tidy check names against the pinned LLVM.
- C++23 library support on the pinned NDK and emsdk.
- qmllint category keys in Qt 6.11.
- Render-path cost of `-ftrivial-auto-var-init`.
