# qt_standard_project_setup points Windows executables at the top build dir, which would share
# drift's staged effects/ — core-only in packaged builds — and the tests need the full set.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

# Qt 6.11 attaches a generated app.exe.manifest whose trustInfo uses asm.v2 without passing
# /MANIFESTUAC:NO (fixed in Qt 6.12). When lld-link merges its own asm.v3 UAC manifest into it,
# lld-link's merger emits namespace-prefixed attributes (ms_asmv2:level) that Windows rejects at
# process launch (ERROR_SXS_CANT_GEN_ACTCTX).
if(MSVC AND (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_LINKER MATCHES "lld-link"))
    add_link_options(/MANIFESTUAC:NO)
endif()

# CMake cannot read a test's COMMAND back (get_test_property returns nothing for it), so tests are
# registered through this wrapper, which records the executable target each one runs. The verification
# target map at the end of this file is built from it.
function(drift_add_test)
    cmake_parse_arguments(PARSE_ARGV 0 _at "" "NAME" "COMMAND")
    if(_at_NAME AND _at_COMMAND)
        list(GET _at_COMMAND 0 _at_cmd0)
        set_property(GLOBAL PROPERTY "DRIFT_TEST_TARGET_${_at_NAME}" "${_at_cmd0}")
    endif()
    add_test(${ARGV})
endfunction()

qt_add_executable(tst_mediaprobe tst_mediaprobe.cpp)
target_link_libraries(tst_mediaprobe PRIVATE Qt6::Test driftengine)
drift_add_test(NAME MediaProbe COMMAND tst_mediaprobe)

qt_add_executable(tst_mediarepair tst_mediarepair.cpp)
target_include_directories(tst_mediarepair PRIVATE ../src)
target_link_libraries(tst_mediarepair PRIVATE Qt6::Test driftengine)
drift_add_test(NAME MediaRepair COMMAND tst_mediarepair)

qt_add_executable(tst_interchange_vegas tst_interchange_vegas.cpp)
target_include_directories(tst_interchange_vegas PRIVATE ../src)
target_link_libraries(tst_interchange_vegas PRIVATE Qt6::Test driftcore driftengine)
target_compile_definitions(tst_interchange_vegas PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME InterchangeVegas COMMAND tst_interchange_vegas)

qt_add_executable(tst_core
    tst_core.cpp
    core/CoreTest.h
    core/CoreTestSupport.cpp
    core/CoreTestSupport.h
    core/CoreEditTest.cpp
    core/CoreInterchangeTest.cpp
    core/CoreProjectJsonTest.cpp
    core/CoreProjectTest.cpp
    core/CoreSubtitleTest.cpp
    core/CoreTextJsonTest.cpp
    core/CoreTextTest.cpp
)
target_include_directories(tst_core PRIVATE ../src)
target_link_libraries(tst_core PRIVATE Qt6::Test driftcore driftengine)
target_compile_definitions(tst_core PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME Core COMMAND tst_core)

qt_add_executable(tst_keyframeview
    tst_keyframeview.cpp
    ../src/app/editor/sessions/KeyframeCurves.cpp
    ../src/app/editor/sessions/KeyframeInteraction.cpp
    ../src/app/editor/sessions/KeyframeRows.cpp
    ../src/app/editor/sessions/KeyframeSelection.cpp
    ../src/app/editor/sessions/KeyframeTimeView.cpp
    ../src/app/editor/sessions/KeyframePointView.h
    ../src/app/editor/sessions/KeyframeViews.h
    ../src/ui/manip/DragSession.cpp)
target_include_directories(tst_keyframeview PRIVATE ../src)
target_link_libraries(tst_keyframeview PRIVATE Qt6::Test Qt6::Core driftcore)
drift_add_test(NAME KeyframeView COMMAND tst_keyframeview)

qt_add_executable(tst_polylinedraft
    tst_polylinedraft.cpp
    ../src/app/editor/sessions/PolylineDraft.cpp)
target_include_directories(tst_polylinedraft PRIVATE ../src)
target_link_libraries(tst_polylinedraft PRIVATE Qt6::Test Qt6::Core)
drift_add_test(NAME PolylineDraft COMMAND tst_polylinedraft)

qt_add_executable(tst_timelinewheel tst_timelinewheel.cpp)
target_compile_definitions(tst_timelinewheel PRIVATE
    "DRIFT_TIMELINE_WHEEL_JS=\"${CMAKE_SOURCE_DIR}/src/qml/components/timeline/TimelineWheel.js\"")
target_link_libraries(tst_timelinewheel PRIVATE Qt6::Test Qt6::Qml)
drift_add_test(NAME TimelineWheel COMMAND tst_timelinewheel)

# ToastInputShield.qml (#574) on its own: it imports only QtQuick, so it needs no Drift module.
qt_add_executable(tst_toastinput tst_toastinput.cpp)
target_compile_definitions(tst_toastinput PRIVATE
    "DRIFT_TOAST_INPUT_SHIELD_QML=\"${CMAKE_SOURCE_DIR}/src/qml/components/shell/ToastInputShield.qml\"")
target_link_libraries(tst_toastinput PRIVATE Qt6::Test Qt6::Gui Qt6::Qml Qt6::Quick)
drift_add_test(NAME ToastInput COMMAND tst_toastinput)
set_tests_properties(ToastInput PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_maskselect
    tst_maskselect.cpp
    ../src/app/editor/sessions/MaskSelection.cpp)
target_include_directories(tst_maskselect PRIVATE ../src)
target_link_libraries(tst_maskselect PRIVATE Qt6::Test Qt6::Core Qt6::Gui)
drift_add_test(NAME MaskSelect COMMAND tst_maskselect)

qt_add_executable(tst_autozoom tst_autozoom.cpp)
target_include_directories(tst_autozoom PRIVATE ../src)
target_link_libraries(tst_autozoom PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftcore)
drift_add_test(NAME AutoZoom COMMAND tst_autozoom)

qt_add_executable(tst_capturewriter tst_capturewriter.cpp)
target_include_directories(tst_capturewriter PRIVATE ../src)
target_link_libraries(tst_capturewriter PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftengine driftcore FFmpeg::FFmpeg)
drift_add_test(NAME CaptureWriter COMMAND tst_capturewriter)

qt_add_executable(tst_capturerequest tst_capturerequest.cpp)
target_include_directories(tst_capturerequest PRIVATE ../src)
target_link_libraries(tst_capturerequest PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftengine driftcore)
drift_add_test(NAME CaptureRequest COMMAND tst_capturerequest)

