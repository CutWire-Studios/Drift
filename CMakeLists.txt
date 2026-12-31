cmake_minimum_required(VERSION 3.21)

# Must be set before project(). Left unset, the binary is stamped with the build machine's OS
# version and will not launch on anything older.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Oldest macOS release Drift runs on")

# C is enabled for JUCE only: its modules compile a handful of C sources (zlib, flac, oggvorbis)
# and its CMake refuses to configure without it.
project(Drift VERSION 1.1.0 LANGUAGES CXX C)

# ccache 4.14 rejects clang-cl's `-clang:` prefix as an unsupported compiler option, which makes
# every Windows clang-cl compile uncacheable. Switch CMake's C++23 flag and Ninja depfiles back
# to the MSVC spellings that clang-cl and ccache both accept.
if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    if(CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 19.0)
        set(CMAKE_CXX23_STANDARD_COMPILE_OPTION "/std:c++23preview")
        set(CMAKE_CXX23_EXTENSION_COMPILE_OPTION "/std:c++23preview")
    endif()
    if(CMAKE_CL_SHOWINCLUDES_PREFIX)
        set(CMAKE_DEPFILE_FLAGS_CXX "/showIncludes")
        set(CMAKE_CXX_DEPFILE_FORMAT msvc)
        if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
            set(CMAKE_DEPFILE_FLAGS_C "/showIncludes")
            set(CMAKE_C_DEPFILE_FORMAT msvc)
        endif()
    endif()
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
# Internal targets do not generate headers that downstream target moc passes read; turning off
# AUTOGEN_ORIGIN_DEPENDS lets moc run in parallel across driftcore/driftengine/driftapp/drift
# instead of serialising every target's moc behind compiling its upstream static libraries.
set(CMAKE_AUTOGEN_ORIGIN_DEPENDS OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
include(DriftBuildSpeed)
include(DriftPinned)
include(DriftSanitizers)
include(DriftLint)
include(DriftWarnings)

option(DRIFT_PCH "Use a precompiled header for the core, engine and app targets" ON)
option(DRIFT_QML_CACHEGEN "Compile QML to bytecode/C++ (slow); OFF for fast dev builds" ON)
option(DRIFT_BUILD_TESTS "Build the test suite" ON)
option(DRIFT_BUILD_TOOLS "Build the CLI tools" ON)
# Unix dev and test builds link 80+ test executables against driftcore/driftengine/driftapp.
# Building those internal libraries SHARED avoids duplicating hundreds of MB of static archives
# into every test binary and makes linking and CI artifact transfer much faster. Packaging builds
# keep STATIC so bundles carry no extra internal shared libraries.
option(DRIFT_SHARED_LIBS "Build internal Drift libraries as shared libraries (Unix dev/test builds)" OFF)
if(DRIFT_SHARED_LIBS AND UNIX AND NOT ANDROID AND NOT EMSCRIPTEN)
    set(DRIFT_LIB_TYPE SHARED)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    if(NOT APPLE)
        set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)
        # driftapp and drifttesttheme leave symbols for a library the executable links after them
        # (AddonManager in drifttestapp, ZipArchive in drifttestzip). Ubuntu's GCC passes
        # --as-needed, so the executable dropped those libraries from DT_NEEDED because it does
        # not reference them itself, and the tests failed with "undefined symbol" at load time.
        add_link_options(LINKER:--no-as-needed)
    endif()
else()
    set(DRIFT_LIB_TYPE STATIC)
endif()

option(WITH_BGREMOVAL "Enable OpenCV-based background removal" OFF)
# Skia (Ganesh/GL) draws text, shapes and Lottie/SVG clips on the GPU; see
# third_party/build-skia.sh for producing the prebuilt it links. OFF builds a video/image/audio
# only editor: text, shapes and Lottie/SVG clips draw nothing.
option(DRIFT_WITH_SKIA "Draw vector content (text, shapes, Lottie, SVG) with Skia" ON)
set(DRIFT_SKIA_DIR "" CACHE PATH "Directory containing SkiaConfig.cmake (default: third_party/prebuilt/skia/<target>)")

# Defaults off under CI so the Translations test still compares the committed catalogs.
if(DEFINED ENV{CI} OR EMSCRIPTEN)
    set(_drift_auto_ts OFF)
else()
    set(_drift_auto_ts ON)
endif()
option(DRIFT_AUTO_UPDATE_TRANSLATIONS "Run lupdate as part of the default build" ${_drift_auto_ts})

# drift --preview=Name opens one QML component per window. Fixtures are <Name>_Preview.qml next to
# the component they wrap; neither they nor the host ship in release builds.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_drift_qml_previews ON)
else()
    set(_drift_qml_previews OFF)
endif()
option(DRIFT_QML_PREVIEWS "Build the --preview component windows and *_Preview.qml fixtures" ${_drift_qml_previews})

# Fonts, stickers and the Whisper model used to be fetched or extracted here and shipped inside
# the build tree — roughly 800 MB of assets every user paid for whether or not they used them.
# They are now addons: signed .driftpkg archives downloaded at runtime into <AppDataLocation>/
# addons/ (src/engine/addons/AddonPackage, src/app/online/addons/AddonManager). Nothing asset-shaped is bundled,
# so a fresh build starts with system fonts, an empty sticker tab and no transcriber, and the
# user installs what they want from the Addon Manager. The packaging and publishing tooling
# lives in the drift-addons repo.
#
# Effects and transitions are the exception: they are small, they are source (GLSL reviewed
# alongside the engine that runs them), and an editor with an empty effects browser is broken
# rather than merely bare — so a small core set still ships next to the binary. Packaged builds
# (DRIFT_BUNDLE_CORE_PACKAGES_ONLY=ON) ship only that set and the rest comes from addons; dev
# builds stage everything so the tests and tools have the full catalog. Every package is *also*
# an addon, and an installed package outranks the bundled one of the same id (see
# defaultSearchPaths), which is what lets a shader fix go out without an app release.
#
# For development without downloading, point DRIFT_EFFECTS_DIR, DRIFT_TRANSITIONS_DIR,
# DRIFT_FONTS_DIR, DRIFT_STICKERS_DIR, DRIFT_EMOJI_FONT_DIR or DRIFT_WHISPER_MODEL_DIR at a local
# directory; those outrank everything, including installed addons.

# --- Addon service ----------------------------------------------------------
# Where the Addon Manager fetches from. These are the only place either value is defined —
# src/app/online/addons/AddonEndpoint.h just reads them — so a fork can point at its own Worker with:
#
#   cmake -B build -DDRIFT_ADDON_INDEX_URL=https://addons.example.com/v1/index \
#                  -DDRIFT_ADDON_CLIENT_TOKEN=...
#
# Set DRIFT_ADDON_INDEX_URL to an empty string to build with the addon service disabled: the
# manager then lists nothing and installs nothing, and the app runs on locally installed or
# side-loaded content only.
#
# The token is NOT a secret. It ships inside every binary and is trivially extractable; it exists
# so the bucket cannot be crawled or hotlinked, which would cost operations for someone else's
# benefit. That is also why it is fine in CMakeCache.txt.
set(DRIFT_ADDON_INDEX_URL "https://drift-addons.cutwire.org/v1/index"
    CACHE STRING "Addon index endpoint; empty disables the addon service")
set(DRIFT_ADDONS_CATALOG_URL ""
    CACHE STRING "Addon store catalog endpoint; empty derives it from DRIFT_ADDON_INDEX_URL (…/v1/index -> …/v1/catalog)")
set(DRIFT_ADDON_CLIENT_TOKEN "79a388bba9301cacc81cc6eb0724c81e948e1b27c69aee1b"
    CACHE STRING "Client token sent to the addon service as X-Drift-Client")

# --- Marketplace -----------------------------------------------------------
# Marketplace API at cutwire.studio. Empty URL or key disables the Market tab.
# The HMAC key is not a user secret — it ships in the binary — and exists so requests can be
# signed and a stable client id derived. See docs/marketplace/README.md.
#
#   cmake -B build -DDRIFT_MARKET_API_URL=https://market.example.com/api/v1 \
#                  -DDRIFT_MARKET_CLIENT_KEY=...
#
#   cmake -B build -DDRIFT_MARKET_API_URL=      # no marketplace
set(DRIFT_MARKET_API_URL "https://cutwire.studio/api/v1"
    CACHE STRING "Marketplace API base; empty disables the marketplace")
set(DRIFT_MARKET_CLIENT_KEY "5409a0bebab4446f88e51d06024a5cf9a694ee141a6a1c6be7a49e45b6687438"
    CACHE STRING "HMAC key for marketplace client identity and request signing")

# --- Update check -----------------------------------------------------------
# Where the installer for a newer release is downloaded. The version itself comes from the TXT
# record on drift-version.cutwire.org (see UpdateChecker); this URL is only how that version's
# release notes and installer are found.
#
# Set it to an empty string for builds a package manager owns — the Flatpak manifests and the Arch
# PKGBUILD all do. There, pacman or flatpak fetches the update on its own schedule and an in-app
# nag is noise the user cannot act on (Flathub's quality guidelines say as much).
set(DRIFT_UPDATE_FEED_URL "https://api.github.com/repos/CutWire-Studios/Drift/releases/latest"
    CACHE STRING "Release feed polled for updates; empty disables the update check")

# --- Release channel --------------------------------------------------------
# Nightly builds are the same source with a different identity: their own app id, their own
# launcher name, and a version string carrying the build stamp. That is what lets one install
# beside a stable one (a separate bundle id, Windows AppId and Android package) while still
# reading the same settings and the same downloaded addons, which is the whole point of testing
# one. The nightly workflow passes both of these; nothing else sets them.
#
# project(Drift VERSION ...) above stays strictly X.Y.Z — CMake rejects a pre-release suffix
# there — so the string the app displays is built here instead.
set(DRIFT_CHANNEL "stable" CACHE STRING "Release channel: stable or nightly")
set(DRIFT_BUILD_ID "" CACHE STRING "Nightly build stamp, YYYYMMDD.<short sha>")

if(NOT DRIFT_CHANNEL STREQUAL "stable" AND NOT DRIFT_CHANNEL STREQUAL "nightly")
    message(FATAL_ERROR "DRIFT_CHANNEL must be 'stable' or 'nightly', not '${DRIFT_CHANNEL}'")
endif()

set(DRIFT_APP_ID "org.cutwire.Drift")
set(DRIFT_APP_NAME "Drift")
set(DRIFT_VERSION_STRING "${PROJECT_VERSION}")
if(DRIFT_CHANNEL STREQUAL "nightly")
    set(DRIFT_APP_ID "org.cutwire.Drift.Nightly")
    set(DRIFT_APP_NAME "Drift Nightly")
    # A local nightly configure with no stamp is still legible rather than "0.7.0-nightly.".
    if(DRIFT_BUILD_ID STREQUAL "")
        set(DRIFT_BUILD_ID "dev")
    endif()
    set(DRIFT_VERSION_STRING "${PROJECT_VERSION}-nightly.${DRIFT_BUILD_ID}")
endif()
message(STATUS "Drift channel: ${DRIFT_CHANNEL} (${DRIFT_VERSION_STRING}, ${DRIFT_APP_ID})")
# CI keys uploaded crash symbols by this exact string; it has to match what the app reports.
file(WRITE "${CMAKE_BINARY_DIR}/drift-version.txt" "${DRIFT_VERSION_STRING}")

# Which package this build ships as. Sent to the marketplace so it can hide sources per store
# (e.g. Play Store moderation) without a separate client build. Every packaging path sets it.
set(DRIFT_DISTRIBUTIONS source windows windows-store macos appimage flatpak flathub arch android-github android-play)
set(DRIFT_DISTRIBUTION "source" CACHE STRING "Package type reported to the marketplace")
set_property(CACHE DRIFT_DISTRIBUTION PROPERTY STRINGS ${DRIFT_DISTRIBUTIONS})
if(NOT DRIFT_DISTRIBUTION IN_LIST DRIFT_DISTRIBUTIONS)
    message(FATAL_ERROR "DRIFT_DISTRIBUTION must be one of ${DRIFT_DISTRIBUTIONS}, not '${DRIFT_DISTRIBUTION}'")
endif()
message(STATUS "Drift distribution: ${DRIFT_DISTRIBUTION}")
# Google Play updates this build itself, and scripts/build.sh has no way to pass an empty feed.
if(DRIFT_DISTRIBUTION STREQUAL "android-play")
    set(DRIFT_UPDATE_FEED_URL "")
endif()
# A browser tab is always the latest deployment; there is no installer to point at.
if(EMSCRIPTEN)
    set(DRIFT_UPDATE_FEED_URL "")
endif()

# Qt for wasm is built with one exception model and every object linked into it must agree, so this
# has to match how Qt itself was configured. The official Qt 6.11 wasm builds use JS exceptions
# (config_qtbase.summary: "WebAssembly Exceptions ... no"), hence -fexceptions.
# Global rather than per target: the prebuilt archives and JUCE are compiled the same way.
if(EMSCRIPTEN)
    set(DRIFT_WASM_EH_FLAGS "-fexceptions" CACHE STRING
        "Exception-handling flag for wasm; must match the Qt for wasm build")
    add_compile_options(${DRIFT_WASM_EH_FLAGS})
    add_link_options(${DRIFT_WASM_EH_FLAGS})
endif()

find_package(Qt6 6.11 REQUIRED COMPONENTS Quick QuickControls2 Multimedia Test Concurrent Widgets OpenGL Network QuickEffects Svg Xml)
find_package(Qt6 COMPONENTS LinguistTools QUIET)

# IconImage loads Lucide SVGs from qrc. The SVG imageformat plugin is refused when it was
# built for a different Qt minor (6.10 plugin into 6.11 → "Unsupported image format", blank icons).
string(REGEX REPLACE "^([0-9]+\\.[0-9]+).*" "\\1" _drift_qt_mm "${Qt6_VERSION}")
string(REGEX REPLACE "^([0-9]+\\.[0-9]+).*" "\\1" _drift_svg_mm "${Qt6Svg_VERSION}")
if(NOT _drift_qt_mm STREQUAL _drift_svg_mm)
    message(FATAL_ERROR
        "Qt SVG ${Qt6Svg_VERSION} does not match Qt ${Qt6_VERSION}. "
        "Install a qt6-svg package built for the same Qt as qt6-base, or toolbar icons will not render.")
endif()

# qtimageformats supplies the qwebp and qtiff QImageReader plugins. Nothing links against them,
# so without this check a kit missing the module configures, builds and packages cleanly, and
# then every .webp/.tiff still decodes to a null QImage on the device: no thumbnail, a 0x0 asset,
# and a clip that renders as nothing. That is exactly how it shipped in the Android packages —
# the CI jobs installed only qtmultimedia and qtshadertools.
#
# The module declares no findable component, but it does install imported plugin targets that
# Qt6Gui pulls in via __qt_internal_include_plugin_packages(), so the targets are the one thing
# that can be tested at configure time. QT_SKIP_AUTO_PLUGIN_INCLUSION turns that inclusion off,
# in which case the targets are absent for a reason that has nothing to do with the module.
#
# Fatal on Android only: there the plugin can come from nowhere but the kit, so a missing one is
# a broken package. A desktop build can still pick it up from the system Qt at runtime.
if(NOT QT_SKIP_AUTO_PLUGIN_INCLUSION)
    set(_drift_missing_imageformats "")
    if(NOT TARGET Qt6::QWebpPlugin)
        list(APPEND _drift_missing_imageformats "qwebp (.webp)")
    endif()
    if(NOT TARGET Qt6::QTiffPlugin)
        list(APPEND _drift_missing_imageformats "qtiff (.tiff)")
    endif()
    if(_drift_missing_imageformats)
        string(JOIN ", " _drift_missing_list ${_drift_missing_imageformats})
        set(_drift_imageformats_msg
            "Qt ImageFormats is missing: ${_drift_missing_list}.\n"
            "Those stills will import as 0x0 and render as nothing.\n"
            "  aqtinstall: add qtimageformats to the -m module list\n"
            "  Arch:       pacman -S qt6-imageformats\n"
            "  Debian:     apt install qt6-imageformats-dev")
        if(ANDROID)
            message(FATAL_ERROR ${_drift_imageformats_msg})
        else()
            message(WARNING ${_drift_imageformats_msg})
        endif()
    endif()
endif()

# --- Android prebuilt dependencies -------------------------------------------
# Cross-compiling to Android has no pkg-config and no system prefix, so FFmpeg, dav1d, zstd,
# OpenSSL and SoundTouch come from static PIC archives under third_party/prebuilt/android/<abi>,
# built by third_party/build-android.sh. They are declared here as the same targets the host
# branches below produce, so nothing downstream needs to know which way it was satisfied.
#
# Static, not shared: the app is a single .so that QtLoader dlopens, and every extra shared library
# would have to be listed in ANDROID_EXTRA_LIBS and bundled by hand. PIC is mandatory for the same
# reason — a non-PIC archive linked into a .so fails with an R_AARCH64_ADR_PREL_PG_HI21 relocation
# error. Drift is GPL-3.0, so statically linking the LGPL pieces is fine.
if(ANDROID)
    set(DRIFT_PREBUILT "${CMAKE_SOURCE_DIR}/third_party/prebuilt/android/${ANDROID_ABI}")
    if(NOT EXISTS "${DRIFT_PREBUILT}/lib/libavcodec.a")
        message(FATAL_ERROR
            "No prebuilt dependencies for ${ANDROID_ABI}. Run:\n"
            "    third_party/build-android.sh ${ANDROID_ABI}")
    endif()

    # Link order is dependency order; static archives are resolved left to right.
    add_library(FFmpeg::FFmpeg INTERFACE IMPORTED)
    target_include_directories(FFmpeg::FFmpeg INTERFACE "${DRIFT_PREBUILT}/include")
    target_link_libraries(FFmpeg::FFmpeg INTERFACE
        # Webcam capture through the android_camera input device, the only one built.
        "${DRIFT_PREBUILT}/lib/libavdevice.a"
        "${DRIFT_PREBUILT}/lib/libavfilter.a"
        "${DRIFT_PREBUILT}/lib/libavformat.a"
        "${DRIFT_PREBUILT}/lib/libavcodec.a"
        "${DRIFT_PREBUILT}/lib/libswscale.a"
        "${DRIFT_PREBUILT}/lib/libswresample.a"
        "${DRIFT_PREBUILT}/lib/libavutil.a"
        "${DRIFT_PREBUILT}/lib/libx264.a"
        # libavcodec's only software AV1 decoder — the native "av1" decoder needs a hwaccel.
        "${DRIFT_PREBUILT}/lib/libdav1d.a"
        # vidstabdetect/vidstabtransform, which clip stabilization runs through libavfilter.
        "${DRIFT_PREBUILT}/lib/libvidstab.a"
        # mediandk resolves the AMediaCodec_*/AMediaFormat_* the --enable-mediacodec decoders call,
        # plus the AImageReader_*/AImage_* the zero-copy preview surface and android_camera are
        # built on. android is for AHardwareBuffer_*, which lives in libandroid rather than
        # libmediandk. camera2ndk is the ACameraManager_* android_camera and the camera list use.
        m z mediandk android camera2ndk)

    add_library(drift_zstd INTERFACE IMPORTED)
    target_include_directories(drift_zstd INTERFACE "${DRIFT_PREBUILT}/include")
    target_link_libraries(drift_zstd INTERFACE "${DRIFT_PREBUILT}/lib/libzstd.a")
    set(DRIFT_ZSTD_TARGET drift_zstd)

    add_library(OpenSSL::Crypto INTERFACE IMPORTED)
    target_include_directories(OpenSSL::Crypto INTERFACE "${DRIFT_PREBUILT}/include")
    target_link_libraries(OpenSSL::Crypto INTERFACE "${DRIFT_PREBUILT}/lib/libcrypto.a")

    add_library(drift_soundtouch INTERFACE IMPORTED)
    target_include_directories(drift_soundtouch INTERFACE "${DRIFT_PREBUILT}/include")
    target_link_libraries(drift_soundtouch INTERFACE "${DRIFT_PREBUILT}/lib/libSoundTouch.a")
    set(DRIFT_SOUNDTOUCH_TARGET drift_soundtouch)
endif()

# --- WebAssembly prebuilt dependencies ---------------------------------------
# Same shape as the Android block above: no pkg-config and no system prefix, so the static archives
# built by third_party/build-wasm.sh stand in for the host lookups. Compiled with the same -pthread
# and exception flags as Qt for wasm, or the link fails on mismatched atomics/EH features.
if(EMSCRIPTEN)
    set(DRIFT_PREBUILT "${CMAKE_SOURCE_DIR}/third_party/prebuilt/wasm")
    if(NOT EXISTS "${DRIFT_PREBUILT}/lib/libavcodec.a")
        message(FATAL_ERROR
            "No prebuilt dependencies for wasm. Run:\n"
            "    third_party/build-wasm.sh")
    endif()

    # zlib is an emscripten port, not an archive: the flag has to reach both compile and link.
    add_library(ZLIB::ZLIB INTERFACE IMPORTED)
    target_compile_options(ZLIB::ZLIB INTERFACE -sUSE_ZLIB=1)
    target_link_options(ZLIB::ZLIB INTERFACE -sUSE_ZLIB=1)
    set(ZLIB_FOUND TRUE)

    add_library(FFmpeg::FFmpeg INTERFACE IMPORTED)
    target_include_directories(FFmpeg::FFmpeg INTERFACE "${DRIFT_PREBUILT}/include")
    target_link_libraries(FFmpeg::FFmpeg INTERFACE
        "${DRIFT_PREBUILT}/lib/libavfilter.a"
        "${DRIFT_PREBUILT}/lib/libavformat.a"
        "${DRIFT_PREBUILT}/lib/libavcodec.a"
        "${DRIFT_PREBUILT}/lib/libswscale.a"
        "${DRIFT_PREBUILT}/lib/libswresample.a"
        "${DRIFT_PREBUILT}/lib/libavutil.a"
        "${DRIFT_PREBUILT}/lib/libx264.a"
        "${DRIFT_PREBUILT}/lib/libdav1d.a"
        "${DRIFT_PREBUILT}/lib/libvidstab.a"
        m ZLIB::ZLIB)

    add_library(drift_zstd INTERFACE IMPORTED)
    target_include_directories(drift_zstd INTERFACE "${DRIFT_PREBUILT}/include")
    target_link_libraries(drift_zstd INTERFACE "${DRIFT_PREBUILT}/lib/libzstd.a")
    set(DRIFT_ZSTD_TARGET drift_zstd)

    add_library(OpenSSL::Crypto INTERFACE IMPORTED)
    target_include_directories(OpenSSL::Crypto INTERFACE "${DRIFT_PREBUILT}/include")
    target_link_libraries(OpenSSL::Crypto INTERFACE "${DRIFT_PREBUILT}/lib/libcrypto.a")

    add_library(drift_soundtouch INTERFACE IMPORTED)
    target_include_directories(drift_soundtouch INTERFACE "${DRIFT_PREBUILT}/include")
    target_link_libraries(drift_soundtouch INTERFACE "${DRIFT_PREBUILT}/lib/libSoundTouch.a")
    set(DRIFT_SOUNDTOUCH_TARGET drift_soundtouch)
endif()

if(NOT ANDROID AND NOT EMSCRIPTEN)
    find_package(FFmpeg REQUIRED)
endif()

# ONNX Runtime powers auto subtitles, object segmentation, face tracking and noise removal. The
# app links none of it: it compiles against the headers and dlopens a runtime at startup
# (src/engine/ml/runtime/OrtRuntime.cpp), so the CPU / CUDA / WebGPU decision belongs to the user and is made
# by installing an addon, not by whoever configured this build. Only the headers are needed here.
option(DRIFT_FETCH_ONNXRUNTIME
    "Download prebuilt ONNX Runtime headers when they are not installed (cmake/FetchOnnxRuntime.cmake)" ON)
# Stage a CPU runtime into <appDir>/onnxruntime so the build tree can transcribe without going
# through the addon service. Packaged builds turn this off — they ship no runtime at all.
# Not on wasm: only the headers are fetched, and there is no runtime to dlopen in a browser.
if(EMSCRIPTEN)
    set(_drift_bundle_ort OFF)
else()
    set(_drift_bundle_ort ON)
endif()
option(DRIFT_BUNDLE_ONNXRUNTIME
    "Stage a CPU ONNX Runtime into the build tree for development" ${_drift_bundle_ort})

option(DRIFT_BUNDLE_CORE_PACKAGES_ONLY
    "Ship only the core effect/transition packages in the drift app (the rest are addons)" OFF)
set(DRIFT_CORE_EFFECTS
    color_grade film_grain chromatic_aberration adjust_brightness adjust_contrast adjust_gamma
    adjust_hue adjust_saturation adjust_temperature gaussian_blur bloom_glow halation stylize_vignette)
set(DRIFT_CORE_TRANSITIONS crossfade dip dip_white)
set(DRIFT_CORE_ANIMATIONS "")
set(DRIFT_CORE_AUDIO_EFFECTS "")
set(DRIFT_CORE_EFFECT_TEMPLATES "")
set(DRIFT_CORE_SCENE_TEMPLATES stage kinetic_grid neon_ring toon_float retro_grid)
find_package(OnnxRuntime QUIET)
if(DRIFT_BUNDLE_ONNXRUNTIME AND OnnxRuntime_FOUND AND NOT ONNXRUNTIME_RUNTIME_LIBS
   AND DRIFT_FETCH_ONNXRUNTIME)
    # Headers with no library beside them (a headers-only system package) leave the build tree
    # with nothing to load, which looks exactly like a broken install at runtime.
    message(STATUS "ONNX Runtime headers found without a library; downloading one to bundle")
    set(OnnxRuntime_FOUND FALSE)
endif()
if(NOT OnnxRuntime_FOUND AND DRIFT_FETCH_ONNXRUNTIME)
    include(FetchOnnxRuntime)
    find_package(OnnxRuntime REQUIRED)
endif()
if(NOT OnnxRuntime_FOUND)
    message(FATAL_ERROR
        "ONNX Runtime headers not found. Install them and set ONNXRUNTIME_ROOT, "
        "or enable DRIFT_FETCH_ONNXRUNTIME to download them automatically.")
endif()
message(STATUS "ONNX Runtime headers: ${OnnxRuntime_INCLUDE_DIRS}")
if(DRIFT_BUNDLE_ONNXRUNTIME AND NOT ONNXRUNTIME_RUNTIME_LIBS)
    message(WARNING
        "DRIFT_BUNDLE_ONNXRUNTIME is on but no ONNX Runtime library was found to stage. "
        "The build tree will have no runtime; install an Acceleration addon or point "
        "DRIFT_ONNXRUNTIME_DIR at an extracted release.")
endif()

if(WITH_BGREMOVAL)
    # Link only modules needed for background removal — not the full OpenCV
    # distribution (opencv_viz pulls in VTK and breaks linking on many systems).
    find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs)
endif()

# Addon packages (.driftpkg) are solid-zstd compressed and Ed25519 signed. zstd upstream only
# ships a CMake config in recent releases, so fall back to pkg-config.
find_package(PkgConfig QUIET)
if(NOT ANDROID AND NOT EMSCRIPTEN)
    find_package(zstd CONFIG QUIET)
    if(TARGET zstd::libzstd_shared)
        set(DRIFT_ZSTD_TARGET zstd::libzstd_shared)
    elseif(TARGET zstd::libzstd)
        set(DRIFT_ZSTD_TARGET zstd::libzstd)
    elseif(PkgConfig_FOUND)
        pkg_check_modules(ZSTD REQUIRED IMPORTED_TARGET libzstd)
        set(DRIFT_ZSTD_TARGET PkgConfig::ZSTD)
    else()
        message(FATAL_ERROR "libzstd not found: no zstd CMake config and no pkg-config to fall back on")
    endif()
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
endif()
if(NOT EMSCRIPTEN)
    find_package(ZLIB REQUIRED)
endif()
include(DriftMysofa)

# SoundTouch does the pitch shifting behind the voice effects. juce_dsp has no pitch shifter, and a
# hand-rolled granular one cancels the signal outright wherever the tap spacing lands on an odd
# number of half-periods of the output. LGPL-2.1, whose section 3 allows use under GPL v2 or later,
# so it is compatible with this project's GPL-3.0.
# pkg-config first: SoundTouch's installed CMake config names include directories that do not
# exist, and a non-existent INTERFACE_INCLUDE_DIRECTORIES entry on an imported target is a hard
# generate-time error rather than something we can fall back from. Where there is no pkg-config at
# all (MSVC), the CMake config below is the only path, so it gets repaired instead.
if(NOT ANDROID AND NOT EMSCRIPTEN)
    if(PkgConfig_FOUND)
        pkg_check_modules(SOUNDTOUCH QUIET IMPORTED_TARGET soundtouch)
    endif()
    if(TARGET PkgConfig::SOUNDTOUCH)
        set(DRIFT_SOUNDTOUCH_TARGET PkgConfig::SOUNDTOUCH)
        # soundtouch.pc often exports -I.../include/soundtouch (for <SoundTouch.h>), but our sources
        # use <soundtouch/SoundTouch.h> and need .../include. Prefer the parent when that layout is
        # present (vcpkg on Windows with pkgconf).
        get_target_property(_st_pc_includes PkgConfig::SOUNDTOUCH INTERFACE_INCLUDE_DIRECTORIES)
        if(_st_pc_includes)
            set(_st_usable "")
            foreach(_dir IN LISTS _st_pc_includes)
                if(EXISTS "${_dir}/soundtouch/SoundTouch.h")
                    list(APPEND _st_usable "${_dir}")
                elseif(EXISTS "${_dir}/SoundTouch.h")
                    get_filename_component(_parent "${_dir}" DIRECTORY)
                    if(EXISTS "${_parent}/soundtouch/SoundTouch.h")
                        list(APPEND _st_usable "${_parent}")
                    else()
                        list(APPEND _st_usable "${_dir}")
                    endif()
                elseif(IS_DIRECTORY "${_dir}")
                    list(APPEND _st_usable "${_dir}")
                endif()
            endforeach()
            list(REMOVE_DUPLICATES _st_usable)
            set_target_properties(PkgConfig::SOUNDTOUCH PROPERTIES
                INTERFACE_INCLUDE_DIRECTORIES "${_st_usable}")
        endif()
    else()
        find_package(SoundTouch CONFIG REQUIRED)
        set(DRIFT_SOUNDTOUCH_TARGET SoundTouch::SoundTouch)
        # Upstream 2.4.x exports "<prefix>/include;<prefix>/include;<prefix>/COMPONENT;<prefix>/
        # SoundTouch" — two install() keywords that leaked into INCLUDES DESTINATION, plus a duplicate.
        # Every packaging of that release carries it, vcpkg's included. <prefix>/include is the real
        # one and the only one <soundtouch/SoundTouch.h> needs.
        get_target_property(_st_includes SoundTouch::SoundTouch INTERFACE_INCLUDE_DIRECTORIES)
        if(_st_includes)
            set(_st_usable "")
            foreach(_dir IN LISTS _st_includes)
                if(IS_DIRECTORY "${_dir}")
                    list(APPEND _st_usable "${_dir}")
                else()
                    message(STATUS "SoundTouch: ignoring exported include dir that does not exist: ${_dir}")
                endif()
            endforeach()
            list(REMOVE_DUPLICATES _st_usable)
            set_target_properties(SoundTouch::SoundTouch PROPERTIES
                INTERFACE_INCLUDE_DIRECTORIES "${_st_usable}")
        endif()
    endif()
