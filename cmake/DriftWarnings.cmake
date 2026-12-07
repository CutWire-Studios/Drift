# Compiler warnings and hardening for Drift's own targets. Nothing here is global: the FetchContent
# and vendored dependencies (JUCE, libremidi, SDL3, Lua) are built with their own flags, so a
# warning in this tree never points at someone else's code. Call drift_target_warnings() on every
# target the project owns; drift_directory_warnings() does it for each target of a directory tree
# (used by tests/ and tools/, which define dozens).
#
# Not enabled yet: -ftrivial-auto-var-init=zero. It adds stores to every stack object on the
# per-frame render path, so measure it with tools/benchcomposite before turning it on.
include_guard(GLOBAL)

include(CheckCXXCompilerFlag)
include(CheckCXXSourceCompiles)

option(DRIFT_WARNINGS "Enable the strict warning set on Drift's own targets" ON)
option(DRIFT_HARDENING "Enable library assertions and compiler hardening on Drift's own targets" ON)

# Probe each flag so an older compiler drops it instead of failing the configure.
function(_drift_usable_flags out)
    set(_ok "")
    foreach(_f IN LISTS ARGN)
        string(MAKE_C_IDENTIFIER "DRIFT_HAS_${_f}" _var)
        check_cxx_compiler_flag("${_f}" ${_var})
        if(${_var})
            list(APPEND _ok "${_f}")
        endif()
    endforeach()
    set(${out} "${_ok}" PARENT_SCOPE)
endfunction()

set(_drift_warn_flags "")
set(_drift_conv_flags "")
set(_drift_hard_flags "")
set(_drift_hard_defs "")

if(MSVC)
    # clang-cl takes this branch too. /permissive- may already come from Qt; repeating it is harmless.
    _drift_usable_flags(_drift_warn_flags /W4 /permissive- /we4716 /external:W0)
    # Without /external:I, SYSTEM include directories are plain /I and /external:W0 has nothing to silence.
    if(NOT CMAKE_INCLUDE_SYSTEM_FLAG_CXX AND "/external:W0" IN_LIST _drift_warn_flags)
        set(CMAKE_INCLUDE_SYSTEM_FLAG_CXX "/external:I ")
    endif()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    _drift_usable_flags(_drift_warn_flags
        -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual -Wformat=2
        -Wimplicit-fallthrough -Wnull-dereference
        -Werror=return-type)
    # Not probed: GCC rejects it alone ("ignored without -Wformat") although it accepts it next to -Wformat=2.
    list(APPEND _drift_warn_flags -Werror=format-security)
    _drift_usable_flags(_drift_conv_flags -Wconversion -Wsign-conversion)

    if(DRIFT_HARDENING AND NOT EMSCRIPTEN)
        # Not MinGW: its stack protector needs libssp, which the link line does not carry.
        if(NOT WIN32)
            _drift_usable_flags(_drift_hard_flags -fstack-protector-strong)
        endif()
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            _drift_usable_flags(_drift_clash -fstack-clash-protection)
            list(APPEND _drift_hard_flags ${_drift_clash})
        endif()
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$"
           AND (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (WIN32 AND NOT MSVC)))
            _drift_usable_flags(_drift_cf -fcf-protection=full)
            list(APPEND _drift_hard_flags ${_drift_cf})
        endif()
        # Apple's arm64e pointer authentication is a separate ABI choice, so Apple is left out.
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$" AND NOT APPLE
           AND (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID))
            _drift_usable_flags(_drift_bp -mbranch-protection=standard)
            list(APPEND _drift_hard_flags ${_drift_bp})
        endif()
    endif()
endif()

