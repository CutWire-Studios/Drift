add_executable(probe probe.cpp)
target_link_libraries(probe PRIVATE Qt6::Core driftengine)

add_executable(renderframe renderframe.cpp)
target_include_directories(renderframe PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(renderframe PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_copy_effects(renderframe)
drift_copy_transitions(renderframe)

add_executable(effectthumbs effectthumbs.cpp)
target_include_directories(effectthumbs PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(effectthumbs PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_copy_effects(effectthumbs)
drift_bundle_onnxruntime(effectthumbs)

add_executable(benchcomposite benchcomposite.cpp)
target_include_directories(benchcomposite PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(benchcomposite PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_copy_effects(benchcomposite)
drift_copy_transitions(benchcomposite)

add_executable(benchexport benchexport.cpp)
target_include_directories(benchexport PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(benchexport PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_copy_effects(benchexport)
drift_copy_transitions(benchexport)

add_executable(benchtracking benchtracking.cpp)
target_include_directories(benchtracking PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(benchtracking PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)

add_executable(transitionthumbs transitionthumbs.cpp)
target_include_directories(transitionthumbs PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(transitionthumbs PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_copy_transitions(transitionthumbs)

add_executable(templatethumbs templatethumbs.cpp)
target_include_directories(templatethumbs PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(templatethumbs PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_copy_effects(templatethumbs)

add_executable(scenethumbs scenethumbs.cpp)
target_include_directories(scenethumbs PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scenethumbs PRIVATE Qt6::Core Qt6::Gui driftengine driftcore driftscenegraph)

add_executable(transcribe transcribe.cpp)
target_include_directories(transcribe PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(transcribe PRIVATE Qt6::Core driftengine driftcore)
drift_bundle_onnxruntime(transcribe)

add_executable(tts tts.cpp)
target_include_directories(tts PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tts PRIVATE Qt6::Core driftengine driftcore)
drift_bundle_onnxruntime(tts)

add_executable(segment segment.cpp)
target_include_directories(segment PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(segment PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_bundle_onnxruntime(segment)

add_executable(matte matte.cpp)
target_include_directories(matte PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(matte PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_bundle_onnxruntime(matte)

add_executable(depth depth.cpp)
target_include_directories(depth PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(depth PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_bundle_onnxruntime(depth)

add_executable(scenedetect scenedetect.cpp)
target_include_directories(scenedetect PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scenedetect PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_bundle_onnxruntime(scenedetect)

add_executable(facedetect facedetect.cpp)
target_include_directories(facedetect PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(facedetect PRIVATE Qt6::Core Qt6::Gui driftengine driftcore)
drift_copy_effects(facedetect)
drift_bundle_onnxruntime(facedetect)

# Not shipped: renders through the audio graph's C API natively, for Drift Forge's wasm golden tests.
add_executable(audiograph_render audiograph_render.cpp)
target_include_directories(audiograph_render PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(audiograph_render PRIVATE Qt6::Core driftaudiodsp)

# Not shipped: makes the assets in resources/hrtf.
add_executable(bakeears bakeears.cpp)
target_include_directories(bakeears PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(bakeears PRIVATE Qt6::Core driftaudiodsp driftcore)

drift_directory_warnings()
