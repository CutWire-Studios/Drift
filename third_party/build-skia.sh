#!/usr/bin/env bash
# Builds Skia (Ganesh/GL + SkParagraph + Skottie + SVG) as static archives for one target and
# installs them into third_party/prebuilt/skia/<target>/{lib,include,SkiaConfig.cmake}, which is
# where cmake/FindSkia.cmake looks when DRIFT_WITH_SKIA is on.
#
# Why from source everywhere: Skia has no ABI stability and no official CMake build, Flatpak builds
# with no network, Android needs the same NDK Qt was built with, and the prebuilts that exist
# (vcpkg, JetBrains skia-pack) pick their own module set, ICU flavour and CRT. One pinned commit and
# one GN argument list here means every platform renders identically. Windows is the exception:
# its CI lane already runs vcpkg, whose `skia` port pins this same commit, so it installs
# skia[...]:x64-windows-static-md and FindSkia picks that up instead.
#
# SkiaConfig.cmake is generated from `gn desc` rather than written by hand because consumers must
# compile with exactly the defines Skia was built with (SK_R32_SHIFT decides SkColor byte order,
# SK_GANESH/SK_GL gate the GPU headers) — hand-maintaining that list is how ABI mismatches happen.
#
# Usage: third_party/build-skia.sh [target]
#   target  linux-x64 (default) | linux-arm64 | mac-arm64 | mac-x64
#           | android-arm64-v8a | android-armeabi-v7a | android-x86_64 | wasm
#           Android targets need ANDROID_NDK_ROOT, as build-android.sh does.
#           wasm needs emcc on PATH (source emsdk_env.sh first).
#
# Environment:
#   CC / CXX          host compiler for the linux/mac targets (default clang / clang++)
#   JOBS              ninja parallelism (default 3 — unbounded OOMs a 15 GB machine)
#   SKIA_SRC_DIR      an already-extracted Skia tree at the pinned commit; skips the download
#                     (Flatpak and PKGBUILD hand the tarball over as a declared source)
#   SKIA_OUT_DIR      install prefix (default third_party/prebuilt/skia/<target>, or
#                     <target>-asan with SKIA_ASAN=1)
#   SKIA_SYSTEM_ICU   linux only, default 1. 0 compiles Skia's own ICU with embedded data, for
#                     the AppImage: bundling the distro's libicudata costs ~30 MB, Skia's ~10 MB.
#   SKIA_ASAN         linux/mac only, default 0. 1 compiles Skia with -fsanitize=address for the
#                     asan-ubsan preset. SkTArray grows a member under ASan (SK_SANITIZE_ADDRESS
#                     comes from __has_feature, no opt-out), so an ASan Drift against a plain Skia
#                     disagrees on class sizes and reports false overflows and new/delete
#                     mismatches. Skia's own `sanitize` GN arg is not used: on Linux it forces
#                     libc++, which cannot link with Qt's libstdc++.
#   WASM_EH_FLAGS     wasm only, default -fexceptions. Must match how the installed Qt for
#                     wasm was built (-fwasm-exceptions for a Qt built with them).
set -euo pipefail

TARGET="${1:-linux-x64}"

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC="$HERE/src"
SKIA_ASAN="${SKIA_ASAN:-0}"
VARIANT="$TARGET"
[ "$SKIA_ASAN" = "1" ] && VARIANT="$TARGET-asan"
OUT="${SKIA_OUT_DIR:-$HERE/prebuilt/skia/$VARIANT}"

# Milestone 148 — the same commit vcpkg's `skia` port pins, so a vcpkg build stays a drop-in
# alternative on Windows. Bump one milestone at a time; headers move between them.
SKIA_MILESTONE="m148"
# The tarball's size and SHA-512 are pinned in sources.lock as skia@<commit>.
SKIA_COMMIT="e7c90ecca9444fe09598f1630ab7cee2c0ee027a"

# Modules Drift links. Order is dependency order (dependents first) because static archives are
# resolved left to right; FindSkia writes them into the imported target in this order.
SKIA_TARGETS=(
  //modules/skottie:skottie
  //modules/sksg:sksg
  //modules/skresources:skresources
  //modules/jsonreader:jsonreader
  //modules/svg:svg
  //modules/skparagraph:skparagraph
  //modules/skshaper:skshaper
  //modules/skunicode:skunicode_icu
  //modules/skunicode:skunicode_core
  //:skia
)

