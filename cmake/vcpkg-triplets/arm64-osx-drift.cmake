# Static libraries, so nothing extra has to be copied into Drift.app. Built for the same oldest
# macOS as Drift (CMAKE_OSX_DEPLOYMENT_TARGET in the root CMakeLists): vcpkg's stock osx triplets
# target the build machine's macOS, and a library built for a newer release can call APIs the
# oldest supported one lacks.
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)
set(VCPKG_OSX_DEPLOYMENT_TARGET 12.0)