endif()

# --- JUCE -------------------------------------------------------------------
# Audio effects are JUCE DSP processors (src/engine/audio). Only juce_dsp and the modules it pulls
# in are used — deliberately NOT juce_audio_processors, which depends on juce_gui_extra ->
# juce_gui_basics and would drag X11, freetype and fontconfig into an engine that is headless on
# purpose. JUCE never opens the sound card here either: Qt Multimedia owns the sink, and JUCE only
# processes float blocks inside AudioMixer.
#
# Acquisition mirrors ONNX Runtime above: a local tree wins, otherwise fetch. flatpak-builder runs
# offline, so packaged builds set DRIFT_JUCE_DIR at a source it vendored itself and turn the fetch
# off (see flatpak/org.cutwire.Drift.yml).
# Drift links exactly one JUCE module and calls none of JUCE's project helpers, so everything past
# add_subdirectory(modules) is dead weight: it configures and builds juceaide, and — the part that
# actually leaks — adds install() rules that drop JUCE's headers, its LV2 helper binary and its
# CMake package config into any `cmake --install` prefix, i.e. into the AppImage and the distro
# package. FORCE because it has to win over JUCE's own option() default either way it is acquired.
set(JUCE_MODULES_ONLY ON CACHE BOOL "Only configure the JUCE modules" FORCE)

option(DRIFT_FETCH_JUCE "Download JUCE when DRIFT_JUCE_DIR is not set" ON)
# STRING, not PATH, on purpose: CMake rewrites a relative PATH cache entry to an absolute one
# against the working directory of the cmake invocation — the *build* directory. The manifests
# vendor JUCE next to CMakeLists.txt and pass `-DDRIFT_JUCE_DIR=juce`, which a PATH would resolve
# to <build>/juce and fail. As a STRING the value arrives verbatim and is resolved below, against
# the source tree, which is what a relative path here can only sensibly mean.
set(DRIFT_JUCE_DIR "" CACHE STRING
    "JUCE source tree — absolute, or relative to this file; overrides DRIFT_FETCH_JUCE")
set(DRIFT_JUCE_TAG "8.0.15" CACHE STRING "JUCE release tag to fetch when DRIFT_JUCE_DIR is unset (pinned in third_party/sources.lock)")

if(DRIFT_JUCE_DIR)
    if(IS_ABSOLUTE "${DRIFT_JUCE_DIR}")
        set(_drift_juce_dir "${DRIFT_JUCE_DIR}")
    else()
        set(_drift_juce_dir "${CMAKE_CURRENT_SOURCE_DIR}/${DRIFT_JUCE_DIR}")
    endif()
    if(NOT EXISTS "${_drift_juce_dir}/CMakeLists.txt")
        message(FATAL_ERROR
            "DRIFT_JUCE_DIR=${DRIFT_JUCE_DIR} does not point at a JUCE source tree "
            "(looked in ${_drift_juce_dir}).")
    endif()
    message(STATUS "JUCE: using ${_drift_juce_dir}")
    if(EMSCRIPTEN)
        # The wasm fix-up edits a JUCE header, which is not something to do to a user's checkout,
        # so build from a copy in the build tree (rerun when the source path changes).
        include(PatchJuceWasm)
        set(_drift_juce_copied "")
        if(EXISTS "${CMAKE_BINARY_DIR}/juce-wasm-src/.src")
            file(READ "${CMAKE_BINARY_DIR}/juce-wasm-src/.src" _drift_juce_copied)
        endif()
        if(NOT "${_drift_juce_copied}" STREQUAL "${_drift_juce_dir}")
            file(REMOVE_RECURSE "${CMAKE_BINARY_DIR}/juce-wasm-src")
            file(COPY "${_drift_juce_dir}/" DESTINATION "${CMAKE_BINARY_DIR}/juce-wasm-src"
                 PATTERN ".git" EXCLUDE)
            file(WRITE "${CMAKE_BINARY_DIR}/juce-wasm-src/.src" "${_drift_juce_dir}")
        endif()
        drift_patch_juce_wasm("${CMAKE_BINARY_DIR}/juce-wasm-src/modules")
        set(_drift_juce_dir "${CMAKE_BINARY_DIR}/juce-wasm-src")
    endif()
    add_subdirectory("${_drift_juce_dir}" "${CMAKE_BINARY_DIR}/juce-build")
elseif(DRIFT_FETCH_JUCE)
    message(STATUS "JUCE: fetching ${DRIFT_JUCE_TAG}")
    include(FetchContent)
    set(_drift_juce_patch "")
    if(EMSCRIPTEN)
        # The download is ours alone, so patch it in place between populate and add_subdirectory.
        set(_drift_juce_patch PATCH_COMMAND ${CMAKE_COMMAND}
            -DDRIFT_JUCE_MODULES_DIR=<SOURCE_DIR>/modules
            -P "${CMAKE_SOURCE_DIR}/cmake/PatchJuceWasm.cmake")
    endif()
    drift_pinned_fetch_args(_drift_juce_fetch "juce@${DRIFT_JUCE_TAG}")
    FetchContent_Declare(JUCE ${_drift_juce_fetch} ${_drift_juce_patch})
    FetchContent_MakeAvailable(JUCE)
else()
    message(FATAL_ERROR
        "JUCE not available. Point DRIFT_JUCE_DIR at a JUCE source tree, "
        "or enable DRIFT_FETCH_JUCE to download it automatically.")
endif()

qt_standard_project_setup(REQUIRES 6.5)
qt_policy(SET QTP0004 NEW)

# --- core: domain model, no GUI ---------------------------------------------
add_library(driftcore ${DRIFT_LIB_TYPE}
    src/core/effects/Effect.h
    src/core/effects/Effect.cpp
    src/core/effects/EffectPreset.h
    src/core/project/BinFolder.h
    src/core/project/media/MediaAsset.h
    src/core/project/media/SourceLab.h
    src/core/project/media/MediaAsset.cpp
    src/core/project/media/SourceFrameFit.h
    src/core/project/media/SourceFrameFit.cpp
    src/core/project/media/ImageSequence.h
    src/core/project/media/ImageSequence.cpp
    src/core/effects/BlendMode.h
    src/core/project/clip/Clip.h
    src/core/project/clip/Clip.cpp
    src/core/spatial/SpatialMath.h
    src/core/spatial/SpatialMath.cpp
    src/core/spatial/ClipSpatial.h
    src/core/spatial/ClipSpatial.cpp
    src/core/project/clip/Stabilize.h
    src/core/project/clip/Stabilize.cpp
    src/core/base/Bezier.h
    src/core/base/CameraEuler.h
    src/core/base/Expected.h
    src/core/base/Json.h
    src/core/base/Json.cpp
    src/core/storage/StorageManager.h
    src/core/storage/StorageManager.cpp
    src/core/animation/SpeedCurve.h
    src/core/animation/SpeedCurve.cpp
    src/core/animation/FadeShape.h
    src/core/animation/FadeShape.cpp
    src/core/animation/Easing.h
    src/core/animation/Easing.cpp
    src/core/animation/AutoZoom.h
    src/core/animation/AutoZoom.cpp
    src/core/input/InputLog.h
    src/core/input/InputLog.cpp
    src/core/input/CursorDwell.h
    src/core/input/CursorDwell.cpp
    src/core/animation/EasingPresetStore.h
    src/core/animation/EasingPresetStore.cpp
    src/core/animation/ClipAnimation.h
    src/core/animation/ClipAnimation.cpp
    src/core/project/SubtitleCue.h
    src/core/project/SubtitleCue.cpp
    src/core/project/SubtitleTiming.h
    src/core/project/SubtitleTiming.cpp
    src/core/project/RhythmMap.h
    src/core/project/RhythmMap.cpp
    src/core/project/RhythmJson.h
    src/core/project/Transcript.h
    src/core/project/Transcript.cpp
    src/core/project/GuideSet.h
    src/core/project/folder/ProjectFolder.h
    src/core/project/folder/ProjectFolder.cpp
    src/core/project/folder/OldFolderLayout.h
    src/core/project/folder/OldFolderLayout.cpp
    src/core/project/folder/ProjectSchema.h
    src/core/project/folder/ProjectSchema.cpp
    src/core/project/folder/ProjectLint.h
    src/core/project/folder/ProjectLint.cpp
    src/core/project/folder/ProjectData.h
    src/core/project/folder/ProjectData.cpp
    src/core/project/parts/PartTypes.h
    src/core/project/parts/PartTypes.cpp
    src/core/project/parts/PartValues.h
    src/core/project/parts/PartValues.cpp
    src/core/project/parts/PartDocument.h
    src/core/project/parts/PartDocument.cpp
    src/core/project/parts/SaveParts.h
    src/core/project/parts/SaveParts.cpp
    src/core/project/parts/Manifest.h
    src/core/project/parts/Manifest.cpp
    src/core/project/GuideSet.cpp
    src/core/interchange/subtitles/SubtitleParse.h
    src/core/interchange/subtitles/SrtIO.h
    src/core/interchange/subtitles/SrtIO.cpp
    src/core/interchange/subtitles/VttIO.h
    src/core/interchange/subtitles/VttIO.cpp
    src/core/effects/Mask.h
    src/core/effects/Mask.cpp
    src/core/tracking/MotionTracker.h
    src/core/tracking/TrackingJson.cpp
    src/core/project/Transition.h
    src/core/project/Transition.cpp
    src/core/text/animation/TextParamSpec.h
    src/core/text/animation/TextParamSpec.cpp
    src/core/text/animation/LottieTextImport.h
    src/core/text/animation/LottieTextImport.cpp
    src/core/text/TextLook.h
    src/core/text/TextLook.cpp
    src/core/text/TextShading.h
    src/core/text/TextShading.cpp
    src/core/text/TextSolid.h
    src/core/text/TextSolid.cpp
    src/core/text/animation/TextAnimationPreset.h
    src/core/text/animation/TextAnimationPreset.cpp
    src/core/text/animation/TextAnimator.h
    src/core/text/animation/TextAnimator.cpp
    src/core/text/TextStyle.h
    src/core/text/TextStyle.cpp
    src/core/text/CaptionPages.h
    src/core/text/CaptionPages.cpp
    src/core/text/CaptionEmphasis.h
    src/core/text/CaptionEmphasis.cpp
    src/core/text/TextPresetStore.h
    src/core/text/TextPresetStore.cpp
    src/core/effects/EffectStackStore.h
    src/core/effects/EffectStackStore.cpp
    src/core/shapes/ShapeVertex.h
    src/core/shapes/ShapeStyle.h
    src/core/shapes/ShapeStyle.cpp
    src/core/shapes/ShapePath.h
    src/core/shapes/ShapePath.cpp
    src/core/geom/BezierPath.h
    src/core/geom/BezierPath.cpp
    src/core/project/sources/VectorSource.h
    src/core/project/sources/VectorSource.cpp
    src/core/project/sources/Model3dSource.h
    src/core/project/sources/Model3dSource.cpp
    src/core/project/sources/ProceduralSource.h
    src/core/project/sources/ProceduralSource.cpp
    src/core/project/sources/CameraLens.h
    src/core/project/sources/LightSource.h
    src/core/project/sources/LightSource.cpp
    src/core/project/sources/GeneratorKinds.h
    src/core/project/sources/GeneratorKinds.cpp
    src/core/text/TextScriptPresets.h
    src/core/text/TextScriptPresets.cpp
    src/core/project/sources/PdfSource.h
    src/core/project/sources/PdfSource.cpp
    src/core/base/ZipArchive.h
    src/core/base/ZipArchive.cpp
    src/core/project/sources/DotLottie.h
    src/core/project/sources/DotLottie.cpp
    src/core/project/Track.h
    src/core/project/Track.cpp
    src/core/project/Project.h
    src/core/project/Project.cpp
    src/core/project/ProjectMigrateJson.h
    src/core/project/ProjectMigrateJson.cpp
    src/core/interchange/premiere/PrprojReader.h
    src/core/interchange/premiere/PrprojReader.cpp
    src/core/interchange/premiere/MogrtReader.h
    src/core/interchange/premiere/MogrtReader.cpp
    src/core/interchange/KdenliveReader.h
    src/core/interchange/KdenliveReader.cpp
    src/core/interchange/ResolveReader.h
    src/core/interchange/ResolveReader.cpp
    src/core/interchange/EdlReader.h
    src/core/interchange/EdlReader.cpp
    src/core/interchange/OtioReader.h
    src/core/interchange/OtioReader.cpp
    src/core/interchange/InterchangeReport.h
    src/core/interchange/InterchangeReport.cpp
    src/core/interchange/InterchangeFormats.h
    src/core/interchange/InterchangeFormats.cpp
    src/core/interchange/ZipEntries.h
    src/core/interchange/ZipEntries.cpp
    src/core/interchange/TimelineExporter.h
    src/core/interchange/TimelineExporter.cpp
    src/core/interchange/VegasReader.h
    src/core/interchange/VegasReader.cpp
    src/core/edit/TimelineOps.h
    src/core/edit/TimelineOps.cpp
    src/core/project/ProjectDiff.h
    src/core/project/ProjectDiff.cpp
    src/core/edit/MaskSpace.h
    src/core/edit/MaskSpace.cpp
    src/core/edit/CutOps.h
    src/core/edit/CutOps.cpp
    src/core/edit/BeatCut.cpp
    src/core/text/TitleTemplate.h
    src/core/text/TitleTemplate.cpp
    src/core/edit/commands/ProjectCommands.h
    src/core/edit/commands/ProjectCommands.cpp
)
target_include_directories(driftcore PUBLIC src)
target_link_libraries(driftcore PUBLIC Qt6::Core Qt6::Gui Qt6::Xml ZLIB::ZLIB)
# Glaze is PUBLIC: core/base/Json.h exposes its types, and every target serialises through it.
target_include_directories(driftcore SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/glaze/include)
# Glaze's own CMake sets these for real MSVC only (not clang-cl): it needs a conforming preprocessor.
# Glaze instantiations also push sources that serialise through it (and AUTOMOC's
# mocs_compilation.cpp) past MSVC's 65,535-section COFF limit (C1128), hence /bigobj.
target_compile_options(driftcore PUBLIC
    $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/Zc:preprocessor>
    $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/Zc:lambda>
    $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/bigobj>)

