#!/usr/bin/env bash
# Build Drift.app and wrap it in a self-contained, signed .dmg.
#
#   scripts/package-macos.sh
#   scripts/package-macos.sh --identity "Developer ID Application: ..." --notarize
#   scripts/package-macos.sh --build-dir build-macos --skip-build
#   scripts/package-macos.sh --channel nightly --build-id 20260922.ac5601e
#   scripts/package-macos.sh --qt-prefix ~/Qt/6.11.1/macos --ffmpeg-dir .deps/ffmpeg
#
# --ffmpeg-dir is for an official Qt, whose multimedia backend makes macdeployqt deploy Qt's own
# FFmpeg dylibs: that directory's lib/ copies replace whatever FFmpeg the bundle got.
#
# --channel nightly builds "Drift Nightly.app" with its own bundle id, so it installs beside a
# stable copy. Signing is ad-hoc unless --identity is given. --notarize submits to Apple and
# staples the ticket, using either an App Store Connect API key (NOTARY_KEY holding the .p8 path,
# NOTARY_KEY_ID, NOTARY_ISSUER_ID) or an Apple ID (NOTARY_APPLE_ID, NOTARY_PASSWORD holding an
# app-specific password, NOTARY_TEAM_ID).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="$ROOT/build-macos"
DIST_DIR="$ROOT/dist"
IDENTITY=""
SKIP_BUILD=0
NOTARIZE=0
QT_PREFIX=""
CHANNEL="stable"
FFMPEG_DIR=""
BUILD_ID=""

while [[ $# -gt 0 ]]; do
  case "$1" in
    --identity)   IDENTITY="$2"; shift 2 ;;
    --build-dir)  BUILD_DIR="$ROOT/$2"; shift 2 ;;
    --qt-prefix)  QT_PREFIX="$2"; shift 2 ;;
    --ffmpeg-dir) FFMPEG_DIR="$2"; shift 2 ;;
    --channel)    CHANNEL="$2"; shift 2 ;;
    --build-id)   BUILD_ID="$2"; shift 2 ;;
    --skip-build) SKIP_BUILD=1; shift ;;
    --notarize)   NOTARIZE=1; shift ;;
    -h|--help)    sed -n '2,17p' "$0"; exit 0 ;;
    *) echo "unknown option: $1" >&2; exit 2 ;;
  esac
done

if [[ $NOTARIZE -eq 1 ]]; then
  # Apple only notarises Developer ID signatures, so this combination can never succeed and is
  # worth rejecting up front rather than after a build and an upload.
  if [[ -z "$IDENTITY" ]]; then
    echo "--notarize needs --identity: Apple will not notarise an ad-hoc signature." >&2
    exit 2
  fi
  # An API key is the tidier credential, but it needs App Store Connect API access granted on the
  # account; an Apple ID with an app-specific password does not, so both are accepted.
  if [[ -n "${NOTARY_KEY:-}" ]]; then
    REQUIRED=(NOTARY_KEY_ID NOTARY_ISSUER_ID)
  elif [[ -n "${NOTARY_APPLE_ID:-}" ]]; then
    REQUIRED=(NOTARY_PASSWORD NOTARY_TEAM_ID)
  else
    echo "--notarize needs NOTARY_KEY (API key) or NOTARY_APPLE_ID (Apple ID)." >&2
    exit 2
  fi
  for VAR in "${REQUIRED[@]}"; do
    if [[ -z "${!VAR:-}" ]]; then
      echo "--notarize needs $VAR in the environment." >&2
      exit 2
    fi
  done
fi

BREW_PREFIX="$(brew --prefix 2>/dev/null || echo /opt/homebrew)"
QT_PREFIX="${QT_PREFIX:-$BREW_PREFIX/opt/qt6}"
MACDEPLOYQT="$QT_PREFIX/bin/macdeployqt"

if [[ ! -x "$MACDEPLOYQT" ]]; then
  echo "macdeployqt not found at: $MACDEPLOYQT" >&2
  echo "Pass --qt-prefix with the path to your Qt installation." >&2
  exit 1
fi

VERSION="$(sed -n 's/^project(Drift VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
ARCH="$(uname -m)"

