#!/usr/bin/env bash
# Builds the shared FFmpeg the Intel macOS package links against official Qt, with the same
# layout as the FFmpeg-Builds gpl-shared archives the Linux and Windows jobs download
# ({bin,include,lib} under one prefix), so the rest of the macOS job treats it the same way.
#
# Why a source build: Homebrew no longer bottles anything for Intel macOS, and FFmpeg-Builds has
# no macos64 target. The tag is the FFMPEG_TAG the other desktop packages use.
#
# x264, dav1d and vid.stab are linked statically into the FFmpeg dylibs, so the bundle gains no
# extra libraries. They are the same set as the Android build: x264 for the exporter's default
# H.264 preset, dav1d for software AV1 decode (FFmpeg's native av1 decoder is a hwaccel shell)
# and vid.stab for clip stabilization. VideoToolbox gives the H.264/HEVC hardware encoders.
# libavdevice carries only the avfoundation input device, which webcam recording reads from, and
# lavfi, which the tests synthesize their clips with.
# The exporter probes the other encoders it knows by name, so those are left out of its list.
#
# Usage: third_party/build-ffmpeg-macos.sh
#
# Environment:
#   FFMPEG_TAG  FFmpeg tag to build (default n9.1, the FFMPEG_TAG pin in package.yml)
#   OUT_DIR     install prefix (default third_party/prebuilt/ffmpeg/macos-<arch>)
#   JOBS        make parallelism (default: hw.ncpu)
#
# Needs nasm, meson, ninja, cmake and pkg-config on PATH.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
FFMPEG_TAG="${FFMPEG_TAG:-n9.1}"
OUT="${OUT_DIR:-$HERE/prebuilt/ffmpeg/macos-$(uname -m)}"
JOBS="${JOBS:-$(sysctl -n hw.ncpu)}"

# x264 tags no releases; this is the head of its "stable" branch, pinned in sources.lock.
X264_COMMIT="b35605ace3ddf7c1a5d67a2eb553f034aef41d55"
DAV1D_TAG="1.5.4"
VIDSTAB_TAG="v1.1.1"

# Matches CMAKE_OSX_DEPLOYMENT_TARGET in the root CMakeLists. Without it every object is built for
# the runner's macOS, and the dylibs refuse to load on the older releases Drift still supports.
export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-12.0}"

for tool in nasm meson ninja cmake pkg-config; do
  command -v "$tool" >/dev/null || { echo "$tool is required" >&2; exit 1; }
done

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
SRC="$WORK/src"
# The static dependencies install here, not into OUT, so OUT holds only what ships.
DEPS="$WORK/deps"
mkdir -p "$SRC" "$DEPS"

unpack() { # unpack <name@version> <dir>: a source pinned in sources.lock
  "$HERE/fetch-pinned.sh" --extract "$1" "$SRC/$2"
}

# --- x264 --------------------------------------------------------------------
unpack "x264@$X264_COMMIT" x264
( cd "$SRC/x264"
  ./configure --prefix="$DEPS" --enable-static --enable-pic --disable-cli --disable-opencl
  make -j"$JOBS" && make install )

# --- dav1d -------------------------------------------------------------------
unpack "dav1d@$DAV1D_TAG" dav1d
meson setup "$SRC/dav1d/build" "$SRC/dav1d" \
  --prefix="$DEPS" --libdir=lib --buildtype=release --default-library=static \
  -Denable_tools=false -Denable_tests=false
ninja -C "$SRC/dav1d/build" install

# --- vid.stab ----------------------------------------------------------------
# OpenMP off: Apple clang has no libomp, and the filter runs on a worker thread anyway.
# CMAKE_POLICY_VERSION_MINIMUM because its CMakeLists still asks for 2.8, which CMake 4 rejects.
unpack "vid.stab@$VIDSTAB_TAG" vid.stab
cmake -S "$SRC/vid.stab" -B "$SRC/vid.stab/build" -G Ninja \
  -DCMAKE_INSTALL_PREFIX="$DEPS" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DBUILD_SHARED_LIBS=OFF -DUSE_OMP=OFF
cmake --build "$SRC/vid.stab/build" --target install

# --- FFmpeg ------------------------------------------------------------------
# --install-name-dir=@rpath gives the dylibs the install names official Qt's FFmpeg copies have
# (@rpath/libavcodec.63.dylib), which is what lets package-macos.sh swap them in place. The rpath
# on the programs is for bin/ffmpeg, which the tests run straight out of OUT.
# --pkg-config-flags=--static pulls in the static dependencies' private libraries (libc++ for
# vid.stab, pthread for dav1d) when they are linked into the dylibs.
# lzma off: configure would pick up Homebrew's xz, which the app bundle does not carry.
unpack "ffmpeg@$FFMPEG_TAG" ffmpeg
rm -rf "$OUT"
( cd "$SRC/ffmpeg"
  PKG_CONFIG_LIBDIR="$DEPS/lib/pkgconfig" ./configure \
    --prefix="$OUT" \
    --install-name-dir='@rpath' \
    --extra-ldexeflags='-Wl,-rpath,@executable_path/../lib' \
    --pkg-config-flags=--static \
    --enable-shared --disable-static \
    --enable-gpl --enable-version3 --enable-libx264 --enable-libdav1d --enable-libvidstab \
    --enable-videotoolbox --enable-audiotoolbox \
    --extra-cflags="-I$DEPS/include" --extra-ldflags="-L$DEPS/lib" \
    --disable-doc --disable-ffplay \
    --disable-indevs --disable-outdevs --enable-indev=avfoundation --enable-indev=lavfi \
    --disable-sdl2 --disable-xlib --disable-libxcb --disable-lzma \
    --enable-avfilter --enable-swscale --enable-swresample
  make -j"$JOBS" && make install )

"$OUT/bin/ffmpeg" -hide_banner -version | head -n 1
