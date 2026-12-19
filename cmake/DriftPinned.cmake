# Downloads pinned in third_party/sources.lock, for CMake. Each tries the dependency mirror first
# (https://deps.cutwire.org/<sha512>), then the lock's URLs, and fails on a SHA-512 mismatch.
#
#   drift_pinned_fetch_args(<out-var> <name@version>)
#       FetchContent_Declare arguments. ExternalProject tries the URLs in turn; it cannot cap a
#       download at the pinned size, but the hash check still rejects anything else.
#   drift_pinned_download(<name@version> <file>)
#       file(DOWNLOAD) with the exact size checked as well. An existing <file> that matches is
#       kept.

function(_drift_pinned_lookup name)
    file(STRINGS "${CMAKE_SOURCE_DIR}/third_party/sources.lock" _lines)
    foreach(_line IN LISTS _lines)
        string(REGEX REPLACE "[ \t]+" ";" _fields "${_line}")
        list(GET _fields 0 _name)
        if(_name STREQUAL name)
            list(GET _fields 1 _size)
            list(GET _fields 2 _sha512)
            list(SUBLIST _fields 3 -1 _urls)
            set(_pin_size "${_size}" PARENT_SCOPE)
            set(_pin_sha512 "${_sha512}" PARENT_SCOPE)
            set(_pin_urls "https://deps.cutwire.org/${_sha512}" ${_urls} PARENT_SCOPE)
            set(_pin_upstream "${_urls}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    message(FATAL_ERROR "${name} is not pinned in third_party/sources.lock")
endfunction()

function(drift_pinned_fetch_args out_var name)
    _drift_pinned_lookup("${name}")
    list(GET _pin_upstream 0 _first)
    # The mirror URL has no file name, so the archive type comes from the upstream one.
    get_filename_component(_download_name "${_first}" NAME)
    set(_args
        URL ${_pin_urls}
        URL_HASH SHA512=${_pin_sha512}
        DOWNLOAD_NAME "${_download_name}")
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.24)
        list(APPEND _args DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
    endif()
    set(${out_var} "${_args}" PARENT_SCOPE)
endfunction()

function(drift_pinned_download name file)
    _drift_pinned_lookup("${name}")
    if(EXISTS "${file}")
        file(SIZE "${file}" _size)
        file(SHA512 "${file}" _sha512)
        if(_size EQUAL _pin_size AND _sha512 STREQUAL _pin_sha512)
            return()
        endif()
    endif()
    foreach(_url IN LISTS _pin_urls)
        message(STATUS "Downloading ${name}: ${_url}")
        file(DOWNLOAD "${_url}" "${file}" STATUS _status SHOW_PROGRESS)
        list(GET _status 0 _code)
        if(NOT _code EQUAL 0)
            message(STATUS "  failed: ${_status}")
            continue()
        endif()
        file(SIZE "${file}" _size)
        file(SHA512 "${file}" _sha512)
        if(NOT _size EQUAL _pin_size)
            message(STATUS "  discarded: ${_size} bytes, pinned at ${_pin_size}")
        elseif(NOT _sha512 STREQUAL _pin_sha512)
            message(STATUS "  discarded: does not match the pinned SHA-512")
        else()
            return()
        endif()
    endforeach()
    file(REMOVE "${file}")
    message(FATAL_ERROR "No URL served the pinned ${name}")
endfunction()