# The bundle name follows the channel because CMake's DRIFT_APP_NAME does: a nightly is
# "Drift Nightly.app" with bundle id org.cutwire.Drift.Nightly, which is what lets the two sit in
# /Applications together.
case "$CHANNEL" in
  stable)  APP_NAME="Drift" ;;
  nightly) APP_NAME="Drift Nightly"; VERSION="$VERSION-nightly.${BUILD_ID:-dev}" ;;
  *) echo "--channel must be stable or nightly, not: $CHANNEL" >&2; exit 2 ;;
esac

APP="$BUILD_DIR/$APP_NAME.app"
DMG="$DIST_DIR/Drift-$VERSION-$ARCH.dmg"

if [[ $SKIP_BUILD -eq 0 ]]; then
  # No inference runtime ships, as on Linux and Windows; the user installs an Acceleration addon.
  cmake -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$QT_PREFIX;$BREW_PREFIX/opt/openssl@3;$BREW_PREFIX" \
    -DDRIFT_BUNDLE_ONNXRUNTIME=OFF \
    -DDRIFT_BUNDLE_CORE_PACKAGES_ONLY=ON \
    -DDRIFT_CHANNEL="$CHANNEL" \
    -DDRIFT_BUILD_ID="$BUILD_ID"
  cmake --build "$BUILD_DIR" --target drift --parallel "$(sysctl -n hw.ncpu)"
fi

if [[ ! -d "$APP" ]]; then
  echo "No bundle at: $APP" >&2
  exit 1
fi

# -qmldir: the imported Qt Quick modules are separate plugins, found by scanning the sources.
"$MACDEPLOYQT" "$APP" -qmldir="$ROOT/src/qml" -no-codesign -verbose=1

# macdeployqt has no way to skip a plugin type, and it deploys Qt's multimedia backend because
# QtMultimedia is linked. Drift decodes with its own FFmpeg; QtMultimedia is only used for audio
# I/O, which lives in the framework, so the backend plugin is dead weight.
rm -rf "$APP/Contents/PlugIns/multimedia"

# macdeployqt leaves the build tree's rpaths in place, and dyld searches those before the
# @loader_path entries in the frameworks, so the host's Qt would win over the bundled one.
EXE="$APP/Contents/MacOS/$APP_NAME"
rpaths() { otool -l "$EXE" | awk '/LC_RPATH/{f=1} f&&/ path /{print $2; f=0}'; }

while IFS= read -r RPATH; do
  [[ "$RPATH" == "@executable_path/../Frameworks" ]] && continue
  install_name_tool -delete_rpath "$RPATH" "$EXE" 2>/dev/null || true
done < <(rpaths)

# LC_RPATH only: the dependencies are spelled the same way, so a plain grep always matches.
if ! rpaths | grep -qx "@executable_path/../Frameworks"; then
  install_name_tool -add_rpath "@executable_path/../Frameworks" "$EXE"
fi

# Only the soname files (libavcodec.63.dylib), which are what every load command names; -L because
# they are symlinks to the fully versioned file. Qt's copies go first: they came in for the backend
# plugin removed above and may be another FFmpeg release, which nothing in the bundle loads.
if [[ -n "$FFMPEG_DIR" ]]; then
  rm -f "$APP/Contents/Frameworks"/lib{avcodec,avdevice,avfilter,avformat,avutil,postproc,swresample,swscale}.*dylib
  while IFS= read -r -d '' LIB; do
    NAME="$(basename "$LIB")"
    [[ "$NAME" =~ ^lib[a-z]+\.[0-9]+\.dylib$ ]] || continue
    cp -fL "$LIB" "$APP/Contents/Frameworks/$NAME"
    chmod u+w "$APP/Contents/Frameworks/$NAME"
  done < <(find "$FFMPEG_DIR/lib" -maxdepth 1 -name "lib*.dylib" -print0)
fi

# macdeployqt copies every plugin in a category, including ones belonging to Qt modules Drift does
# not link — the virtual keyboard is one. Their frameworks are never deployed, so the plugin can
# only fail to load, and the "Cannot resolve rpath" errors macdeployqt printed above are it saying
# so. Drop them rather than sign and ship a binary that cannot resolve.
while IFS= read -r -d '' PLUGIN; do
  while IFS= read -r DEP; do
    [[ -e "$APP/Contents/Frameworks/$DEP" ]] && continue
    echo "Dropping ${PLUGIN#"$APP/Contents/"}: needs $DEP"
    rm -f "$PLUGIN"
    break
  done < <(otool -L "$PLUGIN" | awk -F'@rpath/' '/@rpath\//{print $2}' | awk '{print $1}')
