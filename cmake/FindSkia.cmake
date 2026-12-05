#[[
Locates the Skia build produced by third_party/build-skia.sh and exposes it as one imported
target, Skia::Skia, carrying the include root, the archives in link order, the system libraries
GN resolved, and — most importantly — the exact preprocessor defines Skia was compiled with.

Lookup order:
  1. DRIFT_SKIA_DIR            a directory containing SkiaConfig.cmake (Flatpak passes /app/lib/skia)
  2. third_party/prebuilt/skia/<target>   what build-skia.sh installs for this host / Android ABI
                                           (<target>-asan when DRIFT_SANITIZE includes address)
  3. find_package(unofficial-skia)         vcpkg's port: what the Windows and macOS lanes use

Sets Skia_FOUND. Fails hard otherwise: a Skia that is half-found (headers without matching
defines) compiles and then miscolours every pixel, so there is no soft fallback here.
#]]

if(TARGET Skia::Skia)
    set(Skia_FOUND TRUE)
    return()
endif()

if(ANDROID)
    set(_skia_target "android-${ANDROID_ABI}")
elseif(EMSCRIPTEN)
    set(_skia_target "wasm")
elseif(WIN32)
    set(_skia_target "win-x64")
elseif(APPLE)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        set(_skia_target "mac-arm64")
    else()
        set(_skia_target "mac-x64")
    endif()
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
    set(_skia_target "linux-arm64")
else()
    set(_skia_target "linux-x64")
endif()

# ASan changes Skia's class layouts (SkTArray), so an ASan Drift needs a Skia built with SKIA_ASAN=1.
set(_skia_build_cmd "third_party/build-skia.sh ${_skia_target}")
if("address" IN_LIST DRIFT_SANITIZE)
    set(_skia_build_cmd "SKIA_ASAN=1 ${_skia_build_cmd}")
    string(APPEND _skia_target "-asan")
endif()

set(_skia_candidates)
if(DRIFT_SKIA_DIR)
    list(APPEND _skia_candidates "${DRIFT_SKIA_DIR}")
endif()
list(APPEND _skia_candidates "${CMAKE_SOURCE_DIR}/third_party/prebuilt/skia/${_skia_target}")

set(_skia_config "")
foreach(_dir ${_skia_candidates})
    if(EXISTS "${_dir}/SkiaConfig.cmake")
        set(_skia_config "${_dir}/SkiaConfig.cmake")
        break()
    endif()
endforeach()

if(_skia_config)
    include("${_skia_config}")
    get_filename_component(_skia_root "${_skia_config}" DIRECTORY)
    if("address" IN_LIST DRIFT_SANITIZE AND NOT SKIA_ASAN)
        message(FATAL_ERROR
            "DRIFT_SANITIZE includes address but ${_skia_root} is not an ASan Skia. Run:\n"
            "    SKIA_ASAN=1 third_party/build-skia.sh ${SKIA_TARGET}")
    endif()

    add_library(Skia::Skia INTERFACE IMPORTED)
    target_include_directories(Skia::Skia SYSTEM INTERFACE "${_skia_root}/include")
    target_compile_definitions(Skia::Skia INTERFACE ${SKIA_DEFINES})
    target_link_libraries(Skia::Skia INTERFACE ${SKIA_LIBRARIES} ${SKIA_SYSTEM_LIBRARIES})

    set(Skia_FOUND TRUE)
    message(STATUS "Skia ${SKIA_MILESTONE} (${SKIA_TARGET}) from ${_skia_root}")
    return()
endif()

find_package(unofficial-skia CONFIG QUIET)
if(unofficial-skia_FOUND)
    add_library(Skia::Skia INTERFACE IMPORTED)
    target_link_libraries(Skia::Skia INTERFACE unofficial::skia::skia)
    # The port names a module target after its GN label: modules::skottie for
    # //modules/skottie:skottie, but modules::skunicode::skunicode_icu where the target name
    # differs from its directory.
    foreach(_mod skottie sksg skresources jsonreader svg skparagraph skshaper
                 skunicode::skunicode_icu skunicode::skunicode_core)
        if(TARGET unofficial::skia::modules::${_mod})
            target_link_libraries(Skia::Skia INTERFACE unofficial::skia::modules::${_mod})
        endif()
    endforeach()
    set(Skia_FOUND TRUE)
    message(STATUS "Skia from vcpkg (unofficial-skia)")
    return()
endif()

message(FATAL_ERROR
    "DRIFT_WITH_SKIA is ON but no Skia build was found. Run:\n"
    "    ${_skia_build_cmd}\n"
    "or point DRIFT_SKIA_DIR at a directory containing SkiaConfig.cmake.")
