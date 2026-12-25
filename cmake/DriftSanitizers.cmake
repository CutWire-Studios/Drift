# DRIFT_SANITIZE=address;undefined or DRIFT_SANITIZE=thread. Applied directory-wide, so the
# FetchContent deps (JUCE, libremidi, ...) are instrumented too: TSan is only accurate when
# everything that touches shared state is instrumented, and ASan/UBSan tolerate the mix either way.
# Qt and the system libraries stay uninstrumented, which is what tools/sanitizers/*.supp covers.
set(DRIFT_SANITIZE "" CACHE STRING "Sanitizers to build with: address;undefined or thread (empty = off)")
# DRIFT_FUZZ builds the libFuzzer targets in tests/fuzz. Every library has to carry coverage
# instrumentation or the fuzzer is blind, so it implies address+undefined and -fsanitize=fuzzer-no-link.
option(DRIFT_FUZZ "Build the libFuzzer targets in tests/fuzz (clang only)" OFF)
if(DRIFT_FUZZ)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "DRIFT_FUZZ needs clang (libFuzzer)")
    endif()
    set(DRIFT_SANITIZE "address;undefined")
    add_compile_options(-fsanitize=fuzzer-no-link)
endif()

if(NOT DRIFT_SANITIZE)
    return()
endif()

if(MSVC OR ANDROID OR EMSCRIPTEN OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    message(FATAL_ERROR "DRIFT_SANITIZE needs clang or gcc on a desktop non-MSVC target")
endif()

set(_san_known address undefined thread)
foreach(_s IN LISTS DRIFT_SANITIZE)
    if(NOT _s IN_LIST _san_known)
        message(FATAL_ERROR "DRIFT_SANITIZE: unknown sanitizer '${_s}' (use address, undefined, thread)")
    endif()
endforeach()
if("thread" IN_LIST DRIFT_SANITIZE AND "address" IN_LIST DRIFT_SANITIZE)
    message(FATAL_ERROR "DRIFT_SANITIZE: address and thread cannot be combined")
endif()

list(JOIN DRIFT_SANITIZE "," _san_list)
set(_san_flags "-fsanitize=${_san_list}" -fno-omit-frame-pointer)
# Make UBSan abort so a finding fails the ctest instead of scrolling past on a passing test.
if("undefined" IN_LIST DRIFT_SANITIZE)
    list(APPEND _san_flags -fno-sanitize-recover=undefined)
endif()
add_compile_options(${_san_flags})
add_link_options(${_san_flags})
message(STATUS "Drift sanitizers: ${_san_list}")