file(GLOB DRIFT_TEXT_ANIMATION_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/presets/text-animations/*.json")
qt_add_resources(driftcore "drift_text_animations"
    PREFIX "/text-animations"
    BASE "${CMAKE_SOURCE_DIR}/presets/text-animations"
    FILES ${DRIFT_TEXT_ANIMATION_FILES}
)

file(GLOB DRIFT_TEXT_STYLE_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/presets/text-styles/*.json")
qt_add_resources(driftcore "drift_text_styles"
    PREFIX "/text-styles"
    BASE "${CMAKE_SOURCE_DIR}/presets/text-styles"
    FILES ${DRIFT_TEXT_STYLE_FILES}
)

file(GLOB DRIFT_CAPTION_EMOJI_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/presets/caption-emoji/*.json")
qt_add_resources(driftcore "drift_caption_emoji"
    PREFIX "/caption-emoji"
    BASE "${CMAKE_SOURCE_DIR}/presets/caption-emoji"
    FILES ${DRIFT_CAPTION_EMOJI_FILES}
)

file(GLOB DRIFT_TITLE_TEMPLATE_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/presets/title-templates/*.json")
qt_add_resources(driftcore "drift_title_templates"
    PREFIX "/title-templates"
    BASE "${CMAKE_SOURCE_DIR}/presets/title-templates"
    FILES ${DRIFT_TITLE_TEMPLATE_FILES}
)

# Audio effect DSP. JUCE modules compile into whatever target links them, so keeping them in a
# library of their own is what stops JUCE's headers, its compile definitions and its build time
# from spreading across driftengine. AudioEffectRack.h is the only header that leaves here and it
# mentions no JUCE type, so driftengine stays JUCE-free at the source level.
add_library(driftaudiodsp ${DRIFT_LIB_TYPE}
    src/engine/audio/dsp/AudioStage.h
    src/engine/audio/dsp/AudioEffectProcessor.h
    src/engine/audio/dsp/AudioEffectProcessor.cpp
    src/engine/audio/dsp/processors/FilterProcessors.h
    src/engine/audio/dsp/processors/FilterProcessors.cpp
    src/engine/audio/dsp/processors/DynamicsProcessors.h
    src/engine/audio/dsp/processors/DynamicsProcessors.cpp
    src/engine/audio/dsp/processors/ModulationProcessors.h
    src/engine/audio/dsp/processors/ModulationProcessors.cpp
    src/engine/audio/dsp/processors/SoundTouchPitchProcessor.h
    src/engine/audio/dsp/processors/SoundTouchPitchProcessor.cpp
    src/engine/audio/dsp/SpaceReverb.h
    src/engine/audio/dsp/SpaceReverb.cpp
    src/engine/audio/dsp/ParametricEq.h
    src/engine/audio/dsp/ParametricEq.cpp
    src/engine/audio/dsp/AudioEffectFactory.h
    src/engine/audio/dsp/AudioEffectFactory.cpp
    src/engine/audio/dsp/graph/PedalCatalog.h
    src/engine/audio/dsp/graph/PedalCatalog.cpp
    src/engine/audio/dsp/WavReader.h
    src/engine/audio/dsp/WavReader.cpp
    src/engine/audio/dsp/graph/AudioGraph.h
    src/engine/audio/dsp/graph/AudioGraph.cpp
    src/engine/audio/dsp/graph/GraphPedals.h
    src/engine/audio/dsp/graph/GraphPedals.cpp
    src/engine/audio/dsp/graph/GraphProcessor.h
    src/engine/audio/dsp/graph/GraphProcessor.cpp
    src/engine/audio/dsp/graph/DriftGraphApi.h
    src/engine/audio/dsp/graph/DriftGraphApi.cpp
    src/engine/audio/dsp/AudioEffectRack.h
    src/engine/audio/dsp/AudioEffectRack.cpp
    src/engine/audio/dsp/ClipAudioRetimer.h
    src/engine/audio/dsp/ClipAudioRetimer.cpp
    src/engine/audio/spatial/EarLibrary.h
    src/engine/audio/spatial/EarLibrary.cpp
    src/engine/audio/spatial/HrtfConvert.h
    src/engine/audio/spatial/HrtfConvert.cpp
    src/engine/audio/spatial/HrtfSet.h
    src/engine/audio/spatial/HrtfSet.cpp
    src/engine/audio/spatial/SofaFile.h
    src/engine/audio/spatial/SofaFile.cpp
    src/engine/audio/spatial/SpatialDsp.h
    src/engine/audio/spatial/SpatialRoom.h
    src/engine/audio/spatial/SpatialRoomBus.h
    src/engine/audio/spatial/SpatialRoomBus.cpp
    src/engine/audio/spatial/SpatialSource.h
    src/engine/audio/spatial/SpatialSource.cpp
    src/engine/audio/spatial/SphereMesh.h
    src/engine/audio/spatial/SphereMesh.cpp
)
# Nothing here is a QObject, and AUTOMOC would otherwise scan JUCE's amalgamated sources.
set_target_properties(driftaudiodsp PROPERTIES AUTOMOC OFF)
target_include_directories(driftaudiodsp PUBLIC src)
target_link_libraries(driftaudiodsp PUBLIC driftcore)
# The licence and notice travel with the data they cover.
qt_add_resources(driftaudiodsp "drift_hrtf"
    PREFIX "/hrtf"
    BASE "${CMAKE_SOURCE_DIR}/resources/hrtf"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/hrtf/sadie2_ku100.hrtf"
        "${CMAKE_SOURCE_DIR}/resources/hrtf/sadie2_h6.hrtf"
        "${CMAKE_SOURCE_DIR}/resources/hrtf/sadie2_h7.hrtf"
        "${CMAKE_SOURCE_DIR}/resources/hrtf/sadie2_h11.hrtf"
        "${CMAKE_SOURCE_DIR}/resources/hrtf/sadie2_h18.hrtf"
        "${CMAKE_SOURCE_DIR}/resources/hrtf/sadie2_h19.hrtf"
        "${CMAKE_SOURCE_DIR}/resources/hrtf/NOTICE"
        "${CMAKE_SOURCE_DIR}/resources/hrtf/LICENSE-APACHE-2.0"
)
# The same for libmysofa, whose licence asks for its text to come with a binary.
qt_add_resources(driftaudiodsp "drift_mysofa_licence"
    PREFIX "/licenses/libmysofa"
    BASE "${DRIFT_MYSOFA_SOURCE_DIR}"
    FILES "${DRIFT_MYSOFA_SOURCE_DIR}/LICENSE"
)
target_link_libraries(driftaudiodsp PRIVATE juce::juce_dsp juce::juce_recommended_config_flags
    ${DRIFT_SOUNDTOUCH_TARGET} drift_mysofa)
# JUCE_USE_CURL and JUCE_WEB_BROWSER matter: without them juce_core links libcurl on Linux, which
# is exactly the dependency creep this split exists to prevent.
target_compile_definitions(driftaudiodsp PRIVATE
    JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
    JUCE_STANDALONE_APPLICATION=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    # Otherwise every binary that links this, tools and tests included, opens with "JUCE v8.0.15".
    JUCE_DISABLE_JUCE_VERSION_PRINTING=1
)
if(EMSCRIPTEN)
    # juce_SystemStats_wasm.cpp calls emscripten_get_now() without including its header. JUCE's
    # sources reach this target as interface sources, so a per-file property would be keyed on a
    # path this file does not own; the flag is harmless for the rest of the target.
    target_compile_options(driftaudiodsp PRIVATE "SHELL:-include emscripten/emscripten.h")
    target_sources(driftaudiodsp PRIVATE wasm/juce_wasm_shim.cpp)
endif()
# The same sources are built to WebAssembly for Drift Forge's preview (wasm/). Fused multiply-adds
# would round differently from the wasm build, and on ARM the compiler contracts by default.
# clang-cl only warns about and ignores the driver spelling, so it gets the cc1 flag through -Xclang.
if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(DRIFT_NO_FP_CONTRACT "SHELL:-Xclang -ffp-contract=off")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set(DRIFT_NO_FP_CONTRACT -ffp-contract=off)
endif()
if(DRIFT_NO_FP_CONTRACT)
    target_compile_options(driftaudiodsp PRIVATE "${DRIFT_NO_FP_CONTRACT}")
endif()

# --- Lua + procedural geometry (Qt-free) ------------------------------------
# Flatpak builds Lua as a separate module from flathub/shared-modules and sets this ON; every other
# platform builds the vendored copy.
option(DRIFT_SYSTEM_LUA "Link the system Lua 5.4 instead of building third_party/lua" OFF)
if(DRIFT_SYSTEM_LUA)
    find_package(Lua 5.4 EXACT QUIET)
    add_library(drift_lua INTERFACE)
    if(LUA_FOUND)
        target_include_directories(drift_lua SYSTEM INTERFACE ${LUA_INCLUDE_DIR})
        target_link_libraries(drift_lua INTERFACE ${LUA_LIBRARIES})
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(DRIFT_LUA_PC REQUIRED IMPORTED_TARGET lua5.4)
        target_link_libraries(drift_lua INTERFACE PkgConfig::DRIFT_LUA_PC)
    endif()
else()
    file(GLOB DRIFT_LUA_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/third_party/lua/*.c)
    add_library(drift_lua STATIC ${DRIFT_LUA_SOURCES})
    target_include_directories(drift_lua SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/lua)
    set_target_properties(drift_lua PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(EMSCRIPTEN OR MSVC)
        # Lua's LUAI_THROW is longjmp when built as C, which does not unwind through Qt for wasm's
        # JS-exception model. As C++ it throws, which -fexceptions handles. On MSVC the longjmp out
        # of LuaSandbox::hook (a C++ frame) crashed the deadline abort; a C++ throw unwinds it
        # cleanly. LuaInclude.h reads the define.
        set_source_files_properties(${DRIFT_LUA_SOURCES} PROPERTIES LANGUAGE CXX)
        target_compile_definitions(drift_lua PUBLIC DRIFT_LUA_AS_CXX=1)
    endif()
    # Lua seeds string hashing from the clock and ASLR, which makes pairs() order differ run to run.
    target_compile_options(drift_lua PRIVATE
        "$<IF:$<BOOL:${MSVC}>,/FI${CMAKE_SOURCE_DIR}/cmake/lua_seed.h,SHELL:-include ${CMAKE_SOURCE_DIR}/cmake/lua_seed.h>")
endif()

add_library(driftprocedural ${DRIFT_LIB_TYPE}
    src/engine/procedural/LuaInclude.h
    src/engine/procedural/LuaSandbox.h
    src/engine/procedural/LuaSandbox.cpp
    src/engine/procedural/ProceduralMesh.h
    src/engine/procedural/ProceduralGeometry.h
    src/engine/procedural/ProceduralGeometry.cpp
    src/engine/procedural/ProceduralClones.h
    src/engine/procedural/ProceduralClones.cpp
    src/engine/procedural/ProceduralAssetSet.h
    src/engine/procedural/ProceduralScene.h
    src/engine/procedural/ProceduralEvaluator.h
    src/engine/procedural/ProceduralEvaluator.cpp
    src/engine/procedural/ProceduralCamera.h
    src/engine/procedural/ProceduralMaterials.h
    src/engine/procedural/ProceduralMaterials.cpp
    src/engine/procedural/ProceduralSceneCache.h
    src/engine/procedural/ProceduralSceneCache.cpp
    src/engine/procedural/ProceduralDiagnostics.h
    src/engine/procedural/ProceduralDiagnostics.cpp
    src/engine/procedural/TextScript.h
    src/engine/procedural/TextScript.cpp
)
target_include_directories(driftprocedural PUBLIC src)
target_link_libraries(driftprocedural PUBLIC drift_lua)
# A scene must come out the same on every machine, and ARM compilers fuse multiply-adds by default.
if(DRIFT_NO_FP_CONTRACT)
    target_compile_options(driftprocedural PRIVATE "${DRIFT_NO_FP_CONTRACT}")
endif()

# The document, node registry, edit operations and Lua compiler behind the 3D scene graph. Static so
# that driftapp and the graph UI in drift can both link it.
add_library(driftscenegraph STATIC
    src/app/scenegraph/SceneNodeDef.h
    src/app/scenegraph/SceneDoc.h
    src/app/scenegraph/SceneDoc.cpp
    src/app/scenegraph/SceneRegistry.h
    src/app/scenegraph/SceneRegistry.cpp
    src/app/scenegraph/SceneOps.h
    src/app/scenegraph/SceneOps.cpp
    src/app/scenegraph/SceneEmit.h
    src/app/scenegraph/SceneEmit.cpp
    src/app/scenegraph/SceneEmitClones.cpp
    src/app/scenegraph/SceneEmitText.cpp
    src/app/scenegraph/SceneCompiler.h
    src/app/scenegraph/SceneCompiler.cpp
)
set_target_properties(driftscenegraph PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(driftscenegraph PUBLIC src)
target_link_libraries(driftscenegraph PUBLIC Qt6::Core driftcore driftprocedural)

add_library(driftforge ${DRIFT_LIB_TYPE}
    src/app/forge/doc/ForgeDoc.cpp
    src/app/forge/doc/Kinds.cpp
    src/app/forge/doc/Naming.cpp
    src/app/forge/doc/ParamTypes.cpp
    src/app/forge/doc/Util.cpp
    src/app/forge/glsl/Literals.cpp
    src/app/forge/edit/GraphOps.cpp
    src/app/forge/edit/ParamOps.cpp
    src/app/forge/nodes/InputNodes.cpp
    src/app/forge/nodes/ControlNodes.cpp
    src/app/forge/nodes/ColorNodes.cpp
    src/app/forge/nodes/GradeNodes.cpp
    src/app/forge/nodes/DistortNodes.cpp
    src/app/forge/nodes/BlurNodes.cpp
    src/app/forge/nodes/TransitionNodes.cpp
    src/app/forge/nodes/AnimateNodes.cpp
    src/app/forge/nodes/AdvancedNodes.cpp
    src/app/forge/nodes/StylizeNodes.cpp
    src/app/forge/nodes/GenerateNodes.cpp
    src/app/forge/nodes/KitNodes.cpp
    src/app/forge/nodes/ThreeNodes.cpp
    src/app/forge/nodes/MixNodes.cpp
    src/app/forge/nodes/MathNodes.cpp
    src/app/forge/nodes/OutputNodes.cpp
    src/app/forge/nodes/Registry.cpp
    src/app/forge/compiler/Validate.cpp
    src/app/forge/compiler/Compiler.cpp
    src/app/forge/compiler/Assemble.cpp
    src/app/forge/compiler/Passes.cpp
    src/app/forge/compiler/Helpers.cpp
    src/app/forge/compiler/Manifest.cpp
    src/app/forge/compiler/PackageFiles.cpp
    src/app/forge/audio/Rack.cpp
    src/app/forge/audio/RackOps.cpp
    src/app/forge/audio/RackGraph.cpp
    src/app/forge/audio/RackValidate.cpp
    src/app/forge/audio/AudioManifest.cpp
)
target_include_directories(driftforge PUBLIC src)
# PedalCatalog and the graph limits come from the audio engine, which is where the pedals live.
target_link_libraries(driftforge PUBLIC Qt6::Core driftaudiodsp)
file(GLOB DRIFT_FORGE_IR_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/resources/forge/ir/*.wav")
qt_add_resources(driftforge "drift_forge_ir"
    PREFIX "/forge/ir"
    BASE "${CMAKE_SOURCE_DIR}/resources/forge/ir"
    FILES ${DRIFT_FORGE_IR_FILES}
)

# --- engine: FFmpeg-facing code, no QML deps -------------------------------
add_library(driftengine ${DRIFT_LIB_TYPE}
    src/engine/addons/AddonPackage.h
    src/engine/addons/AddonPackage.cpp
    src/engine/addons/AddonRegistry.h
    src/engine/addons/AddonRegistry.cpp
    src/engine/addons/AddonSigningKey.h
    src/engine/addons/PackageSearchPaths.h
    src/engine/addons/PackageSearchPaths.cpp
    src/engine/platform/AndroidUri.h
    src/engine/platform/AndroidUri.cpp
    src/engine/decode/hw/HwAccel.h
    src/engine/decode/hw/HwAccel.cpp
    src/engine/decode/SwsColorRange.h
    src/engine/decode/probe/MediaProbe.h
    src/engine/decode/probe/MediaProbe.cpp
    src/engine/media/thumbnails/MediaThumbnail.h
    src/engine/media/thumbnails/MediaThumbnail.cpp
    src/engine/decode/probe/StillImage.h
    src/engine/decode/probe/StillImage.cpp
    src/engine/decode/hw/MediaCodecImagePool.h
    src/engine/decode/hw/MediaCodecImagePool.cpp
    src/engine/media/thumbnails/FilmstripTileCache.h
    src/engine/media/thumbnails/FilmstripTileCache.cpp
    src/engine/media/waveforms/MediaWaveform.h
    src/engine/media/waveforms/MediaWaveform.cpp
    src/engine/audio/analysis/LoudnessMeter.h
    src/engine/audio/analysis/LoudnessMeter.cpp
    src/engine/media/waveforms/WaveformBlockCache.h
    src/engine/media/waveforms/WaveformBlockCache.cpp
    src/engine/audio/analysis/RhythmAnalysis.h
    src/engine/audio/analysis/RhythmAnalysis.cpp
    src/engine/audio/analysis/AudioEvents.h
    src/engine/audio/analysis/AudioEvents.cpp
    src/engine/audio/analysis/AudioSync.h
    src/engine/audio/analysis/AudioSync.cpp
    src/engine/audio/analysis/AudioAlign.h
    src/engine/audio/analysis/AudioAlign.cpp
    src/engine/audio/analysis/AudioDucking.h
    src/engine/audio/analysis/AudioDucking.cpp
    src/engine/audio/analysis/RealFft.h
    src/engine/audio/analysis/Stft.h
    src/engine/audio/analysis/Stft.cpp
    src/engine/ml/audio/StemMask.h
    src/engine/ml/audio/StemMask.cpp
    src/engine/audio/analysis/AudioFrameAnalysis.h
    src/engine/audio/analysis/AudioFrameAnalysis.cpp
    src/engine/audio/analysis/EqAdvice.h
    src/engine/audio/analysis/EqAdvice.cpp
    src/engine/ml/vision/detection/SceneDetect.h
    src/engine/ml/vision/detection/SceneDetect.cpp
    src/engine/diagnostics/sheets/FrameSheet.h
    src/engine/diagnostics/sheets/FrameSheet.cpp
    src/engine/diagnostics/sheets/WaveformSheet.h
    src/engine/diagnostics/sheets/WaveformSheet.cpp
    src/engine/diagnostics/sheets/AudioSheet.h
    src/engine/diagnostics/sheets/AudioSheet.cpp
    src/engine/ml/vision/detection/ObjectDetector.h
    src/engine/ml/vision/detection/ObjectDetector.cpp
    src/engine/encode/export/Exporter.h
    src/engine/encode/export/Exporter.cpp
    src/engine/decode/readers/PreviewVideoFrame.h
    src/engine/decode/readers/ClipReader.h
    src/engine/decode/readers/ClipReader.cpp
    src/engine/diagnostics/DebugReport.h
    src/engine/diagnostics/DebugReport.cpp
    src/engine/diagnostics/DiagnosticsProbe.h
    src/engine/diagnostics/DiagnosticsProbe.cpp
    src/engine/decode/readers/ClipReaderWorker.h
    src/engine/decode/readers/ClipReaderWorker.cpp
    src/engine/decode/readers/ClipReaderPool.h
    src/engine/decode/readers/ClipReaderPool.cpp
    src/engine/compositor/effects/EffectProcessor.h
    src/engine/compositor/effects/EffectProcessor.cpp
    src/engine/packages/effects/EffectCatalog.h
    src/engine/packages/effects/EffectCatalog.cpp
    src/engine/packages/assets/FontCatalog.h
    src/engine/packages/assets/FontCatalog.cpp
    src/engine/packages/assets/StickerCatalog.h
    src/engine/packages/assets/StickerCatalog.cpp
    src/engine/packages/assets/StickerPackImport.h
    src/engine/packages/assets/StickerPackImport.cpp
    src/engine/render2d/shapes/SvgShapeImport.h
    src/engine/render2d/shapes/SvgShapeImport.cpp
    src/engine/render2d/shapes/UserShapeStore.h
    src/engine/render2d/shapes/UserShapeStore.cpp
    src/engine/packages/assets/EmojiCatalog.h
    src/engine/packages/assets/EmojiCatalog.cpp
    src/engine/packages/assets/EmojiTable.h
    src/engine/packages/assets/EmojiTable.cpp
    src/engine/render2d/text/TextLayout.h
    src/engine/render2d/text/TextLayout.cpp
    src/engine/render2d/generators/ParticleSim.h
    src/engine/render2d/generators/ParticleSim.cpp
    src/engine/render2d/vector/VectorClipRenderer.h
    src/engine/render2d/vector/VectorClipRenderer.cpp
    src/engine/render2d/vector/VectorInspect.h
    src/engine/render2d/vector/VectorInspect.cpp
    src/engine/packages/effects/EffectPackageLoader.h
    src/engine/packages/effects/EffectPackageLoader.cpp
    src/engine/packages/procedurals/ProceduralPackageLoader.h
    src/engine/packages/procedurals/ProceduralPackageLoader.cpp
    src/engine/packages/procedurals/ProceduralIncludes.h
    src/engine/packages/procedurals/ProceduralIncludes.cpp
    src/engine/packages/procedurals/ProceduralMaterialShaders.h
    src/engine/packages/procedurals/ProceduralMaterialShaders.cpp
    src/engine/packages/procedurals/ProceduralAssets.h
    src/engine/packages/procedurals/ProceduralAssets.cpp
    src/engine/packages/procedurals/ProceduralRig.h
    src/engine/packages/procedurals/ProceduralRig.cpp
    src/engine/packages/procedurals/ProceduralCatalog.h
    src/engine/packages/procedurals/ProceduralCatalog.cpp
    src/engine/packages/procedurals/SceneTemplateCatalog.h
    src/engine/packages/procedurals/SceneTemplateCatalog.cpp
    src/engine/packages/procedurals/ProceduralPackageStore.h
    src/engine/packages/procedurals/ProceduralPackageStore.cpp
    src/engine/packages/procedurals/ProceduralSceneFile.h
    src/engine/packages/procedurals/ProceduralSceneFile.cpp
    src/engine/packages/procedurals/ProceduralTrust.h
    src/engine/packages/procedurals/ProceduralTrust.cpp
    src/engine/packages/animations/AnimationCatalog.h
    src/engine/packages/animations/AnimationCatalog.cpp
    src/engine/packages/animations/AnimationPackageLoader.h
    src/engine/packages/animations/AnimationPackageLoader.cpp
    src/engine/packages/transitions/TransitionCatalog.h
    src/engine/packages/transitions/TransitionCatalog.cpp
    src/engine/packages/transitions/TransitionPackageLoader.h
    src/engine/packages/transitions/TransitionPackageLoader.cpp
    src/engine/packages/GpuPackageParse.h
    src/engine/packages/GpuPackageParse.cpp
    src/engine/packages/PackageThumbnails.h
    src/engine/packages/PackageThumbnails.cpp
    src/engine/gpu/effects/GpuEffectDefinition.h
    src/engine/compositor/GpuCompositor.h
    src/engine/compositor/GpuCompositor.cpp
    src/engine/compositor/LensPass.h
    src/engine/compositor/LensPass.cpp
    src/engine/EngineTuning.h
    src/engine/gpu/GlRuntime.h
    src/engine/gpu/GlRuntime.cpp
    src/engine/gpu/device/GpuStatus.h
    src/engine/gpu/device/GpuStatus.cpp
    src/engine/decode/hw/VaapiZeroCopy.h
    src/engine/gpu/effects/FrameHistory.h
    src/engine/gpu/effects/FrameHistory.cpp
    src/engine/gpu/effects/GpuEffectExecutor.h
    src/engine/gpu/effects/GpuEffectExecutor.cpp
    src/engine/gpu/effects/LookupTextures.h
    src/engine/gpu/effects/LookupTextures.cpp
    src/engine/color/CubeLut.h
    src/engine/color/CubeLut.cpp
    src/engine/color/ScopeAnalysis.h
    src/engine/color/ScopeAnalysis.cpp
    src/engine/compositor/FrameCompositor.h
    src/engine/compositor/ScriptedText.h
    src/engine/compositor/ScriptedText.cpp
    src/engine/compositor/FrameCompositor.cpp
    src/engine/compositor/SourceFrameCrop.h
    src/engine/compositor/SourceFrameCrop.cpp
    src/engine/compositor/layers/MaskApplier.h
    src/engine/compositor/layers/MaskApplier.cpp
    src/engine/packages/audio/AudioEffectCatalog.h
    src/engine/packages/audio/AudioEffectCatalog.cpp
    src/engine/packages/effects/EffectTemplateCatalog.h
    src/engine/packages/effects/EffectTemplateCatalog.cpp
    src/engine/packages/looks/LookCatalog.h
    src/engine/packages/looks/LookCatalog.cpp
    src/engine/packages/looks/LookImport.h
    src/engine/packages/looks/LookImport.cpp
    src/engine/audio/AudioMixer.h
    src/engine/audio/AudioMixer.cpp
    src/engine/audio/AudioSpectrumTap.h
    src/engine/audio/AudioSpectrumTap.cpp
    src/engine/ml/speech/transcription/WhisperTokenizer.h
    src/engine/ml/speech/transcription/WhisperTokenizer.cpp
    src/engine/ml/speech/transcription/WhisperTranscriber.h
    src/engine/ml/speech/transcription/WhisperTranscriber.cpp
    src/engine/ml/speech/tts/ChatterboxTokenizer.h
    src/engine/ml/speech/tts/ChatterboxTokenizer.cpp
    src/engine/ml/speech/tts/ChatterboxTts.h
    src/engine/ml/speech/tts/ChatterboxTts.cpp
    src/engine/ml/runtime/OrtSupport.h
    src/engine/ml/runtime/OrtRuntime.h
    src/engine/ml/runtime/OrtRuntime.cpp
    src/engine/ml/llm/LlamaServer.h
    src/engine/ml/llm/LlamaServer.cpp
    src/engine/render2d/pdf/PdfClipRenderer.h
    src/engine/render2d/pdf/PdfClipRenderer.cpp
    src/engine/render2d/pdf/PdfiumRuntime.h
    src/engine/render2d/pdf/PdfiumRuntime.cpp
    src/engine/ml/vision/segmentation/Sam2Segmenter.h
    src/engine/ml/vision/segmentation/Sam2Segmenter.cpp
    src/engine/ml/vision/segmentation/RvmMatter.h
    src/engine/ml/vision/segmentation/RvmMatter.cpp
    src/engine/tracking/MotionTracking.h
    src/engine/tracking/MotionTracking.cpp
    src/engine/ml/vision/depth/VdaDepth.h
    src/engine/ml/vision/depth/VdaDepth.cpp
    src/engine/ml/vision/Restorer.h
    src/engine/ml/vision/Restorer.cpp
    src/engine/ml/vision/depth/DepthSidecar.h
    src/engine/ml/vision/depth/DepthSidecar.cpp
    src/engine/encode/bake/BakeFile.h
    src/engine/encode/bake/BakeFile.cpp
    src/engine/encode/bake/BakeWriter.h
    src/engine/encode/bake/BakeWriter.cpp
    src/engine/encode/bake/BakeReader.h
    src/engine/encode/bake/BakeReader.cpp
    src/engine/face/tracking/FaceLandmarker.h
    src/engine/face/tracking/FaceLandmarker.cpp
    src/engine/face/tracking/FaceTrack.h
    src/engine/face/tracking/FaceTrack.cpp
    src/engine/face/tracking/FaceMask.h
    src/engine/face/tracking/FaceMask.cpp
    src/engine/face/props/FaceModelTransform.h
    src/engine/face/props/FaceModelTransform.cpp
    src/engine/render3d/models/ModelAnimation.h
    src/engine/render3d/models/ModelAnimation.cpp
    src/engine/render3d/scene/ClipTransform3d.h
    src/engine/render3d/scene/ClipTransform3d.cpp
    src/engine/render3d/scene/SceneCamera3d.h
    src/engine/render3d/scene/SceneCamera3d.cpp
    src/engine/render3d/scene/SceneLights.h
    src/engine/render3d/scene/SceneLights.cpp
    src/engine/render3d/scene/EnvironmentMap.h
    src/engine/render3d/scene/EnvironmentMap.cpp
    src/engine/render3d/scene/GlSceneLights.h
    src/engine/render3d/scene/GlSceneLights.cpp
    src/engine/render3d/scene/ShadowMaps.h
    src/engine/render3d/scene/ShadowMaps.cpp
    src/engine/render3d/scene/SceneShadowAtlas.h
    src/engine/render3d/scene/SceneShadowAtlas.cpp
    src/engine/compositor/PreviewSnap.h
    src/engine/render3d/scene/EditorView3d.h
    src/engine/render3d/scene/EditorView3d.cpp
    src/engine/render3d/editor/EditorOverlay.h
    src/engine/render3d/editor/EditorOverlay.cpp
    src/engine/render3d/DepthRelief.h
    src/engine/render3d/DepthRelief.cpp
    src/engine/render3d/editor/GlEditorOverlay.h
    src/engine/render3d/editor/GlEditorOverlay.cpp
    src/engine/compositor/PreviewSnap.cpp
    src/engine/compositor/layers/TransformLayer.h
    src/engine/compositor/layers/TransformLayer.cpp
    src/engine/render3d/editor/ClipGizmo.h
    src/engine/render3d/editor/ClipGizmo.cpp
    src/engine/render3d/models/ModelClipTransform.h
    src/engine/render3d/models/ModelClipTransform.cpp
    src/engine/render3d/models/ModelClipRenderer.h
    src/engine/render3d/models/ModelClipRenderer.cpp
    src/engine/face/tracking/FaceMesh.h
    src/engine/face/tracking/FaceMesh.cpp
    src/engine/face/tracking/Face111.h
    src/engine/face/tracking/Face111.cpp
    src/engine/render3d/models/ModelAsset.h
    src/engine/render3d/models/ModelAsset.cpp
    src/engine/render3d/splats/SplatAsset.h
    src/engine/render3d/splats/SplatAsset.cpp
    src/engine/face/swap/GlFaceSwapRenderer.h
    src/engine/face/swap/GlFaceSwapRenderer.cpp
    src/engine/render3d/models/GlModelRenderer.h
    src/engine/render3d/models/GlModelRenderer.cpp
    src/engine/render3d/procedural/ProceduralRequest.h
    src/engine/render3d/procedural/ProceduralClipRenderer.h
    src/engine/render3d/procedural/ProceduralClipRenderer.cpp
    src/engine/render3d/procedural/ProceduralTrace.h
    src/engine/render3d/procedural/ProceduralTrace.cpp
    src/engine/render3d/procedural/GlProceduralRenderer.h
    src/engine/render3d/procedural/GlProceduralRenderer.cpp
    src/engine/render3d/procedural/GlProceduralTargets.h
    src/engine/render3d/procedural/GlProceduralTargets.cpp
    src/engine/render3d/splats/GlSplatRenderer.h
    src/engine/render3d/splats/GlSplatRenderer.cpp
    src/engine/face/swap/FaceSwapSource.h
    src/engine/face/swap/FaceSwapSource.cpp
    src/engine/face/props/FacePropCatalog.h
    src/engine/face/props/FacePropCatalog.cpp
    src/engine/face/props/FacePropImport.h
    src/engine/face/props/FacePropImport.cpp
    src/engine/ml/speech/DeepFilterDenoiser.h
    src/engine/ml/speech/DeepFilterDenoiser.cpp
    src/engine/ml/audio/AstClassifier.h
    src/engine/ml/audio/AstClassifier.cpp
    src/engine/ml/audio/BeatThis.h
    src/engine/ml/audio/BeatThis.cpp
    src/engine/ml/audio/AudioTagging.h
    src/engine/ml/audio/AudioTagging.cpp
    src/engine/ml/audio/ClapTagger.h
    src/engine/ml/audio/ClapTagger.cpp
    src/engine/ml/audio/StemSeparator.h
    src/engine/ml/audio/StemSeparator.cpp
    src/engine/ml/audio/SeparateStems.h
    src/engine/ml/audio/SeparateStems.cpp
    src/engine/ml/speech/DenoiseAudio.h
    src/engine/ml/speech/DenoiseAudio.cpp
    src/engine/encode/writers/MatteWriter.h
    src/engine/encode/writers/MatteWriter.cpp
    src/engine/encode/proxies/ProxyNaming.h
    src/engine/encode/proxies/ProxyNaming.cpp
    src/engine/capture/SystemAudioSource.h
    src/engine/capture/SystemAudioSource.cpp
    src/engine/capture/CaptureDevices.h
    src/engine/capture/CaptureDevices.cpp
    src/engine/capture/CameraCaptureSource.h
    src/engine/capture/CameraCaptureSource.cpp
    src/engine/capture/CameraInput.h
    src/engine/capture/ScreenCaptureSource.h
    src/engine/capture/ScreenCaptureSource.cpp
    src/engine/capture/CaptureWriter.h
    src/engine/capture/CaptureWriter.cpp
    src/engine/capture/CaptureRequest.h
    src/engine/capture/CaptureRequest.cpp
    src/engine/capture/RecordingLocation.h
    src/engine/capture/RecordingLocation.cpp
    src/engine/encode/proxies/ProxyLocation.h
    src/engine/encode/proxies/ProxyLocation.cpp
    src/engine/encode/proxies/ReverseProxyCache.h
    src/engine/encode/proxies/ReverseProxyCache.cpp
    src/engine/encode/proxies/ReverseRenderer.h
    src/engine/encode/proxies/ReverseRenderer.cpp
    src/engine/encode/proxies/ProxyEncoder.h
    src/engine/encode/proxies/ProxyEncoder.cpp
    src/engine/encode/proxies/PreviewProxyRenderer.h
    src/engine/encode/proxies/PreviewProxyRenderer.cpp
    src/engine/encode/MediaEditor.h
    src/engine/encode/MediaEditor.cpp
    src/engine/repair/RepairTypes.h
    src/engine/repair/RepairFile.h
    src/engine/repair/RepairFile.cpp
    src/engine/repair/IsoBmffWalker.h
    src/engine/repair/IsoBmffWalker.cpp
    src/engine/repair/QuickHealth.h
    src/engine/repair/QuickHealth.cpp
    src/engine/repair/NalCarver.h
    src/engine/repair/NalCarver.cpp
    src/engine/repair/ParameterSets.h
    src/engine/repair/ParameterSets.cpp
    src/engine/repair/CarvedDecoder.h
    src/engine/repair/CarvedDecoder.cpp
    src/engine/repair/DecodeScan.h
    src/engine/repair/DecodeScan.cpp
    src/engine/repair/RepairScan.h
    src/engine/repair/RepairScan.cpp
    src/engine/repair/RepairExport.h
    src/engine/repair/RepairExport.cpp
    src/engine/encode/writers/AudioFileWriter.h
    src/engine/encode/writers/AudioFileWriter.cpp
    src/engine/audio/AudioRecorder.h
    src/engine/audio/AudioRecorder.cpp
    src/engine/ml/speech/SpeechAudio.h
    src/engine/ml/speech/SpeechAudio.cpp
    src/engine/ml/speech/transcription/SileroVad.h
    src/engine/ml/speech/transcription/SileroVad.cpp
    src/engine/ml/speech/transcription/CtcAligner.h
    src/engine/ml/speech/transcription/CtcAligner.cpp
    src/engine/ml/speech/transcription/LocalTranscription.h
    src/engine/ml/speech/transcription/LocalTranscription.cpp
    src/engine/ml/speech/diarization/KaldiFbank.h
    src/engine/ml/speech/diarization/KaldiFbank.cpp
    src/engine/ml/speech/diarization/SpeakerDiarizer.h
    src/engine/ml/speech/diarization/SpeakerDiarizer.cpp
    src/engine/project/ProjectBundle.h
    src/engine/project/ProjectBundle.cpp
    src/engine/project/ProjectDependencies.h
    src/engine/project/ProjectDependencies.cpp
    src/engine/projdir/ProjectLsp.h
    src/engine/projdir/ProjectLsp.cpp
    src/engine/projdir/ProjectScripts.h
    src/engine/projdir/ProjectScripts.cpp
    src/engine/projdir/ProjectTemplate.h
    src/engine/projdir/ProjectTemplate.cpp
    src/engine/projdir/ProjectFolderLint.h
    src/engine/projdir/ProjectFolderLint.cpp
    src/engine/projdir/ProjectGuide.h
    src/engine/projdir/ProjectGuide.cpp
    src/engine/gpu/device/GpuPreference.h
    src/engine/gpu/device/GpuPreference.cpp
    src/engine/gpu/device/GpuDevice.h
    src/engine/gpu/device/GpuDevice.cpp
)
target_include_directories(driftengine PUBLIC src)
# cgltf is PRIVATE: ModelAsset.h exposes no cgltf type, so nothing outside ModelAsset.cpp includes it.
target_include_directories(driftengine SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/cgltf)
# earcut is PRIVATE for the same reason: TextMesh.h exposes no earcut type.
target_include_directories(driftengine SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/earcut)
target_link_libraries(driftengine PUBLIC Qt6::Core Qt6::Gui Qt6::OpenGL Qt6::Multimedia FFmpeg::FFmpeg driftcore
    driftaudiodsp driftprocedural onnxruntime::headers)
target_link_libraries(driftengine PRIVATE ${DRIFT_ZSTD_TARGET} OpenSSL::Crypto ${CMAKE_DL_LIBS})
# LlamaServer talks HTTP to its own child process on loopback; nothing else in the engine needs it.
find_package(Qt6 REQUIRED COMPONENTS Network)
target_link_libraries(driftengine PRIVATE Qt6::Network)

# Linux screen recording goes through xdg-desktop-portal's ScreenCast interface (D-Bus) and reads
# the frames from PipeWire. There is no alternative on a Wayland session: Qt's own QScreenCapture
# has no Wayland path and silently delivers nothing there. Optional, because a build without
# PipeWire development files is still a working editor — it just cannot record the screen, which
# makeScreenCaptureSource reports by returning null.
option(DRIFT_WITH_PORTAL_CAPTURE "Linux screen recording via xdg-desktop-portal and PipeWire" ON)
if(UNIX AND NOT APPLE AND NOT ANDROID AND DRIFT_WITH_PORTAL_CAPTURE)
    find_package(Qt6 COMPONENTS DBus QUIET)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(PipeWire QUIET IMPORTED_TARGET libpipewire-0.3)
    endif()
    if(Qt6DBus_FOUND AND TARGET PkgConfig::PipeWire)
        target_sources(driftengine PRIVATE
            src/engine/capture/PortalScreenCapture.h
            src/engine/capture/PortalScreenCapture.cpp
            src/engine/capture/PipeWireAudioSource.h
            src/engine/capture/PipeWireAudioSource.cpp)
        target_link_libraries(driftengine PRIVATE Qt6::DBus PkgConfig::PipeWire)
        target_compile_definitions(driftengine PRIVATE DRIFT_WITH_PORTAL_CAPTURE)
        message(STATUS "Screen recording: xdg-desktop-portal + PipeWire ${PipeWire_VERSION}")
    else()
        message(STATUS "Screen recording: disabled (needs Qt6 DBus and libpipewire-0.3)")
    endif()
endif()
if(APPLE AND CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    # avfoundation cannot list cameras, so they are enumerated with AVFoundation itself. OBJCXX is
    # enabled here as well as for the window backdrop below, because that comes after this target.
    enable_language(OBJCXX)
    set_target_properties(driftengine PROPERTIES OBJCXX_STANDARD 23 OBJCXX_STANDARD_REQUIRED ON)
    target_sources(driftengine PRIVATE src/engine/capture/CameraInput_mac.mm)
    target_link_libraries(driftengine PRIVATE "-framework AVFoundation" "-framework Foundation")
endif()
if(WIN32)
    # Hybrid-graphics laptops: D3D11VA -> OpenGL preview interop, and DXGI adapter enumeration for
    # the GPU preference and for opening D3D11VA on the GPU that renders.
    target_sources(driftengine PRIVATE
        src/engine/decode/hw/D3d11GlInterop.h
        src/engine/decode/hw/D3d11GlInterop.cpp
    )
    target_link_libraries(driftengine PRIVATE d3d11 dxgi d3dcompiler opengl32)
endif()
target_compile_definitions(driftengine PRIVATE DRIFT_VERSION="${DRIFT_VERSION_STRING}")

if(WITH_BGREMOVAL)
    target_include_directories(driftengine PRIVATE ${OpenCV_INCLUDE_DIRS})
    target_link_libraries(driftengine PRIVATE ${OpenCV_LIBS})
    target_compile_definitions(driftengine PUBLIC DRIFT_WITH_BGREMOVAL)
endif()

if(DRIFT_WITH_SKIA)
    find_package(Skia REQUIRED)
    target_sources(driftengine PRIVATE
        src/engine/render2d/skia/SkiaRuntime.h
        src/engine/render2d/skia/SkiaRuntime.cpp
        src/engine/render2d/skia/SkiaPath.h
        src/engine/render2d/skia/SkiaPath.cpp
        src/engine/render2d/skia/SkiaShading.h
        src/engine/render2d/skia/SkiaShading.cpp
        src/engine/render2d/shapes/SkiaShapePainter.h
        src/engine/render2d/shapes/SkiaShapePainter.cpp
        src/engine/render2d/generators/SkiaGeneratorPainter.h
        src/engine/render2d/generators/SkiaGeneratorPainter.cpp
        src/engine/render2d/text/fonts/SkiaFonts.h
        src/engine/render2d/text/fonts/SkiaFonts.cpp
        src/engine/render2d/text/fonts/SkiaFontCollection.h
        src/engine/render2d/text/fonts/SkiaFontCollection.cpp
        src/engine/render2d/vector/SkiaVectorResources.h
        src/engine/render2d/vector/SkiaVectorResources.cpp
        src/engine/render2d/vector/SkiaVectorObservers.h
        src/engine/render2d/vector/SkiaVectorObservers.cpp
        src/engine/render2d/text/SkiaTextPainter.h
        src/engine/render2d/text/SkiaTextPainter.cpp
        src/engine/render2d/text/TextPieceMatrices.h
        src/engine/render3d/text/TextMesh.h
        src/engine/render3d/text/TextMesh.cpp
        src/engine/render3d/text/TextSolidDraw.h
        src/engine/render3d/text/TextSolidDraw.cpp
        src/engine/render2d/text/SkiaTextEffects.h
        src/engine/render2d/text/SkiaTextEffects.cpp
    )
    # build-skia.sh compiles Skia with RTTI (see the extra_cflags_cc note there), so Drift classes
    # may subclass Skia interfaces from any translation unit. vcpkg's port on Windows keeps /GR-,
    # which is harmless: MSVC emits type descriptors as COMDAT wherever they are needed, so a
    # derived class never depends on its base's archive carrying one.
    # PRIVATE: no header outside src/engine/render2d/**/Skia*.h includes Skia (Vector*.cpp do, under
    # DRIFT_WITH_SKIA), so the defines and the include root stay out of the rest of the build.
    target_link_libraries(driftengine PRIVATE Skia::Skia)
    target_compile_definitions(driftengine PUBLIC DRIFT_WITH_SKIA)
    # Qt's `foreach` keyword macro collides with SkTHash::foreach(), which the Skottie headers
    # pull in. Nothing in Drift writes foreach; Q_FOREACH stays available.
    target_compile_definitions(driftengine PRIVATE QT_NO_FOREACH)
endif()

# --- control surfaces --------------------------------------------------------
# Bindings, MIDI, OSC and the phone remote. libremidi is the one dependency: MIT, ALSA sequencer on
# Linux, WinMM on Windows, CoreMIDI on macOS. Android reads MIDI through android.media.midi from
# Java instead (libremidi's Android backend wants API 31, minSdk here is 28) and wasm has no
# transports at all. Like JUCE it is fetched unless DRIFT_LIBREMIDI_DIR points at a source tree,
# which is what an offline build sets.
option(DRIFT_FETCH_LIBREMIDI "Download libremidi when DRIFT_LIBREMIDI_DIR is not set" ON)
set(DRIFT_LIBREMIDI_DIR "" CACHE STRING
    "libremidi source tree, absolute or relative to this file; overrides DRIFT_FETCH_LIBREMIDI")
set(DRIFT_LIBREMIDI_TAG "1f62921ad06ea7cde180d3dd392d24e6b3e07627" CACHE STRING "libremidi tag or commit to fetch when DRIFT_LIBREMIDI_DIR is unset (pinned in third_party/sources.lock)")

if(NOT EMSCRIPTEN AND NOT ANDROID)
    set(LIBREMIDI_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(LIBREMIDI_TESTS OFF CACHE BOOL "" FORCE)
    set(LIBREMIDI_NO_JACK ON CACHE BOOL "" FORCE)
    set(LIBREMIDI_NO_PIPEWIRE ON CACHE BOOL "" FORCE)
    set(LIBREMIDI_NO_NETWORK ON CACHE BOOL "" FORCE)
    set(LIBREMIDI_NO_KEYBOARD ON CACHE BOOL "" FORCE)
    set(LIBREMIDI_NO_UDEV ON CACHE BOOL "" FORCE)
    set(LIBREMIDI_NO_WINUWP ON CACHE BOOL "" FORCE)
    set(LIBREMIDI_NO_WINMIDI ON CACHE BOOL "" FORCE)
    set(LIBREMIDI_NO_BOOST ON CACHE BOOL "" FORCE)
    # libremidi installs its own headers and CMake package; Drift installs neither. Skipping its
    # install rules alone leaves the parent's cmake_install.cmake including a script that was never
    # written, so the directory is also EXCLUDE_FROM_ALL, which drops that include.
    set(CMAKE_SKIP_INSTALL_RULES ON)
    if(DRIFT_LIBREMIDI_DIR)
        if(IS_ABSOLUTE "${DRIFT_LIBREMIDI_DIR}")
            set(_drift_libremidi_dir "${DRIFT_LIBREMIDI_DIR}")
        else()
            set(_drift_libremidi_dir "${CMAKE_CURRENT_SOURCE_DIR}/${DRIFT_LIBREMIDI_DIR}")
        endif()
        if(NOT EXISTS "${_drift_libremidi_dir}/CMakeLists.txt")
            message(FATAL_ERROR
                "DRIFT_LIBREMIDI_DIR=${DRIFT_LIBREMIDI_DIR} does not point at a libremidi source tree "
                "(looked in ${_drift_libremidi_dir}).")
        endif()
        message(STATUS "libremidi: using ${_drift_libremidi_dir}")
        add_subdirectory("${_drift_libremidi_dir}" "${CMAKE_BINARY_DIR}/libremidi-build")
        set_property(DIRECTORY "${_drift_libremidi_dir}" PROPERTY EXCLUDE_FROM_ALL ON)
    elseif(DRIFT_FETCH_LIBREMIDI)
        message(STATUS "libremidi: fetching ${DRIFT_LIBREMIDI_TAG}")
        include(FetchContent)
        drift_pinned_fetch_args(_drift_libremidi_fetch "libremidi@${DRIFT_LIBREMIDI_TAG}")
        FetchContent_Declare(libremidi ${_drift_libremidi_fetch})
        FetchContent_MakeAvailable(libremidi)
        set_property(DIRECTORY "${libremidi_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL ON)
    else()
        message(FATAL_ERROR
            "libremidi not available. Point DRIFT_LIBREMIDI_DIR at a libremidi source tree, "
            "or enable DRIFT_FETCH_LIBREMIDI to download it automatically.")
    endif()
    unset(CMAKE_SKIP_INSTALL_RULES)
endif()

add_library(driftsurfaces ${DRIFT_LIB_TYPE}
    src/app/surfaces/ControlSurfaceManager.h
    src/app/surfaces/SurfaceGadgets.h
    src/app/qmldata/KeyValueEntry.h
    src/app/surfaces/ControlSurfaceManager.cpp
    src/app/surfaces/FaderScale.h
    src/app/surfaces/SurfaceTargets.h
    src/app/surfaces/SurfaceHub.h
    src/app/surfaces/SurfaceHub.cpp
)
target_include_directories(driftsurfaces PUBLIC src)
target_link_libraries(driftsurfaces PUBLIC Qt6::Core)
if(NOT EMSCRIPTEN)
    target_link_libraries(driftsurfaces PUBLIC Qt6::Network)
    target_sources(driftsurfaces PRIVATE
        src/app/surfaces/midi/MidiIo.h
        src/app/surfaces/midi/MidiProtocols.h
        src/app/surfaces/midi/MidiProtocols.cpp
        src/app/surfaces/midi/MidiSurfaceService.h
        src/app/surfaces/midi/MidiSurfaceService.cpp
    )
    target_compile_definitions(driftsurfaces PRIVATE DRIFT_SURFACE_MIDI DRIFT_SURFACE_OSC DRIFT_SURFACE_REMOTE)
    target_sources(driftsurfaces PRIVATE
        src/app/surfaces/osc/OscCodec.h
        src/app/surfaces/osc/OscCodec.cpp
        src/app/surfaces/osc/OscSurfaceService.h
        src/app/surfaces/osc/OscSurfaceService.cpp
        src/app/surfaces/remote/RemoteProtocol.h
        src/app/surfaces/remote/QrCode.h
        src/app/surfaces/remote/QrCode.cpp
        src/app/surfaces/remote/PhoneRemoteServer.h
        src/app/surfaces/remote/PhoneRemoteServer.cpp
        src/app/surfaces/remote/PhoneRemoteClient.h
        src/app/surfaces/remote/PhoneRemoteClient.cpp
    )
    if(ANDROID)
        target_sources(driftsurfaces PRIVATE src/app/surfaces/midi/AndroidMidiIo.cpp)
    else()
        target_sources(driftsurfaces PRIVATE src/app/surfaces/midi/LibremidiIo.cpp)
        target_link_libraries(driftsurfaces PRIVATE libremidi)
    endif()
endif()

# --- application ------------------------------------------------------------
# The app sources the tests also need, compiled once. Files that read the endpoint/version
# defines drift sets (or that carry QML_ELEMENT) stay in drift; the tests compile them once more,
# with their own defines, in drifttestapp (tests/CMakeLists.txt).
add_library(driftapp ${DRIFT_LIB_TYPE})
if(DRIFT_LIB_TYPE STREQUAL "SHARED" AND APPLE)
    # driftapp references AddonManager/MarketTransport/McpProtocol, which live in drift (for the
    # app) and drifttestapp (for tests). macOS two-level namespace rejects unresolved symbols in a
    # dylib unless dynamic_lookup is enabled.
    target_link_options(driftapp PRIVATE "-Wl,-undefined,dynamic_lookup")
endif()
target_include_directories(driftapp PUBLIC src)
# qmltyperegistrar reads the metatypes of linked libraries for the QML_FOREIGN wrappers in
# src/app/QmlForeignTypes.h, src/app/QmlValueTypes.h and src/ui/qmltypes/CoreValueTypes.h.
qt_extract_metatypes(driftcore)
qt_extract_metatypes(driftsurfaces)
qt_extract_metatypes(driftengine)
qt_extract_metatypes(driftapp)
target_link_libraries(driftapp PUBLIC
    Qt6::Quick
    Qt6::Multimedia
    Qt6::Gui
    Qt6::Concurrent
    Qt6::Network
    driftcore
    driftengine
    driftforge
    driftscenegraph
    driftsurfaces
)
if(ANDROID)
    find_package(Qt6 REQUIRED COMPONENTS CorePrivate)
    target_link_libraries(driftapp PUBLIC Qt6::CorePrivate)
endif()

# The ranking has to reproduce rank_bm25's float sums bit for bit; a fused multiply-add would not.
# A source's COMPILE_OPTIONS takes no SHELL: prefix, so the -Xclang pair goes in as a list.
if(DRIFT_NO_FP_CONTRACT)
    string(REPLACE "SHELL:-Xclang " "-Xclang;" _drift_no_fp_contract_src "${DRIFT_NO_FP_CONTRACT}")
    set_source_files_properties(src/app/commandbar/CommandRetriever.cpp PROPERTIES COMPILE_OPTIONS "${_drift_no_fp_contract_src}")
endif()

qt_add_executable(drift
    src/app/main.cpp
    src/app/QmlRunCheck.h
    src/app/QmlRunCheck.cpp
    src/ui/imageproviders/DriftImageProvider.h
    src/ui/imageproviders/DriftImageProvider.cpp
    src/ui/imageproviders/segment/SegmentImageProvider.h
    src/ui/imageproviders/segment/SegmentImageProvider.cpp
    src/ui/imageproviders/clippreview/ClipPreviewImageProvider.h
    src/ui/imageproviders/clippreview/ClipPreviewImageProvider.cpp
    src/app/bin/MediaRepairImageProvider.h
    src/app/bin/MediaRepairImageProvider.cpp
    src/ui/imageproviders/slipframe/SlipFrameImageProvider.h
    src/ui/imageproviders/slipframe/SlipFrameImageProvider.cpp
    src/ui/imageproviders/TextStylePreviewImageProvider.h
    src/ui/imageproviders/TextStylePreviewImageProvider.cpp
    src/ui/imageproviders/ShapePreviewImageProvider.h
    src/ui/imageproviders/ShapePreviewImageProvider.cpp
    src/app/online/addons/AddonEndpoint.h
    src/app/online/addons/AddonManager.h
    src/app/online/addons/AddonManager.cpp
    src/app/online/marketplace/MarketServices.h
    src/app/online/marketplace/MarketServices.cpp
    src/app/online/downloads/DownloadBridges.h
    src/app/online/downloads/DownloadBridges.cpp
    src/core/base/VersionCompare.h
    src/app/online/updates/UpdateChecker.h
    src/app/online/updates/UpdateChecker.cpp
    src/app/online/updates/UpdateAsset.h
    src/app/online/updates/UpdateAsset.cpp
    src/app/StartupSplash.h
    src/app/StartupSplash.cpp
    src/app/editor/sessions/PolylineDraft.h
    src/app/editor/sessions/PolylineDraft.cpp
    src/app/jobs/vision/SegmentationPlan.h
    src/app/mcp/McpDetail.h
    src/app/editor/AppControllerDetail.h
    src/app/editor/EditorState.h
    src/app/editor/LayoutStore.h
    src/app/editor/LayoutStore.cpp
    src/app/editor/WorkspaceStore.h
    src/app/editor/WorkspaceStore.cpp
    src/app/editor/SearchIndex.h
    src/app/editor/SearchIndex.cpp
    src/app/platform/FileDialogs.h
    src/app/platform/LaunchIntent.h
    src/app/platform/FileDialogs.cpp
    src/app/platform/CrashHandler.h
    src/app/crash/CrashBundle.h
    src/app/crash/CrashBundle.cpp
    src/app/crash/CrashMeta.h
    src/app/crash/CrashMeta.cpp
    src/app/crash/CrashReason.h
    src/app/crash/CrashReason.cpp
    src/app/crash/CrashReporter.h
    src/app/crash/CrashReporter.cpp
    src/app/crash/CrashStore.h
    src/app/crash/CrashStore.cpp
    src/app/crash/LogScrubber.h
    src/app/crash/LogScrubber.cpp
    src/app/platform/Haptics.h
    src/app/platform/Haptics.cpp
    src/app/platform/PointerDevices.h
    src/app/platform/PointerDevices.cpp
    src/app/platform/PointerLock.h
    src/app/platform/PointerLock.cpp
    src/app/platform/Gamepad.h
    src/app/platform/Gamepad.cpp
    src/app/platform/GamepadSdl.cpp
    src/app/platform/PlatformDrag.h
    src/app/platform/PlatformDrag.cpp
    src/ui/preview/PreviewItem.h
    src/ui/preview/PreviewItem.cpp
    src/ui/preview/BrushStrokeItem.h
    src/ui/preview/BrushStrokeItem.cpp
    src/ui/preview/ToolCursor.h
    src/ui/preview/ToolCursor.cpp
    src/ui/color/ColorWheelMath.h
    src/ui/color/ColorWheelPad.h
    src/ui/color/ColorWheelPad.cpp
    src/ui/color/CurveEdit.h
    src/ui/color/CurveEdit.cpp
    src/ui/audio/EqCurveItem.h
    src/ui/audio/EqCurveItem.cpp
    src/ui/keyframes/KeyframeDot.h
    src/ui/keyframes/KeyframeDot.cpp
    src/ui/keyframes/KeyframeLanesItem.h
    src/ui/keyframes/KeyframeLanesItem.cpp
    src/ui/keyframes/KeyframeCurvesItem.h
    src/ui/keyframes/KeyframeCurvesItem.cpp
    src/ui/color/CurvePlot.h
    src/ui/color/CurvePlot.cpp
    src/ui/preview/TrackerOverlayItem.h
    src/ui/preview/TrackerOverlayItem.cpp
    src/ui/preview/TrackerOverlayMath.h
    src/ui/preview/ConfidenceStripItem.h
    src/ui/preview/ConfidenceStripItem.cpp
    src/ui/repair/BlockMapItem.h
    src/ui/repair/BlockMapItem.cpp
)
target_sources(driftapp PRIVATE
    src/ui/manip/ManipModifiers.h
    src/ui/manip/SnapService.h
    src/ui/manip/SnapService.cpp
    src/ui/manip/DragSession.h
    src/ui/manip/DragSession.cpp
    src/ui/manip/PathEditCore.h
    src/ui/manip/PathEditCore.cpp
    src/ui/manip/ClipFrameMapper.h
    src/ui/manip/ClipFrameMapper.cpp
    src/ui/manip/StrokeSmoother.h
    src/ui/manip/StrokeSmoother.cpp
    src/ui/manip/ManipQml.h
    src/ui/manip/ManipQml.cpp
    src/ui/manip/CurveGraphModel.h
    src/ui/manip/CurveGraphModel.cpp
    src/ui/imageproviders/segment/SegmentImageStore.h
    src/ui/imageproviders/segment/SegmentImageStore.cpp
    src/playback/preview/ClipPreviewImageStore.h
    src/playback/preview/ClipPreviewImageStore.cpp
    src/ui/imageproviders/slipframe/SlipFrameUrl.h
    src/ui/imageproviders/slipframe/SlipFrameUrl.cpp
    src/ui/imageproviders/multicam/MulticamImageProvider.h
    src/ui/imageproviders/multicam/MulticamImageProvider.cpp
    src/ui/imageproviders/multicam/MulticamImageStore.h
    src/ui/imageproviders/multicam/MulticamImageStore.cpp
    src/ui/imageproviders/color/ColorImageProvider.h
    src/ui/imageproviders/color/ColorImageProvider.cpp
    src/app/color/LookThumbnailService.h
    src/app/color/ColorController.cpp
    src/app/color/ColorController.h
    src/app/color/ScopesController.h
    src/app/color/ScopesController.cpp
    src/app/color/LookThumbnailService.cpp
    src/app/editor/BlendPreviewController.h
    src/app/editor/BlendPreviewController.cpp
    src/app/online/addons/AddonCatalog.cpp
    src/app/jobs/JobRegistry.h
    src/app/jobs/JobRegistry.cpp
    src/app/online/CloudProviders.h
    src/app/online/CloudProviders.cpp
    src/app/online/marketplace/MarketplaceManifest.h
    src/app/online/marketplace/MarketplaceManifest.cpp
    src/app/online/marketplace/MarketItem.h
    src/app/online/marketplace/MarketItem.cpp
    src/app/online/market/MarketEndpoint.h
    src/app/online/market/MarketIdentity.h
    src/app/online/market/MarketIdentity.cpp
    src/app/online/marketplace/MarketTransport.h
    src/app/online/marketplace/MarketTransport.cpp
    src/app/online/marketplace/MarketInstall.h
    src/app/online/marketplace/MarketInstall.cpp
    src/app/online/marketplace/StockInstaller.h
    src/app/online/marketplace/StockInstaller.cpp
    src/app/online/marketplace/CommunityInstaller.h
    src/app/online/marketplace/CommunityInstaller.cpp
    src/app/online/marketplace/MarketInstallRouter.h
    src/app/online/marketplace/MarketInstallRouter.cpp
    src/app/online/downloads/DownloadCenter.h
    src/app/online/downloads/DownloadCenter.cpp
    src/app/online/assets/DriftAssetStore.h
    src/app/online/assets/DriftAssetStore.cpp
    src/app/online/assets/SfxLibrary.h
    src/app/online/assets/SfxLibrary.cpp
    src/app/editor/AppController.h
    src/app/editor/GuideViews.h
    src/app/editor/EffectCatalogViews.h
    src/app/editor/EffectViews.h
    src/app/editor/TimelineViews.h
    src/app/editor/AssetDropViews.h
    src/app/editor/WaveformChannelPeaks.h
    src/app/editor/AppController.cpp
    src/app/editor/TextCatalogViews.h
    src/app/editor/TextStyleViews.h
    src/app/editor/CameraState.h
    src/app/editor/LightViews.h
    src/app/editor/appcontroller/AppControllerInternal.h
    src/app/editor/appcontroller/AppControllerClipModel.cpp
    src/app/editor/appcontroller/AppControllerInternal.cpp
    src/app/editor/appcontroller/AppControllerTimeline.cpp
    src/app/editor/appcontroller/AppControllerSubtitleMulticam.cpp
    src/app/editor/appcontroller/AppControllerAdjustments.cpp
    src/app/editor/appcontroller/AppControllerClipProps.cpp
    src/app/editor/appcontroller/AppControllerComposite.cpp
    src/app/editor/appcontroller/AppControllerLights.cpp
    src/app/editor/appcontroller/AppControllerVector.cpp
    src/app/editor/appcontroller/AppControllerShapeEdit.cpp
    src/app/editor/appcontroller/AppControllerKeyframes.cpp
    src/app/editor/appcontroller/AppControllerEffects.cpp
    src/app/editor/appcontroller/AppControllerTracks.cpp
    src/app/editor/appcontroller/AppControllerRhythm.cpp
    src/app/editor/appcontroller/AppControllerTitleTemplates.cpp
    src/app/editor/keymap/Keymap.h
    src/app/editor/keymap/Keymap.cpp
    src/app/editor/keymap/KeymapCatalog.h
    src/app/editor/keymap/KeymapCatalog.cpp
    src/app/editor/keymap/KeymapPresets.h
    src/app/editor/keymap/KeymapPresets.cpp
    src/app/editor/appcontroller/AppControllerProject.cpp
    src/app/editor/appcontroller/AppControllerTextLayers.cpp
    src/app/mcp/AgentImageLog.h
    src/app/mcp/ToolLogEntry.h
    src/app/mcp/AudioResultViews.h
    src/app/mcp/AgentImageLog.cpp
    src/app/mcp/McpController.h
    src/app/mcp/McpController.cpp
    src/app/editor/PreferencesController.h
    src/app/editor/LoudnessOutcome.h
    src/app/editor/PreferencesController.cpp
    src/app/GraphicsApiChoice.h
    src/app/GraphicsApiChoice.cpp
    src/app/editor/InterchangeController.h
    src/app/editor/InterchangeController.cpp
    src/app/editor/ProjectFileController.h
    src/app/editor/ProjectFileController.cpp
    src/app/editor/ProjectLiveness.h
    src/app/editor/ProjectLiveness.cpp
    src/app/editor/StorageController.h
    src/app/editor/StorageController.cpp
    src/app/editor/StorageValues.h
    src/app/editor/ProjectPackages.h
    src/app/editor/ProjectPackages.cpp
    src/app/editor/RecoveryStore.h
    src/app/editor/RecoveryStore.cpp
    src/app/editor/BackupStore.h
    src/app/editor/BackupStore.cpp
    src/app/editor/ProjectFolderController.h
    src/app/editor/ProjectFolderController.cpp
    src/app/bin/AssetPreviewController.h
    src/app/bin/AssetPreviewController.cpp
    src/app/editor/sessions/SpeedCurveController.h
    src/app/editor/sessions/SpeedCurveController.cpp
    src/app/editor/sessions/CurveEditorController.h
    src/app/editor/sessions/CurveEditorController.cpp
    src/app/editor/sessions/KeyframeController.h
    src/app/editor/sessions/KeyframeController.cpp
    src/app/editor/sessions/KeyframePointView.h
    src/app/editor/sessions/KeyframeViews.h
    src/app/editor/sessions/EqCurveModel.h
    src/app/editor/sessions/EqCurveModel.cpp
    src/app/editor/sessions/KeyframeRows.h
    src/app/editor/sessions/KeyframeRows.cpp
    src/app/editor/sessions/KeyframeRowsModel.h
    src/app/editor/sessions/KeyframeRowsModel.cpp
    src/app/editor/sessions/KeyframeCurves.h
    src/app/editor/sessions/KeyframeCurves.cpp
    src/app/editor/sessions/KeyframeCurvesModel.h
    src/app/editor/sessions/KeyframeCurvesModel.cpp
    src/app/editor/sessions/KeyframeInteraction.h
    src/app/editor/sessions/KeyframeInteraction.cpp
    src/app/editor/sessions/KeyframeInteractionBinding.cpp
    src/app/editor/sessions/KeyframeSelection.h
    src/app/editor/sessions/KeyframeSelection.cpp
    src/app/editor/sessions/KeyframeTimeView.h
    src/app/editor/sessions/KeyframeTimeView.cpp
    src/app/editor/sessions/MaskEditSession.h
    src/app/editor/sessions/MaskEditSession.cpp
    src/app/editor/sessions/PathEditSession.h
    src/app/editor/sessions/PathEditSession.cpp
    src/app/editor/sessions/MaskStackModel.h
    src/app/editor/sessions/MaskStackModel.cpp
    src/app/editor/sessions/MaskingController.h
    src/app/editor/sessions/MaskSelection.h
    src/app/editor/sessions/MaskSelection.cpp
    src/app/editor/sessions/MaskingController.cpp
    src/app/editor/sessions/SubtitleController.h
    src/app/editor/sessions/SubtitleController.cpp
    src/app/editor/sessions/CaptionStyleController.h
    src/app/editor/sessions/CaptionStyleController.cpp
    src/app/editor/sessions/TeleprompterController.h
    src/app/editor/sessions/TeleprompterController.cpp
    src/app/editor/sessions/SubtitleCueModel.h
    src/app/editor/sessions/SubtitleCueModel.cpp
    src/app/editor/sessions/SubtitleCueFilterModel.h
    src/app/editor/sessions/SubtitleCueFilterModel.cpp
    src/app/jobs/vision/SegmentationController.h
    src/app/jobs/vision/SegmentationController.cpp
    src/app/jobs/vision/SceneDetectController.h
    src/app/jobs/vision/SceneDetectController.cpp
    src/app/jobs/vision/SceneValues.h
    src/app/jobs/vision/DepthController.h
    src/app/jobs/vision/DepthController.cpp
    src/app/jobs/render/BakeController.h
    src/app/jobs/render/BakeController.cpp
    src/app/jobs/render/BakeFingerprint.h
    src/app/jobs/render/BakeValues.h
    src/app/jobs/render/BakeFingerprint.cpp
    src/app/jobs/capture/CaptureController.h
    src/app/jobs/capture/CaptureController.cpp
    src/app/jobs/audio/DenoiseController.h
    src/app/jobs/audio/DenoiseController.cpp
    src/app/jobs/audio/VoiceIsolationController.h
    src/app/jobs/audio/VoiceIsolationController.cpp
    src/app/jobs/audio/AudioAlignController.h
    src/app/jobs/audio/DuckValues.h
    src/app/jobs/audio/AudioAlignController.cpp
    src/app/jobs/audio/EqualizerController.h
    src/app/jobs/audio/EqualizerController.cpp
    src/app/jobs/vision/RestoreController.h
    src/app/jobs/vision/RestoreController.cpp
    src/app/jobs/vision/FaceTrackingController.h
    src/app/jobs/vision/FaceTrackingController.cpp
    src/app/jobs/vision/StabilizeController.h
    src/app/jobs/vision/StabilizeController.cpp
    src/app/jobs/vision/TrackingController.h
    src/app/jobs/vision/TrackingController.cpp
    src/app/jobs/vision/TrackingValues.h
    src/app/jobs/vision/TrackerListModel.h
    src/app/jobs/vision/TrackerListModel.cpp
    src/app/bin/MediaBinController.h
    src/app/bin/MediaBinController.cpp
    src/app/bin/SourceLabController.h
    src/app/bin/SourceLabController.cpp
    src/app/bin/MediaRepairController.h
    src/app/bin/MediaRepairController.cpp
    src/app/bin/MediaRepairFileModel.h
    src/app/bin/MediaRepairFileModel.cpp
    src/app/bin/MediaRepairFrameStore.h
    src/app/bin/MediaRepairFrameStore.cpp
    src/app/bin/MediaRepairViews.h
    src/app/jobs/audio/TtsController.h
    src/app/jobs/audio/TtsController.cpp
    src/app/jobs/audio/VoiceLibrary.h
    src/app/jobs/audio/VoiceLibrary.cpp
    src/app/bin/AssetKindFilterModel.h
    src/app/bin/AssetKindFilterModel.cpp
    src/app/bin/AssetLibrary.h
    src/app/bin/AssetLibrary.cpp
    src/app/bin/AssetView.h
    src/app/bin/ImageSequenceView.h
    src/app/bin/MediaBinHealth.h
    src/app/bin/BinFolderListModel.h
    src/app/bin/BinFolderListModel.cpp
    src/app/editor/TimelineClipsModel.h
    src/app/editor/TimelineClipsModel.cpp
    src/playback/PlaybackEngine.h
    src/playback/PlaybackEngine.cpp
    src/playback/PlaybackClock.h
    src/playback/PlaybackClock.cpp
    src/playback/AudioOutputChannel.h
    src/playback/AudioOutputChannel.cpp
    src/playback/AudioScrubGrain.h
    src/playback/AudioScrubGrain.cpp
    src/playback/preview/ClipPreviewPlayer.h
    src/playback/preview/ClipPreviewPlayer.cpp
    src/playback/preview/PreviewMediaEngine.h
    src/playback/preview/PreviewMediaEngine.cpp
    src/playback/preview/PreviewMediaFetcher.h
    src/playback/preview/PreviewMediaFetcher.cpp
    src/playback/preview/PreviewMediaFrame.h
    src/ui/preview/PreviewMediaPlayer.h
    src/ui/preview/PreviewMediaPlayer.cpp
    src/ui/preview/PreviewVideoOutput.h
    src/ui/preview/PreviewVideoOutput.cpp
    src/playback/preview/CompositorService.h
    src/playback/preview/CompositorService.cpp
    src/playback/stats/PlaybackStats.h
    src/playback/stats/PlaybackStats.cpp
    src/playback/stats/PlaybackDiagnostics.h
    src/playback/stats/PlaybackDiagnostics.cpp
    src/playback/stats/PerfLog.h
    src/playback/stats/PerfLog.cpp
    src/ui/preview/Outliner3dModel.h
    src/ui/preview/Outliner3dModel.cpp
    src/ui/preview/PreviewBox.h
    src/ui/preview/PreviewController.h
    src/ui/preview/PreviewController.cpp
    src/ui/timeline/ClipThumbnailStore.h
    src/ui/timeline/ClipThumbnailStore.cpp
    src/ui/timeline/TimelineLayout.h
    src/ui/timeline/TimelineLayout.cpp
    src/ui/timeline/TimelineCursors.h
    src/ui/timeline/TimelineCursors.cpp
    src/ui/timeline/TimelineTrackItem.h
    src/ui/timeline/TimelineTrackItem.cpp
    src/ui/timeline/TimelineViewState.h
    src/ui/timeline/TimelineViewState.cpp
)

# The MCP server itself ships everywhere. On Android it listens on loopback like it does on
# desktop, and an agent reaches it through `adb forward` — which is what makes the phone build
# drivable by tooling instead of by blind coordinate taps.
target_sources(drift PRIVATE
    src/app/mcp/protocol/McpProtocol.h
    src/app/mcp/protocol/McpProtocol.cpp
    src/app/mcp/protocol/McpJson.h
)
target_sources(driftapp PRIVATE
    src/app/surfaces/EditorSurfaceTargets.h
    src/app/surfaces/EditorSurfaceTargets.cpp
    src/app/commandbar/CommandBarController.h
    src/app/commandbar/CommandBarController.cpp
    src/app/commandbar/CommandCatalog.h
    src/app/commandbar/CommandCatalog.cpp
    src/app/commandbar/CommandPrompt.h
    src/app/commandbar/CommandPrompt.cpp
    src/app/commandbar/CommandRetriever.h
    src/app/commandbar/CommandRetriever.cpp
    src/app/mcp/protocol/McpSession.h
    src/app/mcp/protocol/McpSession.cpp
    src/app/platform/RunningInstances.h
    src/app/platform/RunningInstances.cpp
    src/app/platform/ProcessMemory.h
    src/app/platform/ProcessMemory.cpp
    src/app/mcp/tools/McpCatalog.h
    src/app/mcp/tools/McpCatalog.cpp
    src/app/mcp/tools/McpDispatcher.h
    src/app/mcp/tools/McpDispatcher.cpp
    src/app/mcp/tools/McpDispatcherExtended.cpp
    src/app/mcp/args/McpArgs.h
    src/app/mcp/args/McpOpRegistry.h
    src/app/mcp/args/McpOpRegistry.cpp
    src/app/mcp/args/McpOpThunk.h
    src/app/mcp/args/AiArgs.h
    src/app/mcp/args/AiOps.cpp
    src/app/mcp/args/AudioArgs.h
    src/app/mcp/args/AudioOps.cpp
    src/app/mcp/args/CanvasArgs.h
    src/app/mcp/args/CanvasOps.cpp
    src/app/mcp/args/EffectsArgs.h
    src/app/mcp/args/EffectsOps.cpp
    src/app/mcp/args/GeneratorsArgs.h
    src/app/mcp/args/GeneratorsOps.cpp
    src/app/mcp/args/HomepageArgs.h
    src/app/mcp/args/HomepageOps.cpp
    src/app/mcp/args/KeyframesArgs.h
    src/app/mcp/args/KeyframesOps.cpp
    src/app/mcp/args/MarketArgs.h
    src/app/mcp/args/MarketOps.cpp
    src/app/mcp/args/MediaArgs.h
    src/app/mcp/args/MediaOps.cpp
    src/app/mcp/args/Model3dArgs.h
    src/app/mcp/args/Model3dOps.cpp
    src/app/mcp/args/MotionArgs.h
    src/app/mcp/args/MotionOps.cpp
    src/app/mcp/args/MulticamArgs.h
    src/app/mcp/args/MulticamOps.cpp
    src/app/mcp/args/PlaybackArgs.h
    src/app/mcp/args/PlaybackOps.cpp
    src/app/mcp/args/ProceduralArgs.h
    src/app/mcp/args/ProceduralOps.cpp
    src/app/mcp/args/ProjectArgs.h
    src/app/mcp/args/ProjectOps.cpp
    src/app/mcp/args/SceneArgs.h
    src/app/mcp/args/SceneOps.cpp
    src/app/mcp/args/SegmentationArgs.h
    src/app/mcp/args/SegmentationOps.cpp
    src/app/mcp/args/ShapesArgs.h
    src/app/mcp/args/ShapesOps.cpp
    src/app/mcp/args/SpeedArgs.h
    src/app/mcp/args/SpeedOps.cpp
    src/app/mcp/args/SubtitlesArgs.h
    src/app/mcp/args/SubtitlesOps.cpp
    src/app/mcp/args/TextArgs.h
    src/app/mcp/args/TextOps.cpp
    src/app/mcp/args/TimelineArgs.h
    src/app/mcp/args/TimelineOps.cpp
    src/app/mcp/args/TranscriptArgs.h
    src/app/mcp/args/TranscriptOps.cpp
    src/app/mcp/args/UiArgs.h
    src/app/mcp/args/UiOps.cpp
    src/app/mcp/args/VoiceArgs.h
    src/app/mcp/args/VoiceOps.cpp
    src/app/editor/MaskView.h
    src/app/mcp/ViewJson.h
    src/app/qmldata/EasingViews.h
    src/app/qmldata/KeyframePropDef.h
    src/app/editor/CatalogViews.h
    src/app/editor/GraphicClipViews.h
    src/app/editor/ClipRefView.h
    src/app/editor/ClipViews.h
    src/app/editor/ExportGadgets.h
    src/app/editor/AudioDeviceGadgets.h
    src/app/forge/PackageInstaller.h
    src/app/forge/PackageInstaller.cpp
    src/app/forge/ForgeDraft.h
    src/app/forge/ForgeDraft.cpp
    src/app/forge/ForgePreview.h
    src/app/forge/ForgePreview.cpp
    src/app/mcp/tools/McpEffectAuthoring.h
    src/app/mcp/tools/McpEffectAuthoring.cpp
    src/app/mcp/tools/McpProceduralAuthoring.h
    src/app/mcp/tools/McpProceduralAuthoring.cpp
    src/app/mcp/tools/McpSceneGraph.h
    src/app/mcp/tools/McpSceneGraph.cpp
    src/app/mcp/tools/McpProjectFolder.h
    src/app/mcp/tools/McpProjectFolder.cpp
    src/app/mcp/tools/McpWorkspace.h
    src/app/mcp/tools/McpWorkspace.cpp
    src/app/procedural/ProceduralAuthoringService.h
    src/app/procedural/ProceduralAuthoringService.cpp
    src/app/procedural/ProceduralEditorController.h
    src/app/procedural/ProceduralEditorController.cpp
    src/app/procedural/ProceduralHighlighter.h
    src/app/procedural/ProceduralHighlighter.cpp
    src/app/scenegraph/SceneGraphService.h
    src/app/scenegraph/SceneGraphService.cpp
    src/app/scenegraph/SceneGraphSession.h
    src/app/scenegraph/SceneGraphSession.cpp
    src/app/scenegraph/SceneTemplateService.h
    src/app/scenegraph/SceneTemplateService.cpp
    src/app/scenegraph/SceneTemplateStrings.cpp
    src/app/mcp/tools/McpMarket.cpp
)

# The HTTP listener needs QTcpServer, which a browser has no sockets for; McpController does not
# construct a McpServer under Q_OS_WASM.
if(NOT EMSCRIPTEN)
    target_sources(drift PRIVATE
    )
    target_sources(driftapp PRIVATE
        src/app/mcp/transport/McpHttp.h
        src/app/mcp/transport/McpHttp.cpp
        src/app/mcp/transport/McpServer.h
        src/app/mcp/transport/McpServer.cpp
    )
endif()

# The stdio transport and the headless entry point stay desktop-only: both are process entry
# points driven from a terminal, which an APK has no equivalent of.
if(NOT ANDROID AND NOT EMSCRIPTEN)
    target_sources(drift PRIVATE
        src/app/HeadlessApp.h
        src/app/HeadlessApp.cpp
        src/app/AddonInstallCli.h
        src/app/AddonInstallCli.cpp
        src/app/ProjectDirCli.h
        src/app/ProjectDirCli.cpp
    )
    # Render queue and farm: one task runner behind the CLI, the in-process queue, the local
    # worker process and the LAN workers.
    target_sources(driftapp PRIVATE
        src/app/farm/FarmProtocol.h
        src/app/farm/RenderTask.h
        src/app/farm/RenderTask.cpp
        src/app/farm/FarmCli.h
        src/app/farm/FarmCli.cpp
        src/app/farm/RenderJob.h
        src/app/farm/RenderJob.cpp
        src/app/farm/RenderQueue.h
        src/app/farm/RenderQueue.cpp
        src/app/farm/TemplateBatch.h
        src/app/farm/TemplateBatch.cpp
        src/app/farm/WorkerProcess.h
        src/app/farm/WorkerProcess.cpp
        src/app/farm/FarmHttp.h
        src/app/farm/FarmHttp.cpp
        src/app/farm/FarmCoordinator.h
        src/app/farm/FarmCoordinator.cpp
        src/app/farm/FarmWorker.h
        src/app/farm/FarmWorker.cpp
        src/app/farm/ChunkJoin.h
        src/app/farm/ChunkJoin.cpp
    )
    # The native EGL Qt platform: contexts with no display server. Private QPA headers, so it
    # needs Qt6::GuiPrivate; without that (or off Linux) --headless keeps using the stock platforms.
    if(UNIX AND NOT APPLE)
        find_package(Qt6 COMPONENTS GuiPrivate QUIET)
        if(TARGET Qt6::GuiPrivate)
            target_sources(drift PRIVATE
                src/app/headless/EglPlatform.h
                src/app/headless/EglPlatform.cpp
            )
            target_link_libraries(drift PRIVATE Qt6::GuiPrivate)
            target_compile_definitions(drift PRIVATE DRIFT_HEADLESS_EGL)
            set_source_files_properties(src/app/headless/EglPlatform.cpp PROPERTIES
                COMPILE_DEFINITIONS QT_STATICPLUGIN)
        endif()
    endif()
    target_sources(driftapp PRIVATE
        src/app/mcp/transport/McpStdio.h
        src/app/mcp/transport/McpStdio.cpp
        src/app/mcp/args/BridgeOps.cpp
        src/app/mcp/transport/McpBridge.h
        src/app/mcp/transport/McpBridge.cpp
        src/app/mcp/transport/McpStdioServer.h
        src/app/mcp/transport/McpStdioServer.cpp
    )
endif()

# Windows needs the icon embedded in the PE resource section for Explorer and
# the taskbar; setWindowIcon alone is not enough for the .exe identity.
if(UNIX AND NOT ANDROID AND NOT EMSCRIPTEN)
    target_sources(drift PRIVATE src/app/platform/CrashHandler_posix.cpp)
    # -rdynamic: backtrace_symbols_fd only names symbols in the dynamic table, so without it every
    # frame in the main binary reads drift+0x... in crash reports.
    set_target_properties(drift PROPERTIES ENABLE_EXPORTS ON)
endif()
if(WIN32)
    # qt_add_executable() forwards to add_executable() without WIN32, so the linker defaults to the
    # console subsystem and Windows opens a console window before the GUI comes up. Qt6::EntryPoint
    # (linked in by Qt6::Core) supplies the WinMain that forwards to main().
    set_target_properties(drift PROPERTIES WIN32_EXECUTABLE TRUE)
    configure_file(resources/windows/drift.rc.in "${CMAKE_CURRENT_BINARY_DIR}/drift.rc" @ONLY)
    target_sources(drift PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/drift.rc" src/app/platform/PrimaryDisplay_win.cpp
        src/app/platform/CrashHandler_win.cpp)
    target_link_libraries(drift PRIVATE shcore dbghelp version)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/drift.rc" PROPERTIES
        OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/resources/windows/drift.ico")
    # Writes drift.pdb for crash symbolication. It only has content when the objects carry debug
    # info (CI builds them /Z7). /DEBUG switches REF/ICF off, so they are restored to keep the exe
    # identical to a link without it.
    if(MSVC)
        target_link_options(drift PRIVATE "$<$<CONFIG:Release>:/DEBUG:FULL;/OPT:REF;/OPT:ICF>")
    endif()
endif()

# Without a bundle macOS runs the app as a background process, with no Dock tile or menu bar.
# It also collides with the <build>/Drift/ directory qt_add_qml_module(URI Drift) writes, which
# on case-insensitive APFS fails the link with EISDIR.
if(APPLE)
    # Channel-dependent: a nightly is Drift Nightly.app with its own bundle id, so it installs
    # beside a stable copy instead of replacing it. "Drift Nightly" does not collide with the
    # Drift/ QML module directory either (see the note above).
    set(DRIFT_MACOS_EXECUTABLE "${DRIFT_APP_NAME}")
    set(DRIFT_MACOS_BUNDLE_ID "${DRIFT_APP_ID}")
    set(DRIFT_MACOS_ICON_FILE "Drift.icns")
    set(DRIFT_MACOS_ICON_NAME_ENTRY "")

    set(_drift_developer_dir "$ENV{DEVELOPER_DIR}")
    if(NOT _drift_developer_dir)
        execute_process(
            COMMAND /usr/bin/xcode-select -p
            OUTPUT_VARIABLE _drift_developer_dir
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
    endif()
    if(NOT EXISTS "${_drift_developer_dir}/usr/bin/actool"
       AND EXISTS "/Applications/Xcode.app/Contents/Developer/usr/bin/actool")
        set(_drift_developer_dir "/Applications/Xcode.app/Contents/Developer")
    endif()

    set(_drift_xcode_version "")
    if(EXISTS "${_drift_developer_dir}/usr/bin/actool"
       AND EXISTS "${_drift_developer_dir}/usr/bin/xcodebuild")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env "DEVELOPER_DIR=${_drift_developer_dir}"
                "${_drift_developer_dir}/usr/bin/xcodebuild" -version
            OUTPUT_VARIABLE _drift_xcode_version_output
            RESULT_VARIABLE _drift_xcodebuild_result
            ERROR_QUIET)
        if(_drift_xcodebuild_result EQUAL 0)
            string(REGEX MATCH "Xcode[ \t]+([0-9]+(\\.[0-9]+)*)"
                _drift_xcode_version_match "${_drift_xcode_version_output}")
            set(_drift_xcode_version "${CMAKE_MATCH_1}")
        endif()
    endif()

    set(DRIFT_MACOS_ICNS "${CMAKE_SOURCE_DIR}/resources/macos/${DRIFT_MACOS_ICON_FILE}")
    if(NOT "${_drift_xcode_version}" STREQUAL ""
       AND "${_drift_xcode_version}" VERSION_GREATER_EQUAL "26.0")
        set(_drift_icon_assets_dir "${CMAKE_CURRENT_BINARY_DIR}/macos-icon-assets")
        set(_drift_icon_assets_car "${_drift_icon_assets_dir}/Assets.car")
        set(_drift_icon_fallback_icns "${_drift_icon_assets_dir}/Drift.icns")
        set(_drift_icon_partial_plist "${_drift_icon_assets_dir}/partial-info.plist")
        set(_drift_icon_source "${CMAKE_SOURCE_DIR}/resources/macos/Drift.icon")
        file(GLOB _drift_icon_inputs CONFIGURE_DEPENDS
            "${_drift_icon_source}/icon.json"
            "${_drift_icon_source}/Assets/*.png"
            "${_drift_icon_source}/Assets/*.svg")

        add_custom_command(
            OUTPUT "${_drift_icon_assets_car}" "${_drift_icon_fallback_icns}"
                "${_drift_icon_partial_plist}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${_drift_icon_assets_dir}"
            COMMAND "${_drift_developer_dir}/usr/bin/actool" "${_drift_icon_source}"
                --compile "${_drift_icon_assets_dir}"
                --app-icon Drift
                --enable-on-demand-resources NO
                --target-device mac
                --platform macosx
                --minimum-deployment-target "${CMAKE_OSX_DEPLOYMENT_TARGET}"
                --output-partial-info-plist "${_drift_icon_partial_plist}"
                --output-format human-readable-text
                --errors --warnings
            # Icon-only rebuilds do not relink the executable or update the bundle's
            # timestamp. Invalidate its cached Dock appearances on the next launch.
            COMMAND "${CMAKE_COMMAND}" -E touch_nocreate
                "$<TARGET_BUNDLE_DIR:drift>/Contents/Info.plist"
                "$<TARGET_BUNDLE_DIR:drift>"
            DEPENDS ${_drift_icon_inputs}
            VERBATIM)
        set_source_files_properties(
            "${_drift_icon_assets_car}" "${_drift_icon_fallback_icns}"
            PROPERTIES GENERATED TRUE HEADER_FILE_ONLY TRUE MACOSX_PACKAGE_LOCATION "Resources")
        target_sources(drift PRIVATE "${_drift_icon_assets_car}" "${_drift_icon_fallback_icns}")
        set(DRIFT_MACOS_ICON_FILE "Drift")
        set(DRIFT_MACOS_ICON_NAME_ENTRY
            "    <key>CFBundleIconName</key>\n    <string>Drift</string>")
        message(STATUS "Compiling Drift's macOS icon stack with Xcode ${_drift_xcode_version}")
    else()
        target_sources(drift PRIVATE "${DRIFT_MACOS_ICNS}")
        set_source_files_properties("${DRIFT_MACOS_ICNS}" PROPERTIES
            MACOSX_PACKAGE_LOCATION "Resources")
        message(WARNING "Xcode 26 or newer is unavailable; using the static macOS icon")
    endif()

    # Not CMake's MACOSX_BUNDLE_* properties: the NS* and LSMinimumSystemVersion keys have none.
    configure_file(
        "${CMAKE_SOURCE_DIR}/resources/macos/Info.plist.in"
        "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
        @ONLY)

    set_target_properties(drift PROPERTIES
        MACOSX_BUNDLE TRUE
        OUTPUT_NAME "${DRIFT_MACOS_EXECUTABLE}"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist")
endif()

# App icon for QApplication::setWindowIcon (all platforms). Rendered from Drift_icon.png,
# as is resources/windows/drift.ico — keep the two in sync when the branding changes.
qt_add_resources(drift "drift_app_icon"
    PREFIX "/app"
    BASE resources
    FILES resources/drift.png
)

# Fixed input for the playback diagnostics benchmark, so numbers from two different bug
# reports are comparable. See resources/diagnostics/README.md for how it is generated.
qt_add_resources(drift "drift_diagnostics"
    PREFIX "/diagnostics"
    BASE resources/diagnostics
    FILES resources/diagnostics/bench1080p60.mp4
)

# Built-in theme documents. ThemeManager reads these; Theme.qml is a facade over the
# resolved tokens, so the rest of the QML keeps using the same property names.
qt_add_resources(drift "drift_themes"
    PREFIX "/themes"
    BASE resources/themes
    FILES
        resources/themes/dark.json
        resources/themes/light.json
        resources/themes/graphite.json
        resources/themes/frost.json
        resources/themes/theme.schema.json
)

# Built-in workspace presets. WorkspaceStore lists this directory, so a new preset is a
# JSON file plus an entry here. tests/ reuses this list for its own resource and inventory test.
set(DRIFT_WORKSPACE_PRESET_FILES
    "${CMAKE_SOURCE_DIR}/resources/workspaces/edit.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/edit-portrait.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/source-lab.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/audio.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/record.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/subtitles.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/ai.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/color.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/keyframes.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/masking-tracking.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/3d.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/procedural.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/forge.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/audio-forge.json"
    "${CMAKE_SOURCE_DIR}/resources/workspaces/media-repair.json"
)

qt_add_resources(drift "drift_workspaces"
    PREFIX "/workspaces"
    BASE resources/workspaces
    FILES ${DRIFT_WORKSPACE_PRESET_FILES}
)

file(GLOB DRIFT_SCENE_PRESET_PICTURES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/resources/scene-presets/*.png")
qt_add_resources(drift "drift_scene_presets"
    PREFIX "/scene-presets"
    BASE resources/scene-presets
    FILES ${DRIFT_SCENE_PRESET_PICTURES}
)

qt_add_resources(drift "drift_marketplace"
    PREFIX "/"
    BASE resources
    FILES resources/marketplace/default-manifest.json
)

qt_add_resources(drift "drift_addon_catalog"
    PREFIX "/"
    BASE resources
    FILES resources/addons/default-catalog.json
)

# Global search index written by scripts/gen-search-index.py; loaded at :/search-index.json.
# The procedural_authoring_guide tool serves this file, so the docs are the single source.
qt_add_resources(drift "drift_procedural_docs"
    PREFIX "/docs"
    BASE docs
    FILES docs/procedural.md docs/project-folder.md
)
# A resource file is a target source, and lupdate parses a source it has no parser for as C++.
set_property(TARGET drift APPEND PROPERTY QT_EXCLUDE_SOURCES_FROM_TRANSLATION docs/procedural.md docs/project-folder.md)

qt_add_resources(drift "drift_search_index"
    PREFIX "/"
    BASE resources
    FILES resources/search-index.json
)

set_source_files_properties(src/qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE true)
# Canvas preset catalog + the (template, quality) -> pixels arithmetic, shared by the desktop
# layout dialog and the phone layout sheet so the two cannot drift apart again.
set_source_files_properties(src/qml/LayoutPresets.qml PROPERTIES QT_QML_SINGLETON_TYPE true)
# How a download job renders as words, shared by the desktop Marketplace and the phone
# download rows so the two hosts of the same jobs cannot word them differently.
set_source_files_properties(src/qml/DownloadFormat.qml PROPERTIES QT_QML_SINGLETON_TYPE true)
# Blend mode ids, labels and groups shared by the clip card picker and the text shading combo.
set_source_files_properties(src/qml/BlendModes.qml PROPERTIES QT_QML_SINGLETON_TYPE true)
# Import + reporting policy, needed by surfaces that have no AssetsPanel to borrow it from.
set_source_files_properties(src/qml/MediaImport.qml PROPERTIES QT_QML_SINGLETON_TYPE true)
# App-wide notification queue; the visual host is components/shell/ToastHost.qml.
set_source_files_properties(src/qml/Toasts.qml PROPERTIES QT_QML_SINGLETON_TYPE true)
# In-flight lift-and-drop state for the phone asset sheet; the ghost is drawn by
# AndroidBottomSheet and the drop is performed by AndroidTimeline.
set_source_files_properties(src/qml/TouchDrag.qml PROPERTIES QT_QML_SINGLETON_TYPE true)
set_source_files_properties(src/qml/AssetDrag.qml PROPERTIES QT_QML_SINGLETON_TYPE true)
# The editor main window, for panels that may live in a secondary window.
set_source_files_properties(src/qml/ShellBridge.qml PROPERTIES QT_QML_SINGLETON_TYPE true)

# Lucide icons: use the original scalable SVG sources in QML.
file(GLOB DRIFT_LUCIDE_ICONS RELATIVE "${CMAKE_SOURCE_DIR}" CONFIGURE_DEPENDS
     "resources/icons/*.svg")

# Native window backdrops. Linux only makes the window translucent; blur is
# left to the compositor.
set(DRIFT_BACKDROP_PLATFORM_SOURCES)
set(DRIFT_BACKDROP_PLATFORM_LIBS)
set(DRIFT_BACKDROP_PLATFORM_DEFS)
if(WIN32)
    list(APPEND DRIFT_BACKDROP_PLATFORM_SOURCES src/ui/theme/backdrop/WindowBackdrop_win.cpp)
    list(APPEND DRIFT_BACKDROP_PLATFORM_LIBS dwmapi)
elseif(APPLE AND CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    # .mm sources are Objective-C++. The project() languages are CXX and C so
    # Linux configure does not ask for a language this host does not have.
    set(CMAKE_OBJCXX_STANDARD 23)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    enable_language(OBJCXX)
    list(APPEND DRIFT_BACKDROP_PLATFORM_SOURCES src/ui/theme/backdrop/WindowBackdrop_mac.mm)
    list(APPEND DRIFT_BACKDROP_PLATFORM_LIBS "-framework Cocoa")
endif()

if(NOT DRIFT_QML_CACHEGEN)
    set(_drift_qml_cachegen_args NO_CACHEGEN)
elseif(DRIFT_QML_PREVIEWS AND NOT ANDROID AND NOT EMSCRIPTEN)
    # The preview files skip cachegen and are read from source, and the discard is module-wide.
    set(_drift_qml_cachegen_args)
else()
    set(_drift_qml_cachegen_args DISCARD_QML_CONTENTS)
endif()

# Typed theme tokens, written by scripts/gen-theme-tokens.py. The test targets that compile
# ThemeManager.cpp need them too. The component groups are split so they compile in parallel.
set(DRIFT_THEME_TOKEN_SOURCES
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeTokens.h
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeTokens.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponents.h
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponents.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups0.h
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups0.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups1.h
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups1.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups2.h
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups2.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups3.h
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups3.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups4.h
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups4.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups5.h
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups5.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups6.h
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups6.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups7.h
    ${CMAKE_SOURCE_DIR}/src/ui/theme/ThemeComponentGroups7.cpp
)

qt_add_qml_module(drift
    URI Drift
    VERSION 1.0
    ${_drift_qml_cachegen_args}
    SOURCES
        src/app/QmlForeignTypes.h
        src/app/QmlValueTypes.h
        src/ui/qmltypes/CoreValueTypes.h
        src/ui/theme/ThemeManager.h
        src/ui/theme/ThemeManager.cpp
        ${DRIFT_THEME_TOKEN_SOURCES}
        src/ui/qmltypes/Reactive.h
        src/ui/theme/backdrop/WindowBackdrop.h
        src/ui/theme/backdrop/WindowBackdrop.cpp
        src/ui/nodes/NodeGridItem.h
        src/ui/nodes/NodeGridItem.cpp
        src/ui/nodes/NodeListModel.h
        src/ui/nodes/NodeListModel.cpp
        src/ui/nodes/EdgeListModel.h
        src/ui/nodes/EdgeListModel.cpp
        src/ui/nodes/NodeGraphController.h
        src/ui/nodes/NodeGraphController.cpp
        src/app/forge/ForgeViews.h
        src/app/forge/ForgeGraphMapping.h
        src/app/forge/ForgeGraphMapping.cpp
        src/app/forge/ForgeController.h
        src/app/forge/ForgeController.cpp
        src/app/forge/audio/RackGraphMapping.h
        src/app/forge/audio/RackGraphMapping.cpp
        src/app/forge/AudioForgeController.h
        src/app/forge/AudioForgeController.cpp
        src/app/scenegraph/SceneViews.h
        src/app/scenegraph/SceneGraphMapping.h
        src/app/scenegraph/SceneGraphMapping.cpp
        src/app/scenegraph/SceneGraphController.h
        src/app/scenegraph/SceneGraphController.cpp
        src/app/scenegraph/SceneTemplateController.h
        src/app/scenegraph/SceneTemplateController.cpp
        src/app/online/marketplace/MarketSourceBrowser.h
        src/app/online/marketplace/MarketSourceBrowser.cpp
        src/app/online/marketplace/MarketItemLoader.h
        src/app/online/marketplace/MarketItemLoader.cpp
        ${DRIFT_BACKDROP_PLATFORM_SOURCES}
    QML_FILES
        src/qml/Shell.qml
        src/qml/QuickSetup.qml
        src/qml/CrashReport.qml
        src/qml/LayoutPresets.qml
        src/qml/MediaImport.qml
        src/qml/Main.qml
        src/qml/AndroidProjectsPage.qml
        src/qml/AndroidShareTargetSheet.qml
        src/qml/AndroidLinkImport.qml
        src/qml/DownloadFormat.qml
        src/qml/BlendModes.qml
        src/qml/AndroidNotificationsSheet.qml
        src/qml/components/shell/NavRailButton.qml
        src/qml/components/illustrations/AdjustmentLayerIllustration.qml
        src/qml/components/illustrations/AiObjectIllustration.qml
        src/qml/components/illustrations/AutoSelectIllustration.qml
        src/qml/components/illustrations/FreezeFrameIllustration.qml
        src/qml/components/illustrations/GuidesIllustration.qml
        src/qml/components/illustrations/LinkClipsIllustration.qml
        src/qml/components/illustrations/MaskBrushIllustration.qml
        src/qml/components/illustrations/MaskPolygonIllustration.qml
        src/qml/components/illustrations/MaskShapeIllustration.qml
        src/qml/components/illustrations/OnboardingAgenticIllustration.qml
        src/qml/components/illustrations/OnboardingExperienceIllustration.qml
        src/qml/components/illustrations/OnboardingFinishIllustration.qml
        src/qml/components/illustrations/OnboardingMakeIllustration.qml
        src/qml/components/illustrations/OnboardingWelcomeIllustration.qml
        src/qml/components/illustrations/RippleIllustration.qml
        src/qml/components/illustrations/SnappingIllustration.qml
        src/qml/components/illustrations/ToolCutIllustration.qml
        src/qml/components/illustrations/ToolSelectIllustration.qml
        src/qml/components/illustrations/TrackerIllustration.qml
        src/qml/components/illustrations/TransformLayerIllustration.qml
        src/qml/components/illustrations/TrimEndIllustration.qml
        src/qml/components/illustrations/TrimStartIllustration.qml
        # Touch entry point, loaded instead of Main.qml on Android (see src/app/main.cpp).
        src/qml/AndroidLayoutSheet.qml
        src/qml/AndroidMain.qml
        src/qml/AndroidMoreToolsSheet.qml
        src/qml/AndroidEasingSheet.qml
        src/qml/AndroidTransitionPickerSheet.qml
        src/qml/AndroidProjectSheet.qml
        src/qml/AndroidHome.qml
        src/qml/AndroidEditor.qml
        src/qml/AndroidPreview.qml
        src/qml/AndroidTimeline.qml
        src/qml/AndroidTopBar.qml
        src/qml/AndroidBottomRail.qml
        src/qml/AndroidBottomSheet.qml
        src/qml/AndroidAddMenu.qml
        src/qml/AndroidClipToolbar.qml
        src/qml/AndroidTextComposer.qml
        src/qml/AndroidMediaPreview.qml
        src/qml/Theme.qml
        src/qml/Toasts.qml
        src/qml/TouchDrag.qml
        src/qml/AssetDrag.qml
        src/qml/ShellBridge.qml
        src/qml/EditorHeader.qml
        src/qml/AssetsPanel.qml
        src/qml/PreviewPanel.qml
        src/qml/components/preview/ViewAxisWidget.qml
        src/qml/components/preview/PreviewViewport.qml
        src/qml/components/preview/PreviewStatusLayer.qml
        src/qml/components/preview/PreviewToolHost.qml
        src/qml/components/preview/InlineTextEditor.qml
        src/qml/components/preview/PreviewOsd.qml
        src/qml/components/preview/SlipFramesOverlay.qml
        src/qml/components/preview/PreviewOptionsMenu.qml
        src/qml/components/preview/PreviewTransportBar.qml
        src/qml/components/preview/modes/Preview2DMode.qml
        src/qml/components/preview/modes/Preview3DMode.qml
        src/qml/components/preview/modes/Preview3DFlyHint.qml
        src/qml/components/preview/modes/Preview3DFlyDeadZone.qml
        src/qml/components/preview/TransformGizmo.qml
        src/qml/components/preview/PreviewDropOverlay.qml
        src/qml/components/preview/CropOverlay.qml
        src/qml/components/preview/ClipCropOverlay.qml
        src/qml/components/preview/GuideLayer.qml
        src/qml/components/preview/GuidesPopover.qml
        src/qml/components/manip/CurveGraphView.qml
        src/qml/components/manip/curve/CurveGraphGrid.qml
        src/qml/components/manip/curve/CurveGraphCurve.qml
        src/qml/components/manip/curve/CurveGraphKnobs.qml
        src/qml/components/manip/curve/CurveGraphPointBar.qml
        src/qml/components/manip/HandleKnob.qml
        src/qml/components/manip/MarqueeSelector.qml
        src/qml/components/manip/TransformManip.qml
        src/qml/components/manip/transform/TransformClipBox.qml
        src/qml/components/manip/transform/TransformGrip.qml
        src/qml/components/manip/transform/TransformRotate.qml
        src/qml/components/manip/transform/TransformAnchor.qml
        src/qml/components/manip/transform/TransformGroupBox.qml
        src/qml/components/manip/transform/TransformParentFrame.qml
        src/qml/components/manip/LiveReadout.qml
        src/qml/components/manip/Loupe.qml
        src/qml/components/manip/PathEditor.qml
        src/qml/components/manip/path/PathPlane.qml
        src/qml/components/manip/path/PathActionChips.qml
        src/qml/components/manip/path/PathPointBar.qml
        src/qml/components/manip/path/PathPointModeRow.qml
        src/qml/components/manip/ManipOverlay.qml
        src/qml/components/manip/TouchContextBar.qml
        src/qml/components/manip/ViewNavigation.qml
        src/qml/components/manip/CropFrame.qml
        src/qml/components/manip/crop/CropGrip.qml
        src/qml/components/manip/crop/CropPresets.qml
        src/qml/components/manip/crop/CropScrim.qml
        src/qml/components/manip/crop/CropThirds.qml
        src/qml/components/preview/GuideEditOverlay.qml
        src/qml/components/preview/MaskOverlay.qml
        src/qml/components/preview/masking/MaskDrawOverlay.qml
        src/qml/components/preview/masking/MaskBrushOverlay.qml
        src/qml/components/preview/masking/MaskAiOverlay.qml
        src/qml/components/preview/masking/MaskModeChips.qml
        src/qml/components/preview/masking/BrushSideSliders.qml
        src/qml/components/preview/masking/TrackerOverlay.qml
        src/qml/components/preview/DepthEffectOverlay.qml
        src/qml/components/preview/DepthLight3dOverlay.qml
        src/qml/components/preview/SceneLightOverlay.qml
        src/qml/components/preview/CameraFocusOverlay.qml
        src/qml/components/preview/Checkerboard.qml
        src/qml/components/android/AndroidCropOverlay.qml
        src/qml/SegmentationWindow.qml
        src/qml/MulticamWindow.qml
        src/qml/DenoiseWindow.qml
        src/qml/VoiceIsolationWindow.qml
        src/qml/MediaRepairWindow.qml
        src/qml/RestoreWindow.qml
        src/qml/MarketplaceWindow.qml
        src/qml/ExtrasWindow.qml
        src/qml/InterchangeWindow.qml
        src/qml/SpeedCurveWindow.qml
        src/qml/FadeCurveWindow.qml
        src/qml/MediaPreviewWindow.qml
        src/qml/PropertiesPanel.qml
        src/qml/components/properties/GeneralInspector.qml
        src/qml/components/properties/TextInspector.qml
        src/qml/components/properties/TextParamSlots.qml
        src/qml/components/properties/BinAssetPicker.qml
        src/qml/components/properties/PaintEditor.qml
        src/qml/components/properties/GradientStopEditor.qml
        src/qml/components/properties/ShadingLayerRow.qml
        src/qml/components/properties/TextAnimPresetTile.qml
        src/qml/components/properties/TextLookPicker.qml
        src/qml/components/properties/TransformInspector.qml
        src/qml/components/properties/AutoZoomSection.qml
        src/qml/components/properties/CameraInspector.qml
        src/qml/components/properties/LightInspector.qml
        src/qml/components/properties/EnvironmentInspector.qml
        src/qml/components/properties/SceneLightingRow.qml
        src/qml/components/properties/TransformLayerCard.qml
        src/qml/components/properties/ShapeCropSection.qml
        src/qml/components/properties/StabilizeInspector.qml
        src/qml/components/properties/AudioInspector.qml
        src/qml/components/properties/AudioInspectorSpatialSection.qml
        src/qml/components/properties/EarsPicker.qml
        src/qml/components/properties/EqualizerEditor.qml
        src/qml/components/properties/SpatialParamRow.qml
        src/qml/components/properties/AudioEffectsInspector.qml
        src/qml/components/properties/SpeedFadeInspector.qml
        src/qml/components/properties/AnimationInspector.qml
        src/qml/components/properties/TransitionInspector.qml
        src/qml/components/properties/BlendingInspector.qml
        src/qml/components/properties/ShapeInspector.qml
        src/qml/components/properties/VoiceoverDialog.qml
        src/qml/components/properties/VectorInspector.qml
        src/qml/components/properties/Model3DInspector.qml
        src/qml/components/properties/Model3DLighting.qml
        src/qml/components/properties/Transform3dInspector.qml
        src/qml/components/properties/PdfInspector.qml
        src/qml/components/properties/ProceduralInspector.qml
        src/qml/components/properties/GeneratorInspector.qml
        src/qml/components/properties/TextInspectorScriptSection.qml
        src/qml/components/properties/MasksInspector.qml
        src/qml/components/properties/EffectsInspector.qml
        src/qml/components/properties/FacePropPicker.qml
        src/qml/components/properties/VectorSvgColorRow.qml
        src/qml/components/properties/Vec2ParamPad.qml
        src/qml/components/properties/TextLookTile.qml
        src/qml/components/properties/TextInspectorTextPage.qml
        src/qml/components/properties/TextInspectorTabBar.qml
        src/qml/components/properties/TextInspectorStylePage.qml
        src/qml/components/properties/SavedTextStyleDialog.qml
        src/qml/components/properties/TextInspectorSpacingSection.qml
        src/qml/components/properties/TextInspectorScrollSection.qml
        src/qml/components/properties/TextInspectorPresetSection.qml
        src/qml/components/properties/TextInspectorRolesSection.qml
        src/qml/components/properties/TextInspectorLookSection.qml
        src/qml/components/properties/TextInspectorFontSection.qml
        src/qml/components/properties/TextInspectorDecorations.qml
        src/qml/components/properties/TextInspectorContentSection.qml
        src/qml/components/properties/TextInspectorAnimatePage.qml
        src/qml/components/properties/TextInspectorAnimateHint.qml
        src/qml/components/properties/TextInspectorAnimSlotBar.qml
        src/qml/components/properties/TextInspectorAnimPresetGrid.qml
        src/qml/components/properties/TextInspectorAnimControls.qml
        src/qml/components/properties/TextInspectorAnimCategoryStrip.qml
        src/qml/components/properties/TextInspectorAnimAdvanced.qml
        src/qml/components/properties/TextInspectorAccentSection.qml
        src/qml/components/properties/TextInspectorSolidSection.qml
        src/qml/components/properties/TextContentResizeGrip.qml
        src/qml/components/properties/TextAnimPresetFrame.qml
        src/qml/components/properties/TextAlignDivider.qml
        src/qml/components/properties/SubtitleEditorPanel.qml
        src/qml/components/properties/SubtitleEditorHeader.qml
        src/qml/components/properties/SubtitleCueEmptyState.qml
        src/qml/components/properties/SubtitleCueCard.qml
        src/qml/components/properties/SpeedCurvePreviewStage.qml
        src/qml/components/properties/SpeedCurveGraphPlayhead.qml
        src/qml/components/properties/SpeedCurveFilmstrip.qml
        src/qml/components/properties/ShadingLayerHeader.qml
        src/qml/components/properties/PropertiesTabRailSeparator.qml
        src/qml/components/properties/PropertiesSheetTabChip.qml
        src/qml/components/properties/PropertiesInspectorHeading.qml
        src/qml/components/properties/PropertiesEmptyState.qml
        src/qml/components/properties/PropertiesSuggestionStrip.qml
        src/qml/components/properties/KeyframeGraphValueAxis.qml
        src/qml/components/properties/KeyframeGraphResizeGrip.qml
        src/qml/components/properties/KeyframeGraphPlayhead.qml
        src/qml/components/properties/KeyframeGraphLaneStatus.qml
        src/qml/components/properties/KeyframeGraphHeaderBar.qml
        src/qml/components/properties/KeyframeGraphGutterRule.qml
        src/qml/components/properties/KeyframeGraphFrame.qml
        src/qml/components/properties/KeyframeGraphClipSpan.qml
        src/qml/components/properties/KeyframeGraphBeatCanvas.qml
        src/qml/components/properties/GradientStopChip.qml
        src/qml/components/properties/GradientPreviewBar.qml
        src/qml/components/properties/GradientPresetSwatch.qml
        src/qml/components/properties/FontPickerTrigger.qml
        src/qml/components/properties/FontPickerSectionHeader.qml
        src/qml/components/properties/FontPickerPopupSurface.qml
        src/qml/components/properties/FontPickerPackBanner.qml
        src/qml/components/properties/FontPickerFamilyRow.qml
        src/qml/components/properties/FontPickerAddRow.qml
        src/qml/components/properties/FadeCurveToolbarRule.qml
        src/qml/components/properties/FacePropTile.qml
        src/qml/components/properties/EmojiPickerSurface.qml
        src/qml/components/properties/EmojiPickerEmptyLabel.qml
        src/qml/components/properties/EmojiGridCell.qml
        src/qml/components/properties/EffectsStackActions.qml
        src/qml/components/properties/EffectsParamGroupHeader.qml
        src/qml/components/properties/EffectsOccludeSection.qml
        src/qml/components/properties/EffectsHueParam.qml
        src/qml/components/properties/EffectsFileParam.qml
        src/qml/components/properties/EffectsCurveParam.qml
        src/qml/components/properties/EffectsLookParam.qml
        src/qml/components/properties/EffectsFaceSection.qml
        src/qml/components/properties/EffectsMaskSection.qml
        src/qml/components/properties/EffectsFaceIndexParam.qml
        src/qml/components/properties/EffectsEnumParam.qml
        src/qml/components/properties/EffectsEffectHeader.qml
        src/qml/components/properties/EffectsDepthSection.qml
        src/qml/components/properties/EffectsDepthPanel.qml
        src/qml/components/properties/EffectsColorSwatchChip.qml
        src/qml/components/properties/EffectsColorParam.qml
        src/qml/components/properties/EffectsClipParam.qml
        src/qml/components/properties/EffectsBoolParam.qml
        src/qml/components/properties/EffectsAutoKeyHint.qml
        src/qml/components/properties/ColorSwatchButton.qml
        src/qml/components/properties/CollapsibleSectionRule.qml
        src/qml/components/properties/CollapsibleSectionHeader.qml
        src/qml/components/properties/AudioEffectHeader.qml
        src/qml/components/assets/TextAssetsTab.qml
        src/qml/components/assets/TitleTemplateCard.qml
        src/qml/components/assets/ScenesTab.qml
        src/qml/components/assets/SubtitlesTab.qml
        src/qml/components/assets/SpeechTab.qml
        src/qml/components/assets/SoundEffectDialog.qml
        src/qml/components/assets/StickersTab.qml
        src/qml/components/assets/ShapesTab.qml
        src/qml/components/assets/GeneratorsTab.qml
        src/qml/components/assets/GeneratorCard.qml
        src/qml/components/assets/SceneTemplatesTab.qml
        src/qml/components/assets/SceneTemplateCard.qml
        src/qml/components/assets/AssetSearchBar.qml
        src/qml/components/assets/AssetDragSource.qml
        src/qml/components/assets/MasksTab.qml
        src/qml/components/assets/SoundsTab.qml
        src/qml/components/assets/TransitionsTab.qml
        src/qml/components/assets/MediaAssetsTab.qml
        src/qml/components/marketplace/MarketplaceView.qml
        src/qml/components/marketplace/MarketplacePage.qml
        src/qml/components/marketplace/MarketItemCard.qml
        src/qml/components/marketplace/MarketItemDetail.qml
        src/qml/components/marketplace/MarketTimelineAdd.qml
        src/qml/components/marketplace/sections/MarketHeroSection.qml
        src/qml/components/marketplace/sections/MarketNoticeSection.qml
        src/qml/components/marketplace/sections/MarketShelfSection.qml
        src/qml/components/marketplace/sections/MarketGridSection.qml
        src/qml/components/marketplace/sections/MarketChipsSection.qml
        src/qml/components/marketplace/sections/MarketStockBrowserSection.qml
        src/qml/components/marketplace/sections/MarketSfxSection.qml
        src/qml/components/marketplace/sections/MarketCustomEffectsSection.qml
        src/qml/components/marketplace/sections/MarketDownloadsSection.qml
        src/qml/components/assets/MarketSearchField.qml
        src/qml/components/assets/DriftAssetCard.qml
        src/qml/components/assets/StockThumb.qml
        src/qml/components/assets/BinBreadcrumb.qml
        src/qml/components/assets/AssetCategoryChips.qml
        src/qml/components/assets/SectionedAssetGrid.qml
        src/qml/components/assets/EffectStacksSection.qml
        src/qml/components/assets/AssetFavoriteButton.qml
        src/qml/components/assets/AssetQuickAddButton.qml
        src/qml/components/assets/TransitionPresetCard.qml
        src/qml/components/transitions/TransitionPickerGrid.qml
        src/qml/components/transitions/TransitionPickerPopup.qml
        src/qml/components/assets/TextStyleUserCard.qml
        src/qml/components/assets/TextStylePackCard.qml
        src/qml/components/assets/CaptionStyleCell.qml
        src/qml/components/assets/CaptionStyleGallery.qml
        src/qml/components/assets/CaptionCustomizePanel.qml
        src/qml/components/assets/StockAudioRow.qml
        src/qml/components/assets/StickerPresetCard.qml
        src/qml/components/assets/ShapePresetCard.qml
        src/qml/components/assets/SfxSoundRow.qml
        src/qml/components/assets/ScenesShotRow.qml
        src/qml/components/assets/MediaAssetsViewToolbar.qml
        src/qml/components/assets/MediaAssetsSelectionRing.qml
        src/qml/components/assets/MediaAssetsListThumb.qml
        src/qml/components/assets/MediaAssetsListRow.qml
        src/qml/components/assets/MediaAssetsListLabels.qml
        src/qml/components/assets/MediaAssetsJobStatus.qml
        src/qml/components/assets/MediaAssetsItemMenu.qml
        src/qml/components/assets/MediaAssetsGridNameRow.qml
        src/qml/components/assets/MediaAssetsGridFrame.qml
        src/qml/components/assets/MediaAssetsGridCard.qml
        src/qml/components/assets/MediaAssetsGridBusyOverlay.qml
        src/qml/components/assets/MediaAssetsFormatRow.qml
        src/qml/components/assets/MediaAssetsFolderMenu.qml
        src/qml/components/assets/MediaAssetsEmptyState.qml
        src/qml/components/assets/MediaAssetsDurationBadge.qml
        src/qml/components/assets/MaskPresetCard.qml
        src/qml/components/assets/MarketSectionTab.qml
        src/qml/components/assets/EffectTemplateCard.qml
        src/qml/components/assets/EffectStackCard.qml
        src/qml/components/assets/EffectPresetCard.qml
        src/qml/components/assets/DownloadsJobRow.qml
        src/qml/components/assets/AudioEffectPresetCard.qml
        src/qml/components/assets/AssetsPanelTabRail.qml
        src/qml/components/assets/AssetsPanelTabButton.qml
        src/qml/components/assets/AssetsPanelImportSplit.qml
        src/qml/components/assets/AssetsPanelImportOverlay.qml
        src/qml/components/assets/AssetsPanelImportMenu.qml
        src/qml/components/assets/AssetsPanelHeader.qml
        src/qml/components/assets/AssetsPanelDropOverlay.qml
        src/qml/TimelinePanel.qml
        src/qml/components/timeline/TimelineToolbar.qml
        src/qml/components/timeline/TimelineToolbarActions.qml
        src/qml/components/timeline/TimelineToolbarCustomizeDialog.qml
        src/qml/components/timeline/TimelineToolbarCustomizer.qml
        src/qml/components/timeline/TimelineOverview.qml
        src/qml/components/timeline/TrackHeaderColumn.qml
        src/qml/components/timeline/TransformSpanBracket.qml
        src/qml/components/timeline/TransformCoverageOverlay.qml
        src/qml/components/timeline/VoiceoverControlBar.qml
        src/qml/components/timeline/AudioMixerStrip.qml
        src/qml/components/panels/AudioMixerPanel.qml
        src/qml/components/panels/SubtitlesPanel.qml
        src/qml/components/panels/RecorderPanel.qml
        src/qml/components/panels/TeleprompterPanel.qml
        src/qml/components/teleprompter/TeleprompterView.qml
        src/qml/components/panels/DenoisePanel.qml
        src/qml/components/panels/VoiceIsolationPanel.qml
        src/qml/components/panels/ColorPanel.qml
        src/qml/components/panels/LooksPanel.qml
        src/qml/components/panels/ScopesPanel.qml
        src/qml/components/panels/KeyframesPanel.qml
        src/qml/components/panels/MaskingPanel.qml
        src/qml/components/panels/TrackingPanel.qml
        src/qml/components/panels/Viewport3dPanel.qml
        src/qml/components/panels/Outliner3dPanel.qml
        src/qml/components/panels/Transform3dPanel.qml
        src/qml/components/panels/Camera3dPanel.qml
        src/qml/components/panels/View3dPanel.qml
        src/qml/components/panels/ProceduralEditorPanel.qml
        src/qml/components/panels/ProceduralParamsPanel.qml
        src/qml/components/panels/ProceduralConsolePanel.qml
        src/qml/components/panels/ForgeGraphPanel.qml
        src/qml/components/panels/ForgePalettePanel.qml
        src/qml/components/panels/ForgeInspectorPanel.qml
        src/qml/components/panels/ForgePreviewBar.qml
        src/qml/components/panels/ForgeNodeTab.qml
        src/qml/components/panels/ForgeSlidersTab.qml
        src/qml/components/panels/ForgeDetailsTab.qml
        src/qml/components/panels/ForgeCodeTab.qml
        src/qml/components/panels/AudioForgeGraphPanel.qml
        src/qml/components/panels/AudioForgePalettePanel.qml
        src/qml/components/panels/AudioForgeInspectorPanel.qml
        src/qml/components/panels/SceneStateBanners.qml
        src/qml/components/panels/SceneGraphPanel.qml
        src/qml/components/panels/SceneInspectorPanel.qml
        src/qml/components/properties/SceneNodeInspector.qml
        src/qml/components/properties/SceneOptionRow.qml
        src/qml/components/properties/SceneInputRow.qml
        src/qml/components/properties/ScenePresetPicker.qml
        src/qml/components/properties/SceneScriptEditor.qml
        src/qml/components/properties/SceneExposedList.qml
        src/qml/components/panels/AudioForgeAuditionBar.qml
        src/qml/components/panels/AudioForgeNodeTab.qml
        src/qml/components/panels/SubtitleLanePanel.qml
        src/qml/components/panels/SubtitleTextPanel.qml
        src/qml/components/subtitles/SubtitleLaneToolbar.qml
        src/qml/components/subtitles/SubtitleLaneWaveform.qml
        src/qml/components/subtitles/SubtitleLaneCueBlock.qml
        src/qml/components/subtitles/SubtitleLaneView.qml
        src/qml/components/subtitles/SubtitleLaneInteraction.qml
        src/qml/components/subtitles/SubtitleCueGridToolbar.qml
        src/qml/components/subtitles/SubtitleWordPopover.qml
        src/qml/components/subtitles/SubtitleCueGridHeader.qml
        src/qml/components/subtitles/SubtitleCueGridRow.qml
        src/qml/components/subtitles/SubtitleTime.js
        src/qml/components/panels/SubtitleTimingPanel.qml
        src/qml/components/keyframes/KeyframeInputArea.qml
        src/qml/components/keyframes/KeyframesContextMenu.qml
        src/qml/components/keyframes/KeyframesCurvesInteraction.qml
        src/qml/components/keyframes/KeyframesCurvesView.qml
        src/qml/components/keyframes/KeyframesInteractionSurface.qml
        src/qml/components/keyframes/KeyframesLanesView.qml
        src/qml/components/keyframes/KeyframesMarquee.qml
        src/qml/components/keyframes/KeyframesPlayheadLine.qml
        src/qml/components/keyframes/KeyframesRuler.qml
        src/qml/components/keyframes/KeyframesStretchBox.qml
        src/qml/components/keyframes/KeyframesToolbar.qml
        src/qml/components/keyframes/KeyframesTreeRow.qml
        src/qml/components/keyframes/KeyframesValueScrubber.qml
        src/qml/components/color/GradeSlider.qml
        src/qml/components/color/ColorWheel.qml
        src/qml/components/color/CurveEditor.qml
        src/qml/components/nodes/NodeGraphEditor.qml
        src/qml/components/nodes/NodeCanvas.qml
        src/qml/components/nodes/NodeDelegate.qml
        src/qml/components/nodes/NodeInputControl.qml
        src/qml/components/nodes/NodeAngleDial.qml
        src/qml/components/nodes/EdgeLayer.qml
        src/qml/components/nodes/PortItem.qml
        src/qml/components/nodes/NodeMinimap.qml
        src/qml/components/nodes/QuickAddPopup.qml
        src/qml/components/panels/HistoryPanel.qml
        src/qml/components/panels/SourceViewerPanel.qml
        src/qml/components/panels/sourcelab/SourceLabViewerPanel.qml
        src/qml/components/panels/sourcelab/SourceLabBinPanel.qml
        src/qml/components/panels/sourcelab/SourceLabBinRow.qml
        src/qml/components/panels/sourcelab/SourceLabBinBadge.qml
        src/qml/components/panels/sourcelab/SourceLabBinFilterRow.qml
        src/qml/components/panels/sourcelab/SourceLabTrimPanel.qml
        src/qml/components/panels/sourcelab/SourceLabRangesPanel.qml
        src/qml/components/panels/sourcelab/SourceLabProcessPanel.qml
        src/qml/components/panels/sourcelab/SourceLabOutputPanel.qml
        src/qml/components/panels/sourcelab/SourceLabTime.js
        src/qml/components/panels/sourcelab/SourceLabCropOverlay.qml
        src/qml/components/panels/sourcelab/SourceLabCompareView.qml
        src/qml/components/panels/sourcelab/SourceLabPaneLabel.qml
        src/qml/components/panels/sourcelab/SourceLabTimecodeField.qml
        src/qml/components/panels/sourcelab/SourceLabTransport.qml
        src/qml/components/panels/sourcelab/SourceLabHandle.qml
        src/qml/components/panels/sourcelab/SourceLabWaveformLane.qml
        src/qml/components/panels/sourcelab/SourceLabRangeSpan.qml
        src/qml/components/panels/sourcelab/SourceLabOverview.qml
        src/qml/components/panels/sourcelab/SourceLabStrip.qml
        src/qml/components/panels/sourcelab/SourceLabRangeRow.qml
        src/qml/components/panels/sourcelab/SourceLabSection.qml
        src/qml/components/panels/sourcelab/SourceLabSliderRow.qml
        src/qml/components/panels/sourcelab/SourceLabCropSection.qml
        src/qml/components/panels/sourcelab/SourceLabSpeedSection.qml
        src/qml/components/panels/sourcelab/SourceLabAudioSection.qml
        src/qml/components/panels/sourcelab/SourceLabStabilizeSection.qml
        src/qml/components/panels/sourcelab/SourceLabEnhanceSection.qml
        src/qml/components/panels/sourcelab/SourceLabPlanCard.qml
        src/qml/components/panels/sourcelab/SourceLabProgressCard.qml
        src/qml/components/panels/sourcelab/SourceLabExportOptions.qml
        src/qml/components/panels/AgentLogPanel.qml
        src/qml/components/panels/AgentViewsPanel.qml
        src/qml/components/panels/AudioSheetPanel.qml
        src/qml/components/ImageViewer.qml
        src/qml/components/dialogs/ImageViewerDialog.qml
        src/qml/components/dialogs/BakesDialog.qml
        src/qml/components/dialogs/RenderQueueDialog.qml
        src/qml/components/timeline/TimelineClipItem.qml
        src/qml/components/timeline/PlayheadInterpolator.qml
        src/qml/components/timeline/TimelineTrackArea.qml
        src/qml/components/timeline/TimelineDropRouter.qml
        src/qml/components/timeline/VoiceoverTransportButton.qml
        src/qml/components/timeline/VoiceoverTransport.qml
        src/qml/components/timeline/VoiceoverTimerReadout.qml
        src/qml/components/timeline/VoiceoverStatus.qml
        src/qml/components/timeline/VoiceoverRecLabel.qml
        src/qml/components/timeline/VoiceoverRecDot.qml
        src/qml/components/timeline/VoiceoverMicPicker.qml
        src/qml/components/timeline/VoiceoverMicMenuItem.qml
        src/qml/components/timeline/VoiceoverLevelMeter.qml
        src/qml/components/timeline/VoiceoverGlow.qml
        src/qml/components/timeline/VoiceoverGainControl.qml
        src/qml/components/timeline/VoiceoverBarDivider.qml
        src/qml/components/timeline/TransformCoverageTint.qml
        src/qml/components/timeline/TrackHeaderWash.qml
        src/qml/components/timeline/TrackHeaderControls.qml
        src/qml/components/timeline/TrackHeaderLockButton.qml
        src/qml/components/timeline/TrackHeaderSoloButton.qml
        src/qml/components/timeline/TrackHeaderName.qml
        src/qml/components/timeline/TrackHeaderTypeStrip.qml
        src/qml/components/timeline/TrackHeaderSeparator.qml
        src/qml/components/timeline/TrackHeaderBottomResize.qml
        src/qml/components/timeline/TrackHeaderStateTint.qml
        src/qml/components/timeline/TrackHeaderRow.qml
        src/qml/components/timeline/TrackHeaderResizeHandle.qml
        src/qml/components/timeline/TrackHeaderRenameDialog.qml
        src/qml/components/timeline/TimelineBakeStrip.qml
        src/qml/components/timeline/TimelineBakeContextMenu.qml
        src/qml/components/timeline/TimelineWorkAreaBakeChip.qml
        src/qml/components/timeline/TrackHeaderMuteButton.qml
        src/qml/components/timeline/TrackHeaderOverflowButton.qml
        src/qml/components/timeline/TrackHeaderMicButton.qml
        src/qml/components/timeline/TrackHeaderLaneEye.qml
        src/qml/components/timeline/TrackHeaderLaneRow.qml
        src/qml/components/timeline/TrackHeaderLaneToggle.qml
        src/qml/components/timeline/TimelineLaneRibbons.qml
        src/qml/components/timeline/TrackHeaderInsertLine.qml
        src/qml/components/timeline/TrackHeaderHideButton.qml
        src/qml/components/timeline/TrackHeaderGrip.qml
        src/qml/components/timeline/TrackHeaderEdge.qml
        src/qml/components/timeline/TrackHeaderDeleteDialog.qml
        src/qml/components/timeline/TrackHeaderCoversMenu.qml
        src/qml/components/timeline/TrackHeaderContextMenu.qml
        src/qml/components/timeline/TrackHeaderCompactName.qml
        src/qml/components/timeline/TrackHeaderClipDisplayButton.qml
        src/qml/components/timeline/TrackHeaderChannelLanesButton.qml
        src/qml/components/timeline/TimelineWorkAreaShade.qml
        src/qml/components/timeline/TimelineWorkAreaOverlay.qml
        src/qml/components/timeline/TimelineWorkAreaEdge.qml
        src/qml/components/timeline/TimelineRegionBar.qml
        src/qml/components/timeline/TimelineRegionContextMenu.qml
        src/qml/components/timeline/TimelineRegionHandle.qml
        src/qml/components/timeline/TimelineTrimHandle.qml
        src/qml/components/timeline/TimelineSlipGesture.qml
        src/qml/components/timeline/TimelineTrimGrip.qml
        src/qml/components/timeline/TimelineTransitionRegion.qml
        src/qml/components/timeline/TimelineTransitionToffee.qml
        src/qml/components/timeline/TimelineCutButton.qml
        src/qml/components/timeline/TimelineTransitionDropOutline.qml
        src/qml/components/timeline/TimelineTrackTransformWash.qml
        src/qml/components/timeline/TimelineToolbarZoomSlider.qml
        src/qml/components/timeline/TimelineToolbarZoomReadout.qml
        src/qml/components/timeline/TimelineToolbarZoomControl.qml
        src/qml/components/timeline/TimelineToolbarToolButton.qml
        src/qml/components/timeline/TimelineToolbarTimecode.qml
        src/qml/components/timeline/TimelineToolbarSeparator.qml
        src/qml/components/timeline/TimelineSequenceTabs.qml
        src/qml/components/timeline/TimelineToolbarOverflowMenuItem.qml
        src/qml/components/timeline/TimelineToolbarOverflowButton.qml
        src/qml/components/timeline/TimelineToolbarHairline.qml
        src/qml/components/timeline/TimelineToolbarCustomizeRow.qml
        src/qml/components/timeline/TimelineToolbarCustomizeGrip.qml
        src/qml/components/timeline/TimelineToolbarCustomizeDivider.qml
        src/qml/components/timeline/TimelineToolbarActionSlot.qml
        src/qml/components/timeline/TimelineSpanBracketTick.qml
        src/qml/components/timeline/TimelineSpanBracketLine.qml
        src/qml/components/timeline/TimelineSpanBracketFoot.qml
        src/qml/components/timeline/TimelineSpanBracketDash.qml
        src/qml/components/timeline/TimelineSpanBracketChip.qml
        src/qml/components/timeline/TimelineSnapGuideLabel.qml
        src/qml/components/timeline/TimelineSnapGuide.qml
        src/qml/components/timeline/TimelineSeekStripFill.qml
        src/qml/components/timeline/TimelineSeekStripEdge.qml
        src/qml/components/timeline/TimelineSeekStrip.qml
        src/qml/components/timeline/TimelineWheel.js
        src/qml/components/timeline/TimelineRulerTick.qml
        src/qml/components/timeline/TimelineRuler.qml
        src/qml/components/timeline/TimelinePlayheadTip.qml
        src/qml/components/timeline/TimelinePlayheadTimecode.qml
        src/qml/components/timeline/TimelinePlayheadLine.qml
        src/qml/components/timeline/TimelinePlayheadHead.qml
        src/qml/components/timeline/TimelinePlayhead.qml
        src/qml/components/timeline/TimelineOverviewShade.qml
        src/qml/components/timeline/TimelineOverviewPlayhead.qml
        src/qml/components/timeline/TimelineOverviewMap.qml
        src/qml/components/timeline/TimelineOverviewFrame.qml
        src/qml/components/timeline/TimelineOverviewEdge.qml
        src/qml/components/timeline/TimelineOverviewBackground.qml
        src/qml/components/timeline/TimelineNewTrackGhostLane.qml
        src/qml/components/timeline/TimelineNewTrackGhostClip.qml
        src/qml/components/timeline/TimelineNewTrackGhostBoundary.qml
        src/qml/components/timeline/TimelineNewTrackGhost.qml
        src/qml/components/timeline/TimelineMarqueeRect.qml
        src/qml/components/timeline/TimelineLiveRecordingBlock.qml
        src/qml/components/timeline/TimelineLandingOutline.qml
        src/qml/components/timeline/TimelineGapHover.qml
        src/qml/components/timeline/TimelineFadeHandle.qml
        src/qml/components/timeline/TimelineVolumeLine.qml
        src/qml/components/timeline/TimelineEmptyState.qml
        src/qml/components/timeline/TimelineCutOverlay.qml
        src/qml/components/timeline/TimelineCursorRequest.qml
        src/qml/components/timeline/TimelineTransitionChevrons.qml
        src/qml/components/timeline/TimelineTransitionEar.qml
        src/qml/components/timeline/TimelineCutDoomGradient.qml
        src/qml/components/timeline/TimelineCutDash.qml
        src/qml/components/suggestions/ClipSuggestions.js
        src/qml/components/timeline/TimelineClipContextMenu.qml
        src/qml/components/timeline/TimelineKeyframeMenu.qml
        src/qml/components/timeline/TimelineAutoReframeDialog.qml
        src/qml/components/timeline/TimelineReplaceClipDialog.qml
        src/qml/components/timeline/TimelineBookmarkMarker.qml
        src/qml/components/timeline/TimelineMarkerNameEditor.qml
        src/qml/components/timeline/TimelineBookmarkLaneHighlight.qml
        src/qml/components/timeline/TimelineBookmarkContextMenu.qml
        src/qml/components/timeline/TimelineAdjustmentLaneStrip.qml
        src/qml/components/timeline/TimelineAdjustmentLaneChrome.qml
        src/qml/components/timeline/TimelineDisabledStripes.qml
        src/qml/components/timeline/SubtitleCueWaveform.qml
        src/qml/components/timeline/SubtitleCueSpan.qml
        src/qml/components/timeline/SubtitleCuePlayhead.qml
        src/qml/components/timeline/SubtitleCueGutter.qml
        src/qml/components/timeline/SubtitleCueEdgeGrip.qml
        src/qml/components/timeline/SubtitleCueBlock.qml
        src/qml/components/timeline/NewTrackMenuEntry.qml
        src/qml/components/timeline/MixerZoneGradient.qml
        src/qml/components/timeline/MixerStripToggle.qml
        src/qml/components/timeline/MixerPanControl.qml
        src/qml/components/timeline/MixerMeterTick.qml
        src/qml/components/timeline/MixerMeterChannel.qml
        src/qml/components/timeline/MixerLevelReadout.qml
        src/qml/components/timeline/MixerLevelMeter.qml
        src/qml/components/timeline/MixerFader.qml
        src/qml/components/timeline/MixerDbScale.qml
        src/qml/components/timeline/MixerChannelStrip.qml
        src/qml/components/timeline/MixerChannelName.qml
        src/qml/components/timeline/MixerChannelDivider.qml
        src/qml/components/timeline/MixerChannelArmTint.qml
        src/qml/components/timeline/ClipFilmstripTile.qml
        src/qml/components/controls/IconGlyph.qml
        src/qml/components/controls/ThemeSlot.qml
        src/qml/components/controls/IconButton.qml
        src/qml/components/shell/PanelFrame.qml
        src/qml/components/shell/PanelSplitHandle.qml
        src/qml/components/ClipFilmstrip.qml
        src/qml/components/controls/AppScrollBar.qml
        src/qml/components/controls/KineticWheel.qml
        src/qml/components/KeyframeDiamond.qml
        src/qml/components/ChannelKeyButton.qml
        src/qml/components/Vec2Param.qml
        src/qml/components/PropertyKeyframeRow.qml
        src/qml/components/CurveField.qml
        src/qml/components/EasingPicker.qml
        src/qml/components/EasingPickerPopup.qml
        src/qml/components/EasingThumb.qml
        src/qml/components/EasingTile.qml
        src/qml/components/KeyframeGraph.qml
        src/qml/components/SubtitleCueLane.qml
        src/qml/components/shell/ShortcutCaptureField.qml
        src/qml/components/shell/ShortcutChip.qml
        src/qml/components/shell/WorkspaceLink.qml
        src/qml/components/shell/WorkspaceMenuItem.qml
        src/qml/components/shell/WorkspaceBackPill.qml
        src/qml/components/ColorSwatchField.qml
        src/qml/components/controls/ThemedColorDialog.qml
        src/qml/components/ColorEyedropper.qml
        src/qml/components/EffectBrowser.qml
        src/qml/components/UserPackageImporter.qml
        src/qml/components/AudioEffectBrowser.qml
        src/qml/components/EffectTemplateBrowser.qml
        src/qml/components/controls/ThemedSlider.qml
        src/qml/components/controls/ThemedTextField.qml
        src/qml/components/controls/ThemedNumberField.qml
        src/qml/components/controls/ScrubArea.qml
        src/qml/components/controls/ThemedTextArea.qml
        src/qml/components/SubtitleEditor.qml
        src/qml/components/controls/ThemedComboBox.qml
        src/qml/components/FontPicker.qml
        src/qml/components/CollapsibleSection.qml
        src/qml/components/TextStylePackThumb.qml
        src/qml/components/TextStylePackPicker.qml
        src/qml/components/dialogs/NameDialog.qml
        src/qml/components/EmojiPicker.qml
        src/qml/components/controls/ThemedButton.qml
        src/qml/components/controls/ThemedChip.qml
        src/qml/components/controls/AccentSwatches.qml
        src/qml/components/controls/InlineTip.qml
        src/qml/components/controls/ScrollStrip.qml
        src/qml/components/controls/ThemedProgressBar.qml
        src/qml/components/MediaPill.qml
        src/qml/components/shell/VfrWarning.qml
        src/qml/components/controls/ThemedLabel.qml
        src/qml/components/controls/ThemedDialog.qml
        src/qml/components/shell/ToolWindow.qml
        src/qml/components/shell/AppWindow.qml
        src/qml/components/shell/EditorWindow.qml
        src/qml/components/shell/LazyLoader.qml
        src/qml/components/android/AndroidLifecycle.qml
        src/qml/components/dialogs/AccelerationFailedDialog.qml
        src/qml/components/dialogs/MissingAddonsDialog.qml
        src/qml/components/dialogs/MissingFontsDialog.qml
        src/qml/components/dialogs/AboutDialog.qml
        src/qml/components/dialogs/HelpDialog.qml
        src/qml/components/dialogs/UpdateDialog.qml
        src/qml/components/dialogs/DebugInfoDialog.qml
        src/qml/components/dialogs/ThemeTrustDialog.qml
        src/qml/components/preview/PlaybackStatsOverlay.qml
        src/qml/components/preview/transport/PreviewTransportTimecode.qml
        src/qml/components/preview/transport/PreviewTransportStepForwardButton.qml
        src/qml/components/preview/transport/PreviewTransportStepBackButton.qml
        src/qml/components/preview/transport/PreviewTransportRewindButton.qml
        src/qml/components/preview/transport/PreviewTransportPlayButton.qml
        src/qml/components/preview/transport/PreviewTransportLoopButton.qml
        src/qml/components/preview/transport/PreviewTransportFullscreenButton.qml
        src/qml/components/preview/transport/PreviewTransportFastForwardButton.qml
        src/qml/components/preview/transport/PreviewTransportGoToStartButton.qml
        src/qml/components/preview/transport/PreviewTransportGoToEndButton.qml
        src/qml/components/preview/transform/TransformOverlaySnapGuide.qml
        src/qml/components/preview/text/InlineTextSelectionHandle.qml
        src/qml/components/preview/status/PreviewVoiceoverBadge.qml
        src/qml/components/preview/status/PreviewGapCaption.qml
        src/qml/components/preview/status/PreviewCompactGpuCaption.qml
        src/qml/components/preview/stats/PlaybackStatsLine.qml
        src/qml/components/preview/osd/PreviewOsdZoomChip.qml
        src/qml/components/preview/osd/PreviewOsdOptionsButton.qml
        src/qml/components/preview/osd/PreviewOsdGuidesButton.qml
        src/qml/components/preview/osd/PreviewOsdGuideMenuButton.qml
        src/qml/components/preview/osd/PreviewOsdCluster.qml
        src/qml/components/preview/options/PreviewOptionsRowLabel.qml
        src/qml/components/preview/options/PreviewOptionsDecodeWarning.qml
        src/qml/components/preview/options/PreviewOptionsDecodeDialog.qml
        src/qml/components/preview/multicam/MulticamTimecodeLabel.qml
        src/qml/components/preview/multicam/MulticamProgramSegment.qml
        src/qml/components/preview/multicam/MulticamProgramBadge.qml
        src/qml/components/preview/multicam/MulticamLaneTrack.qml
        src/qml/components/preview/multicam/MulticamLanePlayhead.qml
        src/qml/components/preview/multicam/MulticamAngleTile.qml
        src/qml/components/preview/multicam/MulticamAngleCaption.qml
        src/qml/components/preview/multicam/MulticamAngleBadge.qml
        src/qml/components/preview/media/MediaPreviewTrimSpan.qml
        src/qml/components/preview/media/MediaPreviewTrimShade.qml
        src/qml/components/preview/media/MediaPreviewTrimHandle.qml
        src/qml/components/preview/media/MediaPreviewSavingScrim.qml
        src/qml/components/preview/media/MediaPreviewRulerTick.qml
        src/qml/components/preview/media/MediaPreviewResolutionPill.qml
        src/qml/components/preview/media/MediaPreviewPlayheadLine.qml
        src/qml/components/preview/media/MediaPreviewPlayheadCap.qml
        src/qml/components/preview/media/MediaPreviewGradeChip.qml
        src/qml/components/preview/media/MediaPreviewAudioPlaceholder.qml
        src/qml/components/preview/media/MediaPreviewView.qml
        src/qml/components/preview/mask/MaskOverlayRotateHandle.qml
        src/qml/components/preview/mask/MaskOverlayResizeGrip.qml
        src/qml/components/preview/mask/MaskOverlayOutline.qml
        src/qml/components/preview/mask/MaskOverlayFeatherRing.qml
        src/qml/components/preview/mask/MaskOverlayFeatherHandle.qml
        src/qml/components/preview/mask/MaskOverlayRoundnessHandle.qml
        src/qml/components/preview/mask/MaskOverlaySplitSide.qml
        src/qml/components/preview/mask/MaskOverlayEmptyHint.qml
        src/qml/components/preview/mask/MaskOverlayClipBounds.qml
        src/qml/components/preview/mask/MaskOverlayBarEdge.qml
        src/qml/components/preview/mask/MaskOverlayBarBand.qml
        src/qml/components/preview/guides/GuidesPopoverSetRow.qml
        src/qml/components/preview/guides/GuidesPopoverSectionLabel.qml
        src/qml/components/preview/guides/GuidesPopoverReadOnlyNote.qml
        src/qml/components/preview/guides/GuidesPopoverPercentField.qml
        src/qml/components/preview/guides/GuidesPopoverMarginFields.qml
        src/qml/components/preview/guides/GuidesPopoverLinePosition.qml
        src/qml/components/preview/guides/GuidesPopoverItemRow.qml
        src/qml/components/preview/guides/GuidesPopoverItemHeader.qml
        src/qml/components/preview/guides/GuidesPopoverDivider.qml
        src/qml/components/preview/guides/GuidesPopoverColorRow.qml
        src/qml/components/preview/guides/GuidesPopoverAspectFields.qml
        src/qml/components/preview/guides/GuideEditHighlight.qml
        src/qml/components/preview/guides/GuideEditBar.qml
        src/qml/components/preview/guides/GuideEditAddStrip.qml
        src/qml/components/preview/gizmo/TransformGizmoStroke.qml
        src/qml/components/preview/gizmo/TransformGizmoPivot.qml
        src/qml/components/preview/gizmo/TransformGizmoHead.qml
        src/qml/components/preview/gizmo/TransformGizmoHandle.qml
        src/qml/components/preview/depth/DepthLight3dKnob.qml
        src/qml/components/preview/depth/DepthLight3dAimRing.qml
        src/qml/components/preview/depth/DepthEffectLightKnob.qml
        src/qml/components/preview/depth/DepthEffectFocusReticle.qml
        src/qml/components/preview/depth/DepthEffectAimRing.qml
        src/qml/components/preview/depth/DepthEffectAimLine.qml
        src/qml/components/preview/crop/CropOverlaySizeBadge.qml
        src/qml/components/preview/crop/CropOverlayHint.qml
        src/qml/components/preview/axis/ViewAxisShaft.qml
        src/qml/components/preview/axis/ViewAxisKnob.qml
        src/qml/components/preview/axis/ViewAxisDisc.qml
        src/qml/components/preview/PreviewFullscreenTransportScrim.qml
        src/qml/components/preview/PreviewDropClipFrame.qml
        src/qml/components/preview/PreviewDropCanvasFrame.qml
        src/qml/components/preview/GuideLayerMark.qml
        src/qml/components/dialogs/ProjectSetupDialog.qml
        src/qml/components/dialogs/LayoutChooserDialog.qml
        src/qml/components/dialogs/LanguageChooserDialog.qml
        src/qml/components/shell/AgentAccessControls.qml
        src/qml/components/dialogs/AgentAccessDialog.qml
        src/qml/components/dialogs/VideoSizeDialog.qml
        src/qml/components/shell/VideoSizeControls.qml
        src/qml/components/dialogs/ProjectPropertiesDialog.qml
        src/qml/components/dialogs/ProjectHealthDialog.qml
        src/qml/components/shell/SettingsPane.qml
        src/qml/components/android/SheetActionRow.qml
        src/qml/components/android/SheetActionTile.qml
        src/qml/components/android/AndroidTopBarTitleButton.qml
        src/qml/components/android/AndroidTopBarExportButton.qml
        src/qml/components/android/AndroidTopBarCountBadge.qml
        src/qml/components/android/AndroidTimelineWorkArea.qml
        src/qml/components/android/AndroidTimelineTransitionMark.qml
        src/qml/components/android/AndroidTimelineTrackWash.qml
        src/qml/components/android/AndroidTimelineSnapGuide.qml
        src/qml/components/android/AndroidTimelineTrimNudge.qml
        src/qml/components/android/AndroidTimelineRulerTick.qml
        src/qml/components/android/AndroidTimelineRuler.qml
        src/qml/components/android/AndroidTimelinePlayhead.qml
        src/qml/components/android/AndroidTimelineNewTrackGhost.qml
        src/qml/components/android/AndroidTimelineLiveRecording.qml
        src/qml/components/android/AndroidTimelineLaneBar.qml
        src/qml/components/android/AndroidTimelineGapPress.qml
        src/qml/components/android/AndroidTimelineDropGhost.qml
        src/qml/components/android/AndroidTimelineBookmarkFlag.qml
        src/qml/components/android/AndroidTimelineAdjustmentStrip.qml
        src/qml/components/android/AndroidTextEditBar.qml
        src/qml/components/android/AndroidSheetScrim.qml
        src/qml/components/android/AndroidSheetHeader.qml
        src/qml/components/android/AndroidSheetHandle.qml
        src/qml/components/android/AndroidSheetDragArea.qml
        src/qml/components/android/AndroidSheetActionTileFace.qml
        src/qml/components/android/AndroidSheetActionSwitch.qml
        src/qml/components/android/AndroidSheetActionMark.qml
        src/qml/components/android/AndroidSheetActionIconTile.qml
        src/qml/components/android/AndroidRailButton.qml
        src/qml/components/android/AndroidRailAddButton.qml
        src/qml/components/android/AndroidPreviewTransport.qml
        src/qml/components/android/AndroidPreviewOptionsStrip.qml
        src/qml/components/android/AndroidPreviewLetterbox.qml
        src/qml/components/android/AndroidOnMediaReadout.qml
        src/qml/components/android/AndroidMoreToolsHeading.qml
        src/qml/components/android/AndroidMediaTrimHandle.qml
        src/qml/components/android/AndroidMediaSavingScrim.qml
        src/qml/components/android/AndroidMediaPreviewHeader.qml
        src/qml/components/android/AndroidMediaPlayBadge.qml
        src/qml/components/android/AndroidLinkBusyStatus.qml
        src/qml/components/android/AndroidLayoutTemplateCard.qml
        src/qml/components/android/AndroidLayoutSummarySwatch.qml
        src/qml/components/android/AndroidLayoutSectionLabel.qml
        src/qml/components/android/AndroidHomeRecentCard.qml
        src/qml/components/android/AndroidPageSection.qml
        src/qml/components/android/AndroidTabStrip.qml
        src/qml/components/android/AndroidTextTabs.qml
        src/qml/components/android/AndroidInfoButton.qml
        src/qml/components/android/AndroidSliderRow.qml
        src/qml/components/android/AndroidDownloadJobRow.qml
        src/qml/components/android/AndroidToolPage.qml
        src/qml/components/android/AndroidClipRangeBar.qml
        src/qml/components/android/AndroidSubPage.qml
        src/qml/components/android/AndroidRemotePage.qml
        src/qml/components/android/RemoteJogWheel.qml
        src/qml/components/android/AndroidHomeTab.qml
        src/qml/components/android/AndroidMyVideosTab.qml
        src/qml/components/android/pages/AndroidAddPage.qml
        src/qml/components/android/pages/AndroidMarketplacePage.qml
        src/qml/components/android/pages/AndroidExtrasPage.qml
        src/qml/components/android/pages/AndroidStickerPage.qml
        src/qml/components/android/pages/AndroidTransformPage.qml
        src/qml/components/android/pages/AndroidTextEditPage.qml
        src/qml/components/android/pages/AndroidAnimationPage.qml
        src/qml/components/android/pages/AndroidBlendingPage.qml
        src/qml/components/android/pages/AndroidDetailsPage.qml
        src/qml/components/android/pages/AndroidSubtitlesPage.qml
        src/qml/components/android/pages/AndroidCaptionsPage.qml
        src/qml/components/android/pages/AndroidShapeStylePage.qml
        src/qml/components/android/pages/AndroidStabilizePage.qml
        src/qml/components/android/pages/AndroidMotionPage.qml
        src/qml/components/android/pages/AndroidModel3dPage.qml
        src/qml/components/android/pages/AndroidPdfPage.qml
        src/qml/components/android/pages/AndroidCameraPage.qml
        src/qml/components/android/pages/AndroidLightPage.qml
        src/qml/components/android/pages/AndroidProceduralPage.qml
        src/qml/components/android/pages/AndroidEnvironmentPage.qml
        src/qml/components/android/pages/AndroidMaskEditPage.qml
        src/qml/components/android/pages/AndroidTransitionPage.qml
        src/qml/components/android/pages/AndroidAudioEffectsPage.qml
        src/qml/components/android/pages/AndroidVolumePage.qml
        src/qml/components/android/pages/AndroidSpeedPage.qml
        src/qml/components/android/pages/AndroidFiltersPage.qml
        src/qml/components/android/pages/AndroidAdjustPage.qml
        src/qml/components/android/pages/AndroidShapePage.qml
        src/qml/components/android/pages/AndroidTextPage.qml
        src/qml/components/android/pages/AndroidMaskPage.qml
        src/qml/components/android/pages/AndroidCropPage.qml
        src/qml/components/android/pages/AndroidBackgroundPage.qml
        src/qml/components/android/AndroidCropHint.qml
        src/qml/components/android/AndroidComposerTimingEdge.qml
        src/qml/components/android/AndroidClipToolbarSlot.qml
        src/qml/components/android/AndroidClipToolbarHint.qml
        src/qml/components/android/AndroidAttentionDot.qml
        src/qml/components/dialogs/SettingsDialog.qml
        src/qml/components/dialogs/ShellSwitchDialog.qml
        src/qml/components/dialogs/PasteAttributesDialog.qml
        src/qml/components/dialogs/PackageProgressDialog.qml
        src/qml/components/dialogs/ProjectLoadDialog.qml
        src/qml/components/dialogs/ExportDialog.qml
        src/qml/components/dialogs/ExportProgressDialog.qml
        src/qml/components/dialogs/CollectMediaDialog.qml
        src/qml/components/dialogs/BeatCutDialog.qml
        src/qml/components/dialogs/ImageSequenceDialog.qml
        src/qml/components/dialogs/ReverseProgressDialog.qml
        src/qml/components/dialogs/SubtitleProgressDialog.qml
        src/qml/components/shell/CircularProgress.qml
        src/qml/components/dialogs/RecoveryDialog.qml
        src/qml/components/dialogs/RestoreVersionDialog.qml
        src/qml/components/dialogs/LoadReportDialog.qml
        src/qml/components/dialogs/UnsavedChangesDialog.qml
        src/qml/components/dialogs/PasteAttributesVideoSection.qml
        src/qml/components/dialogs/PasteAttributesTransitionsSection.qml
        src/qml/components/dialogs/PasteAttributesAudioSection.qml
        src/qml/components/dialogs/MissingAddonsRow.qml
        src/qml/components/dialogs/LayoutChooserTemplateRow.qml
        src/qml/components/dialogs/LayoutChooserCategoryButton.qml
        src/qml/components/dialogs/ExportDialogWorkAreaCheck.qml
        src/qml/components/dialogs/ExportDialogSpatialRow.qml
        src/qml/components/dialogs/ExportDialogVideoSection.qml
        src/qml/components/dialogs/ExportDialogModeBar.qml
        src/qml/components/dialogs/ExportDialogGifSection.qml
        src/qml/components/dialogs/ExportDialogAudioSection.qml
        src/qml/components/dialogs/ExportDialogSizeEstimate.qml
        src/qml/components/dialogs/DebugInfoSystemTab.qml
        src/qml/components/dialogs/DebugInfoPlaybackTab.qml
        src/qml/components/dialogs/DebugInfoBenchRow.qml
        src/qml/components/UpscaleModelCard.qml
        src/qml/components/shell/RecentProjectsPopup.qml
        src/qml/components/shell/StartScreen.qml
        src/qml/components/NewTrackMenu.qml
        src/qml/components/shell/GlobalSearchPopup.qml
        src/qml/components/shell/ToastHost.qml
        src/qml/components/shell/ToastInputShield.qml
        src/qml/components/shell/NotificationList.qml
        src/qml/components/shell/NotificationsPopup.qml
        src/qml/components/shell/EmptyState.qml
        src/qml/components/shell/TouchLiftArea.qml
        src/qml/components/shell/TouchDragGhost.qml
        src/qml/components/shell/SkeletonBox.qml
        src/qml/components/controls/ThemedSwitch.qml
        src/qml/components/controls/SurfaceLearnArea.qml
        src/qml/components/controls/ThemedCheckBox.qml
        src/qml/components/controls/ThemedToggleButton.qml
        src/qml/components/controls/ThemedToolTip.qml
        src/qml/components/controls/RichToolTip.qml
        src/qml/components/controls/ThemedContextMenu.qml
        src/qml/components/controls/ThemedMenuItem.qml
        src/qml/components/controls/ThemedMenuSeparator.qml
        src/qml/components/controls/ThemedSliderHandle.qml
        src/qml/components/controls/ThemedComboBoxDelegate.qml
        src/qml/components/controls/ThemedColorDialogThumb.qml
        src/qml/components/shell/LabelledProgressRing.qml
        src/qml/components/shell/StartScreenTitle.qml
        src/qml/components/shell/StartScreenRecents.qml
        src/qml/components/shell/StartScreenProjectRow.qml
        src/qml/components/shell/StartScreenActions.qml
        src/qml/components/shell/SettingsAboutPage.qml
        src/qml/components/shell/SettingsAiPage.qml
        src/qml/components/shell/SettingsAppearanceActions.qml
        src/qml/components/shell/SettingsAppearancePage.qml
        src/qml/components/shell/SettingsAppearanceTranslucency.qml
        src/qml/components/shell/SettingsAudioPage.qml
        src/qml/components/shell/SettingsCloudProvidersSection.qml
        src/qml/components/shell/SettingsGeneralPage.qml
        src/qml/components/shell/SettingsGroupHeader.qml
        src/qml/components/shell/SettingsKeymapPage.qml
        src/qml/components/shell/SettingsExportPage.qml
        src/qml/components/shell/SettingsFarmPage.qml
        src/qml/components/shell/SettingsNetworkPage.qml
        src/qml/components/shell/SettingsNotificationsPage.qml
        src/qml/components/shell/SettingsPersonalizePage.qml
        src/qml/components/shell/SettingsStoragePage.qml
        src/qml/components/shell/StorageUsageView.qml
        src/qml/components/shell/SettingsSurfacesPage.qml
        src/qml/components/shell/SurfaceDeviceBindings.qml
        src/qml/components/shell/SettingsPage.qml
        src/qml/components/shell/SettingsPerformancePage.qml
        src/qml/components/shell/SettingsPreviewPage.qml
        src/qml/components/shell/SettingsControllersPage.qml
        src/qml/components/shell/ControllerTestView.qml
        src/qml/components/shell/SettingsRow.qml
        src/qml/components/shell/SearchAnchor.qml
        src/qml/components/quicksetup/QuickSetupStepIndicator.qml
        src/qml/components/quicksetup/QuickSetupCard.qml
        src/qml/components/quicksetup/QuickSetupPage.qml
        src/qml/components/quicksetup/QuickSetupWelcomePage.qml
        src/qml/components/quicksetup/QuickSetupThemePage.qml
        src/qml/components/quicksetup/QuickSetupScalePage.qml
        src/qml/components/quicksetup/QuickSetupMakePage.qml
        src/qml/components/quicksetup/QuickSetupExperiencePage.qml
        src/qml/components/quicksetup/QuickSetupAgenticPage.qml
        src/qml/components/quicksetup/QuickSetupFinishPage.qml
        src/qml/components/quicksetup/QuickSetupChoiceCard.qml
        src/qml/components/quicksetup/QuickSetupDownloads.qml
        src/qml/components/quicksetup/QuickSetupAddonRow.qml
        src/qml/components/quicksetup/QuickSetupMockEditor.qml
        src/qml/components/interchange/InterchangeFormatList.qml
        src/qml/components/interchange/InterchangeGapList.qml
        src/qml/components/interchange/InterchangeReportView.qml
        src/qml/components/interchange/InterchangeStabilityChip.qml
        src/qml/components/extras/ExtrasIcon.qml
        src/qml/components/extras/ExtrasIconTile.qml
        src/qml/components/extras/ExtrasCard.qml
        src/qml/components/extras/ExtrasDetail.qml
        src/qml/components/extras/ExtrasInstallBar.qml
        src/qml/components/extras/ExtrasStore.qml
        src/qml/components/shell/SettingsThemeEntry.qml
        src/qml/components/shell/SettingsThemeList.qml
        src/qml/components/shell/SettingsTimelinePage.qml
        src/qml/components/shell/SegmentationFrameColumn.qml
        src/qml/components/shell/SegmentationControlColumn.qml
        src/qml/components/shell/RestoreUpscalerPicker.qml
        src/qml/components/shell/RestoreControlColumn.qml
        src/qml/components/shell/RestoreCompareView.qml
        src/qml/components/shell/RecentProjectsProjectRow.qml
        src/qml/components/shell/RecentProjectsActionRow.qml
        src/qml/components/shell/NotificationUpdateRow.qml
        src/qml/components/shell/NotificationHistoryRow.qml
        src/qml/components/shell/MainOverlayInputGuard.qml
        src/qml/components/shell/MainMacMenuBar.qml
        src/qml/components/shell/MainAndroidMediaPreviewOverlay.qml
        src/qml/components/shell/GlobalSearchResultRow.qml
        src/qml/components/shell/EditorWorkspace.qml
        src/qml/components/shell/workspaces/PanelPool.qml
        src/qml/components/shell/workspaces/FloatingPanelWindow.qml
        src/qml/components/shell/workspaces/WorkspaceCell.qml
        src/qml/components/shell/workspaces/WorkspaceHost.qml
        src/qml/components/shell/workspaces/WorkspacePlaceholderPanel.qml
        src/qml/components/shell/workspaces/WorkspaceSlot.qml
        src/qml/components/shell/workspaces/WorkspaceSplit.qml
        src/qml/components/shell/workspaces/WorkspaceWindow.qml
        src/qml/components/shell/workspaces/designer/DesignerDragArea.qml
        src/qml/components/shell/workspaces/designer/DesignerNode.qml
        src/qml/components/shell/workspaces/designer/DesignerSlot.qml
        src/qml/components/shell/workspaces/designer/DesignerTree.js
        src/qml/components/shell/workspaces/designer/DesignerWorkspaceList.qml
        src/qml/components/shell/workspaces/designer/WorkspaceDesigner.qml
        src/qml/components/shell/SettingsWorkspacesPage.qml
        src/qml/components/shell/EditorHeaderSettingsButton.qml
        src/qml/components/shell/EditorHeaderHelpButton.qml
        src/qml/components/shell/EditorHeaderWorkspaceButton.qml
        src/qml/components/shell/AppSettingsMenu.qml
        src/qml/components/shell/EditorHeaderVideoButton.qml
        src/qml/components/shell/VideoMenu.qml
        src/qml/components/shell/EditorHeaderSeparator.qml
        src/qml/components/shell/EditorHeaderSearchField.qml
        src/qml/components/shell/EditorHeaderProjectsButton.qml
        src/qml/components/shell/ProjectFolderBanner.qml
        src/qml/components/shell/SceneCodeBanner.qml
        src/qml/components/dialogs/TemplateRenderDialog.qml
        src/qml/components/shell/EditorHeaderNotificationsButton.qml
        src/qml/components/shell/EditorHeaderHairline.qml
        src/qml/components/shell/EditorHeaderExtrasWave.qml
        src/qml/components/shell/EditorHeaderExtrasButton.qml
        src/qml/components/shell/EditorHeaderExportButton.qml
        src/qml/components/shell/EditorHeaderExportBadge.qml
        src/qml/components/shell/EditorHeaderDownloadsButton.qml
        src/qml/components/shell/DenoiseWaveformLane.qml
        src/qml/components/denoise/DenoiseView.qml
        src/qml/components/voiceisolation/VoiceIsolationView.qml
        src/qml/components/repair/MediaRepairFilesPanel.qml
        src/qml/components/repair/MediaRepairMapPanel.qml
        src/qml/components/repair/MediaRepairInspectorPanel.qml
        src/qml/components/repair/MediaRepairReportPanel.qml
        src/qml/components/repair/MediaRepairOutputPanel.qml
    RESOURCES
        # UI chrome: interface font and Lucide SVG icons (always needed, including before addons).
        # Static instances rather than the variable Inter: on Windows Qt registers application
        # fonts through GDI before converting them to a DirectWrite face, and GDI cannot express a
        # variable instance, so the face Qt rasterised with stopped matching the glyph indices it
        # had looked up (issues #115, #162). Regenerate with scripts/gen-ui-font.py.
        resources/fonts/InterUI-Regular.ttf
        resources/fonts/InterUI-Medium.ttf
        resources/fonts/InterUI-SemiBold.ttf
        resources/fonts/InterUI-Bold.ttf
        resources/fonts/InterUI-Italic.ttf
        ${DRIFT_LUCIDE_ICONS}
)

# qmlcachegen 6.12.0 segfaults in its AOT lookup validation (QQmlJSLookupSignaturesRecorder::cantDesync)
# when a function reads a FINAL QVariantMap property into a local and tests `!x || !x.field`. The
# validation code is new in 6.12 and the flag does not exist before it, so this keeps 6.11's output.
if(Qt6Qml_VERSION VERSION_GREATER_EQUAL 6.12)
    set_property(TARGET drift APPEND PROPERTY QT_QMLCACHEGEN_ARGUMENTS --no-aot-validation)
endif()

if(DRIFT_QML_PREVIEWS AND NOT ANDROID AND NOT EMSCRIPTEN)
    file(GLOB_RECURSE DRIFT_QML_PREVIEW_FIXTURES CONFIGURE_DEPENDS
        RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" src/qml/*_Preview.qml)
    # Fixtures are dev-only and loaded at runtime by the preview checks; AOT-compiling ~500 of
    # them doubled the CI build (qmlcachegen output is not ccache-able) for no runtime benefit.
    set_source_files_properties(src/qml/PreviewHost.qml src/qml/PreviewMockData.qml ${DRIFT_QML_PREVIEW_FIXTURES}
        PROPERTIES QT_QML_SKIP_CACHEGEN TRUE)
    qt_target_qml_sources(drift QML_FILES
        src/qml/PreviewHost.qml
        src/qml/PreviewMockData.qml
        ${DRIFT_QML_PREVIEW_FIXTURES}
    )
    # Previews only build in Debug, so their strings would make the catalogues depend on build type.
    set_property(TARGET drift APPEND PROPERTY QT_EXCLUDE_SOURCES_FROM_TRANSLATION
        src/qml/PreviewHost.qml src/qml/PreviewMockData.qml ${DRIFT_QML_PREVIEW_FIXTURES})
    target_compile_definitions(drift PRIVATE DRIFT_QML_PREVIEWS)
    target_compile_definitions(drift PRIVATE
        "DRIFT_PREVIEW_MEDIA_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/data/preview-media\"")
endif()

target_link_libraries(drift PRIVATE
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::QuickEffects
    Qt6::Multimedia
    Qt6::Gui
    Qt6::Svg
    Qt6::Widgets
    Qt6::Concurrent
    Qt6::Network
    driftapp
    driftcore
    driftengine
    driftscenegraph
    ${DRIFT_ZSTD_TARGET}
)
# Mouse-look for 3D fly mode on Wayland binds zwp_pointer_constraints_v1 and zwp_relative_pointer_v1
# directly. It needs Qt's Wayland client (for the native window interface), libwayland-client and
# the scanner plus protocol XML; without any of them the pointer-lock service falls back to the
# warp-to-centre path or reports itself unsupported.
if(UNIX AND NOT APPLE AND NOT ANDROID AND NOT EMSCRIPTEN)
    find_package(Qt6 COMPONENTS WaylandClient GuiPrivate QUIET)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND AND Qt6WaylandClient_FOUND AND TARGET Qt6::GuiPrivate)
        pkg_check_modules(DRIFT_WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
        pkg_get_variable(_drift_wl_protocols wayland-protocols pkgdatadir)
        find_program(DRIFT_WAYLAND_SCANNER wayland-scanner)
        set(_drift_wl_constraints "${_drift_wl_protocols}/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml")
        set(_drift_wl_relative "${_drift_wl_protocols}/unstable/relative-pointer/relative-pointer-unstable-v1.xml")
        if(DRIFT_WAYLAND_CLIENT_FOUND AND DRIFT_WAYLAND_SCANNER AND EXISTS "${_drift_wl_constraints}"
           AND EXISTS "${_drift_wl_relative}")
            set(_drift_wl_dir "${CMAKE_CURRENT_BINARY_DIR}/wayland-protocols")
            file(MAKE_DIRECTORY "${_drift_wl_dir}")
            set(_drift_wl_sources "")
            foreach(_xml IN ITEMS "${_drift_wl_constraints}" "${_drift_wl_relative}")
                get_filename_component(_name "${_xml}" NAME_WE)
                add_custom_command(
                    OUTPUT "${_drift_wl_dir}/${_name}-client-protocol.h" "${_drift_wl_dir}/${_name}-protocol.c"
                    COMMAND "${DRIFT_WAYLAND_SCANNER}" client-header "${_xml}" "${_drift_wl_dir}/${_name}-client-protocol.h"
                    COMMAND "${DRIFT_WAYLAND_SCANNER}" private-code "${_xml}" "${_drift_wl_dir}/${_name}-protocol.c"
                    DEPENDS "${_xml}"
                    VERBATIM)
                list(APPEND _drift_wl_sources "${_drift_wl_dir}/${_name}-protocol.c" "${_drift_wl_dir}/${_name}-client-protocol.h")
            endforeach()
            target_sources(drift PRIVATE src/app/platform/PointerLock_wayland.cpp ${_drift_wl_sources})
            target_include_directories(drift PRIVATE "${_drift_wl_dir}")
            target_link_libraries(drift PRIVATE PkgConfig::DRIFT_WAYLAND_CLIENT Qt6::GuiPrivate)
            target_compile_definitions(drift PRIVATE DRIFT_HAVE_WAYLAND_LOCK)
            message(STATUS "Pointer lock: Wayland pointer constraints enabled")
        endif()
    endif()
endif()
if(APPLE)
    target_link_libraries(drift PRIVATE "-framework ApplicationServices")
endif()

# Game controllers on desktop go through SDL3, initialised with the gamepad and sensor subsystems
# only (no SDL video, window or audio). An installed SDL3 is used as is; otherwise DRIFT_SDL_DIR
# (a source tree, as JUCE's) or a download gives a trimmed static build. Android reads controllers
# from the activity's InputDevice events instead, and wasm has none.
if(NOT ANDROID AND NOT EMSCRIPTEN)
    option(DRIFT_WITH_SDL "Game controller support through SDL3" ON)
    option(DRIFT_FETCH_SDL "Download SDL3 when it is not installed and DRIFT_SDL_DIR is not set" ON)
    set(DRIFT_SDL_DIR "" CACHE STRING "SDL3 source tree - absolute, or relative to this file")
    set(DRIFT_SDL_TAG "release-3.2.0" CACHE STRING "SDL3 release tag to fetch when SDL3 is not installed (pinned in third_party/sources.lock)")
    if(DRIFT_WITH_SDL)
        set(_drift_sdl_target "")
        if(DRIFT_SDL_DIR)
            if(IS_ABSOLUTE "${DRIFT_SDL_DIR}")
                set(_drift_sdl_src "${DRIFT_SDL_DIR}")
            else()
                set(_drift_sdl_src "${CMAKE_CURRENT_SOURCE_DIR}/${DRIFT_SDL_DIR}")
            endif()
            if(NOT EXISTS "${_drift_sdl_src}/CMakeLists.txt")
                message(FATAL_ERROR "DRIFT_SDL_DIR=${DRIFT_SDL_DIR} does not point at an SDL3 source tree")
            endif()
        else()
            find_package(SDL3 CONFIG QUIET)
            if(TARGET SDL3::SDL3)
                set(_drift_sdl_target SDL3::SDL3)
                message(STATUS "SDL3: using ${SDL3_DIR}")
            elseif(DRIFT_FETCH_SDL)
                include(FetchContent)
                drift_pinned_fetch_args(_drift_sdl_fetch "sdl3@${DRIFT_SDL_TAG}")
                FetchContent_Declare(SDL3 ${_drift_sdl_fetch})
                message(STATUS "SDL3: fetching ${DRIFT_SDL_TAG}")
            endif()
        endif()
        if(NOT _drift_sdl_target AND (_drift_sdl_src OR DRIFT_FETCH_SDL))
            set(SDL_SHARED OFF CACHE BOOL "" FORCE)
            set(SDL_STATIC ON CACHE BOOL "" FORCE)
            set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
            set(SDL_TESTS OFF CACHE BOOL "" FORCE)
            set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
            set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
            set(SDL_VIDEO OFF CACHE BOOL "" FORCE)
            set(SDL_RENDER OFF CACHE BOOL "" FORCE)
            set(SDL_GPU OFF CACHE BOOL "" FORCE)
            # Without this, SDL's configure still demands X11 or Wayland dev libraries even
            # though video is off, which breaks configure on headless CI images.
            set(SDL_UNIX_CONSOLE_BUILD ON CACHE BOOL "" FORCE)
            set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
            set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
            set(SDL_DIALOG OFF CACHE BOOL "" FORCE)
            if(_drift_sdl_src)
                add_subdirectory("${_drift_sdl_src}" "${CMAKE_BINARY_DIR}/_deps/sdl3-build" EXCLUDE_FROM_ALL)
            else()
                FetchContent_MakeAvailable(SDL3)
            endif()
            if(TARGET SDL3::SDL3-static)
                set(_drift_sdl_target SDL3::SDL3-static)
            elseif(TARGET SDL3-static)
                set(_drift_sdl_target SDL3-static)
            endif()
            # Before 3.4 (which adds the SDL_TRAY option), SDL compiles its macOS tray code only when
            # video is on, and its dummy tray is empty on macOS, so the static library has
            # undefined tray symbols.
            if(APPLE AND TARGET SDL3-static AND NOT DEFINED CACHE{SDL_TRAY})
                target_sources(SDL3-static PRIVATE "${SDL3_SOURCE_DIR}/src/tray/cocoa/SDL_tray.m")
            endif()
        endif()
        if(_drift_sdl_target)
            target_link_libraries(drift PRIVATE ${_drift_sdl_target})
            target_compile_definitions(drift PRIVATE DRIFT_HAVE_SDL)
        endif()
    endif()
endif()
target_include_directories(drift PRIVATE src)
# qmltyperegistrar emits bare-basename includes (<ThemeManager.h>) for the qml module's headers.
target_include_directories(drift PRIVATE src/app src/app/editor/sessions src/app/online/marketplace
    src/ui/audio src/ui/color src/ui/keyframes src/ui/nodes src/ui/preview src/ui/qmltypes src/ui/repair src/ui/theme
    src/ui/theme/backdrop)
if(DRIFT_BACKDROP_PLATFORM_LIBS)
    target_link_libraries(drift PRIVATE ${DRIFT_BACKDROP_PLATFORM_LIBS})
endif()
if(DRIFT_BACKDROP_PLATFORM_DEFS)
    target_compile_definitions(drift PRIVATE ${DRIFT_BACKDROP_PLATFORM_DEFS})
endif()

if(ANDROID)
    # FileDialogs registers a QtAndroidPrivate::NewIntentListener so a second ACTION_VIEW reaches a
    # running instance (singleTop delivers it to onNewIntent, which the public API does not expose).
    # CorePrivate is not pulled in by the plain Qt6 Core package, hence the extra find_package.
    find_package(Qt6 REQUIRED COMPONENTS CorePrivate)
    target_link_libraries(drift PRIVATE Qt6::CorePrivate)
    # AudioOutputChannel opens the system-default output through AAudio directly (#391).
    target_link_libraries(drift PRIVATE aaudio)

    # Qt Network's OpenSSL TLS plugin dlopens libcrypto_3.so / libssl_3.so at runtime.
    # androiddeployqt files each extra .so under lib/<abi>/ from its ELF architecture, so a
    # multi-ABI AAB must list the OpenSSL pair for every ABI in QT_ANDROID_ABIS — not only
    # the toolchain ABI CMake is currently compiling.
    if(QT_ANDROID_ABIS)
        set(_drift_packaged_abis ${QT_ANDROID_ABIS})
    else()
        set(_drift_packaged_abis ${ANDROID_ABI})
    endif()
    set(_drift_android_extra_libs "")
    foreach(_abi IN LISTS _drift_packaged_abis)
        set(_prebuilt "${CMAKE_SOURCE_DIR}/third_party/prebuilt/android/${_abi}")
        set(_crypto "${_prebuilt}/lib/libcrypto_3.so")
        set(_ssl "${_prebuilt}/lib/libssl_3.so")
        if(NOT EXISTS "${_crypto}" OR NOT EXISTS "${_ssl}")
            message(FATAL_ERROR
                "Missing OpenSSL shared libs for Qt Network TLS under ${_prebuilt}/lib.\n"
                "Expected libcrypto_3.so and libssl_3.so (KDAB android_openssl ssl_3 layout).\n"
                "Rebuild deps with third_party/build-android.sh ${_abi}, or copy the\n"
                "ssl_3/${_abi}/*.so files from https://github.com/KDAB/android_openssl.")
        endif()
        list(APPEND _drift_android_extra_libs "${_crypto}" "${_ssl}")
    endforeach()

    # androiddeployqt would otherwise bundle Qt's multimedia backend plugins because Qt6::Multimedia
    # is linked. Drift decodes with its own FFmpeg; Qt Multimedia is only used for audio I/O, which
    # lives in libQt6Multimedia.
    qt_import_plugins(drift EXCLUDE_BY_TYPE multimedia)

    set(DRIFT_ANDROID_PACKAGE_NAME "org.cutwire.drift" CACHE STRING
        "Android application id (use org.cutwire.drift.ci for side-by-side test builds)")
    set(DRIFT_ANDROID_APP_NAME "Drift" CACHE STRING
        "Launcher label")
    # versionName is PROJECT_VERSION — same string the desktop binary embeds as DRIFT_VERSION.
    # versionCode is the Play-Store integer; default tracks that semver so a desktop bump is an
    # Android bump too (0.6.0 → 600). CI may override with -DDRIFT_ANDROID_VERSION_CODE=.
    string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)" _drift_android_ver "${PROJECT_VERSION}")
    if(_drift_android_ver)
        math(EXPR _drift_android_version_code_default
            "${CMAKE_MATCH_1} * 10000 + ${CMAKE_MATCH_2} * 100 + ${CMAKE_MATCH_3}")
    else()
        set(_drift_android_version_code_default 1)
    endif()
    set(DRIFT_ANDROID_VERSION_CODE "${_drift_android_version_code_default}" CACHE STRING
        "Android versionCode (defaults to major*10000+minor*100+patch from PROJECT_VERSION)")

    set_target_properties(drift PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_SOURCE_DIR}/android"
        QT_ANDROID_PACKAGE_NAME "${DRIFT_ANDROID_PACKAGE_NAME}"
        QT_ANDROID_APP_NAME "${DRIFT_ANDROID_APP_NAME}"
        QT_ANDROID_APP_ICON "@mipmap/ic_launcher"
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_TARGET_SDK_VERSION 36
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
        QT_ANDROID_VERSION_CODE "${DRIFT_ANDROID_VERSION_CODE}"
        QT_ANDROID_EXTRA_LIBS "${_drift_android_extra_libs}"
    )
endif()

# applicationDirPath() has nothing to stage into on Android (the APK's lib directory) or wasm (a
# virtual filesystem with no files beside the binary), so the file-based package roots the desktop
# build stages next to the binary ride inside it as Qt resources instead.
if(ANDROID OR EMSCRIPTEN)
    # PackageSearchPaths::defaultSearchPaths adds ":/packages/<subdir>" as the bundled root.
    file(GLOB_RECURSE DRIFT_PACKAGE_FILES RELATIVE "${CMAKE_SOURCE_DIR}" CONFIGURE_DEPENDS
         "effects/*/effect.json"
         "effects/*/*.frag"
         "effects/*/*.png"
         "effects/*/*.webp"
         "effects/*/*.bin"
         "effects/*/NOTICE"
         "effects/*/LICENSE*"
         "transitions/*/*.json"
         "transitions/*/*.frag"
         "transitions/*/*.png"
         "transitions/*/*.webp"
         "animations/*/*.json"
         "animations/*/*.frag"
         "animations/*/*.png"
         "animations/*/*.webp"
         "audio-effects/*/audio-effect.json"
         "audio-effects/*/thumbnail.png"
         "audio-effects/*/thumbnail.webp"
         "effect-templates/*/template.json"
         "effect-templates/*/thumbnail.png"
         "scene-templates/*/*.json"
         "scene-templates/*/*.lua"
         "scene-templates/*/thumbnail.webp")
    list(REMOVE_DUPLICATES DRIFT_PACKAGE_FILES)
    if(DRIFT_BUNDLE_CORE_PACKAGES_ONLY)
        set(_drift_keep "")
        foreach(_kind effects transitions animations audio-effects effect-templates scene-templates)
            string(TOUPPER "${_kind}" _upper)
            string(REPLACE "-" "_" _upper "${_upper}")
            foreach(_id ${DRIFT_CORE_${_upper}})
                list(APPEND _drift_keep "${_kind}/${_id}/")
            endforeach()
        endforeach()
        set(_drift_filtered "")
        foreach(_file ${DRIFT_PACKAGE_FILES})
            foreach(_prefix ${_drift_keep})
                string(FIND "${_file}" "${_prefix}" _pos)
                if(_pos EQUAL 0)
                    list(APPEND _drift_filtered "${_file}")
                    break()
                endif()
            endforeach()
        endforeach()
        set(DRIFT_PACKAGE_FILES ${_drift_filtered})
    endif()
    qt_add_resources(drift "drift_packages"
        PREFIX "/packages"
        BASE "${CMAKE_SOURCE_DIR}"
        FILES ${DRIFT_PACKAGE_FILES}
    )
endif()

# MCP tool names, JSON schemas, agent errors and copied configs are a machine protocol and must
# stay English. lupdate also ignores QStringLiteral, so those files only leak if someone later adds tr().
file(GLOB DRIFT_MCP_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/app/mcp/protocol/*.cpp"
    "${CMAKE_SOURCE_DIR}/src/app/mcp/protocol/*.h"
    "${CMAKE_SOURCE_DIR}/src/app/mcp/transport/*.cpp"
    "${CMAKE_SOURCE_DIR}/src/app/mcp/transport/*.h"
    "${CMAKE_SOURCE_DIR}/src/app/mcp/tools/*.cpp"
    "${CMAKE_SOURCE_DIR}/src/app/mcp/tools/*.h")
if(DRIFT_MCP_SOURCES)
    set_property(TARGET drift APPEND PROPERTY QT_EXCLUDE_SOURCES_FROM_TRANSLATION ${DRIFT_MCP_SOURCES})
endif()

if(Qt6LinguistTools_FOUND)
    # Catalogs, project/SRT errors and reverse-proxy messages live on driftengine/driftcore, which
    # qt_add_translations(drift) does not scan on its own. PortalScreenCapture is only compiled on
    # Linux; listing it with src/ on the include path keeps its drift::PortalScreenCapture context
    # identical on every platform.
    file(GLOB DRIFT_TS_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/i18n/drift_*.ts")
    qt_add_translations(drift
        TS_FILES
            "${CMAKE_SOURCE_DIR}/i18n/drift.ts"
            ${DRIFT_TS_FILES}
        RESOURCE_PREFIX "/i18n"
        INCLUDE_DIRECTORIES
            "${CMAKE_SOURCE_DIR}/src"
        SOURCES
            src/engine/packages/effects/EffectCatalog.cpp
            src/engine/packages/effects/EffectTemplateCatalog.cpp
            src/engine/packages/audio/AudioEffectCatalog.cpp
            src/engine/packages/transitions/TransitionCatalog.cpp
            src/engine/packages/assets/FontCatalog.cpp
            src/engine/encode/proxies/ReverseRenderer.cpp
            src/engine/encode/proxies/ProxyEncoder.cpp
            src/engine/encode/proxies/PreviewProxyRenderer.cpp
            src/engine/encode/MediaEditor.cpp
            src/engine/capture/PortalScreenCapture.cpp
            src/engine/project/ProjectBundle.cpp
            src/engine/face/props/FacePropImport.cpp
            src/engine/packages/assets/StickerPackImport.cpp
            src/core/project/Project.cpp
            src/core/project/parts/Manifest.cpp
            src/core/project/parts/SaveParts.cpp
            src/core/project/Transcript.cpp
            src/core/project/GuideSet.cpp
            src/core/interchange/subtitles/SrtIO.cpp
            src/core/interchange/subtitles/VttIO.cpp
            src/core/shapes/ShapeStyle.cpp
            src/core/text/TextStyle.cpp
            src/core/project/SubtitleCue.cpp
        # -locations none: source line numbers in .ts files churn on every edit
        # and make i18n/*.ts conflict across PRs. Translators still see context
        # and source text; they lose jump-to-source in Qt Linguist.
        LUPDATE_OPTIONS -no-obsolete -locations none
    )
    if(NOT TARGET update_translations AND TARGET drift_lupdate)
        add_custom_target(update_translations DEPENDS drift_lupdate)
    endif()

    # An lupdate built before qtdeclarative has no QML parser: it warns "missing qml/javascript
    # support", skips every .qml, and -no-obsolete then strips every QML string out of i18n/*.ts.
    # org.kde.Sdk ships exactly that lupdate, and flatpak-builder does not pass CI into its
    # sandbox, so the Flatpak regenerated its catalogs down to the C++ strings on every build and
    # shipped a UI that was English apart from the toasts (#167). Probe once and stay off where
    # lupdate cannot see QML, rather than letting it gut the committed catalogs.
    if(NOT DEFINED DRIFT_LUPDATE_HAS_QML AND TARGET Qt6::lupdate)
        get_target_property(_drift_lupdate_exe Qt6::lupdate IMPORTED_LOCATION)
        if(NOT _drift_lupdate_exe)
            get_target_property(_drift_lupdate_cfgs Qt6::lupdate IMPORTED_CONFIGURATIONS)
            foreach(_drift_cfg IN LISTS _drift_lupdate_cfgs)
                get_target_property(_drift_lupdate_exe Qt6::lupdate IMPORTED_LOCATION_${_drift_cfg})
                if(_drift_lupdate_exe)
                    break()
                endif()
            endforeach()
        endif()
        set(_drift_probe_dir "${CMAKE_CURRENT_BINARY_DIR}/lupdate-qml-probe")
        file(REMOVE_RECURSE "${_drift_probe_dir}")
        file(WRITE "${_drift_probe_dir}/probe.qml"
            "import QtQuick\nItem { property string s: qsTr(\"drift_lupdate_qml_probe\") }\n")
        if(_drift_lupdate_exe)
            execute_process(
                COMMAND "${_drift_lupdate_exe}" probe.qml -ts probe.ts
                WORKING_DIRECTORY "${_drift_probe_dir}"
                OUTPUT_QUIET ERROR_QUIET)
        endif()
        set(_drift_probe_ts "")
        if(EXISTS "${_drift_probe_dir}/probe.ts")
            file(READ "${_drift_probe_dir}/probe.ts" _drift_probe_ts)
        endif()
        string(FIND "${_drift_probe_ts}" "drift_lupdate_qml_probe" _drift_probe_hit)
        if(_drift_probe_hit GREATER -1)
            set(DRIFT_LUPDATE_HAS_QML ON CACHE INTERNAL "lupdate can parse QML")
        else()
            set(DRIFT_LUPDATE_HAS_QML OFF CACHE INTERNAL "lupdate can parse QML")
        endif()
    endif()

    if(DRIFT_AUTO_UPDATE_TRANSLATIONS AND NOT DRIFT_LUPDATE_HAS_QML)
        message(WARNING
            "lupdate has no QML/JavaScript support; running it would delete every QML string from "
            "i18n/*.ts and ship English-only .qm files. Not running lupdate as part of this build. "
            "Install a Qt Linguist build with QML support to refresh the catalogs.")
        set(DRIFT_AUTO_UPDATE_TRANSLATIONS OFF)
    endif()

    # Qt keeps lupdate out of the default build, so a new qsTr() only reaches i18n/*.ts when
    # someone remembers the manual target -- which is what keeps breaking the Translations test.
    # Order it ahead of lrelease so the .qm files come from the refreshed catalogs rather than
    # racing them. DEFER because qt_add_translations only creates these targets at the end of
    # the directory scope. Off under CI, where the test must see the committed catalogs and not
    # ones this build just repaired.
    if(DRIFT_AUTO_UPDATE_TRANSLATIONS)
        cmake_language(DEFER CALL add_dependencies ${PROJECT_NAME}_lrelease update_translations)
    endif()
else()
    message(STATUS "Qt6 LinguistTools not found; translations will not be built.")
endif()

if(EMSCRIPTEN)
    # Threads come from Qt's multithread toolchain (-pthread). The pool is pre-spawned because a
    # worker can only be created from the main thread's event loop, which blocks on thread joins.
    # FULL_ES3 emulates glMapBufferRange, which GlRuntime's PBO readback needs.
    set_target_properties(drift PROPERTIES QT_WASM_INITIAL_MEMORY 128MB)
    target_link_options(drift PRIVATE
        -sALLOW_MEMORY_GROWTH=1
        -sMAXIMUM_MEMORY=4GB
        -sPTHREAD_POOL_SIZE=8
        -sFULL_ES3=1)
endif()

# Defined here rather than in the header so there is exactly one place to change them.
target_compile_definitions(drift PRIVATE
    DRIFT_ADDON_INDEX_URL="${DRIFT_ADDON_INDEX_URL}"
    DRIFT_ADDON_CATALOG_URL="${DRIFT_ADDONS_CATALOG_URL}"
    DRIFT_ADDON_CLIENT_TOKEN="${DRIFT_ADDON_CLIENT_TOKEN}"
    DRIFT_UPDATE_FEED_URL="${DRIFT_UPDATE_FEED_URL}"
    DRIFT_VERSION="${DRIFT_VERSION_STRING}"
    DRIFT_DISTRIBUTION="${DRIFT_DISTRIBUTION}"
)
# The market clients (MarketTransport, MarketIdentity) compile into driftapp, not drift.
target_compile_definitions(driftapp PRIVATE
    DRIFT_MARKET_API_URL="${DRIFT_MARKET_API_URL}"
    DRIFT_MARKET_CLIENT_KEY="${DRIFT_MARKET_CLIENT_KEY}"
)

if(DRIFT_LIB_TYPE STREQUAL "SHARED")
    # drift compiles AddonManager/MarketTransport/McpProtocol directly while libdriftapp.so calls
    # into them; ENABLE_EXPORTS ensures the executable's dynamic symbol table exposes them.
    set_target_properties(drift PROPERTIES ENABLE_EXPORTS ON)
endif()

if(DRIFT_PCH)
    foreach(_t driftcore driftforge driftengine driftsurfaces driftapp drift)
        target_precompile_headers(${_t} PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/src/pch/DriftPch.h>")
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(${_t} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-Xclang -fno-pch-timestamp>")
        endif()
    endforeach()
endif()

# Ship a file-based package directory next to the binaries that load the catalog.
#
# Several targets share one output directory (everything under tools/, the two engine tests), so
# the copy is registered once per destination and depended on, rather than as a POST_BUILD step per
# target: two `cmake -E copy_directory` processes writing the same tree concurrently — which is
# what `cmake --build --parallel` does — fail with "Error copying directory".
#
# The destination is cleared first because copy_directory merges: a package deleted from the
# source tree would otherwise stay in the build tree and keep loading, so the catalog an old
# build dir reports no longer matches the sources.
function(drift_stage_packages target assetdir)
    # ONLY <ids...> stages just those package directories (possibly none) instead of the whole tree.
    set(_ids ${ARGN})
    list(FIND _ids ONLY _only)
    list(REMOVE_ITEM _ids ONLY)

    # Only drift is a bundle, so the shared output directory guarded against below cannot happen.
    get_target_property(_bundle ${target} MACOSX_BUNDLE)
    if(_bundle)
        set(_dest "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/${assetdir}")
        if(_only EQUAL -1)
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E rm -rf "${_dest}"
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                        "${CMAKE_SOURCE_DIR}/${assetdir}" "${_dest}"
                COMMENT "Copy ${assetdir} packages into ${target}.app/Contents/Resources")
        else()
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E rm -rf "${_dest}")
            foreach(_id ${_ids})
                add_custom_command(TARGET ${target} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_directory
                            "${CMAKE_SOURCE_DIR}/${assetdir}/${_id}" "${_dest}/${_id}"
                    COMMENT "Copy ${assetdir}/${_id} into ${target}.app/Contents/Resources")
            endforeach()
        endif()
        return()
    endif()

    get_target_property(_outdir ${target} RUNTIME_OUTPUT_DIRECTORY)
    if(NOT _outdir)
        set(_outdir "${CMAKE_CURRENT_BINARY_DIR}")
    endif()
    file(RELATIVE_PATH _key "${CMAKE_BINARY_DIR}" "${_outdir}/${assetdir}")
    string(MAKE_C_IDENTIFIER "drift_stage_${_key}" _stage)
    # Multi-config generators (Visual Studio, Xcode) put binaries in <dir>/<config>,
    # which is where the packaging step expects the staged packages as well.
    get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(_multi_config)
        set(_outdir "${_outdir}/$<CONFIG>")
    endif()
    if(NOT TARGET ${_stage})
        if(_only EQUAL -1)
            add_custom_target(${_stage}
                COMMAND ${CMAKE_COMMAND} -E rm -rf "${_outdir}/${assetdir}"
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                        "${CMAKE_SOURCE_DIR}/${assetdir}"
                        "${_outdir}/${assetdir}"
                COMMENT "Copy ${assetdir} packages into ${_outdir}"
            )
        else()
            add_custom_target(${_stage}
                COMMAND ${CMAKE_COMMAND} -E rm -rf "${_outdir}/${assetdir}"
                COMMENT "Copy core ${assetdir} packages into ${_outdir}")
            foreach(_id ${_ids})
                add_custom_command(TARGET ${_stage} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_directory
                            "${CMAKE_SOURCE_DIR}/${assetdir}/${_id}"
                            "${_outdir}/${assetdir}/${_id}")
            endforeach()
        endif()
    endif()
    add_dependencies(${target} ${_stage})
endfunction()

function(drift_copy_effects target)
    drift_stage_packages(${target} effects)
endfunction()

function(drift_copy_transitions target)
    drift_stage_packages(${target} transitions)
endfunction()

function(drift_copy_animations target)
    drift_stage_packages(${target} animations)
endfunction()

# Audio effects ship as the "audio-effects" addon, so this only makes the build tree
# self-contained — <appDir>/audio-effects is already a search root.
function(drift_copy_audio_effects target)
    drift_stage_packages(${target} audio-effects)
endfunction()

# Stage an ONNX Runtime into <appDir>/onnxruntime/lib, which is one of the roots
# drift::ort::ensureLoaded() searches — the same relationship the bundled effects have with
# installed effect addons, and ranked the same way: an installed Acceleration addon wins over this.
# It is a development convenience only; packaged builds set DRIFT_BUNDLE_ONNXRUNTIME=OFF and ship
# no runtime at all.
function(drift_bundle_onnxruntime target)
    if(DRIFT_BUNDLE_ONNXRUNTIME AND ONNXRUNTIME_RUNTIME_LIBS)
        get_target_property(_bundle ${target} MACOSX_BUNDLE)
        if(_bundle)
            set(_ortdir "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/onnxruntime/lib")
        else()
            set(_ortdir "$<TARGET_FILE_DIR:${target}>/onnxruntime/lib")
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${_ortdir}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${ONNXRUNTIME_RUNTIME_LIBS}
                    "${_ortdir}"
            COMMENT "Stage onnxruntime into ${target}'s build tree"
        )
    endif()
endfunction()

function(drift_copy_effect_templates target)
    drift_stage_packages(${target} effect-templates)
endfunction()

# Android and wasm get these through qt_add_resources above; there is no <appDir> to stage into.
if(NOT ANDROID AND NOT EMSCRIPTEN)
    if(DRIFT_BUNDLE_CORE_PACKAGES_ONLY)
        drift_stage_packages(drift effects ONLY ${DRIFT_CORE_EFFECTS})
        drift_stage_packages(drift effect-templates ONLY ${DRIFT_CORE_EFFECT_TEMPLATES})
        drift_stage_packages(drift scene-templates ONLY ${DRIFT_CORE_SCENE_TEMPLATES})
        drift_stage_packages(drift transitions ONLY ${DRIFT_CORE_TRANSITIONS})
        drift_stage_packages(drift animations ONLY ${DRIFT_CORE_ANIMATIONS})
        drift_stage_packages(drift audio-effects ONLY ${DRIFT_CORE_AUDIO_EFFECTS})
    else()
        drift_copy_effects(drift)
        drift_copy_effect_templates(drift)
        drift_stage_packages(drift scene-templates)
        drift_copy_transitions(drift)
        drift_copy_animations(drift)
        drift_copy_audio_effects(drift)
    endif()
    drift_bundle_onnxruntime(drift)
endif()

# Strict warnings and hardening, on the targets this tree owns only (not JUCE, libremidi, SDL3, Lua).
drift_mark_third_party_system()
drift_target_warnings(driftcore CONVERSION)
drift_target_warnings(driftengine CONVERSION)
drift_target_warnings(driftprocedural CONVERSION)
drift_target_warnings(driftaudiodsp CONVERSION OWN_SOURCES)
drift_target_warnings(driftforge)
drift_target_warnings(driftscenegraph CONVERSION)
drift_target_warnings(driftsurfaces)
drift_target_warnings(driftapp)
drift_target_warnings(drift)

# Desktop packaging, the headless CLI tools and the QTest binaries. None of it applies to an
# APK or a browser tab, so the Android and wasm configures skip it wholesale.
if(NOT ANDROID AND NOT EMSCRIPTEN)
# --- install (used by packaging, e.g. Flatpak; the dev workflow runs in-place) ---
include(GNUInstallDirs)

# Install one freedesktop metadata file under the channel's app id. On stable that is the source
# file byte for byte. A nightly gets a generated copy with every org.cutwire.Drift occurrence
# rewritten — the AppStream <id>, its <launchable>, the mime type's <icon> and the desktop file's
# Icon= all carry that string — and the human-facing name suffixed, so the launcher shows
# "Drift Nightly" next to a stable entry rather than two identical ones.
function(drift_install_metadata source destination name)
    if(DRIFT_CHANNEL STREQUAL "stable")
        install(FILES "${source}" DESTINATION "${destination}" RENAME "${name}" COMPONENT drift)
        return()
    endif()
    file(READ "${CMAKE_SOURCE_DIR}/${source}" _content)
    string(REPLACE "org.cutwire.Drift" "${DRIFT_APP_ID}" _content "${_content}")
    string(REPLACE "Name=Drift\n" "Name=${DRIFT_APP_NAME}\n" _content "${_content}")
    string(REPLACE "<name>Drift</name>" "<name>${DRIFT_APP_NAME}</name>" _content "${_content}")
    set(_generated "${CMAKE_CURRENT_BINARY_DIR}/metadata/${name}")
    file(WRITE "${_generated}" "${_content}")
    install(FILES "${_generated}" DESTINATION "${destination}" COMPONENT drift)
endfunction()

# Everything Drift installs is tagged with the "drift" component, so packaging can ask for the app
# and nothing else: `cmake --install build --component drift`. JUCE's modules install ~50 MB of
# their own sources into include/JUCE-<version>, and a plain `cmake --install` has no way to say no
# to them. (The Flatpak manifests get the same result the other way round, by cleaning up /include.)
if(APPLE)
    # The bundle is complete after the build. Use -DCMAKE_INSTALL_PREFIX=/Applications.
    install(TARGETS drift BUNDLE DESTINATION . COMPONENT drift)
else()
    install(TARGETS drift RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT drift)

    # File-based effect/transition/template/audio-effect packages ship next to the binary;
    # the app searches <appDir>/<subdir> (PackageSearchPaths::defaultSearchPaths). Installing
    # them here (rather than via the DRIFT_*_DIR env vars) keeps installed addons able to
    # supersede the bundled copies.
    foreach(_assetdir effects transitions animations effect-templates audio-effects scene-templates)
        if(DRIFT_BUNDLE_CORE_PACKAGES_ONLY)
            string(TOUPPER "${_assetdir}" _upper)
            string(REPLACE "-" "_" _upper "${_upper}")
            foreach(_id ${DRIFT_CORE_${_upper}})
                install(DIRECTORY ${CMAKE_SOURCE_DIR}/${_assetdir}/${_id}
                        DESTINATION ${CMAKE_INSTALL_BINDIR}/${_assetdir} COMPONENT drift)
            endforeach()
        else()
            install(DIRECTORY ${CMAKE_SOURCE_DIR}/${_assetdir}
                    DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT drift)
        endif()
    endforeach()

    # Desktop integration for Flatpak / freedesktop. Every one of these is installed under the
    # channel's app id: flatpak build-export silently drops anything in /app/share whose name does
    # not start with the app id, so a nightly named after the stable id would export no launcher
    # entry and no icon at all.
    drift_install_metadata(flatpak/org.cutwire.Drift.desktop
        "${CMAKE_INSTALL_DATADIR}/applications" "${DRIFT_APP_ID}.desktop")
    drift_install_metadata(flatpak/org.cutwire.Drift.metainfo.xml
        "${CMAKE_INSTALL_DATADIR}/metainfo" "${DRIFT_APP_ID}.metainfo.xml")
    drift_install_metadata(flatpak/org.cutwire.Drift.xml
        "${CMAKE_INSTALL_DATADIR}/mime/packages" "${DRIFT_APP_ID}.xml")
    # 1024px source is intentionally skipped: flatpak build-export rejects icons
    # larger than 512x512.
    foreach(_size 64 128 256 512)
        install(FILES
            flatpak/share/icons/hicolor/${_size}x${_size}/apps/org.cutwire.Drift.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${_size}x${_size}/apps
            RENAME ${DRIFT_APP_ID}.png COMPONENT drift)
    endforeach()
endif()

# --- CLI tools (headless engine testing, no GUI) ----------------------------
if(DRIFT_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

# --- tests -------------------------------------------------------------------
enable_testing()
if(DRIFT_BUILD_TESTS)
    add_subdirectory(tests)
endif()
endif() # NOT ANDROID AND NOT EMSCRIPTEN