mkdir -p "$SRC" "$OUT"
JOBS="${JOBS:-3}"

# --- source ------------------------------------------------------------------
if [ -n "${SKIA_SRC_DIR:-}" ]; then
  SKIA_SRC="$SKIA_SRC_DIR"
  [ -f "$SKIA_SRC/BUILD.gn" ] || { echo "SKIA_SRC_DIR=$SKIA_SRC has no BUILD.gn" >&2; exit 1; }
else
  SKIA_SRC="$SRC/skia-$SKIA_COMMIT"
  if [ ! -f "$SKIA_SRC/BUILD.gn" ]; then
    TARBALL="$SRC/skia-$SKIA_COMMIT.tar.gz"
    "$HERE/fetch-pinned.sh" "skia@$SKIA_COMMIT" "$TARBALL"
    tar -xzf "$TARBALL" -C "$SRC"
  fi
fi

# gn is not packaged on every distro, so the exact build Skia's bin/fetch-gn names is used. Not
# through fetch-gn itself: it downloads by git revision from chrome-infra-packages and checks
# nothing, so the same build is pinned in sources.lock instead, under the revision fetch-gn reads
# (a Skia bump that moves it fails here until the new one is pinned). A system gn wins when
# present (Flatpak builds it as its own module).
if command -v gn >/dev/null 2>&1; then
  GN="$(command -v gn)"
else
  if [ ! -x "$SKIA_SRC/bin/gn" ]; then
    GN_REV="$(sed -n "s/^ *rev = '\([0-9a-f]*\)'$/\1/p" "$SKIA_SRC/bin/fetch-gn")"
    case "$(uname -s)" in Darwin) GN_OS=mac ;; *) GN_OS=linux ;; esac
    case "$(uname -m)" in x86_64|amd64) GN_CPU=amd64 ;; aarch64|arm64) GN_CPU=arm64 ;; *) GN_CPU="$(uname -m)" ;; esac
    "$HERE/fetch-pinned.sh" "gn-$GN_OS-$GN_CPU@$GN_REV" "$SKIA_SRC/bin/gn.zip"
    python3 -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extract("gn", sys.argv[2])' \
      "$SKIA_SRC/bin/gn.zip" "$SKIA_SRC/bin"
    chmod +x "$SKIA_SRC/bin/gn"
    rm "$SKIA_SRC/bin/gn.zip"
  fi
  GN="$SKIA_SRC/bin/gn"
fi

# tools/git-sync-deps has no filter and would clone every external (Dawn, Vulkan, ANGLE —
# several GB). Hand it a DEPS file trimmed to the libraries the target has to carry itself.
sync_externals() { # sync_externals <name>...
  ( cd "$SKIA_SRC" && KEEP="$*" python3 - <<'PY'
import os
scope = {}
scope["Var"] = lambda name: scope["vars"][name]
exec(open("DEPS").read(), scope)
keep = os.environ["KEEP"].split()
sub = {k: v for k, v in scope["deps"].items() if k.rsplit("/", 1)[-1] in keep}
open("DEPS.drift", "w").write("deps = " + repr(sub) + "\n")
PY
    GIT_SYNC_DEPS_PATH="$SKIA_SRC/DEPS.drift" GIT_SYNC_DEPS_SKIP_EMSDK=1 python3 tools/git-sync-deps )
}

