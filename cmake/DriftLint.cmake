# Static analysis for the first-party code: clang-tidy (.clang-tidy) and clazy (cmake/clazy-checks.txt errors, cmake/clazy-warn-checks.txt warnings).
# qmllint is not set up here: qt_add_qml_module already generates drift_qmllint and all_qmllint, and
# reads .qmllint.ini. scripts/dev/lint.py runs all three on changed files; CI uses it.
#
# Needs a compile database: configure with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON.

option(DRIFT_CLANG_TIDY "Run clang-tidy on the Drift targets while compiling (slow)" OFF)

find_program(DRIFT_CLANG_TIDY_EXE NAMES clang-tidy)
find_program(DRIFT_RUN_CLANG_TIDY_EXE NAMES run-clang-tidy)
find_program(DRIFT_CLAZY_EXE NAMES clazy-standalone)

# The checks live in <source>/.clang-tidy, found from each file's directory upward. Generated
# sources (moc, rcc, qmltyperegistrar) sit in the build directory, so a config there that turns
# everything off keeps them out of the findings, including when the build directory is inside the
# source tree.
file(WRITE "${CMAKE_BINARY_DIR}/.clang-tidy" "Checks: '-*'\n")

if(DRIFT_CLANG_TIDY)
    if(NOT DRIFT_CLANG_TIDY_EXE)
        message(FATAL_ERROR "DRIFT_CLANG_TIDY=ON but clang-tidy was not found")
    endif()
    # Applied once every target exists. third_party code and the Lua glue are left alone.
    function(_drift_enable_clang_tidy)
        foreach(_t driftcore driftaudiodsp driftprocedural driftforge driftengine driftsurfaces driftapp drift)
            if(TARGET ${_t})
                set_target_properties(${_t} PROPERTIES CXX_CLANG_TIDY "${DRIFT_CLANG_TIDY_EXE}")
            endif()
        endforeach()
    endfunction()
    cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _drift_enable_clang_tidy)
endif()

file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/clazy-checks.txt" _drift_clazy_errors LIMIT_COUNT 1)
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/clazy-warn-checks.txt" _drift_clazy_warns LIMIT_COUNT 1)
set(DRIFT_CLAZY_CHECKS "${_drift_clazy_errors},${_drift_clazy_warns}")

if(DRIFT_RUN_CLANG_TIDY_EXE)
    add_custom_target(lint_cpp
        COMMAND "${DRIFT_RUN_CLANG_TIDY_EXE}" -p "${CMAKE_BINARY_DIR}" -quiet
                "^${CMAKE_SOURCE_DIR}/src/.*\\.cpp$"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "clang-tidy over src/ (needs the generated sources: build first)"
        USES_TERMINAL VERBATIM)
endif()

if(DRIFT_CLAZY_EXE)
    file(GLOB_RECURSE _drift_lint_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.cpp")
    add_custom_target(lint_clazy
        COMMAND "${DRIFT_CLAZY_EXE}" -p "${CMAKE_BINARY_DIR}" "--checks=${DRIFT_CLAZY_CHECKS}"
                ${_drift_lint_sources}
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "clazy over src/"
        USES_TERMINAL VERBATIM)
endif()
