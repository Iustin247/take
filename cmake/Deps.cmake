# Pinned dependencies, fetched with FetchContent.
#
# Each archive is pinned by SHA-256. If TAKE_DOWNLOAD_CACHE names a folder that already holds the
# archive (tools/build.cmd uses C:\tk\dl), it is used first and nothing is downloaded.

include(FetchContent)

set(TAKE_DOWNLOAD_CACHE "" CACHE PATH "Folder holding already-downloaded dependency archives (optional)")

function(take_declare_archive name file remote sha256)
    # ExternalProject cannot mix a local file into a URL list, so use one or the other.
    set(source "${remote}")
    if(TAKE_DOWNLOAD_CACHE)
        file(TO_CMAKE_PATH "${TAKE_DOWNLOAD_CACHE}/${file}" cached)
        if(EXISTS "${cached}")
            set(source "${cached}")
        endif()
    endif()
    FetchContent_Declare(${name}
        URL "${source}"
        URL_HASH SHA256=${sha256}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
endfunction()

# JUCE 8.0.18-security (commit e929d107f5, 2026-12-07). AGPLv3 or commercial licence: see README.
take_declare_archive(JUCE
    JUCE-8.0.18-security.tar.gz
    https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.18-security.tar.gz
    2e62c172517b7e22b1b1f20650a853223da418e197c4bfe27ade56e849abc3e2)

# Catch2 v3.16.1. Boost Software License 1.0.
take_declare_archive(Catch2
    Catch2-v3.16.1.tar.gz
    https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
    d16bd1b8b2364918bd472cb216394acb93bde6784890df0d91bccfb3f28d777d)

set(JUCE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(JUCE_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(JUCE)

if(TAKE_BUILD_TESTS)
    set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
    set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(Catch2)
endif()