# --- GN arguments --------------------------------------------------------------
# is_official_build turns off tools/tests and defaults every skia_use_system_* to true; the
# per-platform block below overrides those where the target has no system libraries.
COMMON_ARGS=(
  is_official_build=true
  is_component_build=false
  is_debug=false
  skia_use_gl=true
  skia_use_vulkan=false
  skia_use_metal=false
  skia_use_direct3d=false
  skia_use_dawn=false
  skia_enable_graphite=false
  skia_enable_ganesh=true
  skia_enable_skshaper=true
  skia_enable_skunicode=true
  skia_enable_skparagraph=true
  skia_enable_skottie=true
  skia_enable_svg=true
  skia_use_harfbuzz=true
  skia_use_icu=true
  skia_use_icu4x=false
  skia_use_libgrapheme=false
  skia_use_client_icu=false
  skia_use_freetype=true
  skia_use_expat=true
  skia_use_zlib=true
  # PNG decode only: CBDT emoji glyphs and Lottie/SVG embedded images are PNG. Nothing encodes.
  skia_use_libpng_decode=true
  skia_use_libpng_encode=false
  skia_use_libjpeg_turbo_decode=false
  skia_use_libjpeg_turbo_encode=false
  skia_use_libwebp_decode=false
  skia_use_libwebp_encode=false
  skia_use_wuffs=false
  skia_use_piex=false
  skia_use_dng_sdk=false
  skia_use_lua=false
  skia_enable_pdf=false
  skia_enable_tools=false
  skia_enable_gpu_debug_layers=false
  skia_enable_spirv_validation=false
  skia_enable_fontmgr_custom_empty=true
  skia_enable_fontmgr_custom_directory=true
  extra_cflags=[\"-fPIC\"]
  # Skia hardcodes -fno-rtti (gn/skia:no_rtti). With the Itanium ABI a class's typeinfo is emitted
  # once, beside its key function's vtable, so archives without RTTI cannot be subclassed from
  # RTTI-on code: the derived typeinfo references a base typeinfo that exists nowhere. Compiling
  # the subclassing files -fno-rtti too held until gcc's LTO devirtualisation re-emitted sksg
  # vtables in an RTTI context (Arch, -flto=auto). extra_flags is the last default config, so this
  # overrides the hardcoded flag. Costs ~1% of archive size; nothing in Drift uses it at runtime.
  extra_cflags_cc=[\"-frtti\"]
)

if [ "$SKIA_ASAN" = "1" ]; then
  case "$TARGET" in linux-*|mac-*) ;; *) echo "SKIA_ASAN=1 is for linux/mac targets only" >&2; exit 1 ;; esac
  COMMON_ARGS=("${COMMON_ARGS[@]/#extra_cflags=*/extra_cflags=[\"-fPIC\",\"-fsanitize=address\",\"-fno-omit-frame-pointer\"]}")
fi

HOST_CC="${CC:-clang}"
HOST_CXX="${CXX:-clang++}"