done < <(find "$APP/Contents/PlugIns" -name "*.dylib" -print0)

# Those same modules also get a QML module directory laid down with a symlink to the plugin that
# was never copied. A dangling symlink is enough on its own to fail codesign --deep --strict, and
# a module directory without its plugin is unusable anyway, so the directory goes with it.
DANGLING="$(find "$APP/Contents" -type l ! -exec test -e {} \; -print)"
while IFS= read -r LINK; do
  [[ -n "$LINK" ]] || continue
  MODULE="$(dirname "$LINK")"
  [[ -d "$MODULE" ]] || continue
  echo "Dropping ${MODULE#"$APP/Contents/"}: plugin was never deployed"
  rm -rf "$MODULE"
done <<< "$DANGLING"

find "$APP/Contents/PlugIns" "$APP/Contents/Resources/qml" -type d -empty -delete 2>/dev/null || true

# After install_name_tool, which invalidates any signature. Apple Silicon will not run an
# unsigned binary at all, so "-" (ad-hoc) is the floor rather than an option.
CODESIGN_ARGS=(--force --sign "${IDENTITY:--}")
if [[ -n "$IDENTITY" ]]; then
  # Hardened runtime and a secure timestamp are both preconditions for notarisation. The
  # entitlements are too: it blocks QtQml's JIT and the dlopen of acceleration addons otherwise.
  CODESIGN_ARGS+=(--options runtime --timestamp)
else
  CODESIGN_ARGS+=(--timestamp=none)
fi

# Deepest first: signing the bundle seals its contents. Entitlements go on the app only — they
# apply to the process, and codesign rejects them on a plain dylib.
while IFS= read -r -d '' NESTED; do
  codesign "${CODESIGN_ARGS[@]}" "$NESTED" 2>/dev/null || true
done < <(find "$APP/Contents" \( -name "*.dylib" -o -name "*.framework" \) -print0)
if [[ -n "$IDENTITY" ]]; then
  codesign "${CODESIGN_ARGS[@]}" --entitlements "$ROOT/resources/macos/Drift.entitlements" "$APP"
else
  codesign "${CODESIGN_ARGS[@]}" "$APP"
fi
codesign --verify --deep --strict "$APP"

STAGING="$(mktemp -d)"
trap 'rm -rf "$STAGING"' EXIT

notarize() {
  if [[ -n "${NOTARY_KEY:-}" ]]; then
    xcrun notarytool submit "$1" --wait \
      --key "$NOTARY_KEY" --key-id "$NOTARY_KEY_ID" --issuer "$NOTARY_ISSUER_ID"
  else
    xcrun notarytool submit "$1" --wait \
      --apple-id "$NOTARY_APPLE_ID" --password "$NOTARY_PASSWORD" --team-id "$NOTARY_TEAM_ID"
  fi
}

# The app is notarised and stapled before the image is built, so the copy a user drags out of it
# carries its own ticket and validates with no network. Stapling only the .dmg leaves the app
# relying on an online check.
if [[ $NOTARIZE -eq 1 ]]; then
  ditto -c -k --keepParent "$APP" "$STAGING/Drift.zip"
  notarize "$STAGING/Drift.zip"
  xcrun stapler staple "$APP"
fi

mkdir -p "$DIST_DIR"
rm -f "$DMG"

cp -R "$APP" "$STAGING/$APP_NAME.app"
ln -s /Applications "$STAGING/Applications"
rm -f "$STAGING/Drift.zip"

hdiutil create -volname "$APP_NAME $VERSION" -srcfolder "$STAGING" \
  -ov -format UDZO -quiet "$DMG"

if [[ -n "$IDENTITY" ]]; then
  codesign --force --sign "$IDENTITY" --timestamp "$DMG"
fi
if [[ $NOTARIZE -eq 1 ]]; then
  notarize "$DMG"
  xcrun stapler staple "$DMG"
fi

echo "Built $DMG ($(du -h "$DMG" | cut -f1))"
