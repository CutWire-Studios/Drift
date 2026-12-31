# libFuzzer targets, one per untrusted-input parser. Needs clang; DRIFT_FUZZ (cmake/DriftSanitizers.cmake)
# instruments every library with ASan, UBSan and fuzzer coverage, so the harnesses here only link
# the fuzzer runtime. See README.md.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

function(drift_add_fuzzer name)
    add_executable(fuzz_${name} fuzz_${name}.cpp)
    target_include_directories(fuzz_${name} PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(fuzz_${name} PRIVATE Qt6::Core Qt6::Gui driftcore driftengine)
    target_link_options(fuzz_${name} PRIVATE -fsanitize=fuzzer)
    list(APPEND DRIFT_FUZZ_TARGETS fuzz_${name})
    set(DRIFT_FUZZ_TARGETS ${DRIFT_FUZZ_TARGETS} PARENT_SCOPE)
endfunction()

foreach(_t edl otio kdenlive resolve prproj mogrt vegas subtitles zip addonpackage cubelut isobmff nalcarver sofa)
    drift_add_fuzzer(${_t})
endforeach()
target_link_libraries(fuzz_sofa PRIVATE driftaudiodsp)
# add_custom_target(DEPENDS) only tracks files, so the executables need add_dependencies.
add_custom_target(fuzzers)
add_dependencies(fuzzers ${DRIFT_FUZZ_TARGETS})