case "$TARGET" in
  linux-x64|linux-arm64)
    PLATFORM_ARGS=(
      cc=\"$HOST_CC\"
      cxx=\"$HOST_CXX\"
      target_cpu=\"${TARGET#linux-}\"
      skia_use_fontconfig=true
      skia_use_system_freetype2=true
      skia_use_system_harfbuzz=true
      skia_use_system_expat=true
      skia_use_system_libpng=true
      skia_use_system_zlib=true
    )
    if [ "${SKIA_SYSTEM_ICU:-1}" = "1" ]; then
      PLATFORM_ARGS+=(skia_use_system_icu=true)
    else
      PLATFORM_ARGS+=(skia_use_system_icu=false)
      sync_externals icu
    fi
    ;;
  mac-arm64|mac-x64)
    # Homebrew's harfbuzz/icu/freetype move underneath a pinned Skia; only zlib and expat come
    # from the macOS SDK, everything else is compiled in.
    PLATFORM_ARGS=(
      cc=\"$HOST_CC\"
      cxx=\"$HOST_CXX\"
      target_cpu=\"${TARGET#mac-}\"
      skia_use_fontconfig=false
      skia_use_system_freetype2=false
      skia_use_system_harfbuzz=false
      skia_use_system_icu=false
      skia_use_system_expat=true
      skia_use_system_libpng=false
      skia_use_system_zlib=true
    )
    sync_externals freetype harfbuzz icu libpng
    ;;
  android-*)
    : "${ANDROID_NDK_ROOT:?set ANDROID_NDK_ROOT to the NDK version Qt for Android was built against}"
    ABI="${TARGET#android-}"
    case "$ABI" in
      arm64-v8a)   GN_CPU=arm64 ;;
      armeabi-v7a) GN_CPU=arm ;;
      x86_64)      GN_CPU=x64 ;;
      *) echo "unsupported Android ABI: $ABI" >&2; exit 1 ;;
    esac
    # Same API floor as build-android.sh / minSdk. No system libraries on Android at all.
    PLATFORM_ARGS=(
      ndk=\"$ANDROID_NDK_ROOT\"
      ndk_api=28
      target_os=\"android\"
      target_cpu=\"$GN_CPU\"
      skia_use_fontconfig=false
      skia_use_system_freetype2=false
      skia_use_system_harfbuzz=false
      skia_use_system_icu=false
      skia_use_system_expat=false
      skia_use_system_libpng=false
      skia_use_system_zlib=false
    )
    sync_externals expat freetype harfbuzz icu libpng zlib
    ;;
  wasm)
    command -v emcc >/dev/null 2>&1 || { echo "emcc not found: activate emsdk (source emsdk_env.sh) first" >&2; exit 1; }
    # Modelled on Skia's CanvasKit build (modules/canvaskit/compile.sh). -pthread because Qt is the
    # multithreaded wasm build: objects without atomics/bulk-memory cannot link into a shared-memory
    # module. The exception flag must match Qt's, or throws cross the boundary as aborts.
    # extra_cflags replaces the common -fPIC. GL comes from -sUSE_WEBGL2 at app link time.
    PLATFORM_ARGS=(
      target_os=\"wasm\"
      target_cpu=\"wasm\"
      skia_gl_standard=\"webgl\"
      skia_use_webgl=true
      skia_use_fontconfig=false
      skia_enable_fontmgr_custom_directory=false
      skia_enable_fontmgr_custom_embedded=false
      skia_use_system_freetype2=false
      skia_use_system_harfbuzz=false
      skia_use_system_icu=false
      skia_use_system_expat=false
      skia_use_system_libpng=false
      skia_use_system_zlib=false
      extra_cflags=[\"-pthread\",\"-matomics\",\"-mbulk-memory\",\"-ffp-contract=off\",\"${WASM_EH_FLAGS:--fexceptions}\"]
    )
    sync_externals expat freetype harfbuzz icu libpng zlib
    # Skia's wasm toolchain takes emcc from externals/emsdk and runs bin/activate-emsdk there before
    # compiling. Pointing it at the caller's emsdk keeps one compiler for Skia and Qt; activation is
    # a no-op when that emsdk already has Skia's pinned version (4.0.7, the same as Qt 6.11) active.
    ln -sfn "${EMSDK:?source emsdk_env.sh first}" "$SKIA_SRC/third_party/externals/emsdk"
    # The non-CanvasKit wasm toolchain names its archives libfoo.wasm.a.
    LIB_EXT=.wasm.a
    ;;
  *) echo "unsupported target: $TARGET" >&2; exit 1 ;;
esac

BUILD="${SKIA_BUILD_DIR:-$SKIA_SRC/out/$VARIANT}"
# A platform value replaces the common one rather than following it, so each key is assigned once.
# A space-delimited list rather than an associative array: macOS still ships bash 3.2.
PLATFORM_KEYS=" "
for arg in "${PLATFORM_ARGS[@]}"; do PLATFORM_KEYS+="${arg%%=*} "; done
BASE_ARGS=()
for arg in "${COMMON_ARGS[@]}"; do
  case "$PLATFORM_KEYS" in *" ${arg%%=*} "*) ;; *) BASE_ARGS+=("$arg") ;; esac
done
GN_ARGS="${BASE_ARGS[*]} ${PLATFORM_ARGS[*]}"
echo "==> gn gen $BUILD"
( cd "$SKIA_SRC" && "$GN" gen "$BUILD" --args="$GN_ARGS" )

echo "==> ninja -j$JOBS"
ninja -C "$BUILD" -j"$JOBS" "${SKIA_TARGETS[@]#//}"

# --- install -----------------------------------------------------------------
rm -rf "$OUT/lib" "$OUT/include"
mkdir -p "$OUT/lib" "$OUT/include"

# Skia headers include each other by source-root-relative path ("include/core/SkCanvas.h",
# "modules/skottie/include/Skottie.h", "modules/skcms/skcms.h"), so the install keeps that tree
# with $OUT/include as the root. src/ stays private except for the few headers the public
# Skottie/skresources/skshaper headers reach into (SkResources.h includes src/core/SkTHash.h);
# without them nothing that includes Skottie.h compiles.
( cd "$SKIA_SRC" && find include modules -name '*.h' -print0 ) \
  | ( cd "$SKIA_SRC" && tar --null -cf - -T - ) | tar -xf - -C "$OUT/include"