# Standard library assertions. libstdc++ and libc++ are told apart by what the headers define, not by
# the platform, because clang on Linux can use either.
if(DRIFT_HARDENING AND NOT MSVC)
    check_cxx_source_compiles("
        #include <cstddef>
        #ifndef _LIBCPP_VERSION
        #error not libc++
        #endif
        int main() {}" DRIFT_STDLIB_IS_LIBCXX)
    check_cxx_source_compiles("
        #include <cstddef>
        #ifndef __GLIBCXX__
        #error not libstdc++
        #endif
        int main() {}" DRIFT_STDLIB_IS_LIBSTDCXX)
    if(DRIFT_STDLIB_IS_LIBCXX)
        list(APPEND _drift_hard_defs
            "_LIBCPP_HARDENING_MODE=$<IF:$<CONFIG:Debug>,_LIBCPP_HARDENING_MODE_EXTENSIVE,_LIBCPP_HARDENING_MODE_FAST>")
    elseif(DRIFT_STDLIB_IS_LIBSTDCXX)
        list(APPEND _drift_hard_defs _GLIBCXX_ASSERTIONS)
    endif()

    # Fortify needs optimisation (glibc warns at -O0) and fights the sanitizer runtimes' interceptors.
    # -U first: Fedora, Ubuntu and Gentoo toolchains predefine it.
    if((CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID) AND NOT DRIFT_SANITIZE AND NOT EMSCRIPTEN)
        set(_drift_optimized "$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>,$<CONFIG:MinSizeRel>>")
        list(APPEND _drift_hard_flags "$<${_drift_optimized}:-U_FORTIFY_SOURCE>")
        list(APPEND _drift_hard_defs "$<${_drift_optimized}:_FORTIFY_SOURCE=3>")
    endif()
endif()

# <target> [CONVERSION] [OWN_SOURCES]
#   CONVERSION   also -Wconversion -Wsign-conversion (targets built from src/core and src/engine)
#   OWN_SOURCES  warn only on the sources listed in the target itself. driftaudiodsp receives JUCE's
#                module .cpp files as interface sources of juce::juce_dsp; they are not ours to fix.
function(drift_target_warnings target)
    cmake_parse_arguments(ARG "CONVERSION;OWN_SOURCES" "" "" ${ARGN})
    set(_cxx "$<COMPILE_LANGUAGE:CXX,OBJCXX>")

    if(DRIFT_HARDENING)
        foreach(_f IN LISTS _drift_hard_flags)
            target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX,OBJCXX>:${_f}>")
        endforeach()
        foreach(_d IN LISTS _drift_hard_defs)
            target_compile_definitions(${target} PRIVATE "$<${_cxx}:${_d}>")
        endforeach()
    endif()

    if(NOT DRIFT_WARNINGS)
        return()
    endif()
    set(_flags ${_drift_warn_flags})
    if(ARG_CONVERSION)
        list(APPEND _flags ${_drift_conv_flags})
    endif()
    set(_opts "")
    foreach(_f IN LISTS _flags)
        list(APPEND _opts "$<${_cxx}:${_f}>")
    endforeach()

    if(NOT ARG_OWN_SOURCES)
        target_compile_options(${target} PRIVATE ${_opts})
        return()
    endif()
    get_target_property(_srcs ${target} SOURCES)
    foreach(_s IN LISTS _srcs)
        if(NOT _s MATCHES "\\.(cpp|cc|cxx|mm)$")
            continue()
        endif()
        cmake_path(ABSOLUTE_PATH _s BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE OUTPUT_VARIABLE _abs)
        if(_abs MATCHES "^${CMAKE_SOURCE_DIR}/(src|wasm)/")
            set_property(SOURCE "${_abs}" APPEND PROPERTY COMPILE_OPTIONS ${_opts})
        endif()
    endforeach()
endfunction()

# drift_target_warnings() on every compiled target of this directory and below.
function(drift_directory_warnings)
    set(_dirs "${CMAKE_CURRENT_SOURCE_DIR}")
    while(_dirs)
        list(POP_FRONT _dirs _d)
        get_directory_property(_subs DIRECTORY "${_d}" SUBDIRECTORIES)
        list(APPEND _dirs ${_subs})
        get_directory_property(_targets DIRECTORY "${_d}" BUILDSYSTEM_TARGETS)
        foreach(_t IN LISTS _targets)
            get_target_property(_type ${_t} TYPE)
            if(_type MATCHES "^(EXECUTABLE|STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY|OBJECT_LIBRARY)$")
                drift_target_warnings(${_t})
            endif()
        endforeach()
    endwhile()
endfunction()

# Third-party trees pulled in with add_subdirectory()/FetchContent export plain include directories,
# which would put their headers under our -Wshadow and friends. Mark every target below the root
# directory (JUCE, libremidi, SDL3) SYSTEM so consumers see them as system headers. Call after the
# last of them is added and before tests/ and tools/. SYSTEM is a CMake 3.25 property; older CMake
# ignores it.
function(drift_mark_third_party_system)
    set(_dirs "")
    get_directory_property(_dirs DIRECTORY "${CMAKE_SOURCE_DIR}" SUBDIRECTORIES)
    while(_dirs)
        list(POP_FRONT _dirs _d)
        get_directory_property(_subs DIRECTORY "${_d}" SUBDIRECTORIES)
        list(APPEND _dirs ${_subs})
        get_directory_property(_targets DIRECTORY "${_d}" BUILDSYSTEM_TARGETS)
        foreach(_t IN LISTS _targets)
            set_property(TARGET ${_t} PROPERTY SYSTEM TRUE)
        endforeach()
    endwhile()
endfunction()
