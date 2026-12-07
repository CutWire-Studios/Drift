# Static libraries against the dynamic CRT, because Skottie needs a static Skia
# (skia_enable_skottie = !is_component_build) and Qt uses the dynamic CRT. Everything Skia links
# (zlib included) has to come from this one triplet: a second, dynamic zlib in the same executable
# is a multiply-defined inflate/crc32 (LNK2005).
#
# zstd, OpenSSL and SoundTouch are DLLs; the Windows packaging steps copy this triplet's bin/ next
# to drift.exe.
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
if(PORT MATCHES "^(openssl|soundtouch|zstd)$")
    set(VCPKG_LIBRARY_LINKAGE dynamic)
endif()