for h in src/base/SkMathPriv.h src/base/SkTLazy.h src/base/SkUTF.h src/core/SkChecksum.h src/core/SkTHash.h; do
  mkdir -p "$OUT/include/$(dirname "$h")"
  cp "$SKIA_SRC/$h" "$OUT/include/$h"
done

LIBS=()
for t in "${SKIA_TARGETS[@]}"; do
  name="${t##*:}"
  [ -f "$BUILD/lib$name${LIB_EXT:-.a}" ] || { echo "missing $BUILD/lib$name${LIB_EXT:-.a}" >&2; exit 1; }
  cp "$BUILD/lib$name${LIB_EXT:-.a}" "$OUT/lib/"
  LIBS+=("lib$name${LIB_EXT:-.a}")
done
# Archives the targets above pull in transitively (skcms, bentleyottmann, bundled externals).
for a in "$BUILD"/*.a; do
  b="$(basename "$a")"
  case " ${LIBS[*]} " in *" $b "*) ;; *) cp "$a" "$OUT/lib/"; LIBS+=("$b") ;; esac
done

# Defines and system libraries as GN resolved them, unioned over every target. The
# *_IMPLEMENTATION defines must not leak: they flip SK_API to dllexport-style visibility. NDEBUG
# becomes SK_RELEASE: Skia derives SK_DEBUG from NDEBUG's absence, and a Debug build of Drift
# compiling the headers as SK_DEBUG against a release archive changes struct layouts.
DEFINES="$(cd "$SKIA_SRC" && for t in "${SKIA_TARGETS[@]}"; do "$GN" desc "$BUILD" "$t" defines; done \
           | grep -v '_IMPLEMENTATION' | sed 's/^NDEBUG$/SK_RELEASE/' | sort -u)"
# harfbuzz-subset is listed by Skia's system-harfbuzz target but only the PDF backend (off
# above) calls into it; Ubuntu 22.04's libharfbuzz-dev has no libharfbuzz-subset.so to link.
SYSLIBS="$(cd "$SKIA_SRC" && for t in "${SKIA_TARGETS[@]}"; do "$GN" desc "$BUILD" "$t" libs 2>/dev/null || true; done \
           | grep -vx 'harfbuzz-subset' | sort -u)"
# Apple frameworks arrive as "Foo.framework"; CMake wants "-framework Foo". gn prints an error
# line instead of a list on targets that have none, hence the filter on the suffix.
FRAMEWORKS="$(cd "$SKIA_SRC" && for t in "${SKIA_TARGETS[@]}"; do "$GN" desc "$BUILD" "$t" frameworks 2>/dev/null || true; done \
           | { grep '\.framework$' || true; } | sort -u | sed 's/\.framework$//; s/^/-framework /')"

{
  echo "# Generated by third_party/build-skia.sh for $TARGET — do not edit."
  echo "set(SKIA_MILESTONE \"$SKIA_MILESTONE\")"
  echo "set(SKIA_COMMIT \"$SKIA_COMMIT\")"
  echo "set(SKIA_TARGET \"$TARGET\")"
  [ "$SKIA_ASAN" = "1" ] && echo "set(SKIA_ASAN ON)" || echo "set(SKIA_ASAN OFF)"
  echo "set(SKIA_DEFINES"
  echo "$DEFINES" | sed 's/^/    "/; s/$/"/'
  echo ")"
  echo "set(SKIA_LIBRARIES"
  for l in "${LIBS[@]}"; do echo "    \"\${CMAKE_CURRENT_LIST_DIR}/lib/$l\""; done
  echo ")"
  echo "set(SKIA_SYSTEM_LIBRARIES"
  echo "$SYSLIBS" | sed '/^$/d; s/^/    "/; s/$/"/'
  echo "$FRAMEWORKS" | sed '/^$/d; s/^/    "/; s/$/"/'
  echo ")"
} > "$OUT/SkiaConfig.cmake"

echo "==> installed to $OUT"
du -sh "$OUT/lib" | cut -f1
