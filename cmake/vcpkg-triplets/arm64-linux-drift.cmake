# The arm64 AppImage lane, the same as x64-linux-drift. Skia is not taken from vcpkg here: on Linux,
# Qt links the system's FreeType, HarfBuzz and fontconfig, and a static copy of any of them inside
# drift would be exported from the executable and interpose Qt's calls (ELF has no two-level
# namespace), so build-skia.sh links the system ones instead.
#
# OpenSSL and zstd are shared for the same reason. Qt dlopens libssl.so.3 by soname for its TLS
# backend, and a Qt Core built with zstd links libzstd.so.1: one copy each, which the AppImage
# bundles. SoundTouch is only Drift's, so it is static.
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME Linux)
if(PORT MATCHES "^(openssl|zstd)$")
    set(VCPKG_LIBRARY_LINKAGE dynamic)
endif()
