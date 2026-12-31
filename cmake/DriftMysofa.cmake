# libmysofa reads the SOFA files that personal head-related filters come in (src/engine/audio/spatial/
# SofaFile.cpp). BSD-3-Clause; its licence is built into driftaudiodsp next to our notices.
#
# The repository carries 200 MB of test recordings and has no release archive without them, so the
# dozen sources Drift compiles are pinned one by one in third_party/sources.lock. Its own CMakeLists
# is not used: it installs itself, wants a shared library and, on Windows, runs nuget for a zlib.
#
# DRIFT_MYSOFA_DIR stands in for the download, as DRIFT_JUCE_DIR does for JUCE: a source tree,
# absolute or relative to the top CMakeLists.txt.
option(DRIFT_FETCH_MYSOFA "Download libmysofa's sources when DRIFT_MYSOFA_DIR is not set" ON)
set(DRIFT_MYSOFA_DIR "" CACHE STRING
    "libmysofa source tree, absolute or relative to CMakeLists.txt; overrides DRIFT_FETCH_MYSOFA")
set(DRIFT_MYSOFA_TAG "v1.3.5")

set(_mysofa_hdf btree.c dataobject.c fractalhead.c gcol.c superblock.c)
set(_mysofa_hrtf reader.c tools.c)
if(DRIFT_MYSOFA_DIR)
    cmake_path(ABSOLUTE_PATH DRIFT_MYSOFA_DIR BASE_DIRECTORY "${CMAKE_SOURCE_DIR}" NORMALIZE
               OUTPUT_VARIABLE _mysofa_dir)
    if(NOT EXISTS "${_mysofa_dir}/src/hrtf/reader.c")
        message(FATAL_ERROR
            "DRIFT_MYSOFA_DIR=${DRIFT_MYSOFA_DIR} does not point at a libmysofa source tree "
            "(looked in ${_mysofa_dir}).")
    endif()
    message(STATUS "libmysofa: using ${_mysofa_dir}")
elseif(DRIFT_FETCH_MYSOFA)
    message(STATUS "libmysofa: fetching ${DRIFT_MYSOFA_TAG}")
    include(FetchContent)
    set(_mysofa_dir "${FETCHCONTENT_BASE_DIR}/libmysofa-${DRIFT_MYSOFA_TAG}")
    set(_mysofa_files LICENSE src/hdf/reader.h src/hrtf/mysofa.h src/hrtf/portable_endian.h src/hrtf/tools.h)
    foreach(_file IN LISTS _mysofa_hdf)
        list(APPEND _mysofa_files src/hdf/${_file})
    endforeach()
    foreach(_file IN LISTS _mysofa_hrtf)
        list(APPEND _mysofa_files src/hrtf/${_file})
    endforeach()
    foreach(_file IN LISTS _mysofa_files)
        drift_pinned_download("libmysofa@${DRIFT_MYSOFA_TAG}:${_file}" "${_mysofa_dir}/${_file}")
    endforeach()
else()
    message(FATAL_ERROR
        "libmysofa not available. Point DRIFT_MYSOFA_DIR at a libmysofa source tree, "
        "or enable DRIFT_FETCH_MYSOFA to download it automatically.")
endif()

set(DRIFT_MYSOFA_SOURCE_DIR "${_mysofa_dir}") # where its licence is

list(TRANSFORM _mysofa_hdf PREPEND "${_mysofa_dir}/src/hdf/")
list(TRANSFORM _mysofa_hrtf PREPEND "${_mysofa_dir}/src/hrtf/")
set(_mysofa_shim "${CMAKE_SOURCE_DIR}/third_party/libmysofa")
add_library(drift_mysofa STATIC ${_mysofa_hdf} ${_mysofa_hrtf} "${_mysofa_shim}/SofaLimits.cpp")
set_target_properties(drift_mysofa PROPERTIES
    AUTOMOC OFF
    POSITION_INDEPENDENT_CODE ON
    C_STANDARD 99
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden)
target_include_directories(drift_mysofa SYSTEM PUBLIC "${_mysofa_shim}" "${_mysofa_dir}/src/hrtf" "${_mysofa_dir}/src")
target_link_libraries(drift_mysofa PRIVATE ZLIB::ZLIB)
set_source_files_properties(${_mysofa_hdf} PROPERTIES COMPILE_DEFINITIONS DRIFT_SOFA_HDF)
if(MSVC)
    target_compile_options(drift_mysofa PRIVATE "$<$<COMPILE_LANGUAGE:C>:/FI${_mysofa_shim}/SofaLimits.h>")
else()
    # It multiplies sizes from the file as ints and checks the result afterwards.
    # It also turns the logarithm of a size of zero into an int; the reads after that fail.
    target_compile_options(drift_mysofa PRIVATE -fwrapv -fno-sanitize=float-cast-overflow
        "$<$<COMPILE_LANGUAGE:C>:SHELL:-include ${_mysofa_shim}/SofaLimits.h>")
endif()
if(UNIX AND NOT APPLE AND NOT ANDROID AND NOT EMSCRIPTEN)
    target_link_libraries(drift_mysofa PRIVATE m)
endif()
