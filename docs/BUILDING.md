# Building Drift

Developer documentation for building, testing, packaging, and extending Drift. If you just want to
*use* Drift, see the [README](../README.md) — installers are on the
[releases page](https://github.com/CutWire-Studios/Drift/releases/latest).

Built with **Qt 6**, **QML**, and **FFmpeg**. Preview and export share one compositor, so what you
see is what you get.

## Requirements

| Dependency | Version |
|---|---|
| CMake | ≥ 3.21 |
| C++ compiler | C++23 (GCC 13+, Clang 18+, MSVC 2022 17.3+) |
| Qt | 6.11+ (Quick, QuickControls2, Multimedia, Test, Concurrent, Widgets, OpenGL, Network, Svg, LinguistTools) |
| Qt ImageFormats | runtime only — supplies the `qwebp` / `qtiff` plugins |
| FFmpeg | 8.x (libavformat, libavcodec, libavutil, libswscale, libswresample, libavfilter) |
| libzstd | any (addon package decompression) |
| OpenSSL | 3.x, libcrypto only (addon signature verification) |
| SoundTouch | any (pitch shifting behind the voice effects) |
| zlib | any (inflate for the Premiere / Kdenlive / Resolve / MOGRT project importers) |

ONNX Runtime powers auto-subtitles (and related ML features). Drift does not link it — only its headers are needed to build, and the library itself is an addon the user installs from the Acceleration category, which is what makes the CPU / CUDA / WebGPU choice theirs rather than the packager's. The headers are downloaded automatically at configure time; pass `-DDRIFT_FETCH_ONNXRUNTIME=OFF` to use a system install instead. A development build also stages a CPU runtime into `<build>/onnxruntime` so it works before anything is installed — `-DDRIFT_BUNDLE_ONNXRUNTIME=OFF` (what the Flatpak manifests use) turns that off, and `DRIFT_ONNXRUNTIME_DIR` points at an extracted release instead.

Qt ImageFormats is a **runtime** dependency: nothing links against it, so a build without it
succeeds and then decodes every `.webp` and `.tiff` still to a null `QImage` — a blank bin card
and a clip that renders as nothing. Install `qt6-imageformats` (Arch), `qt6-imageformats-dev`
(Debian/Ubuntu), or add `qtimageformats` to the aqtinstall module list. For Android builds it
must be present in the Qt kit that `QT_ANDROID_ROOT` points at, because `androiddeployqt` can
only bundle plugins the kit actually has:

```bash
aqt install-qt all_os android 6.11.1 android_arm64_v8a \
  -m qtmultimedia qtshadertools qtimageformats -O "$HOME/Qt"
```

On Windows, get them through [vcpkg](#dependencies-with-vcpkg). On Debian/Ubuntu install `libzstd-dev`, `libssl-dev`, `libsoundtouch-dev` and `zlib1g-dev`; on Arch, `zstd`, `openssl`, `soundtouch` and `zlib`; on macOS, `brew install qt ffmpeg zstd openssl@3 sound-touch` — zlib comes with the SDK there (see [macOS](#macos)). None of them has a download fallback — configure fails with a pkg-config error if the development headers are missing.

Optional: OpenCV for experimental background-removal builds (`-DWITH_BGREMOVAL=ON`). Only `core`, `imgproc`, and `imgcodecs` are linked.

Optional, Linux only: **Qt 6 DBus** and **libpipewire-0.3** for screen recording
(`-DDRIFT_WITH_PORTAL_CAPTURE=ON`, the default). Screen capture goes through
`xdg-desktop-portal`'s ScreenCast interface and reads frames from PipeWire; Qt's own
`QScreenCapture` is not used, because it has no Wayland path and silently delivers zero frames
there. Configure prints which way it went:

```
-- Screen recording: xdg-desktop-portal + PipeWire 1.6.9
-- Screen recording: disabled (needs Qt6 DBus and libpipewire-0.3)
```

A build without them is still a working editor — `makeScreenCaptureSource()` returns null and the
UI hides the screen-recording action. Camera recording needs neither. On Debian/Ubuntu install
`qt6-base-dev` (DBus is part of it) and `libpipewire-0.3-dev`; on Arch, `pipewire`.

Recording the screen on Wayland always shows the compositor's own share dialog, and nothing is
captured until the person answers it — that is the security model, not a bug to route around.

Skia draws text, shapes and Lottie/SVG clips on the GPU and is on by default (`-DDRIFT_WITH_SKIA=OFF` builds a video/image/audio-only editor: text, shape and Lottie/SVG clips draw nothing). Skia has no distro package Drift can rely on, so `third_party/build-skia.sh <target>` compiles a pinned milestone into `third_party/prebuilt/skia/<target>/` (linux-x64 by default; also `linux-arm64`, `mac-arm64`, `mac-x64` and `android-<abi>`). It needs `clang`, `ninja`, `python3` and `git`, plus on Linux the development packages for HarfBuzz, ICU, FreeType, fontconfig, expat, libpng and zlib (`gn` is downloaded by the script unless one is on `PATH`). The first build takes 20–40 minutes; the result is picked up by `cmake/FindSkia.cmake` automatically, or point `DRIFT_SKIA_DIR` at any directory holding a generated `SkiaConfig.cmake`. On Windows and macOS, the [vcpkg manifest](#dependencies-with-vcpkg) builds vcpkg's `skia[gl,harfbuzz,icu,freetype,png]` port instead, which pins the same commit. Every packaging lane builds with the option on.

**Nothing has to be placed by hand.** Fonts, emoji stickers, and speech models are addons (see below), so a clone builds and runs with no bundled assets.

## Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j$(nproc)
```

Optional OpenCV background removal:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DWITH_BGREMOVAL=ON
cmake --build build -j$(nproc)
```

## Dependencies with vcpkg

[`vcpkg.json`](../vcpkg.json) lists the libraries Drift can take from
[vcpkg](https://vcpkg.io): zstd, OpenSSL and SoundTouch on every platform, plus Skia on Windows
and macOS and zlib on Windows. Its `builtin-baseline` pins every version to one vcpkg commit. vcpkg
is the supported way to get these libraries on Windows. On Linux and macOS it is optional for a
local build, and the distro and Homebrew packages above work just as well. The Windows, macOS and
AppImage lanes use it; the Flatpak, Arch, Nix, Docker and Android builds don't.

vcpkg does not supply the rest:

- **Qt:** use the Qt online installer or aqtinstall.
- **FFmpeg:** use the pinned build that CI uses: `FFMPEG_TAG` in `.github/workflows/package.yml`,
  fetched with `third_party/fetch-pinned.sh --extract ffmpeg-builds-<platform>@<tag> <dir>`.
- **JUCE, libremidi and SDL3:** CMake fetches them itself, as archives pinned in
  `third_party/sources.lock` (see [Pinned downloads](#pinned-downloads)).

Set vcpkg up once. Use a full clone: a shallow one cannot read the baseline commit's versions.

```bash
git clone https://github.com/microsoft/vcpkg.git
./vcpkg/bootstrap-vcpkg.sh -disableMetrics   # .\vcpkg\bootstrap-vcpkg.bat on Windows
export VCPKG_ROOT="$PWD/vcpkg"               # $env:VCPKG_ROOT = "$PWD\vcpkg" in PowerShell
```

Then configure with a vcpkg preset. Both presets build into `build-vcpkg/`. Linux and macOS:

```bash
cmake --preset vcpkg -DCMAKE_PREFIX_PATH="$HOME/Qt/6.11.1/gcc_64"
cmake --build --preset vcpkg
```

Windows, from an *x64 Native Tools Command Prompt for VS 2022* (the preset uses Ninja, which needs
the MSVC environment):

```powershell
cmake --preset vcpkg-windows -DCMAKE_PREFIX_PATH="C:\Qt\6.11.1\msvc2022_64;C:\deps\ffmpeg"
cmake --build --preset vcpkg-windows
```

The first configure builds the packages into `build-vcpkg/vcpkg_installed/`. Skia takes 20–40
minutes; later configures restore everything from vcpkg's binary cache. On Windows the preset uses
the `x64-windows-drift` triplet from `cmake/vcpkg-triplets/`. It builds static libraries on the
dynamic CRT, because Skottie needs a static Skia. The exceptions are zstd, OpenSSL and SoundTouch,
which stay DLLs, and the vcpkg toolchain copies them next to `drift.exe`. macOS CI uses the
`arm64-osx-drift` and `x64-osx-drift` triplets: static libraries built for macOS 12.0, Drift's
`CMAKE_OSX_DEPLOYMENT_TARGET`, so nothing is added to the app bundle. Homebrew still supplies Qt
and FFmpeg on Apple Silicon. The AppImage lane uses `x64-linux-drift`, which keeps OpenSSL and zstd
shared (the AppImage bundles them) and leaves Skia to `build-skia.sh`: a static FreeType, HarfBuzz
or fontconfig inside `drift` would interpose the system copies Qt links. The triplet file has the
details.

To update versions, move `builtin-baseline` to a newer vcpkg commit, which moves every package at
once. To move just one package, add an `overrides` entry for it. Windows and macOS CI check vcpkg
out at the baseline commit, and their binary cache keys hash the manifest, triplets and overlay
ports. The same goes for the AppImage lane.

`cmake/vcpkg-ports/skia/` overrides vcpkg's Skia port. It is a copy of the port at the baseline
commit, with one change: the `gl` feature is allowed on Windows arm64, which upstream excludes
without a stated reason. When you move the baseline, copy the new `ports/skia/` over it and make
that change again.

A new package in `vcpkg.json` still needs its non-vcpkg path to keep working (`find_package` or
pkg-config, the distro package lists above and `flake.nix`).

### Pinned downloads

Everything the build downloads is pinned to exact bytes, and a mismatch fails the build:

- **vcpkg:** each port's SHA512, fixed by `builtin-baseline`. vcpkg's own executable is checked
  by `bootstrap-vcpkg` against a hash in that same commit.
- **Flatpak:** the `sha256` of each archive source and the commit of each git source.
- **Everything else** (CMake's JUCE, libremidi, SDL3 and ONNX Runtime headers; the Skia tarball
  and `gn`; the FFmpeg, x264, dav1d, vid.stab, zstd, OpenSSL and SoundTouch sources the Android,
  wasm and macOS FFmpeg scripts build; the prebuilt FFmpeg CI links; linuxdeploy and the AppImage
  runtime; ccache and Mesa on Windows CI; the Arch Linux ARM rootfs; aqtinstall and each of its
  wheels for the Android lanes): `third_party/sources.lock`, one line per file with its
  exact size in bytes and its SHA-512. `third_party/fetch-pinned.sh` stops a download as soon as
  it outgrows the pinned size, then checks the size and the hash. CMake (`cmake/DriftPinned.cmake`)
  checks both after the download, except for FetchContent, which can only check the hash.

CI's third-party GitHub Actions are pinned to a commit SHA, with the release it came from in a
comment. Not pinned by Drift: Qt (aqtinstall checks it against Qt's own hashes), the Android SDK
and NDK, Homebrew, apt, pacman and Docker base images.

To bump a file in `sources.lock`, print its new line with
`python3 scripts/ci/mirror-sources.py pin <name@version> <url>...`, replace the old one, and run
the deps mirror workflow (below) before merging.

### Dependency mirror

Drift keeps a copy of every source archive and tool that vcpkg downloads, of every file in
`third_party/sources.lock` and of the Flatpak manifests' archive sources at
`https://deps.cutwire.org/`, so a build does not depend on the original hosts staying up or
unchanged. Each file is stored under its SHA512, and anyone can read it. The vcpkg CI lanes
download only from it, `fetch-pinned.sh` and CMake try it before the upstream URLs, and you can
use it for vcpkg too:

```bash
export X_VCPKG_ASSET_SOURCES="x-azurl,https://deps.cutwire.org/"
# add ";x-block-origin" to fail instead of falling back to the original URLs
```

Each Flatpak archive source's `url` is `https://deps.cutwire.org/<sha512>`, with the upstream URLs
in `mirror-urls` for flatpak-builder to fall back to. The Lint job
runs `scripts/ci/mirror-sources.py check`, which fails if a Flatpak source has no mirror URL or
the mirror lacks any pinned file.

After a `builtin-baseline` bump, a new pin in `sources.lock` or a source bump in the Flatpak
manifests, a maintainer reviews the new versions and then runs the **deps mirror** workflow
(`.github/workflows/deps-mirror.yml`) before merging. It builds the vcpkg manifest from source on
each CI platform, downloads and verifies the pinned and Flatpak files, and uploads everything. Some downloads skip the mirror: ports that fetch with git
(`vcpkg_from_git`, such as Skia's googlesource dependencies) and the Flatpak manifests' git sources
(gn, and Drift itself on Flathub), which are still pinned to a commit, and the `vcpkg` executable
that `bootstrap-vcpkg` fetches.

## Nix

`flake.nix` builds Drift and Skia the way the packaging lanes do:

```bash
nix build          # ./result/bin/drift
```

The dev shell has the toolchain plus the directories CMake would otherwise download: JUCE, libremidi,
the ONNX Runtime headers and the Skia build. The normal `cmake` workflow works unchanged:

```bash
nix develop
cmake -B build-dev -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DDRIFT_JUCE_DIR="$DRIFT_JUCE_DIR" -DDRIFT_FETCH_JUCE=OFF \
  -DDRIFT_LIBREMIDI_DIR="$DRIFT_LIBREMIDI_DIR" -DDRIFT_FETCH_LIBREMIDI=OFF -DDRIFT_FETCH_SDL=OFF \
  -DDRIFT_SKIA_DIR="$DRIFT_SKIA_DIR" \
  -DONNXRUNTIME_ROOT="$ONNXRUNTIME_ROOT" -DDRIFT_FETCH_ONNXRUNTIME=OFF \
  -DDRIFT_BUNDLE_ONNXRUNTIME=OFF
ninja -C build-dev drift
```

`nix build .#drift` is the packaged variant: Release, only the core effect set (the Addon Manager
supplies the rest) and no in-app update feed, since Nix owns the install.

## Run

```bash
./build/drift
```

## Test

```bash
cd build
ctest --output-on-failure
```

Test targets: `Core`, `EditorState`, `Playback`, `Engine`, `MediaProbe`, `AddonPackage`, `Translations`.

On a headless machine — CI, a container, a build server with no GPU — run it under Xvfb instead:

```bash
QT_QPA_PLATFORM=xcb xvfb-run -a -s "-screen 0 1280x1024x24" ctest --output-on-failure
```

`QT_QPA_PLATFORM=offscreen` will not work: that plugin cannot create an OpenGL context without a
`/dev/dri` device, and the compositor tests then compare against a null frame. Software rendering
is not the issue — llvmpipe passes the whole suite once there is an X server.

`AddonPackage` verifies against a signed fixture in `tests/data/`, so that file has to be checked out with the repo.

## Translating

UI strings use Qt Linguist. QML already wraps copy in `qsTr()`; C++ uses `tr()` / `QCoreApplication::translate()`. Pick a language in Settings, or leave it on System default to follow the OS locale.

Catalogs live in [`i18n/`](../i18n/):

- `i18n/drift.ts` — English source template, regenerated by `lupdate`
- `i18n/drift_<lang>.ts` — one file per language

After adding or changing user-visible strings:

```bash
cmake --build build --target update_translations
```

Commit the updated `.ts` files. `.qm` binaries are compiled into the app and are not committed.

MCP tool names, JSON schemas, agent errors, and copied `mcp.json` / agent-guide text stay English on purpose (`src/app/mcp/` is excluded from `lupdate`). The Settings “Agent access” labels are ordinary UI and are translated.

## macOS

Everything above applies, with Homebrew supplying the dependencies:

```bash
brew install cmake ninja qt ffmpeg zstd openssl@3 sound-touch

cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_PREFIX_PATH="$(brew --prefix qt);$(brew --prefix openssl@3);$(brew --prefix)"
cmake --build build -j$(sysctl -n hw.ncpu)
```

`openssl@3` needs naming explicitly because Homebrew keeps it keg-only, and `sysctl -n hw.ncpu` stands in for `nproc`. Qt from [qt.io](https://www.qt.io/download-open-source) works too — point `CMAKE_PREFIX_PATH` at `.../6.x.x/macos` instead.

The build produces an application bundle rather than a bare executable, so run it with:

```bash
open build/Drift.app          # or: ./build/Drift.app/Contents/MacOS/Drift to see stderr
```

The bundle is not cosmetic: macOS treats a loose binary as a background process, with no Dock tile, no menu bar and no way to raise the window, and only `Info.plist` can set `NSHighResolutionCapable`, without which the UI and the preview render at 1x on Retina displays.

Effects, transitions, templates and audio effects are staged into `Drift.app/Contents/Resources`, which `GpuPackageParse::defaultSearchPaths` adds as a search root next to the directory holding the executable. The `DRIFT_*_DIR` overrides behave as they do elsewhere.

### Disk image

```bash
third_party/build-qt-ffmpeg-plugin.sh   # once per Homebrew Qt/FFmpeg upgrade
scripts/package-macos.sh
```

Homebrew builds Qt Multimedia without its FFmpeg backend on macOS, which leaves the media preview unable to play AVI, MKV, WebM and anything else AVFoundation does not open. The first script builds that plugin against Homebrew's Qt and FFmpeg and installs it next to Qt's other multimedia plugins; packaging refuses to continue without it. Qt from qt.io already ships it.

Builds Release, runs `macdeployqt` to copy Qt, FFmpeg, OpenSSL, zstd and SoundTouch into `Contents/Frameworks`, drops the build machine's `LC_RPATH` entries, signs, and writes `dist/Drift-<version>-<arch>.dmg`. The rpath step matters: dyld searches the executable's rpaths before the `@loader_path` entries in the nested frameworks, so a bundle still listing `/opt/homebrew/opt/qt6/lib` loads the host's Qt on any Mac that has one.

Signing is ad-hoc by default — enough to launch locally, since Apple Silicon will not run unsigned binaries, but it still shows the unidentified-developer prompt elsewhere. Without notarisation, opening it needs right-click → Open, or `xattr -dr com.apple.quarantine /Applications/Drift.app`.

For a distributable build, sign with a Developer ID and notarise:

```bash
# either an App Store Connect API key…
export NOTARY_KEY=AuthKey_XXXXXXXXXX.p8 NOTARY_KEY_ID=XXXXXXXXXX NOTARY_ISSUER_ID=<uuid>
# …or an Apple ID with an app-specific password, which needs no API access
export NOTARY_APPLE_ID=you@example.com NOTARY_PASSWORD=abcd-efgh-ijkl-mnop NOTARY_TEAM_ID=TEAMID

scripts/package-macos.sh --identity "Developer ID Application: … (TEAMID)" --notarize
```

That signs under the hardened runtime with `resources/macos/Drift.entitlements`, then notarises and staples the app and the image. Both entitlements are load-bearing: the hardened runtime otherwise blocks QtQml's JIT, and library validation stops Drift from `dlopen`ing the ONNX Runtime an Acceleration addon installs, which silently removes auto-subtitles, segmentation and face tracking.

### Release secrets

The release workflow signs and notarises when these repository secrets exist, and falls back to an ad-hoc image when they do not — a fork builds unchanged.

| Secret | What it is |
|---|---|
| `MACOS_CERTIFICATE` | Developer ID Application certificate and key, exported as `.p12`, base64-encoded |
| `MACOS_CERTIFICATE_PWD` | Password set when exporting that `.p12` |
| `MACOS_SIGN_IDENTITY` | Identity name, e.g. `Developer ID Application: Your Name (TEAMID)` |

Then, for notarisation, **either** an App Store Connect API key:

| Secret | What it is |
|---|---|
| `MACOS_NOTARY_KEY` | App Store Connect API key `.p8`, base64-encoded |
| `MACOS_NOTARY_KEY_ID` | That key's ID |
| `MACOS_NOTARY_ISSUER_ID` | Issuer UUID from App Store Connect |

**or** an Apple ID, which needs no App Store Connect API access:

| Secret | What it is |
|---|---|
| `MACOS_NOTARY_APPLE_ID` | Apple ID email of the developer account |
| `MACOS_NOTARY_PASSWORD` | App-specific password from [appleid.apple.com](https://appleid.apple.com) |
| `MACOS_NOTARY_TEAM_ID` | Team ID, the parenthesised part of the signing identity |

Encode the two files with `base64 -i cert.p12 | pbcopy`. Setting only the certificate secrets signs without notarising. All of them require a paid Apple Developer account.

Homebrew ships single-architecture bottles and no longer bottles anything for Intel, so a Homebrew image is Apple Silicon only. Its deployment floor also follows Homebrew's rather than the macOS 12 a source build targets — build against Qt from qt.io to reach 12. That is how CI builds the Intel image: `OUT_DIR=.deps/ffmpeg third_party/build-ffmpeg-macos.sh` builds the pinned shared FFmpeg, and the package step takes `--qt-prefix ~/Qt/6.11.1/macos --ffmpeg-dir .deps/ffmpeg`.

## Addons

Fonts, emoji stickers, and speech models download at runtime rather than shipping in the binary. That keeps the install small and lets you take only what you need. Open the Addon Manager from the header (layers icon), or follow the install prompt in the font picker, stickers tab, or auto-subtitle panel.

Packages are `.driftpkg` archives — zstd-compressed, Ed25519-signed, and verified before install — under `<AppDataLocation>/addons/`. Format, registry, and installer live in `src/engine/addons/AddonPackage.*`, `src/engine/addons/AddonRegistry.*`, and `src/app/online/addons/AddonManager.*`.

**Effects and transitions are bundled *and* addons.** They ship next to the binary so the editor works out of the box; `effects.core` / `transitions.core` addons can ship shader fixes without an app release. Content resolves highest-priority-first:

```
1. $DRIFT_*_DIR          developer override
2. installed addon       downloaded updates
3. <appDir>/<kind>       bundled with the build
4. <AppDataLocation>     hand-placed
```

Catalogs resolve duplicate ids first-root-wins, so an installed `builtin.effects.gaussian_blur` supersedes the bundled one. An addon cannot *remove* a bundled package — the bundled copy reappears when the addon no longer defines that id.

Opening a project that uses an effect or transition with no catalog entry reports it rather than silently dropping it from the render.

To work against local content instead of downloading:

```bash
DRIFT_EFFECTS_DIR=/path/to/effects \
DRIFT_TRANSITIONS_DIR=/path/to/transitions \
DRIFT_FONTS_DIR=/path/to/fonts \
DRIFT_STICKERS_DIR=/path/to/stickers \
DRIFT_WHISPER_MODEL_DIR=/path/to/whisper-small \
  ./build/drift
```

Building and publishing addons lives in a separate repository, along with the Cloudflare Worker that serves them.

### Pointing at a different service

The endpoint and client token are defined in `CMakeLists.txt` and injected as compile definitions — `src/app/online/addons/AddonEndpoint.h` only reads them.

```bash
cmake -B build -DDRIFT_ADDON_INDEX_URL=https://addons.example.com/v1/index \
               -DDRIFT_ADDON_CLIENT_TOKEN=your-token

cmake -B build -DDRIFT_ADDON_INDEX_URL=      # build with no addon service at all
```

With the service disabled the manager lists and installs nothing; already-installed, side-loaded, and `DRIFT_*_DIR` content still work.

The token is not a secret — it ships in every binary. It exists so the bucket cannot be crawled or hotlinked.

These are CMake *cache* variables: changing the default in `CMakeLists.txt` does not affect an existing build directory, so pass `-D...` again or reconfigure from scratch.

### Marketplace

Stock media (photos, video, audio) is fetched from `https://cutwire.studio/api/v1`. Drift has no per-store adapters; types and providers come from the catalog. Client notes: [docs/marketplace/README.md](marketplace/README.md).

```bash
cmake -B build -DDRIFT_MARKET_API_URL=https://market.example.com/api/v1 \
               -DDRIFT_MARKET_CLIENT_KEY=your-hmac-key

cmake -B build -DDRIFT_MARKET_API_URL=      # build with no marketplace
```

The HMAC key is also not a user secret. It signs requests and derives a stable client id so wiping app data does not mint a new download quota. See the marketplace doc for the canonical string.

## Agent access (MCP)

Optional, **off at every launch by default**. Settings → Agent access starts a localhost MCP server so Cursor or Claude Code can edit the open project (import media, place/trim clips, capture a still of the composition). A "Start agent on startup" switch, shown once access is on, opts into starting it automatically instead — turning access off elsewhere resets that switch, so it never survives past an explicit disable.

This is local process control of the editor, not a sandbox. Any process on the machine with the session token can use it. Bind is `127.0.0.1` only; the token rotates each time you enable it.

**Cursor / Claude Code (this session):** copy the snippet from Settings after enabling. The token changes every time.

**One-time stdio setup** (no token in `mcp.json`):

```json
{
  "mcpServers": {
    "drift": {
      "command": "/path/to/drift",
      "args": ["--mcp-stdio"]
    }
  }
}
```

`drift --mcp-stdio` attaches to a running editor, speaking newline-delimited JSON-RPC as the MCP stdio transport specifies. If Agent access is off it says so on stderr and answers each call with a JSON-RPC error rather than quitting, so switching Agent access on is enough to bring it to life.

`drift --headless` instead runs the editor with no window and serves MCP itself — no editor, no token, no display needed for project edits. Rendering and export still want an OpenGL 3.3 context; on Linux headless mode makes one straight from EGL, so no xvfb is needed (`--gpu` picks the device). See [MCP.md](MCP.md#headless) for the transports and flags.

[DOCKER.md](DOCKER.md) covers the headless Docker image and building it from the Arch package.

Agents should call `catalog`, then `toolbox`, then `apply` with a list of ops. `inspect({clips:true})` returns clip ids. `capture` returns a JPEG of the composition. See [MCP.md](MCP.md) for the full agent guide. The `project` toolbox encodes the timeline (`export_video({path})`).

**Flatpak:** importing host files may fail unless you grant filesystem access:

```bash
flatpak override --filesystem=home org.cutwire.Drift
```

Native and AppImage builds can import any path the process can read.

## CLI tools

Built under `build/tools/`:

```bash
# Probe a media file
./build/tools/probe /path/to/video.mp4

# Render one composited frame from a saved project
./build/tools/renderframe project.dcut.json 1000000 out.png
```

Arguments for `renderframe`: `<project.json> <time_us> <output.png>`.

## Project layout

```
src/
  core/           Domain model (Project, Track, Clip, Keyframe, Effect) — no GUI
  engine/         FFmpeg: ClipReader, FrameCompositor, AudioMixer, EffectProcessor, Exporter
  models/         QML-facing models: AppController, AssetLibrary, TimelineModel, ClipListModel
  mcp/            Opt-in localhost MCP server (agent access)
  playback/       PlaybackEngine, PlaybackClock, CompositorService
  preview/        PreviewItem (QQuickItem → QSGTexture)
  qml/            UI panels and components
tests/            Unit tests (ctest) + tests/data (signed addon fixture)
tools/            Headless probe + renderframe
flatpak/          Flatpak / Flathub packaging
packaging/arch/   PKGBUILD for the Arch package
installer/windows/Inno Setup script for the Windows installer
scripts/          Release-notes extraction and asset sync helpers
cmake/            FindFFmpeg.cmake
```

## Releasing

Pushing a `vX.Y.Z` tag runs [`.github/workflows/release.yml`](../.github/workflows/release.yml), which
builds the AppImage, Windows installer, Arch package, and Flatpak bundle, then publishes them as a
GitHub release. Before tagging:

1. Bump `project(Drift VERSION ...)` in `CMakeLists.txt` and `pkgver` in `packaging/arch/PKGBUILD`
   — the workflow refuses to publish if either disagrees with the tag.
2. Add a `<release version="X.Y.Z">` entry to `flatpak/org.cutwire.Drift.metainfo.xml`. Its notes
   become the GitHub release body via `scripts/extract_release_notes.py`, so the software centre
   and the release page can never say different things.
3. Run the **Build** workflow manually (`workflow_dispatch`) to prove each platform green — a tag
   is public the moment the release job finishes.

Flathub is submitted separately from `flatpak/org.cutwire.Drift.flathub.yml`; pin its `commit:` to
the tagged commit first.

**After tagging, bump `main` to the next version** (`CMakeLists.txt` and `packaging/arch/PKGBUILD`
again). Nightly builds label themselves `<project version>-nightly.<stamp>`, so leaving `main` on
the version that just shipped would name them after a release that is already out.

### Nightly builds

[`.github/workflows/nightly.yml`](../.github/workflows/nightly.yml) runs at 18:30 UTC (midnight in UTC+05:30), skips
itself when `main` has not moved since the last one, and rewrites a single pre-release tagged
`nightly` — assets, notes and tag — rather than adding a release per build. Being a pre-release
keeps it off `releases/latest` and out of the in-app update check. It can also be dispatched
manually, one platform at a time.

Everything channel-specific comes from two CMake variables, `DRIFT_CHANNEL` (`stable` or
`nightly`) and `DRIFT_BUILD_ID`:

| | stable | nightly |
|---|---|---|
| Version reported by the app | `0.7.0` | `0.7.0-nightly.20260922.ac5601e` |
| Linux / Flatpak app id | `org.cutwire.Drift` | `org.cutwire.Drift.Nightly` |
| macOS bundle | `Drift.app`, `org.cutwire.Drift` | `Drift Nightly.app`, `org.cutwire.Drift.Nightly` |
| Windows | AppId `{1FC80696-…}`, `%ProgramFiles%\Drift` | AppId `{1699D9B5-…}`, `…\Drift Nightly` |
| Android | `org.cutwire.drift` | `org.cutwire.drift.nightly` |
| Arch | `drift` | `drift-nightly` (`conflicts=('drift')`) |
| In-app update check | on | compiled out |

So a nightly installs beside a stable copy everywhere except Arch, where both packages own
`/usr/bin/drift`. All channels deliberately share `~/.config/CutWire Drift` (and `%APPDATA%\Drift`),
so a nightly opens your real projects and reuses addons you have already downloaded.

The Arch PKGBUILD and the Flatpak manifest for the nightly channel are *derived* from the stable
ones at build time by `scripts/make-nightly-pkgbuild.sh` and
`scripts/make-nightly-flatpak-manifest.py`, so a new dependency or cmake flag only has to be added
in one place. Both are runnable locally:

```bash
scripts/make-nightly-pkgbuild.sh 20260922.ac5601e "$(git rev-parse HEAD)"
scripts/make-nightly-flatpak-manifest.py 20260922.ac5601e
```

To build the nightly channel by hand, add the two flags to any configure line:

```bash
cmake -B build -DDRIFT_CHANNEL=nightly -DDRIFT_BUILD_ID=20260922.ac5601e
```

### CMake targets

| Target | Role |
|---|---|
| `driftcore` | Core domain + JSON persistence |
| `driftengine` | FFmpeg decode, compositing, effects, export |
| `drift` | Qt Quick application |

## Architecture (summary)

**Unified frame server** — Preview and export share `FrameCompositor`:

> “Give me the composited RGBA frame + mixed audio at timeline time T (µs).”

**Time model** — Core timeline positions are `int64_t` microseconds (`drift::TimeUs`). QML uses seconds at the boundary via `AppController`.

**Threading**

| Thread | Responsibility |
|---|---|
| Main (GUI) | QML, models, undo stack, playhead UI |
| Decode workers | `ClipReaderPool` — one thread per active media path |
| Compositor | `CompositorService` — frames off the GUI thread |
| Audio (pull) | `QAudioSink` → `PlaybackClock` (audio-master) |

**Data flow (video)**

```
Media file → ClipReader → EffectProcessor
          → FrameCompositor (transforms, blending, text, masks)
          → PreviewItem (QSGTexture)  |  Exporter
```

**Data flow (audio)**

```
Media file → ClipReader → AudioMixer (volume, fades, audio effects)
          → QAudioSink  |  Exporter
```

## QML entry points

Singletons registered in `app/main.cpp`:

- `EditorState` / `AppController` — timeline controller
- `AssetLibrary` — media bin