qt_add_executable(tst_recordinglocation tst_recordinglocation.cpp)
target_include_directories(tst_recordinglocation PRIVATE ../src)
target_link_libraries(tst_recordinglocation PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
drift_add_test(NAME RecordingLocation COMMAND tst_recordinglocation)

# PreviewMediaPlayer and its engine live in driftapp and drift's QML module, so the test compiles
# the handful of sources it needs instead of linking the whole app.
qt_add_executable(tst_previewmedia
    tst_previewmedia.cpp
    ../src/playback/AudioOutputChannel.h
    ../src/playback/AudioOutputChannel.cpp
    ../src/playback/PlaybackClock.h
    ../src/playback/PlaybackClock.cpp
    ../src/playback/preview/PreviewMediaEngine.h
    ../src/playback/preview/PreviewMediaEngine.cpp
    ../src/playback/preview/PreviewMediaFetcher.h
    ../src/playback/preview/PreviewMediaFetcher.cpp
    ../src/ui/preview/PreviewMediaPlayer.h
    ../src/ui/preview/PreviewMediaPlayer.cpp
    ../src/ui/preview/PreviewVideoOutput.h
    ../src/ui/preview/PreviewVideoOutput.cpp)
target_include_directories(tst_previewmedia PRIVATE ../src)
target_link_libraries(tst_previewmedia PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Network driftengine driftcore FFmpeg::FFmpeg)
drift_add_test(NAME PreviewMedia COMMAND tst_previewmedia)

qt_add_executable(tst_stemseparator tst_stemseparator.cpp)
target_include_directories(tst_stemseparator PRIVATE ../src)
target_link_libraries(tst_stemseparator PRIVATE Qt6::Test driftengine)
drift_add_test(NAME StemSeparator COMMAND tst_stemseparator)

qt_add_executable(tst_stemmask tst_stemmask.cpp)
target_include_directories(tst_stemmask PRIVATE ../src)
target_link_libraries(tst_stemmask PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
drift_add_test(NAME StemMask COMMAND tst_stemmask)

qt_add_executable(tst_stft tst_stft.cpp)
target_include_directories(tst_stft PRIVATE ../src)
target_link_libraries(tst_stft PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
drift_add_test(NAME Stft COMMAND tst_stft)

qt_add_executable(tst_facemask tst_facemask.cpp)
target_include_directories(tst_facemask PRIVATE ../src)
target_link_libraries(tst_facemask PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftengine driftcore)
drift_add_test(NAME FaceMask COMMAND tst_facemask)

qt_add_executable(tst_trackeroverlay tst_trackeroverlay.cpp)
target_include_directories(tst_trackeroverlay PRIVATE ../src)
target_link_libraries(tst_trackeroverlay PRIVATE Qt6::Test Qt6::Core Qt6::Gui)
drift_add_test(NAME TrackerOverlay COMMAND tst_trackeroverlay)

qt_add_executable(tst_audioducking tst_audioducking.cpp)
target_include_directories(tst_audioducking PRIVATE ../src)
target_link_libraries(tst_audioducking PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
drift_add_test(NAME AudioDucking COMMAND tst_audioducking)

qt_add_executable(tst_audiotail tst_audiotail.cpp)
target_include_directories(tst_audiotail PRIVATE ../src)
target_link_libraries(tst_audiotail PRIVATE Qt6::Test Qt6::Gui driftengine driftcore)
target_compile_definitions(tst_audiotail PRIVATE
    DRIFT_TEST_AUDIO_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/audio-effects")
drift_add_test(NAME AudioTail COMMAND tst_audiotail)

qt_add_executable(tst_equalizer tst_equalizer.cpp)
target_include_directories(tst_equalizer PRIVATE ../src)
target_link_libraries(tst_equalizer PRIVATE Qt6::Test Qt6::Gui driftengine driftcore driftaudiodsp)
target_compile_definitions(tst_equalizer PRIVATE
    DRIFT_TEST_AUDIO_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/audio-effects")
drift_add_test(NAME Equalizer COMMAND tst_equalizer)

qt_add_executable(tst_spatialmix tst_spatialmix.cpp)
target_include_directories(tst_spatialmix PRIVATE ../src)
target_link_libraries(tst_spatialmix PRIVATE Qt6::Test Qt6::Gui driftengine driftcore)
target_compile_definitions(tst_spatialmix PRIVATE
    DRIFT_TEST_AUDIO_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/audio-effects")
drift_add_test(NAME SpatialMix COMMAND tst_spatialmix)

qt_add_executable(tst_beatsync tst_beatsync.cpp)
target_include_directories(tst_beatsync PRIVATE ../src)
target_link_libraries(tst_beatsync PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
drift_add_test(NAME BeatSync COMMAND tst_beatsync)

qt_add_executable(tst_rhythm tst_rhythm.cpp)
target_include_directories(tst_rhythm PRIVATE ../src)
target_link_libraries(tst_rhythm PRIVATE Qt6::Test Qt6::Core driftengine driftcore)
drift_add_test(NAME Rhythm COMMAND tst_rhythm)

qt_add_executable(tst_input
    tst_input.cpp
    ../src/app/platform/Gamepad.h
    ../src/app/platform/Gamepad.cpp
    ../src/app/editor/keymap/Keymap.h
    ../src/app/editor/keymap/Keymap.cpp
    ../src/app/editor/keymap/KeymapCatalog.h
    ../src/app/editor/keymap/KeymapCatalog.cpp
    ../src/app/editor/keymap/KeymapPresets.h
    ../src/app/editor/sessions/KeyframePointView.h
    ../src/app/editor/sessions/KeyframeViews.h
    ../src/app/editor/keymap/KeymapPresets.cpp)
target_include_directories(tst_input PRIVATE ../src)
target_link_libraries(tst_input PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftcore)
drift_add_test(NAME Input COMMAND tst_input)

qt_add_executable(tst_titletemplates tst_titletemplates.cpp)
target_include_directories(tst_titletemplates PRIVATE ../src)
target_link_libraries(tst_titletemplates PRIVATE Qt6::Test Qt6::Core Qt6::Gui driftcore)
drift_add_test(NAME TitleTemplates COMMAND tst_titletemplates)

qt_add_executable(tst_curveedit
    tst_curveedit.cpp
    ../src/ui/color/CurveEdit.cpp)
target_include_directories(tst_curveedit PRIVATE ../src)
target_link_libraries(tst_curveedit PRIVATE Qt6::Test Qt6::Core driftengine)
drift_add_test(NAME CurveEdit COMMAND tst_curveedit)

qt_add_executable(tst_manip
    tst_manip.cpp
    ../src/ui/manip/ManipModifiers.h
    ../src/ui/manip/SnapService.cpp
    ../src/ui/manip/DragSession.cpp
    ../src/ui/manip/PathEditCore.cpp
    ../src/ui/manip/StrokeSmoother.cpp
    ../src/ui/manip/CurveGraphModel.cpp
    ../src/ui/manip/ClipFrameMapper.cpp
    ../src/ui/preview/ToolCursor.cpp)
target_include_directories(tst_manip PRIVATE ../src)
target_link_libraries(tst_manip PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Quick driftengine driftcore)
drift_add_test(NAME Manip COMMAND tst_manip)

qt_add_executable(tst_colorwheel tst_colorwheel.cpp)
target_include_directories(tst_colorwheel PRIVATE ../src)
target_link_libraries(tst_colorwheel PRIVATE Qt6::Test Qt6::Core Qt6::Gui)
drift_add_test(NAME ColorWheel COMMAND tst_colorwheel)

qt_add_executable(tst_pdfsource tst_pdfsource.cpp)
target_include_directories(tst_pdfsource PRIVATE ../src)
target_link_libraries(tst_pdfsource PRIVATE Qt6::Test driftcore)
drift_add_test(NAME PdfSource COMMAND tst_pdfsource)

# Sources that live in drift rather than driftapp (they carry QML_ELEMENT, or read the
# DRIFT_VERSION/endpoint defines the app sets to release values), compiled once for every test that
# needs them instead of once per test. The tests pin DRIFT_VERSION to the project version.
# ThemeManager uses ZipArchive and AndroidUri: the driftapp tests get them from driftcore/driftengine,
# the theme-only tests compile them themselves.
add_library(drifttesttheme ${DRIFT_LIB_TYPE}
    ../src/ui/theme/ThemeManager.cpp
    ${DRIFT_THEME_TOKEN_SOURCES}
)
target_include_directories(drifttesttheme PUBLIC ../src)
target_include_directories(drifttesttheme SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/glaze/include)
target_link_libraries(drifttesttheme PUBLIC Qt6::Qml Qt6::Quick)
if(DRIFT_LIB_TYPE STREQUAL "SHARED" AND APPLE)
    target_link_options(drifttesttheme PRIVATE "-Wl,-undefined,dynamic_lookup")
endif()

# The theme-only tests (no driftcore/driftengine) share one compile of these instead of one each.
# Json.cpp lives here rather than in drifttesttheme so tests linking both drifttesttheme and
# driftcore do not load two copies of it under DRIFT_SHARED_LIBS=ON (ASan ODR violation).
add_library(drifttestzip ${DRIFT_LIB_TYPE}
    ../src/core/base/Json.cpp
    ../src/core/base/ZipArchive.cpp
    ../src/core/storage/StorageManager.cpp
    ../src/engine/platform/AndroidUri.cpp
)
target_include_directories(drifttestzip PUBLIC ../src)
target_include_directories(drifttestzip SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/glaze/include)
target_link_libraries(drifttestzip PUBLIC Qt6::Core Qt6::Gui ZLIB::ZLIB)

# The node graph models and controller, compiled once for the graph mapping tests.
add_library(drifttestnodegraph ${DRIFT_LIB_TYPE}
    ../src/ui/nodes/NodeListModel.cpp
    ../src/ui/nodes/EdgeListModel.cpp
    ../src/ui/nodes/NodeGraphController.cpp
)
target_include_directories(drifttestnodegraph PUBLIC ../src)
target_link_libraries(drifttestnodegraph PUBLIC Qt6::Core Qt6::Gui Qt6::Qml)

# MarketTransport.cpp and MarketIdentity.cpp already compile into driftapp; duplicating them here
# triggers ASan ODR violations when DRIFT_SHARED_LIBS=ON loads both libdriftapp and libdrifttestapp.
add_library(drifttestapp ${DRIFT_LIB_TYPE}
    ../src/app/online/addons/AddonManager.cpp
    ../src/app/mcp/protocol/McpProtocol.cpp
    ../src/app/online/marketplace/MarketSourceBrowser.cpp
)
target_link_libraries(drifttestapp PUBLIC drifttesttheme driftapp driftcore driftengine)
target_compile_definitions(drifttestapp PRIVATE DRIFT_VERSION="${PROJECT_VERSION}")
if(DRIFT_LIB_TYPE STREQUAL "SHARED" AND APPLE)
    target_link_options(drifttestapp PRIVATE "-Wl,-undefined,dynamic_lookup")
endif()

qt_add_executable(tst_editorstate tst_editorstate.cpp)
target_include_directories(tst_editorstate PRIVATE ../src)
# driftapp holds the multicam provider too, not just the store: the id QML addresses a tile by is
# parsed there. Costs a Qt6::Quick link, but needs no QML engine — requestImage is called directly.
target_link_libraries(tst_editorstate PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine)
target_compile_definitions(tst_editorstate PRIVATE
    DRIFT_TEST_ANIMATIONS_DIR="${CMAKE_SOURCE_DIR}/animations"
    DRIFT_TEST_DENOISE_MODEL_DIR="${CMAKE_SOURCE_DIR}/models/deepfilternet3"
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    DRIFT_VERSION="${PROJECT_VERSION}")
if(DRIFT_WITH_SKIA)
    target_compile_definitions(tst_editorstate PRIVATE DRIFT_WITH_SKIA)
endif()
drift_add_test(NAME EditorState COMMAND tst_editorstate)
drift_copy_effects(tst_editorstate)
drift_copy_audio_effects(tst_editorstate)
drift_copy_transitions(tst_editorstate)

# Open/seek/cancel/close cycles against one editor session; checks ownership, workers and cache
# bounds after each. DRIFT_LIFECYCLE_FULL=1 adds the 50-cycle row.
qt_add_executable(tst_lifecycle tst_lifecycle.cpp)
target_include_directories(tst_lifecycle PRIVATE ../src)
target_link_libraries(tst_lifecycle PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine)
target_compile_definitions(tst_lifecycle PRIVATE DRIFT_VERSION="${PROJECT_VERSION}"
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME Lifecycle COMMAND tst_lifecycle)

qt_add_executable(tst_playback
    tst_playback.cpp
    ../src/playback/PlaybackClock.cpp
    ../src/playback/AudioOutputChannel.cpp
    ../src/playback/AudioScrubGrain.cpp
)
target_include_directories(tst_playback PRIVATE ../src)
target_link_libraries(tst_playback PRIVATE Qt6::Test Qt6::Multimedia driftcore)
drift_add_test(NAME Playback COMMAND tst_playback)

qt_add_executable(tst_layoutstore tst_layoutstore.cpp ../src/app/editor/LayoutStore.cpp)
target_include_directories(tst_layoutstore PRIVATE ../src)
# Qt6::Gui for QScreen: restoring a window means checking it against the displays
# that are actually attached now.
target_link_libraries(tst_layoutstore PRIVATE Qt6::Test Qt6::Gui)
drift_add_test(NAME LayoutStore COMMAND tst_layoutstore)
# Screen-dependent assertions, and saveWindowState deliberately drops the window
# position under Wayland (the compositor owns it there). Pin the platform so the
# test means the same thing on a dev machine as it does headless in CI.
set_tests_properties(LayoutStore PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_updateasset tst_updateasset.cpp ../src/app/online/updates/UpdateAsset.cpp)
target_include_directories(tst_updateasset PRIVATE ../src)
target_link_libraries(tst_updateasset PRIVATE Qt6::Test)
drift_add_test(NAME UpdateAsset COMMAND tst_updateasset)

qt_add_executable(tst_uifont tst_uifont.cpp)
target_link_libraries(tst_uifont PRIVATE Qt6::Test Qt6::Gui)
target_compile_definitions(tst_uifont PRIVATE
    DRIFT_TEST_UI_FONT_DIR="${CMAKE_SOURCE_DIR}/resources/fonts")
drift_add_test(NAME UiFont COMMAND tst_uifont)
# Font matching only, no window: offscreen keeps the result the same on a dev machine as in CI.
set_tests_properties(UiFont PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_addonpackage tst_addonpackage.cpp)
target_include_directories(tst_addonpackage PRIVATE ../src)
target_link_libraries(tst_addonpackage PRIVATE Qt6::Test driftengine)
target_compile_definitions(tst_addonpackage PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME AddonPackage COMMAND tst_addonpackage)

qt_add_executable(tst_packagecatalogs tst_packagecatalogs.cpp)
target_include_directories(tst_packagecatalogs PRIVATE ../src)
target_link_libraries(tst_packagecatalogs PRIVATE Qt6::Test driftengine)
target_compile_definitions(tst_packagecatalogs PRIVATE
    DRIFT_TEST_EFFECT_TEMPLATES_DIR="${CMAKE_SOURCE_DIR}/effect-templates")
drift_add_test(NAME PackageCatalogs COMMAND tst_packagecatalogs)

qt_add_executable(tst_addoncatalog
    tst_addoncatalog.cpp
    ../src/app/online/addons/AddonCatalog.cpp
    ../src/core/base/Json.cpp
)
target_include_directories(tst_addoncatalog PRIVATE ../src)
target_include_directories(tst_addoncatalog SYSTEM PRIVATE ../third_party/glaze/include)
target_link_libraries(tst_addoncatalog PRIVATE Qt6::Test Qt6::Core Qt6::Gui)
drift_add_test(NAME AddonCatalog COMMAND tst_addoncatalog)

qt_add_executable(tst_marketidentity
    tst_marketidentity.cpp
    ../src/app/online/market/MarketIdentity.cpp
)
target_include_directories(tst_marketidentity PRIVATE ../src)
target_link_libraries(tst_marketidentity PRIVATE Qt6::Test Qt6::Core)
target_compile_definitions(tst_marketidentity PRIVATE
    DRIFT_MARKET_API_URL=""
    # Valid hex on purpose: it is the shape that used to be silently decoded.
    DRIFT_MARKET_CLIENT_KEY="0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
    DRIFT_VERSION="0")
drift_add_test(NAME MarketIdentity COMMAND tst_marketidentity)

qt_add_executable(tst_marketplace
    tst_marketplace.cpp
    ../src/app/online/market/MarketIdentity.cpp
    ../src/app/online/marketplace/MarketTransport.cpp
    ../src/app/online/marketplace/MarketplaceManifest.cpp
    ../src/core/base/Json.cpp
    ../src/core/storage/StorageManager.cpp
    ../src/app/online/marketplace/MarketItem.cpp
    ../src/app/qmldata/KeyValueEntry.h
    ../src/app/online/marketplace/MarketSourceBrowser.cpp
    ../src/app/online/marketplace/MarketInstall.cpp
    ../src/app/online/marketplace/StockInstaller.cpp
    ../src/app/online/marketplace/CommunityInstaller.cpp
    ../src/app/online/marketplace/MarketInstallRouter.cpp
    ../src/app/online/assets/DriftAssetStore.cpp
    ../src/app/online/assets/SfxLibrary.cpp
    ../src/app/online/downloads/DownloadCenter.cpp
)
target_include_directories(tst_marketplace PRIVATE ../src)
target_include_directories(tst_marketplace SYSTEM PRIVATE ../third_party/glaze/include)
target_link_libraries(tst_marketplace PRIVATE Qt6::Test Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml)
target_compile_definitions(tst_marketplace PRIVATE
    DRIFT_MARKET_API_URL=""
    DRIFT_MARKET_CLIENT_KEY="0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
    DRIFT_VERSION="0")
qt_add_resources(tst_marketplace "marketplace_default"
    PREFIX "/"
    BASE ../resources
    FILES ../resources/marketplace/default-manifest.json
)
drift_add_test(NAME Marketplace COMMAND tst_marketplace)

qt_add_executable(tst_downloads
    tst_downloads.cpp
    ../src/app/online/downloads/DownloadCenter.cpp
)
target_include_directories(tst_downloads PRIVATE ../src)
target_link_libraries(tst_downloads PRIVATE Qt6::Test Qt6::Core)
drift_add_test(NAME Downloads COMMAND tst_downloads)

qt_add_executable(tst_projectbundle tst_projectbundle.cpp)
target_include_directories(tst_projectbundle PRIVATE ../src)
# zstd directly: the test forges a manifest to exercise the format version gate.
target_link_libraries(tst_projectbundle PRIVATE Qt6::Test driftengine ${DRIFT_ZSTD_TARGET})
drift_add_test(NAME ProjectBundle COMMAND tst_projectbundle)

qt_add_executable(tst_engine
    tst_engine.cpp
    # Diagnostics live in the playback layer but are engine-shaped: a collector plus a
    # plain-text rendering, exactly like DebugReport, and tested alongside it.
    ../src/playback/stats/PlaybackStats.cpp
    ../src/playback/stats/PlaybackDiagnostics.cpp
)
target_include_directories(tst_engine PRIVATE ../src)
target_link_libraries(tst_engine PRIVATE Qt6::Test Qt6::Gui Qt6::OpenGL driftengine driftcore)
target_compile_definitions(tst_engine PRIVATE
    DRIFT_TEST_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/effects"
    # Beauty / makeup packages live in the effects.core addon (drift-addons staging), not the
    # bundled VideoEd/effects tree. Optional so a checkout without the sibling repo still builds.
    DRIFT_TEST_ADDON_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/../drift-addons/staging/effects-core/effects"
    DRIFT_TEST_TRENDING_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/../drift-addons/staging/effects-trending/effects"
    DRIFT_TEST_TRANSITIONS_DIR="${CMAKE_SOURCE_DIR}/transitions"
    DRIFT_TEST_ANIMATIONS_DIR="${CMAKE_SOURCE_DIR}/animations"
    DRIFT_TEST_FONTS_DIR="${CMAKE_SOURCE_DIR}/fonts"
    DRIFT_TEST_EMOJI_FONT_DIR="${CMAKE_SOURCE_DIR}/emoji-fonts"
    DRIFT_TEST_AUDIO_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/audio-effects"
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    # Not committed (models/ is gitignored). The denoise tests skip when it is absent so a
    # checkout without the model still passes.
    DRIFT_TEST_DENOISE_MODEL_DIR="${CMAKE_SOURCE_DIR}/models/deepfilternet3"
    # Staged by drift-addons/recipes/fetch-*.py; the model tests skip when absent.
    DRIFT_TEST_VAD_MODEL_DIR="${CMAKE_SOURCE_DIR}/../drift-addons/staging/silero-vad/models/silero-vad"
)
if(DRIFT_WITH_SKIA)
    target_compile_definitions(tst_engine PRIVATE DRIFT_WITH_SKIA)
endif()
drift_add_test(NAME Engine COMMAND tst_engine)
drift_copy_effects(tst_engine)
drift_copy_transitions(tst_engine)

qt_add_executable(tst_projectpackages tst_projectpackages.cpp)
target_include_directories(tst_projectpackages PRIVATE ../src)
# Repeated drifttestapp, for the reason given above tst_mcp.
target_link_libraries(tst_projectpackages PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine drifttestapp ${DRIFT_ZSTD_TARGET})
target_compile_definitions(tst_projectpackages PRIVATE DRIFT_TEST_FONTS_DIR="${CMAKE_SOURCE_DIR}/fonts")
drift_add_test(NAME ProjectPackages COMMAND tst_projectpackages)

qt_add_executable(tst_recovery tst_recovery.cpp)
target_include_directories(tst_recovery PRIVATE ../src)
# Repeated drifttestapp, for the reason given above tst_mcp.
target_link_libraries(tst_recovery PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine drifttestapp ${DRIFT_ZSTD_TARGET})
drift_add_test(NAME Recovery COMMAND tst_recovery)

qt_add_executable(tst_storage tst_storage.cpp)
target_include_directories(tst_storage PRIVATE ../src)
target_compile_definitions(tst_storage PRIVATE DRIFT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
# Repeated drifttestapp, for the reason given above tst_mcp.
target_link_libraries(tst_storage PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine drifttestapp ${DRIFT_ZSTD_TARGET})
drift_add_test(NAME Storage COMMAND tst_storage)

qt_add_executable(tst_scenegraph tst_scenegraph.cpp)
target_include_directories(tst_scenegraph PRIVATE ../src)
# Repeated drifttestapp, for the reason given above tst_mcp.
target_link_libraries(tst_scenegraph PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine drifttestapp)
drift_add_test(NAME SceneGraph COMMAND tst_scenegraph)

qt_add_executable(tst_scenetemplates tst_scenetemplates.cpp
    ../src/app/scenegraph/SceneTemplateController.h
    ../src/app/scenegraph/SceneTemplateController.cpp)
target_include_directories(tst_scenetemplates PRIVATE ../src)
# Repeated drifttestapp, for the reason given above tst_mcp.
target_link_libraries(tst_scenetemplates PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine drifttestapp)
target_compile_definitions(tst_scenetemplates PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    DRIFT_SCENE_TEMPLATES="${CMAKE_SOURCE_DIR}/scene-templates"
    DRIFT_SCENE_TEMPLATE_STRINGS="${CMAKE_SOURCE_DIR}/src/app/scenegraph/SceneTemplateStrings.cpp")
# Where the Android and web builds have the bundled ones.
qt_add_resources(tst_scenetemplates "scene_templates"
    PREFIX "/packages"
    BASE data
    FILES
        data/scene-templates/graph/procedural.json
        data/scene-templates/graph/main.lua
        data/scene-templates/graph/scene.json
        data/scene-templates/graph/card.png)
drift_add_test(NAME SceneTemplates COMMAND tst_scenetemplates)

qt_add_executable(tst_scenegraphmapping tst_scenegraphmapping.cpp
    ../src/app/scenegraph/SceneGraphMapping.cpp)
target_include_directories(tst_scenegraphmapping PRIVATE ../src)
target_link_libraries(tst_scenegraphmapping PRIVATE Qt6::Test Qt6::Gui Qt6::Qml drifttestnodegraph driftscenegraph)
drift_add_test(NAME SceneGraphMapping COMMAND tst_scenegraphmapping)

qt_add_executable(tst_scenegraphcontroller tst_scenegraphcontroller.cpp
    ../src/app/scenegraph/SceneGraphController.cpp
    ../src/app/scenegraph/SceneGraphMapping.cpp
    ../src/app/scenegraph/SceneViews.h)
target_include_directories(tst_scenegraphcontroller PRIVATE ../src)
target_link_libraries(tst_scenegraphcontroller PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp drifttestnodegraph driftcore driftengine drifttestapp)
drift_add_test(NAME SceneGraphController COMMAND tst_scenegraphcontroller)

qt_add_executable(tst_effectshaders tst_effectshaders.cpp)
target_include_directories(tst_effectshaders PRIVATE ../src)
target_link_libraries(tst_effectshaders PRIVATE Qt6::Test Qt6::Gui Qt6::OpenGL driftengine driftcore)
target_compile_definitions(tst_effectshaders PRIVATE
    DRIFT_TEST_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/effects"
    DRIFT_TEST_TRANSITIONS_DIR="${CMAKE_SOURCE_DIR}/transitions")
drift_add_test(NAME EffectShaders COMMAND tst_effectshaders)

if(DRIFT_WITH_SKIA)
    qt_add_executable(tst_skia tst_skia.cpp)
    target_include_directories(tst_skia PRIVATE ../src)
    # Skia::Skia directly: the test's painters draw with SkCanvas themselves.
    target_link_libraries(tst_skia PRIVATE Qt6::Test Qt6::Gui Qt6::OpenGL driftengine Skia::Skia)
    target_compile_definitions(tst_skia PRIVATE
        DRIFT_TEST_FONTS_DIR="${CMAKE_SOURCE_DIR}/fonts"
        DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
        DRIFT_TEST_EMOJI_FONT_DIR="${CMAKE_SOURCE_DIR}/emoji-fonts")
    drift_add_test(NAME Skia COMMAND tst_skia)

    qt_add_executable(tst_vector tst_vector.cpp)
    target_include_directories(tst_vector PRIVATE ../src)
    target_link_libraries(tst_vector PRIVATE Qt6::Test Qt6::Gui Qt6::OpenGL driftengine driftcore)
    target_compile_definitions(tst_vector PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
    drift_add_test(NAME Vector COMMAND tst_vector)
endif()

# Links driftapp like tst_mcp_golden, so the app controllers are compiled once, in driftapp.
qt_add_executable(tst_mcp tst_mcp.cpp)
target_include_directories(tst_mcp PRIVATE ../src)
# drifttestapp is repeated after driftapp on purpose. driftapp's McpServer.cpp and McpMarket.cpp
# reference handleJsonRpc and MarketSourceBrowser, which the app gets from the drift executable's
# own sources and a test only gets from drifttestapp. CMake orders a dependency before its
# dependents, so with DRIFT_LIB_TYPE=STATIC the linker has already passed those archive members
# when driftapp asks for them; naming it again gives the linker a second look. Shared builds
# resolve this without help, which is why CI does not see it.
target_link_libraries(tst_mcp PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Network Qt6::Multimedia Qt6::Concurrent drifttestapp driftapp driftcore driftengine driftsurfaces drifttestapp)
target_compile_definitions(tst_mcp PRIVATE DRIFT_VERSION="${PROJECT_VERSION}"
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
qt_add_resources(tst_mcp "procedural_docs"
    PREFIX "/docs"
    BASE "${CMAKE_SOURCE_DIR}/docs"
    FILES "${CMAKE_SOURCE_DIR}/docs/procedural.md" "${CMAKE_SOURCE_DIR}/docs/project-folder.md"
)
# lupdate parses a source it has no parser for as C++. The exclusion is compared against the
# source path as written, so the resource is named without "..".
set_property(TARGET tst_mcp APPEND PROPERTY QT_EXCLUDE_SOURCES_FROM_TRANSLATION
    "${CMAKE_SOURCE_DIR}/docs/procedural.md" "${CMAKE_SOURCE_DIR}/docs/project-folder.md")
drift_add_test(NAME Mcp COMMAND tst_mcp)
drift_copy_effects(tst_mcp)
drift_copy_transitions(tst_mcp)

# Not a test: writes the generated project schemas, a writer-made project folder and the MCP tool
# descriptors for `scripts/dev/verify.py contracts`, which validates them with jsonschema. Links
# drifttestapp for the same reason tst_mcp does.
qt_add_executable(contractsexport contractsexport.cpp)
target_include_directories(contractsexport PRIVATE ../src)
target_link_libraries(contractsexport PRIVATE Qt6::Gui Qt6::Quick Qt6::Network Qt6::Multimedia Qt6::Concurrent drifttestapp driftapp driftcore driftengine driftsurfaces)

# The view headers are sources so moc generates the staticMetaObject the key check reads.
qt_add_executable(tst_viewjson tst_viewjson.cpp
    ../src/app/qmldata/KeyValueEntry.h ../src/app/editor/MaskView.h ../src/app/editor/sessions/KeyframePointView.h
    ../src/app/editor/TextStyleViews.h ../src/app/editor/TextCatalogViews.h ../src/app/editor/TimelineViews.h
    ../src/app/editor/EffectViews.h ../src/app/editor/EffectCatalogViews.h ../src/app/editor/ExportGadgets.h)
target_include_directories(tst_viewjson PRIVATE ../src)
target_link_libraries(tst_viewjson PRIVATE Qt6::Test driftcore)
drift_add_test(NAME ViewJson COMMAND tst_viewjson)

qt_add_executable(tst_json tst_json.cpp)
target_include_directories(tst_json PRIVATE ../src)
target_link_libraries(tst_json PRIVATE Qt6::Test driftcore)
drift_add_test(NAME Json COMMAND tst_json)

# MCP JSON pinned byte for byte (tests/data/mcp-golden). Links driftapp like tst_editorstate, so
# every app controller (and the tst_mcp source list's dispatcher and MCP controller) is already in.
qt_add_executable(tst_mcp_golden tst_mcp_golden.cpp)
target_include_directories(tst_mcp_golden PRIVATE ../src)
# Repeated drifttestapp, for the reason given above tst_mcp.
target_link_libraries(tst_mcp_golden PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine drifttestapp)
target_compile_definitions(tst_mcp_golden PRIVATE DRIFT_VERSION="${PROJECT_VERSION}"
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME McpGolden COMMAND tst_mcp_golden)
drift_copy_effects(tst_mcp_golden)
drift_copy_audio_effects(tst_mcp_golden)
drift_copy_transitions(tst_mcp_golden)

qt_add_executable(tst_thememanager tst_thememanager.cpp)
target_include_directories(tst_thememanager PRIVATE ../src)
target_compile_definitions(tst_thememanager PRIVATE
    "DRIFT_MAIN_CPP=\"${CMAKE_SOURCE_DIR}/src/app/main.cpp\""
    "DRIFT_THEME_QML=\"${CMAKE_SOURCE_DIR}/src/qml/Theme.qml\""
)
target_link_libraries(tst_thememanager PRIVATE Qt6::Test Qt6::Qml Qt6::Quick drifttestzip drifttesttheme)
qt_add_resources(tst_thememanager "drift_themes"
    PREFIX "/themes"
    BASE "${CMAKE_SOURCE_DIR}/resources/themes"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/themes/dark.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/light.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/graphite.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/frost.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/theme.schema.json"
)
drift_add_test(NAME ThemeManager COMMAND tst_thememanager)
set_tests_properties(ThemeManager PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Runs lupdate and fails if i18n/*.ts would change — i.e. someone added qsTr/tr and
# did not run `cmake --build build --target update_translations`. Skipped where lupdate cannot
# parse QML: there the test would rewrite the checkout's catalogs without their QML strings
# before failing on the diff it caused itself (#167).
if(DRIFT_LUPDATE_HAS_QML)
    drift_add_test(NAME Translations
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DBINARY_DIR=${CMAKE_BINARY_DIR}
            -DCONFIG=$<CONFIG>
            -P ${CMAKE_SOURCE_DIR}/cmake/CheckTranslations.cmake
    )
else()
    message(STATUS "lupdate has no QML support; skipping the Translations test.")
endif()

set(_drift_windowbackdrop_platform)
foreach(_src ${DRIFT_BACKDROP_PLATFORM_SOURCES})
    list(APPEND _drift_windowbackdrop_platform "${CMAKE_SOURCE_DIR}/${_src}")
endforeach()
qt_add_executable(tst_windowbackdrop
    tst_windowbackdrop.cpp
    ../src/ui/theme/backdrop/WindowBackdrop.cpp
    ${_drift_windowbackdrop_platform}
)
target_include_directories(tst_windowbackdrop PRIVATE ../src)
target_compile_definitions(tst_windowbackdrop PRIVATE
    ${DRIFT_BACKDROP_PLATFORM_DEFS}
)
target_link_libraries(tst_windowbackdrop PRIVATE Qt6::Test Qt6::Qml Qt6::Quick drifttestzip drifttesttheme ${DRIFT_BACKDROP_PLATFORM_LIBS})
qt_add_resources(tst_windowbackdrop "drift_themes"
    PREFIX "/themes"
    BASE "${CMAKE_SOURCE_DIR}/resources/themes"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/themes/dark.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/light.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/graphite.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/frost.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/theme.schema.json"
)
drift_add_test(NAME WindowBackdrop COMMAND tst_windowbackdrop)
set_tests_properties(WindowBackdrop PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_workspacestore tst_workspacestore.cpp ../src/app/editor/WorkspaceStore.cpp)
target_include_directories(tst_workspacestore PRIVATE ../src)
target_link_libraries(tst_workspacestore PRIVATE Qt6::Test Qt6::Core driftcore)
string(JOIN "|" _drift_workspace_files ${DRIFT_WORKSPACE_PRESET_FILES})
target_compile_definitions(tst_workspacestore PRIVATE DRIFT_TEST_WORKSPACE_FILES="${_drift_workspace_files}")
qt_add_resources(tst_workspacestore "workspace_presets"
    PREFIX "/workspaces"
    BASE ../resources/workspaces
    FILES ${DRIFT_WORKSPACE_PRESET_FILES}
)
drift_add_test(NAME WorkspaceStore COMMAND tst_workspacestore)

qt_add_executable(tst_presetstores tst_presetstores.cpp ../src/app/crash/CrashStore.cpp)
target_include_directories(tst_presetstores PRIVATE ../src)
target_link_libraries(tst_presetstores PRIVATE Qt6::Test Qt6::Core driftcore)
drift_add_test(NAME PresetStores COMMAND tst_presetstores)

qt_add_executable(tst_voicelibrary tst_voicelibrary.cpp)
target_include_directories(tst_voicelibrary PRIVATE ../src)
target_link_libraries(tst_voicelibrary PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine)
target_compile_definitions(tst_voicelibrary PRIVATE DRIFT_VERSION="${PROJECT_VERSION}")
drift_add_test(NAME VoiceLibrary COMMAND tst_voicelibrary)
set_tests_properties(VoiceLibrary PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Qt target, not find_program: distros that ship Qt 5 next to Qt 6 put Qt 5's qmltestrunner
# on PATH in the same bin directory.
if(TARGET Qt6::qmltestrunner)
    drift_add_test(NAME MarkerNameInput COMMAND Qt6::qmltestrunner
        -input "${CMAKE_CURRENT_SOURCE_DIR}/qml/markers")
    set_tests_properties(MarkerNameInput PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# The catalog view headers are sources so moc generates the staticMetaObject of the gadgets
# SearchIndex reads from the editor's catalogs.
qt_add_executable(tst_searchindex tst_searchindex.cpp ../src/app/editor/SearchIndex.cpp
    ../src/app/editor/EffectCatalogViews.h ../src/app/editor/CatalogViews.h ../src/app/editor/TimelineViews.h
    ../src/app/editor/EffectViews.h ../src/app/editor/MaskView.h ../src/app/editor/sessions/KeyframePointView.h)
target_include_directories(tst_searchindex PRIVATE ../src)
target_link_libraries(tst_searchindex PRIVATE Qt6::Test Qt6::Core)
target_compile_definitions(tst_searchindex PRIVATE DRIFT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
drift_add_test(NAME SearchIndex COMMAND tst_searchindex)

qt_add_executable(tst_tracking tst_tracking.cpp ../src/engine/tracking/MotionTracking.cpp)
target_include_directories(tst_tracking PRIVATE ../src)
target_link_libraries(tst_tracking PRIVATE Qt6::Test Qt6::Core Qt6::Gui)
drift_add_test(NAME Tracking COMMAND tst_tracking)

qt_add_executable(tst_generators tst_generators.cpp)
target_include_directories(tst_generators PRIVATE ../src)
target_link_libraries(tst_generators PRIVATE Qt6::Test Qt6::Gui driftengine driftcore driftprocedural)
if(DRIFT_WITH_SKIA)
    target_link_libraries(tst_generators PRIVATE Skia::Skia)
    target_compile_definitions(tst_generators PRIVATE DRIFT_WITH_SKIA)
endif()
drift_add_test(NAME Generators COMMAND tst_generators)

qt_add_executable(tst_procedural tst_procedural.cpp)
target_include_directories(tst_procedural PRIVATE ../src)
target_link_libraries(tst_procedural PRIVATE Qt6::Test driftprocedural)
if(DRIFT_SYSTEM_LUA)
    target_compile_definitions(tst_procedural PRIVATE DRIFT_SYSTEM_LUA=1)
endif()
drift_add_test(NAME Procedural COMMAND tst_procedural)

qt_add_executable(tst_proceduralpackages tst_proceduralpackages.cpp)
target_include_directories(tst_proceduralpackages PRIVATE ../src)
target_link_libraries(tst_proceduralpackages PRIVATE Qt6::Test Qt6::Gui driftengine driftcore driftscenegraph)
target_compile_definitions(tst_proceduralpackages PRIVATE DRIFT_TEST_FONTS_DIR="${CMAKE_SOURCE_DIR}/fonts"
                                                          DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME ProceduralPackages COMMAND tst_proceduralpackages)

qt_add_executable(tst_proceduralrender tst_proceduralrender.cpp)
target_include_directories(tst_proceduralrender PRIVATE ../src)
target_link_libraries(tst_proceduralrender PRIVATE Qt6::Test Qt6::Gui Qt6::OpenGL driftengine driftcore driftprocedural driftscenegraph)
target_compile_definitions(tst_proceduralrender PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME ProceduralRender COMMAND tst_proceduralrender)

qt_add_executable(tst_animationpackage tst_animationpackage.cpp)
target_include_directories(tst_animationpackage PRIVATE ../src)
target_link_libraries(tst_animationpackage PRIVATE Qt6::Test driftengine driftcore)
target_compile_definitions(tst_animationpackage PRIVATE
    DRIFT_TEST_ANIMATIONS_DIR="${CMAKE_SOURCE_DIR}/animations")
drift_add_test(NAME AnimationPackage COMMAND tst_animationpackage)

qt_add_executable(tst_forgedraft tst_forgedraft.cpp
    ../src/app/forge/ForgeDraft.cpp
    ../src/app/forge/ForgePreview.cpp)
target_include_directories(tst_forgedraft PRIVATE ../src)
target_link_libraries(tst_forgedraft PRIVATE Qt6::Test driftengine driftcore)
drift_add_test(NAME ForgeDraft COMMAND tst_forgedraft)

qt_add_executable(tst_forgedoc tst_forgedoc.cpp)
target_include_directories(tst_forgedoc PRIVATE ../src)
target_link_libraries(tst_forgedoc PRIVATE Qt6::Test driftforge)
target_compile_definitions(tst_forgedoc PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME ForgeDoc COMMAND tst_forgedoc)

qt_add_executable(tst_scenedoc tst_scenedoc.cpp)
target_include_directories(tst_scenedoc PRIVATE ../src)
target_link_libraries(tst_scenedoc PRIVATE Qt6::Test driftscenegraph)
target_compile_definitions(tst_scenedoc PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME SceneDoc COMMAND tst_scenedoc)

qt_add_executable(tst_scenecompiler tst_scenecompiler.cpp)
target_include_directories(tst_scenecompiler PRIVATE ../src)
target_link_libraries(tst_scenecompiler PRIVATE Qt6::Test driftscenegraph)
target_compile_definitions(tst_scenecompiler PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME SceneCompiler COMMAND tst_scenecompiler)

qt_add_executable(tst_nodegraphmodels tst_nodegraphmodels.cpp)
target_include_directories(tst_nodegraphmodels PRIVATE ../src)
target_link_libraries(tst_nodegraphmodels PRIVATE Qt6::Test Qt6::Core Qt6::Qml drifttestnodegraph)
drift_add_test(NAME NodeGraphModels COMMAND tst_nodegraphmodels)

qt_add_executable(tst_forgecompiler tst_forgecompiler.cpp)
target_include_directories(tst_forgecompiler PRIVATE ../src)
target_link_libraries(tst_forgecompiler PRIVATE Qt6::Test driftforge)
target_compile_definitions(tst_forgecompiler PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME ForgeCompiler COMMAND tst_forgecompiler)

qt_add_executable(tst_forgeexport tst_forgeexport.cpp)
target_include_directories(tst_forgeexport PRIVATE ../src)
target_link_libraries(tst_forgeexport PRIVATE Qt6::Test driftforge)
target_compile_definitions(tst_forgeexport PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME ForgeExport COMMAND tst_forgeexport)

qt_add_executable(tst_audioforge tst_audioforge.cpp)
target_include_directories(tst_audioforge PRIVATE ../src)
target_link_libraries(tst_audioforge PRIVATE Qt6::Test driftforge)
target_compile_definitions(tst_audioforge PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME AudioForge COMMAND tst_audioforge)

qt_add_executable(tst_audiospace tst_audiospace.cpp)
target_include_directories(tst_audiospace PRIVATE ../src)
target_link_libraries(tst_audiospace PRIVATE Qt6::Test driftaudiodsp)
target_compile_definitions(tst_audiospace PRIVATE
    DRIFT_TEST_AUDIO_EFFECTS_DIR="${CMAKE_SOURCE_DIR}/audio-effects")
drift_add_test(NAME AudioSpace COMMAND tst_audiospace)

qt_add_executable(tst_spatialaudio tst_spatialaudio.cpp)
target_include_directories(tst_spatialaudio PRIVATE ../src)
target_link_libraries(tst_spatialaudio PRIVATE Qt6::Test driftaudiodsp)
# It compiles the filters of SpatialDsp.h itself, which are only exact without fused multiply-adds.
if(DRIFT_NO_FP_CONTRACT)
    target_compile_options(tst_spatialaudio PRIVATE "${DRIFT_NO_FP_CONTRACT}")
endif()
drift_add_test(NAME SpatialAudio COMMAND tst_spatialaudio)

qt_add_executable(tst_ears tst_ears.cpp)
target_include_directories(tst_ears PRIVATE ../src)
target_link_libraries(tst_ears PRIVATE Qt6::Test driftaudiodsp)
target_compile_definitions(tst_ears PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME Ears COMMAND tst_ears)

qt_add_executable(tst_forgegraphmapping tst_forgegraphmapping.cpp
    ../src/app/forge/ForgeGraphMapping.cpp)
target_include_directories(tst_forgegraphmapping PRIVATE ../src)
target_link_libraries(tst_forgegraphmapping PRIVATE Qt6::Test Qt6::Gui Qt6::Qml drifttestnodegraph driftforge)
drift_add_test(NAME ForgeGraphMapping COMMAND tst_forgegraphmapping)

qt_add_executable(tst_audioforgemapping tst_audioforgemapping.cpp
    ../src/app/forge/audio/RackGraphMapping.cpp)
target_include_directories(tst_audioforgemapping PRIVATE ../src)
target_link_libraries(tst_audioforgemapping PRIVATE Qt6::Test Qt6::Gui Qt6::Qml drifttestnodegraph driftforge)
target_compile_definitions(tst_audioforgemapping PRIVATE
    DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
drift_add_test(NAME AudioForgeMapping COMMAND tst_audioforgemapping)

qt_add_executable(tst_transform3d tst_transform3d.cpp)
target_include_directories(tst_transform3d PRIVATE ../src)
target_link_libraries(tst_transform3d PRIVATE Qt6::Test Qt6::Gui driftengine driftcore)
drift_add_test(NAME Transform3d COMMAND tst_transform3d)

qt_add_executable(tst_crashreport
    tst_crashreport.cpp
    ../src/app/crash/CrashBundle.cpp
    ../src/app/crash/CrashMeta.cpp
    ../src/app/crash/CrashReason.cpp
    ../src/app/crash/CrashStore.cpp
    ../src/app/crash/LogScrubber.cpp)
target_include_directories(tst_crashreport PRIVATE ../src)
target_link_libraries(tst_crashreport PRIVATE Qt6::Test Qt6::Core driftcore ${DRIFT_ZSTD_TARGET})
drift_add_test(NAME CrashReport COMMAND tst_crashreport)

if(UNIX AND NOT ANDROID AND NOT EMSCRIPTEN)
    qt_add_executable(tst_crashhandler_posix
        tst_crashhandler_posix.cpp
        ../src/app/platform/CrashHandler_posix.cpp)
    target_include_directories(tst_crashhandler_posix PRIVATE ../src)
    target_link_libraries(tst_crashhandler_posix PRIVATE Qt6::Test Qt6::Core)
    drift_add_test(NAME CrashHandlerPosix COMMAND tst_crashhandler_posix)
endif()

# MSVC caps an object file at 65,535 sections and the big test translation units reach it: every
# QStringLiteral is its own COMDAT, and the MCP tests hold thousands. Over the cap the compiler
# stops with "fatal error C1128: number of sections exceeded object file format limit", so no
# further test can be added to these files without /bigobj. The flag only widens a field in the
# object header — the linker output is unchanged — and GCC and Clang have no such limit.
if(MSVC)
    foreach(target tst_mcp tst_engine tst_editorstate tst_core)
        target_compile_options(${target} PRIVATE /bigobj)
    endforeach()
endif()

# These take 2.5 to 4 GB each to compile. Side by side with a cold ccache they ran 16 GB CI runners
# out of memory, so Ninja compiles them one at a time. Other generators ignore pools.
set_property(GLOBAL APPEND PROPERTY JOB_POOLS drift_big_tests=1)
set_target_properties(tst_mcp tst_engine tst_editorstate PROPERTIES JOB_POOL_COMPILE drift_big_tests)

# The command bar's prompt builder and retriever are checked against fixtures generated by the Python
# that produced the model's training data (cactus-research/scripts/make_cpp_fixtures.py). Linked
# against driftapp for the live McpCatalog comparison, and like tst_mcp, because the catalog lists the
# typed ops, which reach their McpDispatcher handlers.
qt_add_executable(tst_commandbar tst_commandbar.cpp)
target_include_directories(tst_commandbar PRIVATE ../src)
target_link_libraries(tst_commandbar PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine driftsurfaces)
target_compile_definitions(tst_commandbar PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data" DRIFT_VERSION="${PROJECT_VERSION}")
drift_add_test(NAME CommandBar COMMAND tst_commandbar)

qt_add_executable(tst_controlsurfaces tst_controlsurfaces.cpp)
target_include_directories(tst_controlsurfaces PRIVATE ../src)
target_link_libraries(tst_controlsurfaces PRIVATE Qt6::Test Qt6::Core driftsurfaces)
drift_add_test(NAME ControlSurfaces COMMAND tst_controlsurfaces)

qt_add_executable(tst_midisurfaces tst_midisurfaces.cpp)
target_include_directories(tst_midisurfaces PRIVATE ../src)
target_link_libraries(tst_midisurfaces PRIVATE Qt6::Test Qt6::Core driftsurfaces)
drift_add_test(NAME MidiSurfaces COMMAND tst_midisurfaces)

qt_add_executable(tst_osc tst_osc.cpp)
target_include_directories(tst_osc PRIVATE ../src)
target_link_libraries(tst_osc PRIVATE Qt6::Test Qt6::Core Qt6::Network driftsurfaces)
drift_add_test(NAME Osc COMMAND tst_osc)

qt_add_executable(tst_remote tst_remote.cpp)
target_include_directories(tst_remote PRIVATE ../src)
target_link_libraries(tst_remote PRIVATE Qt6::Test Qt6::Core Qt6::Network driftsurfaces)
drift_add_test(NAME Remote COMMAND tst_remote)

qt_add_executable(tst_projectfolder tst_projectfolder.cpp)
target_include_directories(tst_projectfolder PRIVATE ../src)
target_link_libraries(tst_projectfolder PRIVATE Qt6::Test driftcore driftengine)
target_compile_definitions(tst_projectfolder PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
drift_add_test(NAME ProjectFolder COMMAND tst_projectfolder)

qt_add_executable(tst_saveparts tst_saveparts.cpp core/CoreTestSupport.h core/CoreTestSupport.cpp)
target_include_directories(tst_saveparts PRIVATE ../src .)
target_link_libraries(tst_saveparts PRIVATE Qt6::Test Qt6::Gui driftcore driftengine)
target_compile_definitions(tst_saveparts PRIVATE DRIFT_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
drift_add_test(NAME SaveParts COMMAND tst_saveparts)

if(NOT ANDROID AND NOT EMSCRIPTEN)
    # drifttestapp is what driftapp's MCP and marketplace objects need once RenderTask pulls them in.
    qt_add_executable(tst_farm tst_farm.cpp)
    target_include_directories(tst_farm PRIVATE ../src)
    target_link_libraries(tst_farm PRIVATE Qt6::Test Qt6::Gui Qt6::Quick Qt6::Multimedia Qt6::Concurrent Qt6::Network drifttestapp driftapp driftcore driftengine)
    target_compile_definitions(tst_farm PRIVATE DRIFT_VERSION="${PROJECT_VERSION}")
    drift_add_test(NAME Farm COMMAND tst_farm)
endif()

# User-level behaviour cases (timeline.header.resize, export.cancel, ...), one function per case
# and one data row per variant. The resize case loads the shipped QML from src/qml against a Drift
# module the test registers itself (the real one is compiled into the drift executable), so
# SearchIndex, WorkspaceStore, ToolCursor and WindowBackdrop, which live in drift, are compiled
# here, with the theme, workspace and search-index resources the app embeds.
qt_add_executable(tst_scenarios
    tst_scenarios.cpp
    ../src/app/editor/SearchIndex.cpp
    ../src/app/editor/WorkspaceStore.cpp
    ../src/ui/preview/ToolCursor.cpp
    ../src/ui/theme/backdrop/WindowBackdrop.cpp
    ${_drift_windowbackdrop_platform}
)
target_include_directories(tst_scenarios PRIVATE ../src)
target_compile_definitions(tst_scenarios PRIVATE
    DRIFT_VERSION="${PROJECT_VERSION}"
    DRIFT_QML_DIR="${CMAKE_SOURCE_DIR}/src/qml"
    ${DRIFT_BACKDROP_PLATFORM_DEFS})
target_link_libraries(tst_scenarios PRIVATE Qt6::Test Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Multimedia Qt6::Concurrent
    Qt6::Network drifttestapp driftapp driftcore driftengine FFmpeg::FFmpeg ${DRIFT_BACKDROP_PLATFORM_LIBS})
qt_add_resources(tst_scenarios "scenario_themes"
    PREFIX "/themes"
    BASE "${CMAKE_SOURCE_DIR}/resources/themes"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/themes/dark.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/light.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/graphite.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/frost.json"
        "${CMAKE_SOURCE_DIR}/resources/themes/theme.schema.json"
)
qt_add_resources(tst_scenarios "scenario_workspaces"
    PREFIX "/workspaces"
    BASE ../resources/workspaces
    FILES ${DRIFT_WORKSPACE_PRESET_FILES}
)
qt_add_resources(tst_scenarios "scenario_search_index"
    PREFIX "/"
    BASE ../resources
    FILES ../resources/search-index.json
)
drift_add_test(NAME Scenarios COMMAND tst_scenarios)
drift_copy_effects(tst_scenarios)
drift_copy_audio_effects(tst_scenarios)
drift_copy_transitions(tst_scenarios)

# scripts/dev/verify.py runs `qtest` suites itself to pass them QtTest's -o options for case-level
# XML; ctest has no per-test extra arguments. Every test registered above is a QtTest binary
# (qmltestrunner takes the same options) except the Translations CMake script.
get_directory_property(_drift_qtest_suites TESTS)
list(REMOVE_ITEM _drift_qtest_suites Translations)
set_property(TEST ${_drift_qtest_suites} APPEND PROPERTY LABELS qtest)

# Aggregate targets for test-only builds: they depend on the test executables and nothing else, so
# they never build drift, the QML cache or tools/. The quick set is read from verification.json.
get_directory_property(_drift_test_targets BUILDSYSTEM_TARGETS)
set(_drift_exe_targets "")
foreach(_t IN LISTS _drift_test_targets)
    get_target_property(_type ${_t} TYPE)
    if(_type STREQUAL "EXECUTABLE")
        list(APPEND _drift_exe_targets ${_t})
    endif()
endforeach()

set(_drift_policy "${CMAKE_SOURCE_DIR}/tests/verification.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_drift_policy}")
file(READ "${_drift_policy}" _drift_policy_json)
string(JSON _drift_quick_suites GET "${_drift_policy_json}" profiles quick requiredSuites)
string(JSON _drift_quick_count LENGTH "${_drift_quick_suites}")
set(_drift_quick_names "")
math(EXPR _last "${_drift_quick_count} - 1")
foreach(_i RANGE ${_last})
    string(JSON _suite GET "${_drift_quick_suites}" ${_i})
    list(APPEND _drift_quick_names "${_suite}")
endforeach()

# Parallel CTest. verification.json "parallel" classifies what each suite shares with other
# processes, and the classes become CTest properties, so `ctest -j` and `verify.py quick --jobs`
# keep conflicting suites apart:
#   profile  RESOURCE_LOCK drift_profile where the environment below cannot isolate Qt's app data
#   gpu      RESOURCE_LOCK gpu: one suite drives the GL driver at a time
#   port     RESOURCE_LOCK port_<n> for each fixed port listed in "ports"
#   encoder  PROCESSORS 2: the ffmpeg CLI and libx264 start a thread per core
#   pure     nothing
# A suite without an entry is unreviewed and takes the drift_profile lock on every platform.
#
# Every suite also runs with its own temp directory, and on non-Apple Unix its own HOME and XDG_*
# directories, under <build>/test-home/<suite>. QStandardPaths' test mode keeps its stores in
# $HOME/.qttest and ignores XDG; QSettings and the normal locations follow XDG. A suite never runs
# concurrently with itself, so a per-suite directory is unique per invocation. Windows keeps
# settings in the registry and known folders and macOS in CFPreferences, neither of which these
# variables move, so profile suites stay locked there. XDG_RUNTIME_DIR is left alone: it holds the
# Wayland and PulseAudio sockets, and Qt rejects a runtime directory that is not 0700.
if(UNIX AND NOT APPLE)
    set(_drift_env_isolates_profile TRUE)
else()
    set(_drift_env_isolates_profile FALSE)
endif()
string(JSON _drift_parallel GET "${_drift_policy_json}" parallel)
get_directory_property(_drift_parallel_tests TESTS)
set(_drift_unreviewed "")
foreach(_test IN LISTS _drift_parallel_tests)
    set(_home "${CMAKE_BINARY_DIR}/test-home/${_test}")
    set(_env "TMPDIR=${_home}/tmp")
    set(_dirs tmp)
    if(WIN32)
        list(APPEND _env "TMP=${_home}/tmp" "TEMP=${_home}/tmp")
    elseif(NOT APPLE)
        list(APPEND _env "HOME=${_home}/home" "XDG_CONFIG_HOME=${_home}/config" "XDG_DATA_HOME=${_home}/data"
             "XDG_CACHE_HOME=${_home}/cache" "XDG_STATE_HOME=${_home}/state")
        list(APPEND _dirs home config data cache state)
    endif()
    foreach(_d IN LISTS _dirs)
        file(MAKE_DIRECTORY "${_home}/${_d}")
    endforeach()
    set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT ${_env})

    # The vidstab suites need DWARF unwinding so LSan sees libavfilter.so past pinned FFmpeg's
    # -fomit-frame-pointer av_malloc; enabling it globally makes allocation-heavy suites like
    # ThemeManager ~60x slower and trips their cycle-detection time bounds.
    if("address" IN_LIST DRIFT_SANITIZE AND (_test STREQUAL "Engine" OR _test STREQUAL "EditorState"))
        set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "ASAN_OPTIONS=path_list_append:fast_unwind_on_malloc=0")
    endif()

    string(JSON _entry ERROR_VARIABLE _missing GET "${_drift_parallel}" "${_test}")
    if(_missing)
        list(APPEND _drift_unreviewed ${_test})
        set_property(TEST ${_test} PROPERTY RESOURCE_LOCK drift_profile)
        continue()
    endif()
    string(JSON _classes GET "${_entry}" isolation)
    string(JSON _class_count LENGTH "${_classes}")
    if(_class_count EQUAL 0)
        message(FATAL_ERROR "verification.json parallel.${_test}.isolation is empty; use [\"pure\"]")
    endif()
    set(_locks "")
    math(EXPR _class_last "${_class_count} - 1")
    foreach(_i RANGE ${_class_last})
        string(JSON _class GET "${_classes}" ${_i})
        if(_class STREQUAL "profile")
            if(NOT _drift_env_isolates_profile)
                list(APPEND _locks drift_profile)
            endif()
        elseif(_class STREQUAL "gpu")
            list(APPEND _locks gpu)
        elseif(_class STREQUAL "port")
            string(JSON _ports GET "${_entry}" ports)
            string(JSON _port_count LENGTH "${_ports}")
            math(EXPR _port_last "${_port_count} - 1")
            foreach(_p RANGE ${_port_last})
                string(JSON _port GET "${_ports}" ${_p})
                list(APPEND _locks "port_${_port}")
            endforeach()
        elseif(_class STREQUAL "encoder")
            set_property(TEST ${_test} PROPERTY PROCESSORS 2)
        elseif(NOT _class STREQUAL "pure")
            message(FATAL_ERROR "verification.json parallel.${_test}: unknown isolation class '${_class}' "
                                "(valid: pure, profile, gpu, port, encoder)")
        endif()
    endforeach()
    if(_locks)
        set_property(TEST ${_test} PROPERTY RESOURCE_LOCK ${_locks})
    endif()
endforeach()
if(_drift_unreviewed)
    message(STATUS "Tests without a verification.json parallel entry (locked as drift_profile): ${_drift_unreviewed}")
endif()

# CTest name -> executable target, or null for tests that run something else (Translations' cmake -P,
# qmltestrunner's imported target).
set(_drift_test_map "")
set(_drift_quick_targets "")
get_directory_property(_drift_all_tests TESTS)
foreach(_test IN LISTS _drift_all_tests)
    get_property(_target GLOBAL PROPERTY "DRIFT_TEST_TARGET_${_test}")
    if(NOT _target IN_LIST _drift_exe_targets)
        set(_target "")
    endif()
    if(_target STREQUAL "")
        list(APPEND _drift_test_map "\"${_test}\": null")
    else()
        list(APPEND _drift_test_map "\"${_test}\": \"${_target}\"")
        if(_test IN_LIST _drift_quick_names)
            list(APPEND _drift_quick_targets ${_target})
        endif()
    endif()
endforeach()

# Sources per executable, relative to the source tree, for verify.py --changed. Generated and
# generator-expression sources are skipped: they are not edited by hand.
set(_drift_source_map "")
foreach(_t IN LISTS _drift_exe_targets)
    get_target_property(_srcs ${_t} SOURCES)
    set(_rel "")
    foreach(_s IN LISTS _srcs)
        if(_s MATCHES "^\\$<")
            continue()
        endif()
        cmake_path(ABSOLUTE_PATH _s BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE OUTPUT_VARIABLE _abs)
        file(RELATIVE_PATH _r "${CMAKE_SOURCE_DIR}" "${_abs}")
        list(APPEND _rel "\"${_r}\"")
    endforeach()
    list(JOIN _rel ", " _rel)
    list(APPEND _drift_source_map "\"${_t}\": [${_rel}]")
endforeach()

list(JOIN _drift_test_map ",\n    " _drift_test_map)
list(JOIN _drift_source_map ",\n    " _drift_source_map)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/verification-targets.json" CONTENT
"{\n  \"tests\": {\n    ${_drift_test_map}\n  },\n  \"sources\": {\n    ${_drift_source_map}\n  }\n}\n")

add_custom_target(drift_tests_all)
add_dependencies(drift_tests_all ${_drift_exe_targets})
add_custom_target(drift_tests_quick)
list(REMOVE_DUPLICATES _drift_quick_targets)
add_dependencies(drift_tests_quick ${_drift_quick_targets})

if(DRIFT_FUZZ)
    add_subdirectory(fuzz)
endif()

if(DRIFT_PCH)
    foreach(_t drifttesttheme drifttestnodegraph drifttestapp)
        target_precompile_headers(${_t} PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/src/pch/DriftPch.h>")
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(${_t} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-Xclang -fno-pch-timestamp>")
        endif()
    endforeach()
    foreach(_t tst_core tst_keyframeview tst_input tst_manip tst_crashreport tst_scenarios)
        if(TARGET ${_t})
            target_precompile_headers(${_t} PRIVATE
                "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/src/pch/DriftTestPch.h>")
            if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
                target_compile_options(${_t} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-Xclang -fno-pch-timestamp>")
            endif()
        endif()
    endforeach()
endif()

drift_directory_warnings()
